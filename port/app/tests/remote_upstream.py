#!/usr/bin/env python3
"""Puts the same random scripts to upstream's own C# (remote_upstream.cs) and to the port, and compares every answer bit
for bit: the clock, the pings, the delay, the partner's batches and their playout, and a whole round of RemoteLink.

  remote_upstream.py <dotnet> <remote_timing_test> [seeds [upstream]]

<dotnet> is an SDK's; Unity's own editor has one: Unity.app/Contents/Resources/Scripting/DotNetSdk/dotnet.
"""
import glob, math, os, random, struct, subprocess, sys, tempfile

HERE = os.path.dirname(os.path.abspath(__file__))
INF = math.inf


def bits(v): return struct.pack(">d", v + 0.0).hex()
def strikes(of): return "%d%s" % (len(of), "".join(" %s %d" % (bits(ms), kind) for ms, kind in of))


def clock(r, out):
    out.append("C %d" % r.choice([32, 32, 32, 12, r.randint(1, 32)]))
    ahead, rate, now, open_, last = r.choice([5000, -3e6, 0, 1.7e12]), 1 + r.uniform(-2e-4, 2e-4), r.uniform(0, r.choice([10, 1e4, 3e6])), [], 0
    for _ in range(r.randint(5, 150)):
        now += r.choice([0.2, 1, 1, r.uniform(0, 3)])
        if r.random() < 0.02: now -= r.uniform(0, 100)
        if r.random() < 0.02: ahead += r.uniform(-1e5, 1e5)
        out.append("N"); last += 1
        out.append("S %d %s" % (last, bits(now)))
        open_.append((last, now))
        if r.random() < 0.02: out.append("F"); open_.clear()
        while open_ and r.random() < 0.8:
            i, at = open_.pop(r.randrange(len(open_)) if r.random() < 0.1 else 0)
            there, back = (r.choice([0.01, 0.02]) for _ in "12") if r.random() < 0.3 else (r.expovariate(20) for _ in "12")
            server = r.choice([math.nan, INF, -INF, 1e308, -1e300]) if r.random() < 0.01 else (at + there) * rate * 1000 + ahead
            for _ in range(1 + (r.random() < 0.05)): out.append("A %d %s %s" % (i, bits(server), bits(at + there + back)))
        if r.random() < 0.05: out.append("A %d %s %s" % (r.randint(0, last + 5), bits(now), bits(now)))
        # Upstream waits for any number of answers, the port for 64.
        while len(open_) > 40: i, at = open_.pop(0); out.append("A %d %s %s" % (i, bits(now * 1000), bits(now)))


def pings(r, out):
    now = r.uniform(0, 1e5)
    out.append("G " + bits(now))
    quiet = 0
    for _ in range(r.randint(50, 250)):
        if quiet > 0: quiet -= 1
        elif r.random() < 0.5: out.append("H")
        elif r.random() < 0.03: quiet = r.randint(0, 70)
        now += 0.1 + r.expovariate(100) + (r.uniform(0, 20) if r.random() < 0.01 else 0)
        out.append("W " + bits(now))


def delay(r, out):
    near = lambda: r.choice([r.gauss(260, 60), r.uniform(-50, 900), float(r.randint(200, 420))])
    out.append("D %s" % " ".join([str(n := r.choice([0, 0, 3, 5, 200, r.randint(0, 200)]))] + [bits(near()) for _ in range(n)]))
    for _ in range(r.randint(1, 500)):
        k = r.random()
        if k < 0.02: out.append("T %s %s" % (bits(r.uniform(0, 900)), bits(r.uniform(0, 300))))
        elif k < 0.5: out.append("B " + bits(r.choice([INF, -INF]) if r.random() < 0.002 else near()))
        elif k < 0.98: out.append("I " + bits(near()))
        elif k < 0.985: out.append("X")
        else: out.append("Q")
    out.append("Q")


def drum(r, start, seconds):
    """What a player strikes, cut into batches, and where each says that it ends."""
    gap, ms, played = r.choice([8, 60, 120, 120, 400]), start, []
    while ms < start + seconds * 1000:
        ms += r.choice([gap, r.uniform(0, 2 * gap), r.uniform(0, 2 * gap), 0, r.uniform(0, 10 * gap)])
        played.append((r.choice([ms, round(ms), ms, ms - r.uniform(0, 40) * (r.random() < 0.1)]), r.randint(0, 3)))
    batches, i = [], 0
    while i < len(played):
        n = r.choice([0, 1, 1, 1, 2, 3, r.randint(0, 9), r.randint(0, 9), r.randint(0, 300) if r.random() < 0.05 else 1])
        rest = played[i + n:]
        batches.append((played[i:i + n], min([m for m, _ in rest[:400]] + [ms]) if rest else ms + 100))
        i += n
    return batches or [([], ms)], ms + 1000


def playout(r, out):
    late = r.choice([0.25, 0.1, 0, r.uniform(0.2, 0.4)])
    out.append("P " + bits(late))
    start = r.choice([0, -500, 1000, 7e7])
    batches, end = drum(r, start, r.uniform(1, 40))
    latency, jitter = r.choice([(0, 0), (80, 30), (300, 400), (20, 3000), (r.uniform(200, 600), 20)])
    stall, stalled = r.uniform(start, end), r.choice([0, 0, 500, 9000])
    line = []
    for n, (items, progress) in enumerate(batches, 1):
        for _ in range(1 + (r.random() < 0.2)):
            at = progress + latency + r.uniform(0, jitter)
            if stall <= at < stall + stalled: at = stall + stalled
            line.append((at, n, items, progress))
    lost = r.random() < 0.1 and r.randint(1, len(batches))  # one that never comes
    line = sorted((l for l in line if l[1] != lost), key=lambda l: l[0])
    song, frame, last = start - 1000.0, r.choice([1000 / 60, 16.7, 33, 100, 1000 / 144, 310, None]), max([l[0] for l in line] + [end])
    if r.random() < 0.2: out.append("e %d %s" % (len(batches), bits(end)))
    frames = 0
    while song < last + 2000 and frames < 6000:
        frames += 1
        song += frame or r.uniform(-20, 200)
        while line and line[0][0] <= song: _, n, items, progress = line.pop(0); out.append("a %d %s %s" % (n, bits(progress), strikes(items)))
        if not line and r.random() < 0.05: out.append("e %d %s" % (len(batches), bits(end)))
        if song < start + 500 or r.random() < 0.02: out.append("w %s %s" % (bits(late + r.uniform(-0.1, 0.1)), bits((song - start) / 1000)))
        out.append("f " + bits(song))
        if r.random() < 0.02: out.append("h " + bits(song + r.uniform(-3000, 100)))
    for _ in range(3): out.append("f %s" % bits(r.choice([1e12, INF, song])))


def link(r, out):
    ahead = r.choice([5000.0, 1e9])
    out.append("C 32")
    now = r.uniform(0, 1e5)
    for i in range(1, r.randint(6, 12)):
        now += 0.2
        out += ["N", "S %d %s" % (i, bits(now)), "A %d %s %s" % (i, bits((now + 0.02) * 1000 + ahead), bits(now + 0.02 + r.uniform(0.01, 0.05)))]
    out.append("L %s" % " ".join([str(n := r.choice([0, 0, 30, 200]))] + [bits(r.uniform(150, 420)) for _ in range(n)]))
    out.append("s %s %s" % (bits((now + 4) * 1000 + ahead), bits(now + 0.05)))
    zero = now + 4
    own, partner = drum(r, 0, 30)[0], drum(r, -3000, 33)[0]
    held, n, up, theirs, unsaid, sent = [], 0, True, True, [], 0
    agreed_at, over = now + r.uniform(0.1, 1.5), False
    agreed = False
    while now < zero + 34:
        now += r.choice([1 / 60] * 9 + [r.uniform(0, 0.4)])
        song = (now - zero) * 1000
        while own and own[0][1] <= song: unsaid += own.pop(0)[0]
        if not over and r.random() < 0.95:  # a frame that is late has more to say
            if r.random() < 0.002: unsaid += [(song - r.uniform(0, 900), r.randint(0, 3)) for _ in range(r.randint(200, 900))]
            out.append("r %s %s %s" % (bits(now), bits(song - r.choice([0, 0, 30])), strikes(unsaid)))
            sent += len(unsaid); unsaid = []
        if not agreed and now > agreed_at: agreed = True; out.append("y %s %s" % (bits(now - 0.005), bits(now)))
        if not agreed: continue
        late = r.uniform(100, 500)
        while partner and partner[0][1] <= song - late: n += 1; held.append((n, partner.pop(0)))
        if up and theirs:
            for k, (items, progress) in held: out.append("i %s %d %s %s" % (bits(now - r.uniform(0, 0.016)), k, bits(progress), strikes(items)))
            held = []
        k = r.random()
        if k < 0.004: theirs = not theirs; out.append("p %d %s %s" % (theirs, bits(now - 0.003), bits(now)))
        elif k < 0.008 and up: up = False; out.append("z")
        elif k < 0.03 and not up: up = True; out += ["u %d" % r.randint(0, 40), "p %d %s %s" % (theirs, bits(now), bits(now))]
        elif k < 0.2 and up: out.append("k %d" % r.randint(0, 400))
        elif k < 0.25: out.append("d " + bits(now))
        elif k < 0.2505: out.append("v"); over = True
        if not up or r.random() < 0.01: out.append("g " + bits(now))
    if not up: out += ["u 3", "p 1 %s %s" % (bits(now), bits(now))]
    out.append("n %s %s" % (bits(now), bits((now - zero) * 1000 + r.choice([0, 500]))))
    for _ in range(300):
        now += 1 / 60
        out.append("g " + bits(now))
        if r.random() < 0.004: out.append("K")
    out.append("q")


def build(dotnet, upstream, folder):
    root = os.path.dirname(os.path.realpath(dotnet))
    runtime = os.path.join(upstream, "Assets/OurTaiko/Runtime")
    sources = [os.path.join(runtime, s) for s in ("Core/RemoteInputs.cs Core/RemotePlayout.cs Remote/RemoteClock.cs Remote/RemoteDelay.cs "
        "Remote/RemoteLink.cs Remote/RemoteMatch.cs Remote/RemoteMessages.cs Remote/Proto/Duo.cs").split()]
    # The one change to upstream's text: whose ticks PingAsync waits for.
    text = open(os.path.join(runtime, "Remote/LiveConnection.cs"), encoding="utf-8-sig").read()
    assert text.count("Task.Delay(TickMs, ") == 1
    live = os.path.join(folder, "LiveConnection.cs")
    open(live, "w").write(text.replace("Task.Delay(TickMs, ", "Ticks.Next(TickMs, "))
    protobuf = os.path.join(upstream, "Assets/Plugins/Grpc/Google.Protobuf.dll")
    csc = sorted(glob.glob(os.path.join(root, "sdk/*/Roslyn/bincore/csc.dll")))[-1]
    refs = sorted(glob.glob(os.path.join(root, "packs/Microsoft.NETCore.App.Ref/*/ref/*/")))[-1]
    exe = os.path.join(folder, "remote_upstream.dll")
    subprocess.run([dotnet, csc, "-nologo", "-nowarn:CS0649,CS1701,CS1702", "-optimize+", "-langversion:9", "-out:" + exe, "-r:" + protobuf]
                   + ["-r:" + d for d in glob.glob(refs + "*.dll")] + [live, os.path.join(HERE, "remote_upstream.cs")] + sources, check=True)
    version = os.path.basename(sorted(glob.glob(os.path.join(root, "shared/Microsoft.NETCore.App/*")))[-1])
    open(exe[:-4] + ".runtimeconfig.json", "w").write(
        '{"runtimeOptions":{"tfm":"net%s","framework":{"name":"Microsoft.NETCore.App","version":"%s"}}}' % (".".join(version.split(".")[:2]), version))
    os.symlink(protobuf, os.path.join(folder, "Google.Protobuf.dll"))
    return exe


def main():
    dotnet, port = os.path.abspath(sys.argv[1]), os.path.abspath(sys.argv[2])
    seeds = int(sys.argv[3]) if len(sys.argv) > 3 else 60
    upstream = os.path.abspath(sys.argv[4] if len(sys.argv) > 4 else os.path.join(HERE, "../../../ref/OurTaikoPlay"))
    wrong = 0
    with tempfile.TemporaryDirectory() as folder:
        exe = build(dotnet, upstream, folder)
        for kind in (clock, pings, delay, playout, link):
            out = []
            for seed in range(seeds): kind(random.Random("%s %d" % (kind.__name__, seed)), out)
            path = os.path.join(folder, kind.__name__)
            open(path, "w").write("\n".join(out) + "\n")
            theirs = subprocess.run([dotnet, exe, path], stdout=subprocess.PIPE, check=True).stdout.decode().splitlines()
            ours = subprocess.run([port, "--ask"], stdin=open(path), stdout=subprocess.PIPE, check=True).stdout.decode().splitlines()
            other = [i for i in range(max(len(theirs), len(ours), len(out))) if i >= len(theirs) or i >= len(ours) or theirs[i] != ours[i]]
            said = sum(len(line.split()) - 1 for line in theirs)
            print("%-8s %d scripts, %d steps, %d values, %d steps answered otherwise" % (kind.__name__, seeds, len(out), said, len(other)))
            for i in other[:3]:
                print("  step %d: %s\n    upstream %s\n    port     %s" % (i, out[i][:300], theirs[i][:300] if i < len(theirs) else "-", ours[i][:300] if i < len(ours) else "-"))
            wrong += len(other)
    return bool(wrong)


sys.exit(main())
