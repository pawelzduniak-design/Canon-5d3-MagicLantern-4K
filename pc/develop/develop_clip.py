"""
Develops an ordinary lossless MLV (for the UHD test's clips: the output of pc/row2conv) into a video or stills, the standard
way: every frame -> a DNG in memory holding the frame's own lossless JPEG (Compression 7, nothing decoded in Python) ->
LibRaw through rawpy (AHD demosaic, sRGB / BT.709 primaries, BT.709 curve, white balance and brightness FIXED for the whole
clip, highlights clipped at the white level) -> 16-bit RGB -> ffmpeg (RGB to YUV with the BT.709 matrix, a moderate unsharp
mask on luma, H.264 as YouTube recommends for 2160p SDR: High profile, 4:2:0, closed GOP of 12, 2 B-frames).

usage:
  develop_clip.py info   <clip.MLV>
  develop_clip.py stills <clip.MLV> <out dir> <frame,frame,...> [options]     PNG: whole frame at 1920 + 100 % crops
  develop_clip.py video  <clip.MLV> <out.mp4> [options]
options:
  --white N       white (saturation) level; default 5540 (the clips' top values lie between 5555 and 5571, the header says
                  6000: with 6000 the clipped highlights would come out pink)
  --wb W          'camera' (the clip's WBAL block: multipliers = 1024 / gain), 'R,B' multipliers (green 1); default camera
  --bright F      brightness factor for LibRaw (1.0: the white level is the top of the output); default 1.0
  --sharpen A     unsharp amount on luma, 5x5; default 0.6; 0: none
  --crf N         x264 constant rate factor; default 15
  --workers N     processes for the development; default 14
  --last N        video: only frames 0..N-1
  --crops X,Y;X,Y stills: top-left corners of 960x540 crops at 100 % (default: the seam at row 2096 and the centre)
  --highlights H  clip (default) or blend. LibRaw takes the saturation ABOVE the black level (user_sat = white - black):
                  given the white level itself, green never reached the top while red and blue did, and the clipped
                  highlights came out pink (frame 830 of M06-1949, 2026-12-06). With that right, 'clip' makes clipped
                  highlights neutral; 'blend' divides every channel by the largest multiplier (darker, nothing clips)
Writes the parameters next to the output (<out>.params.txt). Reads the clip only.
"""
import io
import os
import struct
import subprocess
import sys
from multiprocessing import Pool

import numpy as np
import rawpy

W, H = 3840, 2160


def blocks(path):
    """(type, offset, size) of every block of an MLV file"""
    out = []
    with open(path, "rb") as f:
        pos = 0
        while True:
            f.seek(pos)
            h = f.read(16)
            if len(h) < 16:
                break
            size = struct.unpack("<I", h[4:8])[0]
            if size < 16:
                raise SystemExit("bad block at %d" % pos)
            out.append((h[:4], pos, size))
            pos += size
    return out


def clip_info(path):
    """black, white (header), CFA, colour matrix, WBAL gains, fps and the frames (number, offset, size, frame space)"""
    info = {"frames": []}
    with open(path, "rb") as f:
        for kind, pos, size in blocks(path):
            if kind == b"VIDF":
                f.seek(pos + 16)
                num, cx, cy, px, py, space = struct.unpack("<IHHHHI", f.read(16))
                info["frames"].append((num, pos, size, space))
            elif kind in (b"RAWI", b"WBAL", b"MLVI") and kind.decode() not in info:
                f.seek(pos)
                b = f.read(size)
                if kind == b"RAWI":
                    xres, yres = struct.unpack("<HH", b[16:20])
                    vals = struct.unpack("<IIiiiiiii", b[20:56])
                    cm = struct.unpack("<18i", b[104:176])
                    info["RAWI"] = 1
                    info["res"] = (xres, yres)
                    info["bpp"], info["black"], info["white_hdr"] = vals[6], vals[7], vals[8]
                    info["cfa"] = struct.unpack("<I", b[96:100])[0]
                    info["cm"] = [cm[i] / cm[i + 1] for i in range(0, 18, 2)]
                elif kind == b"WBAL":
                    mode, kelvin, gr, gg, gb = struct.unpack("<IIIII", b[16:36])
                    info["WBAL"] = 1
                    info["wbal"] = (mode, kelvin, gr, gg, gb)
                elif kind == b"MLVI":
                    info["MLVI"] = 1
                    info["fps"] = struct.unpack("<II", b[44:52])
    info["frames"].sort()
    return info


def make_dng(lj, black, white, cm, neutral):
    """a DNG (little-endian TIFF) whose one strip is the frame's lossless JPEG"""
    def asc(s):
        return (s + "\0").encode("ascii")

    def srat(x):
        return struct.pack("<ii", int(round(x * 10000)), 10000)

    def rat(x):
        return struct.pack("<II", int(round(x * 1000000)), 1000000)

    tags = [  # tag, type, count, value bytes
        (254, 4, 1, struct.pack("<I", 0)),
        (256, 4, 1, struct.pack("<I", W)),
        (257, 4, 1, struct.pack("<I", H)),
        (258, 3, 1, struct.pack("<H", 14)),
        (259, 3, 1, struct.pack("<H", 7)),
        (262, 3, 1, struct.pack("<H", 32803)),
        (271, 2, 6, asc("Canon")),
        (272, 2, 22, asc("Canon EOS 5D Mark III")),
        (273, 4, 1, None),                                  # StripOffsets: filled in below
        (274, 3, 1, struct.pack("<H", 1)),
        (277, 3, 1, struct.pack("<H", 1)),
        (278, 4, 1, struct.pack("<I", H)),
        (279, 4, 1, struct.pack("<I", len(lj))),
        (284, 3, 1, struct.pack("<H", 1)),
        (33421, 3, 2, struct.pack("<HH", 2, 2)),
        (33422, 1, 4, bytes([0, 1, 1, 2])),                 # RGGB (RAWI cfa_pattern 0x02010100)
        (50706, 1, 4, bytes([1, 4, 0, 0])),
        (50707, 1, 4, bytes([1, 1, 0, 0])),
        (50708, 2, 22, asc("Canon EOS 5D Mark III")),
        (50714, 4, 1, struct.pack("<I", black)),
        (50717, 4, 1, struct.pack("<I", white)),
        (50721, 10, 9, b"".join(srat(x) for x in cm)),
        (50728, 5, 3, b"".join(rat(x) for x in neutral)),
        (50778, 3, 1, struct.pack("<H", 21)),               # D65 (Adobe's 5D3 matrix)
    ]
    n = len(tags)
    data_at = 8 + 2 + 12 * n + 4
    extra = b""
    entries = []
    for tag, typ, count, val in tags:
        if val is None:
            entries.append([tag, typ, count, None])
            continue
        if len(val) <= 4:
            entries.append([tag, typ, count, val.ljust(4, b"\0")])
        else:
            if len(extra) & 1:
                extra += b"\0"
            entries.append([tag, typ, count, struct.pack("<I", data_at + len(extra))])
            extra += val
    while (data_at + len(extra)) & 3:
        extra += b"\0"
    strip_at = data_at + len(extra)
    for e in entries:
        if e[3] is None:
            e[3] = struct.pack("<I", strip_at)
    ifd = struct.pack("<H", n) + b"".join(struct.pack("<HHI", t, ty, c) + v for t, ty, c, v in entries) + struct.pack("<I", 0)
    return b"II*\0" + struct.pack("<I", 8) + ifd + extra + lj


P = {}   # the parameters, in each worker


def init_worker(params):
    P.update(params)


def develop(index):
    """frame index -> 16-bit RGB bytes (rows of W x 3 little-endian words)"""
    num, pos, size, space = P["frames"][index]
    with open(P["clip"], "rb") as f:
        f.seek(pos + 32 + space)
        lj = f.read(size - 32 - space)
    end = lj.rfind(b"\xff\xd9")
    if end > 0:
        lj = lj[:end + 2]
    dng = make_dng(lj, P["black"], P["white"], P["cm"], P["neutral"])
    with rawpy.imread(io.BytesIO(dng)) as raw:
        if P.get("check_raw") and index == 0:
            P["raw_first"] = raw.raw_image_visible.copy()
        rgb = raw.postprocess(demosaic_algorithm=rawpy.DemosaicAlgorithm.AHD, use_camera_wb=False, use_auto_wb=False,
                              user_wb=[P["mul"][0], 1.0, P["mul"][2], 1.0], output_color=rawpy.ColorSpace.sRGB,
                              gamma=(2.222, 4.5), no_auto_bright=True, bright=P["bright"], output_bps=16,
                              user_black=P["black"], user_sat=P["white"] - P["black"],   # LibRaw: the top AFTER the black level (with the white level itself green never reached the top: pink highlights, frame 830)
                              highlight_mode=rawpy.HighlightMode.Blend if P["highlights"] == "blend" else rawpy.HighlightMode.Clip)
    if rgb.shape != (H, W, 3):
        raise SystemExit("frame %d: developed to %s" % (num, rgb.shape))
    return rgb.astype("<u2").tobytes()


def vf_chain(sharpen, to_rgb=False):
    chain = ["scale=out_color_matrix=bt709:out_range=tv:flags=accurate_rnd+full_chroma_int", "format=yuv444p"]
    if sharpen > 0:
        chain.append("unsharp=5:5:%.2f:5:5:0.0" % sharpen)
    if to_rgb:
        chain.append("scale=in_color_matrix=bt709:in_range=tv:flags=accurate_rnd+full_chroma_int")
        chain.append("format=rgb24")
    else:
        chain.append("format=yuv420p")
        # the colour tags travel with the frames (ffmpeg 8): without this the file said primaries / transfer unknown
        chain.append("setparams=color_primaries=bt709:color_trc=bt709:colorspace=bt709:range=tv")
    return ",".join(chain)


def options(argv):
    o = {"white": 5540, "wb": "camera", "bright": 1.0, "sharpen": 0.6, "crf": 15, "workers": 14, "last": 0, "crops": None,
         "highlights": "clip"}
    i = 0
    rest = []
    while i < len(argv):
        a = argv[i]
        if a.startswith("--") and a[2:] in o:
            o[a[2:]] = argv[i + 1]
            i += 2
        else:
            rest.append(a)
            i += 1
    for k in ("white", "crf", "workers", "last"):
        o[k] = int(o[k])
    for k in ("bright", "sharpen"):
        o[k] = float(o[k])
    return o, rest


def params_for(clip, o):
    info = clip_info(clip)
    if info.get("res") != (W, H) or info.get("bpp") != 14:
        raise SystemExit("not a 3840x2160 14-bit clip: %s" % info.get("res"))
    if o["wb"] == "camera":
        mode, kelvin, gr, gg, gb = info["wbal"]
        mul = (gg / gr, 1.0, gg / gb)
    else:
        r, b = (float(x) for x in o["wb"].split(","))
        mul = (r, 1.0, b)
    return {"clip": clip, "frames": info["frames"], "black": info["black"], "white": o["white"], "cm": info["cm"],
            "neutral": (1 / mul[0], 1.0, 1 / mul[2]), "mul": mul, "bright": o["bright"],
            "highlights": o["highlights"]}, info


def write_params(path, p, o, info, extra=""):
    with open(path, "w", encoding="utf-8") as f:
        f.write("clip %s\nframes %d (numbers %d..%d)\nblack %d, white %d (header %d)\n" % (
            p["clip"], len(p["frames"]), p["frames"][0][0], p["frames"][-1][0], p["black"], p["white"], info["white_hdr"]))
        f.write("white balance %s: multipliers R %.4f G 1 B %.4f (WBAL of the clip: mode %d, %d K, gains %d %d %d)\n" % (
            o["wb"], p["mul"][0], p["mul"][2], *info["wbal"]))
        f.write("colour matrix (XYZ D65 -> camera, from RAWI): %s\n" % " ".join("%.4f" % x for x in p["cm"]))
        f.write("LibRaw (rawpy %s, LibRaw %s): AHD, sRGB primaries, gamma 2.222 / 4.5 (BT.709), no auto brightness, "
                "bright %.2f, highlights %s, 16 bit\n" % (rawpy.__version__, ".".join(str(x) for x in rawpy.libraw_version), p["bright"],
                                                    p["highlights"]))
        f.write("ffmpeg: %s\n%s" % (vf_chain(o["sharpen"]), extra))


def main():
    if len(sys.argv) < 3:
        print(__doc__)
        return 2
    mode, clip = sys.argv[1], sys.argv[2]
    o, rest = options(sys.argv[3:])
    p, info = params_for(clip, o)
    if mode == "info":
        print("frames %d, fps %s, black %d, white in the header %d, WBAL %s, cm %s" % (
            len(p["frames"]), info["fps"], p["black"], info["white_hdr"], info["wbal"], ["%.4f" % x for x in p["cm"]]))
        return 0
    if mode == "stills":
        out_dir, which = rest[0], [int(x) for x in rest[1].split(",")]
        os.makedirs(out_dir, exist_ok=True)
        crops = [(0, 1800), (1440, 810)]
        if o["crops"]:
            crops = [tuple(int(v) for v in c.split(",")) for c in o["crops"].split(";")]
        index = {num: k for k, (num, _, _, _) in enumerate(p["frames"])}
        init_worker(p)
        tag = "wb-%s_b%.2f_s%.2f_h%s" % (o["wb"].replace(",", "-"), o["bright"], o["sharpen"], o["highlights"])
        for n in which:
            rgb = develop(index[n])
            base = os.path.join(out_dir, "f%04d_%s" % (n, tag))
            vf = vf_chain(o["sharpen"], to_rgb=True)
            jobs = [("%s_full1920.png" % base, vf + ",scale=1920:-2:flags=lanczos")]
            for x, y in crops:
                jobs.append(("%s_crop_%d_%d.png" % (base, x, y), vf + ",crop=960:540:%d:%d" % (x, y)))
            for out, chain in jobs:
                r = subprocess.run(["ffmpeg", "-v", "error", "-y", "-f", "rawvideo", "-pix_fmt", "rgb48le", "-s", "%dx%d" % (W, H),
                                    "-i", "-", "-vf", chain, "-frames:v", "1", out], input=rgb, capture_output=True)
                if r.returncode:
                    raise SystemExit(r.stderr.decode(errors="replace")[-2000:])
            print("frame %d: %s" % (n, ", ".join(os.path.basename(j[0]) for j in jobs)))
        write_params(os.path.join(out_dir, "params_%s.txt" % tag), p, o, info)
        return 0
    if mode == "video":
        out = rest[0]
        frames = p["frames"][:o["last"]] if o["last"] else p["frames"]
        p["frames"] = frames
        cmd = ["ffmpeg", "-v", "error", "-y", "-f", "rawvideo", "-pix_fmt", "rgb48le", "-s", "%dx%d" % (W, H),
               "-framerate", "24000/1001", "-i", "-", "-vf", vf_chain(o["sharpen"]),
               "-c:v", "libx264", "-preset", "slow", "-crf", str(o["crf"]), "-profile:v", "high", "-pix_fmt", "yuv420p",
               "-bf", "2", "-g", "12", "-keyint_min", "12", "-sc_threshold", "0", "-flags", "+cgop",
               "-colorspace", "bt709", "-color_primaries", "bt709", "-color_trc", "bt709", "-color_range", "tv",
               "-movflags", "+faststart", out]
        enc = subprocess.Popen(cmd, stdin=subprocess.PIPE)
        done = 0
        with Pool(o["workers"], initializer=init_worker, initargs=(p,)) as pool:
            for rgb in pool.imap(develop, range(len(frames)), chunksize=1):
                enc.stdin.write(rgb)
                done += 1
                if done % 50 == 0:
                    print("%d of %d frames" % (done, len(frames)), flush=True)
        enc.stdin.close()
        rc = enc.wait()
        write_params(out + ".params.txt", p, o, info, "x264: %s\n" % " ".join(cmd[cmd.index("-c:v"):-1]))
        print("%s: %d frames, ffmpeg exit %d" % (out, done, rc))
        return rc
    print(__doc__)
    return 2


if __name__ == "__main__":
    sys.exit(main())
