#!/usr/bin/env python3
"""Holds remote_wire.c against Google's own protobuf (pip install grpcio-tools; nothing of it is in the repository).

  remote_wire_check.py <Duo.cs> <duo.proto> <empty folder> <the test's binary> [--rounds N]
  remote_wire_check.py <Duo.cs> <duo.proto> <empty folder> --vectors > remote_vectors.h

Upstream's Remote/Proto/Duo.cs has the descriptor that its messages were generated from: it has to say what the .proto
says. Then both write and read messages made at random, and each has to understand the other.
"""
import struct

import wire_check
from wire_check import COURSES, R, flag, hexid, long, number, text

a, pb = wire_check.start()

SIDES = ["single", "p1", "p2"]
STATS = ["score", "good", "ok", "bad", "max_combo", "rolls", "ad_lib_good", "ad_lib_ok", "mines"]
KINDS = ["join", "leave", "pick_song", "unpick_song", "set_setup", "prepared", "loaded", "start_answer", "inputs", "finish", "abandon", "again", "clock"]

def bits(v): return struct.pack(">d", v).hex()
def unsigned(): return R.choice([0, 1, 2, 127, 128, 65536, 2**31, 2**32 - 1, R.randrange(2**32)])
def double(): return R.choice([0.0, 1.0, -0.0, 12345.6789, 1e300, -5e-324, float("inf"), float("-inf"), R.uniform(-1e4, 1e6)])
def chart_hash(): return R.choice(["v2:", "d1:"]) + "".join(R.choice("0123456789abcdef") for _ in range(64)) if R.random() < .8 else ""
def setup(known=True):
    return pb.Setup(course=R.choice(COURSES + [""] + ([] if known else ["Tower"])), side=R.choice(SIDES + [""] + ([] if known else ["p3"])), difficulty_id=long(),
                    chart_hash=chart_hash(), level=number(), speed=number(), inverse=flag(), display=flag(), random=number())
def stats(): return pb.PlayStats(gauge=double(), cleared=flag(), crown=number(), **{k: number() for k in STATS})
def course(s): return COURSES.index(s) if s in COURSES else -1
def side(s): return SIDES.index(s) if s in SIDES else -1
def setup_line(s): return "%d,%d,%d,%s,%d,%d,%d,%d,%d" % (course(s.course), side(s.side), s.difficulty_id, s.chart_hash, s.level, s.speed, s.inverse, s.display, s.random)
def stats_line(s): return ",".join(str(getattr(s, k)) for k in STATS) + ",%s,%d,%d" % (bits(s.gauge), s.cleared, s.crown)
def strikes(): return [(double(), R.randrange(4)) for _ in range(R.choice([0, 1, 2, 3, 40, 256]))]

def said():
    """A message to be written: as remote_wire_test takes it, None, and as protobuf has it."""
    kind = R.randrange(1, 14)
    target = protocol = ok = lead = n = rnd = 0
    s = match = one = two = items = ""
    ms, how, end = 0.0, pb.Setup(), pb.PlayStats()
    out = pb.ClientMessage()
    part = getattr(out, KINDS[kind - 1])
    part.SetInParent()
    if kind in (3, 4, 5, 6, 7, 8, 12): rnd = part.round = number()
    if kind in (8, 9, 10, 11): match = part.match_id = hexid()
    if kind == 1:
        target, protocol = R.choice([1, 2, 3, 4, 7]), R.randrange(1, 3)
        part.protocol, part.rules = protocol, 1
        if target == 1: part.quick_match.SetInParent()
        elif target == 2: part.create_private.SetInParent()
        elif target == 3: s = part.room_code = R.choice(["", "48213", "00000"])
        elif target == 7: s = part.seat_ticket = text(256)
        else:
            s, match, n = text(256, "abcdefgh0123.-_"), hexid(), unsigned()
            part.resume.SetInParent()
            part.resume.token, part.resume.match_id, part.resume.have_batch = s, match, n
    elif kind == 3: s, match = R.choice(["fanmade", "official"]), hexid(); part.source, part.chart_id = s, match
    elif kind == 5: how, ok = setup(), int(flag()); part.setup.CopyFrom(how); part.ready = ok
    elif kind == 6:
        ok, s, one = int(flag()), R.choice(["", "LOAD_FAILED"]), chart_hash()
        flipped = sorted(R.randrange(100000) for _ in range(R.choice([0, 1, 5, 200])))
        if R.random() < .1: flipped.append(-1)
        part.ok, part.error, part.audio_hash = ok, s, one
        part.flipped.extend(flipped)
        items = ",".join(map(str, flipped))
    elif kind == 7:
        ok, s, one, two, lead = int(flag()), R.choice(["", "LEFT"]), chart_hash(), chart_hash(), number()
        part.ok, part.error, part.digest_1p, part.digest_2p, part.lead_ms = ok, s, one, two, lead
    elif kind == 8: ok = int(flag()); part.ok = ok
    elif kind == 9:
        n, ms, drum = unsigned(), double(), strikes()
        part.batch, part.progress_ms, part.types = n, ms, bytes(t for _, t in drum)
        part.times_ms.extend(t for t, _ in drum)
        items = ",".join("%s:%d" % (bits(t), k) for t, k in drum)
    elif kind == 10: n, ms, end = unsigned(), double(), stats(); part.last_batch, part.final_ms = n, ms; part.stats.CopyFrom(end)
    elif kind == 12: ok = int(flag()); part.ready = ok
    elif kind == 13: n = part.id = unsigned()
    fields = [kind, rnd, target, protocol, ok, lead, n, bits(ms), s, match, one, two, setup_line(how), stats_line(end), items]
    return "W" + "|".join(map(str, fields)), None, out

def member(seat):
    m = pb.Member(seat=seat, user_id=hexid(), nickname=text(96), avatar_url=text(256, "htps:/.abc"), connected=flag(), ready=flag(), prepared=flag(), loaded=flag(),
                  finished=flag(), left_play=flag(), again=flag())
    if flag(): m.setup.CopyFrom(setup(False))
    if flag(): m.flipped.extend(number() for _ in range(R.choice([1, 3, 60])))
    return m
def told():
    kind = R.randrange(10)
    if kind == 0: return pb.ServerMessage(welcome=pb.Welcome(user_id=hexid(), seat=R.randrange(3), resume_token=text(256, "abc0123-_"), protocol=1, acked_batch=unsigned(), reconnect_ms=number()))
    if kind == 1:
        r = pb.Room(code=R.choice(["", "48213"]), phase=R.randrange(8), round=number(), deadline_ms=long(), server_time_ms=long(), chooser=R.randrange(3), match_id=hexid(), completed=number(),
                    stage_seed=unsigned(), members=[member(i + 1) for i in range(R.randrange(3))])
        if flag(): r.song.CopyFrom(pb.Song(source="official", chart_id=hexid(), title=text(96), subtitle=text(96), chart_json=text(400, '{"a":1}é').encode()))
        return pb.ServerMessage(room=r)
    if kind == 2: return pb.ServerMessage(start_play=pb.StartPlay(round=number(), match_id=hexid(), start_server_ms=double()))
    if kind == 3:
        drum = strikes()
        return pb.ServerMessage(inputs=pb.InputBatch(match_id=hexid(), batch=unsigned(), times_ms=[t for t, _ in drum], types=bytes(t for _, t in drum), progress_ms=double()))
    if kind == 4: return pb.ServerMessage(input_ack=pb.InputAck(match_id=hexid(), batch=unsigned()))
    if kind == 5:
        m = pb.ServerMessage(partner_finish=pb.PartnerFinish(match_id=hexid(), last_batch=unsigned(), final_ms=double()))
        if flag(): m.partner_finish.stats.CopyFrom(stats())
        return m
    if kind == 6: return pb.ServerMessage(finish_ack=pb.FinishAck(match_id=hexid()))
    if kind == 7: return pb.ServerMessage(clock=pb.ClockPong(id=unsigned(), server_ms=double()))
    if kind == 8: return pb.ServerMessage(notice=pb.Notice(code="LOAD_FAILED", message=text(96), seat=R.randrange(3)))
    return pb.ServerMessage(closed=pb.Closed(code="PARTNER_LEFT", message=text(96)))

def line(m):
    """What remote_wire_test prints of it."""
    kind = m.WhichOneof("kind")
    x = getattr(m, kind)
    seat = lambda s: int(s == 2)
    out = str(m.DESCRIPTOR.fields_by_name[kind].number)
    if kind == "welcome": out += " [%s] %d [%s] %d %d" % (x.user_id, seat(x.seat), x.resume_token, x.acked_batch, x.reconnect_ms)
    elif kind == "room":
        out += " [%s] %d %d %d %d %d [%s] %d %d" % (x.code, x.phase, x.round, x.deadline_ms, x.server_time_ms, seat(x.chooser), x.match_id, x.completed, x.stage_seed)
        for y in x.members:
            out += " M%d[%s][%s][%s] %d %d %d %d %d %d %d" % (seat(y.seat), y.user_id, y.nickname, y.avatar_url, y.connected, y.ready, y.prepared, y.loaded, y.finished, y.left_play, y.again)
            if y.HasField("setup"): out += " (%s)" % setup_line(y.setup)
            out += " {%s}" % ",".join(map(str, y.flipped))
        if x.HasField("song"): out += " S[%s][%s][%s][%s] %s" % (x.song.source, x.song.chart_id, x.song.title, x.song.subtitle, x.song.chart_json.decode())
    elif kind == "start_play": out += " %d [%s] %s" % (x.round, x.match_id, bits(x.start_server_ms))
    elif kind == "inputs": out += " [%s] %d %s {%s}" % (x.match_id, x.batch, bits(x.progress_ms), ",".join("%s:%d" % (bits(t), k) for t, k in zip(x.times_ms, x.types)))
    elif kind == "input_ack": out += " [%s] %d" % (x.match_id, x.batch)
    elif kind == "partner_finish": out += " [%s] %d %s (%s)" % (x.match_id, x.last_batch, bits(x.final_ms), stats_line(x.stats))
    elif kind == "finish_ack": out += " [%s]" % x.match_id
    elif kind == "clock": out += " %d %s" % (x.id, bits(x.server_ms))
    elif kind == "notice": out += " [%s] %d [%s]" % (x.code, x.seat - 1, x.message)
    else: out += " [%s] [%s]" % (x.code, x.message)
    return out

if a.vectors:
    quoted = lambda s: "".join(c if c not in '"\\' else "\\" + c for c in s)
    print("// Made by remote_wire_check.py --vectors with Google's protobuf from upstream's descriptor: not by hand.")
    print("static const struct { const char *ask, *hex; } SAID[] = {")
    seen = {}
    while len(seen) < 13 or min(seen.values()) < 2 or seen["join"] < 6:
        ask, _, m = said()
        k = m.WhichOneof("kind")
        if seen.get(k, 0) >= (6 if k == "join" else 2) or m.ByteSize() > 700: continue
        seen[k] = seen.get(k, 0) + 1
        print('  {"%s",\n   "%s"},' % (quoted(ask), m.SerializeToString().hex()))
    print("};\nstatic const struct { const char *hex, *text; } TOLD[] = {")
    seen = {}
    while len(seen) < 10 or min(seen.values()) < 2 or seen["room"] < 6:
        m = told()
        k = m.WhichOneof("kind")
        if seen.get(k, 0) >= (6 if k == "room" else 2) or m.ByteSize() > 1800: continue
        seen[k] = seen.get(k, 0) + 1
        print('  {"%s",\n   "%s"},' % (m.SerializeToString().hex(), quoted(line(m))))
    print("};")
    raise SystemExit

wire_check.talk(a, said, told, line, pb.ClientMessage)
