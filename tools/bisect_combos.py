import os
import subprocess
import tempfile
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
VITASDK = Path(os.environ.get("VITASDK") or Path.home() / "vitasdk")
BIN = VITASDK / "bin"
CORE = ROOT / "port" / "rust" / "target" / "armv7-sony-vita-newlibeabihf" / "release" / "libourtaiko_core.a"
INC = ROOT / "port" / "rust" / "include"

env = os.environ.copy()
env["PATH"] = str(BIN) + os.pathsep + env["PATH"]
env["VITASDK"] = str(VITASDK)

# Every body is a self-contained block with no `return`, so nothing is dead code.
BODIES = {
    "ot_version": "{ (void)ot_version(); }",
    "ot_string_free": "{ ot_string_free(0); }",
    "ot_load": "{ OtSong* s = ot_load(0, 0, 0, 0); (void)s; }",
    "ot_song_free": "{ ot_song_free(0); }",
    "ot_song_title": "{ (void)ot_song_title(0); }",
    "ot_song_hash": "{ (void)ot_song_hash(0); }",
    "ot_song_level": "{ (void)ot_song_level(0); }",
    "ot_song_duration": "{ (void)ot_song_duration(0); }",
    "ot_note_count": "{ (void)ot_note_count(0); }",
    "ot_note": "{ OtNote n; (void)ot_note(0, 0, &n); }",
    "ot_play": "{ OtSession* p = ot_play(0, -1, 1.0, 0); (void)p; }",
    "ot_session_free": "{ ot_session_free(0); }",
    "ot_advance": "{ OtJudged j[4]; (void)ot_advance(0, 0.0, true, j, 4); }",
    "ot_visible": "{ OtVisible v[4]; (void)ot_visible(0, 0.0, ot_travel_default(), v, 4); }",
    "ot_travel_default": "{ (void)ot_travel_default(); }",
    "ot_note_half_width": "{ (void)ot_note_half_width(); }",
    "ot_measure_width": "{ (void)ot_measure_width(); }",
    "ot_hit": "{ OtJudged j[4]; int32_t r; (void)ot_hit(0, false, 0.0, &r, j, 4); }",
    "ot_summary": "{ OtSummary s; ot_summary(0, &s); }",
    "ot_bpm_at": "{ (void)ot_bpm_at(0, 0.0); }",
    "ot_gogo_at": "{ (void)ot_gogo_at(0, 0.0, 0); }",
    "ot_face_at": "{ (void)ot_face_at(0, 0.0); }",
    "ot_note_shown": "{ (void)ot_note_shown(0, 0, 0); }",
}

ORDER = [
    "ot_version", "ot_travel_default", "ot_note_half_width", "ot_measure_width",
    "ot_load", "ot_song_free", "ot_song_title", "ot_song_hash", "ot_song_level",
    "ot_song_duration", "ot_note_count", "ot_note", "ot_play", "ot_session_free",
    "ot_advance", "ot_visible", "ot_hit", "ot_summary", "ot_string_free",
    "ot_bpm_at", "ot_gogo_at", "ot_face_at", "ot_note_shown",
]


def build(work: Path, tag: str, names):
    body = "\n  ".join(BODIES[n] for n in names)
    src = work / f"{tag}.c"
    src.write_text('#include "ourtaiko_core.h"\nint main(void){\n  ' + body + '\n  return 0;\n}\n',
                   encoding="utf-8")
    elf = work / f"{tag}.elf"
    velf = work / f"{tag}.velf"
    r = subprocess.run([
        str(BIN / "arm-vita-eabi-gcc"), "-Wl,-q", "-O2", "-I", str(INC), str(src),
        "-Wl,--start-group", str(CORE), "-Wl,--end-group", "-Wl,--gc-sections",
        "-lSceLibKernel_stub", "-lpthread", "-lc", "-lm", "-o", str(elf),
    ], capture_output=True, text=True, env=env, cwd=work)
    if r.returncode != 0:
        err = (r.stderr or "").strip().splitlines()
        print(f"{tag:10} LINK FAIL {err[-1] if err else ''}")
        return None, 0
    r2 = subprocess.run([str(BIN / "vita-elf-create"), str(elf), str(velf)],
                        capture_output=True, text=True, env=env, cwd=work)
    ok = r2.returncode == 0 and velf.exists()
    return ok, elf.stat().st_size


with tempfile.TemporaryDirectory(prefix="otcombo-", dir=ROOT / "build") as td:
    work = Path(td)

    print("== cumulative ==")
    failing = None
    for i in range(1, len(ORDER) + 1):
        names = ORDER[:i]
        ok, size = build(work, f"cum{i}", names)
        print(f"cum{i:02d} n={len(names):2d} size={size:9d} {'OK' if ok else 'CRASH/FAIL'}  last={names[-1]}")
        if ok is False:
            failing = names
            break

    if failing:
        print("\n== greedy removal (ddmin-ish) ==")
        cur = list(failing)
        changed = True
        while changed:
            changed = False
            for n in list(cur):
                if len(cur) == 1:
                    break
                cand = [x for x in cur if x != n]
                ok, size = build(work, "trial", cand)
                if ok is False:
                    cur = cand
                    changed = True
                    print(f"removed {n}: still fails, n={len(cur)}")
                    break
        print("\nMINIMAL FAILING SET:", cur)
        ok, size = build(work, "validate", cur)
        print("validate:", ok, size)
