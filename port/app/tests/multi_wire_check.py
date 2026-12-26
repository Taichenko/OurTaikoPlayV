#!/usr/bin/env python3
"""Holds multi_wire.c against Google's own protobuf (pip install grpcio-tools; nothing of it is in the repository).

  multi_wire_check.py <Multiplay.cs> <multiplay.proto> <empty folder> <the test's binary> [--rounds N]
  multi_wire_check.py <Multiplay.cs> <multiplay.proto> <empty folder> --vectors > multi_vectors.h

Upstream's Multi/Proto/Multiplay.cs has the descriptor that its messages were generated from: it has to say what the
.proto says. Then both write and read messages made at random, and each has to understand the other.
"""
import wire_check
from wire_check import COURSES, R, flag, hexid, long, number, text

a, pb = wire_check.start()

PLAY = ["score", "combo", "max_combo", "good", "ok", "bad", "drumroll", "gauge", "music_time_ms"]
KINDS = ["join", "leave", "lock_members", "open_room", "pick_song", "pick_course", "set_ready", "loaded", "status", "finish", "stamp", "ping", "kick",
         "returned", "unpick_song"]

def course(): return R.choice(COURSES + [""])
def play(): return pb.PlayerStatus(**{k: number() for k in PLAY})

def said():
    """A message to be written: as multi_wire_test takes it, as its C, and as protobuf has it."""
    kind = R.randrange(1, 16)
    target, n, c, time, s, chart, m = 0, 0, -1, 0, "", "", play()
    if kind == 1: target, n, s = R.randrange(1, 4), R.randrange(1, 3), "%05d" % R.randrange(100000)
    elif kind == 5: s, chart, c = R.choice(["fanmade", "official", ""]), hexid(), R.randrange(-1, 5)
    elif kind == 6: c = R.randrange(5)
    elif kind in (7, 10): n = int(flag())
    elif kind == 8: n, s = int(flag()), R.choice(["", "LOAD_FAILED", "CHART_LOAD_FAILED"])
    elif kind == 11: n = R.randrange(16)
    elif kind == 12: time = long()
    elif kind == 13: s = hexid()
    word = COURSES[c] if c >= 0 else ""
    k = KINDS[kind - 1]
    out = pb.ClientMessage()
    part = getattr(out, k)
    part.SetInParent()
    if kind == 1:
        if target == 3: part.room_code = s
        else: getattr(part, ["quick_match", "create_private"][target - 1]).SetInParent()
        part.protocol = n
    elif kind == 5: part.source, part.chart_id, part.course = s, chart, word
    elif kind == 6: part.course = word
    elif kind == 7: part.ready = n
    elif kind == 8: part.ok, part.error = n, s
    elif kind == 9: part.CopyFrom(m)
    elif kind == 10: part.final.CopyFrom(m); part.cleared = n
    elif kind == 11: part.stamp_id = n
    elif kind == 12: part.client_time_ms = time
    elif kind == 13: part.user_id = s
    numbers = [getattr(m, f) for f in PLAY]
    c_int = lambda v: "-2147483647 - 1" if v == -2**31 else str(v)
    code = '{%d, %d, %d, %d, "%s", "%s", %s, {%s}}' % (kind, target, n, c, s, chart, "INT64_MIN" if time == -2**63 else "INT64_C(%d)" % time, ", ".join(map(c_int, numbers)))
    return "W%d %d %d %d %d %s [%s]|%s" % (kind, target, n, c, time, " ".join(map(str, numbers)), s, chart), code, out

def member(): return pb.Member(user_id=hexid(), nickname=text(96), avatar_url=text(256, "htps:/.abc"), slot=number(), connected=flag(), picked=flag(),
    picked_source=R.choice(["fanmade", "official", ""]), picked_chart_id=hexid(), course=course(), ready=flag(), loaded=flag(), playing=flag(), finished=flag(), away=flag())
def result():
    r = pb.PlayResult(round=number(), team_score=long(), source="fanmade", chart_id=hexid(), title=text(96))
    for _ in range(R.randrange(6)):
        r.players.append(pb.PlayerResult(user_id=hexid(), nickname=text(96), course=course(), level=number(), rank=number(), award=R.randrange(4), cleared=flag(),
            disconnected=flag(), full_combo=flag(), all_good=flag(), slot=number(), avatar_url=text(256, "htps:/.abc")))
        if flag(): r.players[-1].status.CopyFrom(play())
    return r
def room():
    r = pb.Room(code=str(R.randrange(100000)), public=flag(), phase=R.randrange(8), deadline_ms=long(), server_time_ms=long(), host_id=hexid(), max_members=5,
                round=number(), song_picked_by=hexid(), min_players=2, members=[member() for _ in range(R.randrange(6))])
    if flag():
        r.song.CopyFrom(pb.Song(source="official", chart_id=hexid(), title=text(96), subtitle=text(96), chart_json=text(400, '{"a":1}é').encode(),
                                courses=[pb.Course(course=c, level=number()) for c in COURSES if flag()]))
    if flag(): r.result.CopyFrom(result())
    return r
def told():
    kind = R.randrange(8)
    if kind == 0: return pb.ServerMessage(welcome=pb.Welcome(user_id=hexid(), nickname=text(96), protocol=2))
    if kind == 1: return pb.ServerMessage(room=room())
    if kind == 2: return pb.ServerMessage(start_play=pb.StartPlay(round=number()))
    if kind == 3:
        m = pb.ServerMessage()
        m.statuses.SetInParent()
        for _ in range(R.randrange(6)): m.statuses.members.append(pb.MemberStatus(user_id=hexid(), status=play(), connected=flag(), finished=flag()))
        return m
    if kind == 4: return pb.ServerMessage(stamp=pb.StampSent(user_id=hexid(), stamp_id=number()))
    if kind == 5: return pb.ServerMessage(pong=pb.Pong(client_time_ms=long(), server_time_ms=long()))
    if kind == 6: return pb.ServerMessage(notice=pb.Notice(code="NOT_HOST", message=text(96)))
    return pb.ServerMessage(closed=pb.Closed(code="KICKED", message=text(96)))

def line(m):
    """What multi_wire_test prints of it."""
    kind = m.WhichOneof("kind")
    number = m.DESCRIPTOR.fields_by_name[kind].number
    x = getattr(m, kind)
    c = lambda s: COURSES.index(s) if s in COURSES else -1
    numbers = lambda *v: "".join(" %d" % n for n in v)
    plays = lambda s: " " + ",".join(str(getattr(s, f)) for f in PLAY)
    out = str(number)
    if kind == "room":
        out += " [%s] %d %d %d %d [%s] %d %d %d" % (x.code, x.public, x.phase, x.deadline_ms, x.server_time_ms, x.host_id, x.max_members, x.round, x.min_players)
        for y in x.members:
            out += " M[%s][%s][%s] %d %d %d [%s][%s]" % (y.user_id, y.nickname, y.avatar_url, y.slot, y.connected, y.picked, y.picked_source, y.picked_chart_id)
            out += numbers(c(y.course), y.ready, y.loaded, y.playing, y.finished, y.away)
        if x.HasField("song"):
            y = x.song
            out += " S[%s][%s][%s][%s]" % (y.source, y.chart_id, y.title, y.subtitle) + "".join(" %d:%d" % (c(z.course), z.level) for z in y.courses)
            out += " (%s)" % y.chart_json.decode()
        out += " [%s]" % x.song_picked_by
        if x.HasField("result"):
            y = x.result
            out += " R%d %d [%s][%s][%s]" % (y.round, y.team_score, y.source, y.chart_id, y.title)
            for z in y.players:
                out += " P[%s][%s][%s]" % (z.user_id, z.nickname, z.avatar_url) + numbers(c(z.course), z.level) + plays(z.status)
                out += numbers(z.rank, z.award, z.cleared, z.disconnected, z.full_combo, z.all_good, z.slot)
    elif kind == "statuses":
        for y in x.members: out += " T[%s]" % y.user_id + plays(y.status) + numbers(y.connected, y.finished)
    elif kind == "welcome": out += " [%s] %d []" % (x.user_id, x.protocol)
    elif kind == "start_play": out += " [] %d []" % x.round
    elif kind == "stamp": out += " [%s] %d []" % (x.user_id, x.stamp_id)
    elif kind == "pong": out += " [] 0 []"
    else: out += " [%s] 0 [%s]" % (x.code, x.message)
    return out

if a.vectors:
    print("// Made by multi_wire_check.py --vectors with Google's protobuf from upstream's descriptor: not by hand.")
    print("static const struct { MultiSaid said; const char* hex; } SAID[] = {")
    seen, count = {}, 0
    while len(seen) < 15 or min(seen.values()) < 2:
        _, code, m = said()
        k = m.WhichOneof("kind")
        if seen.get(k, 0) >= (4 if k in ("join", "pick_song") else 2): continue
        seen[k] = seen.get(k, 0) + 1
        print('  {%s, "%s"},' % (code, m.SerializeToString().hex()))
    print("};\nstatic const struct { const char *hex, *text; } TOLD[] = {")
    seen = {}
    while len(seen) < 8 or min(seen.values()) < 2 or seen["room"] < 6:
        m = told()
        k = m.WhichOneof("kind")
        if seen.get(k, 0) >= (6 if k == "room" else 2) or m.ByteSize() > 1800: continue
        seen[k] = seen.get(k, 0) + 1
        quoted = "".join(c if c not in '"\\' else "\\" + c for c in line(m))
        print('  {"%s",\n   "%s"},' % (m.SerializeToString().hex(), quoted))
    print("};")
    raise SystemExit

wire_check.talk(a, said, told, line, pb.ClientMessage)
