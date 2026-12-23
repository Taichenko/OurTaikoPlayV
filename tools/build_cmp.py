import os, subprocess
from pathlib import Path

V = Path(os.environ["USERPROFILE"]) / "vitasdk"
B = V / "bin"
CORE = Path(r"D:\OurTaikoPlayV\port\rust\target\armv7-sony-vita-newlibeabihf\release\libourtaiko_core.a")
INC = Path(r"D:\OurTaikoPlayV\port\rust\include")
SRC = Path(r"D:\OurTaikoPlayV\port\spike\main.c")
env = os.environ.copy(); env["PATH"] = str(B) + os.pathsep + env["PATH"]; env["VITASDK"] = str(V)
LIBS = ["-Wl,--start-group", str(CORE), "-Wl,--end-group", "-lvita2d", "-lScePvf_stub", "-lSceGxm_stub",
        "-lSceDisplay_stub", "-lSceCtrl_stub", "-lSceKernelThreadMgr_stub", "-lScePower_stub",
        "-lSceKernelModulemgr_stub", "-lSceCommonDialog_stub", "-lSceAppMgr_stub", "-lSceLibKernel_stub",
        "-lpthread", "-lc", "-lm"]

for tag, opt in [("O2", "-O2"), ("Os", "-Os")]:
    w = Path(r"D:\OurTaikoPlayV\build") / f"cmp_{tag}"
    w.mkdir(parents=True, exist_ok=True)
    obj, elf = w / "m.o", w / "m.elf"
    flags = ["-Wl,-q", opt, "-ffp-contract=off"]
    r = subprocess.run([str(B / "arm-vita-eabi-gcc.exe")] + flags + ["-I", str(INC), "-c", str(SRC), "-o", str(obj)],
                       capture_output=True, text=True, env=env, cwd=w)
    r = subprocess.run([str(B / "arm-vita-eabi-gcc.exe")] + flags + ["-Wl,-z,nocopyreloc", "-Wl,--gc-sections", str(obj)] + LIBS + ["-o", str(elf)],
                       capture_output=True, text=True, env=env, cwd=w)
    r2 = subprocess.run([str(B / "vita-elf-create.exe"), str(elf), str(w / "m.velf")], capture_output=True, text=True, env=env, cwd=w)
    print(tag, "elf", elf.stat().st_size, "vec", r2.returncode)
    for line in subprocess.run([str(B / "arm-vita-eabi-readelf.exe"), "-lW", str(elf)], capture_output=True, text=True).stdout.splitlines():
        if "LOAD" in line:
            print("   ", line.strip())
    for line in subprocess.run([str(B / "arm-vita-eabi-readelf.exe"), "-SW", str(elf)], capture_output=True, text=True).stdout.splitlines():
        if any(k in line for k in (".text ", ".rodata ", ".data ", ".bss ", ".ARM.exidx")):
            print("   ", line.strip()[:120])
