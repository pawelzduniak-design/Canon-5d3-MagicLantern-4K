"""kmodel (E112) - what changes in the stripes from one clip (or part of a clip) to another, as models of growing freedom.

Both sides are sums S of colfix's cells (kcells.py --save-a / a colfix profile .npz): level bin x 12 segments of the width
x 8 column phases. For every cell both sides have, B's pattern is taken at the mean level of A's cell (linear between B's
level bins of the same segment). Then A's patterns are explained by B's:
  as is          no number
  x one number   one strength for the whole clip
  per parity     2 numbers (even / odd columns: the two groups of 4 readout channels)
  per phase      8 numbers (one per readout channel)
  per segment    12 numbers (place across the width)
  per level      one number per level bin
and for each: what is left of A's pattern, as energy (root of the sum of squares, all cells) and as the median peak to peak
of the cells. The numbers of the freer models show WHERE the change sits (channels, place, level).

usage: kmodel.py <A.npz> <B.npz> [--min-n 3000] [--numbers]
       kmodel.py drift <first.npz> <later.npz> [<later.npz> ...]      one strength of each later part against the first,
                                                                      whole range and levels < 1000 / 1000-2400 / > 2400
"""
import os
import sys

import numpy as np

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import colfix as cf  # noqa: E402

NX = 12


def load(path):
    z = np.load(path, allow_pickle=True)
    name = "%s (ISO %d, %d frames)" % (str(z["clip"]), int(z["iso"]), int(z["frames"]))
    return z["S"], name


def pairs_of(SA, SB, min_n=3000.0):
    """[(level bin, segment, level, A's pattern[8], B's pattern[8] at that level)]"""
    refs = []
    for s in range(NX):
        lv, pt = [], []
        for j in range(SB.shape[1]):
            b = SB[:, j, s, :]
            if b[:, 0].min() >= min_n:
                lv.append(b[:, 1].sum() / b[:, 0].sum())
                pt.append(cf.phase_curve(b))
        refs.append((np.array(lv), np.array(pt)))
    out = []
    for j in range(SA.shape[1]):
        for s in range(NX):
            a = SA[:, j, s, :]
            if a[:, 0].min() < min_n:
                continue
            level = a[:, 1].sum() / a[:, 0].sum()
            lv, pt = refs[s]
            if len(lv) < 2 or level < lv[0] * 0.97 or level > lv[-1] * 1.03:
                continue
            k = int(np.clip(np.searchsorted(lv, level), 1, len(lv) - 1))
            w = (level - lv[k - 1]) / (lv[k] - lv[k - 1])
            pb = pt[k - 1] * (1 - w) + pt[k] * w
            pa = cf.phase_curve(a)
            if pa.max() - pa.min() < 0.3 and pb.max() - pb.min() < 0.3:
                continue
            out.append((j, s, level, pa, pb))
    return out


def lsq(pa, pb):
    den = (pb * pb).sum()
    return (pa * pb).sum() / den if den > 0 else 1.0


def left_of(prs, model):
    """model(j, s, pb) -> the prediction; returns (energy share left, median p-p left / median p-p had)"""
    e_left = e_had = 0.0
    pl, ph = [], []
    for j, s, level, pa, pb in prs:
        d = pa - model(j, s, pb)
        e_left += (d * d).sum()
        e_had += (pa * pa).sum()
        pl.append(d.max() - d.min())
        ph.append(pa.max() - pa.min())
    return np.sqrt(e_left / max(e_had, 1e-12)), np.median(pl) / max(np.median(ph), 1e-12)


def one_number(prs, pick=lambda j, s, level: True):
    A = np.concatenate([pa for j, s, level, pa, pb in prs if pick(j, s, level)] or [np.zeros(1)])
    B = np.concatenate([pb for j, s, level, pa, pb in prs if pick(j, s, level)] or [np.zeros(1)])
    return lsq(A, B), sum(1 for j, s, level, pa, pb in prs if pick(j, s, level))


def models(prs, numbers=False):
    g, _ = one_number(prs)
    par = np.array([lsq(np.concatenate([pa[p::2] for _, _, _, pa, pb in prs]), np.concatenate([pb[p::2] for _, _, _, pa, pb in prs]))
                    for p in (0, 1)])
    ph = np.array([lsq(np.array([pa[k] for _, _, _, pa, pb in prs]), np.array([pb[k] for _, _, _, pa, pb in prs]))
                   for k in range(8)])
    seg = {}
    for s in sorted({s for _, s, _, _, _ in prs}):
        seg[s] = one_number(prs, lambda j, ss, level: ss == s)[0]
    lev = {}
    for j in sorted({j for j, _, _, _, _ in prs}):
        lev[j] = one_number(prs, lambda jj, s, level: jj == j)[0]
    par8 = np.array([par[k % 2] for k in range(8)])
    rows = [
        ("as is", 0, lambda j, s, pb: pb),
        ("x one number", 1, lambda j, s, pb: g * pb),
        ("per parity", 2, lambda j, s, pb: par8 * pb),
        ("per phase", 8, lambda j, s, pb: ph * pb),
        ("per segment", len(seg), lambda j, s, pb: seg[s] * pb),
        ("per level", len(lev), lambda j, s, pb: lev[j] * pb),
    ]
    print("model          numbers | left: energy share, median p-p share")
    for name, n, m in rows:
        e, p = left_of(prs, m)
        print("   %-14s %3d  | %.3f, %.3f" % (name, n, e, p))
    print("one number: %.3f; parity (even, odd columns): %.3f %.3f" % (g, par[0], par[1]))
    if numbers:
        print("per phase 0..7: " + " ".join("%.3f" % v for v in ph))
        print("per segment (left to right): " + " ".join("%d:%.3f" % (s, seg[s]) for s in seg))
        lv = {}
        for j, s, level, pa, pb in prs:
            lv.setdefault(j, []).append(level)
        print("per level: " + " ".join("%.0f:%.3f" % (np.mean(lv[j]), lev[j]) for j in lev))
    return g


def main(argv):
    if len(argv) < 2:
        print(__doc__)
        return 2
    min_n = float(argv[argv.index("--min-n") + 1]) if "--min-n" in argv else 3000.0
    if argv[0] == "drift":
        files = [a for a in argv[1:] if a.endswith(".npz")]
        S0, n0 = load(files[0])
        print("first part: %s" % n0)
        print("later part | cells | strength against the first: all levels | < 1000 | 1000-2400 | > 2400 | left after it (energy)")
        for f in files[1:]:
            S1, n1 = load(f)
            prs = pairs_of(S1, S0, min_n)
            g, n = one_number(prs)
            parts = []
            for lo, hi in ((0, 1000), (1000, 2400), (2400, 99999)):
                gg, nn = one_number(prs, lambda j, s, level: lo <= level < hi)
                parts.append("%.3f (%d)" % (gg, nn) if nn else "  -  ")
            e, _ = left_of(prs, lambda j, s, pb: g * pb)
            print("%s | %3d | %.3f | %s | %.3f" % (n1, n, g, " | ".join(parts), e))
        return 0
    SA, na = load(argv[0])
    SB, nb = load(argv[1])
    prs = pairs_of(SA, SB, min_n)
    print("A = %s\nB = %s\ncells both have: %d" % (na, nb, len(prs)))
    if prs:
        models(prs, "--numbers" in argv)
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
