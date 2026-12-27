#!/usr/bin/env python3
"""Reads charts with the port's TJA core and compares them with upstream's pinned answers.

  python tja_golden.py <tja_dump> <TJAParser checkout> [--served <list.json>]

TJAParser v0.24.0 pins the SHA-256 of ChartCanonical.Write for some charts (KnownVectorTests.cs)
and a digest of everything it reads for others (GoldenTests.cs, Fixtures/corpus.golden). Both
texts are built here from `tja_dump --raw`, so an equal digest means the same notes, times,
clocks, branches and note texts, to the last digit, and the same place in the list for each note.

The list of --served is [[file, course, side, hash], ...]: charts and the chartHash the song servers,
which run upstream's parser, give them in their catalog.
"""
import hashlib, json, os, re, subprocess, sys, tempfile

DUMP, REPO = sys.argv[1], sys.argv[2]
TESTS = os.path.join(REPO, "dotnet~", "OurTaiko.TjaParser.Tests")
ROUTE = ["Normal", "Expert", "Master"]
MODE = ["Normal", "BMScroll", "HBScroll"]
COND = ["Accuracy", "Drumroll", "Score", "PercentPerfect", "JudgePerfect", "JudgeGood", "JudgeBad",
        "BalloonHits", "None"]
KINDS = ("n", "b", "br", "s", "l", "g", "t", "c", "a", "j")


def N(v):
    """ChartCanonical.N: the shortest decimal that reads back the same."""
    if v >= 1e29: return "inf"
    if v == 0: return "0"
    r = repr(float(v))
    return r[:-2] if r.endswith(".0") else r


def rounded(v, digits):
    """Math.Round(v, digits)."""
    return round(v * 10 ** digits) / 10 ** digits


def ms(sec):
    """TjaTime.Ms."""
    return int(round(sec * 1000, 6))


def read(path):
    out = subprocess.run([DUMP, path, "--raw", "--sides"], capture_output=True, text=True).stdout
    courses, song = [], None
    for line in out.splitlines():
        f = line.split("\t")
        if f[0] == "song": song = [float(x) for x in f[1:]]
        elif f[0] == "course":
            courses.append(dict(name=f[1], side=int(f[2]), level=int(float(f[3])), bpm=float(f[4]), end=float(f[5]), **{k: [] for k in KINDS}))
        else: courses[-1][f[0]].append([float(x) for x in f[1:]])
    return song, courses


class Chart:
    def __init__(self, song, c, marks=()):
        """marks: for each #SECTION of the block the branch and route it is on."""
        self.c, self.marks = c, marks
        off = round(song[1] * 1e6) / 1000.0
        self.offset = off / 1000.0
        self.sec = lambda ms: round((ms - off) * 1000) / 1e6
        # The lists in source order: the common part, then each route of each branch.
        lists = [[] for _ in range(1 + 3 * len(c["br"]))]
        at = lambda br, r: lists[0 if br < 0 else int(1 + 3 * br + r)]
        for i, b in enumerate(c["b"]): at(b[7], b[8]).append((b[0], 0, "b", int(b[10])))
        for i, n in enumerate(c["n"]):
            at(n[14], n[15]).append((n[1], 2, "n", int(n[16])))
            if 5 <= n[0] <= 9: at(n[14], n[15]).append((n[2], 1, "t", int(n[16])))
        self.lists = [sorted(x, key=lambda e: e[:2]) for x in lists]
        self.duration = self.sec(c["end"])
        self.firsts = [[next(("b%d" % b[10] for b in c["b"] if b[7] == i and b[8] == r), "-") for r in range(3)]
                       for i in range(len(c["br"]))]
        # From here on in upstream's order.
        assert sorted(n[16] for n in c["n"]) == list(range(len(c["n"])))
        c["n"].sort(key=lambda n: n[16])
        c["b"].sort(key=lambda b: b[10])

    def canonical(self):
        """ChartCanonical.Write."""
        c, sec, o = self.c, self.sec, []
        assert len(self.marks) == len(c["s"])

        def note(tag, kind, t, e, bpm, sx, sy, mode, clock, end_clock, show, move, hits, br, r, display, start):
            if mode == 0: how = ["nm", N(rounded(bpm * sx, 9)), N(rounded(bpm * sy, 9))]
            else:
                how = ["bm" if mode == 1 else "hb", N(rounded(clock / 16, 12)), N(rounded(end_clock / 16, 12)),
                       N(1 if mode == 1 else sx), N(0 if mode == 1 else sy)]
            o.append(" ".join([tag, str(int(kind)), N(sec(t)), N(sec(e))] + how + [N(show), N(move)]
                              + [str(int(x)) for x in (hits, br, r, display, start)]))

        o += ["tjaparser-canonical 2", "chart " + N(self.duration), "notes %d" % len(c["n"])]
        for n in c["n"]: note("n", n[0], n[1], n[2], n[4], n[5], n[6], n[7], n[8], n[9], n[10], n[11], n[12], n[14], n[15], 1, 0)
        o.append("bars %d" % len(c["b"]))
        for b in c["b"]: note("b", 0, b[0], b[0], b[1], b[2], b[3], b[4], b[5], b[5], 1e30, 1e30, 0, b[7], b[8], b[6], b[9])
        o.append("branches %d" % len(c["br"]))
        for i, b in enumerate(c["br"]):
            o.append(" ".join(["br", str(i), N(sec(b[0])), N(sec(b[1])), N(sec(b[2])), str(int(b[3])), N(b[4]), N(b[5])]
                              + [str(int(x)) for x in b[6:14]] + self.firsts[i]))
        o.append("sections %d" % len(c["s"]))
        o += ["s %s %d %d" % (N(sec(x[0])), m[0], m[1]) for x, m in zip(c["s"], self.marks)]
        o.append("judgemoves %d" % len(c["j"]))
        x = y = 0.0  # JudgeShift.Link
        for j, after in zip(c["j"], c["j"][1:] + [None]):
            lasts = min(j[1], max(0, ms(sec(after[0])) - ms(sec(j[0])))) if after else j[1]
            o.append("j " + " ".join(N(v) for v in (sec(j[0]), lasts, j[2], j[3], x, y)))
            x, y = x + j[2], y + j[3]
        o.append("levelholds %d" % len(c["l"]))
        o += ["l " + N(sec(x[0])) for x in c["l"]]
        o.append("gogos %d" % len(c["g"]))
        o += ["g %s %d %d %d" % (N(sec(g[0])), g[1], g[2], g[3]) for g in c["g"]]
        clocks = []  # ChartCanonical.Timeline
        for p in c["c"] if any(n[7] for n in c["n"]) or any(b[4] for b in c["b"]) else []:
            p = (sec(p[0]), p[2], p[3], p[4], p[5])
            same = clocks and clocks[-1][3:] == p[3:]
            if same and clocks[-1][0] == p[0]: clocks[-1] = p
            elif not (same and clocks[-1][2] == p[2]): clocks.append(p)
        o.append("clocks %d" % len(clocks))
        o += ["c %s %s %s %d %d" % (N(p[0]), N(rounded(p[1] / 16, 12)), N(p[2]), p[3], p[4]) for p in clocks]
        o.append("notelists %d" % len(self.lists))
        o += [" ".join(["list %d" % len(l)] + ["%s%d" % (k, i) for _, _, k, i in l]) for l in self.lists]
        return "\n".join(o) + "\n"

    def dump(self, title, subtitle):
        """GoldenTests.cs Dump.Chart, for charts without long notes and OFFSET."""
        c, sec, o = self.c, self.sec, []
        o.append(" ".join(["chart", title, subtitle, c["name"], str(c["level"]), N(c["bpm"]), N(self.offset), N(self.duration)]))
        for n in c["n"]:
            o.append(" ".join(["n", str(int(n[0])), N(sec(n[1])), N(sec(n[2])), N(n[3]), N(n[4]), N(n[5]), N(n[6]), "0",
                               N(n[1]), MODE[int(n[7])], N(n[8] / 16), N(n[9] / 16), N(n[10]), N(n[11]),
                               str(int(n[12])), str(int(n[13])), str(int(n[14])), ROUTE[int(n[15])], "True", "False"]))
        for b in c["b"]:
            o.append(" ".join(["b", "0", N(sec(b[0])), N(sec(b[0])), N(b[5] / 4), N(b[1]), N(b[2]), N(b[3]), "0", N(b[0]),
                               MODE[int(b[4])], N(b[5] / 16), N(b[5] / 16), "inf", "inf", "0", "0", str(int(b[7])),
                               ROUTE[int(b[8])], str(bool(b[6])), str(bool(b[9]))]))
        for i, b in enumerate(c["br"]):
            o.append(" ".join(["br", str(i), N(sec(b[0])), N(sec(b[1])), N(sec(b[2])), COND[int(b[3])], N(b[4]), N(b[5]),
                               str(bool(b[6])), str(bool(b[7])), ",".join(str(bool(x)) for x in b[8:11]),
                               ",".join(ROUTE[int(x)] for x in b[11:14]), ",".join(self.firsts[i])]))
        for p in c["c"]:
            o.append(" ".join(["c", N(sec(p[0])), N(p[1]), N(p[2] / 16), N(p[3]), str(int(p[4])), ROUTE[int(p[5])]]))
        o += ["list " + " ".join(("tn" if k == "t" else k) + str(i) for _, _, k, i in l) for l in self.lists]
        return "\n".join(o) + "\n"


fail = 0


def check(name, got, want):
    global fail
    fail |= got != want
    print("%s %-22s %s%s" % ("ok  " if got == want else "FAIL", name, got, "" if got == want else " want " + want))


def sha(s): return hashlib.sha256(s.encode()).hexdigest()


def section_marks(path):
    """The branch and route of every #SECTION, for each (course, side) of the file."""
    names = ["Easy", "Normal", "Hard", "Oni", "Edit"]
    blocks, course = {}, "Oni"
    for line in open(path, encoding="utf-8-sig", errors="replace"):
        name = line.split()[0].upper() if line.split() else ""
        if name.startswith("COURSE:"):
            course = line.split(":")[1].strip().capitalize()
            course = names[int(course)] if course in "01234" else "Edit" if course == "Ura" else course
        elif name == "#START":
            side = {"P1": "p1", "P2": "p2"}.get((line.split() + [""])[1].upper(), "single")
            marks = blocks[course, side] = []
            count, inside, route, route_open = 0, False, 0, False
        elif not blocks: continue
        elif name.startswith("#BRANCHSTART"): count += 1; inside, route_open = True, False
        elif name == "#BRANCHEND": inside = route_open = False
        elif name in ("#N", "#E", "#M"): route, route_open = "NEM".index(name[1]), inside
        elif name == "#SECTION": marks.append((count - 1 if inside and route_open else -1, route))
    return blocks


if len(sys.argv) > 4 and sys.argv[3] == "--served":
    right, moved, wrong = 0, 0, []
    for path, course, side, want in json.load(open(sys.argv[4])):
        song, courses = read(path)
        k = next((k for k, c in enumerate(courses) if c["name"] == course and c["side"] == ("single", "p1", "p2").index(side.lower())), -1)
        got = "no such block"
        if k >= 0:
            c = courses[k]
            moved += [n[16] for n in c["n"]] != sorted(n[16] for n in c["n"])
            try: got = "v2:" + sha(Chart(song, c, section_marks(path)[course, side]).canonical())
            except AssertionError: got = "cannot be written"
        if got == want: right += 1
        else: wrong.append((os.path.basename(path), course, side, got))
    for w in wrong: print("FAIL", *w)
    print("%d of %d as the servers read them, %d of them not in the order of a stable sort" % (right, right + len(wrong), moved))
    sys.exit(bool(wrong))

vectors = open(os.path.join(TESTS, "KnownVectorTests.cs"), encoding="utf-8").read()
with tempfile.TemporaryDirectory() as tmp:
    def one(text):
        p = os.path.join(tmp, "a.tja")
        with open(p, "w", encoding="utf-8") as f: f.write(text)
        song, courses = read(p)
        return Chart(song, courses[0])

    check("OneMeasureOfDonKa", "v2:" + sha(one("BPM:120\nCOURSE:Oni\n#START\n1020,\n#END\n").canonical()),
          re.search(r'"(v2:4bf4[0-9a-f]+)"', vectors)[1])

    song, courses = read(os.path.join(TESTS, "Fixtures", "Donkama2000.tja"))
    for c in courses:
        want = re.search(r'"(v2:[0-9a-f]+)", hashes\["%s/single"\]' % c["name"], vectors)
        if want: check("Donkama2000 " + c["name"], "v2:" + sha(Chart(song, c).canonical()), want[1])

    text = re.search(r'Branching = @"(.*?)";', open(os.path.join(TESTS, "Tja.cs"), encoding="utf-8").read(), re.S)[1]
    ch = one(text)
    body = ("info origin=Branch      150 0 0 0 \nblock %d Oni 3 single   0 True True \nparse Oni single v2:%s\n"
            % (text.split("\n").index("#START") + 1, sha(ch.canonical()))) + ch.dump("Branch", "")
    golden = dict(l.split() for l in open(os.path.join(TESTS, "Fixtures", "corpus.golden")) if l.strip())
    check("branching, whole dump", sha(body)[:32], golden["branching"])
    if len(sys.argv) > 3:
        with open(sys.argv[3], "w", encoding="utf-8") as f: f.write(body)
print("FAILED" if fail else "PASSED")
sys.exit(fail)
