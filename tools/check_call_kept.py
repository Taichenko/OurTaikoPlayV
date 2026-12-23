import os, subprocess, tempfile
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
V = Path(os.environ.get("VITASDK") or Path.home() / "vitasdk")
B = V / "bin"
CORE = ROOT / "port" / "rust" / "target" / "armv7-sony-vita-newlibeabihf" / "release" / "libourtaiko_core.a"
INC = ROOT / "port" / "rust" / "include"
env = os.environ.copy()
env["PATH"] = str(B) + os.pathsep + env["PATH"]
env["VITASDK"] = str(V)

src_text = '#include "ourtaiko_core.h"\nint main(void){ OtSong* s = ot_load(0,0,0,0); (void)s; return 0; }\n'

with tempfile.TemporaryDirectory(dir=ROOT / "build") as td:
    w = Path(td)
    src = w / "t.c"
    src.write_text(src_text)
    elf = w / "t.elf"
    r = subprocess.run([
        str(B / "arm-vita-eabi-gcc"), "-Wl,-q", "-O2", "-I", str(INC), str(src),
        "-Wl,--start-group", str(CORE), "-Wl,--end-group", "-Wl,--gc-sections",
        "-lSceLibKernel_stub", "-lpthread", "-lc", "-lm", "-o", str(elf),
    ], capture_output=True, text=True, env=env)
    print("rc", r.returncode, r.stderr[-800:] if r.returncode else "")
    print("size", elf.stat().st_size if elf.exists() else None)
    nm = subprocess.run([str(B / "arm-vita-eabi-nm"), str(elf)], capture_output=True, text=True)
    hits = [l for l in nm.stdout.splitlines() if "ot_load" in l or "tja" in l or "Taiko" in l]
    print("\n".join(hits[:30]), "count", len(hits))
    obj = subprocess.run([str(B / "arm-vita-eabi-objdump"), "-d", str(elf)], capture_output=True, text=True)
    calls = [l for l in obj.stdout.splitlines() if "bl" in l and ("ot_load" in l or "load" in l)]
    print("\n".join(calls[:10]))
