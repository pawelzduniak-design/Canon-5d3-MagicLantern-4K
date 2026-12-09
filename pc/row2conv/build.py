"""Builds row2conv.exe with MSVC (x64, /O2): row2conv.c + lj92_dec.h (the project's LJ92 decoder)."""
import os
import subprocess
import sys
from pathlib import Path

HERE = Path(__file__).resolve().parent
bats = list(Path(os.environ["ProgramFiles(x86)"]).glob("Microsoft Visual Studio/*/*/VC/Auxiliary/Build/vcvars64.bat"))
bats += list(Path(os.environ["ProgramFiles"]).glob("Microsoft Visual Studio/*/*/VC/Auxiliary/Build/vcvars64.bat"))
cmd = HERE / "build_row2conv.cmd"
cmd.write_text('@call "%s" >nul\n@if errorlevel 1 exit /b 1\n'
               '@cl /nologo /O2 /W3 /D_CRT_SECURE_NO_WARNINGS /Fe:"%s" /Fo:"%s\\\\" "%s"\n'
               % (bats[0], HERE / "row2conv.exe", HERE, HERE / "row2conv.c"))
b = subprocess.run(["cmd.exe", "/d", "/c", str(cmd)], cwd=HERE, capture_output=True, text=True, errors="replace",
                   stdin=subprocess.DEVNULL)
print("\n".join(l for l in (b.stdout + b.stderr).split("\n") if l.strip() and "vswhere" not in l and "operable" not in l))
print("build:", "ok" if b.returncode == 0 else "FAILED")
sys.exit(b.returncode)
