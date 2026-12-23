import os
import subprocess
import tempfile
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
V = Path(os.environ.get("VITASDK") or Path.home() / "vitasdk")
B = V / "bin"
CORE = ROOT / "port" / "rust" / "target" / "armv7-sony-vita-newlibeabihf" / "release" / "libourtaiko_core.a"
INC_RUST = ROOT / "port" / "rust" / "include"
MAIN_SRC = ROOT / "port" / "spike" / "main.c"
env = os.environ.copy()
env["PATH"] = str(B) + os.pathsep + env["PATH"]
env["VITASDK"] = str(V)

CC = str(B / "arm-vita-eabi-gcc")
AR = str(B / "arm-vita-eabi-ar")
VEC = str(B / "vita-elf-create")

CFLAGS = ["-Wl,-q", "-O3", "-DNDEBUG", "-O2", "-ffp-contract=off", "-Wall", "-Wextra"]

LIBS = [
    "-Wl,--start-group", str(CORE), "-Wl,--end-group",
    "-lvita2d", "-lScePvf_stub", "-lSceGxm_stub", "-lSceDisplay_stub", "-lSceCtrl_stub",
    "-lSceKernelThreadMgr_stub", "-lScePower_stub", "-lSceKernelModulemgr_stub",
    "-lSceCommonDialog_stub", "-lSceAppMgr_stub", "-lSceLibKernel_stub",
    "-lpthread", "-lc", "-lm",
]
LDFLAGS = ["-Wl,-z,nocopyreloc", "-Wl,--gc-sections"]


def run(cmd, cwd):
    r = subprocess.run(cmd, capture_output=True, text=True, env=env, cwd=cwd)
    if r.returncode != 0:
        print("FAIL:", " ".join(cmd[:3]), "...", "\n", (r.stderr or "")[-700:])
    return r


with tempfile.TemporaryDirectory(dir=ROOT / "build", prefix="otrepro-") as td:
    w = Path(td)

    def build(tag, src: Path):
        obj = w / (tag + ".o")
        r = run([CC] + CFLAGS + ["-I", str(INC_RUST), "-c", str(src), "-o", str(obj)], w)
        if r.returncode != 0:
            return None
        elf = w / (tag + ".elf")
        r = run([CC] + CFLAGS + LDFLAGS + [str(obj)] + LIBS + ["-o", str(elf)], w)
        if r.returncode != 0:
            return None
        r2 = subprocess.run([VEC, str(elf), str(w / (tag + ".velf"))],
                            capture_output=True, text=True, env=env, cwd=w)
        ok = r2.returncode == 0 and (w / (tag + ".velf")).exists()
        print(f"{tag:24} elf={elf.stat().st_size:9} vec={r2.returncode:11} {'OK' if ok else 'CRASH'}")
        return ok

    # exact reproduction of the CMake target
    build("spike_exact", MAIN_SRC)

    # variant: drop the whole logging + TJA blocks, keep only the loop skeleton
    text = MAIN_SRC.read_text(encoding="utf-8")
    print("main.c length:", len(text))
