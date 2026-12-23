import os
import re
import subprocess
import tempfile
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
V = Path(os.environ.get("VITASDK") or Path.home() / "vitasdk")
B = V / "bin"
CORE = ROOT / "port" / "rust" / "target" / "armv7-sony-vita-newlibeabihf" / "release" / "libourtaiko_core.a"
INC_RUST = ROOT / "port" / "rust" / "include"
SRC = ROOT / "port" / "spike" / "main.c"
env = os.environ.copy()
env["PATH"] = str(B) + os.pathsep + env["PATH"]
env["VITASDK"] = str(V)

CC = str(B / "arm-vita-eabi-gcc")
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

T = SRC.read_text(encoding="utf-8")
DISP = "  // ---- put the same report on screen"
CHART = "  chart_len = read_chart();"
WRITE = "  write_report();"


def strip_display(t):
    return t[:t.index(DISP)] + "  sceKernelExitProcess(0);\n  return 0;\n}\n"


def strip_chart(t):
    return t[:t.index(CHART)] + t[t.index(WRITE):]


def noop_out(t):
    # replace the body of out() with a no-op, keeping the signature
    a = t.index("static void out(const char* fmt, ...) {")
    b = t.index("\n}\n", a) + 3
    return t[:a] + "static void out(const char* fmt, ...) { (void)fmt; }\n" + t[b:]


def strip_pvf_text(t):
    t = t.replace("  vita2d_pvf* font = vita2d_load_default_pvf();\n", "")
    t = t.replace("      vita2d_pvf_draw_text(font, 10, y, 0xFFFFFFFF, 1.0f, line);\n", "")
    t = t.replace("  vita2d_free_pvf(font);\n", "")
    return t


def keep_only_version(t):
    # keep main() start, out(), write_report() and the screen loop; drop the chart/judgement work
    a = t.index("  report_len = 0;")
    b = t.index(WRITE)
    return t[:a] + '  report_len = 0;\n  out("core: %s\\n", ot_version());\n' + t[b:]


VARIANTS = {
    "full": T,
    "no_display": strip_display(T),
    "no_chart": strip_chart(T),
    "noop_out": noop_out(T),
    "no_pvf_text": strip_pvf_text(T),
    "version_only_display": keep_only_version(T),
    "no_display_no_chart": strip_chart(strip_display(T)),
}


def build(work, tag, text):
    src = work / (tag + ".c")
    src.write_text(text, encoding="utf-8")
    obj = work / (tag + ".o")
    r = subprocess.run([CC] + CFLAGS + ["-I", str(INC_RUST), "-c", str(src), "-o", str(obj)],
                       capture_output=True, text=True, env=env, cwd=work)
    if r.returncode != 0:
        print(f"{tag:22} COMPILE FAIL {r.stderr.strip().splitlines()[-1] if r.stderr.strip() else ''}")
        return
    elf = work / (tag + ".elf")
    r = subprocess.run([CC] + CFLAGS + LDFLAGS + [str(obj)] + LIBS + ["-o", str(elf)],
                       capture_output=True, text=True, env=env, cwd=work)
    if r.returncode != 0:
        print(f"{tag:22} LINK FAIL {r.stderr.strip().splitlines()[-1] if r.stderr.strip() else ''}")
        return
    r2 = subprocess.run([VEC, str(elf), str(work / (tag + ".velf"))],
                        capture_output=True, text=True, env=env, cwd=work)
    ok = r2.returncode == 0
    print(f"{tag:22} elf={elf.stat().st_size:9} vec={r2.returncode:11} {'OK' if ok else 'CRASH'}")


with tempfile.TemporaryDirectory(dir=ROOT / "build", prefix="otsrc-") as td:
    w = Path(td)
    for tag, text in VARIANTS.items():
        build(w, tag, text)
