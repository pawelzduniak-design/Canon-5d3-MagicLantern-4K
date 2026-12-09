"""
PC test of the recorder's decisions that depend on the test's settings, on the REAL code of mlv_lite.c (version 25.2):
cuts the functions and blocks out of the given mlv_lite.c, builds tools/pc_test_rec25.c around them with MSVC and runs it.
See pc_test_rec25.c for what is checked. The memory map is the one the camera logged (a log with "pieces as address+KiB").

usage: pc_test_rec25.py <work dir> <mlv_lite.c> <lossless_test.h folder> <rows_copy.h> <camera log with the map> [<out file>]

Run on version 25.1's mlv_lite.c it has to FAIL at "split captures" with 7,499,776 bytes (that is what the camera showed on
2026-12-06 17:02); on 25.2's it has to pass.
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
ROWS = Path(sys.argv[4]).resolve()
MAPLOG = Path(sys.argv[5]).resolve()
OUT = Path(sys.argv[6]).resolve() if len(sys.argv) > 6 else None
WORK.mkdir(parents=True, exist_ok=True)
src = SRC.read_text(encoding="utf-8")
lines = src.split("\n")


def cut_function(name):
    """the definition of a function, with an attribute line right above it, to its closing brace"""
    pat = re.compile(r"^(static\s+)?[\w\s\*]*\b%s\(" % re.escape(name))
    for i, l in enumerate(lines):
        if pat.match(l) and not l.rstrip().endswith(";"):
            start = i
            if i > 0 and re.match(r"^static\s+(REQUIRES\([^)]*\)|NO_THREAD_SAFETY_ANALYSIS)\s*$", lines[i - 1]):
                start = i - 1
            j = i
            while "{" not in lines[j]:
                j += 1
            depth = 0
            for k in range(j, len(lines)):
                depth += lines[k].count("{") - lines[k].count("}")
                if depth == 0:
                    return "\n".join(lines[start:k + 1]) + "\n"
    raise SystemExit("function %s not found" % name)


def cut_between(first, last, what):
    if src.count(first) != 1 or src.count(last) < 1:
        raise SystemExit("%s: markers found %d / %d times" % (what, src.count(first), src.count(last)))
    i = src.index(first)
    j = src.index(last, i)
    return src[i:j]


slot = cut_between("struct frame_slot\n{", "\n};\n", "struct frame_slot") + "\n};\n"
fsize = cut_between("    int frame_size_padded = (VIDF_HDR_SIZE", "    update_cropping_offsets();", "frame size")
funcs = "".join(cut_function(n) for n in ("alloc_fullsize_buffer", "add_reserved_slots", "add_mem_suite",
                                          "allocate_frame_slots", "caprows_area", "caprows_wanted"))
err = cut_between("            if (compressed_size < 0)\n            {\n                compression_failed = 1;\n",
                  "            DeleteMemorySuite(outSuite);", "error branch")
v25 = cut_between("            if (lt23 && clip_frame && compressed_size > 0 && !stale)\n",
                  "            if (compression_failed)\n            {\n                free_slot(slot_index);", "version 25 block")
# version 25.4: the clip files' change at the 4 GB limit: from the SD card's helpers (25.4) or the timing helpers (24.6)
# to the end of write_frames_to_card
fmark = "/* version 25.4: the next file of a clip on the SD card."
if fmark not in src:
    fmark = "/* version 24.6: what a file change at the 4 GB limit takes"
filecode = cut_between(fmark, "/* This saves a group of frames", "file change helpers") + cut_function("write_frames_to_card")
(WORK / "rec_file.inc").write_text(filecode, encoding="utf-8")
m = re.search(r"#define ROWS_LESS\s+(\d+)", ROWS.read_text(encoding="utf-8"))
(WORK / "rec_defs.inc").write_text("#define ROWS_LESS %s\n" % m.group(1), encoding="utf-8")
(WORK / "rec_slot.inc").write_text(slot, encoding="utf-8")
(WORK / "rec_frame_size.inc").write_text(fsize, encoding="utf-8")
(WORK / "rec_funcs.inc").write_text(funcs, encoding="utf-8")
(WORK / "rec_err_branch.inc").write_text(err, encoding="utf-8")
(WORK / "rec_v25_block.inc").write_text(v25, encoding="utf-8")

# the camera's memory map
maptext = MAPLOG.read_text(encoding="utf-8", errors="replace").split("\n")
shoot, srm = [], []
for ln in maptext[:200]:
    mm = re.match(r"\s+(shoot|SRM): ((?:[0-9a-f]+\+\d+ ?)+)$", ln)
    if mm:
        (shoot if mm.group(1) == "shoot" else srm).extend(
            (int(a, 16), int(k)) for a, k in re.findall(r"([0-9a-f]+)\+(\d+)", mm.group(2)))
    if shoot and srm and not ln.strip().startswith(("shoot", "SRM")):
        break
inc = ["static void map_fill(int extra)\n{\n    shoot_map.n = srm_map.n = 0;\n"]
for name, lst in (("shoot_map", shoot), ("srm_map", srm)):
    for a, k in lst:
        inc.append("    %s.ch[%s.n].addr = 0x%x; %s.ch[%s.n++].size = %d * 1024 + extra;\n" % (name, name, a, name, name, k))
inc.append("}\n")
(WORK / "rec_map.inc").write_text("".join(inc), encoding="utf-8")
print("cut out of %s: struct frame_slot, the frame size, %d functions, the error branch, version 25's block; map: %d + %d pieces"
      % (SRC, funcs.count("\n{\n") or 6, len(shoot), len(srm)))

exe = WORK / "pc_test_rec25.exe"
bats = list(Path(os.environ["ProgramFiles(x86)"]).glob("Microsoft Visual Studio/*/*/VC/Auxiliary/Build/vcvars64.bat"))
bats += list(Path(os.environ["ProgramFiles"]).glob("Microsoft Visual Studio/*/*/VC/Auxiliary/Build/vcvars64.bat"))
cmd = WORK / "build_pc_test_rec25.cmd"
cmd.write_text('@call "%s" >nul\n@if errorlevel 1 exit /b 1\n'
               '@cl /nologo /O1 /W3 /wd4005 /D_CRT_SECURE_NO_WARNINGS /I"%s" /I"%s" /Fe:"%s" /Fo:"%s\\\\" "%s"\n'
               % (bats[0], WORK, HDR, exe, WORK, HERE / "pc_test_rec25.c"))
b = subprocess.run(["cmd.exe", "/d", "/c", str(cmd)], cwd=WORK, capture_output=True, text=True, errors="replace",
                   stdin=subprocess.DEVNULL)
print("build:", "ok" if b.returncode == 0 else "FAILED")
for line in [x for x in (b.stdout + b.stderr).split("\n") if " error" in x or "warning" in x][:30]:
    print("  ", line.strip()[-220:])
if b.returncode:
    sys.exit(2)
r = subprocess.run([str(exe)], capture_output=True, text=True, stdin=subprocess.DEVNULL)
print(r.stdout)
if OUT:
    OUT.write_text(r.stdout, encoding="utf-8", newline="\n")
sys.exit(r.returncode)
