"""
Format strings of the camera build, checked on the PC (version 25.2).

The camera's snprintf / printf / NotifyBox are Canon's vsnprintf (ROM, stubs.S: vsnprintf) - not the C library's. Found
on the camera: "%c" repeats its character to the end of the buffer (2026-12-06: the end screen "A1 PPPP...", every
"slots:" line since version 22); "%%" is a known trap of this project (CLAUDE.md). This check:
  1. every format string given to LOG, snprintf, printf, NotifyBox, bmp_printf in the given sources: no %c, no %% (in
     the test module; elsewhere a note), no %f %e %g %a %p %n %ll %z %j %t %h %L, no precision ".";
  2. GCC's own check of the arguments against the format (-Wformat, which the build switches off with -Wno-format):
     uhd32.c compiled with -fsyntax-only, the print functions given their format attributes by a header put in front;
  3. NotifyBox texts: at most 98 characters and 38 a line, %d counted as 6, %x as 8, %s as its longest literal argument
     (or 24).

usage: pc_lint_formats.py <arm gcc bin dir> <ML source tree> <uhd32 folder> <mlv_lite folder> <silent folder> [<out file>]
"""
import re
import subprocess
import sys
from pathlib import Path

TC, TREE, UHD, MLV, SIL = (Path(a) for a in sys.argv[1:6])
OUT = Path(sys.argv[6]) if len(sys.argv) > 6 else None
log = []
bad = 0
warned = 0


def say(t):
    print(t)
    log.append(t)


FUNCS = ("LOG", "snprintf", "printf", "NotifyBox", "bmp_printf", "big_bmp_printf")
CALL = re.compile(r"\b(%s)\s*\(" % "|".join(FUNCS))
LIT = re.compile(r'"((?:[^"\\]|\\.)*)"')
CONV = re.compile(r"%([-+ 0#]*)(\d*)(\.\d*)?(hh|h|ll|l|L|z|j|t)?([a-zA-Z%])")


def calls(path):
    """(line, function, format text, the rest of the call) for every print call whose format is a literal"""
    s = path.read_text(encoding="utf-8")
    for m in CALL.finditer(s):
        if s[max(0, m.start() - 8):m.start()].rstrip().endswith(("define", "int", "void")):
            continue
        i, depth, in_str = m.end(), 1, False
        while depth and i < len(s):
            c = s[i]
            if in_str:
                if c == "\\":
                    i += 1
                elif c == '"':
                    in_str = False
            elif c == '"':
                in_str = True
            elif c == "(":
                depth += 1
            elif c == ")":
                depth -= 1
            i += 1
        body = s[m.end():i - 1]
        # the format: the first run of literals in the call (after the buffer / size / timeout / font arguments)
        fm = re.search(r'((?:"(?:[^"\\]|\\.)*"\s*)+)', body)
        if not fm:
            continue
        fmt = "".join(LIT.findall(fm.group(1)))
        yield s.count("\n", 0, m.start()) + 1, m.group(1), fmt, body[fm.end():]


# ---- 1. conversions the camera does not take
for path, strict in ((UHD / "uhd32.c", True), (MLV / "mlv_lite.c", False), (SIL / "lossless.c", False)):
    n = 0
    for line, fn, fmt, rest in calls(path):
        n += 1
        for c in CONV.finditer(fmt):
            flags, width, prec, length, conv = c.groups()
            what = None
            if conv == "c":
                what = "%c (Canon's vsnprintf repeats the character to the end of the buffer)"
            elif conv == "%":
                if strict:
                    what = "%% (a known trap on this camera)"
            elif conv == "u":
                what = "%u (Canon's vsnprintf prints the letter u: camera 2026-12-06 18:25, \"SD file change u MiB\")"
            elif conv in "feEgGaApn" or length or prec:
                what = "%s (not taken by Canon's vsnprintf, or untried)" % c.group(0)
            elif conv not in "dixXs":
                what = "%s (untried conversion)" % c.group(0)
            if what:
                say("%s:%d %s(...): %s in \"%s\"" % (path.name, line, fn, what, fmt[:70]))
                bad += 1
    say("%s: %d print calls with a literal format looked at" % (path.name, n))

# ---- 3. NotifyBox lengths in the test module
for line, fn, fmt, rest in calls(UHD / "uhd32.c"):
    if fn != "NotifyBox":
        continue
    lits = LIT.findall(rest)
    longest = max([len(x) for x in lits] + [0]) or 24
    text = fmt.replace("\\n", "\n")
    est_lines = []
    for part in text.split("\n"):
        n = len(part)
        for c in CONV.finditer(part):
            n += {"d": 6, "i": 6, "u": 6, "x": 8, "X": 8, "s": longest}.get(c.group(5), 4) - len(c.group(0))
        est_lines.append(n)
    total = sum(est_lines) + len(est_lines) - 1
    if total > 98 or max(est_lines) > 38:
        # a warning: the camera cuts the text there (no fault); the messages of the run of version 25 are all within
        say("uhd32.c:%d NotifyBox (warning, the text may be cut): about %d characters, longest line %d (98 / 38): \"%s\""
            % (line, total, max(est_lines), fmt[:60]))
        warned += 1

# ---- 2. GCC's check of the arguments
hdr = Path(sys.argv[0]).resolve().parent / "lint_formats.h"
hdr.write_text(
    "/* put in front of uhd32.c by tools/pc_lint_formats.py: the print functions with their format attributes */\n"
    "#include <stddef.h>\n"
    "#include <stdint.h>\n"
    "extern int snprintf(char * str, size_t n, const char * fmt, ...) __attribute__((format(printf, 3, 4)));\n"
    "extern int printf(const char * fmt, ...) __attribute__((format(printf, 1, 2)));\n"
    "void NotifyBox(int timeout, char * fmt, ...) __attribute__((format(printf, 2, 3)));\n"
    "int bmp_printf(uint32_t fontspec, int x, int y, const char * fmt, ...) __attribute__((format(printf, 4, 5)));\n",
    encoding="utf-8")
gcc = str(TC / "arm-none-eabi-gcc")
args = [gcc, "-fsyntax-only", "-U__UINT32_TYPE__", "-D__UINT32_TYPE__=unsigned int", "-U__INT32_TYPE__", "-D__INT32_TYPE__=int", "-Os", "-march=armv5te", "-D__ARM__", "-nostdlib", "-fno-strict-aliasing", "-std=gnu99",
        "-fno-builtin-printf", "-Wformat", "-Wno-format-zero-length", "-Wno-format-nonliteral", "-Wno-format-security",
        "-include", str(hdr), "-I" + str(TREE / "include"), "-I" + str(TREE / "platform/all"),
        "-I" + str(TREE / "platform/all/include"), "-I" + str(TREE / "src"), "-I" + str(TREE / "modules/mlv_lite"),
        "-I" + str(SIL), "-DMODULE", "-DMODULE_NAME=uhd32", "-DCONFIG_MAGICLANTERN", "-I" + str(UHD), str(UHD / "uhd32.c")]
r = subprocess.run(args, capture_output=True, text=True, errors="replace", stdin=subprocess.DEVNULL)
warns = [l for l in r.stderr.split("\n") if "warning:" in l and "Wformat" in l]
errs = [l for l in r.stderr.split("\n") if " error:" in l]
for l in warns[:40]:
    say("gcc: " + l.split("uhd32.c", 1)[-1][:200])
for l in errs[:10]:
    say("gcc ERROR: " + l[-200:])
say("gcc -Wformat on uhd32.c: %d format warnings, %d errors" % (len(warns), len(errs)))
bad += len(warns) + len(errs)

say("\n%s (%d warnings)" % ("ALL FORMATS OK" if not bad else "%d PROBLEMS" % bad, warned))
if OUT:
    OUT.write_text("\n".join(log) + "\n", encoding="utf-8", newline="\n")
sys.exit(1 if bad else 0)
