"""
PC test of modules/mlv_lite/lean_view.h of version 24 (the header the recorder is built with): builds
tools/pc_test_lean.c with MSVC and runs it.

usage: pc_test_lean.py <work dir> [<file for the full output>]
"""
import os
import subprocess
import sys
from pathlib import Path

HERE = Path(__file__).resolve().parent
VER = HERE.parent
WORK = Path(sys.argv[1]).resolve()
OUT = Path(sys.argv[2]).resolve() if len(sys.argv) > 2 else None
WORK.mkdir(parents=True, exist_ok=True)

exe = WORK / "pc_test_lean.exe"
bats = list(Path(os.environ["ProgramFiles(x86)"]).glob("Microsoft Visual Studio/*/*/VC/Auxiliary/Build/vcvars64.bat"))
bats += list(Path(os.environ["ProgramFiles"]).glob("Microsoft Visual Studio/*/*/VC/Auxiliary/Build/vcvars64.bat"))
cmd = WORK / "build_pc_test_lean.cmd"
cmd.write_text('@call "%s" >nul\n@if errorlevel 1 exit /b 1\n'
               '@cl /nologo /O1 /W3 /D_CRT_SECURE_NO_WARNINGS /I"%s" /Fe:"%s" /Fo:"%s\\\\" "%s"\n'
               % (bats[0], VER / "modules" / "mlv_lite", exe, WORK, HERE / "pc_test_lean.c"))
b = subprocess.run(["cmd.exe", "/d", "/c", str(cmd)], cwd=WORK, capture_output=True, text=True, errors="replace",
                   stdin=subprocess.DEVNULL)
print("build:", "ok" if b.returncode == 0 else "FAILED")
for l in [l for l in (b.stdout + b.stderr).split("\n") if "warning" in l or "error" in l][:30]:
    print("  ", l.strip()[-220:].encode("ascii", "replace").decode("ascii"))
if b.returncode:
    sys.exit(1)
r = subprocess.run([str(exe)], capture_output=True, text=True, errors="replace", stdin=subprocess.DEVNULL)
print(r.stdout[-6000:])
if OUT:
    OUT.write_text(r.stdout, encoding="utf-8", newline="\n")
print("exit", r.returncode)
sys.exit(r.returncode)
