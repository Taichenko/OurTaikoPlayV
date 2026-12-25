#!/usr/bin/env python3
"""Upstream's chart reader (TJAParser v0.24.0) written out again in Python, for telling where the port's differs.

  tja_upstream.py <TJAParser checkout>                        is this copy right? against the 644 digests upstream pins
  tja_upstream.py <TJAParser checkout> <chart_digest_test> [charts...]
                                                              then the port against it: the canonical text, the digest

It follows Runtime/*.cs line by line and shares nothing with port/src/tja. Fixtures/corpus.golden has a digest of
everything upstream reads from 642 files, most of them made by ChartCorpus.cs, whose generator is here too: when all
agree, this copy may speak for upstream where no .NET is at hand. The port reads all of them alike since
round 47; docs/pc28/README.md has what differed, and what still does.
"""
import hashlib, math, os, re, struct, subprocess, sys, tempfile
from fractions import Fraction

INF = math.inf
COURSES = ["Easy", "Normal", "Hard", "Oni", "Edit"]
ROUTES = ["Normal", "Expert", "Master"]
MODES = ["Normal", "BMScroll", "HBScroll"]
CONDITIONS = ["Accuracy", "Drumroll", "Score", "PercentPerfect", "JudgePerfect", "JudgeGood", "JudgeBad", "BalloonHits", "None"]
WHITE = "".join(map(chr, [*range(9, 14), 32, 0x85, 0xA0, 0x1680, *range(0x2000, 0x200B), 0x2028, 0x2029, 0x202F, 0x205F, 0x3000]))
DON, KA, BIGDON, BIGKA, ROLL, BIGROLL, BALLOON, KUSUDAMA, MINE, ADLIB, KADON = 1, 2, 3, 4, 5, 6, 7, 9, 12, 15, 16
KINDS = {1, 2, 3, 4, 5, 6, 7, 9, 12, 15, 16}


class Refused(Exception):
    """An exception of upstream's, by its type's name."""
    def __init__(self, message, kind="FormatException"): super().__init__(message); self.kind = kind


# ---- .NET's numbers ----

def N(v):
    """double.ToString("R"): the shortest that reads back, plain up to 15 digits or as many as it has."""
    if v != v: return "nan"
    if v in (INF, -INF): return "inf" if v > 0 else "-inf"
    if v == 0: return "0"
    sign, digits, exponent = re.fullmatch(r"(-?)(\d(?:\.\d+)?)e([+-]\d+)", shortest(v)).groups()
    digits, exponent = digits.replace(".", ""), int(exponent) + 1
    if exponent > max(15, len(digits)) or exponent < -3:
        return "%s%s%sE%s%02d" % (sign, digits[0], "." + digits[1:] if len(digits) > 1 else "", "-" if exponent < 1 else "+", abs(exponent - 1))
    if exponent <= 0: return sign + "0." + "0" * -exponent + digits
    return sign + (digits + "0" * (exponent - len(digits)) if exponent >= len(digits) else digits[:exponent] + "." + digits[exponent:])


def shortest(v):
    digits = len(re.sub(r"e.*|[-.]", "", repr(v)).strip("0")) or 1
    return "%.*e" % (digits - 1, v)


def away(v):
    """Math.Round(v, MidpointRounding.AwayFromZero)"""
    if v != v or abs(v) >= 2 ** 52: return v
    t = float(math.trunc(v))
    return t + math.copysign(1, v) if abs(v - t) >= 0.5 else t


def rounded(v, digits):
    """Math.Round(v, digits): halves to even, after a multiplication."""
    if v != v or abs(v) >= 1e16: return v
    v *= 10.0 ** digits
    if abs(v) < 2 ** 52: v = float(round(v))
    return v / 10.0 ** digits


def on_grid(ms): return away(ms * 1000) / 1e6
def millis(seconds): return away(seconds * 1e6) / 1000.0
def whole_ms(seconds): return math.trunc(rounded(seconds * 1000, 6))
def trim(s): return s.strip(WHITE)
def normalized(s): return trim(s).rstrip(", ").replace(",", ".")
def as_float(v):
    try: return struct.unpack("f", struct.pack("f", v))[0]
    except OverflowError: return math.copysign(INF, v)


def double(s):
    """double.TryParse, NumberStyles.Float, invariant"""
    s = s.strip("\t\n\v\f\r ")
    if re.fullmatch(r"[+-]?(\d+\.?\d*|\.\d+)([eE][+-]?\d+)?", s, re.A): return float(s)
    if re.fullmatch(r"[+-]?infinity", s, re.I): return -INF if s[0] == "-" else INF
    return math.nan if re.fullmatch(r"[+-]?nan", s, re.I) else None


def number(s): return double(normalized(s))
def number_or_throw(s):
    v = number(s)
    if v is None: raise Refused("The input string '%s' was not in a correct format." % normalized(s))
    return v


def whole(s):
    """int.TryParse, NumberStyles.Integer"""
    s = s.strip("\t\n\v\f\r ")
    if not re.fullmatch(r"[+-]?\d+", s, re.A): return None
    return int(s) if -2 ** 31 <= int(s) < 2 ** 31 else None


def fraction(s):
    """TjaFraction.TryParse: to forty places, halves away from zero"""
    m = re.fullmatch(r"([+-]?)(\d*)(?:\.(\d*))?(?:[eE]([+-]?\d+))?", normalized(s), re.A)
    if not m or not (m[2] or m[3]): return None
    digits, scale = int(m[2] + (m[3] or "")), len(m[3] or "") - int(m[4] or 0)
    if not digits: return Fraction(0)
    if scale < 0: return None if -scale > 400 else Fraction((-1 if m[1] == "-" else 1) * digits * 10 ** -scale)
    if scale > 40:
        if scale - 40 > len(m[1] + m[2] + (m[3] or "")): return Fraction(0)
        unit = 10 ** (scale - 40)
        digits, scale = (digits * 2 + unit) // (2 * unit), 40
    return Fraction((-1 if m[1] == "-" else 1) * digits, 10 ** scale)


# ---- TjaLines.cs ----

def lines_of(text):
    """(kind, text, key, value, implicit, line)"""
    text = text.lstrip("\ufeff")
    inside, comment, n, last = False, False, 0, 0
    for raw in re.split(r"\r\n|\r|\n", text):
        n += 1
        if comment or "/" in raw:
            kept, i = "", 0
            while i < len(raw):
                if comment:
                    close = raw.find("*/", i)
                    if close < 0: break
                    comment, kept, i = False, kept + " ", close + 2
                    continue
                line, block = raw.find("//", i), raw.find("/*", i)
                if block < 0 or 0 <= line < block:
                    kept += raw[i:] if line < 0 else raw[i:line]
                    break
                kept, comment, i = kept + raw[i:block], True, block + 2
            raw = kept
        s = trim(raw)
        last = n
        if not s: continue
        start = s[:6].upper() == "#START" and not re.match(r"[A-Za-z]", s[6:7])
        if inside and (start or re.match(r"(?i:COURSE)\s*:", s)):
            inside = False
            yield "end", "#END", None, None, True, n
        if start:
            inside = True
            yield "start", s, None, trim(s[6:]).upper(), False, n
        elif s.upper() == "#END":
            inside = False
            yield "end", s, None, None, False, n
        elif inside: yield "body", s, None, None, False, n
        elif ":" in s:
            key, value = s.split(":", 1)
            yield "header", s, trim(key).upper(), trim(value), False, n
        else: yield "other", s, None, None, False, n
    if inside: yield "end", "#END", None, None, True, last


def difficulty_of(course):
    v = trim(course).split("_")[0]
    n = whole(v)
    if n is not None: return n if 0 <= n < 5 else None
    if v.lower() == "ura": return 4
    return next((i for i, c in enumerate(COURSES) if v.lower() == c.lower()), None)


def side_of(player): return {"P1": "p1", "P2": "p2"}.get(player, "single")


def note_value(c):
    v = "0123456789ABCDEFGHIJKLMNOPQRSTUVWXYZ".find(c)
    return v - 10 + BIGDON if v in (10, 11) else v


def has_note(line):
    i = 0
    while i < len(line):
        if line[i] == "[":
            i = line.find("]", i)
            if i < 0: return False
        elif note_value(line[i]) in KINDS: return True
        i += 1
    return False


LOCALES = {"EN": "en", "JA": "ja", "JP": "ja", "KO": "ko", "ZH": "zh", "CN": "zh", "ZH_CN": "zh", "ZH-CN": "zh", "TW": "zh_tw", "ZH_TW": "zh_tw", "ZH-TW": "zh_tw"}


class Info:
    """SongInfo.Read"""
    def __init__(self, text):
        if not trim(text): raise Refused("The TJA chart is empty.")
        lines = list(lines_of(text))
        for kind, _, key, value, _, line in lines:
            if kind == "header" and key == "COURSE" and difficulty_of(value) is None: raise Refused("Unsupported COURSE '%s' (line %d)." % (value, line))
        self.titles, self.subtitles, self.designers, self.blocks = {}, {}, {}, []
        self.genre = self.maker = self.wave = self.movie = ""
        self.bpm, self.offset, self.demo, self.movie_offset = 120.0, 0.0, 0.0, 0.0
        course, style, level, block = "Oni", "", 0, None
        for kind, s, key, value, _, line in lines:
            if kind == "start":
                if value not in ("", "P1", "P2"): raise Refused("#START takes P1 or P2, not '%s' (line %d)." % (value, line))
                d, side = difficulty_of(course), side_of(value)
                twice = next((b for b in self.blocks if b["d"] == d and b["side"] == side), None)
                if twice: raise Refused("%s/%s is written twice (lines %d and %d)." % (COURSES[d], side, twice["line"], line))
                block = dict(line=line, course=course, d=d, side=side, player=value, style=style, level=level, branching=False, notes=False)
                self.blocks.append(block)
            elif kind == "end": block = None
            elif kind == "body":
                if s[:12].upper() == "#BRANCHSTART": block["branching"] = True
                elif s[0] != "#" and has_note(s): block["notes"] = True
            elif kind != "header": pass
            elif key == "TITLE": self.titles["origin"] = value
            elif key == "SUBTITLE": self.subtitles["origin"] = value
            elif key == "GENRE": self.genre = value
            elif key == "MAKER": self.maker = value
            elif key == "WAVE": self.wave = value
            elif key == "BGMOVIE": self.movie = value
            elif key == "MOVIEOFFSET": self.movie_offset = self.get(value, 0.0)
            elif key == "BPM": self.bpm = self.get(value, self.bpm)
            elif key == "OFFSET": self.offset = self.get(value, 0.0)
            elif key == "DEMOSTART": self.demo = self.get(value, 0.0)
            elif key == "COURSE": course, level, style = value, 0, ""
            elif key == "LEVEL": level = to_int(self.get(value, 0.0))
            elif key == "STYLE": style = value
            elif re.fullmatch("NOTESDESIGNER[0-4]", key): self.designers[COURSES[int(key[-1])]] = value
            elif key not in ("PREIMAGE", "BGIMAGE", "SCENEPRESET", "LYRICS", "LYRICFILE"):
                for prefix, to in ("SUBTITLE", self.subtitles), ("TITLE", self.titles):
                    if key.startswith(prefix):
                        if key[len(prefix):] in LOCALES: to[LOCALES[key[len(prefix):]]] = value
                        break
        for b in self.blocks: b["maker"] = self.designers.get(COURSES[b["d"]]) or self.maker

    @staticmethod
    def get(value, other):
        v = number(value)
        return other if v is None else v


def to_int(v): return math.trunc(v) if abs(v) < 2 ** 31 else -2 ** 31


# ---- TjaParser.cs ----

def scroll(value):
    grow = lambda s: re.sub(r"(?i)inf(?:inity)?", "Infinity", s)
    if "i" not in value:
        v = number(grow(value))
        return None if v is None else (v, 0.0)
    parts = re.split(r"(?i)(?<=[^e\s])\s*(?=[+-])|(?<=[^e\s])\s+(?=[^e\s])", value)
    out, first = [0.0, 0.0], int(parts[0].endswith("i"))
    for k in range(min(2 - first, len(parts))):
        part = grow(parts[k]).replace(" ", "")
        if first + k == 1 and part.endswith("i"):
            part = part.rstrip("i")
            if not part or part[-1] in "+-": part += "1"
        out[first + k] = double(part)
        if out[first + k] is None: return None
    return tuple(out)


class Cursor:
    """TimingState"""
    def __init__(self, bpm, mode):
        self.ms = self.beat = self.clock16 = 0.0
        self.bpm, self.measure, self.sx, self.sy, self.mode = bpm, 1.0, 1.0, 0.0, mode
        self.show = self.move_at = INF
        self.barline, self.gogo = True, False
        self.start, self.lost, self.run_whole = [0.0] * 3, [0.0] * 3, [0.0] * 3
        self.run_bpm = self.run_measure = 0.0
        self.run_slots = self.run_count = 0
        self.score_time, self.score_measure, self.score_micros = Fraction(0), Fraction(1), Fraction(500000)

    def copy(self):
        c = Cursor.__new__(Cursor)
        c.__dict__ = {k: list(v) if isinstance(v, list) else v for k, v in self.__dict__.items()}
        return c

    def score_bpm(self, bpm): self.score_micros = Fraction(math.floor(60000000 / bpm + Fraction(1, 2)))
    def part(self, i): return self.run_whole[i] if self.run_count == self.run_slots else self.run_whole[i] * self.run_count / self.run_slots
    def sum(self, i, x):
        s, y = self.start[i], x + self.lost[i]
        t = s + y
        b = t - s
        a = t - b
        return t, (s - a) + (y - b)

    def end(self):
        if not self.run_count: return
        for i in range(3): self.start[i], self.lost[i] = self.sum(i, self.part(i))
        self.run_count = 0

    def whole(self): return [15000.0 / self.bpm * self.measure * 16.0, 4 * self.measure, self.measure * 16.0]
    def step(self, slots):
        self.score_time += self.score_micros * self.score_measure * 4 / slots
        if not self.run_count or (slots, self.bpm, self.measure) != (self.run_slots, self.run_bpm, self.run_measure):
            self.end()
            self.run_slots, self.run_bpm, self.run_measure, self.run_whole = slots, self.bpm, self.measure, self.whole()
        self.run_count += 1
        self.ms, self.beat, self.clock16 = (self.sum(i, self.part(i))[0] for i in range(3))

    def move(self, *by):
        self.end()
        for i in range(3): self.start[i], self.lost[i] = self.sum(i, by[i])
        self.ms, self.beat, self.clock16 = self.start


class Note:
    def __init__(self, **what):
        self.kind, self.tail_bpm, self.hits, self.moji, self.display, self.branch_start, self.duration = 0, 0.0, 0, 0, True, False, Fraction(0)
        self.__dict__.update(what)

    def is_long(self): return self.kind in (ROLL, BIGROLL, BALLOON, KUSUDAMA)


def sort_list(v, key):
    """List<T>.Sort: introspective, and not stable."""
    less = lambda a, b: key(a) < key(b)
    def order(a, b):
        if a != b and less(v[b], v[a]): v[a], v[b] = v[b], v[a]
    def heap(lo, n):
        def down(i, n):
            d = v[lo + i - 1]
            while i <= n >> 1:
                child = 2 * i
                if child < n and less(v[lo + child - 1], v[lo + child]): child += 1
                if not less(d, v[lo + child - 1]): break
                v[lo + i - 1] = v[lo + child - 1]
                i = child
            v[lo + i - 1] = d
        for i in range(n >> 1, 0, -1): down(i, n)
        for i in range(n, 1, -1):
            v[lo], v[lo + i - 1] = v[lo + i - 1], v[lo]
            down(1, i - 1)
    def intro(lo, size, depth):
        while size > 1:
            if size <= 16:
                if size == 2: order(lo, lo + 1)
                elif size == 3: order(lo, lo + 1); order(lo, lo + 2); order(lo + 1, lo + 2)
                else:
                    for i in range(lo, lo + size - 1):
                        t, j = v[i + 1], i
                        while j >= lo and less(t, v[j]): v[j + 1] = v[j]; j -= 1
                        v[j + 1] = t
                return
            if not depth: return heap(lo, size)
            depth -= 1
            hi = lo + size - 1
            middle = lo + (size - 1 >> 1)
            order(lo, middle); order(lo, hi); order(middle, hi)
            pivot = v[middle]
            v[middle], v[hi - 1] = v[hi - 1], v[middle]
            left, right = lo, hi - 1
            while left < right:
                left += 1
                while less(v[left], pivot): left += 1
                right -= 1
                while less(pivot, v[right]): right -= 1
                if left >= right: break
                v[left], v[right] = v[right], v[left]
            if left != hi - 1: v[left], v[hi - 1] = v[hi - 1], v[left]
            intro(left + 1, hi - left, depth)
            size = left - lo
    intro(0, len(v), 2 * len(v).bit_length())


class Chart:
    """TjaParser.Parse, one block for playing."""
    def __init__(self, text, requested="Oni", side="single", given_offset=None):
        self.title, self.subtitle, self.course, self.level, self.bpm, self.offset, self.duration = "Untitled", "", "Oni", 0, 120.0, 0.0, 0.0
        self.notes, self.bars, self.branches, self.sections, self.clocks, self.moves, self.holds = [], [], [], [], [], [], []
        self.gogos, self.tempos, self.alphas, self.lists, self.warnings, self.warned = [], [], [], [], [], set()
        self.line = 0
        if not trim(text): raise Refused("The TJA chart is empty.")
        same = lambda a, b: difficulty_of(a) == difficulty_of(b) if difficulty_of(a) is not None or difficulty_of(b) is not None else a.lower() == b.lower()
        every, self.balloons = [[], [], []], [[], [], []]
        seen, course, bpm, offset, level, reading, ended, mode = False, "Oni", None, None, None, False, False, 0
        self.tokens = []
        for kind, s, key, value, implicit, line in lines_of(text):
            self.line = line
            if kind == "start":
                reading = same(course, requested) and side_of(value) == side
                if reading:
                    n = whole(course)
                    self.course = (COURSES[n] if n is not None and 0 <= n < 5 else course).split("_")[0]
                    self.level = to_int(number_or_throw(level)) if level is not None else 0
            elif kind == "end":
                if not reading: continue
                if implicit: self.warn("#END missing")
                ended = True
                end_line = line
                break
            elif kind == "body":
                if not reading: continue
                if s[0] == "#": self.tokens.append((s, line))
                else: self.note_tokens(s, line)
            elif kind == "other":
                m = self.mode_of(s)
                if seen and m is not None: mode = m
            elif key == "TITLE": self.title = value
            elif key == "SUBTITLE": self.subtitle = value.lstrip("-+")
            elif key == "BPM": bpm = value
            elif key == "OFFSET": offset = value
            elif key == "COURSE":
                course, level, seen, mode = value, None, True, 0
                self.balloons = [list(x) for x in every]
            elif key == "LEVEL": level = value
            elif key in ("BALLOON", "BALLOONNOR", "BALLOONEXP", "BALLOONMAS"):
                r = {"BALLOONEXP": 1, "BALLOONMAS": 2}.get(key, 0)
                hits = []
                for item in value.split(","):
                    if not item: break
                    hits.append(whole(item))
                if None in hits: self.warn(s); continue
                self.balloons[r] = hits
                if not seen: every[r] = list(hits)
        if not ended: raise Refused("No %s course (#START) on the %s side." % (requested, side))
        exact = Fraction(120)
        if bpm is not None:
            self.bpm = number_or_throw(bpm)
            if 0 < self.bpm < INF: exact = fraction(bpm)
        if given_offset is not None: self.offset = on_grid(given_offset * 1000)
        elif offset is not None: self.offset = on_grid(number_or_throw(offset) * 1000)
        if not 0 < self.bpm < INF: raise Refused("BPM must be positive and finite.")
        self.offset_ms = millis(self.offset)
        self.at = Cursor(self.bpm, mode)
        self.at.score_bpm(exact)
        self.common, self.route_lists = [], None
        self.lists.append(self.common)
        self.branch, self.route, self.has_route, self.branch_bar = None, 0, False, False
        self.routes_seen, self.balloon_at = [False] * 3, [0] * 3
        self.last_bar, self.roll_end, self.open = [None] * 3, [None] * 3, [None] * 3
        self.closed, self.score_starts = set(), {}
        self.played = self.branch_played = 0
        self.warned_common = False
        self.clock_point()
        self.read(end_line)

    @staticmethod
    def mode_of(command): return {"#NMSCROLL": 0, "#BMSCROLL": 1, "#HBSCROLL": 2}.get(re.split("[ \t]", command)[0].upper())

    def warn(self, message):
        if message in self.warned: return
        self.warned.add(message)
        if self.line > 0:
            m = message.rfind("(measure ")
            message = message[:-1] + ", line %d)" % self.line if m >= 0 and message.find(")", m) == len(message) - 1 else message + " (line %d)" % self.line
        self.warnings.append(message)

    def note_tokens(self, s, line):
        i = 0
        while i < len(s):
            c = s[i]
            if c in WHITE: i += 1; continue
            if c != "[":
                self.tokens.append((c, line))
                i += 1
                continue
            close = s.find("]", i)
            if close < 0: raise Refused("Unclosed [ in: " + s)
            if i == 0 or len(self.tokens[-1][0]) != 1 or self.tokens[-1][0] == ",": raise Refused("[ without a note before it in: " + s)
            self.tokens[-1] = (self.tokens[-1][0] + "".join(x for x in s[i:close + 1] if x not in WHITE), self.tokens[-1][1])
            i = close + 1

    now = property(lambda self: on_grid(self.at.ms - self.offset_ms))
    in_route = property(lambda self: self.branch is not None and self.has_route)
    where = property(lambda self: "NEM"[self.route] + "-%d" % (self.played + 1) if self.in_route else "%d" % (self.played + 1))
    branch_id = property(lambda self: self.branch["id"] if self.in_route else -1)
    entries = property(lambda self: self.route_lists[self.route] if self.in_route else self.common)
    routes = property(lambda self: [self.route] if self.in_route else [0, 1, 2])

    def clock_point(self): self.clocks.append((self.now, self.at.ms, self.at.clock16 / 16, self.at.bpm, self.branch_id, self.route))
    def tempo(self, time): self.tempos.append((time, self.at.bpm, self.at.beat, self.now, self.branch_id, self.route))

    def read(self, end_line):
        self.pending, self.pending_notes = [], 0
        for token, line in self.tokens:
            self.line = line
            if token == ",": self.flush()
            elif token[0] == "#" and re.split("[ \t]", token)[0].upper() in ("#BRANCHSTART", "#BRANCHEND", "#N", "#E", "#M"):
                self.flush_commands()
                self.line = line
                self.command(token)
            else:
                self.pending.append((token, line))
                self.pending_notes += token[0] != "#"
        if self.pending_notes:
            self.warn("Last measure without a comma")
            self.flush()
        else: self.flush_commands()
        self.line = end_line
        if self.branch: self.end_branch()
        for head in self.open_rolls():
            self.warn("An unended roll is ended by #END")
            self.close_roll(head)
        self.duration = max(self.duration, self.now)
        sort_list(self.notes, lambda n: n.time)
        sort_list(self.bars, lambda n: n.time)
        for events in self.gogos, self.tempos, self.clocks: events.sort(key=lambda e: e[0])
        self.alphas.sort(key=lambda a: a[1])
        self.moves.sort(key=lambda m: m[0])
        linked = []  # JudgeShift.Link
        for time, lasts, x, y in self.moves:
            fx = fy = 0.0
            if linked:
                last = linked[-1]
                reached = float(max(0, whole_ms(time) - whole_ms(last[0])))
                if reached < last[1]: last[1] = reached
                fx, fy = last[4] + last[2], last[5] + last[3]
            linked.append([time, lasts, x, y, fx, fy])
        self.moves = linked
        self.assign_moji()

    def flush_commands(self):
        if self.pending_notes: raise Refused("A measure is missing its comma before a branch boundary.")
        for token, line in self.pending:
            self.line = line
            self.command(token)
        self.pending = []

    def open_rolls(self):
        heads = []
        for r in self.routes:
            if self.open[r] is not None and self.open[r] not in heads: heads.append(self.open[r])
        return heads

    def close_roll(self, note, padding=Fraction(0)):
        if self.in_route and note.branch < 0:
            raise Refused("A long note opened before the routes ends inside one (measure %s): end it before #BRANCHSTART or after the branch." % self.where)
        if note not in self.closed:
            self.closed.add(note)
            note.end, note.tail_bpm, note.end_clock = self.now, self.at.bpm, self.at.clock16 / 16
            if note in self.score_starts: note.duration = self.at.score_time - self.score_starts.pop(note) + padding
        for r in self.routes:
            if self.open[r] is note:
                self.open[r] = None
                self.roll_end[r] = max(self.now if self.roll_end[r] is None else self.roll_end[r], self.now)
        self.entries.append(("t", note))

    def end_branch(self):
        b = self.branch
        if not self.routes_seen[0]: self.warn("Branch %d has no #N: its normal route is empty" % b["id"])
        if not self.routes_seen[1]: b["routes"][1] = 0
        if not self.routes_seen[2]: b["routes"][2] = b["routes"][1]
        b["end"] = self.now
        self.branch, self.has_route, self.branch_bar = None, False, False
        self.clock_point()

    def start_branch(self, arg):
        if self.branch: self.end_branch()
        self.clock_point()
        self.branch_start, self.branch_played = self.at.copy(), self.played
        b = dict(id=len(self.branches), time=self.now, end=0.0, condition=8, expert=0.0, master=0.0, big=False, less=False,
                 holds=[False] * 3, first=[None] * 3, routes=[0, 1, 2])
        self.condition(b, arg)
        bars, ends = [x for x in self.last_bar if x is not None], [x for x in self.roll_end if x is not None]
        judge = max(bars) if bars else on_grid(-240000.0 / self.bpm - self.offset_ms)
        if b["condition"] in (1, 7) and ends and max(ends) > judge: judge = min(max(ends), self.now)
        b["decision"] = judge
        self.branches.append(b)
        self.branch = b
        self.route_lists = [[], [], []]
        self.lists += self.route_lists
        self.routes_seen, self.has_route, self.warned_common = [False] * 3, False, False

    def condition(self, b, arg):
        arg = re.sub(r"^(\s*[a-zA-Z]+)\s*(?=\d)", r"\1,", arg)
        if not trim(arg): return
        parts = [trim(p) for p in arg.split(",")]
        expert = number(parts[1]) if len(parts) > 2 and parts[0] else None
        master = number(parts[2]) if expert is not None else None
        kind = {"p": 0, "pp": 3, "jp": 4, "d": 4, "jg": 5, "jb": 6, "r": 1, "rb": 7, "s": 2}.get(parts[0].lower())
        limit = parts[3] if len(parts) > 3 else ""
        if master is None or kind is None or limit not in ("", "l", "m"): return self.warn("#BRANCHSTART " + arg)
        b.update(condition=kind, big=parts[0].lower() == "d" or parts[0][0].isupper() and kind != 2, less=limit == "l", expert=expert, master=master)

    def new_note(self):
        a = self.at
        return Note(time=self.now, end=self.now, raw=a.ms, beat=a.beat, bpm=a.bpm, sx=a.sx, sy=a.sy, mode=a.mode, clock=a.clock16 / 16,
                    end_clock=a.clock16 / 16, show=a.show, move=a.move_at, branch=self.branch_id, route=self.route)

    def next_balloon(self, r):
        self.balloon_at[r] += 1
        return self.balloons[r][self.balloon_at[r] - 1] if self.balloon_at[r] <= len(self.balloons[r]) else 5

    def add_bar(self):
        if self.branch and not self.has_route and not self.warned_common:
            self.warn("Notes between #BRANCHSTART and its first #N/#E/#M are common and overlap the routes (measure %s)" % self.where)
            self.warned_common = True
        bar = self.new_note()
        bar.display, bar.branch_start, bar.show, bar.move = self.at.barline, self.branch_bar, INF, INF
        self.bars.append(bar)
        self.entries.append(("b", bar))
        if self.in_route and self.branch["first"][self.route] is None: self.branch["first"][self.route] = bar
        self.branch_bar = False
        for r in self.routes: self.last_bar[r], self.roll_end[r] = self.now, None

    def command(self, command):
        key = re.split("[ \t]", command)[0]
        arg, key, at = trim(command[len(key) + 1:]), key.upper(), self.at
        words = [w for w in re.split("[ \t]", arg) if w]
        read = True
        if key == "#BPMCHANGE":
            bpm = number_or_throw(arg)
            if not 0 < bpm < INF: raise Refused("Invalid BPMCHANGE.")
            at.score_bpm(fraction(arg))
            at.bpm = bpm
            self.tempo(self.now)
            self.clock_point()
        elif key == "#MEASURE":
            parts = arg.split("/")
            if len(parts) < 2: raise Refused("Invalid MEASURE (a/b): " + command)
            a, b = as_float(number_or_throw(parts[0])), as_float(number_or_throw(parts[1]))
            length = a / b if b else math.nan if a != a or not a else math.copysign(INF, a) * math.copysign(1, b)
            length = as_float(length)  # both are floats, so is what they give
            if not 0 < length < INF: raise Refused("Invalid MEASURE.")
            at.score_measure = fraction(parts[0]) / fraction(parts[1])
            at.measure = length
        elif key == "#SCROLL":
            v = scroll(arg)
            read = v is not None
            if read: at.sx, at.sy = v
        elif key == "#DELAY":
            v = number(arg)
            read = v is not None and math.isfinite(v)
            if read:
                at.score_time += fraction(arg) * 1000000
                begun = self.now
                at.move(v * 1000, 0.0, v * 1000 * at.bpm / 15000)
                self.tempo(begun)
        elif key in ("#GOGOSTART", "#GOGOEND"):
            at.gogo = key == "#GOGOSTART"
            self.gogos.append((self.now, at.gogo, self.branch_id, self.route))
        elif key in ("#BARLINEOFF", "#BARLINEON"): at.barline = key == "#BARLINEON"
        elif key == "#BRANCHSTART": self.start_branch(arg)
        elif key == "#BRANCHEND":
            if not self.branch: raise Refused("#BRANCHEND without #BRANCHSTART.")
            self.end_branch()
        elif key in ("#N", "#E", "#M"):
            r = "NEM".index(key[1])
            if not self.branch: raise Refused("Route marker without #BRANCHSTART.")
            if self.routes_seen[r]: raise Refused("Duplicate branch route: " + ROUTES[r])
            self.routes_seen[r] = True
            self.at, self.played, self.route, self.has_route, self.branch_bar = self.branch_start.copy(), self.branch_played, r, True, True
        elif key == "#SECTION": self.sections.append((self.now, self.branch_id, self.route))
        elif key == "#LEVELHOLD":
            if self.in_route: self.branch["holds"][self.route] = True
            else: self.holds.append(self.now)
        elif self.mode_of(key) is not None: at.mode = self.mode_of(key)
        elif key == "#JPOSSCROLL":
            seconds = number(re.sub(r"(?i)inf(?:inity)?", "Infinity", words[0])) if len(words) > 1 else None
            by = scroll(words[1]) if seconds is not None else None
            way = 0 if len(words) < 3 else whole(words[2])
            read = by is not None and way is not None
            if read:
                x, y = by if way else (-by[0], -by[1])
                self.moves.append((self.now, max(0.0, 1000 * seconds) if seconds == seconds else math.nan, x, y))
        elif key == "#SUDDEN":
            show, move = [number(w) for w in words[:2]] if len(words) > 1 else (None, None)
            read = show is not None and move is not None
            if read:
                cut = lambda v: math.trunc(v * 1000) if math.isfinite(v) else v
                at.show = show if abs(cut(show)) >= 1 else INF
                at.move_at = cut(move) / 1000 if abs(cut(move)) >= 1 else INF
        elif key == "#LANE_ALPHA":
            percent = number(words[0][:-1] if words[0].endswith("%") else words[0]) if len(words) in (1, 2) else None
            ms = number(words[1]) if len(words) == 2 else 0.0
            read = percent is not None and 0 <= percent <= 100 and ms is not None and math.isfinite(ms)
            if read:
                now, fade = self.now, math.trunc(ms) / 1000
                if self.in_route and min(now, now + fade) < self.branch["decision"]:
                    self.warn("#LANE_ALPHA on a route starts before branch %d is decided: %s" % (self.branch["id"], command))
                self.alphas.append((now, min(now, now + fade), max(now, now + fade), percent / 100, self.branch_id, self.route))
        else: self.warn(key)
        if not read: self.warn(command)

    def flush(self):
        slots, comma, position, bar, at = self.pending_notes, self.line, Fraction(0), False, self.at
        for token, line in self.pending:
            self.line = line
            if token[0] == "#": self.command(token); at = self.at; continue
            if not bar: self.add_bar(); bar = True
            kind, inline = note_value(token[0]), None
            if kind not in KINDS and kind not in (0, 8, 14): raise Refused("Unsupported TJA note: " + token, "NotSupportedException")
            if len(token) > 1:
                if kind not in (7, 9): raise Refused("A balloon count on a note that is not a balloon: " + token)
                inline = whole(token[2:-1]) if re.fullmatch("[0-9]+", token[2:-1]) else None
                if not inline: raise Refused("Invalid balloon count: " + token)
            beats = at.score_measure * 4 / slots
            if kind == 8:
                heads = self.open_rolls()
                padding = min(beats, Fraction(1, 12)) * at.score_micros if heads and (position * 4).denominator != 1 else Fraction(0)
                for head in heads: self.close_roll(head, padding)
                if not heads: self.warn("A stray 8 with no roll to end is treated as a blank (measure %s)" % self.where)
            elif kind:
                blank = False
                for head in self.open_rolls():
                    if 5 <= kind <= 9:
                        self.warn("A roll head inside a roll is treated as a blank (measure %s)" % self.where)
                        blank = True
                    else:
                        self.warn("An unended roll is ended by a note of type %d (measure %s)" % (kind, self.where))
                        self.close_roll(head)
                if kind == 14:
                    self.warn("The unused note E is treated as a blank (measure %s)" % self.where)
                    blank = True
                if not blank:
                    note = self.new_note()
                    note.kind = kind
                    if note.is_long(): self.score_starts[note] = at.score_time
                    if kind in (BALLOON, KUSUDAMA):
                        r = self.route if self.in_route else 0
                        listed = self.balloon_at[r] < len(self.balloons[r])
                        note.hits = self.next_balloon(r)
                        if not self.in_route: self.next_balloon(1); self.next_balloon(2)
                        if inline: note.hits = inline
                        elif not listed: self.warn("A balloon has no count in %s; it takes 5 hits (measure %s)" % (("BALLOON", "BALLOONEXP", "BALLOONMAS")[r], self.where))
                    self.notes.append(note)
                    self.entries.append(("n", note))
                    if note.is_long():
                        for r in self.routes: self.open[r] = note
            position += beats
            at.step(slots)
        if not bar:
            self.line = comma
            self.add_bar()
            at.score_time += at.score_micros * at.score_measure * 4
            at.move(*at.whole())
        at.end()
        self.duration = max(self.duration, self.now)
        self.played += 1
        self.pending, self.pending_notes = [], 0

    # ---- NoteMoji.cs ----

    def assign_moji(self):
        for entries in self.lists:
            notes = [n for tag, n in entries if tag == "n" and n.kind != ADLIB]
            for tag, n in entries:
                if tag == "n" and n.kind == ADLIB: n.moji = -1
            gap = lambda i: notes[i + 1].beat - notes[i].beat
            def joins(i, dense):
                if i + 1 >= len(notes) or notes[i].is_long(): return False
                return gap(i) < 0.5 - 1e-3 if dense else abs(gap(i) - 0.5) <= 1e-3 and not joins(i + 1, True)
            eighth = lambda i: 0 <= i < len(notes) - 1 and abs(gap(i) - 0.5) <= 1e-3
            start = 0
            while start < len(notes):
                end = start
                while joins(end, True): end += 1
                dense = end > start
                while not dense and joins(end, False): end += 1
                for i in range(start, end + 1):
                    full = i == end and (i == start or gap(i - 1) > 1 / 6 + 1e-3)
                    k = notes[i].kind
                    notes[i].moji = (0 if full else 1) if k == DON else (3 if full else 4) if k == KA else {BIGDON: 5, BIGKA: 6, ROLL: 7, BIGROLL: 8, BALLOON: 9, KUSUDAMA: 11, KADON: 12, MINE: -1}[k]
                before_long = dense and notes[end].is_long()
                dons = end - start + (not before_long)
                if all(notes[i].kind == DON for i in range(start, start + dons)):
                    if not dense: alternate = dons == 3 and not (eighth(start - 1) and eighth(end))
                    elif before_long: alternate = dons >= 10 and dons % 2 == 0
                    else: alternate = dons == 3 or dons >= 11 and dons % 2 == 1
                    if alternate:
                        for i in range(start + 1, start + dons, 2): notes[i].moji = 2
                start = end + 1

    # ---- ChartCanonical.cs, ChartDigest.cs, ChartModifiers (PlayOptions.cs) ----

    def places(self):
        at = {n: "n%d" % i for i, n in enumerate(self.notes)}
        at.update((b, "b%d" % i) for i, b in enumerate(self.bars))
        return at

    def canonical(self):
        at, o = self.places(), ["tjaparser-canonical 2", "chart " + N(self.duration)]
        B = lambda v: str(int(v))
        def note(tag, n):
            if not n.mode: how = ["nm", N(rounded(n.bpm * n.sx, 9)), N(rounded(n.bpm * n.sy, 9))]
            else: how = ["bm" if n.mode == 1 else "hb", N(rounded(n.clock, 12)), N(rounded(n.end_clock, 12)), N(1.0 if n.mode == 1 else n.sx), N(0.0 if n.mode == 1 else n.sy)]
            o.append(" ".join([tag, str(n.kind), N(n.time), N(n.end), *how, N(n.show), N(n.move), str(n.hits), str(n.branch), str(n.route), B(n.display), B(n.branch_start)]))
        for name, tag, notes in ("notes", "n", self.notes), ("bars", "b", self.bars):
            o.append("%s %d" % (name, len(notes)))
            for n in notes: note(tag, n)
        o.append("branches %d" % len(self.branches))
        for b in self.branches:
            o.append(" ".join(["br", str(b["id"]), N(b["time"]), N(b["end"]), N(b["decision"]), str(b["condition"]), N(b["expert"]), N(b["master"]), B(b["big"]), B(b["less"]),
                               *map(B, b["holds"]), *map(str, b["routes"]), *(at[f] if f else "-" for f in b["first"])]
                              + (["from"] + [N(b["expert"]), N(b["master"])] * 2 if False else [])))
        o.append("sections %d" % len(self.sections))
        o += ["s %s %d %d" % (N(t), b, r) for t, b, r in self.sections]
        o.append("judgemoves %d" % len(self.moves))
        o += ["j " + " ".join(map(N, m)) for m in self.moves]
        o.append("levelholds %d" % len(self.holds))
        o += ["l " + N(t) for t in self.holds]
        o.append("gogos %d" % len(self.gogos))
        o += ["g %s %d %d %d" % (N(t), on, b, r) for t, on, b, r in self.gogos]
        kept = []
        for p in self.clocks if any(n.mode for n in self.notes + self.bars) else []:
            same = kept and kept[-1][4:] == p[4:]
            if same and kept[-1][0] == p[0]: kept[-1] = p
            elif not (same and kept[-1][3] == p[3]): kept.append(p)
        o.append("clocks %d" % len(kept))
        o += ["c %s %s %s %d %d" % (N(p[0]), N(rounded(p[2], 12)), N(p[3]), p[4], p[5]) for p in kept]
        o.append("notelists %d" % len(self.lists))
        for entries in self.lists: o.append(" ".join(["list %d" % len(entries)] + [("t" + at[n][1:]) if tag == "t" else at[n] for tag, n in entries]))
        return "\n".join(o) + "\n"

    def digest_text(self):
        o = [self.canonical(), "course %s %d\n" % (self.course, self.level)]
        o += ["d %d/%d\n" % (n.duration.numerator, n.duration.denominator) for n in self.notes if n.is_long()]
        return "".join(o)

    def apply(self, speed=10, inverse=False, display=False, flipped=()):
        swap = {DON: KA, KA: DON, BIGDON: BIGKA, BIGKA: BIGDON}
        for i, n in enumerate(self.notes):
            if display: n.display = False
            if inverse: n.kind = swap.get(n.kind, n.kind)
            if i in flipped: n.kind = swap.get(n.kind, n.kind)
            n.sx *= speed / 10.0
        for b in self.bars: b.sx *= speed / 10.0
        return self

    # ---- GoldenTests.cs, Dump.Chart ----

    def dump(self):
        at, o = self.places(), []
        o.append(" ".join(["chart", self.title, self.subtitle, self.course, str(self.level), N(self.bpm), N(self.offset), N(self.duration)]))
        for tag, notes in ("n", self.notes), ("b", self.bars):
            for n in notes:
                o.append(" ".join([tag, str(n.kind), *map(N, (n.time, n.end, n.beat, n.bpm, n.sx, n.sy, n.tail_bpm, n.raw)), MODES[n.mode], *map(N, (n.clock, n.end_clock, n.show, n.move)),
                                   str(n.hits), str(n.moji), str(n.branch), ROUTES[n.route], str(bool(n.display)), str(bool(n.branch_start))]))
        for b in self.branches:
            o.append(" ".join(["br", str(b["id"]), N(b["time"]), N(b["end"]), N(b["decision"]), CONDITIONS[b["condition"]], N(b["expert"]), N(b["master"]), str(b["big"]), str(b["less"]),
                               ",".join(map(str, b["holds"])), ",".join(ROUTES[r] for r in b["routes"]), ",".join(at[f] if f else "-" for f in b["first"])]))
        o += ["s %s %d %s" % (N(t), b, ROUTES[r]) for t, b, r in self.sections]
        o += ["c %s %s %s %s %d %s" % (*map(N, p[:4]), p[4], ROUTES[p[5]]) for p in self.clocks]
        o += ["j " + " ".join(map(N, m)) for m in self.moves]
        o += ["l " + N(t) for t in self.holds]
        o += ["g %s %s %d %s" % (N(t), on, b, ROUTES[r]) for t, on, b, r in self.gogos]
        o += ["t %s %s %s %s %d %s" % (*map(N, t[:4]), t[4], ROUTES[t[5]]) for t in self.tempos]
        o += ["a %s %s %s %s %d %s" % (*map(N, a[:4]), a[4], ROUTES[a[5]]) for a in self.alphas]
        o += ["list " + " ".join(("t" if tag == "t" else "") + at[n] for tag, n in entries) for entries in self.lists]
        o += ["w " + w for w in self.warnings]
        return "\n".join(o) + "\n"


def sha(s): return hashlib.sha256(s.encode("utf-8", "surrogatepass")).hexdigest()


def dump_block(text, course, side):
    try: c = Chart(text, course, side)
    except Refused as e: return "parse %s %s %s: %s\n" % (course, side, e.kind, e)
    return "parse %s %s v2:%s\n" % (course, side, sha(c.canonical())) + c.dump()


def dump(text):
    """GoldenTests.cs, Dump.Of"""
    try: i = Info(text)
    except Refused as e: return "songinfo %s: %s\n" % (e.kind, e) + "".join(dump_block(text, c, "single") for c in COURSES)
    pairs = lambda d: "|".join("%s=%s" % (k, d[k]) for k in sorted(d))
    o = " ".join(["info", pairs(i.titles), pairs(i.subtitles), i.genre, i.maker, i.wave, i.movie, N(i.bpm), N(i.offset), N(i.demo), N(i.movie_offset), pairs(i.designers)]) + "\n"
    for b in i.blocks:
        o += " ".join(["block", str(b["line"]), b["course"], str(b["d"]), b["side"], b["player"], b["style"], str(b["level"]), str(b["branching"]), str(b["notes"]), b["maker"]]) + "\n"
        o += dump_block(text, b["course"], b["side"])
    return o


# ---- ChartCorpus.cs ----

class Random:
    """System.Random with a seed (Knuth's subtractive generator)."""
    def __init__(self, seed):
        big = 2 ** 31 - 1
        a = [0] * 56
        mj = a[55] = 161803398 - abs(seed)
        mk, ii = 1, 0
        for _ in range(1, 55):
            ii = ii + 21 if ii + 21 < 55 else ii + 21 - 55
            a[ii] = mk
            mk = mj - mk
            if mk < 0: mk += big
            mj = a[ii]
        for _ in range(4):
            for i in range(1, 56):
                n = i + 30 if i + 30 < 55 else i + 30 - 55
                a[i] -= a[1 + n]
                if a[i] < 0: a[i] += big
        self.a, self.i, self.j, self.big = a, 0, 21, big

    def sample(self):
        self.i = self.i + 1 if self.i + 1 < 56 else 1
        self.j = self.j + 1 if self.j + 1 < 56 else 1
        v = self.a[self.i] - self.a[self.j]
        if v == self.big: v -= 1
        if v < 0: v += self.big
        self.a[self.i] = v
        return v

    def real(self): return self.sample() * (1.0 / self.big)
    def next(self, most=None): return self.sample() if most is None else int(self.real() * most)
    def pick(self, *items): return items[self.next(len(items))]


def generate(seed, measures, messy):
    r, o = Random(seed), []
    o.append("TITLE:Corpus %d\n" % seed)
    if r.next(2) == 0: o.append("TITLEJA:コーパス %d\n" % seed)
    o.append("SUBTITLE:--generated\n")
    o.append("BPM:" + r.pick("120", "150.5", "200", "90,5", "180,", "222") + "\n")
    offset = -rounded(r.real() * 3, 3)
    o.append("OFFSET:" + ("-0" if offset == 0 else N(offset)) + "\nWAVE:song.ogg\n")
    if r.next(3) == 0: o.append("BALLOON:5,10,15\n")
    if messy and r.next(4) == 0: o.append("// a comment before the courses\n")
    order = sorted([(r.next(), d) for d in range(5)], key=lambda x: x[0])
    for _, d in order[:1 + r.next(5)]:
        k = r.next(4)
        course = str(d) if k == 0 else "Ura" if k == 1 and d == 4 else COURSES[d]
        pair = d == 3 and r.next(3) == 0
        o.append("\nCOURSE:%s\n" % course)
        o.append("LEVEL:%d\n" % (1 + r.next(10)))
        if r.next(2) == 0:
            o.append(r.pick("BALLOON:", "BALLOONNOR:", "BALLOONEXP:", "BALLOONMAS:"))
            o.append(",".join([str(3 + r.next(40)) for _ in range(1 + r.next(8))]) + "\n")
        if r.next(5) == 0: o.append(r.pick("#BMSCROLL", "#HBSCROLL", "#NMSCROLL") + "\n")
        if pair:
            o.append("STYLE:Double\n")
            gen_block(o, r, measures, messy, "#START P1")
            gen_block(o, r, measures, messy, "#START P2")
        else: gen_block(o, r, measures, messy, "#START")
    return "".join(o)


def gen_block(o, r, measures, messy, start):
    o.append(start + "\n")
    m = 0
    while m < measures:
        if r.next(100) < 5 and measures - m > 6: m += gen_branch(o, r, messy); continue
        gen_commands(o, r, messy)
        gen_measure(o, r, messy, not messy or r.next(4) > 0)
        m += 1
    if messy and r.next(10) == 0: o.append("1010\n")
    if not messy or r.next(12) > 0: o.append("#END\n")


def gen_branch(o, r, messy):
    o.append("#BRANCHSTART " + r.pick("p,50,80", "p, 70, 90", "r,10,20", "s,500000,800000", "pp,60,85", "jp,100,200", "d,10,20", "R,5,10", "rb,5,10", "p,50,80,l",
                                      "x,1,2" if messy else "jg,1,2") + "\n")
    length, used = 1 + r.next(4), 0
    if messy and r.next(6) == 0: gen_measure(o, r, messy, True); used = 1
    for route in "#N", "#E", "#M":
        if route == "#N" and messy and r.next(8) == 0: continue
        if route != "#N" and r.next(6) == 0: continue
        o.append(route + "\n")
        if r.next(10) == 0: o.append("#LEVELHOLD\n")
        for _ in range(length):
            gen_commands(o, r, messy)
            gen_measure(o, r, messy, True)
    if not messy or r.next(4) > 0: o.append("#BRANCHEND\n")
    return used + length


def gen_commands(o, r, messy):
    for _ in range(0 if r.next(10) < 6 else 1 + r.next(2)): o.append(gen_command(r, messy) + "\n")


def gen_command(r, messy):
    k = r.next(18 if messy else 15)
    if k == 0: return "#BPMCHANGE " + r.pick("60", "120", "150.5", "200", "240,", "333.33")
    if k == 1: return "#MEASURE " + r.pick("4/4", "3/4", "7/8", "5/4", "2/4", "6/8")
    if k == 2: return "#SCROLL " + r.pick("0.5", "1", "1.5", "2", "-1", "1+1i", "2i", "0.75 0.5i", "1.33")
    if k == 3: return "#DELAY " + r.pick("0.1", "0.25", "0.5", "-0.1")
    if k == 4: return "#GOGOSTART" if r.next(2) == 0 else "#GOGOEND"
    if k == 5: return "#BARLINEOFF" if r.next(2) == 0 else "#BARLINEON"
    if k == 6: return "#SECTION"
    if k == 7: return r.pick("#NMSCROLL", "#BMSCROLL", "#HBSCROLL")
    if k == 8: return "#JPOSSCROLL " + r.pick("0.5 100 1", "1 -50+20i", "0 30", "2 200 0")
    if k == 9: return "#SUDDEN " + r.pick("2 1", "0 0", "3 0", "1.5 0.5")
    if k == 10: return "#LANE_ALPHA " + r.pick("50 500", "100% -200", "0", "25 0")
    if k == 11: return "#LEVELHOLD"
    if k == 12: return "#scroll " + r.pick("1", "0.8")
    if k == 13: return "#SCROLL " + r.pick("1", "0.9")
    if k == 14: return "#BPMCHANGE " + r.pick("130", "175")
    if k == 15: return r.pick("#SCROLL abc", "#DELAY x", "#LANE_ALPHA 150", "#SUDDEN 1", "#JPOSSCROLL x")
    if k == 16: return r.pick("#UNKNOWNCMD", "#DIRECTION 1", "#BGAON 1")
    return r.pick("// a comment line", "/* a block comment */", "/* across\nlines */")


def gen_measure(o, r, messy, close):
    slots, s, i = r.pick(0, 1, 4, 8, 12, 16, 16, 16, 24, 32, 48), "", 0
    while i < slots:
        k = r.next(100)
        if k < 45: s += "0"
        elif k < 70: s += "1"
        elif k < 88: s += "2"
        elif k < 92: s += "3"
        elif k < 95: s += "4"
        elif k < 98 and i + 2 < slots:
            head = r.pick(*"5679")
            s += head
            if head in "79" and r.next(4) == 0: s += "[%d]" % (2 + r.next(30))
            gap = 1 + r.next(min(4, slots - i - 2))
            s += "0" * (gap - 1) + ("8" if close else "0")
            i += gap
        elif messy and k == 98: s += r.pick("8", "E")
        else: s += r.pick("G", "C", "F")
        i += 1
    lines, at = 1 if len(s) < 8 else 1 + r.next(3), 0
    for l in range(lines):
        end = len(s) if l == lines - 1 else at + (len(s) - at) // (lines - l)
        opened = s.rfind("[", 0, end + 1) if end < len(s) else -1
        if opened >= at and s.find("]", opened) >= end: end = s.find("]", opened) + 1
        if end <= at: continue
        o.append(s[at:end])
        if l == lines - 1: o.append(",")
        if messy and r.next(30) == 0: o.append(" // trailing")
        o.append("\n")
        at = end
        if l < lines - 1 and r.next(3) == 0: o.append(gen_command(r, False) + "\n")
    if not s: o.append(",\n")


def mutate(text, seed, characters, edges):
    r, lines = Random(seed), text.split("\n")
    for _ in range(1 + r.next(4)):
        if not lines: break
        i, k = r.next(len(lines)), r.next(7)
        if k == 0: del lines[i]
        elif k == 1: lines.insert(i, lines[i])
        elif k == 2: j = r.next(len(lines)); lines[i], lines[j] = lines[j], lines[i]
        elif k == 3: lines.insert(i, r.pick(*edges))
        elif k == 4:
            if not lines[i]: continue
            at = r.next(len(lines[i]))
            lines[i] = lines[i][:at] + characters[r.next(len(characters))] + lines[i][at + 1:]
        elif k == 5: lines[i] += r.pick("[", "]", "[5]", "[0]", "/*", "*/", " ", ",", "8", "E")
        else: del lines[i:]
    return "\n".join(lines)


def corpus(repo):
    tests = os.path.join(repo, "dotnet~", "OurTaiko.TjaParser.Tests")
    get = lambda *p: open(os.path.join(*p), encoding="utf-8", newline="").read()
    source, tja = get(repo, "dotnet~", "Corpus", "ChartCorpus.cs"), get(tests, "Tja.cs")
    edges = [bytes(s, "utf-8").decode("unicode_escape") if "\\" in s else s
             for s in re.findall(r'"((?:[^"\\]|\\.)*)"', re.search(r"EdgeLines =\s*\{(.*?)\n    \};", source, re.S)[1])]
    characters = re.search(r'MutationChars = "(.*?)";', source)[1].replace("\\t", "\t")
    for name in "Donkama2000", "IrohaUta": yield "fixture/" + name, get(tests, "Fixtures", name + ".tja").lstrip("\ufeff")
    for name in "Sample", "Branching": yield name.lower(), re.search(name + ' = @"(.*?)";', tja, re.S)[1]
    for seed in range(120): yield "clean/%d" % seed, generate(seed, 12 + seed % 20, False)
    for seed in range(120): yield "messy/%d" % seed, generate(1000 + seed, 12 + seed % 20, True)
    for seed in range(400): yield "mutated/%d" % seed, mutate(generate(2000 + seed % 80, 10, seed % 2 == 1), seed, characters, edges)


# ---- the port against it ----

READS = {(0, 0): ["single", "p1"], (1, 0): ["single", "p2", "p1"], (0, 1): ["p1", "single"], (1, 1): ["p2", "single", "p1"]}  # SeatBlocks.cs


def compare(tool, files):
    """What chart_digest.cpp answers for every block, as written and with options, beside what upstream's would be."""
    asked, lines, seed = [], [], Random(1)
    folder = tempfile.mkdtemp()
    for i, (name, text, offset) in enumerate(files):
        path = os.path.join(folder, "%d.tja" % i)
        with open(path, "w", encoding="utf-8", newline="") as f: f.write(text)
        blocks, course = set(), "Oni"
        for kind, _, key, value, _, _ in lines_of(text):
            if kind == "header" and key == "COURSE": course = value
            if kind == "start" and difficulty_of(course) is not None: blocks.add((difficulty_of(course), side_of(value)))
        for d in sorted({d for d, _ in blocks}):
            for seat, together in READS:
                side = next((s for s in READS[seat, together] if (d, s) in blocks), None)
                if side is None or (seat or together) and not any(s != "single" for x, s in blocks if x == d): continue
                for options in (dict(), dict(speed=5 + seed.next(26), inverse=seed.next(2) == 1, display=seed.next(2) == 1, flipped=[k for k in range(400) if seed.next(3) == 0])):
                    asked.append((name, text, offset, d, side, options))
                    o = dict(dict(speed=10, inverse=False, display=False, flipped=[]), **options)
                    lines.append("\t".join([path, str(d), str(seat), str(together), str(o["speed"]), str(int(o["inverse"])), str(int(o["display"])),
                                            "-" if offset is None else repr(offset), ",".join(map(str, o["flipped"])) or "-", os.path.join(folder, "%d.txt" % len(lines))]))
    out = subprocess.run([tool, "--ask"], input="\n".join(lines) + "\n", capture_output=True, encoding="utf-8", errors="replace")
    answers = out.stdout.split("\n")[:-1]
    assert out.returncode == 0 and len(answers) == len(asked), out.stderr
    same = refused = 0
    unlike = []
    for k, ((name, text, offset, d, side, options), answer) in enumerate(zip(asked, answers)):
        try:
            chart = Chart(text, COURSES[d], side, offset).apply(**options)
            whole = chart.digest_text()
            want = "d1:%s\tv2:%s" % (sha(whole), sha(chart.canonical()))
        except Refused as e: want, whole = "refused", str(e)
        if want == answer or want == "refused" == answer.split("\t")[0]:
            same += 1
            refused += want == "refused"
        else:
            with open(os.path.join(folder, "%d.txt" % k), encoding="utf-8", errors="replace") as f: got = f.read()
            unlike.append((name, COURSES[d], side, answer if answer.startswith("refused") else first_unlike(got, whole) if want != "refused" else "upstream: " + whole))
    return len(asked), same, refused, unlike


def first_unlike(got, want):
    for a, b in zip(got.split("\n") + ["-"], want.split("\n") + ["-"]):
        if a != b: return "%s | upstream %s" % (a[:110], b[:110])
    return "?"


def main():
    repo = sys.argv[1]
    files = list(corpus(repo))
    pinned = dict(l.split() for l in open(os.path.join(repo, "dotnet~", "OurTaiko.TjaParser.Tests", "Fixtures", "corpus.golden"), encoding="utf-8") if l.strip())
    wrong = [name for name, text in files if sha(dump(text))[:32] != pinned[name]]
    print("%d of %d files read as upstream pins them%s" % (len(files) - len(wrong), len(pinned), ": not " + ", ".join(wrong[:12]) if wrong else ""))
    if wrong or len(files) != len(pinned): sys.exit(1)
    if len(sys.argv) < 3: return
    files = [(name, text, None) for name, text in files]
    for path in sys.argv[3:]:
        with open(path, encoding="utf-8", errors="surrogateescape", newline="") as f: files.append((os.path.basename(path), f.read(), None))
    asked, same, refused, unlike = compare(sys.argv[2], files)
    print("%d questions, %d answered alike (%d refused by both), %d not" % (asked, same, refused, len(unlike)))
    for u in unlike: print("  %s %s/%s: %s" % u)


if __name__ == "__main__": main()
