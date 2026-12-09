"""The longest text each LOG call of uhd32.c can make (the camera's LOG keeps 223 characters): the format with every %d
as 11 characters, %x / %08x as 8, %s as the longest string literal among the call's arguments (or 60 when the argument is
no literal). Prints the calls over the limit given (default 223), with their line.

usage: log_lengths.py <uhd32.c> [<limit>] [<only lines containing this text>]
"""
import re
import sys

src = open(sys.argv[1], encoding="utf-8").read()
limit = int(sys.argv[2]) if len(sys.argv) > 2 else 223
only = sys.argv[3] if len(sys.argv) > 3 else None
bad = 0
n = 0
for m in re.finditer(r"\bLOG\(", src):
    start = m.end()
    depth, i = 1, start
    in_str = False
    while depth and i < len(src):
        c = src[i]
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
    call = src[start:i - 1]
    line = src.count("\n", 0, m.start()) + 1
    lits = re.findall(r'"((?:[^"\\]|\\.)*)"', call)
    if not lits:
        continue
    # the format: the string literals before the first comma outside a literal
    fmt_part = re.match(r'\s*((?:"(?:[^"\\]|\\.)*"\s*)+)', call)
    if not fmt_part:
        continue
    fmt = "".join(re.findall(r'"((?:[^"\\]|\\.)*)"', fmt_part.group(1)))
    rest = call[fmt_part.end():]
    arg_lits = re.findall(r'"((?:[^"\\]|\\.)*)"', rest)
    longest = max([len(s) for s in arg_lits] + [0])
    est = len(fmt.replace("\\n", "\n"))
    for spec in re.findall(r"%[-0-9]*[dxsuc]", fmt):
        est -= len(spec)
        est += 11 if spec.endswith("d") or spec.endswith("u") else 8 if spec.endswith("x") else 1 if spec.endswith("c") else max(longest, 60 if not arg_lits else longest)
    if only and only not in call:
        continue
    n += 1
    if est > limit:
        bad += 1
        print("line %d: up to %d characters: %s" % (line, est, fmt[:90]))
print("%d LOG calls looked at, %d may pass %d characters" % (n, bad, limit))
