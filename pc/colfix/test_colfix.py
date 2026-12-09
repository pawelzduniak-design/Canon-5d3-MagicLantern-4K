"""PC tests of the stripe correction (handover/BUILD_ORDER_paski.md P4; colfix.py + row2conv.exe --colfix).

  1 synthetic clip with known curves (the E103 profile) + noise + clipping: the fit gives the curves back, the correction
    leaves little of the pattern on frames the fit did not see; flat frames (no pattern) stay as they are; a clipped
    field stays even
  2 a scene with a pattern of 8 columns of its own (+-8 %): those cells go over the 4 % limit, are not used, the
    scene's pattern stays in the frame, no correction anywhere above 4 % of the level; the same pattern over the whole
    frame: the profile is refused
  3 row2conv.exe --apply-raw gives the same bytes as colfix.apply_lut (synthetic frame with edges, dark, clipped areas;
    and a real frame when --old is there)
  4 without --colfix row2conv writes what the converter of E100 wrote (24 frames of M06-1949, header and frames)
  5 ordinary frames (no raw rows) are decoded, corrected and encoded anew: every pixel as colfix.apply_lut gives it
  6 the INFO block "colfix": row2conv and colfix.py fit refuse a clip corrected already
  7 the real clip's check (the profile convert_clip.py wrote): what is left after the correction on frames the fit did not
    use, against E103's numbers + 30 %
  8 a reference profile fills what a dark clip has no data for (merge_ref; for the calibration clip, part K)
  9 E113: row2conv.exe --apply-raw with a column table (.ccx) and a strength gives the bytes of colcols.apply2; without
    them apply2 = apply_lut; the column table is written and read back
 10 E113: row2conv --measure gives the sums of colfix.accumulate exactly (frames as recorded) and the column sums of
    colcols.col_sums (frames corrected by the table)
 11 E113: colgain: steps of the strength found (also a short one), the drift followed, no step from the noise of a moving
    scene; the frame's strength from cells with their own bias and a changing set of cells
 12 E113: the column table recovers the fine part of a column pattern injected into gradient frames
 13 (2026-12-08) the fit's sums in C: row2conv --measure-corrected = colfix.accumulate(colfix.apply_lut(frame)) exactly;
    colfix.py fit --sums c (default) writes the table and the profile of --sums py (only the report's text differs)

usage: test_colfix.py [--clip-dir <dir with M06-1949.MLV / .M00>] [--old <M06-1949_4K.MLV of E100>]
                      [--profile <M06-1949_4K.colfix.npz>] [--tmp <dir>]
cases 3 (real frame), 4, 5, 6, 7 are skipped (said) when their files are not there. exit 0: ALL TESTS OK
"""
import os
import subprocess
import sys
import tempfile

import numpy as np

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import colfix as cf  # noqa: E402

ROOT = os.path.dirname(os.path.dirname(HERE))
EXE = os.path.join(ROOT, "pc", "row2conv", "row2conv.exe")
TRUE_PROFILE = os.path.join(HERE, "testdata", "profile_M06-1949_even_frames.npz")
DEFAULTS = {
    "clip-dir": os.path.join(ROOT, "docs", "patches", "2026-12-06-uhd32-v26-1", "camera_2026-12-06", "clips"),
    "old": "~/uhd_work/M06-1949/M06-1949_4K.MLV",
    "profile": "~/uhd_work/M06-1949_v2/M06-1949_4K.colfix.npz",
    "tmp": None,
}
BLACK, SAT_RAW = 2047, 5561
SAT = SAT_RAW - BLACK
NX = 12
W, H = cf.W, cf.H

results = []


def check(name, ok, detail=""):
    results.append((name, ok))
    print("  %s %s%s" % ("ok  " if ok else "FAIL", name, (": " + detail) if detail else ""), flush=True)


def skip(name, why):
    print("  skip %s: %s" % (name, why), flush=True)


# ---------------------------------------------------------------- synthetic frames

def true_tables(prof):
    """per (phase, segment): the injected pattern at every whole level 0..4095 (zero from saturation on)"""
    e2, cen = prof["e2"], prof["centres"]
    lev = np.arange(4096.0)
    T = np.zeros((8, NX, 4096))
    for k in range(8):
        for s in range(NX):
            e = np.interp(lev, cen, e2[k, :, s])
            low = lev < cen[0]
            e[low] = e2[k, 0, s] * lev[low] / cen[0]
            e[lev >= SAT] = 0
            T[k, s] = e
    return T


def blend():
    x = np.arange(W)
    seg = W / NX
    pos = np.clip((x - 0.5 * seg) / seg, 0, NX - 1)
    s0 = np.clip(np.floor(pos).astype(int), 0, NX - 2)
    w1 = pos - s0
    return x % 8, s0, s0 + 1, 1 - w1, w1


def frame(T, seed, grating=None, noise=True, top=None):
    """a vertical gradient from below black to above saturation (every level in every column; to `top` when given), the
    pattern of T on the true level, noise of a sensor, clipped at SAT_RAW; grating: (amplitude, x0, x1, level0, level1) of
    a pattern of the scene (+a on phases 0-3, -a on 4-7: zero mean in each column parity)"""
    rng = np.random.default_rng(seed)
    level = (np.arange(H) / (H - 1)) * ((top + 30) if top else (SAT + 260)) - 30
    S = np.broadcast_to(level[:, None], (H, W))
    li = np.clip(np.rint(S), 0, 4095).astype(int)
    k, s0, s1, w0, w1 = blend()
    e = w0[None, :] * T[k[None, :], s0[None, :], li] + w1[None, :] * T[k[None, :], s1[None, :], li]
    if grating:
        a, x0, x1, l0, l1 = grating
        g = np.where(k < 4, 1.0, -1.0)[None, :] * ((np.arange(W) >= x0) & (np.arange(W) < x1))[None, :]
        e = e + a * S * g * ((S >= l0) & (S < l1))
    v = S + e + BLACK
    if noise:
        v = v + rng.normal(0, 1, (H, W)) * np.sqrt(np.maximum(S, 0) / 19.0 + 4.0)
    return np.clip(np.rint(v), 0, SAT_RAW).astype(np.uint16)


def fit_frames(frames):
    edges = cf.edges_for(SAT)
    S = np.zeros((8, len(edges) - 1, NX, 3))
    for f in frames:
        cf.accumulate(f, BLACK, edges, NX, S)
    return S, edges


def cell_truth(T, cv):
    """what a cell should measure: the injected pattern at the cell's level, averaged over the cell's columns"""
    k, s0, s1, w0, w1 = blend()
    seg = W / NX
    x = np.arange(W)
    sg = np.minimum((x / seg).astype(int), NX - 1)
    cen = cv["centres"]
    out = np.zeros_like(cv["e2"])
    for j in range(len(cen)):
        li = int(round(min(max(cen[j], 0), 4095)))
        col = w0 * T[k, s0, li] + w1 * T[k, s1, li]
        for ph in range(8):
            for s in range(NX):
                out[ph, j, s] = col[(k == ph) & (sg == s)].mean()
    return out


# Limits (E105): 0.5 raw units + 30 % below 94 % of saturation (BUILD_ORDER_paski P4). In the top 6 % the pattern falls
# from about 100 units to none within 120 levels and the noise is cut off at saturation: there the fit is measured to be
# 1.2-3.6 units off and 2-3 units are left (0.1 % of the level) - the limits there say that and no more.
LOW, TOP = 0.65, 4.0


def limit(level):
    return LOW if level < 0.94 * SAT else TOP


def case1(tmp):
    print("1 synthetic clip: known curves", flush=True)
    T = true_tables(np.load(TRUE_PROFILE))
    S, edges = fit_frames([frame(T, seed) for seed in range(8)])
    cv = cf.curves(S, edges, SAT)
    truth = cell_truth(T, cv)
    d = np.abs(cv["e2"] - truth)
    okc = cv["cell_ok"]
    over = [(cv["centres"][j], d[:, j, okc[j]].max()) for j in range(d.shape[1]) if okc[j].any()]
    bad = [o for o in over if o[1] > limit(o[0])]
    check("fit gives the curves back (cells with data: %d)" % okc.sum(), not bad,
          "largest difference below 94 %% of saturation %.2f (limit %.2f), above %.2f (limit %.1f)" % (
              max(o[1] for o in over if o[0] < 0.94 * SAT), LOW, max(o[1] for o in over if o[0] >= 0.94 * SAT), TOP))
    lut = cf.build_lut(cv, BLACK, SAT_RAW, NX, "synthetic")
    cf.write_cfx(os.path.join(tmp, "syn.cfx"), lut)
    fresh = [frame(T, 100 + seed) for seed in range(3)]
    Sb, _ = fit_frames(fresh)
    Sa, _ = fit_frames([cf.apply_lut(f, lut) for f in fresh])
    tb, ta = cf.pp_table(Sb), cf.pp_table(Sa)
    rows = [(tb[j][0], tb[j][1], ta[j][1]) for j in range(len(tb)) if tb[j] and ta[j]]
    bad = [r for r in rows if r[2] > limit(r[0])]
    check("correction on frames the fit did not see", not bad, "pattern before up to %.1f; after: below 94 %% of "
          "saturation up to %.2f (limit %.2f), above %s" % (
              max(r[1] for r in rows), max(r[2] for r in rows if r[0] < 0.94 * SAT), LOW,
              ", ".join("%.0f: %.1f -> %.2f" % r for r in rows if r[0] >= 0.94 * SAT)))
    # flat frames: no pattern
    Z = np.zeros_like(T)
    Sz, _ = fit_frames([frame(Z, 200 + seed) for seed in range(8)])
    cz = cf.curves(Sz, edges, SAT)
    lz = cf.build_lut(cz, BLACK, SAT_RAW, NX, "flat")
    f = frame(Z, 300)
    dz = cf.apply_lut(f, lz).astype(int) - f
    check("flat frames stay as they are", np.abs(dz).max() <= 1 and (dz != 0).mean() < 0.02,
          "largest change %d, %.2f %% of the pixels changed" % (np.abs(dz).max(), 100 * (dz != 0).mean()))
    # clipped field
    f = frame(T, 400)
    clipped = f == SAT_RAW
    g = cf.apply_lut(f, lut)
    check("a clipped field stays even (%d pixels)" % clipped.sum(), clipped.sum() > 0 and np.all(g[clipped] == SAT_RAW))
    return lut


def scene_amplitude(g, x0):
    """the painted pattern (+ on phases 0-3, - on 4-7) left in a corrected noise-free frame, in parts of the level"""
    lv = np.arange(H) / (H - 1) * (SAT + 260) - 30
    rows = np.nonzero((lv >= 1300) & (lv < 2200))[0]
    x = np.arange(x0 + 64, W - 64)
    k = x % 8
    sub = g[rows][:, x].astype(float)
    return (sub[:, k < 4].mean() - sub[:, k >= 4].mean()) / 2 / (sub.mean() - BLACK)


def case2():
    print("2 a pattern of the scene", flush=True)
    T = true_tables(np.load(TRUE_PROFILE))
    S0, edges = fit_frames([frame(T, 500 + seed) for seed in range(8)])
    clean = cf.curves(S0, edges, SAT)
    # (a) 8 % on the right half: above the fit's rule for a smooth window (5 % + 8), the fit does not see it
    gr = (0.08, 1920, W, 1000, 2500)
    S, _ = fit_frames([frame(T, 500 + seed, gr) for seed in range(8)])
    cv = cf.curves(S, edges, SAT)
    both = cv["cell_ok"] & clean["cell_ok"]
    d = max(np.abs(cv["e2"][:, j, both[j]] - clean["e2"][:, j, both[j]]).max() for j in range(len(edges) - 1)
            if both[j].any())
    # the cells at the pattern's edge see a little of it through their windows: up to 1 unit (of a pattern of 160)
    check("an 8 % pattern of the scene does not reach the fit", d <= 1.0, "curves differ by %.2f at most" % d)
    amp = scene_amplitude(cf.apply_lut(frame(T, 600, gr, noise=False), cf.build_lut(cv, BLACK, SAT_RAW, NX, "a")), 1920)
    check("... and stays in the frame", 0.077 <= amp <= 0.083, "%.2f %% (painted 8 %%)" % (100 * amp))
    # (b) 4.6 % on the right quarter: inside the 5 % rule, above the 4 % limit
    gr = (0.046, 2880, W, 1000, 2500)
    S, _ = fit_frames([frame(T, 500 + seed, gr) for seed in range(8)])
    cv = cf.curves(S, edges, SAT)
    status, code = cf.judge(cv)
    check("cells of a 4.6 %% pattern of the scene are over the limit and not used (%d)" % cv["cell_rejected"].sum(),
          cv["cell_rejected"].sum() > 0 and code == 0, status)
    lut = cf.build_lut(cv, BLACK, SAT_RAW, NX, "grating")
    lev = np.arange(cf.LUT_LEN) - BLACK
    over = max(np.abs(lut[t][:, :, i]).max() / 16.0 - cf.CAP * max(lev[i], 0) for t in ("LA", "LB")
               for i in range(0, cf.LUT_LEN, 7))
    check("no correction above 4 % of the level", over <= 1 / 16.0 + 1e-9, "largest excess %.3f" % over)
    amp = scene_amplitude(cf.apply_lut(frame(T, 600, gr, noise=False), lut), 2880)
    check("... the scene's pattern stays in the frame", 0.0445 <= amp <= 0.0475, "%.2f %% (painted 4.6 %%)" % (100 * amp))
    # (c) the same over the whole frame
    S, _ = fit_frames([frame(T, 700 + seed, (0.046, 0, W, 300, 3200)) for seed in range(6)])
    status, code = cf.judge(cf.curves(S, edges, SAT))
    check("a 4.6 % pattern of the scene over the whole frame: profile refused", code == 3, status)


def case3(tmp, lut, old):
    print("3 row2conv.exe = colfix.py", flush=True)
    rng = np.random.default_rng(800)
    f = np.empty((H, W), np.uint16)
    for y0 in range(0, H, 120):
        for x0 in range(0, W, 96):
            lv = rng.choice([0, 20, 300, 1500, 2900, 3400, 3480, SAT, SAT + 40, 6000])
            f[y0:y0 + 120, x0:x0 + 96] = np.clip(BLACK + lv + rng.normal(0, 12, (min(120, H - y0), min(96, W - x0))),
                                                 0, 16383).astype(np.uint16)
    cases = [("synthetic frame with edges", f, os.path.join(tmp, "syn.cfx"), lut)]
    if old and os.path.exists(old):
        info = cf.clip_meta(old)
        real = cf.read_frame(old, info["frames"][828], info["black"], info["cm"])
        cases.append(("real frame 828 of M06-1949", real, os.path.join(tmp, "syn.cfx"), lut))
    else:
        skip("real frame", "no %s" % old)
    for name, img, cfx, lt in cases:
        a = os.path.join(tmp, "in.u16")
        img.astype("<u2").tofile(a)
        r = subprocess.run([EXE, "--colfix", cfx, "--apply-raw", a, os.path.join(tmp, "c.u16")], capture_output=True,
                           text=True)
        py = cf.apply_lut(img, lt)
        c = np.fromfile(os.path.join(tmp, "c.u16"), "<u2").reshape(H, W) if r.returncode == 0 else None
        same = c is not None and np.array_equal(c, py)
        check("%s: the same bytes" % name, same, "%d pixels changed, %s" % (
            (py != img).sum(), r.stdout.strip() if same else "row2conv: %s %s" % (r.returncode, r.stderr.strip()[-200:])))


def parts(clip_dir):
    p = [os.path.join(clip_dir, n) for n in ("M06-1949.MLV", "M06-1949.M00")]
    return p if all(os.path.exists(x) for x in p) else None


def case4(tmp, clip_dir, old):
    print("4 without --colfix: the output of E100", flush=True)
    pp = parts(clip_dir)
    if not pp or not os.path.exists(old):
        skip("case 4", "no clip parts in %s or no %s" % (clip_dir, old))
        return
    out = os.path.join(tmp, "r24.MLV")
    r = subprocess.run([EXE, "--fps-23976", "--range", "0:24", out] + pp, capture_output=True, text=True)
    e = subprocess.run([sys.executable, os.path.join(HERE, "mlv_frames_equal.py"), out, old], capture_output=True,
                       text=True)
    check("24 frames and the header as E100 wrote them", r.returncode == 0 and e.returncode == 0,
          e.stdout.strip().split("\n")[-1])


def case5_6(tmp, old, cfx_path):
    print("5 ordinary frames corrected; 6 a corrected clip is not corrected again", flush=True)
    if not os.path.exists(old):
        skip("cases 5, 6", "no %s" % old)
        return
    out = os.path.join(tmp, "ord.MLV")
    r = subprocess.run([EXE, "--colfix", cfx_path, "--range", "826:829", out, old], capture_output=True, text=True)
    if r.returncode:
        check("row2conv on ordinary frames", False, r.stderr.strip()[-300:])
        return
    lut = cf.read_cfx(cfx_path)
    io, ic = cf.clip_meta(old), cf.clip_meta(out)
    same = all(np.array_equal(cf.read_frame(out, ic["frames"][i], ic["black"], ic["cm"]),
                              cf.apply_lut(cf.read_frame(old, io["frames"][826 + i], io["black"], io["cm"]), lut))
               for i in range(3))
    check("3 ordinary frames: every pixel as colfix.apply_lut", same and len(ic["frames"]) == 3,
          r.stdout.strip().split("\n")[-1])
    check("INFO block in the corrected clip", any(s.startswith("colfix 1: ") for s in ic["infos"]), "; ".join(ic["infos"]))
    r = subprocess.run([EXE, "--colfix", cfx_path, "--range", "0:2", os.path.join(tmp, "again.MLV"), out],
                       capture_output=True, text=True)
    check("row2conv refuses a second correction", r.returncode == 1 and "corrected already" in r.stderr, r.stderr.strip())
    r = subprocess.run([sys.executable, os.path.join(HERE, "colfix.py"), "fit", out, os.path.join(tmp, "again")],
                       capture_output=True, text=True)
    check("colfix.py fit refuses a corrected clip", r.returncode == 3 and "corrected already" in r.stdout,
          r.stdout.strip().split("\n")[-2] if r.stdout.strip() else r.stderr[-200:])
    d = bytearray(open(cfx_path, "rb").read())
    d[28:32] = (400).to_bytes(4, "little")
    other = os.path.join(tmp, "iso400.cfx")
    open(other, "wb").write(bytes(d))
    r = subprocess.run([EXE, "--colfix", other, "--range", "0:1", os.path.join(tmp, "iso.MLV"), old], capture_output=True,
                       text=True)
    check("row2conv refuses a table of another ISO", r.returncode == 1 and "was made for" in r.stderr, r.stderr.strip())


def case7(profile):
    print("7 the real clip's check (frames the fit did not use)", flush=True)
    if not os.path.exists(profile):
        skip("case 7", "no %s" % profile)
        return
    p = np.load(profile)
    cen, b, a, masked = p["centres"], p["check_before"], p["check_after"], p["masked"]
    # E103 (BUILD_ORDER_paski 0.6): <= 0.5 to level 1660, 1.0-2.5 at 1900-2400, 3.4-5.0 at 2600-3330, 10-26 at 3390-3475
    limits = [(1700, 0.5), (2450, 2.5), (3360, 5.0), (1e9, 26.0)]
    bad = []
    for j in range(len(cen)):
        if np.isnan(a[j]):
            continue
        lim = 1.3 * next(v for top, v in limits if cen[j] < top)
        if a[j] > lim or (not masked[j] and a[j] >= b[j]):
            bad.append("%.0f: %.2f (limit %.2f, before %.2f)" % (cen[j], a[j], lim, b[j]))
    n = int((~np.isnan(a)).sum())
    check("%d levels within E103 + 30 %%, smaller than before" % n, not bad and n >= 15, "; ".join(bad) or "largest after "
          "%.2f at %.0f; %s" % (np.nanmax(a), cen[int(np.nanargmax(a))], str(p["status"])))


def case8(tmp):
    print("8 a reference profile for what the clip has no data for (BUILD_ORDER_paski P1, for part K)", flush=True)
    T = true_tables(np.load(TRUE_PROFILE))
    S, edges = fit_frames([frame(T, 900 + seed, top=1800) for seed in range(8)])
    own = cf.curves(S, edges, SAT)
    Sr, _ = fit_frames([frame(T, 950 + seed) for seed in range(8)])
    ref = cf.curves(Sr, edges, SAT)
    merged, used = cf.merge_ref(own, ref)
    fresh = [frame(T, 990 + seed) for seed in range(2)]
    res = {}
    for name, cv in (("own", own), ("merged", merged)):
        lut = cf.build_lut(cv, BLACK, SAT_RAW, NX, name)
        Sa, _ = fit_frames([cf.apply_lut(f, lut) for f in fresh])
        res[name] = [r for r in cf.pp_table(Sa) if r]
    hi_own = max(r[1] for r in res["own"] if 2500 <= r[0] < 0.94 * SAT)
    hi_m = max(r[1] for r in res["merged"] if 2500 <= r[0] < 0.94 * SAT)
    bad = [r for r in res["merged"] if r[1] > limit(r[0])]
    check("a dark clip (data to level 1800) + reference: bright levels corrected (%d cells from the reference)" % used,
          not bad and hi_m < 0.5 * hi_own, "left at 2500..%.0f: own profile %.2f, merged %.2f (limit %.2f)" % (
              0.94 * SAT, hi_own, hi_m, LOW))


# ---------------------------------------------------------------- E113: the column part and the strength per frame

def syn_frame(seed):
    """case 3's frame: edges, dark, clipped areas"""
    rng = np.random.default_rng(seed)
    f = np.empty((H, W), np.uint16)
    for y0 in range(0, H, 120):
        for x0 in range(0, W, 96):
            lv = rng.choice([0, 20, 300, 1500, 2900, 3400, 3480, SAT, SAT + 40, 6000])
            f[y0:y0 + 120, x0:x0 + 96] = np.clip(BLACK + lv + rng.normal(0, 12, (min(120, H - y0), min(96, W - x0))),
                                                 0, 16383).astype(np.uint16)
    return f


def case9(tmp, lut):
    print("9 E113: row2conv.exe --apply-raw with a column table and a strength = colcols.apply2", flush=True)
    import colcols as cc
    rng = np.random.default_rng(900)
    f = syn_frame(901)
    nk = SAT // cc.STEP + 2
    v = rng.integers(-320, 321, (W, nk)).astype(np.int16)
    ccx = os.path.join(tmp, "syn.ccx")
    cc.write_ccx(ccx, v, BLACK, SAT_RAW, 100, "synthetic columns")
    cols = cc.read_ccx(ccx)
    check("column table: written and read back", np.array_equal(cols["v"], v.astype(np.int64)) and cols["nk"] == nk
          and cols["black"] == BLACK and cols["sat_raw"] == SAT_RAW, "%d columns x %d levels" % (W, nk))
    check("colcols.apply2 without columns, strength 1.0 = colfix.apply_lut", np.array_equal(cc.apply2(f, lut),
                                                                                         cf.apply_lut(f, lut)))
    a = os.path.join(tmp, "in9.u16")
    f.astype("<u2").tofile(a)
    for name, on, sq, gq in (("columns x 0.900, strength 1.100", True, 922, 1126), ("strength 0.770 only", False, 1024, 788),
                             ("columns x 1.500, strength 0.500", True, 1536, 512), ("columns x 0, strength 1.0", True, 0, 1024)):
        cmd = [EXE, "--colfix", os.path.join(tmp, "syn.cfx")] + (["--colfix-cols", ccx, "--apply-s", str(sq)] if on else []) \
            + ["--apply-g", str(gq), "--apply-raw", a, os.path.join(tmp, "c9.u16")]
        r = subprocess.run(cmd, capture_output=True, text=True)
        py = cc.apply2(f, lut, cols if on else None, sq, gq)
        c = np.fromfile(os.path.join(tmp, "c9.u16"), "<u2").reshape(H, W) if r.returncode == 0 else None
        same = c is not None and np.array_equal(c, py)
        check("%s: the same bytes" % name, same, "%d pixels differ from the table alone, %s" % (
            (py != cf.apply_lut(f, lut)).sum(), r.stdout.strip() if same else "row2conv: %s %s" % (r.returncode,
                                                                                                    r.stderr.strip()[-200:])))
    z = cc.apply2(f, lut, cols, 0, 1024)
    check("columns x 0 = the table alone", np.array_equal(z, cf.apply_lut(f, lut)))


def case10(tmp, clip_dir):
    print("10 E113: row2conv --measure = colfix.accumulate (frames as recorded) and colcols.col_sums (corrected)", flush=True)
    import colcols as cc
    import colgain as cg
    p = parts(clip_dir)
    if not p:
        skip("case 10", "no M06-1949 parts in %s" % clip_dir)
        return
    sample = os.path.join(tmp, "m10.MLV")
    r = subprocess.run([EXE, "--range", "400:403", sample] + p, capture_output=True, text=True)
    edges = cf.edges_for(SAT)
    mb = os.path.join(tmp, "m10.bin")
    r2 = subprocess.run([EXE, "--measure", mb, "--edges", ",".join("%.17g" % e for e in edges), "--colfix",
                         os.path.join(tmp, "syn.cfx"), "--range", "400:403"] + p, capture_output=True, text=True)
    if r.returncode or r2.returncode:
        check("row2conv --measure", False, (r.stderr + r2.stderr).strip()[-300:])
        return
    m = cg.read_measure(mb)
    info = cf.clip_meta(sample)
    lut = cf.read_cfx(os.path.join(tmp, "syn.cfx"))
    SC = np.zeros((len(edges) - 1, W, 3))
    worst = 0.0
    for i, e in enumerate(info["frames"]):
        img = cf.read_frame(sample, e, info["black"], info["cm"])
        S = np.zeros((8, len(edges) - 1, NX, 3))
        cf.accumulate(img, info["black"], edges, NX, S)
        worst = max(worst, np.abs(S - m["S"][i]).max())
        cc.col_sums(cf.apply_lut(img, lut), info["black"], edges, SC, False)
    check("sums of 3 frames as colfix.accumulate (%d cells)" % int((m["S"][0][..., 0] > 0).sum()),
          len(m["S"]) == 3 and list(m["nums"]) == [400, 401, 402] and worst == 0.0, "largest difference %g" % worst)
    rel = np.abs(SC - m["SC"]).max() / max(np.abs(SC).max(), 1e-9)
    check("column sums of the corrected frames as colcols.col_sums", rel < 1e-9, "largest relative difference %.1e" % rel)


def case11():
    print("11 E113: the strength per frame (colgain.py)", flush=True)
    import colgain as cg
    rng = np.random.default_rng(1100)
    n = 300
    truth = 0.94 + 0.09 * np.arange(n) / n
    truth[120:180] *= 0.77
    truth[200:212] *= 0.77
    g = truth + rng.normal(0, 0.012, n)
    sm, steps = cg.smooth_with_steps(g)
    found = sorted(i for i, d in steps)
    want = [120, 180, 200, 212]
    near = all(any(abs(f - w) <= 1 for f in found) for w in want) and len(found) == 4
    away = np.ones(n, bool)
    for w in want:
        away[max(0, w - 3):w + 3] = False
    err = np.abs(sm - truth)[away].max()
    check("steps of -23 pct found (also one of 12 frames), smoothing follows the drift", near and err < 0.02,
          "steps at %s (want %s), largest error away from them %.4f" % (found, want, err))
    g2 = 0.94 + 0.09 * np.arange(n) / n + rng.normal(0, 0.025, n)
    sm2, st2 = cg.smooth_with_steps(g2)
    check("drift + noise of a moving scene (0.025): no step", not st2, "steps %s" % [i for i, d in st2])
    # cells of a moving scene: each frame a random part of the cells, each cell its own bias of +-10 pct
    prof = dict(np.load(TRUE_PROFILE))
    prof["sat_level"] = float(SAT)
    cen = prof["centres"]
    nb = len(cen)
    bias = 1 + rng.uniform(-0.1, 0.1, (nb, NX))
    gt = 0.95 + 0.1 * rng.random(60)
    gt[30:] *= 0.8
    frames = []
    for t in range(60):
        Sf = np.zeros((8, nb, NX, 3))
        for j in range(nb):
            for sg in range(NX):
                if rng.random() > 0.6:
                    continue
                pb = cg.profile_pattern(prof, sg, cen[j])
                pa = gt[t] * bias[j, sg] * pb + rng.normal(0, 0.05, 8) + 37.0
                Sf[:, j, sg, 0] = 5000
                Sf[:, j, sg, 1] = 5000 * cen[j]
                Sf[:, j, sg, 2] = 5000 * pa
        frames.append(Sf)
    graw, ncell, ntyp = cg.raw_strength(frames, prof)
    rel = graw / np.nanmean(graw)
    want = gt / gt.mean()
    e = np.nanmax(np.abs(rel - want))
    check("per-cell bias of +-10 pct, 60 pct of the cells a frame: the frame's strength to 1.5 pct", e < 0.015,
          "largest error %.4f, cells with a typical value %d" % (e, ntyp))


def case12(tmp):
    print("12 E113: the column table from a gradient clip (colcols.py)", flush=True)
    import colcols as cc
    rng = np.random.default_rng(1200)
    x = np.arange(W)
    fine = rng.normal(0, 1, W)                              # single columns
    shape = 1 + 0.3 * np.sin(2 * np.pi * x / 1700.0)       # strength along the width
    coarse = np.sin(2 * np.pi * x / 90.0)                   # a period of 90 columns
    edges = cf.edges_for(SAT)
    S = np.zeros((len(edges) - 1, W, 3))
    top = 3300

    def pattern(lv):                                         # raw units at level lv (rows x columns)
        return lv * (0.0015 * fine * shape + 0.0006 * coarse)[None, :] * (1 + lv / 4000.0)

    for seed in range(6):
        r = np.random.default_rng(1210 + seed)
        level = (np.arange(H) / (H - 1)) * (top + 30) - 30
        lv = np.broadcast_to(level[:, None], (H, W)) * (1 - 0.25 * ((x - W / 2) / (W / 2)) ** 2)[None, :]
        v = lv + pattern(lv) + BLACK + r.normal(0, 1, (H, W)) * np.sqrt(np.maximum(lv, 0) / 19.0 + 4.0)
        cc.col_sums(np.clip(np.rint(v), 0, SAT_RAW).astype(np.uint16), BLACK, edges, S, True)
    rr, L, ok = cc.table_of(S)
    kn = cc.knots_of(rr, L, ok, SAT)
    got = cc.fine_part(kn)
    res = []
    for lvk in (512, 1024, 2048, 3072):
        k = lvk // cc.STEP
        want = cc.hp32(pattern(np.full((1, W), float(lvk)))[0], np.ones(W, bool))
        m = np.isfinite(want) & np.isfinite(kn[:, k])
        c = np.corrcoef(got[m, k], want[m])[0, 1]
        left = (got[m, k] - want[m]).std() / want[m].std()
        res.append((lvk, c, left, want[m].std()))
    bad = [r for r in res if r[1] < 0.95 or r[2] > 0.35]
    check("fine part of an injected column pattern recovered (6 frames, noise of a sensor)", not bad,
          "; ".join("level %d: corr %.3f, left %.2f of %.2f" % r for r in res))


def case13(tmp, clip_dir):
    print("13 the fit's sums by row2conv --measure (C) = the sums in Python", flush=True)
    p = parts(clip_dir)
    if not p:
        skip("case 13", "no M06-1949 parts in %s" % clip_dir)
        return
    sample = os.path.join(tmp, "m13.MLV")
    r = subprocess.run([EXE, "--every", "34", sample] + p, capture_output=True, text=True)
    if r.returncode:
        check("sample for case 13", False, r.stderr.strip()[-300:])
        return
    info = cf.clip_meta(sample)
    edges = cf.edges_for(SAT)
    lut = cf.read_cfx(os.path.join(tmp, "syn.cfx"))
    mb = os.path.join(tmp, "m13.bin")
    r = subprocess.run([EXE, "--measure", mb, "--edges", ",".join("%.17g" % e for e in edges), "--colfix",
                        os.path.join(tmp, "syn.cfx"), "--measure-corrected", "--range", "0:3", sample],
                       capture_output=True, text=True)
    rec = cf.measure_records(mb, len(edges) - 1, NX) if r.returncode == 0 else []
    worst = 0.0
    for i, e in enumerate(info["frames"][:3]):
        img = cf.read_frame(sample, e, info["black"], info["cm"])
        S = np.zeros((8, len(edges) - 1, NX, 3))
        cf.accumulate(cf.apply_lut(img, lut), info["black"], edges, NX, S)
        worst = max(worst, np.abs(S - rec[i][1]).max()) if i < len(rec) else float("inf")
    check("--measure-corrected: sums of 3 corrected frames as colfix.accumulate(apply_lut)", len(rec) == 3 and worst == 0.0,
          "largest difference %g" % worst)
    outs = {}
    for how in ("py", "c"):
        base = os.path.join(tmp, "f13_" + how)
        r = subprocess.run([sys.executable, os.path.join(HERE, "colfix.py"), "fit", sample, base, "--sums", how],
                           capture_output=True, text=True)
        outs[how] = (r.returncode, base)
    same_cfx = all(os.path.exists(b + ".cfx") for _, b in outs.values()) and \
        open(outs["py"][1] + ".cfx", "rb").read() == open(outs["c"][1] + ".cfx", "rb").read()
    a, b = np.load(outs["py"][1] + ".npz", allow_pickle=True), np.load(outs["c"][1] + ".npz", allow_pickle=True)
    diff = [k for k in a.files if k != "report" and not np.array_equal(a[k], b[k], equal_nan=a[k].dtype.kind == "f")]
    txt = open(outs["c"][1] + ".txt", encoding="utf-8").read()
    check("fit --sums c = --sums py: the same table (.cfx) and profile (.npz but the report), %d frames" % len(info["frames"]),
          outs["py"][0] == outs["c"][0] and same_cfx and not diff and "sums by row2conv --measure" in txt,
          "exit %s, differs: %s" % ([o[0] for o in outs.values()], diff))


def main(argv):
    opt = dict(DEFAULTS)
    k = 0
    while k < len(argv):
        opt[argv[k][2:]] = argv[k + 1]
        k += 2
    tmp = opt["tmp"] or tempfile.mkdtemp(prefix="colfix_test_")
    os.makedirs(tmp, exist_ok=True)
    print("test_colfix: work folder %s" % tmp, flush=True)
    skipped = []

    def needs(name, paths):
        """the cases on recorded clips run only where the clips are (the published repository has none)"""
        miss = [p for p in paths if not os.path.exists(p)]
        if miss:
            skipped.append(name)
            print("%s: SKIPPED (not here: %s)" % (name, ", ".join(miss)), flush=True)
        return not miss

    clips = [os.path.join(opt["clip-dir"], n) for n in ("M06-1949.MLV", "M06-1949.M00")]
    lut = case1(tmp)
    case2()
    if needs("case 3", [opt["old"]]):
        case3(tmp, lut, opt["old"])
    if needs("case 4", clips + [opt["old"]]):
        case4(tmp, opt["clip-dir"], opt["old"])
    real_cfx = opt["profile"].replace(".npz", ".cfx")
    if needs("cases 5-6", [opt["old"]]):
        case5_6(tmp, opt["old"], real_cfx if os.path.exists(real_cfx) else os.path.join(tmp, "syn.cfx"))
    if needs("case 7", [opt["profile"]]):
        case7(opt["profile"])
    case8(tmp)
    case9(tmp, lut)
    if needs("case 10", clips):
        case10(tmp, opt["clip-dir"])
    case11()
    case12(tmp)
    if needs("case 13", clips):
        case13(tmp, opt["clip-dir"])
    bad = [n for n, ok in results if not ok]
    print("%s: %d checks, %d failed%s%s" % ("ALL TESTS OK" if not bad else "TESTS FAILED", len(results), len(bad),
                                           (": " + "; ".join(bad)) if bad else "",
                                           (" (skipped without recorded clips: %s)" % ", ".join(skipped)) if skipped else ""))
    return 1 if bad else 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
