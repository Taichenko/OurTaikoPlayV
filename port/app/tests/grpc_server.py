#!/usr/bin/env python3
"""A gRPC server for grpc_line_test, multi_server_test and remote_server_test, on frames of its own: HTTP/2 (RFC 9113) and HPACK (RFC 7541) as far as gRPC needs them,
written from the RFCs and sharing nothing with nghttp2, so that a client cannot be wrong in the same way.

  grpc_server.py [--tls cert.pem key.pem] [--alpn NAME] [--port N] [--song SOURCE CHART.json]

Prints the port it listens on. What a stream does is in its path (see PATHS). It listens on 127.0.0.1 alone.
"""
import argparse, asyncio, hashlib, json, random, ssl, struct, sys, time

DATA, HEADERS, PRIORITY, RST, SETTINGS, PUSH, PING, GOAWAY, WINDOW, CONTINUATION = range(10)
END_STREAM, ACK, END_HEADERS, PADDED, PRIORITIZED = 1, 1, 4, 8, 32
PREFACE = b"PRI * HTTP/2.0\r\n\r\nSM\r\n\r\n"
TOKEN = "Bearer test-session"
CLOCK_AHEAD_MS = 1234567.0  # of this machine's monotonic clock, which the client reads too

STATIC = [l.split("|") for l in (":authority| :method|GET :method|POST :path|/ :path|/index.html :scheme|http :scheme|https "
    ":status|200 :status|204 :status|206 :status|304 :status|400 :status|404 :status|500 accept-charset| accept-encoding|gzip,_deflate "
    "accept-language| accept-ranges| accept| access-control-allow-origin| age| allow| authorization| cache-control| content-disposition| "
    "content-encoding| content-language| content-length| content-location| content-range| content-type| cookie| date| etag| expect| "
    "expires| from| host| if-match| if-modified-since| if-none-match| if-range| if-unmodified-since| last-modified| link| location| "
    "max-forwards| proxy-authenticate| proxy-authorization| range| referer| refresh| retry-after| server| set-cookie| "
    "strict-transport-security| transfer-encoding| user-agent| vary| via| www-authenticate|").split(" ")]
assert len(STATIC) == 61
STATIC = [(a, b.replace("_", " ")) for a, b in STATIC]

# RFC 7541, appendix B: the length of each symbol's code, 'A' for 5 bits. The code is canonical, so that is all of it.
LENGTHS = ("ISXXXXXXXTZXXZXXXXXXXXZXXXXXXXXXBFFHIBDGFFDGDBBBAAABBBBBBBCDKBHFIBCCCCCCCCCCCCCCCCCCCCCCDCDIOIJBKABABABBBACCBBBABCBAABCCCCC"
           "KGJIXPRPPRRRSRSSSSSTSTTRSTSSSSQRSRSSTRQPRRSSQSRRTQRSSQQRQSRSSPRRRSRRSVVPORSRUVVVWWVTUOQVWWVWTQQVVXWWWPTPQRQQSRRUUTTVSVWVV"
           "WWWWWXWWWWWVZ")
assert len(LENGTHS) == 257
CODES, code, was = {}, 0, 0
for length, symbol in sorted((ord(c) - ord("A") + 5, i) for i, c in enumerate(LENGTHS)):
    code <<= length - was
    was = length
    CODES[length, code] = symbol
    code += 1


def unhuffman(data):
    out, code, length = bytearray(), 0, 0
    for byte in data:
        for bit in range(7, -1, -1):
            code, length = code << 1 | byte >> bit & 1, length + 1
            symbol = CODES.get((length, code))
            if symbol is None: continue
            assert symbol != 256
            out.append(symbol)
            code = length = 0
    assert length < 8 and code == (1 << length) - 1, "padding"
    return bytes(out)


class Decoder:
    """What the client's encoder says; the table's size is the protocol's default."""
    def __init__(self): self.table, self.size, self.most = [], 0, 4096

    def number(self, data, at, bits):
        n = data[at] & (1 << bits) - 1
        at += 1
        if n < (1 << bits) - 1: return n, at
        shift = 0
        while True:
            n += (data[at] & 127) << shift
            shift += 7
            at += 1
            if data[at - 1] < 128: return n, at

    def string(self, data, at):
        packed = data[at] & 128
        n, at = self.number(data, at, 7)
        raw = data[at:at + n]
        assert len(raw) == n
        return (unhuffman(raw) if packed else raw).decode(), at + n

    def entry(self, i): return STATIC[i - 1] if i <= 61 else self.table[i - 62]

    def fit(self):
        while self.size > self.most:
            a, b = self.table.pop()
            self.size -= len(a) + len(b) + 32

    def read(self, data):
        at, out = 0, []
        while at < len(data):
            b = data[at]
            if b & 128:
                i, at = self.number(data, at, 7)
                out.append(self.entry(i))
                continue
            if b & 0xE0 == 0x20:
                self.most, at = self.number(data, at, 5)
                assert self.most <= 4096
                self.fit()
                continue
            keep = b & 0xC0 == 0x40
            i, at = self.number(data, at, 6 if keep else 4)
            if i: name = self.entry(i)[0]
            else: name, at = self.string(data, at)
            value, at = self.string(data, at)
            out.append((name, value))
            if keep:
                self.table.insert(0, (name, value))
                self.size += len(name) + len(value) + 32
                self.fit()
        return out


class Encoder:
    """Literals that go into the dynamic table, and indexes once they are in it."""
    def __init__(self): self.table = []

    @staticmethod
    def number(first, bits, n):
        if n < (1 << bits) - 1: return bytes([first | n])
        out = [first | (1 << bits) - 1]
        n -= (1 << bits) - 1
        while n > 127: out.append(n & 127 | 128); n >>= 7
        return bytes(out + [n])

    def write(self, fields):
        out = b""
        for field in fields:
            if field in self.table: out += self.number(128, 7, 62 + self.table.index(field)); continue
            if field in STATIC: out += self.number(128, 7, 1 + STATIC.index(field)); continue
            out += b"\x40" + b"".join(self.number(0, 7, len(s)) + s.encode() for s in field)
            self.table.insert(0, field)
        return out


def pb(data):
    """A message's fields by number; repeated ones in a list."""
    out, at = {}, 0
    def varint():
        nonlocal at
        n = shift = 0
        while True:
            b = data[at]; at += 1
            n |= (b & 127) << shift; shift += 7
            if b < 128: return n
    while at < len(data):
        key = varint()
        if key & 7 == 0: v = varint()
        elif key & 7 == 1: v = struct.unpack_from("<d", data, at)[0]; at += 8
        elif key & 7 == 2: n = varint(); v = bytes(data[at:at + n]); assert len(v) == n; at += n
        else: raise ValueError("wire type %d" % (key & 7))
        out.setdefault(key >> 3, []).append(v)
    return out


def msg(*fields):
    """(number, int | float | str | bytes)"""
    def varint(n):
        out = b""
        while n > 127: out += bytes([n & 127 | 128]); n >>= 7
        return out + bytes([n])
    out = b""
    for number, v in fields:
        if isinstance(v, float): out += varint(number << 3 | 1) + struct.pack("<d", v)
        elif isinstance(v, int): out += varint(number << 3) + varint(v)
        else:
            v = v.encode() if isinstance(v, str) else v
            out += varint(number << 3 | 2) + varint(len(v)) + v
    return out


def pattern(size, kept={}):
    if size not in kept: kept[size] = bytes((i * i * 31 + i * 7 + size) & 255 for i in range(size))
    return kept[size]


class Gone(Exception): pass


class Stream:
    def __init__(self, line, number, headers):
        self.line, self.number, self.headers = line, number, dict(headers)
        self.window, self.inbox, self.raw = line.initial, asyncio.Queue(), b""
        self.granted, self.trickles, self.begun, self.over = 65535, False, False, False

    async def take(self):
        m = await self.inbox.get()
        if isinstance(m, Exception): raise m
        return m

    def feed(self, data):
        self.raw += data
        while len(self.raw) >= 5:
            assert self.raw[0] == 0, "compressed"
            n = struct.unpack(">I", self.raw[1:5])[0]
            if len(self.raw) < 5 + n: return
            self.inbox.put_nowait(self.raw[5:5 + n])
            self.raw = self.raw[5 + n:]

    def begin(self):
        if self.begun: return
        self.begun = True
        self.line.headers(self.number, [(":status", "200"), ("content-type", "application/grpc"), ("server", "fake")], 0)

    async def data(self, data, chop=16384, pad=False):
        self.begin()
        while data:
            while min(self.window, self.line.window) <= 0 and not self.over:
                self.line.starved += 1
                self.line.opened.clear()
                await self.line.opened.wait()
            if self.over: raise Gone
            padding = random.randrange(1, 40) if pad and min(self.window, self.line.window) > 64 else 0
            extra = padding + 1 if padding else 0
            n = max(1, min(len(data), chop, 16384 - extra, min(self.window, self.line.window) - extra))
            part, data = data[:n], data[n:]
            self.window -= n + extra
            self.line.window -= n + extra
            if padding: self.line.frame(DATA, PADDED, self.number, bytes([padding]) + part + bytes(padding))
            else: self.line.frame(DATA, 0, self.number, part)
            await self.line.writer.drain()

    async def send(self, message, **how): await self.data(b"\0" + struct.pack(">I", len(message)) + message, **how)

    def end(self, status=0, text=""):
        fields = [("grpc-status", str(status))] + ([("grpc-message", text)] if text else [])
        if not self.begun: fields = [(":status", "200"), ("content-type", "application/grpc")] + fields
        self.begun = self.over = True
        self.line.headers(self.number, fields, END_STREAM)


class Line:
    def __init__(self, reader, writer):
        self.reader, self.writer = reader, writer
        self.decoder, self.encoder = Decoder(), Encoder()
        self.streams, self.window, self.initial, self.last = {}, 65535, 65535, 0
        self.opened, self.granted, self.starved, self.mute = asyncio.Event(), 65535, 0, False
        self.tasks = []

    def frame(self, kind, flags, stream, body=b""):
        if not self.mute: self.writer.write(struct.pack(">I", len(body))[1:] + bytes([kind, flags]) + struct.pack(">I", stream) + body)

    def headers(self, stream, fields, flags):
        # Cut in two always: a client has to put HEADERS and CONTINUATION together.
        block = self.encoder.write(fields)
        self.frame(HEADERS, flags, stream, block[:3])
        self.frame(CONTINUATION, END_HEADERS, stream, block[3:])

    async def run(self):
        assert await self.reader.readexactly(len(PREFACE)) == PREFACE
        self.frame(SETTINGS, 0, 0, struct.pack(">HIHI", 3, 100, 4, 65535))
        first, block, whose = True, None, None
        while True:
            head = await self.reader.readexactly(9)
            size, kind, flags, stream = struct.unpack(">I", b"\0" + head[:3])[0], head[3], head[4], struct.unpack(">I", head[5:])[0]
            assert size <= 16384
            body = await self.reader.readexactly(size)
            assert not first or kind == SETTINGS
            assert block is None or kind == CONTINUATION
            first = False
            if kind == SETTINGS and not flags & ACK:
                for i in range(0, size, 6):
                    key, value = struct.unpack_from(">HI", body, i)
                    if key == 4:
                        for s in self.streams.values(): s.window += value - self.initial
                        self.initial = value
                self.frame(SETTINGS, ACK, 0)
            elif kind == PING and not flags & ACK: self.frame(PING, ACK, 0, body)
            elif kind == WINDOW:
                more = struct.unpack(">I", body)[0]
                assert more
                if stream == 0: self.window += more
                elif stream in self.streams: self.streams[stream].window += more
                self.opened.set()
            elif kind == HEADERS:
                assert not flags & PADDED
                block, whose = body[5:] if flags & PRIORITIZED else body, (stream, flags)
            elif kind == CONTINUATION: block += body
            elif kind == DATA:
                s = self.streams[stream]
                self.granted -= size
                s.granted -= size
                assert self.granted >= 0 and s.granted >= 0, "the client went over its window"
                s.feed(body)
                if s.trickles: self.tasks.append(asyncio.ensure_future(self.trickle(s, size)))
                elif size: self.grant(s, size)
                if flags & END_STREAM: s.inbox.put_nowait(EOFError())
            elif kind == RST:
                s = self.streams[stream]
                s.over = True
                s.inbox.put_nowait(Gone())
                self.opened.set()
            if kind in (HEADERS, CONTINUATION) and flags & END_HEADERS:
                number, begun = whose
                assert number > self.last and number % 2
                self.last = number
                s = self.streams[number] = Stream(self, number, self.decoder.read(block))
                block = None
                if begun & END_STREAM: s.inbox.put_nowait(EOFError())
                self.tasks.append(asyncio.ensure_future(self.serve(s)))
            await self.writer.drain()

    def grant(self, s, n):
        self.granted += n
        s.granted += n
        for number in (0, s.number): self.frame(WINDOW, 0, number, struct.pack(">I", n))

    async def trickle(self, s, n):
        while n:
            part = min(n, 3000)
            await asyncio.sleep(0.0005)
            self.grant(s, part)
            n -= part

    async def serve(self, s):
        h = s.headers
        try:
            assert h[":method"] == "POST" and h["te"] == "trailers" and h["content-type"] == "application/grpc", h
            assert h["user-agent"].startswith("OurTaikoPlay")
            # What a client says without a word of its own: a session of 64 hex that ends in 1 is the site's newest.
            if h.get("authorization") not in (TOKEN, "Bearer " + "c" * 63 + "1", "Bearer " + "d" * 63 + "1"): return s.end(16, "AUTH_REQUIRED")
            path = h[":path"].split("/")
            await PATHS.get(path[-1] if path[1].startswith("test") else h[":path"], unknown)(s)
        except (Gone, ConnectionError): pass
        except EOFError: s.end()


async def unknown(s): s.end(12, "unknown%20service%3A " + s.headers[":path"])

async def unary(s):
    m = await s.take()
    try: await s.take()
    except EOFError: pass
    await s.send(m[::-1])
    s.end()

async def deny(s): s.end(14, "AUTH_UNAVAILABLE")

async def many(s):
    """Small messages, several in a frame and some cut across two."""
    n = struct.unpack("<I", await s.take())[0]
    out = b"".join(b"\0" + struct.pack(">I", len(m)) + m for m in (b"%d" % i for i in range(n)))
    await s.data(out, chop=101)
    s.end()

async def big(s):
    size = struct.unpack("<I", await s.take())[0]
    await s.send(pattern(size), pad=True)
    s.end()

async def upload(s):
    s.trickles = True
    m = await s.take()
    await s.send(hashlib.sha256(m).digest())
    s.end()

async def flood(s):
    """As much as the client's window lets out, of messages it does not take; says how much left within a second."""
    count, size = struct.unpack("<II", await s.take())
    started, left, before = time.monotonic(), 0, 0
    for i in range(count):
        await s.send(struct.pack("<I", i) + pattern(size)[4:])
        left += size
        if time.monotonic() - started < 1: before = left
    await s.send(struct.pack("<II", before, s.line.starved))
    s.end()

async def reset(s):
    await s.send(await s.take())
    s.over = True
    s.line.frame(RST, 0, s.number, struct.pack(">I", 11))

async def go_away(s):
    await s.send(await s.take())
    s.line.frame(GOAWAY, 0, 0, struct.pack(">II", s.number, 0) + b"draining")
    for i in range(3):
        await asyncio.sleep(0.05)
        await s.send(b"still %d" % i)
    s.end()

async def go_away_lost(s):
    await s.take()
    s.line.frame(GOAWAY, 0, 0, struct.pack(">II", 0, 0))
    await s.take()

async def cut(s):
    await s.send(await s.take())
    await asyncio.sleep(0.05)
    s.line.writer.transport.abort()

async def mute(s):
    await s.send(await s.take())
    s.line.mute = True
    await s.take()

async def echo(s):
    while True: await s.send(await s.take())

async def duo(s):
    """As much of ourtaiko.duo.v1.Duo as a player alone sees: the numbers are proto/duo.proto's."""
    first = pb(await s.take())
    if 1 not in first: return s.end(9, "the first message was not join")
    join = pb(first[1][0])
    assert join[5] == [1] and join[6] == [1], join
    if s.headers["authorization"] != TOKEN or 3 in join or 4 in join: return await duel(s, join)
    member = msg((1, 1), (2, "user-1"), (3, "名無し"), (5, 1))
    await s.send(msg((1, msg((1, "user-1"), (2, 1), (3, "token"), (4, 1), (6, 15000)))))
    await s.send(msg((2, msg((1, "12345"), (2, 1), (5, 1), (6, 1), (7, member)))))
    batch = 0
    while True:
        m = pb(await s.take())
        if 13 in m: await s.send(msg((8, msg((1, pb(m[13][0])[1][0]), (2, time.clock_gettime(time.CLOCK_MONOTONIC) * 1000 + CLOCK_AHEAD_MS)))))
        elif 9 in m:
            b = pb(m[9][0])
            assert b[2] == [batch + 1], b
            batch += 1
            assert len(b.get(3, [b""])[0]) == 8 * len(b.get(4, [b""])[0])
            await s.send(msg((5, msg((1, b[1][0]), (2, batch)))))
        elif 2 in m:
            await s.send(msg((10, msg((1, "LEFT")))))
            return s.end()

SELECT, SETUP, LOADING, STARTING, PLAYING, RESULT = range(2, 8)
DUELS = {}   # by their number, "" for the one that waits for a quick match
clock_ms = lambda: time.clock_gettime(time.CLOCK_MONOTONIC) * 1000 + CLOCK_AHEAD_MS

class Seat:
    def __init__(self, number, who):
        self.number, self.who, self.token, self.out, self.away = number, who, "%s-%d-%016x" % (who, number, random.getrandbits(64)), None, None
        self.setup, self.ready, self.line = b"", 0, None
        self.clear()
    def clear(self):
        self.prepared = self.loaded = self.finished = self.left = self.again = self.answered = 0
        self.audio, self.flipped, self.digests, self.lead, self.batches, self.finish = b"", b"", None, 0, [], None

class Duel:
    """A room of two as proto/duo.proto has it. In one of a quick match (`breaks`) every connection breaks sooner or later,
    and the way back does not always work at once. One made by its number does what that begins with asks for:
      41  three seconds into a song 2P's connection breaks, and for five seconds there is no way back
      43  2P's breaks as they agree to a start, for six seconds, and the start is never agreed
      44  2P's drum reaches 1P two and a half seconds late
      45  2P's connection breaks for good three seconds into a song"""
    def __init__(self, number, breaks=False):
        self.number, self.breaks, self.seats, self.phase, self.round, self.chooser, self.match, self.completed, self.zero = number, breaks, [None, None], 1, 1, 0, "", 0, 0.0
        self.does, self.shut_until = number[:2], 0.0

    def later(self, sec, what, *of):
        """`what` for this match, unless it is another by then."""
        match = self.match
        asyncio.get_running_loop().call_later(sec, lambda: self.match == match and what(*of))
    def cut(self, seat, sec):
        self.shut_until = time.monotonic() + sec
        if seat.line: seat.line.writer.transport.abort()

    def tell(self, *messages, to=None):
        for seat in self.seats if to is None else [to]:
            if seat and seat.out:
                for m in messages: seat.out.put_nowait(m)

    def room(self):
        now = int(time.time() * 1000)
        fields = [(1, "" if self.breaks else self.number), (2, self.phase), (3, self.round), (4, now + 60000), (5, now), (6, self.chooser + 1)]
        for x in filter(None, self.seats):
            fields.append((7, msg((1, x.number + 1), (2, x.who * 32), (3, "P%d" % (x.number + 1)), (5, int(x.out is not None)), *([(6, x.setup)] if x.setup else []), (7, x.ready),
                                  (8, x.prepared), *([(9, x.flipped)] if x.flipped else []), (10, x.loaded), (11, x.finished), (12, x.left), (13, x.again))))
        if self.phase >= SETUP: fields.append((8, msg((1, SONG["source"]), (2, json.loads(SONG["chart"])["id"]), (3, "Duel"), (5, SONG["chart"])) if SONG else msg((1, "fanmade"), (2, "c" * 32), (3, "Duel"), (5, b"{}"))))
        return msg((2, msg(*fields, (9, self.match if self.phase >= STARTING else ""), (10, self.completed), (11, self.round + 100 if self.phase >= LOADING else 0))))
    def show(self): self.tell(self.room())
    def start(self): return msg((3, msg((1, self.round), (2, self.match), (3, self.zero))))
    def finish(self, seat): return msg((6, msg((1, self.match), *seat.finish)))

    def back(self, code, seat=None, why="for the log"):
        self.round, self.phase, self.match = self.round + 1, SETUP, ""
        for x in filter(None, self.seats): x.clear(); x.ready = 0
        self.tell(msg((9, msg((1, code), (2, why), (3, seat.number + 1 if seat else 0)))))
        self.show()

    def close(self, code, seats=None):
        for x in filter(None, seats or self.seats):
            self.tell(msg((10, msg((1, code)))), None, to=x)
            x.out = None
            self.seats[x.number] = None
        DUELS.pop(self.number, None)

    def lost(self, seat):
        seat.out = None
        self.show()
        def gone():
            if self.seats[seat.number] is seat and not seat.out: self.seats[seat.number] = None; self.close("PARTNER_LEFT")
        seat.away = asyncio.get_running_loop().call_later(15, gone)

    def sit(self, seat, out, resume=None):
        if seat.away: seat.away.cancel()
        if seat.out: self.tell(msg((10, msg((1, "REPLACED")))), None, to=seat)
        seat.out = out
        same = resume is not None and self.match and resume.get(2, [b""])[0].decode() == self.match
        self.tell(msg((1, msg((1, seat.who * 32), (2, seat.number + 1), (3, seat.token), (4, 1), (5, len(seat.batches) if same else 0), (6, 15000)))), to=seat)
        if resume is None and self.phase == 1 and all(self.seats): self.phase = SELECT
        if self.phase >= STARTING and not same or self.phase == STARTING: self.tell(self.start(), to=seat)
        other = self.seats[1 - seat.number]
        if self.phase >= PLAYING and other:
            self.tell(*(msg((4, b)) for b in other.batches[resume.get(3, [0])[0] if same else 0:]), to=seat)
            if other.finish: self.tell(self.finish(other), to=seat)
        self.show()

    def said(self, seat, m):
        kind = next(iter(m))
        x, other = pb(m[kind][0]), self.seats[1 - seat.number]
        ours, phase = x.get(1, [0])[0] == (self.match.encode() if 9 <= kind <= 11 else self.round), self.phase
        if kind == 13: return self.tell(msg((8, msg((1, x[1][0]), (2, clock_ms())))), to=seat)
        if kind == 2:
            self.close("LEFT", [seat])
            return self.close("PARTNER_LEFT")
        if not ours: return
        if kind == 3 and phase == SELECT and seat.number == self.chooser:
            if x[3][0] == b"gone": return self.tell(msg((9, msg((1, "SONG_UNAVAILABLE"), (3, seat.number + 1)))), to=seat)
            self.round, self.phase = self.round + 1, SETUP
            for y in self.seats: y.clear(); y.ready = 0
        elif kind == 4 and phase == SETUP and seat.number == self.chooser: self.phase = SELECT
        elif kind == 5 and phase == SETUP:
            seat.setup, seat.ready = x[2][0], x.get(3, [0])[0]
            if other.ready and seat.ready: self.phase = LOADING
        elif kind == 6 and phase == LOADING:
            if not x.get(2): return self.back("LOAD_FAILED", seat, x.get(3, [b""])[0].decode())
            assert not seat.prepared
            seat.prepared, seat.audio, seat.flipped = 1, x[4][0], x.get(5, [b""])[0]
            if other.prepared and other.audio != seat.audio: return self.back("AUDIO_MISMATCH")
        elif kind == 7 and phase == LOADING:
            assert seat.prepared and other.prepared
            if not x.get(2): return self.back("LOAD_FAILED", seat, x.get(3, [b""])[0].decode())
            seat.loaded, seat.digests, seat.lead = 1, (x[4], x[5]), x[6][0]
            if other.loaded:
                if other.digests != seat.digests: return self.back("CHART_MISMATCH")
                self.phase, self.match, self.zero = STARTING, "%032x" % random.getrandbits(128), clock_ms() + max(3500, seat.lead, other.lead)
                self.tell(self.start())
                round = self.round
                asyncio.get_running_loop().call_later(3, lambda: (self.round, self.phase) == (round, STARTING) and self.back("START_VOIDED"))
        elif kind == 8 and phase == STARTING and x[2][0].decode() == self.match:
            if not x.get(3): return self.back("START_VOIDED", seat)
            seat.answered = 1
            if self.does == "43":
                if seat.number == 1: self.cut(seat, 6)
                return
            if not other.answered: return
            self.phase = PLAYING
            if self.does in ("41", "45"): self.later(3, self.cut, self.seats[1], 5 if self.does == "41" else 1e9)
        elif kind == 9 and phase >= PLAYING:
            assert len(x.get(3, [b""])[0]) == 8 * len(x.get(4, [b""])[0]) <= 2048
            if x[2][0] == len(seat.batches) + 1:
                assert not seat.finish
                seat.batches.append(m[9][0])
                if self.does == "44" and seat.number == 1: self.later(2.5, lambda: self.tell(msg((4, m[9][0])), to=other))
                else: self.tell(msg((4, m[9][0])), to=other)
            return self.tell(msg((5, msg((1, self.match), (2, len(seat.batches))))), to=seat)
        elif kind == 10 and phase >= PLAYING and x.get(2, [0])[0] <= len(seat.batches):
            self.tell(msg((7, msg((1, self.match)))), to=seat)
            if seat.finish: return
            seat.finished, seat.finish = 1, [(n, x[n][0]) for n in (2, 3, 4) if n in x]
            if self.does == "44" and seat.number == 1: self.later(2.5, lambda: self.tell(self.finish(seat), to=other))
            else: self.tell(self.finish(seat), to=other)
            if other.finished or other.left: self.phase, self.completed, self.chooser = RESULT, self.completed + 1, 1 - self.chooser
        elif kind == 11 and phase == PLAYING:
            seat.left = 1
            if other.finished or other.left: self.phase, self.completed, self.chooser = RESULT, self.completed + 1, 1 - self.chooser
        elif kind == 12 and phase == RESULT:
            seat.again = x.get(2, [0])[0]
            if other.again and seat.again:
                self.phase, self.match = SELECT, ""
                for y in self.seats: y.clear()
        else: return
        self.show()

async def duel(s, join):
    who = s.headers["authorization"][7]
    async def refused(code): await s.send(msg((10, msg((1, code))))); s.end()
    number, seat, resume = join.get(3, [b""])[0].decode(), None, None
    if number == "20001": return s.end(8, "SERVER_FULL")
    if number == "20002": return await refused("ROOM_NOT_FOUND")
    if number == "20003": return await refused("UPDATE_REQUIRED")
    if number == "20004": await s.take(); return await refused("LEFT")  # says nothing until it is left
    if 4 in join:
        resume = pb(join[4][0])
        for room in DUELS.values():
            for x in filter(None, room.seats):
                if x.token.encode() == resume[1][0]: here, seat = room, x
        if not seat: return await refused("RESUME_REFUSED")
        if here.breaks and random.random() < .4 or time.monotonic() < here.shut_until: return s.line.writer.transport.abort()
    else:
        if 1 in join:
            here = DUELS.pop("", None)
            if not here: here = DUELS[""] = Duel("q%d" % random.getrandbits(40), True)
            else: DUELS[here.number] = here
        elif 2 in join: here = Duel("%05d" % random.randrange(50000, 60000)); DUELS[here.number] = here
        else:
            here = DUELS.get(number) or (DUELS.setdefault(number, Duel(number)) if number.startswith("4") else None)
            if not here: return await refused("ROOM_NOT_FOUND")
            if all(here.seats): return await refused("ROOM_FULL")
            if any(x and x.who == who for x in here.seats): return await refused("SAME_ACCOUNT")
        seat = Seat(0 if here.seats[0] is None else 1, who)
        here.seats[seat.number] = seat
    out = asyncio.Queue()
    seat.line = s.line
    async def write():
        while True:
            m = await out.get()
            if m is None: return s.end()
            await s.send(m)
    writing = asyncio.ensure_future(write())
    if here.breaks: asyncio.get_running_loop().call_later(random.uniform(1.5, 7), s.line.writer.transport.abort)
    here.sit(seat, out, resume)
    try:
        while True:
            m = pb(await s.take())
            if seat.out is not out: break
            here.said(seat, m)
            if seat.out is not out: break
        await writing
    finally:
        writing.cancel()
        if seat.out is out: here.lost(seat)

ME, OTHERS = "a" * 32, [c * 32 for c in "bcde"]
JOINS = {}  # by a room's number: how many came to it
LISTENER = {}
KEPT = {}  # of rounds(), by the number: since when its first play goes on, and what the player said last
SONG = {}  # of rounds() and duel(): the source, and a chart as its API describes it

async def restart(away=1):
    LISTENER["server"].close()
    await asyncio.sleep(away)
    LISTENER["server"] = await LISTENER["start"]()

async def rounds(s, number):
    """Rounds of five on the chart of --song, for a script: the room goes through its phases by itself as soon as it
    knows what it waits for of the player, and the four others play. In 10032 the song and the courses are chosen first,
    and whatever the player picks the draw is the chart's. In 10033 nobody can be reached for five seconds in the middle
    of the first play, and whoever joins again is in it still."""
    chart = {"duration": 40, **json.loads(SONG["chart"])}  # not every list gives one
    now, names = lambda: int(time.time() * 1000), ["P0", "Katsu", "\u4e09\u90ce", "Shiro", "Goro"]
    chooses, picked, ready = number == "10032", set(), set()
    everyone, courses = [ME] + OTHERS, ["Oni", "Normal", "Oni", "Oni", "Normal"]
    heard = asyncio.Queue()
    async def listen():
        while True:
            m = pb(await s.take())
            kind = next(iter(m))
            if kind == 2: await s.send(msg((8, msg((1, "LEFT"))))); s.end(); await heard.put((2, {})); return
            if kind == 12: await s.send(msg((6, msg((1, pb(m[12][0])[1][0]), (2, now())))))
            elif kind == 11: await s.send(msg((5, msg((1, ME), (2, pb(m[11][0]).get(1, [0])[0])))))
            else: await heard.put((kind, pb(m[kind][0]) if m[kind][0] else {}))
    listens = asyncio.ensure_future(listen())
    s.line.tasks.append(listens)
    async def until(kind, sec):
        by = time.time() + sec
        while time.time() < by:
            try: got, m = await asyncio.wait_for(heard.get(), by - time.time())
            except asyncio.TimeoutError: break
            if got == 2: raise Gone()
            if got == kind: return m
    def room(phase, round, left=0, loaded=(), more=()):
        fields = [(1, number), (3, phase), (4, now() + left if left else 0), (5, now()), (6, ME)]
        for i, who in enumerate(everyone):
            fields.append((7, msg((1, who), (2, names[i]), (4, i), (5, 1), (6, int(i in picked)), *([(7, SONG["source"]), (8, chart["id"])] if i in picked and phase > 2 else []),
                                  (9, courses[i] if phase > 3 else ""), (10, int(i in ready)), (11, int(i in loaded)), (12, int(phase in (5, 6))), (14, int(phase == 7 and who == ME)))))
        return msg((2, msg(*fields, (8, 5), (9, round), *more, *([(11, OTHERS[0])] if picked and phase > 2 else []), (13, 2))))
    song = (10, msg((1, SONG["source"]), (2, chart["id"]), (3, chart["title"]), *((5, msg((1, d["course"]), (2, d["level"]))) for d in chart["difficulties"]), (6, SONG["chart"])))
    kept = KEPT.pop(number, None)  # the play that the player was in
    try:
        await s.send(msg((1, msg((1, ME), (2, "P0"), (3, 2)))))
        if not kept: await s.send(room(1, 0))
        for round in 1, 2, 3:
            if not kept: await asyncio.sleep(3)
            if chooses:
                picked, ready = {1, 3}, set()
                await s.send(room(2, round, 90000))
                if await until(5, 90) is None: return s.end(4, "never picked")
                picked = set(range(5))
                await s.send(room(2, round, 60000))
                await asyncio.sleep(1)
                await s.send(room(3, round, 6000, (), [song]))
                await asyncio.sleep(6)
                await s.send(room(4, round, 60000, (), [song]))
                got = 0
                while got != 7:  # ready
                    got, m = await asyncio.wait_for(heard.get(), 60)
                    if got == 2: raise Gone()
                    if got == 6: courses[0] = m[1][0].decode()
                ready = set(range(5))
                await s.send(room(4, round, 60000, (), [song]))
                await asyncio.sleep(1)
            if not kept:
                await s.send(room(5, round, 60000, (1, 3), [song]))
                if await until(8, 60) is None: return s.end(4, "never loaded")
                await s.send(room(5, round, 40000, (0, 1, 3), [song]))
                await asyncio.sleep(3)
                await s.send(msg((3, msg((1, round)))))
            await s.send(room(6, round, 0, range(5), [song]))
            (began, mine), end, again, kept = kept or (time.time(), {}), None, kept, None
            while end is None and time.time() - began < chart["duration"] + 30:
                at = min((time.time() - began) / chart["duration"], 1)
                while not heard.empty():
                    kind, m = heard.get_nowait()
                    if kind == 2: raise Gone()
                    if kind == 9: mine = m
                    if kind == 10: end = m
                if number == "10033" and round == 1 and not again and time.time() - began > 6:
                    KEPT[number] = began, mine
                    LISTENER["again"] = asyncio.ensure_future(restart(5))
                    return s.line.writer.transport.abort()
                plays = [msg(*((k, v[0]) for k, v in sorted(mine.items())))] + [msg((1, int(at * (900000 - 1000 * i) * (1 + 0.1 * ((i + int(at * 12)) % 3)))), (2, int(at * 200) % (40 + 30 * i)), (8, int(at * 10000 / i ** 0.3))) for i in (1, 2, 3, 4)]
                await s.send(msg((4, b"".join(msg((1, msg((1, who), (2, plays[i]), (3, int(not (i == 3 and 0.3 < at < 0.6))), (4, int(at == 1 and i > 0))))) for i, who in enumerate(everyone)))))
                await asyncio.sleep(0.25)
            await asyncio.sleep(1)
            mine = pb(end[1][0]) if end and 1 in end else {}
            score = mine.get(1, [0])[0]
            rows = [(3, msg((1, who), (2, names[i]), (3, courses[i]), (4, 6), (5, msg((1, 1010000 - 50000 * i), (3, 200 - i), (4, 180), (5, 20), (6, i), (7, 30))), (6, i), (7, {1: 3, 2: 2}.get(i, 1)), (8, int(i < 4)), (9, int(i == 4)), (10, int(i == 1)), (12, i)))
                    for i, who in enumerate(everyone) if i]
            rows.append((3, msg((1, ME), (2, names[0]), (3, courses[0]), (4, 6), (5, msg(*((k, v[0]) for k, v in sorted(mine.items())))), (6, 5), (8, (end or {}).get(2, [0])[0]), (12, 0))))
            result = (12, msg((1, round), (2, score + 3540000), *rows, (4, SONG["source"]), (5, chart["id"]), (6, chart["title"])))
            await s.send(room(7, round, 30000, range(5), [song, result]))
            await until(14, 60)
            await asyncio.sleep(4)
            await s.send(msg((5, msg((1, OTHERS[0]), (2, 15)))))
            await asyncio.sleep(4)
            picked, ready = set(), set()
            await s.send(room(1, round, 0, (), [result]))
        while True: await until(0, 60)
    except Gone: pass

ROUNDS = {}  # by a room's number, in this order: what its round does; the phase it has got to
ROUNDS.update({"10020": 0, "10021": 0, "10022": 0})

async def a_round(s, number, count):
    """A round up to its loading, for a script on the console: 10020 with a pick that may be taken back, 10021 where
    time runs out, 10022 where the line is lost in the course phase. The song is in no library."""
    chart = "e" * 32
    course = lambda id, name, level, mark, branching: {"id": id, "chartHash": "v2:" + mark * 64, "course": name, "side": "single", "level": level, "maker": "", "branching": branching}
    json_of = json.dumps({"id": chart, "numberId": 7, "title": "Room Song", "subtitle": "Together", "maker": "m", "titleTranslations": {"zh": "房间歌"}, "subtitleTranslations": {}, "bpm": 240, "offset": -1.5,
                          "demoStart": 3, "audioHash": "a" * 64, "categoryIds": [], "uploader": {"id": 1}, "difficulties": [course(11, "Normal", 4, "e", False), course(12, "Oni", 8, "f", True)]}).encode()
    song = msg((1, "fanmade"), (2, chart), (3, "Room Song"), (5, msg((1, "Normal"), (2, 4))), (5, msg((1, "Oni"), (2, 8))), (6, json_of))
    names = ["Don", "Katsu", "三郎"]
    me = {"picked": 0, "chart": "", "course": "Oni", "ready": 0}

    async def tell(phase, left, others=False):
        ROUNDS[number] = phase
        now = int(time.time() * 1000)
        fields = [(1, number), (2, 0), (3, phase), (4, now + int(left * 1000) if left else 0), (5, now), (6, ME)]
        for i, who in enumerate([ME] + OTHERS[:2]):
            picked = me["picked"] if not i else int(others or phase > 2)
            chart_of = "" if phase < 3 else me["chart"] if not i else chart if i == 1 else ""
            fields.append((7, msg((1, who), (2, names[i]), (4, i), (5, 1), (6, picked), *([(7, "fanmade"), (8, chart_of)] if chart_of else []),
                                  (9, me["course"] if not i else "Oni" if phase > 3 else ""), (10, me["ready"] if not i else int(others and phase > 3)), (12, int(phase > 4)))))
        await s.send(msg((2, msg(*fields, (8, 5), (9, 1), *([(10, song), (11, OTHERS[0])] if phase > 2 else []), (13, 2)))))

    async def heard(until):  # the next message but pings, None once it is `until`
        while (left := until - time.monotonic()) > 0:
            try: m = pb(await asyncio.wait_for(s.take(), left))
            except asyncio.TimeoutError: return None
            if 12 in m: await s.send(msg((6, msg((1, pb(m[12][0])[1][0]), (2, int(time.time() * 1000))))))
            elif 11 in m: await s.send(msg((5, msg((1, ME), (2, pb(m[11][0]).get(1, [0])[0])))))
            elif 2 in m: await s.send(msg((8, msg((1, "LEFT"), (2, "for the log"))))); s.end(); return "left"
            else: return m
        return None

    if ROUNDS[number] < 4:
        await tell(2, 14 if number == "10021" else 90)
        end = time.monotonic() + (14 if number == "10021" else 90)
        others = False
        while (m := await heard(end)) is not None:
            if m == "left": return
            if 5 in m:
                pick = pb(m[5][0])
                me["picked"], me["chart"] = 1, pick.get(2, [b""])[0].decode()
                await s.send(msg((5, msg((1, OTHERS[0]), (2, 3)))))
                end = time.monotonic() + (9 if number == "10020" else 4)  # time to take it back
                others = True
            elif 15 in m: me["picked"], me["chart"], end = 0, "", time.monotonic() + 60
            await tell(2, 41 if others else 14, others)
        await tell(3, 6)
        if await heard(time.monotonic() + 6) == "left": return
    await tell(4, 60)
    if number == "10022" and count == 1:
        await heard(time.monotonic() + 6)
        return s.line.writer.transport.abort()
    end = time.monotonic() + 60
    while (m := await heard(end)) is not None:
        if m == "left": return
        if 6 in m: me["course"] = pb(m[6][0])[1][0].decode()
        elif 7 in m:
            me["ready"] = 1
            end = time.monotonic() + 5
        await tell(4, 30, bool(me["ready"]))
    await tell(5, 30, True)
    m = await heard(time.monotonic() + 30)
    if m == "left": return
    print("SERVER: %s loaded:" % number, m, file=sys.stderr, flush=True)
    ROUNDS[number] = 0
    me.update(picked=0, chart="", ready=0)
    await tell(1, 0)
    while await heard(time.monotonic() + 600) != "left": pass

async def rooms(s):
    """As much of ourtaiko.multiplay.v1.MultiEnso as one player sees, by multiplay.proto's numbers. What happens in a
    room is in its number."""
    first = pb(await s.take())
    if 1 not in first: return s.end(9, "the first message was not join")
    join = pb(first[1][0])
    assert len(join) == 2 and len([k for k in join if k in (1, 2, 3)]) == 1 and 4 in join, join
    number = join[3][0].decode() if 3 in join else "48213"
    count = JOINS[number] = JOINS.get(number, 0) + 1
    if number in ("10031", "10032", "10033"): return await rounds(s, number)
    now = lambda: int(time.time() * 1000)

    def room(phase=1, round=0, members=1, clock=0, song=b"", left=0):
        fields = [(1, number), (2, int(1 in join)), (3, phase), (4, now() + left if left else 0), (5, clock or now()), (6, ME)]
        for i, who in enumerate([ME] + OTHERS[:members - 1]):
            fields.append((7, msg((1, who), (2, "P%d" % i), *([(3, "https://avatars.invalid/%d.png" % i)] if members > 1 else []), (4, i), (5, 1), (9, "Oni" if phase > 3 else ""), (12, int(phase == 6)))))
        return msg((2, msg(*fields, (8, 5), (9, round), *([(10, song)] if song else []), (13, 2))))
    async def closed(code):
        await s.send(msg((8, msg((1, code), (2, "for the log")))))
        s.end()

    if join[4] != [2]: return await closed("UPDATE_REQUIRED")
    for refused, code in ("10001", "ROOM_FULL"), ("10002", "ROOM_NOT_FOUND"), ("10003", "ROOM_BUSY"), ("10004", "UPDATE_REQUIRED"):
        if number == refused: return await closed(code)
    if number == "10010": await s.take(); return await closed("LEFT")          # says nothing until it is left
    if number == "10005" and count in (2, 3): return s.line.writer.transport.abort()  # lost, and twice more on the way back
    if number == "10014" and count % 7 != 1: return s.line.writer.transport.abort()   # lost for good
    if number == "10011" and count > 1: return await closed("ROOM_NOT_FOUND")
    await s.send(msg((1, msg((1, ME), (2, "P0"), (3, 2)))))
    await s.send(room())
    if number in ("10005", "10011") and count == 1 or number == "10014":
        await asyncio.sleep(0.05)
        return s.line.writer.transport.abort()
    if number in ("10006", "10016") and count == 1:  # the server starts anew: away for a second, or five, on the same port
        await asyncio.sleep(0.05)
        LISTENER["again"] = asyncio.ensure_future(restart(5 if number == "10016" else 1))  # the line's own tasks end with it
        return s.line.writer.transport.abort()
    if number == "10007":  # out of their order, and twice
        late = now()
        status = msg((4, b"".join(msg((1, msg((1, who), (2, msg((1, 1000 + i))), (3, 1)))) for i, who in enumerate([ME] + OTHERS))))
        for m in (msg((3, msg((1, 3)))), msg((5, msg((1, OTHERS[0]), (2, 4)))), room(6, 3, 5, late), room(6, 3, 5, late), msg((3, msg((1, 3)))), status, status,
                  room(5, 3, 5, late - 5000), room(6, 3, 5, late, left=30000)): await s.send(m)
    if number == "10008" and count == 1: await s.send(room(4, 1, song=msg((1, "fanmade"), (2, "c" * 32), (6, pattern((1 << 20) + 1)))))  # over 1 MB
    if number == "10009" and count == 1: await s.send(b"\x12\x7f\x0a")
    if number == "10012": await s.send(room(4, 1, song=msg((1, "fanmade"), (2, "c" * 32), (3, "Large"), (6, pattern(900000)))))  # as large as may be
    if number in ROUNDS: return await a_round(s, number, count)
    answers = {3: "NOT_HOST", 5: "SOURCE_OFFLINE", 13: "NOT_IN_ROOM"}
    while True:
        m = pb(await s.take())
        kind = next(iter(m))
        if kind == 2: return await closed("LEFT")
        if kind == 12: await s.send(msg((6, msg((1, pb(m[12][0])[1][0]), (2, now())))))
        elif kind == 14 and number == "10013": return await closed("KICKED")
        elif kind == 11 and number == "10015": return await closed("KICKED")  # for a script, which can send a stamp
        elif kind == 11: await s.send(msg((5, msg((1, ME), (2, pb(m[11][0]).get(1, [0])[0])))))
        elif kind in answers: await s.send(msg((7, msg((1, answers[kind])))))

PATHS = {"Unary": unary, "Deny": deny, "Many": many, "Big": big, "Upload": upload, "Flood": flood, "Reset": reset, "GoAway": go_away,
         "GoAwayLost": go_away_lost, "Cut": cut, "Mute": mute, "Echo": echo, "/ourtaiko.duo.v1.Duo/Connect": duo, "/ourtaiko.multiplay.v1.MultiEnso/Connect": rooms}


async def main():
    p = argparse.ArgumentParser()
    p.add_argument("--tls", nargs=2)
    p.add_argument("--alpn", default="h2")
    p.add_argument("--port", type=int, default=0)
    p.add_argument("--song", nargs=2, metavar=("SOURCE", "CHART.json"))
    a = p.parse_args()
    if a.song: SONG["source"], SONG["chart"] = a.song[0], open(a.song[1], "rb").read()
    context = None
    if a.tls:
        context = ssl.SSLContext(ssl.PROTOCOL_TLS_SERVER)
        context.load_cert_chain(*a.tls)
        context.set_alpn_protocols([a.alpn])

    async def on(reader, writer):
        line = Line(reader, writer)
        try: await line.run()
        except (asyncio.IncompleteReadError, ConnectionError, ssl.SSLError): pass
        except AssertionError as error: print("SERVER: the client broke the protocol:", repr(error), file=sys.stderr, flush=True); raise
        finally:
            for t in line.tasks:
                if t.done() and not t.cancelled() and t.exception(): print("SERVER:", repr(t.exception()), file=sys.stderr, flush=True)
                t.cancel()
            writer.close()

    server = await asyncio.start_server(on, "127.0.0.1", a.port, ssl=context)
    port = server.sockets[0].getsockname()[1]
    LISTENER["server"], LISTENER["start"] = server, lambda: asyncio.start_server(on, "127.0.0.1", port, ssl=context)
    print(port, flush=True)
    await asyncio.Event().wait()

try: asyncio.run(main())
except KeyboardInterrupt: pass
