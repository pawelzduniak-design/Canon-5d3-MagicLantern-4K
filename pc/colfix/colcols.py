"""colcols (E113) - the column-by-column part of the stripes that colfix's model (8 column phases x 12 segments of the width
x level) leaves: a fixed pattern of single columns, about 0.2 pct of the level (E112).

Measuring it needs a scene that is smooth across the width at every level - a defocused gradient (the calibration clip K):
every pixel's rest against a WIDE baseline of its colour in its row (129 samples = 258 columns, symmetric, shorter at the
frame's edges), summed per column and level bin (the baseline's level). The wide baseline keeps periods up to about 120
columns nearly whole (the 32-column window of colfix keeps 76 pct of period 40, 41 pct of 60, 11 pct of 120). What is
left of the scene's slow shape (the baseline's curvature) is taken off afterwards: per level bin and colour the column
means minus their own wide box.

  colcols.py sums <sample.MLV> <out.npz> [--cfx <table.cfx>] [--frames all|even|odd] [--win wide|32]
      per column and level bin: samples, sum of the level, sum of the rest (the frames first corrected with the colfix
      table when given - the column part is what that table leaves)
  colcols.py eval <reference sums.npz> <test sums.npz> [<test2 sums.npz> ...]
      the reference's column table as models (per column: gain only, gain + offset, the table itself by level), each test
      explained by the reference x one strength: what is left per level bin against the test's own pattern and its noise
  colcols.py eval2 <reference sums.npz> <test sums.npz> ... [--hp32]
      the same, only where the reference has data at that level in that column
  colcols.py ref <gradient sample.MLV> <out base> --cfx <its table.cfx> --profile <its colfix profile.npz>
      THE COLUMN TABLE for row2conv --colfix-cols (E113): <base>.ccx (+ <base>.prof.npz, the reference's colfix profile,
      from which colgain.py takes the clip's strength against the reference, and <base>.txt)

What carries over from one clip to another (E113, M07-1956 against M07-2026 / M07-1957): the FINE part of the column
pattern (the 32-column operator: periods below about 32 columns, single columns) - correlation 0.94-0.97, strength like the
8-phase pattern's; the coarse part (periods 32..258 columns) is the same within a clip (1.000) but not between clips (0.56-0.73)
- so the table holds the fine part only. Per column the value at the levels 0, 128, 256, ... above black: linear between
the reference's level bins; below its lowest bin scaled by the level, above its highest bin scaled by the level up to 2x;
zero from saturation on. In 1/32 of a raw unit, int16.
"""
import os
import sys

import numpy as np

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import colfix as cf  # noqa: E402

W, H = cf.W, cf.H
WIDE = 64               # half window, same-colour samples: 129 samples = 258 columns
MIN_COL = 200           # samples a column needs in a level bin


def baseline(p, half_max):
    """symmetric box over the row's samples of one colour, shorter at the edges (unbiased for a straight slope)"""
    n = p.shape[1]
    cs = np.zeros((p.shape[0], n + 1))
    np.cumsum(p, axis=1, out=cs[:, 1:])
    i = np.arange(n)
    half = np.minimum(half_max, np.minimum(i, n - 1 - i))
    lo, hi = i - half, i + half + 1
    return (cs[:, hi] - cs[:, lo]) / (hi - lo)


def col_sums(img, black, edges, S, wide=True):
    nb = len(edges) - 1
    for par in (0, 1):
        p = img[:, par::2].astype(np.float64) - black
        if wide:
            b = baseline(p, WIDE)
        else:                                   # colfix's own window: 16 samples, shifted inside at the edges
            n = p.shape[1]
            cs = np.zeros((p.shape[0], n + 1))
            np.cumsum(p, axis=1, out=cs[:, 1:])
            i = np.arange(n)
            lo = np.clip(i - cf.WIN // 2, 0, n - cf.WIN)
            b = (cs[:, lo + cf.WIN] - cs[:, lo]) / cf.WIN
        d = p - b
        m = (b > edges[0]) & (b < edges[-1]) & (np.abs(d) < 0.05 * b + 8)
        bi = np.clip(np.searchsorted(edges, b) - 1, 0, nb - 1)
        x = par + 2 * np.arange(p.shape[1])
        key = (bi * W + x[None, :])[m]
        S[:, :, 0] += np.bincount(key, minlength=nb * W).reshape(nb, W)
        S[:, :, 1] += np.bincount(key, weights=b[m], minlength=nb * W).reshape(nb, W)
        S[:, :, 2] += np.bincount(key, weights=d[m], minlength=nb * W).reshape(nb, W)


def table_of(S, detrend=True):
    """(r[nb][W] mean rest, L[nb][W] mean level, ok[nb][W]); per level bin and colour the slow part taken off"""
    n = S[:, :, 0]
    ok = n >= MIN_COL
    r = np.where(ok, S[:, :, 2] / np.maximum(n, 1), 0.0)
    L = np.where(ok, S[:, :, 1] / np.maximum(n, 1), 0.0)
    if detrend:
        for j in range(r.shape[0]):
            for par in (0, 1):
                v, o = r[j, par::2], ok[j, par::2].astype(np.float64)
                if o.sum() < 50:
                    continue
                num = baseline((v * o)[None, :], WIDE)[0]
                den = baseline(o[None, :], WIDE)[0]
                slow = np.where(den > 0, num / np.maximum(den, 1e-9), 0.0)
                r[j, par::2] = np.where(o > 0, v - slow, 0.0)
    return r, L, ok


def fit_models(r, L, ok):
    """per column: gain c1 (r = c1 L) and affine (r = c0 + c1 L), weighted by the bins it has"""
    w = ok.astype(np.float64)
    sLL = (w * L * L).sum(0)
    sLr = (w * L * r).sum(0)
    sw = w.sum(0)
    sL = (w * L).sum(0)
    sr = (w * r).sum(0)
    gain = np.where(sLL > 0, sLr / np.maximum(sLL, 1e-9), 0.0)
    det = sw * sLL - sL * sL
    good = (sw >= 2) & (det > 1e-6 * np.maximum(sw * sLL, 1e-9))
    c1 = np.where(good, (sw * sLr - sL * sr) / np.where(good, det, 1.0), gain)
    c0 = np.where(good, (sr - c1 * sL) / np.maximum(sw, 1e-9), 0.0)
    return gain, c0, c1


def predict(model, ref, L):
    """the reference's column part at levels L[nb][W] (per column)"""
    r, Lr, okr, gain, c0, c1 = ref
    if model == "gain":
        return gain[None, :] * L
    if model == "affine":
        return c0[None, :] + c1[None, :] * L
    # "table": the reference's own values by level, linear between its bins; outside them the affine model
    out = c0[None, :] + c1[None, :] * L
    nb = r.shape[0]
    for x in range(W):
        js = np.where(okr[:, x])[0]
        if len(js) >= 2:
            lv, rv = Lr[js, x], r[js, x]
            inside = (L[:, x] >= lv[0]) & (L[:, x] <= lv[-1])
            out[inside, x] = np.interp(L[inside, x], lv, rv)
        elif len(js) == 1:
            near = np.abs(L[:, x] - Lr[js[0], x]) < 0.1 * Lr[js[0], x]
            out[near, x] = r[js[0], x]
    return out


def cmd_sums(argv):
    clip, out = argv[0], argv[1]
    cfx = argv[argv.index("--cfx") + 1] if "--cfx" in argv else None
    which = argv[argv.index("--frames") + 1] if "--frames" in argv else "all"
    wide = (argv[argv.index("--win") + 1] if "--win" in argv else "wide") == "wide"
    info = cf.clip_meta(clip)
    black = info["black"]
    lut = cf.read_cfx(cfx) if cfx else None
    edges = cf.edges_for(3514.0)
    fr = info["frames"]
    fr = fr[0::2] if which == "even" else fr[1::2] if which == "odd" else fr
    S = np.zeros((len(edges) - 1, W, 3))
    for e in fr:
        img = cf.read_frame(clip, e, black, info["cm"])
        if lut is not None:
            img = cf.apply_lut(img, lut)
        col_sums(img, black, edges, S, wide)
    np.savez(out, S=S, edges=edges, clip=os.path.basename(clip), frames=len(fr), which=which, iso=info["iso"],
             cfx=str(cfx), wide=wide)
    print("%s: %d frames (%s)%s, %s window: saved %s" % (os.path.basename(clip), len(fr), which,
                                                        ", corrected by " + os.path.basename(cfx) if cfx else "",
                                                        "wide" if wide else "32-column", out))
    return 0


def load_table(path):
    z = np.load(path, allow_pickle=True)
    r, L, ok = table_of(z["S"])
    return z, r, L, ok


def cmd_eval(argv):
    zr, r, L, ok = load_table(argv[0])
    gain, c0, c1 = fit_models(r, L, ok)
    ref = (r, L, ok, gain, c0, c1)
    print("reference: %s (%s frames, %d, ISO %d), columns with a table: %d; bins per column (median) %d" % (
        str(zr["clip"]), str(zr["which"]), int(zr["frames"]), int(zr["iso"]), (ok.sum(0) > 0).sum(), np.median(ok.sum(0))))
    for path in argv[1:]:
        zt, rt, Lt, okt = load_table(path)
        print("test: %s (%s frames, %d, ISO %d)" % (str(zt["clip"]), str(zt["which"]), int(zt["frames"]), int(zt["iso"])))
        preds = {m: predict(m, ref, Lt) for m in ("gain", "affine", "table")}
        both = okt & ((ok.sum(0) > 0)[None, :])
        for m in ("gain", "affine", "table"):
            p = preds[m]
            s = (rt[both] * p[both]).sum() / max((p[both] ** 2).sum(), 1e-9)
            preds[m] = (p, s)
        print("   level | columns | test's pattern (spread) | left after reference x s: gain / affine / table | strength s (table)")
        for j in range(rt.shape[0]):
            m = both[j]
            if m.sum() < 300:
                continue
            row = []
            for name in ("gain", "affine", "table"):
                p, s = preds[name]
                row.append("%.2f" % (rt[j][m] - s * p[j][m]).std())
            print("   %5.0f | %4d | %5.2f | %s | %.3f" % (Lt[j][m].mean(), m.sum(), rt[j][m].std(), " / ".join(row),
                                                       preds["table"][1]))
        for name in ("gain", "affine", "table"):
            p, s = preds[name]
            print("   %-6s: strength %.3f, left %.2f of %.2f (all bins together)" % (
                name, s, (rt[both] - s * p[both]).std(), rt[both].std()))
    return 0


def ref_inside(ref, L):
    """the reference's table value at L[nb][W] where the column has data around that level (within its measured range,
    3 pct out at most), else NaN"""
    r, Lr, okr = ref[0], ref[1], ref[2]
    out = np.full(L.shape, np.nan)
    for x in range(W):
        js = np.where(okr[:, x])[0]
        if len(js) < 2:
            continue
        lv, rv = Lr[js, x], r[js, x]
        inside = (L[:, x] >= lv[0] * 0.97) & (L[:, x] <= lv[-1] * 1.03)
        out[inside, x] = np.interp(L[inside, x], lv, rv)
    return out


def hp32(p, ok):
    """the 32-column operator of colfix / colcols --win 32 on a table row: value minus the mean of the 16 samples of its
    colour around it (shifted inside at the frame's edges); samples without a value are left out of the mean"""
    out = np.full(p.shape, np.nan)
    for par in (0, 1):
        v = p[par::2]
        o = ok[par::2] & np.isfinite(v)
        vv = np.where(o, v, 0.0)
        n = len(v)
        cs = np.concatenate([[0.0], np.cumsum(vv)])
        cn = np.concatenate([[0.0], np.cumsum(o.astype(np.float64))])
        i = np.arange(n)
        lo = np.clip(i - cf.WIN // 2, 0, n - cf.WIN)
        cnt = cn[lo + cf.WIN] - cn[lo]
        mean = np.where(cnt >= 12, (cs[lo + cf.WIN] - cs[lo]) / np.maximum(cnt, 1), np.nan)
        out[par::2] = np.where(o, v - mean, np.nan)
    return out


def cmd_eval2(argv):
    """the test explained by the reference only where the reference has data at that level in that column; with
    --hp32 the reference's table goes through the 32-column operator first (for a test measured with --win 32)"""
    zr, r, L, ok = load_table(argv[0])
    ref = (r, L, ok)
    use_hp = "--hp32" in argv
    for path in [a for a in argv[1:] if a.endswith(".npz")]:
        zt = np.load(path, allow_pickle=True)
        rt, Lt, okt = table_of(zt["S"], detrend=not bool(zt["wide"]) is False and True)
        if not bool(zt["wide"]):
            n = zt["S"][:, :, 0]
            okt = n >= MIN_COL
            rt = np.where(okt, zt["S"][:, :, 2] / np.maximum(n, 1), 0.0)
            Lt = np.where(okt, zt["S"][:, :, 1] / np.maximum(n, 1), 0.0)
        p = ref_inside(ref, Lt)
        if use_hp:
            p = np.array([hp32(p[j], okt[j]) for j in range(p.shape[0])])
        both = okt & np.isfinite(p)
        s = (rt[both] * p[both]).sum() / max((p[both] ** 2).sum(), 1e-9)
        print("test: %s (%s frames, %d, ISO %d, %s window)%s: cells inside the reference's range %d; strength %.3f" % (
            str(zt["clip"]), str(zt["which"]), int(zt["frames"]), int(zt["iso"]), "wide" if bool(zt["wide"]) else "32-column",
            ", reference through the 32-column operator" if use_hp else "", both.sum(), s))
        print("   level | columns | test (spread) | left after reference x s | x best s of the bin (s) | correlation")
        for j in range(rt.shape[0]):
            m = both[j]
            if m.sum() < 300:
                continue
            a, b = rt[j][m], p[j][m]
            sj = (a * b).sum() / max((b * b).sum(), 1e-9)
            c = np.corrcoef(a, b)[0, 1]
            print("   %5.0f | %4d | %5.2f | %5.2f | %5.2f (%.3f) | %.3f" % (Lt[j][m].mean(), m.sum(), a.std(), (a - s * b).std(),
                                                                    (a - sj * b).std(), sj, c))
        a, b = rt[both], p[both]
        print("   all: left %.2f of %.2f with one strength" % ((a - s * b).std(), a.std()))
    return 0


# ---------------------------------------------------------------- the column table (.ccx) and its use (E113)

STEP = 128              # CCX_STEP of row2conv.c
CCX_VERSION = 1


def knots_of(r, L, ok, sat_level):
    """per column the table's value at the levels 0, STEP, 2 STEP, ... (raw units above black, float); NaN for a column
    without data"""
    nk = int(sat_level) // STEP + 2
    lev = np.arange(nk, dtype=np.float64) * STEP
    out = np.full((W, nk), np.nan)
    for x in range(W):
        js = np.where(ok[:, x])[0]
        if len(js) < 2:
            continue
        lv, rv = L[js, x], r[js, x]
        o = np.argsort(lv)
        lv, rv = lv[o], rv[o]
        v = np.interp(lev, lv, rv)
        low = lev < lv[0]
        v[low] = rv[0] * lev[low] / lv[0]
        high = lev > lv[-1]
        v[high] = rv[-1] * np.minimum(lev[high] / lv[-1], 2.0)
        v[lev >= sat_level] = 0.0
        out[x] = v
    return out


def fine_part(knots, nx=12):
    """the 32-column operator across the columns at every knot level (columns without data: left out, zero), then the
    8-periodic part taken off - per segment of the width and column phase its mean: that part is the clip's own table's
    (colfix, 8 phases x 12 segments), and a reference's leftover of it would add to the clip's (E113: -1.75 pct of the
    8-phase pattern in M06-1826 before this)"""
    out = np.zeros_like(knots)
    ok = np.isfinite(knots[:, 0])
    x = np.arange(W)
    sg = np.minimum(x * nx // W, nx - 1)
    for k in range(knots.shape[1]):
        h = hp32(np.where(ok, knots[:, k], np.nan), ok)
        h = np.where(np.isfinite(h), h, 0.0)
        for s in range(nx):
            for ph in range(8):
                m = (sg == s) & (x % 8 == ph) & ok
                if m.any():
                    h[(sg == s) & (x % 8 == ph)] -= h[m].mean()
        out[:, k] = np.where(ok, h, 0.0)
    return out


def write_ccx(path, v16, black, sat_raw, iso, name):
    import struct
    nk = v16.shape[1]
    hdr = struct.pack("<4sIIIIiiI", b"CCX1", CCX_VERSION, W, STEP, nk, int(black), int(sat_raw), int(iso))
    hdr += name.encode("ascii", "replace")[:95].ljust(96, b"\0")
    with open(path, "wb") as f:
        f.write(hdr)
        f.write(v16.astype("<i2").tobytes())


def read_ccx(path):
    import struct
    d = open(path, "rb").read()
    magic, ver, width, step, nk, black, sat_raw, iso = struct.unpack("<4sIIIIiiI", d[:32])
    if magic != b"CCX1" or ver != CCX_VERSION or width != W or step != STEP:
        raise SystemExit("%s: not a column table of version %d for %d columns, step %d" % (path, CCX_VERSION, W, STEP))
    v = np.frombuffer(d, "<i2", W * nk, 128).reshape(W, nk).astype(np.int64)
    return {"v": v, "nk": nk, "black": black, "sat_raw": sat_raw, "iso": iso,
            "name": d[32:128].split(b"\0")[0].decode("ascii")}


def apply2(img, lut, cols=None, s_q10=1024, g_q10=1024):
    """row2conv.c cfx_apply2 in numpy, integer for integer: the clip's table (as colfix.apply_lut), plus the column table
    at the same level x s / 1024, all x g / 1024"""
    out = np.empty_like(img)
    hw = cf.WIN // 2
    w0 = lut["w0"].astype(np.int64)
    black, sat_raw = int(lut["black"]), int(lut["sat_raw"])
    for par in (0, 1):
        q = img[:, par::2].astype(np.int64)
        n = q.shape[1]
        cs = np.zeros((q.shape[0], n + 1), np.int64)
        np.cumsum(q, axis=1, out=cs[:, 1:])
        i = np.arange(n)
        lo = np.clip(i - hw, 0, n - cf.WIN)
        s = cs[:, lo + cf.WIN] - cs[:, lo]
        smooth = (100 * np.abs(cf.WIN * q - s) <= 5 * (s - cf.WIN * black) + 100 * 8 * cf.WIN) & (q < sat_raw)
        x = par + 2 * i
        k, s0, s1, w = lut["k"][x][None, :], lut["s0"][x][None, :], lut["s1"][x][None, :], w0[x][None, :]
        ia = np.minimum(q, cf.LUT_LEN - 1)
        ib = np.minimum((s + cf.WIN // 2) // cf.WIN, cf.LUT_LEN - 1)
        ea = w * lut["LA"][k, s0, ia].astype(np.int64) + (256 - w) * lut["LA"][k, s1, ia].astype(np.int64)
        eb = w * lut["LB"][k, s0, ib].astype(np.int64) + (256 - w) * lut["LB"][k, s1, ib].astype(np.int64)
        e = np.where(smooth, eb, ea)
        if cols is not None:
            idx = np.where(smooth, ib, ia)
            nk = cols["nk"]
            Lv = np.maximum(idx - black, 0)
            kk = Lv // STEP
            f = Lv % STEP
            v = cols["v"]
            xx = np.broadcast_to(x[None, :], kk.shape)
            k0 = np.minimum(kk, nk - 1)
            k1 = np.minimum(kk + 1, nk - 1)
            ec = np.where(kk >= nk - 1, v[xx, nk - 1] * STEP, v[xx, k0] * (STEP - f) + v[xx, k1] * f)
            use = (q < sat_raw) & (idx < sat_raw)
            e = e + np.where(use, (ec * int(s_q10) + 512) >> 10, 0)
        e = (e * int(g_q10) + 512) >> 10
        corr = (e + 2048) >> 12
        out[:, par::2] = np.clip(q - corr, 0, cf.LUT_LEN - 1)
    return out


def cmd_ref(argv):
    clip, base = argv[0], argv[1]
    cfx = argv[argv.index("--cfx") + 1]
    prof = argv[argv.index("--profile") + 1]
    info = cf.clip_meta(clip)
    black = info["black"]
    lut = cf.read_cfx(cfx)
    sat_level = lut["sat_raw"] - lut["black"]
    edges = cf.edges_for(float(sat_level))
    if "--sums" in argv:                                    # the sums of an earlier run (<base>.sums.npz)
        S = np.load(argv[argv.index("--sums") + 1], allow_pickle=True)["S"]
    else:
        S = np.zeros((len(edges) - 1, W, 3))
        for n, e in enumerate(info["frames"]):
            img = cf.apply_lut(cf.read_frame(clip, e, black, info["cm"]), lut)
            col_sums(img, black, edges, S, True)
            if (n + 1) % 20 == 0:
                print("%d of %d frames" % (n + 1, len(info["frames"])), flush=True)
    r, L, ok = table_of(S)
    kn = knots_of(r, L, ok, sat_level)
    fine = fine_part(kn)
    v16 = np.clip(np.rint(fine * 32), -32767, 32767).astype(np.int16)
    name = "%s %d frames fine part" % (os.path.basename(clip)[:40], len(info["frames"]))
    write_ccx(base + ".ccx", v16, lut["black"], lut["sat_raw"], info["iso"], name)
    import shutil
    shutil.copyfile(prof, base + ".prof.npz")
    np.savez(base + ".sums.npz", S=S, edges=edges, clip=os.path.basename(clip), frames=len(info["frames"]), which="all",
             iso=info["iso"], cfx=str(cfx), wide=True)
    cov = ok.sum(0)
    lines = ["column table %s.ccx: %s" % (base, name),
             "reference clip %s, ISO %d, %d frames, corrected by %s; black %d, saturation %d" % (
                 os.path.basename(clip), info["iso"], len(info["frames"]), os.path.basename(cfx), lut["black"], lut["sat_raw"]),
             "columns with a table: %d of %d; level bins per column: median %d, fewest %d" % (
                 (cov >= 2).sum(), W, np.median(cov), cov.min()),
             "measured level range per column (median): %.0f .. %.0f above black (saturation level %d)" % (
                 np.median([L[ok[:, x], x].min() for x in range(W) if ok[:, x].any()]),
                 np.median([L[ok[:, x], x].max() for x in range(W) if ok[:, x].any()]), sat_level),
             "fine part, spread over the columns by level (raw units):"]
    for k in range(0, fine.shape[1], 4):
        lines.append("   level %5d: %.2f (largest %.1f)" % (k * STEP, fine[:, k].std(), np.abs(fine[:, k]).max()))
    open(base + ".txt", "w", encoding="utf-8").write("\n".join(lines) + "\n")
    print("\n".join(lines))
    return 0


def main(argv):
    if len(argv) >= 3 and argv[0] == "ref":
        return cmd_ref(argv[1:])
    if len(argv) >= 2 and argv[0] == "eval2":
        return cmd_eval2(argv[1:])
    if len(argv) < 3:
        print(__doc__)
        return 2
    if argv[0] == "sums":
        return cmd_sums(argv[1:])
    if argv[0] == "eval":
        return cmd_eval(argv[1:])
    print(__doc__)
    return 2


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
