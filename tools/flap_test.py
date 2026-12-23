import os
import subprocess
import tempfile
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
V = Path(os.environ.get("VITASDK") or Path.home() / "vitasdk")
B = V / "bin"
CORE = ROOT / "port" / "rust" / "target" / "armv7-sony-vita-newlibeabihf" / "release" / "libourtaiko_core.a"
INC = ROOT / "port" / "rust" / "include"
env = os.environ.copy()
env["PATH"] = str(B) + os.pathsep + env["PATH"]
env["VITASDK"] = str(V)

# 1) Re-run vita-elf-create on the original failing spike ELF several times.
spike = ROOT / "build" / "spike" / "ourtaiko_spike"
print("== original spike ELF ==")
for i in range(3):
    out = ROOT / "build" / "spike" / f"retry{i}.velf"
    r = subprocess.run([str(B / "vita-elf-create"), str(spike), str(out)],
                       capture_output=True, text=True, env=env)
    print(f"  run {i}: rc={r.returncode} velf={out.exists()}")

# 2) Rebuild the cum22 set in five fresh directories and try each.
BODY = '{ (void)ot_version(); } { (void)ot_travel_default(); } { (void)ot_note_half_width(); } ' \
       '{ (void)ot_measure_width(); } { OtSong* s = ot_load(0, 0, 0, 0); (void)s; } ' \
       '{ ot_song_free(0); } { (void)ot_song_title(0); } { (void)ot_song_hash(0); } ' \
       '{ (void)ot_song_level(0); } { (void)ot_song_duration(0); } { (void)ot_note_count(0); } ' \
       '{ OtNote n; (void)ot_note(0, 0, &n); } { OtSession* p = ot_play(0, -1, 1.0, 0); (void)p; } ' \
       '{ ot_session_free(0); } { OtJudged j[4]; (void)ot_advance(0, 0.0, true, j, 4); } ' \
       '{ OtVisible v[4]; (void)ot_visible(0, 0.0, ot_travel_default(), v, 4); } ' \
       '{ OtJudged j[4]; int32_t r; (void)ot_hit(0, false, 0.0, &r, j, 4); } ' \
       '{ OtSummary s; ot_summary(0, &s); } { ot_string_free(0); } { (void)ot_bpm_at(0, 0.0); } ' \
       '{ (void)ot_gogo_at(0, 0.0, 0); } { (void)ot_face_at(0, 0.0); }'
print("== cum22 rebuilt in fresh dirs ==")
for i in range(5):
    with tempfile.TemporaryDirectory(dir=ROOT / "build", prefix="otflap-") as td:
        w = Path(td)
        src = w / f"c{i}.c"
        src.write_text('#include "ourtaiko_core.h"\nint main(void){ ' + BODY + ' return 0; }\n')
        elf = w / f"c{i}.elf"
        r = subprocess.run([
            str(B / "arm-vita-eabi-gcc"), "-Wl,-q", "-O2", "-I", str(INC), str(src),
            "-Wl,--start-group", str(CORE), "-Wl,--end-group", "-Wl,--gc-sections",
            "-lSceLibKernel_stub", "-lpthread", "-lc", "-lm", "-o", str(elf),
        ], capture_output=True, text=True, env=env, cwd=w)
        if r.returncode != 0:
            print(f"  run {i}: LINK FAIL")
            continue
        r2 = subprocess.run([str(B / "vita-elf-create"), str(elf), str(w / f"c{i}.velf")],
                            capture_output=True, text=True, env=env, cwd=w)
        print(f"  run {i}: elf={elf.stat().st_size} vec={r2.returncode}")
