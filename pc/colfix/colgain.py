"""colgain (E113) - the strength of the stripes frame by frame, and the clip's strength against the column table's reference:
the gain file of row2conv --colfix-gain.

E111 / E112: the stripes never move, but their strength does - smoothly while the camera warms (+3.5 .. +9 pct in 35-48 s)
and, in one clip (M06-1826), in steps of -23 pct when the analog chain switches state (every 1-2 s, then for good). The
clip's profile (colfix.py fit, a sample of about 150 frames) holds the clip's mean strength; a frame of another strength
keeps the difference.

Input: row2conv --measure (per frame the sums of colfix.accumulate on the frame as recorded) and the clip's profile.
Per frame and cell (level bin x segment of the width): the frame's 8-phase pattern projected on the profile's at the cell's
level; each cell's ratio divided by that cell's median over the frames (a cell's shape differs a little from the profile's,
and a moving scene changes the cells a frame has, E112); the frame's value: the weighted median of its cells. Then
steps (the 6 frames after against the 6 before, larger than 0.06 and than 6 x the noise) cut the clip into parts; inside a
part a moving mean over 25 frames (1 s); the mean over the clip = 1.
The column strength s: the clip's profile against the reference's (the column table was made from that clip) - one
number over the cells both have at the same level (kmodel.py); the fine column pattern grows like the 8-phase one between
clips (E113: 0.93 / 0.96 against 0.92 / 1.0). 1.0 when fewer than 20 cells compare.

usage: colgain.py <measure.bin> <clip profile.npz> <out gain.txt> [--ref <reference profile.npz>] [--report <out.txt>]
"""
import os
import struct
import sys

import numpy as np

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import colfix as cf  # noqa: E402
import kmodel  # noqa: E402

MIN_N = 2000            # samples a phase of a cell needs in one frame
MIN_PP = 1.0            # the profile's pattern in a cell at least this peak to peak (raw units)
STEP_MIN = 0.06
HALF = 12               # the moving mean: 2 x 12 + 1 frames


def read_measure(path):
    d = open(path, "rb").read()
    magic, ver, nb, nx, black, nfr, has_cols, width, iso, corrected = struct.unpack("<4sIIIiIIIII", d[:40])
    if magic != b"R2CM" or ver != 1:
        raise SystemExit("%s: not a measure file of row2conv" % path)
    o = 64
    edges = np.frombuffer(d, "<f8", nb + 1, o)
    o += 8 * (nb + 1)
    ns = 8 * nb * nx * 3
    nums, S = [], []
    for _ in range(nfr):
        nums.append(struct.unpack("<II", d[o:o + 8])[0])
        S.append(np.frombuffer(d, "<f8", ns, o + 8).reshape(8, nb, nx, 3))
        o += 8 + 8 * ns
    SC = np.frombuffer(d, "<f8", nb * width * 3, o).reshape(nb, width, 3) if has_cols else None
    return {"edges": edges, "nb": nb, "nx": nx, "black": black, "iso": iso, "nums": np.array(nums), "S": S, "SC": SC,
            "corrected": corrected}


def profile_pattern(prof, s, level):
    """the profile's 8-phase pattern in segment s at a level (linear between its bin centres), parity means off"""
    cen, e2 = prof["centres"], prof["e2"]
    pb = np.array([np.interp(level, cen, e2[k, :, s]) for k in range(8)])
    for par in (0, 1):
        phs = [par, par + 2, par + 4, par + 6]
        pb[phs] -= pb[phs].mean()
    return pb


def frame_cells(Sf, prof):
    """{(bin, segment): (ratio, weight)} of one frame"""
    out = {}
    nb, nx = Sf.shape[1], Sf.shape[2]
    for j in range(nb):
        for s in range(nx):
            c = Sf[:, j, s, :]
            if c[:, 0].min() < MIN_N:
                continue
            level = c[:, 1].sum() / c[:, 0].sum()
            if level >= prof["sat_level"] * 0.97:
                continue
            pb = profile_pattern(prof, s, level)
            if pb.max() - pb.min() < MIN_PP:
                continue
            pa = cf.phase_curve(c)
            den = (pb * pb).sum()
            out[(j, s)] = ((pa * pb).sum() / den, den)
    return out


def wmedian(v, w):
    o = np.argsort(v)
    v, w = v[o], w[o]
    c = np.cumsum(w)
    return v[np.searchsorted(c, c[-1] / 2.0)]


def raw_strength(frames, prof):
    cells = [frame_cells(Sf, prof) for Sf in frames]
    # log ratio of cell c in frame t = a_c (the cell's own bias) + b_t (the frame's strength): median polish, cells by
    # their median, frames by their weighted median, in turns (a cell's median over its frames alone would mix the two
    # states of the analog chain when the cell is in more frames of one of them - E113 test 11)
    n = len(frames)
    cnt = {}
    for d in cells:
        for k in d:
            cnt[k] = cnt.get(k, 0) + 1
    keys = sorted(k for k, c in cnt.items() if c >= max(3, n // 5))
    kid = {k: i for i, k in enumerate(keys)}
    T, C, V, Wt = [], [], [], []
    for t, d in enumerate(cells):
        for k, (r, w) in d.items():
            if k in kid and r > 0.2:
                T.append(t)
                C.append(kid[k])
                V.append(np.log(r))
                Wt.append(w)
    g = np.full(n, np.nan)
    ncell = np.zeros(n, int)
    if not V:
        return g, ncell, 0
    T, C, V, Wt = np.array(T), np.array(C), np.array(V), np.array(Wt)
    byc = [np.where(C == c)[0] for c in range(len(keys))]
    byt = [np.where(T == t)[0] for t in range(n)]
    a = np.zeros(len(keys))
    b = np.zeros(n)
    for _ in range(8):
        res = V - b[T]
        a = np.array([np.median(res[ix]) if len(ix) else 0.0 for ix in byc])
        res = V - a[C]
        b = np.array([wmedian(res[ix], Wt[ix]) if len(ix) >= 3 else np.nan for ix in byt])
        b = np.where(np.isfinite(b), b, 0.0)
    for t in range(n):
        if len(byt[t]) >= 3:
            g[t] = np.exp(b[t])
            ncell[t] = len(byt[t])
    return g, ncell, len(keys)


def fill_nan(g):
    ok = np.isfinite(g)
    if not ok.any():
        return np.ones_like(g)
    i = np.arange(len(g))
    return np.interp(i, i[ok], g[ok])


def smooth_with_steps(g):
    """(smoothed g, [(index where the new level starts, step)]): steps first, then a moving mean inside each part"""
    n = len(g)
    if n < 14:
        return np.full(n, np.median(g)), []
    med = np.array([np.median(g[max(0, i - 2):i + 3]) for i in range(n)])
    noise = 1.4826 * np.median(np.abs(g - med)) + 1e-6
    thr = max(STEP_MIN, 6 * noise)
    d = np.zeros(n)
    for i in range(6, n - 5):
        d[i] = np.median(g[i:i + 6]) - np.median(g[i - 6:i])
    steps = []
    i = 6
    while i < n - 5:
        if abs(d[i]) > thr:
            j = i
            while j + 1 < n - 5 and abs(d[j + 1]) > thr and np.sign(d[j + 1]) == np.sign(d[i]):
                j += 1
            k = i + int(np.argmax(np.abs(d[i:j + 1])))
            # the exact frame: where the frame values cross the middle between the two levels
            lo_lvl, hi_lvl = np.median(g[max(0, k - 6):k]), np.median(g[k:k + 6])
            mid = (lo_lvl + hi_lvl) / 2
            best = k
            for t in range(max(1, k - 5), min(n, k + 6)):
                if (g[t - 1] - mid) * (g[t] - mid) <= 0 and np.sign(g[t] - g[t - 1]) == np.sign(hi_lvl - lo_lvl):
                    best = t
                    break
            steps.append((best, hi_lvl - lo_lvl))
            i = j + 6
        else:
            i += 1
    out = np.empty(n)
    bounds = [0] + [s for s, _ in steps] + [n]
    for a, b in zip(bounds[:-1], bounds[1:]):
        if b <= a:
            continue
        cs = np.concatenate([[0.0], np.cumsum(g[a:b])])
        for t in range(a, b):
            lo, hi = max(a, t - HALF), min(b, t + HALF + 1)
            out[t] = (cs[hi - a] - cs[lo - a]) / (hi - lo)
    return out, steps


def column_strength(prof_path, ref_path):
    if not ref_path:
        return 1.0, 0, "no reference"
    A = np.load(prof_path, allow_pickle=True)
    B = np.load(ref_path, allow_pickle=True)
    prs = kmodel.pairs_of(A["S"], B["S"])
    if len(prs) < 20:
        return 1.0, len(prs), "fewer than 20 cells compare: 1.0"
    g, n = kmodel.one_number(prs)
    g = float(np.clip(g, 0.3, 2.0))
    return g, n, "the clip's profile against the reference's, %d cells" % n


def main(argv):
    if len(argv) < 3:
        print(__doc__)
        return 2
    mpath, ppath, out = argv[0], argv[1], argv[2]
    ref = argv[argv.index("--ref") + 1] if "--ref" in argv else None
    report = argv[argv.index("--report") + 1] if "--report" in argv else None
    m = read_measure(mpath)
    prof = dict(np.load(ppath, allow_pickle=True))
    prof["sat_level"] = float(prof["sat_level"])
    if m["corrected"]:
        raise SystemExit("%s: measured on a corrected clip" % mpath)
    g_raw, ncell, ntyp = raw_strength(m["S"], prof)
    ok = np.isfinite(g_raw)
    g_f = fill_nan(g_raw)
    g_s, steps = smooth_with_steps(g_f)
    mean = g_s.mean()
    g_n = np.clip(g_s / mean, 0.5, 1.5)
    s, ns, why = column_strength(ppath, ref)
    q = np.rint(g_n * 1024).astype(int)
    lines = ["# colgain: %s, profile %s, reference %s" % (os.path.basename(mpath), os.path.basename(ppath),
                                                         os.path.basename(ref) if ref else "none"),
             "s %d" % int(round(s * 1024))]
    lines += ["%d %d" % (num, qq) for num, qq in zip(m["nums"], q)]
    open(out, "w", encoding="utf-8").write("\n".join(lines) + "\n")
    rep = ["colgain %s: %d frames (numbers %d..%d), cells with a typical value %d; frames with a measured strength %d "
           "(cells per frame: median %d)" % (os.path.basename(mpath), len(m["nums"]), m["nums"].min(), m["nums"].max(),
                                             ntyp, ok.sum(), np.median(ncell[ok]) if ok.any() else 0),
           "strength of the frames against the clip's profile: raw %.3f .. %.3f, after smoothing %.3f .. %.3f "
           "(1.0 = the clip's mean); noise of a frame %.3f" % (np.nanmin(g_raw) / mean if ok.any() else 1,
                                                              np.nanmax(g_raw) / mean if ok.any() else 1,
                                                              g_n.min(), g_n.max(), np.nanstd(g_raw - g_s) / mean),
           "steps (the analog chain switching state, E112): %s" % (
               ", ".join("frame %d %+.3f" % (m["nums"][i], d / mean) for i, d in steps) or "none"),
           "column strength s = %.3f (%s)" % (s, why)]
    if report:
        rep.append("frame | raw | smoothed")
        rep += ["%5d | %s | %.4f" % (num, ("%.4f" % (r / mean)) if np.isfinite(r) else "  -   ", v)
                for num, r, v in zip(m["nums"], g_raw, g_n)]
        open(report, "w", encoding="utf-8").write("\n".join(rep) + "\n")
    print("\n".join(rep[:4]))
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
