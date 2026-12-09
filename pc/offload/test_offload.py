"""PC tests of pc/offload (offload + CinemaDNG) and of convert_clip.py --jobs, on cards made of folders.

usage: test_offload.py [<work folder>] [--full]
  A small clip is cut from M06-1949 (docs/patches/2026-12-06-uhd32-v26-1/camera_2026-12-06/clips: the first 30 frames of the
  .MLV, even numbers, and of the .M00, odd numbers): "CF" holds the .MLV and a MOV, "SD" (with ML/) the .M00.
   1 the CF card alone: the clip is listed as NOT whole ("insert the SD card"), the .MLV and the MOV are copied, nothing
     converted
   2 the SD card: the .M00 is copied, the clip is whole now and converted (--mlv): 60 DNG files
   3 both cards again: nothing new, nothing converted
  and checks: SHA-256 of the copies, the manifest, nothing left behind (.tmp, ranges, sample), every DNG tag (a TIFF
  parser of its own, not cdng's), the time codes, every DNG strip = the frame of a one-process conversion byte for byte,
  convert_clip --jobs 4 = --jobs 1 byte for byte (MLV, table, strength per frame), LibRaw and ffmpeg decode the DNG
  (ffmpeg, another decoder: per colour channel a straight line through the black level, rounding only), a copy whose
  read-back differs is refused.
  --full: the whole M06-1949 (846 frames, 4.9 GB; cards of hard links, about 3 min): times and every strip against a
  one-process conversion (made once, about 11 min, kept in the work folder).
Ends with ALL TESTS OK or the failed checks. Work folder default: %TEMP%/offload_test (deleted when all is well).
The clip comes from the folder in the environment variable UHD32_TEST_CLIPS when it is set (M06-1949.MLV and .M00, a 4K clip
of the module); without the clip the test says SKIPPED and ends with exit 0.
"""
import hashlib
import json
import os
import shutil
import struct
import subprocess
import sys
import tempfile
import time
from pathlib import Path

HERE = Path(__file__).resolve().parent
ROOT = HERE.parent.parent
SRC = Path(os.environ.get("UHD32_TEST_CLIPS", ROOT / "docs" / "patches" / "2026-12-06-uhd32-v26-1" / "camera_2026-12-06" / "clips"))
sys.path.insert(0, str(HERE))
sys.path.insert(0, str(HERE.parent / "row2conv"))
import cdng            # noqa: E402
import convert_clip    # noqa: E402
import offload           # noqa: E402

PY = sys.executable
RESULTS = []


def check(name, ok, detail=""):
    RESULTS.append((name, bool(ok)))
    print("%s %s%s" % ("ok  " if ok else "FAIL", name, (": " + detail) if detail else ""), flush=True)


def sha(p):
    return offload.sha256_file(p)


def cut_part(src, dst, k):
    """the header blocks and the first k VIDF blocks of an MLV part, the frame count in MLVI set to k"""
    with open(src, "rb") as f:
        out = bytearray()
        n = 0
        for kind, pos, size in cdng.blocks(src):
            if kind == b"VIDF":
                if n == k:
                    break
                n += 1
            f.seek(pos)
            out += f.read(size)
    struct.pack_into("<I", out, 36, n)
    Path(dst).parent.mkdir(parents=True, exist_ok=True)
    Path(dst).write_bytes(bytes(out))


def tiff_tags(path):
    """IFD0 of a little-endian TIFF: {tag: (type, count, values)}, the order of the tags"""
    d = open(path, "rb").read(1 << 16)
    assert d[:4] == b"II*\0"
    ifd = struct.unpack("<I", d[4:8])[0]
    n = struct.unpack("<H", d[ifd:ifd + 2])[0]
    size = {1: 1, 2: 1, 3: 2, 4: 4, 5: 8, 10: 8}
    fmt = {1: "B", 2: "s", 3: "H", 4: "I", 5: "II", 10: "ii"}
    tags, order = {}, []
    for k in range(n):
        t, ty, c, v = struct.unpack("<HHI4s", d[ifd + 2 + 12 * k:ifd + 14 + 12 * k])
        ln = size[ty] * c
        raw = v[:ln] if ln <= 4 else d[struct.unpack("<I", v)[0]:struct.unpack("<I", v)[0] + ln]
        if ty == 2:
            val = raw.rstrip(b"\0").decode("ascii")
        elif ty in (5, 10):
            val = [struct.unpack("<" + fmt[ty], raw[8 * i:8 * i + 8]) for i in range(c)]
        else:
            val = list(struct.unpack("<%d%s" % (c, fmt[ty]), raw))
        tags[t] = (ty, c, val)
        order.append(t)
    return tags, order


def zg(args, work):
    r = subprocess.run([PY, str(HERE / "offload.py")] + args, capture_output=True, text=True, encoding="utf-8",
                       errors="replace", cwd=str(work))
    (Path(work) / "offload_runs.txt").open("a", encoding="utf-8").write("$ %s\n%s%s\n" % (" ".join(args), r.stdout, r.stderr))
    return r.returncode, r.stdout + r.stderr


def mini(work):
    cf, sd, dest = work / "CF", work / "SD", work / "dest"
    cut_part(SRC / "M06-1949.MLV", cf / "DCIM" / "100EOS5D" / "M06-1949.MLV", 30)
    cut_part(SRC / "M06-1949.M00", sd / "DCIM" / "100EOS5D" / "M06-1949.M00", 30)
    (sd / "ML" / "modules").mkdir(parents=True, exist_ok=True)
    mov = cf / "DCIM" / "100EOS5D" / "MVI_0001.MOV"
    mov.write_bytes(os.urandom(3 << 20))
    srcs = {"M06-1949.MLV": sha(cf / "DCIM" / "100EOS5D" / "M06-1949.MLV"),
            "M06-1949.M00": sha(sd / "DCIM" / "100EOS5D" / "M06-1949.M00"), "MVI_0001.MOV": sha(mov)}
    parts = [cf / "DCIM" / "100EOS5D" / "M06-1949.MLV", sd / "DCIM" / "100EOS5D" / "M06-1949.M00"]

    # units
    check("tc_bytes 19:49:27:00", cdng.tc_bytes(0, 19 * 3600 + 49 * 60 + 27) == bytes([0, 0x27, 0x49, 0x19, 0, 0, 0, 0]))
    check("tc_bytes +25 frames = 19:49:28:01", cdng.tc_bytes(25, 19 * 3600 + 49 * 60 + 27)[:4] == bytes([1, 0x28, 0x49, 0x19]))
    check("tc_bytes wraps at 24 h", cdng.tc_bytes(24, 23 * 3600 + 59 * 60 + 59)[:4] == bytes([0, 0, 0, 0]))
    ok = True
    for n, k, step in ((846, 16, 6), (846, 16, 1), (60, 16, 1), (10, 16, 3), (5, 2, 7), (1, 4, 1)):
        rs = convert_clip.split(n, k, step)
        sel = [i for a, b in rs for i in range(a, b) if (i - a) % step == 0]
        ok &= sel == list(range(0, n, step)) and all(a % step == 0 for a, b in rs) and rs[0][0] == 0 and rs[-1][1] == n
    check("split: the ranges select what one process selects", ok)
    fr, miss, twice = offload.holes(parts[:1])
    check("holes: CF alone = 30 frames, 29 missing", (fr, miss, twice) == (30, 29, 0), "%d %d %d" % (fr, miss, twice))
    check("holes: both = 60 frames, none missing", offload.holes(parts) == (60, 0, 0))
    # a copy whose read-back differs is refused, nothing left
    old = offload.sha256_file
    offload.sha256_file = lambda p: "0" * 64
    try:
        offload.copy_verified(mov, work / "badcopy.MOV", offload.Progress(1))
        refused = False
    except IOError:
        refused = True
    offload.sha256_file = old
    check("copy with a wrong read-back refused, no file left", refused and not (work / "badcopy.MOV").exists()
          and not (work / "badcopy.MOV.part").exists())

    # references: one process and four processes
    ref1, ref4 = work / "ref1", work / "ref4"
    for d, j in ((ref1, 1), (ref4, 4)):
        r = subprocess.run([PY, str(HERE.parent / "row2conv" / "convert_clip.py"), "M06-1949", str(d), str(work / "CF"),
                            str(work / "SD"), "--fps-23976", "--jobs", str(j)], capture_output=True, text=True)
        (work / ("convert_jobs%d.txt" % j)).write_text(r.stdout + r.stderr, encoding="utf-8")
    same = all((ref1 / f).exists() and sha(ref1 / f) == sha(ref4 / f) for f in (
        "M06-1949_4K.MLV", "M06-1949_4K.colfix.cfx", "M06-1949_4K.colfix.gain.txt", "M06-1949_4K.colfix.npz"))
    check("convert_clip --jobs 4 = --jobs 1 byte for byte (MLV, table, profile, strength)", same)
    check("no range files left by convert_clip", not list(ref4.glob("*.r[0-9][0-9]*")))

    # 1: the CF card alone
    rc, out = zg(["--cards", str(work / "CF"), "--dest", str(dest), "--list"], work)
    check("1 list: CF alone -> NOT whole, insert SD", rc == 0 and "INCOMPLETE" in out and "insert the SD card" in out
          and not (dest / "offloaded.json").exists())
    rc, out = zg(["--cards", str(work / "CF"), "--dest", str(dest), "--jobs", "4"], work)
    man = json.loads((dest / "offloaded.json").read_text(encoding="utf-8"))
    rec = next(iter(man["clips"].values()))
    check("1 CF: the .MLV and the MOV copied, no conversion", rc == 0 and list(rec["parts"]) == ["0"] and not rec.get("converted")
          and len(man["movs"]) == 1 and not (dest / rec["folder"] / "M06-1949").exists(), out[-300:])
    check("1 CF: THE CARDS CAN BE TAKEN OUT said", "THE CARDS CAN BE TAKEN OUT" in out)
    # 2: the SD card
    rc, out = zg(["--cards", str(work / "SD"), "--dest", str(dest), "--jobs", "4", "--mlv"], work)
    man = json.loads((dest / "offloaded.json").read_text(encoding="utf-8"))
    rec = next(iter(man["clips"].values()))
    conv = rec.get("converted") or {}
    org = dest / rec["folder"] / "_originals" / "M06-1949"
    dng = dest / rec["folder"] / "M06-1949"
    check("2 SD: converted, DONE said", rc == 0 and conv.get("frames") == 60 and "DONE" in out, out[-400:])
    check("2 folder = the date of the camera clock", rec["folder"] == "2026-12-06" and rec["start"] == "2026-12-06 19:49:27",
          "%s %s" % (rec["folder"], rec.get("start")))
    check("2 SHA-256: copies = card files = manifest",
          sha(org / "M06-1949.MLV") == srcs["M06-1949.MLV"] == rec["parts"]["0"]["sha256"]
          and sha(org / "M06-1949.M00") == srcs["M06-1949.M00"] == rec["parts"]["1"]["sha256"]
          and sha(dest / "2026-12-08" / "MVI_0001.MOV" if (dest / "2026-12-08" / "MVI_0001.MOV").exists() else
                  next(dest.glob("*/MVI_0001.MOV"))) == srcs["MVI_0001.MOV"])
    files = sorted(dng.glob("*"))
    check("2 DNG: 60 files M06-1949_000000..059.dng, nothing else",
          [f.name for f in files] == ["M06-1949_%06d.dng" % i for i in range(60)])
    left = [p.name for p in org.iterdir() if p.suffix.upper() not in (".MLV", ".M00") and not p.name.startswith("M06-1949_4K.")
            and p.name not in ("conversion.log", "report.txt")]
    check("2 nothing left behind (.tmp, ranges, sample, measure)", not left and not Path(str(dng) + ".tmp").exists()
          and not list(org.glob("*.r[0-9][0-9]*")) and not (org / "M06-1949_colfix_sample.MLV").exists(), str(left))
    check("2 --mlv: <clip>_4K.MLV = one-process MLV byte for byte",
          (org / "M06-1949_4K.MLV").exists() and sha(org / "M06-1949_4K.MLV") == sha(ref1 / "M06-1949_4K.MLV"))
    check("2 report.txt written", (org / "report.txt").exists() and "CinemaDNG" in (org / "report.txt").read_text(encoding="utf-8"))
    # every strip = the one-process conversion's frame
    fr = cdng.frames([ref1 / "M06-1949_4K.MLV"])
    good = len(fr) == 60
    for i, (path, num, at, n) in enumerate(fr):
        with open(path, "rb") as f:
            f.seek(at)
            jpg = f.read(n)
        tags, order = tiff_tags(dng / ("M06-1949_%06d.dng" % i))
        d = (dng / ("M06-1949_%06d.dng" % i)).read_bytes()
        so, sc = tags[273][2][0], tags[279][2][0]
        good &= d[so:so + sc] == jpg and so + sc == len(d)
    check("2 every DNG strip = frame of the one-process conversion, byte for byte, strip ends the file", good)
    # the tags
    tags, order = tiff_tags(dng / "M06-1949_000025.dng")
    m = cdng.clip_meta(ref1 / "M06-1949_4K.MLV")
    exp = {254: [0], 256: [3840], 257: [2160], 258: [14], 259: [7], 262: [32803], 271: "Canon", 274: [1], 277: [1],
           278: [2160], 284: [1], 33421: [2, 2], 33422: [0, 1, 1, 2], 50706: [1, 4, 0, 0], 50707: [1, 1, 0, 0],
           50714: [2047], 50717: [conv["white"]], 50778: [21], 51044: [(24000, 1001)], 51081: "M06-1949",
           306: "2026:12:06 19:49:27", 36867: "2026:12:06 19:49:27", 34855: [100], 33434: [(8070, 1000000)],
           33437: [(280, 100)], 37386: [(35, 1)]}
    bad = [t for t, v in exp.items() if t not in tags or tags[t][2] != v]
    check("2 tags of the DNG (own TIFF parser)", not bad and order == sorted(order),
          "wrong: %s" % ", ".join("%d=%s" % (t, tags.get(t, (0, 0, None))[2]) for t in bad))
    cm = [a / b for a, b in tags[50721][2]]
    neutral = [a / b for a, b in tags[50728][2]]
    check("2 ColorMatrix1 = RAWI, AsShotNeutral = WBAL gains / G", cm == [a / b for a, b in m["cm"]]
          and abs(neutral[0] - 491 / 1024) < 1e-5 and neutral[1] == 1 and abs(neutral[2] - 638 / 1024) < 1e-5,
          "%s %s" % (["%.4f" % x for x in cm[:3]], ["%.4f" % x for x in neutral]))
    check("2 time code of frame 25 = 19:49:28:01", tags[51043][2][:4] == [1, 0x28, 0x49, 0x19], str(tags[51043][2]))
    # the 60 frames of the small clip: hump top 5546 (the full clip's sample: 5545, E102 by eye: 5540)
    check("2 white level from the clipped highlights (E102: about 5540)", 5535 <= conv["white"] <= 5545,
          "%s (%s)" % (conv["white"], conv.get("white_how")))
    # decoders
    import numpy as np
    import rawpy
    with rawpy.imread(str(dng / "M06-1949_000030.dng")) as r:
        raw = r.raw_image_visible.astype(np.float64)
        wb = r.camera_whitebalance
        ok = raw.shape == (2160, 3840) and list(r.black_level_per_channel) == [2047] * 4 and r.white_level == conv["white"]
        rgb = r.postprocess(no_auto_bright=True, output_bps=16)
    check("2 LibRaw: 3840x2160, black 2047, white, WB from AsShotNeutral, develops", ok and abs(wb[0] / wb[1] - 1024 / 491) < 1e-3
          and rgb.shape == (2160, 3840, 3), "wb %s" % (wb,))
    ffo = work / "f30.raw"
    r = subprocess.run(["ffmpeg", "-v", "error", "-y", "-i", str(dng / "M06-1949_000030.dng"), "-f", "rawvideo", "-pix_fmt",
                        "bayer_rggb16le", str(ffo)], capture_output=True)
    ok = r.returncode == 0 and ffo.exists() and ffo.stat().st_size == 3840 * 2160 * 2
    worst = -1
    if ok:
        ff = np.fromfile(ffo, "<u2").reshape(2160, 3840).astype(np.float64)
        for y, x in ((0, 0), (0, 1), (1, 0), (1, 1)):
            a, b = raw[y::2, x::2].ravel(), ff[y::2, x::2].ravel()
            sel = (b > 0) & (b < 65535)
            k, c = np.polyfit(a[sel], b[sel], 1)
            worst = max(worst, np.abs(b[sel] - np.rint(k * a[sel] + c)).max(), abs(-c / k - 2047) * 100)
    check("2 ffmpeg decodes the DNG: per channel a line through black 2047, rounding only", ok and 0 <= worst <= 1,
          "worst %.2f" % worst)
    # 3: both cards again
    rc, out = zg(["--cards", str(work / "CF"), str(work / "SD"), "--dest", str(dest)], work)
    man2 = json.loads((dest / "offloaded.json").read_text(encoding="utf-8"))
    check("3 both again: nothing new, nothing converted", rc == 0 and "Nothing new to copy" in out and "already copied" in out
          and "Conversion" not in out and man2["clips"] == man["clips"], out[-300:])


def full(work):
    """the whole M06-1949 through offload (hard links as cards): times, every strip against a one-process conversion"""
    cf, sd, dest = work / "fCF" / "DCIM" / "100EOS5D", work / "fSD" / "DCIM" / "100EOS5D", work / "fdest"
    for d in (cf, sd):
        d.mkdir(parents=True, exist_ok=True)
    (work / "fSD" / "ML").mkdir(exist_ok=True)
    for src, d in ((SRC / "M06-1949.MLV", cf), (SRC / "M06-1949.M00", sd)):
        if not (d / src.name).exists():
            os.link(src, d / src.name)
    ref = work / "fref"
    if not (ref / "M06-1949_4K.MLV").exists():
        print("one-process reference (about 11 min)...", flush=True)
        subprocess.run([PY, str(HERE.parent / "row2conv" / "convert_clip.py"), "M06-1949", str(ref), str(SRC), "--fps-23976",
                        "--jobs", "1"], capture_output=True)
    t0 = time.time()
    rc, out = zg(["--cards", str(work / "fCF"), str(work / "fSD"), "--dest", str(dest)], work)
    secs = time.time() - t0
    man = json.loads((dest / "offloaded.json").read_text(encoding="utf-8"))
    rec = next(iter(man["clips"].values()))
    dng = dest / rec["folder"] / "M06-1949"
    fr = cdng.frames([ref / "M06-1949_4K.MLV"])
    good = len(fr) == 846 and len(list(dng.glob("*.dng"))) == 846
    for i, (path, num, at, n) in enumerate(fr):
        with open(path, "rb") as f:
            f.seek(at)
            jpg = f.read(n)
        d = (dng / ("M06-1949_%06d.dng" % i)).read_bytes()
        good &= d.endswith(jpg) and len(d) - len(jpg) == len(d) - n
    check("full: 846 DNG, every strip = one-process frame; offload + conversion %.0f s (conversion %s s)" % (
        secs, rec.get("converted", {}).get("seconds")), rc == 0 and good, out[-300:])
    check("full: white 5540 from the hump (E102)", rec.get("converted", {}).get("white") == 5540)


def main(argv):
    work = Path(argv[0]) if argv and not argv[0].startswith("--") else Path(tempfile.gettempdir()) / "offload_test"
    if not ((SRC / "M06-1949.MLV").exists() and (SRC / "M06-1949.M00").exists()):
        print("SKIPPED: no test clip (M06-1949.MLV and .M00 in %s; set UHD32_TEST_CLIPS)" % SRC)
        return 0
    mark = work / "OFFLOAD_TEST"
    if work.exists():
        if not mark.exists():
            print("%s exists and is not a work folder of this test: not touched" % work)
            return 2
        for p in work.iterdir():
            if p.name not in ("fCF", "fSD", "fref", "OFFLOAD_TEST"):
                shutil.rmtree(p) if p.is_dir() else p.unlink()
    work.mkdir(parents=True, exist_ok=True)
    mark.write_text("test_offload.py\n")
    t0 = time.time()
    mini(work)
    if "--full" in argv:
        full(work)
    bad = [n for n, ok in RESULTS if not ok]
    print("%d checks, %.0f s" % (len(RESULTS), time.time() - t0))
    if bad:
        print("FAILED: " + "; ".join(bad))
        print("work folder kept: %s" % work)
        return 1
    print("ALL TESTS OK")
    if "--full" not in argv:
        shutil.rmtree(work, ignore_errors=True)
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
