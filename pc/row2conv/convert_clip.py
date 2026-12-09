"""Converts a clip of the UHD test (frames with raw rows, "ROW2") into one ordinary lossless MLV for MLV App, with the
8-column stripes of the fast sensor clock corrected (E103-E105).

The camera spreads a clip over both cards: .MLV and some .M0x on the CF card, the other .M0x on the SD card. This finds every
part of the clip in the given folders (card roots or copies; DCIM/100EOS5D is looked into as well) and runs row2conv.exe.

usage: convert_clip.py <clip name, e.g. M06-1826> <output folder> <folder> [<folder> ...] [--fps-23976]
                       [--colfix auto|off|<table.cfx>] [--colfix-ref <reference.npz>] [--colfix-frames N]
                       [--colfix-gain auto|off] [--colfix-cols auto|off|<column table base>] [--jobs N]
example: convert_clip.py M06-1826 D:/Videos/4K D:/ E:/ --fps-23976

  --colfix auto (default): about 150 frames of the clip itself (row2conv --every N, a temporary sample in the output
        folder) give the profile of the stripes (pc/colfix/colfix.py fit: even frames fit, odd frames check); it is kept
        next to the output (<name>_4K.colfix.npz / .cfx / .txt) and row2conv corrects every frame with it. When the clip
        gives no usable profile (too short, too dark, a pattern of the scene): the reference, or no correction (said).
  --colfix off: no correction - the output of E100, byte for byte.
  --colfix <table.cfx>: that table (e.g. of another clip of the same settings).
  --colfix-ref <reference.npz>: a reference profile (calibration clip, BUILD_ORDER_paski part K) for what the clip has no
        data for (levels, places across the width).
  --colfix-frames N: frames of the sample (default 150).
  --colfix-gain auto (default, E113): the strength of the stripes frame by frame (they drift while the camera warms and,
        in some clips, jump by a quarter when the analog chain switches state): row2conv --measure reads every frame once
        (about 0.1 s a frame), pc/colfix/colgain.py makes <name>_4K.colfix.gain.txt (+ _report.txt), row2conv uses it.
  --colfix-cols auto (default, E113): the column table (the fine pattern of single columns the 8-phase table leaves,
        from a gradient clip) - pc/colfix/ref/cols_M07-1956 (.ccx + .prof.npz) - x the clip's strength against it.
        A column table of the calibration clip K replaces it (pc/colfix/colcols.py ref).
  --jobs N (2026-12-08): row2conv runs as N processes at once, each on its own range of frames (row2conv --range), for the
        sample, the measurement and the conversion; the pieces are put together in frame order, so every file is the one
        a single process writes, byte for byte (pc/offload/test_offload.py checks it). Default: the logical processors, at
        most 16 (35 s clip: about 11 min with one process). --jobs 1: one process, as before. The programs run below
        normal priority, so the computer stays usable.
After a conversion with the correction, switch off "Fix vertical stripes" in MLV App (8 fixed gains; not needed here).
pc/offload/offload.py uses convert() of this file and makes CinemaDNG (DaVinci Resolve) of the pieces.
"""
import os
import re
import shutil
import struct
import subprocess
import sys
import time
from pathlib import Path

HERE = Path(__file__).resolve().parent
R2C = HERE / "row2conv.exe"
COLFIX = HERE.parent / "colfix" / "colfix.py"
COLGAIN = HERE.parent / "colfix" / "colgain.py"
COLS_DEFAULT = HERE.parent / "colfix" / "ref" / "cols_M07-1956"
OPTS_DEFAULT = {"--colfix": "auto", "--colfix-ref": None, "--colfix-frames": "150", "--colfix-gain": "auto",
                "--colfix-cols": "auto"}
LOW = getattr(subprocess, "BELOW_NORMAL_PRIORITY_CLASS", 0)


def jobs_default():
    return max(1, min(16, os.cpu_count() or 1))


def is_part(p):
    s = p.suffix.upper()
    return s == ".MLV" or (len(s) == 4 and s[1] == "M" and s[2:].isdigit())


def find_parts(name, folders):
    """every part of the clip <name> in the folders (and their DCIM/100EOS5D)"""
    parts = []
    for f in folders:
        for d in (Path(f), Path(f) / "DCIM" / "100EOS5D"):
            if d.is_dir():
                parts += sorted(p for p in d.iterdir() if p.is_file() and p.stem.upper() == name.upper() and is_part(p))
    return parts


def count_frames(parts):
    n = 0
    for p in parts:
        with open(p, "rb") as f:
            pos = 0
            while True:
                f.seek(pos)
                h = f.read(8)
                if len(h) < 8:
                    break
                size = struct.unpack("<I", h[4:8])[0]
                if size < 16:
                    break
                n += h[:4] == b"VIDF"
                pos += size
    return n


def split(n, k, step=1):
    """at most k ranges [a, b) of the n frames, in order, the starts multiples of step (row2conv --every step selects the
    frames i with (i - a) % step == 0: so the ranges select together what one process selects)"""
    ns = (n + step - 1) // step
    k = max(1, min(k, ns))
    b = [(ns * i // k) * step for i in range(k + 1)]
    b[-1] = n
    return [(b[i], b[i + 1]) for i in range(k) if b[i] < b[i + 1]]


class Run:
    """runs the programs; their output goes to the console, or with log=<file> to that file (appended).
    progress(stage, fraction) is called about once a second while the processes of a stage run."""

    def __init__(self, log=None, progress=None, low=True):
        self.log = Path(log) if log else None
        self.progress = progress
        self.flags = LOW if low else 0

    def say(self, text):
        if self.log:
            with open(self.log, "a", encoding="utf-8") as f:
                f.write(text + "\n")
        else:
            print(text, flush=True)

    def one(self, cmd):
        if self.log:
            with open(self.log, "a", encoding="utf-8") as f:
                f.write("$ %s\n" % " ".join(str(c) for c in cmd))
                f.flush()
                return subprocess.run([str(c) for c in cmd], stdout=f, stderr=subprocess.STDOUT,
                                      creationflags=self.flags).returncode
        return subprocess.run([str(c) for c in cmd], creationflags=self.flags).returncode

    def many(self, cmds, logs, stage, fraction=None):
        """the commands at once, the output of each in its own file; then the files' text, in order, to the log /
        the console (without the progress lines "N of M frames"); returns the exit codes"""
        procs = []
        try:
            for cmd, lg in zip(cmds, logs):
                f = open(lg, "w", encoding="utf-8", errors="replace")
                procs.append((subprocess.Popen([str(c) for c in cmd], stdout=f, stderr=subprocess.STDOUT,
                                               creationflags=self.flags), f))
            while any(p.poll() is None for p, _ in procs):
                if self.progress and fraction:
                    self.progress(stage, fraction())
                time.sleep(1.0)
            if self.progress:
                self.progress(stage, 1.0)
            rcs = [p.returncode for p, _ in procs]
        finally:
            for p, f in procs:
                if p.poll() is None:
                    p.kill()
                    p.wait()
                f.close()
        for k, lg in enumerate(logs):
            text = Path(lg).read_text(encoding="utf-8", errors="replace")
            keep = [s for s in text.splitlines() if s.strip() and not re.match(r"^\d+ of \d+ frames", s)]
            if keep:
                self.say("[%s %d/%d] %s" % (stage, k + 1, len(logs), ("\n[%s %d/%d] " % (stage, k + 1, len(logs))).join(keep)))
            Path(lg).unlink()
        return rcs


def first_vidf(f):
    """offset of the first VIDF block (the header blocks end there)"""
    pos = 0
    while True:
        f.seek(pos)
        h = f.read(8)
        if len(h) < 8:
            return pos
        size = struct.unpack("<I", h[4:8])[0]
        if h[:4] == b"VIDF" or size < 16:
            return pos
        pos += size


def merge_mlv(files, out):
    """one MLV of the ranges row2conv wrote (frame order): the header blocks of the first with the frame count of all,
    then the VIDF blocks of each - what one process writes, byte for byte"""
    total = 0
    for p in files:
        with open(p, "rb") as f:
            total += struct.unpack("<I", f.read(40)[36:40])[0]
    with open(out, "wb") as fo:
        for k, p in enumerate(files):
            with open(p, "rb") as f:
                at = first_vidf(f)
                f.seek(0)
                head = bytearray(f.read(at))
                if k == 0:
                    if head[:4] != b"MLVI":
                        raise SystemExit("%s: the first block is not MLVI" % p)
                    struct.pack_into("<I", head, 36, total)
                    fo.write(head)
                shutil.copyfileobj(f, fo, 16 << 20)
    return total


def merge_measure(files, out):
    """one measure file (row2conv --measure) of the ranges' files: the header of the first with the frame count of all,
    then the frames' records of each - what one process writes, byte for byte"""
    head, recs, total = None, [], 0
    for p in files:
        d = open(p, "rb").read()
        magic, ver, nb, nx, black, nfr, has_cols = struct.unpack("<4sIIIiII", d[:28])
        o = 64 + 8 * (nb + 1)
        if magic != b"R2CM" or ver != 1 or has_cols or len(d) != o + nfr * (8 + 8 * 8 * nb * nx * 3):
            raise SystemExit("%s: not a measure file of one range" % p)
        if head is None:
            head = bytearray(d[:o])
        elif d[:20] != head[:20] or d[24:o] != head[24:o]:
            raise SystemExit("%s: another header than the first range's" % p)
        recs.append(d[o:])
        total += nfr
    struct.pack_into("<I", head, 20, total)
    with open(out, "wb") as f:
        f.write(head)
        for r in recs:
            f.write(r)
    return total


def summary(text):
    """the conversion's numbers from the output of the range processes (the lines row2conv prints at the end)"""
    s = {"frames": 0, "converted": 0, "copied": 0, "bad": 0, "mb_in": 0.0, "mb_out": 0.0, "changed": 0, "cf_frames": 0,
         "maxd": 0, "gmin": None, "gmax": None}
    for m in re.finditer(r": (\d+) frames: (\d+) converted and checked pixel for pixel, (\d+) copied as they were, (\d+) NOT "
                         r"converted; ([\d.]+) MB in, ([\d.]+) MB out", text):
        for k, key in enumerate(("frames", "converted", "copied", "bad")):
            s[key] += int(m.group(k + 1))
        s["mb_in"] += float(m.group(5))
        s["mb_out"] += float(m.group(6))
    for m in re.finditer(r"': (\d+) pixels changed \([\d.]+ % of (\d+) frames\), largest change (\d+) raw units", text):
        s["changed"] += int(m.group(1))
        s["cf_frames"] += int(m.group(2))
        s["maxd"] = max(s["maxd"], int(m.group(3)))
    for m in re.finditer(r"strength per frame ([\d.]+)\.\.([\d.]+)", text):
        lo, hi = float(m.group(1)), float(m.group(2))
        s["gmin"] = lo if s["gmin"] is None else min(s["gmin"], lo)
        s["gmax"] = hi if s["gmax"] is None else max(s["gmax"], hi)
    return s


def r2c_ranges(run, args, outs, parts, ranges, stage, fraction=None):
    """row2conv <args> --range a:b <out> <parts> for every range at once; the exit codes"""
    cmds = [[R2C] + args + ["--range", "%d:%d" % r, o] + list(parts) for r, o in zip(ranges, outs)]
    logs = [str(o) + ".log" for o in outs]
    return run.many(cmds, logs, stage, fraction)


def convert(name, parts, out_dir, opts=None, fps=True, jobs=1, run=None, keep_ranges=False, keep_sample=False):
    """the whole conversion of one clip. Returns (exit code, outputs): [<out_dir>/<name>_4K.MLV], or with keep_ranges
    (jobs > 1) the range files <name>_4K.rNN.MLV in frame order, not merged (pc/offload makes CinemaDNG of them).
    keep_sample: the sample of the stripe correction (<name>_colfix_sample.MLV, frames NOT corrected) stays for the
    caller (pc/offload: the white level from its clipped highlights - the correction smears their hump)"""
    o = dict(OPTS_DEFAULT)
    o.update(opts or {})
    run = run or Run(low=False)
    out_dir = Path(out_dir)
    out_dir.mkdir(parents=True, exist_ok=True)
    parts = [str(p) for p in parts]
    out = out_dir / (name + "_4K.MLV")
    run.say("parts: " + ", ".join(parts))
    nv = count_frames(parts)
    jobs = max(1, min(int(jobs), nv)) if nv else 1
    in_bytes = sum(os.path.getsize(p) for p in parts)
    table = None
    mode = o["--colfix"]
    if mode == "auto":
        every = max(1, round(nv / int(o["--colfix-frames"])))
        sample = out_dir / (name + "_colfix_sample.MLV")
        base = out_dir / (name + "_4K.colfix")
        run.say("colfix: %d frames in the clip; a sample of every %d-th frame" % (nv, every))
        if jobs == 1:
            if run.progress:
                run.progress("sample", 0.0)
            rc = run.one([R2C, "--every", str(every), sample] + parts)
        else:
            ranges = split(nv, jobs, every)
            outs = [out_dir / ("%s_colfix_sample.r%02d.MLV" % (name, k)) for k in range(len(ranges))]
            rcs = r2c_ranges(run, ["--every", str(every)], outs, parts, ranges, "sample")
            rc = max(rcs)
            if rc == 0:
                n = merge_mlv(outs, sample)
                run.say("sample: %d frames of %d ranges put together" % (n, len(outs)))
            for p in outs:
                if p.exists():
                    p.unlink()
        if rc:
            run.say("colfix: the sample was not written (row2conv %d): no correction" % rc)
        else:
            if run.progress:
                run.progress("fit", 0.0)
            cmd = [sys.executable, str(COLFIX), "fit", str(sample), str(base)]
            if o["--colfix-ref"]:
                cmd += ["--ref", o["--colfix-ref"]]
            if run.one(cmd) == 0:
                table = str(base) + ".cfx"
            else:
                run.say("colfix: NO usable profile (see %s.txt): the clip is converted WITHOUT the correction" % base)
        if sample.exists() and not keep_sample:
            sample.unlink()
    elif mode != "off":
        table = mode
    extra = []
    if table:
        extra = e113(table, o, name, out_dir, parts, run, nv, jobs)
    args = (["--fps-23976"] if fps else []) + (["--colfix", table] if table else []) + extra
    run.say("converting%s, %d process%s" % (" with the table " + table if table else " without the correction", jobs,
                                            "es" if jobs > 1 else ""))
    if jobs == 1:
        if run.progress:
            run.progress("convert", 0.0)
        return run.one([R2C] + args + [out] + parts), [out]
    ranges = split(nv, jobs)
    outs = [out_dir / ("%s_4K.r%02d.MLV" % (name, k)) for k in range(len(ranges))]

    def done():
        return min(0.99, sum(p.stat().st_size for p in outs if p.exists()) / max(in_bytes, 1))
    t0 = time.time()
    logs = [str(p) + ".log" for p in outs]
    cmds = [[R2C] + args + ["--range", "%d:%d" % r, p] + parts for r, p in zip(ranges, outs)]
    # the range processes' output is kept for the summary as well
    text = []
    old_say = run.say

    def say_keep(t):
        text.append(t)
        old_say(t)
    run.say = say_keep
    try:
        rcs = run.many(cmds, logs, "convert", done)
    finally:
        run.say = old_say
    rc = max(rcs)
    s = summary("\n".join(text))
    run.say("%s: %d frames in %d ranges: %d converted and checked pixel for pixel, %d copied as they were, %d NOT converted;"
            " %.1f MB in, %.1f MB out%s; %.0f s" % (out.name, s["frames"], len(outs), s["converted"], s["copied"], s["bad"],
                                                   s["mb_in"], s["mb_out"], "; 24000/1001 fps in the header" if fps else "",
                                                   time.time() - t0))
    if table:
        px = 3840.0 * 2160.0 * max(s["cf_frames"], 1)
        run.say("colfix: %d pixels changed (%.1f %% of %d frames), largest change %d raw units%s" % (
            s["changed"], 100.0 * s["changed"] / px, s["cf_frames"], s["maxd"],
            "; strength per frame %.3f..%.3f" % (s["gmin"], s["gmax"]) if s["gmin"] is not None else ""))
    if rc or keep_ranges:
        return rc, outs
    n = merge_mlv(outs, out)
    for p in outs:
        p.unlink()
    run.say("%s: %d frames of %d ranges put together" % (out, n, len(outs)))
    return rc, [out]


def main(argv):
    opts = dict(OPTS_DEFAULT)
    fps = False
    jobs = jobs_default()
    args = []
    k = 0
    while k < len(argv):
        if argv[k] == "--fps-23976":
            fps = True
            k += 1
        elif argv[k] == "--jobs":
            jobs = int(argv[k + 1])
            k += 2
        elif argv[k] in opts:
            opts[argv[k]] = argv[k + 1]
            k += 2
        else:
            args.append(argv[k])
            k += 1
    if len(args) < 3:
        print(__doc__)
        return 2
    name, out_dir, folders = args[0], Path(args[1]), [Path(a) for a in args[2:]]
    parts = find_parts(name, folders)
    if not any(p.suffix.upper() == ".MLV" for p in parts):
        print("no %s.MLV found (the part with the headers is on the CF card)" % name)
        return 1
    rc, outs = convert(name, parts, out_dir, opts, fps, jobs, Run(low=jobs > 1))
    return rc


def e113(table, opts, name, out_dir, parts, run, nv, jobs):
    """E113: the strength per frame (row2conv --measure, colgain.py) and the column table; [] when not used"""
    import numpy as np
    prof = Path(str(table)[:-4] + ".npz")
    cols = None
    if opts["--colfix-cols"] != "off":
        base = COLS_DEFAULT if opts["--colfix-cols"] == "auto" else Path(str(opts["--colfix-cols"]).replace(".ccx", ""))
        if Path(str(base) + ".ccx").exists() and Path(str(base) + ".prof.npz").exists():
            cols = base
        else:
            run.say("colfix: no column table %s.ccx (+ .prof.npz): the 8-phase table only" % base)
    if opts["--colfix-gain"] == "off" and not cols:
        return []
    if not prof.exists():
        run.say("colfix: no profile %s next to the table: no strength per frame, no column table" % prof)
        return []
    edges = ",".join("%.17g" % e for e in np.load(prof, allow_pickle=True)["edges"])
    gain = out_dir / (name + "_4K.colfix.gain.txt")
    mbin = out_dir / (name + "_colfix_measure.bin")
    if opts["--colfix-gain"] != "off":
        run.say("colfix: the strength of every frame (row2conv --measure)")
        if jobs == 1:
            if run.progress:
                run.progress("measure", 0.0)
            r = run.one([R2C, "--measure", str(mbin), "--edges", edges] + list(parts))
        else:
            ranges = split(nv, jobs)
            outs = [out_dir / ("%s_colfix_measure.r%02d.bin" % (name, k)) for k in range(len(ranges))]
            cmds = [[R2C, "--measure", str(p), "--edges", edges, "--range", "%d:%d" % rg] + list(parts)
                    for rg, p in zip(ranges, outs)]
            r = max(run.many(cmds, [str(p) + ".log" for p in outs], "measure"))
            if r == 0:
                n = merge_measure(outs, mbin)
                run.say("%s: %d frames of %d ranges put together" % (mbin.name, n, len(outs)))
            for p in outs:
                if p.exists():
                    p.unlink()
        if r == 0:
            cmd = [sys.executable, str(COLGAIN), str(mbin), str(prof), str(gain),
                   "--report", str(out_dir / (name + "_4K.colfix.gain_report.txt"))]
            if cols:
                cmd += ["--ref", str(cols) + ".prof.npz"]
            r = run.one(cmd)
        if mbin.exists():
            mbin.unlink()
        if r:
            run.say("colfix: NO strength per frame (the 8-phase table%s as it is)" % (" and the columns" if cols else ""))
            gain = None
    else:
        gain = None
    if cols and not gain:
        # the column strength alone: the clip's profile against the reference's
        sys.path.insert(0, str(COLGAIN.parent))
        import colgain
        s, n, why = colgain.column_strength(str(prof), str(cols) + ".prof.npz")
        gain = out_dir / (name + "_4K.colfix.gain.txt")
        gain.write_text("# the column strength only (%s)\ns %d\n" % (why, int(round(s * 1024))), encoding="utf-8")
        run.say("colfix: column strength %.3f (%s); strength per frame not used" % (s, why))
    out = []
    if gain:
        out += ["--colfix-gain", str(gain)]
    if cols:
        out += ["--colfix-cols", str(cols) + ".ccx"]
    return out


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
