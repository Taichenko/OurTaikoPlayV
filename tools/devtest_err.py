import os, subprocess
from pathlib import Path
V = Path(os.environ["USERPROFILE"]) / "vitasdk"
env = os.environ.copy()
env["PATH"] = str(V / "bin") + os.pathsep + env["PATH"]
env["VITASDK"] = str(V)
w = Path(r"D:\OurTaikoPlayV\build\spike")
r = subprocess.run([str(V / "bin" / "vita-elf-create.exe"), str(w / "ourtaiko_spike"), str(w / "t6.velf")],
                   capture_output=True, text=True, env=env, cwd=w)
print("rc", r.returncode)
print("stdout tail:", r.stdout[-500:])
print("stderr:", r.stderr[-2000:])
