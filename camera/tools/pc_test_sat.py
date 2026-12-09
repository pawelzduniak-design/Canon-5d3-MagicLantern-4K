"""
PC stand-in test of the "saturated clip" of version 24: cuts the real block out of modules/uhd32/uhd32.c, builds
tools/pc_test_sat.c around it with MSVC (real lossless_test.h and mlv_lite_status.h) and runs the scenarios.

usage: pc_test_sat.py <work dir> <mlv_lite folder with mlv_lite_status.h> [<file for the full output>]

The recorder and the cards are a model (see pc_test_sat.c); its MiB/s are inputs, not measurements.
"""
import os
import subprocess
import sys
from pathlib import Path

HERE = Path(__file__).resolve().parent
V21 = HERE.parent
WORK = Path(sys.argv[1]).resolve()
MLV = Path(sys.argv[2]).resolve()
OUT = Path(sys.argv[3]).resolve() if len(sys.argv) > 3 else None
WORK.mkdir(parents=True, exist_ok=True)

src = (V21 / "modules" / "uhd32" / "uhd32.c").read_text(encoding="utf-8")
first = '/* ---- version 21: the "saturated clip" ----'
last = "/* ---- version 9: the early start of the raw capture"
assert src.count(first) == 1 and src.count(last) == 1
block = src[src.index(first):src.index(last)]
(WORK / "sat_block.inc").write_text(block, encoding="utf-8", newline="\n")
# uhd32.c's log_speed (after the block in the file) is tested as it is, too
ls = "static void log_speed(const char * name, int v)\n{"
assert src.count(ls) == 1
(WORK / "log_speed.inc").write_text(src[src.index(ls):src.index("\n}\n", src.index(ls)) + 3], encoding="utf-8", newline="\n")
print("block cut out of uhd32.c: %d lines" % block.count("\n"))

exe = WORK / "pc_test_sat.exe"
bats = list(Path(os.environ["ProgramFiles(x86)"]).glob("Microsoft Visual Studio/*/*/VC/Auxiliary/Build/vcvars64.bat"))
bats += list(Path(os.environ["ProgramFiles"]).glob("Microsoft Visual Studio/*/*/VC/Auxiliary/Build/vcvars64.bat"))
cmd = WORK / "build_pc_test_sat.cmd"
cmd.write_text('@call "%s" >nul\n@if errorlevel 1 exit /b 1\n'
               '@cl /nologo /O1 /W3 /D_CRT_SECURE_NO_WARNINGS /I"%s" /I"%s" /I"%s" /Fe:"%s" /Fo:"%s\\\\" "%s"\n'
               % (bats[0], WORK, V21 / "modules" / "silent", MLV, exe, WORK, HERE / "pc_test_sat.c"))
b = subprocess.run(["cmd.exe", "/d", "/c", str(cmd)], cwd=WORK, capture_output=True, text=True, errors="replace", stdin=subprocess.DEVNULL)
print("build:", "ok" if b.returncode == 0 else "FAILED")
for l in [l for l in (b.stdout + b.stderr).split("\n") if "warning" in l or "error" in l][:30]:
    print("  ", l.strip()[-220:].encode("ascii", "replace").decode("ascii"))
if b.returncode:
    sys.exit(1)

full = []
bad = 0
for sc in ("standard", "dark", "fast", "early", "mismatch", "cfstall", "bothstall"):
    r = subprocess.run([str(exe), sc], capture_output=True, text=True, errors="replace", stdin=subprocess.DEVNULL)
    full.append(r.stdout)
    lines = r.stdout.split("\n")
    print("\n=== %s: exit %d" % (sc, r.returncode))
    for l in lines:
        if l.startswith(("scenario ", "phase ", "frames picked", "what the", "loads in", "   load ", "      at work", "      asleep", "screen at", "model:", "   FAILED", "SCENARIO", "saturated clip")):
            print(l[:230])
    print("   checks: %d ok, %d FAILED" % (sum(l.startswith("   ok") for l in lines), sum(l.startswith("   FAILED") for l in lines)))
    bad += r.returncode != 0
if OUT:
    OUT.write_text("\n".join(full), encoding="utf-8", newline="\n")
print("\n%s" % ("ALL SCENARIOS OK" if not bad else "%d SCENARIOS FAILED" % bad))
sys.exit(1 if bad else 0)
