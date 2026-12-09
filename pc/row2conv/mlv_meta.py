"""Metadata blocks of an MLV part that matter for developing the clip: RAWI (raw_info), WBAL, EXPO, LENS, IDNT, MLVI.
usage: mlv_meta.py <part.MLV>"""
import struct
import sys

path = sys.argv[1]
with open(path, "rb") as f:
    pos = 0
    seen = set()
    while True:
        f.seek(pos)
        h = f.read(16)
        if len(h) < 16:
            break
        kind, size = h[:4], struct.unpack("<I", h[4:8])[0]
        if size < 16:
            break
        if kind in (b"MLVI", b"RAWI", b"WBAL", b"EXPO", b"LENS", b"IDNT", b"RAWC") and kind not in seen:
            seen.add(kind)
            f.seek(pos)
            b = f.read(size)
            if kind == b"MLVI":
                fn, fc, ff, vc, ac, vfc, afc, fnom, fden = struct.unpack("<HHIHHIIII", b[24:52])
                print("MLVI: videoClass 0x%x, fps %d/%d, frames in this part %d" % (vc, fnom, fden, vfc))
            elif kind == b"RAWI":
                xres, yres = struct.unpack("<HH", b[16:20])
                api, buf, height, width, pitch, frame_size, bpp, black, white = struct.unpack("<IIiiiiiii", b[20:56])
                jx, jy, jw, jh = struct.unpack("<iiii", b[56:72])
                ay1, ax1, ay2, ax2 = struct.unpack("<iiii", b[72:88])
                exb = struct.unpack("<ii", b[88:96])
                cfa = struct.unpack("<I", b[96:100])[0]
                cal = struct.unpack("<i", b[100:104])[0]
                cm = struct.unpack("<18i", b[104:176])
                dr = struct.unpack("<i", b[176:180])[0]
                print("RAWI: %dx%d; raw_info: %dx%d, pitch %d, %d bpp, black %d, white %d; active area y %d..%d x %d..%d; "
                      "cfa_pattern 0x%08x; calibration illuminant %d; dynamic range %d" %
                      (xres, yres, width, height, pitch, bpp, black, white, ay1, ay2, ax1, ax2, cfa, cal, dr))
                print("      color_matrix1 (9 fractions): " + " ".join("%d/%d" % (cm[i], cm[i + 1]) for i in range(0, 18, 2)))
            elif kind == b"WBAL":
                mode, kelvin, gr, gg, gb, gm, ba = struct.unpack("<IIIIIii", b[16:44])
                print("WBAL: wb_mode %d, kelvin %d, gains R %d G %d B %d, shift gm %d ba %d" % (mode, kelvin, gr, gg, gb, gm, ba))
            elif kind == b"EXPO":
                mode, iso, isoa, isod, shutter = struct.unpack("<IIIIQ", b[16:40])
                print("EXPO: isoMode %d, iso %d (analog %d, digital gain %d), shutter %d us" % (mode, iso, isoa, isod, shutter))
            elif kind == b"LENS":
                focal, dist, ap, stab, af, flags, lens_id = struct.unpack("<HHHBBII", b[16:32])
                name = b[32:64].split(b"\0")[0].decode("latin1")
                print("LENS: %s, focal length %d mm, aperture f/%.1f, focus distance %d" % (name, focal, ap / 100.0, dist))
            elif kind == b"IDNT":
                name = b[16:48].split(b"\0")[0].decode("latin1")
                model = struct.unpack("<I", b[48:52])[0]
                print("IDNT: %s, model 0x%08x" % (name, model))
            elif kind == b"RAWC":
                print("RAWC: %s" % b[16:].hex())
        if kind == b"VIDF" and len(seen) >= 6:
            break
        pos += size
