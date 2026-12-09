"""PC test of version 28.1 (E123): the recorder's 4 GB limit per card on the REAL code of mlv_lite.c. Cuts file_size_limit,
write_frames_to_card and the block of the clip's start that sets the limit (chunk_pre / chunk_big) out of the given
mlv_lite.c, builds tools/pc_test_big281.c around them with MSVC and runs it. See pc_test_big281.c for what is checked.

usage: pc_test_big281.py <work dir> <mlv_lite.c> <lossless_test.h folder> [<out file>]
On version 28's mlv_lite.c (one limit for both cards) the cut fails: that version has no per-card limit.
"""
import os
import re
import subprocess
import sys
from pathlib import Path

HERE = Path(__file__).resolve().parent
WORK = Path(sys.argv[1]).resolve()
SRC = Path(sys.argv[2]).resolve()
HDR = Path(sys.argv[3]).resolve()
OUT = Path(sys.argv[4]).resolve() if len(sys.argv) > 4 else None
WORK.mkdir(parents=True, exist_ok=True)
src = SRC.read_text(encoding="utf-8").replace("\r\n", "\n")


def braces_from(text, start):
    """text from start to the brace that closes the first '{' after start"""
    i = text.index("{", start)
    depth = 0
    for j in range(i, len(text)):
        if text[j] == "{":
            depth += 1
        elif text[j] == "}":
            depth -= 1
            if depth == 0:
                return text[start:j + 1]
    raise SystemExit("no closing brace")


decl = re.search(r"^static GUARDED_BY\(RawRecTask\) int file_size_limit\[MAX_WRITER_THREADS\] = \{0\};.*$", src, re.M)
if not decl:
    raise SystemExit("file_size_limit[MAX_WRITER_THREADS] not found: not a recorder of version 28.1")
a = src.index("int write_frames_to_card(FILE** pf, void* ptr, int group_size, int num_frames, int thread)\n{")
fun = "static " + braces_from(src, a)
a = src.index("            struct lossless_test * lt246 = lossless_test5_get();\n            if (lt246 && lt246->chunk_pre)")
blk = braces_from(src, a)
inc = decl.group(0) + "\n" + fun + "\n\nstatic void clip_limits(void)\n{\n" + blk + "\n}\n"
(WORK / "big_cut.inc").write_text(inc, encoding="utf-8")
print("cut out of %s: file_size_limit, write_frames_to_card (%d lines), the clip's start (%d lines)"
      % (SRC, fun.count("\n"), blk.count("\n")))

exe = WORK / "pc_test_big281.exe"
bats = list(Path(os.environ["ProgramFiles(x86)"]).glob("Microsoft Visual Studio/*/*/VC/Auxiliary/Build/vcvars64.bat"))
bats += list(Path(os.environ["ProgramFiles"]).glob("Microsoft Visual Studio/*/*/VC/Auxiliary/Build/vcvars64.bat"))
cmd = WORK / "build_pc_test_big281.cmd"
cmd.write_text('@call "%s" >nul\n@if errorlevel 1 exit /b 1\n'
               '@cl /nologo /O1 /W3 /D_CRT_SECURE_NO_WARNINGS /I"%s" /I"%s" /Fe:"%s" /Fo:"%s\\\\" "%s"\n'
               % (bats[0], WORK, HDR, exe, WORK, HERE / "pc_test_big281.c"))
b = subprocess.run(["cmd.exe", "/d", "/c", str(cmd)], cwd=WORK, capture_output=True, text=True, errors="replace",
                   stdin=subprocess.DEVNULL)
print("build:", "ok" if b.returncode == 0 else "FAILED")
for line in [x for x in (b.stdout + b.stderr).split("\n") if " error" in x or "warning" in x][:30]:
    print("  ", line.strip()[-220:])
if b.returncode:
    sys.exit(2)
r = subprocess.run([str(exe)], capture_output=True, text=True, stdin=subprocess.DEVNULL, timeout=120)
print(r.stdout)
if OUT:
    OUT.write_text(r.stdout, encoding="utf-8", newline="\n")
sys.exit(r.returncode)
