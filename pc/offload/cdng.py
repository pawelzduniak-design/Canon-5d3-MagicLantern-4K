"""An ordinary lossless MLV (the output of pc/row2conv: one file, or the range files of convert_clip.py --jobs in frame
order) -> CinemaDNG for DaVinci Resolve: one folder per clip, one DNG per frame, <reel>_000000.dng, <reel>_000001.dng, ...

Each DNG holds the frame's lossless JPEG exactly as it is in the MLV (Compression 7; nothing decoded or encoded again: the
bytes MLV App reads; the layout of Canon's encoder, 1920 x 2 components of 14 bit a line = the DNG SDK's own layout for a
CFA, two columns as two components). Tags: CFA RGGB, black and white level, ColorMatrix1 (RAWI, D65), AsShotNeutral (the
clip's WBAL: Resolve's "As Shot"), ISO / exposure time / f-number / focal length (EXPO, LENS), DateTimeOriginal (RTCI),
and the CinemaDNG tags Resolve reads: FrameRate (24000/1001 when the header says so), TimeCodes (the camera clock at the
start of the clip, 24 frames a second, then frame by frame) and ReelName (the clip's name).

White level: the header says 6000, but the clipped highlights of these clips make a hump a few units wide around 5545 (the
colour channels top out a few units apart; with 6000 the clipped highlights come out pink, E102). white_level() finds the
hump in a sample of frames (pc/colfix/colfix.py saturation_hump) and sets the white level just under its top; without a
hump (nothing clipped) the caller's value (offload.py: the last one found for that ISO, else 5540, E102).

usage: cdng.py <clip_4K.MLV> [<range file> ...] <out folder> [--reel NAME] [--white N]
Reads the MLV only. The folder is written as <out folder>.tmp and renamed when every frame is in it.
"""
import io
import os
import struct
import sys
import time
from multiprocessing import Pool
from pathlib import Path

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE.parent / "colfix"))

WHITE_DEFAULT = 5540        # E102: M06-1949, ISO 100: hump at 5536..5556, top 5545
WHITE_UNDER_TOP = 5         # white level = top of the hump - 5 (5540 for M06-1949, the value E102 found by eye)

T_BYTE, T_ASCII, T_SHORT, T_LONG, T_RATIONAL, T_SRATIONAL = 1, 2, 3, 4, 5, 10


def blocks(path):
    """(type, offset, size) of every block of an MLV file"""
    with open(path, "rb") as f:
        pos = 0
        while True:
            f.seek(pos)
            h = f.read(16)
            if len(h) < 16:
                return
            size = struct.unpack("<I", h[4:8])[0]
            if size < 16:
                raise ValueError("%s: bad block at %d" % (path, pos))
            yield h[:4], pos, size
            pos += size


def clip_meta(path):
    """the header blocks of the (first) MLV file: RAWI, WBAL, EXPO, LENS, RTCI, IDNT, MLVI"""
    m = {}
    with open(path, "rb") as f:
        for kind, pos, size in blocks(path):
            if kind == b"VIDF":
                break
            f.seek(pos)
            b = f.read(size)
            if kind == b"MLVI":
                m["guid"] = "%016x" % struct.unpack("<Q", b[16:24])[0]
                m["video_class"] = struct.unpack("<H", b[32:34])[0]
                m["frames_hdr"] = struct.unpack("<I", b[36:40])[0]
                m["fps"] = struct.unpack("<II", b[44:52])
            elif kind == b"RAWI":
                m["res"] = struct.unpack("<HH", b[16:20])
                vals = struct.unpack("<IIiiiiiii", b[20:56])
                m["bpp"], m["black"], m["white_hdr"] = vals[6], vals[7], vals[8]
                m["cfa"] = struct.unpack("<I", b[96:100])[0]
                cm = struct.unpack("<18i", b[104:176])
                m["cm"] = [(cm[i], cm[i + 1]) for i in range(0, 18, 2)]
            elif kind == b"WBAL":
                m["wbal"] = struct.unpack("<IIIII", b[16:36])
            elif kind == b"EXPO":
                iso_mode, iso, iso_analog, dgain, shutter = struct.unpack("<IIIIQ", b[16:40])
                m["iso"], m["shutter_us"] = iso, shutter
            elif kind == b"LENS":
                focal, dist, aperture = struct.unpack("<HHH", b[16:22])
                m["focal"], m["aperture"] = focal, aperture
                m["lens"] = b[32:64].split(b"\0")[0].decode("ascii", "replace")
            elif kind == b"RTCI":
                sec, mn, hour, mday, mon, year = struct.unpack("<6H", b[16:28])
                m["rtc"] = (year + 1900, mon + 1, mday, hour, mn, sec)
            elif kind == b"IDNT":
                m["camera"] = b[16:48].split(b"\0")[0].decode("ascii", "replace")
    return m


def frames(files):
    """(file, frame number, offset of the JPEG, length of the JPEG) of every frame, files in the order given"""
    out = []
    for p in files:
        with open(p, "rb") as f:
            for kind, pos, size in blocks(p):
                if kind == b"VIDF":
                    f.seek(pos + 16)
                    num = struct.unpack("<I", f.read(4))[0]
                    f.seek(pos + 28)
                    space = struct.unpack("<I", f.read(4))[0]
                    at = pos + 32 + space
                    n = size - 32 - space
                    t = min(n, 4096)        # row2conv: 0..3 bytes of padding after the end marker; Canon's frames more
                    f.seek(at + n - t)
                    tail = f.read(t)
                    e = tail.rfind(b"\xff\xd9")
                    if e < 0:
                        raise ValueError("%s: frame %d does not end with a JPEG end marker" % (p, num))
                    out.append((str(p), num, at, n - t + e + 2))
    for i in range(1, len(out)):
        if out[i][1] <= out[i - 1][1]:
            raise ValueError("frame %d after frame %d: not in frame order" % (out[i][1], out[i - 1][1]))
    return out


def sof3(jpg):
    """(precision, lines, samples a line, components) of a lossless JPEG"""
    i = 2
    if jpg[:2] != b"\xff\xd8":
        raise ValueError("not a JPEG")
    while i + 4 <= len(jpg):
        if jpg[i] != 0xFF:
            raise ValueError("JPEG: no marker at %d" % i)
        mk = jpg[i + 1]
        ln = struct.unpack(">H", jpg[i + 2:i + 4])[0]
        if mk == 0xC3:
            p, y, x, nf = struct.unpack(">BHHB", jpg[i + 4:i + 10])
            return p, y, x, nf
        i += 2 + ln
    raise ValueError("JPEG: no SOF3")


def tc_bytes(index, start_s, base=24):
    """SMPTE 12M time code (BCD, non-drop, 24 frames a second for 23.976) of frame <index> after <start_s> seconds"""
    t = start_s * base + index
    f, s, m, h = t % base, (t // base) % 60, (t // (base * 60)) % 60, (t // (base * 3600)) % 24

    def bcd(v):
        return ((v // 10) << 4) | (v % 10)
    return bytes([bcd(f), bcd(s), bcd(m), bcd(h), 0, 0, 0, 0])


def rat(num, den):
    return struct.pack("<II", int(num), int(den))


def srat(num, den):
    return struct.pack("<ii", int(num), int(den))


def asc(s):
    return (s + "\0").encode("ascii", "replace")


class Header:
    """the DNG header of a clip (TIFF, little-endian, one IFD, one strip right after it); per frame only the strip's
    length and the time code change (patch())"""

    def __init__(self, m, white, reel, software="pc/offload (row2conv, uhd32)"):
        w, h = m["res"]
        y, mo, d, hh, mi, ss = m.get("rtc", (2000, 1, 1, 0, 0, 0))
        when = "%04d:%02d:%02d %02d:%02d:%02d" % (y, mo, d, hh, mi, ss)
        gr, gg, gb = m["wbal"][2:5] if "wbal" in m else (1024, 1024, 1024)
        fn, fd = m.get("fps", (24000, 1001))
        model = m.get("camera") or "Canon EOS 5D Mark III"
        tags = [
            (254, T_LONG, 1, struct.pack("<I", 0)),
            (256, T_LONG, 1, struct.pack("<I", w)),
            (257, T_LONG, 1, struct.pack("<I", h)),
            (258, T_SHORT, 1, struct.pack("<H", m["bpp"])),
            (259, T_SHORT, 1, struct.pack("<H", 7)),
            (262, T_SHORT, 1, struct.pack("<H", 32803)),
            (271, T_ASCII, 6, asc("Canon")),
            (272, T_ASCII, len(model) + 1, asc(model)),
            (273, T_LONG, 1, None),
            (274, T_SHORT, 1, struct.pack("<H", 1)),
            (277, T_SHORT, 1, struct.pack("<H", 1)),
            (278, T_LONG, 1, struct.pack("<I", h)),
            (279, T_LONG, 1, struct.pack("<I", 0)),
            (284, T_SHORT, 1, struct.pack("<H", 1)),
            (305, T_ASCII, len(software) + 1, asc(software)),
            (306, T_ASCII, 20, asc(when)),
            (33421, T_SHORT, 2, struct.pack("<HH", 2, 2)),
            (33422, T_BYTE, 4, struct.pack("<I", m["cfa"])),
            (36867, T_ASCII, 20, asc(when)),
            (50706, T_BYTE, 4, bytes([1, 4, 0, 0])),
            (50707, T_BYTE, 4, bytes([1, 1, 0, 0])),
            (50708, T_ASCII, len(model) + 1, asc(model)),
            (50714, T_LONG, 1, struct.pack("<I", m["black"])),
            (50717, T_LONG, 1, struct.pack("<I", white)),
            (50721, T_SRATIONAL, 9, b"".join(srat(a, b) for a, b in m["cm"])),
            (50728, T_RATIONAL, 3, rat(gr * 1000000 // gg, 1000000) + rat(1, 1) + rat(gb * 1000000 // gg, 1000000)),
            (50778, T_SHORT, 1, struct.pack("<H", 21)),
            (51043, T_BYTE, 8, bytes(8)),
            (51044, T_SRATIONAL, 1, srat(fn, fd)),
            (51081, T_ASCII, len(reel) + 1, asc(reel)),
        ]
        if m.get("shutter_us"):
            tags.append((33434, T_RATIONAL, 1, rat(m["shutter_us"], 1000000)))
        if m.get("aperture"):
            tags.append((33437, T_RATIONAL, 1, rat(m["aperture"], 100)))
        if m.get("iso"):
            tags.append((34855, T_SHORT, 1, struct.pack("<H", min(m["iso"], 65535))))
        if m.get("focal"):
            tags.append((37386, T_RATIONAL, 1, rat(m["focal"], 1)))
        tags.sort(key=lambda t: t[0])
        n = len(tags)
        data_at = 8 + 2 + 12 * n + 4
        extra = bytearray()
        ents = []
        self.at = {}
        for k, (tag, typ, count, val) in enumerate(tags):
            field = 8 + 2 + 12 * k + 8
            if val is None or len(val) <= 4:
                ents.append([tag, typ, count, (val or b"").ljust(4, b"\0")])
                self.at[tag] = field
            else:
                if len(extra) & 1:
                    extra += b"\0"
                self.at[tag] = data_at + len(extra)
                ents.append([tag, typ, count, struct.pack("<I", data_at + len(extra))])
                extra += val
        while (data_at + len(extra)) & 3:
            extra += b"\0"
        self.strip_at = data_at + len(extra)
        ifd = struct.pack("<H", n) + b"".join(struct.pack("<HHI", t, ty, c) + v for t, ty, c, v in ents) + struct.pack("<I", 0)
        self.head = bytearray(b"II*\0" + struct.pack("<I", 8) + ifd + extra)
        struct.pack_into("<I", self.head, self.at[273], self.strip_at)
        self.start_s = hh * 3600 + mi * 60 + ss

    def patch(self, index, nbytes):
        struct.pack_into("<I", self.head, self.at[279], nbytes)
        self.head[self.at[51043]:self.at[51043] + 8] = tc_bytes(index, self.start_s)
        return bytes(self.head)


def dng_of(meta, white, jpg, index=0, reel="x"):
    """one DNG in memory (white_level(), tests)"""
    return Header(meta, white, reel).patch(index, len(jpg)) + jpg


W = {}


def _init(meta):
    W["meta"] = meta


def _hist(fr):
    import numpy as np
    import rawpy
    path, num, at, n = fr
    with open(path, "rb") as f:
        f.seek(at)
        jpg = f.read(n)
    m = W["meta"]
    with rawpy.imread(io.BytesIO(dng_of(m, m["white_hdr"], jpg))) as raw:
        return np.bincount(raw.raw_image_visible.ravel(), minlength=16384)[:16384]


def white_level(files, meta=None, fr=None, n=16, workers=8):
    """(top of the clipped values' hump, quarter, highest value) in n frames spread over the clip, or None (no hump)"""
    import numpy as np
    import colfix
    meta = meta or clip_meta(files[0])
    fr = fr or frames(files)
    sample = fr[::max(1, len(fr) // n)][:n]
    with Pool(max(1, min(workers, len(sample))), initializer=_init, initargs=(meta,)) as pool:
        hist = np.sum(pool.map(_hist, sample), axis=0)
    return colfix.saturation_hump(hist, meta["black"], meta["white_hdr"])


def write_clip(files, out_dir, reel, white, meta=None, fr=None, progress=None):
    """every frame of the files -> <out_dir>/<reel>_NNNNNN.dng (written as <out_dir>.tmp, renamed at the end); the number
    of frames"""
    meta = meta or clip_meta(files[0])
    fr = fr or frames(files)
    if not fr:
        raise ValueError("no frames")
    w, h = meta["res"]
    tmp = Path(str(out_dir) + ".tmp")
    tmp.mkdir(parents=True, exist_ok=True)
    for old in tmp.glob("*.dng"):
        old.unlink()
    hd = Header(meta, white, reel)
    f = None
    cur = None
    t_last = 0
    try:
        for i, (path, num, at, n) in enumerate(fr):
            if path != cur:
                if f:
                    f.close()
                f = open(path, "rb")
                cur = path
            f.seek(at)
            jpg = f.read(n)
            if i == 0:
                p, y, x, nf = sof3(jpg)
                if p != meta["bpp"] or y != h or x * nf != w:
                    raise ValueError("frame %d: JPEG %d bit, %d lines of %d x %d - not the %dx%d %d-bit frame of RAWI"
                                     % (num, p, y, x, nf, w, h, meta["bpp"]))
            with open(tmp / ("%s_%06d.dng" % (reel, i)), "wb") as o:
                o.write(hd.patch(i, len(jpg)))
                o.write(jpg)
            if progress and time.time() - t_last > 1.0:
                progress((i + 1) / len(fr))
                t_last = time.time()
    finally:
        if f:
            f.close()
    if progress:
        progress(1.0)
    got = len(list(tmp.glob("*.dng")))
    if got != len(fr):
        raise ValueError("%s: %d DNG files, %d frames" % (tmp, got, len(fr)))
    out_dir = Path(out_dir)
    if out_dir.exists():
        for old in out_dir.glob("*.dng"):
            old.unlink()
        out_dir.rmdir()
    os.replace(tmp, out_dir)
    return len(fr)


def main(argv):
    reel, white, args = None, None, []
    k = 0
    while k < len(argv):
        if argv[k] == "--reel":
            reel = argv[k + 1]
            k += 2
        elif argv[k] == "--white":
            white = int(argv[k + 1])
            k += 2
        else:
            args.append(argv[k])
            k += 1
    if len(args) < 2:
        print(__doc__)
        return 2
    files, out = args[:-1], Path(args[-1])
    meta = clip_meta(files[0])
    fr = frames(files)
    reel = reel or out.name
    how = "given"
    if white is None:
        hump = white_level(files, meta, fr)
        white = hump[0] - WHITE_UNDER_TOP if hump else WHITE_DEFAULT
        how = ("hump of the clipped values tops at %d (quarter %d, highest %d)" % hump) if hump else "no hump: default"
    t0 = time.time()
    n = write_clip(files, out, reel, white, meta, fr)
    print("%s: %d DNG (%dx%d, %d bit, black %d, white %d - %s), %.1f s" % (out, n, meta["res"][0], meta["res"][1],
                                                                          meta["bpp"], meta["black"], white, how,
                                                                          time.time() - t0))
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
