import os, subprocess, tempfile
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
V = Path(os.environ.get("VITASDK") or Path.home() / "vitasdk")
B = V / "bin"
CORE = ROOT / "port" / "rust" / "target" / "armv7-sony-vita-newlibeabihf" / "release" / "libourtaiko_core.a"
INC = ROOT / "port" / "rust" / "include"
SRC = ROOT / "port" / "spike" / "main.c"
env = os.environ.copy(); env["PATH"] = str(B) + os.pathsep + env["PATH"]; env["VITASDK"] = str(V)

LIBS = ["-Wl,--start-group", str(CORE), "-Wl,--end-group", "-lvita2d", "-lScePvf_stub", "-lSceGxm_stub",
        "-lSceDisplay_stub", "-lSceCtrl_stub", "-lSceKernelThreadMgr_stub", "-lScePower_stub",
        "-lSceKernelModulemgr_stub", "-lSceCommonDialog_stub", "-lSceAppMgr_stub", "-lSceLibKernel_stub",
        "-lpthread", "-lc", "-lm"]

for tag, opts in [("O0", ["-O0"]), ("O1", ["-O1"]), ("Os", ["-Os"]), ("no_auto_init", ["-O2", "-fno-trivial-auto-var-init"])]:
    with tempfile.TemporaryDirectory(dir=ROOT / "build", prefix="otopt-") as td:
        w = Path(td)
        obj = w / "m.o"; elf = w / "m.elf"
        flags = ["-Wl,-q"] + opts + ["-ffp-contract=off", "-Wall", "-Wextra"]
        r = subprocess.run([str(B / "arm-vita-eabi-gcc")] + flags + ["-I", str(INC), "-c", str(SRC), "-o", str(obj)],
                           capture_output=True, text=True, env=env, cwd=w)
        if r.returncode != 0:
            print(tag, "COMPILE FAIL", r.stderr.strip().splitlines()[-1] if r.stderr.strip() else ""); continue
        r = subprocess.run([str(B / "arm-vita-eabi-gcc")] + flags + ["-Wl,-z,nocopyreloc", "-Wl,--gc-sections", str(obj)] + LIBS + ["-o", str(elf)],
                           capture_output=True, text=True, env=env, cwd=w)
        if r.returncode != 0:
            print(tag, "LINK FAIL", r.stderr.strip().splitlines()[-1] if r.stderr.strip() else ""); continue
        r2 = subprocess.run([str(B / "vita-elf-create"), str(elf), str(w / "m.velf")], capture_output=True, text=True, env=env, cwd=w)
        print(f"{tag:14} elf={elf.stat().st_size:9} vec={r2.returncode:11} {'OK' if r2.returncode==0 else 'CRASH'}")
