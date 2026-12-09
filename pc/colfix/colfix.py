"""
colfix - the 8-column stripes of the Full 4K clips (5D3, sensor clock /12; handover/EXPERIMENTS.md E103, E104, E105).

A pixel of column phase k = x mod 8 (one of the 8 readout channels) reads e_k(level, x) above the mean of the four phases
of its column parity. e grows without proportion towards the top of the range (2.75 % at 3390 of 3515 at /12, E103),
depends on the place across the width and not on the row, and is the same in every frame of a clip. This fits e from a
clip (the sample that `row2conv --every N` writes), checks it on frames the fit did not use, and writes the table that
`row2conv --colfix` applies: value' = value - e(true level, x), the true level solved from value = level + e(level) (two
rounds), no correction at saturation, never more than 4 % of the level.

The table (.cfx) is the one definition of the correction: per (phase, segment of the width) a list of corrections in 1/16
of a raw unit for every raw value 0..16383, per column two segments and a weight in 1/256; integer arithmetic, so this
program and row2conv.c give the same bytes (test_colfix.py checks it).

usage:
  colfix.py fit <clip.MLV> <out base> [--nx 12] [--sat <raw>] [--ref <reference.npz>] [--max-frames N] [--workers N]
                [--sums c|py]
      --sums c (default, 2026-12-08): the sums of the fit and of its check by row2conv.exe --measure (C: the sums of
      accumulate() exactly, test_colfix 10 and 13; check pass --measure-corrected), several processes; 70 s -> a few s
      for 141 frames. py: as before (decoded by LibRaw, accumulate() in numpy); also when row2conv.exe is missing,
      with --max-frames or with --nx other than 12
        [--force]
      even frames fit, odd frames check (pattern before / after by level; a level where it is not smaller gets no
      correction), then all frames fit; writes <base>.npz (profile), <base>.cfx (table for row2conv --colfix) and
      <base>.txt (report). Exit 0: table written; 3: no usable profile (no table; the report says why).
  colfix.py measure <clip.MLV> [--every N] [--from K] [--sat <raw>] [--workers N]
      the pattern by level (e.g. of a corrected clip: give --sat of its fit, the correction spreads the clipped values)
  colfix.py report <profile.npz>
  colfix.py table <profile.npz> [<out.cfx>]                             the table of a profile again
  colfix.py merge <own.npz> <reference.npz> <out base>                  cells without data in the clip from the reference
  colfix.py apply-raw <table.cfx> <in.u16> <out.u16>                    one 3840 x 2160 frame of raw uint16 (PC test)
"""
import io
import os
import struct
import sys
import time
from multiprocessing import Pool

import numpy as np
import rawpy

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, os.path.join(os.path.dirname(HERE), "develop"))
import develop_clip as dc  # noqa: E402

VERSION = 1
W, H = 3840, 2160
WIN = 16                # same-colour samples of the window that gives a pixel's local level: 32 columns = 4 periods
# level bins above black for a clip that saturates 3515 above black (E103); scaled to each clip's own saturation level
EDGES_REF = np.array([40, 90, 160, 260, 400, 580, 800, 1050, 1300, 1550, 1800, 2050, 2300, 2500, 2700, 2850, 3000, 3120,
                      3220, 3300, 3370, 3420, 3460, 3490, 3510, 3530, 3560], float)
SAT_REF = 3515.0
MIN_N = 4000            # samples a level bin of a phase needs (whole width)
MIN_CELL = 1500         # samples a cell (phase, level bin, segment of the width) needs
CAP = 0.04              # no correction above 4 % of the level (measured at most 2.75 %, E103)
MAX_REJECTED = 0.25     # a profile with a larger share of its data cells above the cap is not used
LUT_LEN = 16384
OFS = 1024              # (e + 2048 + (OFS << 12)) >> 12: a floor division of a non-negative number, in C as in numpy


# ---------------------------------------------------------------- clip, frames

def clip_meta(path):
    """develop_clip.clip_info + ISO, shutter and the INFO strings"""
    info = dc.clip_info(path)
    info["iso"] = info["shutter_us"] = 0
    info["infos"] = []
    with open(path, "rb") as f:
        for kind, pos, size in dc.blocks(path):
            if kind == b"EXPO" and not info["iso"]:
                f.seek(pos + 16)
                _, iso, _, _, shutter = struct.unpack("<IIIIQ", f.read(24))
                info["iso"], info["shutter_us"] = iso, shutter
            elif kind == b"INFO":
                f.seek(pos + 16)
                info["infos"].append(f.read(size - 16).split(b"\0")[0].decode("latin1"))
    if info.get("res") != (W, H):
        raise SystemExit("%s: %s, this is for %dx%d" % (path, info.get("res"), W, H))
    return info


def corrected_by(info):
    return [s for s in info["infos"] if s.startswith("colfix")]


def read_frame(clip, entry, black, cm):
    """one frame's raw values (uint16, 2160 x 3840): its lossless JPEG wrapped as a DNG, decoded by LibRaw"""
    num, pos, size, space = entry
    with open(clip, "rb") as f:
        f.seek(pos + 32 + space)
        lj = f.read(size - 32 - space)
    lj = lj[:lj.rfind(b"\xff\xd9") + 2]
    dng = dc.make_dng(lj, black, 16383, cm, (0.5, 1.0, 0.6))
    with rawpy.imread(io.BytesIO(dng)) as raw:
        img = raw.raw_image_visible.copy()
    if img.shape != (H, W):
        raise SystemExit("frame %d: %s, not %dx%d" % (num, img.shape, H, W))
    return img


# ---------------------------------------------------------------- sums

def accumulate(img, black, edges, nx, S):
    """S[8][bins][nx][3] += count, sum of the local level, sum of the rest (pixel minus its window's mean); bins and
    windows as pc/colfix/colcal2.py (E103)"""
    nb = len(edges) - 1
    n = 8 * nb * nx
    flat = S.reshape(n, 3)
    h = WIN // 2
    seg = W / nx
    for par in (0, 1):
        p = img[:, par::2].astype(np.float64) - black
        cs = np.zeros((p.shape[0], p.shape[1] + 1))
        np.cumsum(p, axis=1, out=cs[:, 1:])
        i = np.arange(h, p.shape[1] - h)
        b = (cs[:, i + h] - cs[:, i - h]) / (2 * h)
        d = p[:, i] - b
        m = (b > edges[0]) & (b < edges[-1]) & (np.abs(d) < 0.05 * b + 8)
        bi = np.clip(np.searchsorted(edges, b) - 1, 0, nb - 1)
        xcol = par + 2 * i
        ph = xcol % 8
        sg = np.minimum((xcol / seg).astype(int), nx - 1)
        key = (ph[None, :] * nb + bi) * nx + sg[None, :]
        km = key[m]
        flat[:, 0] += np.bincount(km, minlength=n)
        flat[:, 1] += np.bincount(km, weights=b[m], minlength=n)
        flat[:, 2] += np.bincount(km, weights=d[m], minlength=n)


_G = {}


def _init(clip, black, cm, edges, nx, lut):
    _G.update(clip=clip, black=black, cm=cm, edges=edges, nx=nx, lut=lut)


def _sums(entry):
    img = read_frame(_G["clip"], entry, _G["black"], _G["cm"])
    nb = len(_G["edges"]) - 1
    S = np.zeros((8, nb, _G["nx"], 3))
    accumulate(img, _G["black"], _G["edges"], _G["nx"], S)
    S2 = None
    if _G["lut"] is not None:
        S2 = np.zeros_like(S)
        accumulate(apply_lut(img, _G["lut"]), _G["black"], _G["edges"], _G["nx"], S2)
    return S, S2


def _hist(entry):
    img = read_frame(_G["clip"], entry, _G["black"], _G["cm"])
    return np.bincount(img.ravel(), minlength=LUT_LEN)


def workers_default():
    return max(1, min(12, (os.cpu_count() or 4) - 2))


R2C = os.path.join(os.path.dirname(HERE), "row2conv", "row2conv.exe")
R2C_NX = 12             # M_NX of row2conv's measure


def measure_records(path, nb, nx):
    """[(frame number, sums)] of a row2conv --measure file, in its order"""
    d = open(path, "rb").read()
    magic, ver, fnb, fnx, black, nfr = struct.unpack("<4sIIIiI", d[:24])
    if magic != b"R2CM" or ver != 1 or fnb != nb or fnx != nx:
        raise ValueError("%s: not a measure file of %d bins x %d segments" % (path, nb, nx))
    o = 64 + 8 * (nb + 1)
    ns = 8 * nb * nx * 3
    out = []
    for _ in range(nfr):
        out.append((struct.unpack("<I", d[o:o + 4])[0], np.frombuffer(d, "<f8", ns, o + 8).reshape(8, nb, nx, 3)))
        o += 8 + 8 * ns
    return out


def run_sums_c(clip, entries, start, edges, nx, lut, workers, tmp):
    """run_sums() of entries[start::2] (entries = every frame of the clip, frame-number order) by row2conv --measure:
    each process a range (--every 2 --range a:b); with lut also the sums of the frames corrected by it
    (--measure-corrected). Summed in frame order. None when row2conv cannot do it (the caller sums in Python)."""
    import subprocess
    want = [e[0] for e in entries[start::2]]
    c = len(want)
    if not os.path.exists(R2C) or nx != R2C_NX or not c:
        return None
    k = max(1, min(workers, c))
    ranges = [(start + 2 * (c * i // k), min(len(entries), start + 2 * (c * (i + 1) // k))) for i in range(k)]
    ranges = [r for r in ranges if r[0] < r[1]]
    es = ",".join("%.17g" % e for e in edges)
    cfx = None
    if lut is not None:
        cfx = tmp + ".check.cfx"
        write_cfx(cfx, lut)
    jobs = []
    for kind in (("plain", "corrected") if lut is not None else ("plain",)):
        for i, (a, b) in enumerate(ranges):
            out = "%s.sums_%s_%d_%02d.bin" % (tmp, kind, start, i)
            cmd = [R2C, "--measure", out, "--edges", es, "--every", "2", "--range", "%d:%d" % (a, b)]
            if kind == "corrected":
                cmd += ["--colfix", cfx, "--measure-corrected"]
            jobs.append((kind, out, subprocess.Popen(cmd + [clip], stdout=subprocess.PIPE, stderr=subprocess.STDOUT)))
    res, ok = {"plain": [], "corrected": []}, True
    for kind, out, pr in jobs:
        msg = pr.communicate()[0]
        if pr.returncode or not os.path.exists(out):
            ok = False
            print("row2conv --measure: exit %d %s" % (pr.returncode, msg.decode("latin1", "replace").strip()[-200:]),
                  flush=True)
        else:
            res[kind] += measure_records(out, len(edges) - 1, nx)
        if os.path.exists(out):
            os.remove(out)
    if cfx and os.path.exists(cfx):
        os.remove(cfx)
    if not ok or [n for n, _ in res["plain"]] != want or (lut is not None and [n for n, _ in res["corrected"]] != want):
        print("row2conv --measure: not the frames asked for: the sums in Python", flush=True)
        return None
    S = S2 = None
    for _, a in res["plain"]:
        S = a.copy() if S is None else S + a
    for _, a in res["corrected"]:
        S2 = a.copy() if S2 is None else S2 + a
    return S, S2


def run_sums(clip, info, entries, edges, nx, lut, workers):
    S = S2 = None
    with Pool(workers, initializer=_init, initargs=(clip, info["black"], info["cm"], edges, nx, lut)) as pool:
        for k, (a, b) in enumerate(pool.imap_unordered(_sums, entries, chunksize=1)):
            S = a if S is None else S + a
            if b is not None:
                S2 = b if S2 is None else S2 + b
            if (k + 1) % 25 == 0:
                print("  %d of %d frames" % (k + 1, len(entries)), flush=True)
    return S, S2


def saturation_hump(hist, black, white):
    """(top, quarter, highest) of the hump the clipped highlights make at the top of the histogram, or None (no hump);
    saturation_of below, pc/offload/cdng.py (white level of the DNG: just under the top, E102)"""
    total = hist.sum()
    vmax = int(np.nonzero(hist)[0].max())
    lo = black + int(0.7 * (white - black))
    hs = np.convolve(hist.astype(np.float64), np.ones(5) / 5, mode="same")
    if vmax - 60 > lo:
        a = max(lo + 60, vmax - 160)
        p = a + int(np.argmax(hs[a:vmax + 1]))
        if hs[p] >= 1.5 * max(hs[p - 60], 1.0) and hist[p - 20:vmax + 1].sum() > 2e-5 * total:
            after = np.nonzero(hs[p:vmax + 1] < 0.25 * hs[p])[0]
            q = p + int(after[0]) if len(after) else vmax
            return p, q, vmax
    return None


def saturation_of(hist, black, white):
    """(raw value, how found): the clipped highlights make a hump at the top of the histogram (soft: the phases top out a
    few units apart, M06-1949: hump at 5536..5556, almost nothing above 5572); the saturation is where the hump's
    smoothed count falls to a quarter of its top. Without a hump: the header's white level."""
    h = saturation_hump(hist, black, white)
    if h:
        p, q, vmax = h
        return q, "the clipped values' hump tops at %d and falls to a quarter at %d (highest value %d)" % (p, q, vmax)
    return white, "no hump of clipped values: the header's white level"


def find_saturation(clip, info, entries, workers):
    sample = entries[::max(1, len(entries) // 16)][:16]
    with Pool(min(workers, len(sample)), initializer=_init,
              initargs=(clip, info["black"], info["cm"], None, 1, None)) as pool:
        hist = np.sum(pool.map(_hist, sample), axis=0)
    sat, how = saturation_of(hist, info["black"], info["white_hdr"])
    return sat, how + " (%d frames)" % len(sample)


# ---------------------------------------------------------------- curves

def phase_curve(sums):
    """sums[8][3] -> the phases' mean rest minus the mean of the four phases of their column parity"""
    mean = sums[:, 2] / np.maximum(sums[:, 0], 1)
    out = np.zeros(8)
    for par in (0, 1):
        phs = [par, par + 2, par + 4, par + 6]
        out[phs] = mean[phs] - mean[phs].mean()
    return out


def pp_table(S):
    """per level bin: (level, pattern peak to peak over the whole width, fewest samples of a phase) or None"""
    tot = S.sum(axis=2)
    rows = []
    for j in range(S.shape[1]):
        n = tot[:, j, 0]
        if n.min() < MIN_N:
            rows.append(None)
            continue
        c = phase_curve(tot[:, j, :])
        rows.append((tot[:, j, 1].sum() / n.sum(), c.max() - c.min(), n.min()))
    return rows


def curves(S, edges, sat_level, masked=(), cap=CAP):
    """e2[8][bins][nx]; a cell (phase, bin, segment) without data takes the whole width's curve plus its segment's own
    difference from it at the nearest level with data; no correction from saturation on and a straight line down to it
    from the last level with data (E103); data above the cap (4 % of the level) is not used; masked bins: no correction"""
    nb, nx = S.shape[1], S.shape[2]
    tot = S.sum(axis=2)
    n_all = tot[:, :, 0].sum(axis=0)
    centres = np.where(n_all > 0, tot[:, :, 1].sum(axis=0) / np.maximum(n_all, 1), (edges[:-1] + edges[1:]) / 2)
    # cells over the cap first: they do not count in the whole width's curve either (a pattern of the scene in one part
    # of the frame must not reach the rest through it)
    over = np.zeros((nb, nx), bool)
    for j in range(nb):
        for s in range(nx):
            if cap and S[:, j, s, 0].min() >= MIN_CELL and np.abs(phase_curve(S[:, j, s, :])).max() > cap * centres[j]:
                over[j, s] = True
    # ... and their neighbours in level (same segment): a bin at the edge of such a pattern holds part of it, below the
    # limit (test_colfix.py case 2: 0.3 % of the level leaked through them before)
    cell_rej = over.copy()
    cell_rej[1:] |= over[:-1]
    cell_rej[:-1] |= over[1:]
    tot = (S * (~cell_rej)[None, :, :, None]).sum(axis=2)
    pooled = np.zeros((8, nb))
    pool_ok = np.zeros(nb, bool)
    bin_rej = np.zeros(nb, bool)
    for j in range(nb):
        if tot[:, j, 0].min() < MIN_N:
            continue
        c = phase_curve(tot[:, j, :])
        if cap and np.abs(c).max() > cap * centres[j]:
            bin_rej[j] = True
            continue
        pooled[:, j] = c
        pool_ok[j] = True
    good = np.nonzero(pool_ok)[0]
    for j in range(nb):
        if not pool_ok[j] and len(good):
            pooled[:, j] = pooled[:, good[np.argmin(np.abs(good - j))]]
    jl = int(good[-1]) if len(good) else nb - 1

    def top_factor(j):
        if centres[j] >= sat_level:
            return 0.0
        if j > jl:
            return max(0.0, (sat_level - centres[j]) / max(sat_level - centres[jl], 1.0))
        return 1.0
    for j in range(nb):
        if j > jl or centres[j] >= sat_level:
            pooled[:, j] = pooled[:, jl] * top_factor(j)
    e2 = np.zeros((8, nb, nx))
    cell_ok = np.zeros((nb, nx), bool)
    for j in range(nb):
        for s in range(nx):
            e2[:, j, s] = pooled[:, j]
            if S[:, j, s, 0].min() >= MIN_CELL and not cell_rej[j, s]:
                cell_ok[j, s] = True
                e2[:, j, s] = phase_curve(S[:, j, s, :])
    peak_j = int(np.argmax(np.abs(pooled).max(axis=0)))
    for s in range(nx):
        have = np.nonzero(cell_ok[:, s])[0]
        if not len(have):
            continue
        for j in range(nb):
            if not cell_ok[j, s] and not cell_rej[j, s]:      # a cell refused: the whole width's curve alone
                jn = have[np.argmin(np.abs(have - j))]
                scale = centres[j] / centres[jn] if centres[jn] > 0 else 1.0
                fade = 1.0 if centres[j] <= centres[peak_j] else float(
                    np.abs(pooled[:, j]).max() / max(np.abs(pooled).max(), 1e-9))
                e2[:, j, s] = pooled[:, j] + (e2[:, jn, s] - pooled[:, jn]) * min(scale, 1.5) * fade
    for j in range(nb):
        if j > jl or centres[j] >= sat_level:
            for s in range(nx):
                if not cell_ok[j, s] or centres[j] >= sat_level:
                    e2[:, j, s] = e2[:, jl, s] * top_factor(j)
    mask = np.zeros(nb, bool)
    for j in masked:
        mask[j] = True
        pooled[:, j] = 0
        e2[:, j, :] = 0
    return {"e2": e2, "pooled": pooled, "centres": centres, "cell_ok": cell_ok, "pool_ok": pool_ok,
            "cell_rejected": cell_rej, "bin_rejected": bin_rej, "masked": mask}


def judge(cv):
    """("ok", 0) or (why not, 3): no level with data, or too much of the data above the 4 % limit"""
    n_rej, n_ok = int(cv["cell_rejected"].sum()), int(cv["cell_ok"].sum())
    if not cv["pool_ok"].sum():
        return "no level with enough data (too few or too dark frames)", 3
    if n_rej > MAX_REJECTED * (n_rej + n_ok) or cv["bin_rejected"].sum() >= 3:
        return ("%d of %d cells / %d bins above the %.0f %% limit: a pattern of the scene, not of the camera?" % (
            n_rej, n_rej + n_ok, cv["bin_rejected"].sum(), 100 * CAP)), 3
    return "ok", 0


def merge_ref(cv, ref):
    """cells (and whole-width bins) without data in the clip: the reference's curves at the clip's level bins"""
    e2, pooled, cen = cv["e2"].copy(), cv["pooled"].copy(), cv["centres"]
    rc = ref["centres"]
    used = 0
    for s in range(e2.shape[2]):
        for j in range(e2.shape[1]):
            if not cv["cell_ok"][j, s] and not cv["masked"][j]:
                for k in range(8):
                    e2[k, j, s] = np.interp(cen[j], rc, ref["e2"][k, :, s])
                used += 1
    for j in range(len(cen)):
        if not cv["pool_ok"][j] and not cv["masked"][j]:
            for k in range(8):
                pooled[k, j] = np.interp(cen[j], rc, ref["pooled"][k])
    out = dict(cv)
    out["e2"], out["pooled"] = e2, pooled
    return out, used


# ---------------------------------------------------------------- the table

def build_lut(cv, black, sat_raw, nx, name):
    """per (phase, segment), in 1/16 of a unit, for every raw value: LA = the correction for a pixel of that value (true
    level solved: value = level + e(level), two rounds), LB = the correction at that local mean level (no solving: the
    window's mean holds no pattern); per column: two segments, a weight"""
    cen, e2 = cv["centres"], cv["e2"]
    black, sat_raw, nx, name = int(black), int(sat_raw), int(nx), str(name)
    sat_level = sat_raw - black
    lev = np.arange(LUT_LEN, dtype=np.float64) - black
    LA = np.zeros((8, nx, LUT_LEN), np.int16)
    LB = np.zeros((8, nx, LUT_LEN), np.int16)
    capv = CAP * np.maximum(lev, 0)
    for k in range(8):
        for s in range(nx):
            c = e2[k, :, s]

            def ef(level, c=c):
                out = np.interp(level, cen, c)
                low = level < cen[0]
                out[low] = c[0] * np.clip(level[low] / cen[0], 0, 1)
                out[level >= sat_level] = 0
                return out
            s1 = lev - ef(lev)
            s2 = lev - ef(s1)
            LA[k, s] = np.rint(np.clip(ef(s2), -capv, capv) * 16).astype(np.int16)
            LB[k, s] = np.rint(np.clip(ef(lev), -capv, capv) * 16).astype(np.int16)
    x = np.arange(W)
    if nx > 1:
        seg = W / nx
        pos = np.clip((x - 0.5 * seg) / seg, 0, nx - 1)
        s0 = np.clip(np.floor(pos).astype(int), 0, nx - 2)
        w1 = np.rint((pos - s0) * 256).astype(int)
        s1i = s0 + 1
    else:
        s0 = np.zeros(W, int)
        s1i = s0
        w1 = np.zeros(W, int)
    return {"LA": LA, "LB": LB, "s0": s0, "s1": s1i, "w0": 256 - w1, "k": x % 8, "nx": nx, "black": int(black),
            "sat_raw": int(sat_raw), "name": name}


def apply_lut(img, lut):
    """the correction in integers, exactly as row2conv.c cfx_apply. The level that picks the correction: the mean of the
    pixel's colour in its window of the row (16 samples = 32 columns, the window of the fit; table LB) where the pixel lies
    within 5 % + 8 of that mean (the fit's own rule for a smooth window), else - at edges - the pixel's own value (LA).
    Measured (E105): with the own value alone 6.0 / 17.2 / 10.7 units were left in the top three level bins, with the
    window's mean 1.0 / 2.5 / 3.8; the own value keeps edges from getting the correction of the other side's level."""
    out = np.empty_like(img)
    hw = WIN // 2
    w0 = lut["w0"].astype(np.int64)
    for par in (0, 1):
        q = img[:, par::2].astype(np.int64)
        n = q.shape[1]
        cs = np.zeros((q.shape[0], n + 1), np.int64)
        np.cumsum(q, axis=1, out=cs[:, 1:])
        i = np.arange(n)
        lo = np.clip(i - hw, 0, n - WIN)
        s = cs[:, lo + WIN] - cs[:, lo]
        # a clipped pixel (at or above saturation) stays as it is: LA gives it nothing, LB is not asked
        smooth = (100 * np.abs(WIN * q - s) <= 5 * (s - WIN * lut["black"]) + 100 * 8 * WIN) & (q < lut["sat_raw"])
        x = par + 2 * i
        k, s0, s1, w = lut["k"][x][None, :], lut["s0"][x][None, :], lut["s1"][x][None, :], w0[x][None, :]
        ia = np.minimum(q, LUT_LEN - 1)
        ib = np.minimum((s + WIN // 2) // WIN, LUT_LEN - 1)
        ea = w * lut["LA"][k, s0, ia] + (256 - w) * lut["LA"][k, s1, ia]
        eb = w * lut["LB"][k, s0, ib] + (256 - w) * lut["LB"][k, s1, ib]
        e = np.where(smooth, eb, ea)
        corr = ((e + 2048 + (OFS << 12)) >> 12) - OFS
        out[:, par::2] = np.clip(q - corr, 0, LUT_LEN - 1)
    return out


def write_cfx(path, lut):
    """header (128 bytes): "CFX1", version, width, segments, black, saturation, table length, ISO of the clip it was
    made from (row2conv refuses a clip of another black level or ISO), name; then s0, s1, w0 per column; LA; LB"""
    name = lut["name"].encode("ascii", "replace")[:95]
    hdr = struct.pack("<4sIIIiiII", b"CFX1", VERSION, W, lut["nx"], lut["black"], lut["sat_raw"], LUT_LEN,
                      int(lut.get("iso", 0)))
    hdr += name.ljust(96, b"\0")
    with open(path, "wb") as f:
        f.write(hdr)
        for a in (lut["s0"], lut["s1"], lut["w0"]):
            f.write(np.asarray(a).astype("<u2").tobytes())
        f.write(lut["LA"].astype("<i2").tobytes())
        f.write(lut["LB"].astype("<i2").tobytes())


def read_cfx(path):
    d = open(path, "rb").read()
    magic, ver, width, nx, black, sat_raw, ll, iso = struct.unpack("<4sIIIiiII", d[:32])
    if magic != b"CFX1" or ver != VERSION or width != W or ll != LUT_LEN:
        raise SystemExit("%s: not a table of version %d for %d columns" % (path, VERSION, W))
    name = d[32:128].split(b"\0")[0].decode("ascii")
    o = 128
    cols = [np.frombuffer(d, "<u2", W, o + i * 2 * W).astype(int) for i in range(3)]
    n = 8 * nx * LUT_LEN
    LA = np.frombuffer(d, "<i2", n, o + 6 * W).reshape(8, nx, LUT_LEN).copy()
    LB = np.frombuffer(d, "<i2", n, o + 6 * W + 2 * n).reshape(8, nx, LUT_LEN).copy()
    return {"LA": LA, "LB": LB, "s0": cols[0], "s1": cols[1], "w0": cols[2], "k": np.arange(W) % 8, "nx": nx,
            "black": black, "sat_raw": sat_raw, "name": name, "iso": iso}


# ---------------------------------------------------------------- reports

class Out:
    def __init__(self):
        self.lines = []

    def __call__(self, s=""):
        print(s, flush=True)
        self.lines.append(s)

    def text(self):
        return "\n".join(self.lines) + "\n"


def profile_table(out, cv, title):
    e2, pooled, cen, cell_ok, pool_ok = cv["e2"], cv["pooled"], cv["centres"], cv["cell_ok"], cv["pool_ok"]
    nx = e2.shape[2]
    out(title)
    out("   level   whole width: peak to peak, raw units (%% of the level) | by third of the width: cells with data, mean p-p")
    thirds = [range(0, nx // 3), range(nx // 3, 2 * nx // 3), range(2 * nx // 3, nx)]
    for j in range(len(cen)):
        if not pool_ok[j]:
            continue
        v = pooled[:, j]
        line = "   %5.0f   %5.1f (%.2f %%)%s |" % (cen[j], v.max() - v.min(), 100 * (v.max() - v.min()) / cen[j],
                                                 " no correction (check)" if cv["masked"][j] else "")
        for t in thirds:
            ss = [s for s in t if cell_ok[j, s]]
            if ss:
                line += "  %5.1f (%d of %d)" % (float(np.mean([e2[:, j, s].max() - e2[:, j, s].min() for s in ss])),
                                               len(ss), len(t))
            else:
                line += "      - (0 of %d)" % len(t)
        out(line)
    out("   cells with data: %d of %d; above the %.0f %% limit (not used): %d cells, %d whole-width bins" % (
        cell_ok.sum(), cell_ok.size, 100 * CAP, cv["cell_rejected"].sum(), cv["bin_rejected"].sum()))


def edges_for(sat_level):
    return EDGES_REF * (sat_level / SAT_REF)


# ---------------------------------------------------------------- commands

def cmd_fit(clip, base, nx=12, sat=None, ref_path=None, max_frames=0, workers=None, force=False, sums="c"):
    t0 = time.time()
    out = Out()
    workers = workers or workers_default()
    info = clip_meta(clip)
    name = os.path.basename(clip)
    out("colfix %d fit: %s, %d frames, black %d, white in the header %d, ISO %d, shutter %d us, fps %d/%d" % (
        VERSION, name, len(info["frames"]), info["black"], info["white_hdr"], info["iso"], info["shutter_us"],
        info["fps"][0], info["fps"][1]))
    if corrected_by(info) and not force:
        out("the clip is corrected already (%s): use measure for what is left; no table" % corrected_by(info)[0])
        return finish(out, base, None, 3)
    entries = info["frames"]
    if max_frames and len(entries) > max_frames:
        entries = [entries[int(i)] for i in np.linspace(0, len(entries) - 1, max_frames)]
    if len(entries) < 4:
        out("only %d frames: no profile" % len(entries))
        return finish(out, base, None, 3)
    black = info["black"]
    if sat:
        sat_raw, sat_src = int(sat), "given (--sat)"
    else:
        sat_raw, sat_src = find_saturation(clip, info, entries, workers)
    sat_level = sat_raw - black
    edges = edges_for(sat_level)
    out("saturation: raw %d = %d above black; %s" % (sat_raw, sat_level, sat_src))
    ref = None
    if ref_path:
        ref = np.load(ref_path)
        why = []
        if abs(int(ref["black"]) - black) > 2:
            why.append("black %d" % int(ref["black"]))
        if abs(int(ref["sat_raw"]) - sat_raw) > 0.01 * sat_level:
            why.append("saturation %d" % int(ref["sat_raw"]))
        if int(ref["nx"]) != nx:
            why.append("%d segments" % int(ref["nx"]))
        if int(ref["iso"]) != info["iso"]:
            why.append("ISO %d" % int(ref["iso"]))
        if abs(float(ref["fps_nom"]) / max(float(ref["fps_den"]), 1) - info["fps"][0] / max(info["fps"][1], 1)) > 0.05:
            why.append("%s/%s fps" % (int(ref["fps_nom"]), int(ref["fps_den"])))
        if why:
            out("reference %s NOT used: made with other settings (%s)" % (ref_path, ", ".join(why)))
            ref = None
        else:
            out("reference: %s" % ref_path)
    fit_e, check_e = entries[0::2], entries[1::2]
    c_sums = sums == "c" and not (max_frames and len(info["frames"]) > max_frames)
    out("fit on %d frames (even), check on %d frames (odd); %d segments of the width, %d processes%s" % (
        len(fit_e), len(check_e), nx, workers, ", sums by row2conv --measure" if c_sums else ""))
    r = run_sums_c(clip, entries, 0, edges, nx, None, max(workers, os.cpu_count() or 1), base) if c_sums else None
    if r is None:
        if c_sums:
            out("sums by row2conv not possible: in Python")
            c_sums = False
        r = run_sums(clip, info, fit_e, edges, nx, None, workers)
    S_f = r[0]
    cv_f = curves(S_f, edges, sat_level)
    lut_f = build_lut(cv_f, black, sat_raw, nx, "check")
    r = run_sums_c(clip, entries, 1, edges, nx, lut_f, max(workers, os.cpu_count() or 1), base) if c_sums else None
    if r is None:
        if c_sums:
            out("sums by row2conv not possible: in Python")
        r = run_sums(clip, info, check_e, edges, nx, lut_f, workers)
    S_h, S_hc = r
    before, after = pp_table(S_h), pp_table(S_hc)
    out()
    out("check on the %d frames the fit did not use: pattern by level, peak to peak, raw units (whole width)" % len(check_e))
    out("   level   before    after")
    masked = []
    nb = len(edges) - 1
    chk_b, chk_a = np.full(nb, np.nan), np.full(nb, np.nan)
    for j in range(nb):
        if before[j] is None or after[j] is None:
            continue
        chk_b[j], chk_a[j] = before[j][1], after[j][1]
        bad = after[j][1] >= before[j][1]
        if bad:
            masked.append(j)
        out("   %5.0f   %6.2f   %6.2f%s" % (before[j][0], before[j][1], after[j][1],
                                          "   NOT smaller: this level gets no correction" if bad else ""))
    out("levels without correction: %s" % (", ".join("%.0f" % before[j][0] for j in masked) or "none"))
    S = S_f + S_h
    cv = curves(S, edges, sat_level, masked)
    status, code = judge(cv)
    used_ref = 0
    if ref is not None:
        if code:
            out("the clip's own profile is not usable (%s): the reference alone" % status)
            cv = {k: ref[k] for k in ("e2", "pooled", "centres", "cell_ok", "pool_ok", "cell_rejected", "bin_rejected")}
            cv["masked"] = np.zeros(len(cv["centres"]), bool)
            status, code = "reference only", 0
        else:
            cv, used_ref = merge_ref(cv, ref)
            status += "; %d cells from the reference" % used_ref
    out()
    profile_table(out, cv, "profile (all %d frames): %s" % (len(entries), status))
    tname = "%s %d frames nx %d sat %d black %d%s" % (os.path.splitext(name)[0], len(entries), nx, sat_raw, black,
                                                      " +ref" if used_ref else "")
    prof = dict(cv)
    prof.update(version=VERSION, black=black, sat_raw=sat_raw, sat_level=sat_level, sat_source=sat_src, edges=edges, S=S,
                nx=nx, check_before=chk_b, check_after=chk_a, clip=name, frames=len(entries), frames_fit=len(fit_e),
                frames_check=len(check_e), first=entries[0][0], last=entries[-1][0], iso=info["iso"],
                shutter_us=info["shutter_us"], fps_nom=info["fps"][0], fps_den=info["fps"][1], bpp=info["bpp"],
                white_hdr=info["white_hdr"], status=status, ref=ref_path or "", table_name=tname)
    out("time %.0f s" % (time.time() - t0))
    return finish(out, base, prof, code)


def finish(out, base, prof, code):
    if prof is not None:
        prof["report"] = out.text()
        np.savez(base + ".npz", **prof)
        if code == 0:
            lut = build_lut(prof, prof["black"], prof["sat_raw"], prof["nx"], prof["table_name"])
            lut["iso"] = int(prof["iso"])
            write_cfx(base + ".cfx", lut)
            out("written: %s.npz, %s.cfx (table '%s')" % (base, base, prof["table_name"]))
        else:
            out("written: %s.npz; NO table" % base)
    elif os.path.exists(base + ".cfx"):
        os.remove(base + ".cfx")
    with open(base + ".txt", "w", encoding="utf-8") as f:
        f.write(out.text())
    return code


def cmd_measure(clip, every=8, start=0, workers=None, sat=None):
    workers = workers or workers_default()
    info = clip_meta(clip)
    entries = info["frames"][start::every]
    if sat:
        sat_raw, src = int(sat), "given (--sat)"
    else:
        # a corrected clip: its clipped values' hump is spread by the correction - give --sat of the fit to compare
        sat_raw, src = find_saturation(clip, info, entries, workers)
    edges = edges_for(sat_raw - info["black"])
    out = Out()
    out("measure %s: %d frames (every %d from %d); saturation %d (%s)%s" % (
        os.path.basename(clip), len(entries), every, start, sat_raw, src,
        "; corrected by: " + corrected_by(info)[0] if corrected_by(info) else ""))
    S, _ = run_sums(clip, info, entries, edges, 12, None, workers)
    cv = curves(S, edges, sat_raw - info["black"], cap=0)
    profile_table(out, cv, "pattern by level (as fitted, no limits)")
    return 0


def cmd_merge(own_path, ref_path, base):
    own, ref = dict(np.load(own_path)), np.load(ref_path)
    cv, used = merge_ref(own, ref)
    own.update(cv)
    own["status"] = str(own["status"]) + "; %d cells from %s" % (used, ref_path)
    own["ref"] = ref_path
    own["table_name"] = str(own["table_name"]) + " +ref"
    out = Out()
    profile_table(out, own, "merged: %s" % own["status"])
    return finish(out, base, own, 0)


def main(argv):
    if len(argv) < 2:
        print(__doc__)
        return 2
    mode, args = argv[0], argv[1:]
    opt = {}
    pos = []
    k = 0
    while k < len(args):
        if args[k] == "--force":
            opt["force"] = True
            k += 1
        elif args[k].startswith("--"):
            opt[args[k][2:]] = args[k + 1]
            k += 2
        else:
            pos.append(args[k])
            k += 1
    wk = int(opt["workers"]) if "workers" in opt else None
    if mode == "fit":
        return cmd_fit(pos[0], pos[1], int(opt.get("nx", 12)), opt.get("sat"), opt.get("ref"),
                       int(opt.get("max-frames", 0)), wk, opt.get("force", False), opt.get("sums", "c"))
    if mode == "measure":
        return cmd_measure(pos[0], int(opt.get("every", 8)), int(opt.get("from", 0)), wk, opt.get("sat"))
    if mode == "report":
        print(str(np.load(pos[0])["report"]))
        return 0
    if mode == "table":
        prof = np.load(pos[0])
        lut = build_lut(prof, prof["black"], prof["sat_raw"], prof["nx"], str(prof["table_name"]))
        lut["iso"] = int(prof["iso"])
        out = pos[1] if len(pos) > 1 else pos[0][:-4] + ".cfx"
        write_cfx(out, lut)
        print("written: %s (table '%s', ISO %d)" % (out, lut["name"], lut["iso"]))
        return 0
    if mode == "merge":
        return cmd_merge(pos[0], pos[1], pos[2])
    if mode == "apply-raw":
        lut = read_cfx(pos[0])
        img = np.fromfile(pos[1], "<u2").reshape(H, W)
        apply_lut(img, lut).astype("<u2").tofile(pos[2])
        return 0
    print(__doc__)
    return 2


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
