import os
import subprocess
import sys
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

CASES = {
    "baseline": "return 0;",
    "ot_version": "return ot_version() == 0;",
    "ot_string_free": "ot_string_free(0); return 0;",
    "ot_load": "OtSong* s = ot_load(0, 0, 0, 0); return s != 0;",
    "ot_load_free": "OtSong* s = ot_load(0, 0, 0, 0); ot_song_free(s); return 0;",
    "ot_song_info": "const OtSong* s = 0; return (int)(ot_song_title(s) != 0) + (int)(ot_song_hash(s) != 0) + ot_song_level(s) + (int)ot_song_duration(s);",
    "ot_notes": "const OtSong* s = 0; OtNote n; return (int)ot_note_count(s) + (int)ot_note(s, 0, &n);",
    "ot_play": "OtSession* p = ot_play(0, -1, 1.0, 0); return p != 0;",
    "ot_play_free": "OtSession* p = ot_play(0, -1, 1.0, 0); ot_session_free(p); return 0;",
    "ot_advance": "OtJudged j[4]; return (int)ot_advance(0, 0.0, true, j, 4);",
    "ot_hit": "OtJudged j[4]; int32_t r; return (int)ot_hit(0, false, 0.0, &r, j, 4);",
    "ot_summary": "OtSummary s; ot_summary(0, &s); return s.hits;",
    "ot_visible": "OtVisible v[4]; return (int)ot_visible(0, 0.0, ot_travel_default(), v, 4);",
    "ot_misc": "return (int)ot_bpm_at(0, 0.0) + ot_gogo_at(0, 0.0, 0) + ot_face_at(0, 0.0) + (int)ot_note_shown(0, 0, 0);",
}

INCLUDES = [
    str(INC),
]


def run_case(name: str, body: str, work: Path):
    main = work / f"{name}.c"
    main.write_text('#include "ourtaiko_core.h"\nint main(void){ ' + body + ' }\n', encoding="utf-8")
    elf = work / f"{name}.elf"
    velf = work / f"{name}.velf"
    link = [
        str(BIN / "arm-vita-eabi-gcc"),
        "-Wl,-q", "-O2",
        "-I", str(INC),
        str(main),
        "-Wl,--start-group", str(CORE), "-Wl,--end-group",
        "-Wl,--gc-sections",
        "-lSceLibKernel_stub", "-lpthread", "-lc", "-lm",
        "-o", str(elf),
    ]
    r = subprocess.run(link, capture_output=True, text=True, env=env, cwd=work)
    if r.returncode != 0:
        print(f"{name:16} LINK FAIL rc={r.returncode}  {r.stderr.strip().splitlines()[-1] if r.stderr.strip() else ''}")
        return None
    r2 = subprocess.run([str(BIN / "vita-elf-create"), str(elf), str(velf)],
                        capture_output=True, text=True, env=env, cwd=work)
    ok = r2.returncode == 0 and velf.exists()
    size = elf.stat().st_size
    print(f"{name:16} elf={size:9}  vec_rc={r2.returncode:11}  {'OK' if ok else 'CRASH'}")
    return ok


with tempfile.TemporaryDirectory(prefix="otbisect-", dir=ROOT / "build") as td:
    work = Path(td)
    for name, body in CASES.items():
        try:
            run_case(name, body, work)
        except Exception as e:
            print(f"{name:16} EXC {e}")
