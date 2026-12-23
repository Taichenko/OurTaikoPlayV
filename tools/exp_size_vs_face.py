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

BODIES = {
    "ot_version": "{ (void)ot_version(); }",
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
    "ot_string_free": "{ ot_string_free(0); }",
    "ot_bpm_at": "{ (void)ot_bpm_at(0, 0.0); }",
    "ot_gogo_at": "{ (void)ot_gogo_at(0, 0.0, 0); }",
    "ot_face_at": "{ (void)ot_face_at(0, 0.0); }",
    "ot_note_shown": "{ (void)ot_note_shown(0, 0, 0); }",
}

ORDER21 = [
    "ot_version", "ot_travel_default", "ot_note_half_width", "ot_measure_width",
    "ot_load", "ot_song_free", "ot_song_title", "ot_song_hash", "ot_song_level",
    "ot_song_duration", "ot_note_count", "ot_note", "ot_play", "ot_session_free",
    "ot_advance", "ot_visible", "ot_hit", "ot_summary", "ot_string_free",
    "ot_bpm_at", "ot_gogo_at",
]

CASES = {
    "face_alone": (["ot_version", "ot_face_at"], ""),
    "cum21": (ORDER21, ""),
    "cum21+face": (ORDER21 + ["ot_face_at"], ""),
    "cum21+shown": (ORDER21 + ["ot_note_shown"], ""),
    "cum21+face+shown": (ORDER21 + ["ot_face_at", "ot_note_shown"], ""),
    # size probes: inflate the C main without touching the Rust code
    "cum21+pad4k": (ORDER21, "static volatile unsigned char pad4k[4096]; pad4k[0]=1;"),
    "cum21+pad64k": (ORDER21, "static volatile unsigned char pad64k[65536]; pad64k[0]=1;"),
    "cum21+pad256k": (ORDER21, "static volatile unsigned char pad256k[262144]; pad256k[0]=1;"),
}


def build(work, tag, names, extra):
    body = "\n  ".join(BODIES[n] for n in names)
    plain = []
    for n in names:
        plain.append(BODIES[n])
    src = work / f"{tag}.c"
    src.write_text('#include "ourtaiko_core.h"\nint main(void){\n  ' + extra + '\n  ' + body +
                   '\n  return 0;\n}\n', encoding="utf-8")
    elf = work / f"{tag}.elf"
    velf = work / f"{tag}.velf"
    r = subprocess.run([
        str(B / "arm-vita-eabi-gcc"), "-Wl,-q", "-O2", "-I", str(INC), str(src),
        "-Wl,--start-group", str(CORE), "-Wl,--end-group", "-Wl,--gc-sections",
        "-lSceLibKernel_stub", "-lpthread", "-lc", "-lm", "-o", str(elf),
    ], capture_output=True, text=True, env=env, cwd=work)
    if r.returncode != 0:
        print(f"{tag:18} LINK FAIL")
        print("   ", "\n    ".join((r.stderr or "").strip().splitlines()[-6:]))
        return
    r2 = subprocess.run([str(B / "vita-elf-create"), str(elf), str(velf)],
                        capture_output=True, text=True, env=env, cwd=work)
    ok = r2.returncode == 0 and velf.exists()
    print(f"{tag:18} elf={elf.stat().st_size:9} vec={r2.returncode:11} {'OK' if ok else 'CRASH'}")


with tempfile.TemporaryDirectory(dir=ROOT / "build") as td:
    work = Path(td)
    for tag, (names, extra) in CASES.items():
        build(work, tag, names, extra)
