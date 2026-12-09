"""All PC tests of the camera modules, in one run (run them before putting a build on a card).

usage: python run_tests.py --tree <tree made by prepare_tree.py> [--build] [--out <folder>]

  --build  build the modules twice (build_all.sh, Arm GNU Toolchain 13.2.rel1 in $ARM_TC or ~/gcc-arm-none-eabi-13.2.rel1/bin,
           and a POSIX sh, e.g. Git Bash): both builds byte for byte the same, no compiler warning beyond warnings_baseline.txt
  --out    where the builds, the work files and the reports go (default: a folder in the system's temporary folder)

The model tests compile their C stand-ins with Visual Studio's C compiler (Build Tools 2022, vcvars64.bat): Windows only.
Tests (each its own program; a failing one does not stop the others):
  rec      the recorder's decisions on the real code of mlv_lite.c (frame memories on the camera's memory map, split captures)
  big281   the 4 GB file limit per card on the real code of mlv_lite.c (exFAT, FAT32, a card wrongly taken for exFAT)
  mod      the module's logic on the real code of uhd32.c (start screen, REC key, the final test run T0-T7, the stops)
  formats  no %c / %% / %u in the camera's print calls (its snprintf cannot do them), GCC's argument check, message lengths
  loglen*  no log line of the module longer than the camera's 223 characters
  sat, lean, log   the card test block, the lean picture during clips, the log writes
Exit 0 only when every test passed.
"""
import os
import re
import subprocess
import sys
import tempfile
from pathlib import Path

CAM = Path(__file__).resolve().parents[1]
TOOLS = CAM / "tools"
PY = sys.executable
args = sys.argv[1:]
if "--tree" not in args:
    sys.exit(__doc__)
TREE = Path(args[args.index("--tree") + 1]).resolve()
OUT = Path(args[args.index("--out") + 1]).resolve() if "--out" in args else Path(tempfile.gettempdir()) / "uhd32_tests"
TC = Path(os.environ.get("ARM_TC", str(Path.home() / "gcc-arm-none-eabi-13.2.rel1" / "bin")))
WORK = OUT / "work"
CHECK = OUT / "check"
CHECK.mkdir(parents=True, exist_ok=True)
WORK.mkdir(parents=True, exist_ok=True)

# the tree must hold this folder's files (prepare_tree.py)
OVERLAY = ["modules/crop_rec/crop_rec.c", "modules/mlv_lite/mlv_lite.c", "modules/mlv_lite/lean_view.h",
           "modules/mlv_lite/mlv_lite_status.h", "modules/mlv_lite/mlv_lite_test.h", "modules/mlv_lite/rows_copy.h",
           "modules/silent/lossless.c", "modules/silent/lossless_test.h", "modules/sd_uhs/sd_uhs.c",
           "modules/mlv_snd/mlv_snd.c", "src/module.c"]
stale = [r for r in OVERLAY if not (TREE / r).exists() or (TREE / r).read_bytes() != (CAM / r).read_bytes()]
if stale:
    sys.exit("the tree does not hold this folder's files (%s): make it with prepare_tree.py" % ", ".join(stale))

results = []
report = []


def run(name, cmd, ok_text=None, timeout=1800):
    r = subprocess.run(cmd, capture_output=True, text=True, errors="replace", stdin=subprocess.DEVNULL, timeout=timeout)
    out = (r.stdout + r.stderr).strip().split("\n")
    ok = r.returncode == 0 and (ok_text is None or any(ok_text in ln for ln in out))
    last = [ln for ln in out if ln.strip()][-1] if any(ln.strip() for ln in out) else ""
    results.append((name, ok, last))
    report.append("=== %s: %s (exit %d)\n%s" % (name, "ok" if ok else "FAILED", r.returncode, "\n".join(out[-60:])))
    print("%-9s %s  %s" % (name, "ok    " if ok else "FAILED", last[:110]), flush=True)
    return ok


def warn_set(text):
    out = set()
    for ln in text.split("\n"):
        if "warning" in ln:
            out.add(re.sub(r"^.*?([^/\\\s]+\.[ch]):\d+:\d+:", r"\1:", ln).strip())
    return out


if "--build" in args:
    env = dict(os.environ, ARM_TC=str(TC))
    builds = []
    for k, dest in enumerate((OUT / "build", OUT / "build2")):
        b = subprocess.run(["sh", str(CAM / "build_all.sh"), str(TREE), str(dest)], capture_output=True, text=True,
                           errors="replace", env=env, stdin=subprocess.DEVNULL)
        builds.append(b)
        if k == 0:
            (CHECK / "build_log.txt").write_text(b.stdout + b.stderr, encoding="utf-8", newline="\n")
    mods = ("crop_rec.mo", "mlv_lite.mo", "uhd32.mo")
    same = all(b.returncode == 0 for b in builds) and all(
        (OUT / "build" / m).read_bytes() == (OUT / "build2" / m).read_bytes() for m in mods)
    base = set((TOOLS / "warnings_baseline.txt").read_text(encoding="utf-8").split("\n"))
    new = sorted(w for w in warn_set(builds[0].stdout + builds[0].stderr) if w not in base)
    last = "exit %d, two builds the same %s, new warnings %d" % (builds[0].returncode, same, len(new))
    results.append(("build", same and not new, last))
    report.append("=== build\n%s\n%s" % (last, "\n".join(new)))
    print("%-9s %s  %s" % ("build", "ok    " if same and not new else "FAILED", last), flush=True)
    for w in new[:10]:
        print("          " + w[:150])

MLV = CAM / "modules" / "mlv_lite"
SIL = CAM / "modules" / "silent"
UHD = CAM / "modules" / "uhd32" / "uhd32.c"
run("rec", [PY, str(TOOLS / "pc_test_rec25.py"), str(WORK / "rec"), str(MLV / "mlv_lite.c"), str(SIL),
            str(TREE / "modules/mlv_lite/rows_copy.h"), str(TOOLS / "fixtures" / "camera_memory_map.txt"),
            str(CHECK / "pc_test_rec25_output.txt")])
run("big281", [PY, str(TOOLS / "pc_test_big281.py"), str(WORK / "big281"), str(MLV / "mlv_lite.c"), str(SIL),
               str(CHECK / "pc_test_big281_output.txt")])
run("mod", [PY, str(TOOLS / "pc_test_mod25.py"), str(WORK / "mod"), str(UHD), str(CHECK / "pc_test_mod25_output.txt")])
run("formats", [PY, str(TOOLS / "pc_lint_formats.py"), str(TC), str(TREE), str(CAM / "modules" / "uhd32"), str(MLV), str(SIL),
                str(CHECK / "pc_lint_formats_output.txt")])
for tag, needle in (("loglen", "version 25"), ("loglen26", "version 26"), ("loglen27", "version 27"), ("loglenev", "ev "),
                    ("loglen28", "version 28"), ("loglenT", "TEST T"), ("loglenSS", "----- uhd32"), ("loglen281", "version 28.1")):
    run(tag, [PY, str(TOOLS / "log_lengths.py"), str(UHD), "223", needle], ok_text=", 0 may pass")
run("sat", [PY, str(TOOLS / "pc_test_sat.py"), str(WORK / "sat"), str(TREE / "modules/mlv_lite"), str(CHECK / "pc_test_sat_output.txt")],
    ok_text="ALL SCENARIOS OK")
run("lean", [PY, str(TOOLS / "pc_test_lean.py"), str(WORK / "lean"), str(CHECK / "pc_test_lean_output.txt")])
run("log", [PY, str(TOOLS / "pc_test_log.py"), str(WORK / "log"), str(CHECK / "pc_test_log_output.txt")])

bad = [n for n, ok, _ in results if not ok]
summary = "\n".join("%-9s %s  %s" % (n, "ok" if ok else "FAILED", last) for n, ok, last in results)
(CHECK / "run_tests_output.txt").write_text("%s\n\n%s\n\n%s\n" % (summary, "ALL TESTS OK" if not bad else "FAILED: " + ", ".join(bad),
                                                                  "\n\n".join(report)), encoding="utf-8", newline="\n")
print("\n%s  (reports: %s)" % ("ALL TESTS OK" if not bad else "FAILED: " + ", ".join(bad), CHECK))
sys.exit(1 if bad else 0)
