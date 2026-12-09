"""Are the frame blocks (VIDF) of two MLV files the same bytes, frame by frame (by frame number)? And the header blocks,
apart from MLVI's frame count and the INFO blocks of colfix?

usage: mlv_frames_equal.py <a.MLV> <b.MLV> [--frames A:B]     (frames A..B-1 of a's frame-number order; default all of a)
exit 0: equal
"""
import struct
import sys


def blocks(path):
    out = []
    with open(path, "rb") as f:
        pos = 0
        while True:
            f.seek(pos)
            h = f.read(20)
            if len(h) < 16:
                break
            size = struct.unpack("<I", h[4:8])[0]
            if size < 16:
                raise SystemExit("%s: bad block at %d" % (path, pos))
            num = struct.unpack("<I", h[16:20])[0] if h[:4] == b"VIDF" else None
            out.append((h[:4], pos, size, num))
            pos += size
    return out


def read(path, pos, size):
    with open(path, "rb") as f:
        f.seek(pos)
        return f.read(size)


def main(argv):
    a, b = argv[0], argv[1]
    rng = None
    if "--frames" in argv:
        x, y = argv[argv.index("--frames") + 1].split(":")
        rng = (int(x), int(y))
    ba, bb = blocks(a), blocks(b)
    fa = sorted((n, p, s) for k, p, s, n in ba if k == b"VIDF")
    fb = {n: (p, s) for k, p, s, n in bb if k == b"VIDF"}
    if rng:
        fa = fa[rng[0]:rng[1]]
    ha = [(k, p, s) for k, p, s, n in ba if k not in (b"VIDF", b"NULL") and not (
        k == b"INFO" and read(a, p + 16, 6) == b"colfix")]
    hb = [(k, p, s) for k, p, s, n in bb if k not in (b"VIDF", b"NULL") and not (
        k == b"INFO" and read(b, p + 16, 6) == b"colfix")]
    bad = 0
    if [k for k, _, _ in ha] != [k for k, _, _ in hb]:
        print("header blocks differ: %s / %s" % ([k for k, _, _ in ha], [k for k, _, _ in hb]))
        bad += 1
    else:
        for (k, p, s), (_, q, t) in zip(ha, hb):
            x, y = bytearray(read(a, p, s)), bytearray(read(b, q, t))
            if k == b"MLVI":
                x[36:40] = y[36:40] = b"\0\0\0\0"          # videoFrameCount
            if x != y:
                print("header block %s differs" % k.decode())
                bad += 1
    for n, p, s in fa:
        if n not in fb:
            print("frame %d missing in %s" % (n, b))
            bad += 1
            continue
        q, t = fb[n]
        if s != t or read(a, p, s) != read(b, q, t):
            print("frame %d differs (%d / %d bytes)" % (n, s, t))
            bad += 1
            if bad > 10:
                break
    print("%s: %d frames compared, %d differences" % ("EQUAL" if not bad else "NOT EQUAL", len(fa), bad))
    return 1 if bad else 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
