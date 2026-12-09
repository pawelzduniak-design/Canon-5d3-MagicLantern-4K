"""
PC stand-in test of the test module's log writing (version 24.5): cuts the real block out of
modules/uhd32/uhd32.c (from "static char out[OUT_SIZE];" to the clip-end codes), builds tools/pc_test_log.c
around it with MSVC and runs it.

usage: pc_test_log.py <work dir> [<file for the output>]
"""
import os
import subprocess
import sys
from pathlib import Path

HERE = Path(__file__).resolve().parent
V = HERE.parent
WORK = Path(sys.argv[1]).resolve()
OUT = Path(sys.argv[2]).resolve() if len(sys.argv) > 2 else None
WORK.mkdir(parents=True, exist_ok=True)

src = (V / "modules" / "uhd32" / "uhd32.c").read_text(encoding="utf-8")
first = "static char out[OUT_SIZE];"
last = "/* ---- what ended a clip ---- */"
assert src.count(first) == 1 and src.count(last) == 1
block = src[src.index(first):src.index(last)]
(WORK / "log_block.inc").write_text(block, encoding="utf-8", newline="\n")
print("block cut out of uhd32.c: %d lines" % block.count("\n"))

exe = WORK / "pc_test_log.exe"
bats = list(Path(os.environ["ProgramFiles(x86)"]).glob("Microsoft Visual Studio/*/*/VC/Auxiliary/Build/vcvars64.bat"))
bats += list(Path(os.environ["ProgramFiles"]).glob("Microsoft Visual Studio/*/*/VC/Auxiliary/Build/vcvars64.bat"))
cmd = WORK / "build_pc_test_log.cmd"
cmd.write_text('@call "%s" >nul\n@if errorlevel 1 exit /b 1\n'
               '@cl /nologo /O1 /W3 /D_CRT_SECURE_NO_WARNINGS /I"%s" /Fe:"%s" /Fo:"%s\\\\" "%s"\n'
               % (bats[0], WORK, exe, WORK, HERE / "pc_test_log.c"))
b = subprocess.run(["cmd.exe", "/d", "/c", str(cmd)], cwd=WORK, capture_output=True, text=True, errors="replace", stdin=subprocess.DEVNULL)
print("build:", "ok" if b.returncode == 0 else "FAILED")
for l in [l for l in (b.stdout + b.stderr).split("\n") if "warning" in l or "error" in l][:30]:
    print("  ", l.strip()[-220:].encode("ascii", "replace").decode("ascii"))
if b.returncode:
    sys.exit(1)
r = subprocess.run([str(exe)], capture_output=True, text=True, errors="replace", stdin=subprocess.DEVNULL)
print(r.stdout)
if OUT:
    OUT.write_text(r.stdout, encoding="utf-8", newline="\n")
print("exit %d" % r.returncode)
sys.exit(r.returncode)
