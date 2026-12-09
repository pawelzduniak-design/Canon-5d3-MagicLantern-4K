"""Offloads the 4K RAW clips from the camera's cards and makes them ready for grading in DaVinci Resolve (the user,
2026-12-08: "I connect the reader, the program checks what films there are, copies them to the disk, then it is ready
for grading in Resolve").

  1. waits for the cards (a drive with DCIM: CF; the one with ML/ = SD); several cards at once or one after the other
  2. lists the clips: the parts of a clip lie on both cards (.MLV and some .M0x on CF, the others on SD; the frames go to
     the cards in turns, so a missing card leaves holes in the frame numbers: such a clip waits for the other card)
  3. copies what is not on the disk yet (both cards at once), SHA-256 of what was read from the card = SHA-256 of the copy
     read back; then the cards can be taken out (the program never writes to a card)
  4. converts every complete clip (pc/row2conv/convert_clip.py: raw rows, stripe correction E105/E113, --jobs processes
     at once) into CinemaDNG (pc/offload/cdng.py: the frames' lossless JPEG as it is, 23.976 fps, time code of the camera
     clock, white level from the clipped highlights)
  5. waits for the next cards (Ctrl+C ends); a conversion cut off is done again at the next start

Layout under the destination (default %USERPROFILE%/Videos/4K RAW):
  <date>/<clip>/<clip>_000000.dng ...        for Resolve: Media page -> the date folder (or one clip folder) into the
                                             Media Pool; each folder is one clip
  <date>/_originals/<clip>/                  the card files (.MLV, .M00, ...), conversion.log, report.txt, the stripe
                                             correction's profile; with --mlv also <clip>_4K.MLV for MLV App
  offloaded.json                                what was copied (SHA-256) and converted; offload.log: what happened

usage: offload.py [--dest <folder>] [--once] [--list] [--copy-only] [--mlv] [--jobs N] [--cards <folder> ...]
  --once        the cards in the reader now (and the conversions waiting), then the end; default: wait for cards
  --list        only list the clips on the cards and what is done with them
  --copy-only   copy, no conversion
  --mlv         keep <clip>_4K.MLV (MLV App) next to the originals as well
  --jobs N      processes of row2conv at once (default: logical processors, at most 16)
  --cards F...  folders that stand for cards (tests, copies of cards); no waiting
Reads the cards only.
"""
import ctypes
import datetime
import hashlib
import json
import os
import shutil
import string
import struct
import sys
import threading
import time
from pathlib import Path

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE))
sys.path.insert(0, str(HERE.parent / "row2conv"))
import cdng            # noqa: E402
import convert_clip    # noqa: E402

DEST_DEFAULT = Path(os.environ.get("USERPROFILE", str(Path.home()))) / "Videos" / "4K RAW"
MANIFEST = "offloaded.json"
CHUNK = 16 << 20
TTY = sys.stdout.isatty()


# ---------------------------------------------------------------- messages

class Say:
    """permanent lines and one status line (rewritten in place on a console); every permanent line goes to offload.log"""

    def __init__(self):
        self.log = None
        self.status_len = 0
        self.t_status = 0.0

    def __call__(self, text=""):
        self.clear()
        print(text, flush=True)
        if self.log:
            with open(self.log, "a", encoding="utf-8") as f:
                f.write("%s  %s\n" % (time.strftime("%Y-%m-%d %H:%M:%S"), text))

    def status(self, text, force=False):
        now = time.time()
        if TTY:
            pad = max(0, self.status_len - len(text))
            sys.stdout.write("\r" + text + " " * pad)
            sys.stdout.flush()
            self.status_len = len(text)
        elif force or now - self.t_status >= 10:
            print("  " + text, flush=True)
            self.t_status = now

    def clear(self):
        if TTY and self.status_len:
            sys.stdout.write("\r" + " " * self.status_len + "\r")
            sys.stdout.flush()
            self.status_len = 0


say = Say()


def gb(n):
    return "%.1f GB" % (n / 1e9)


def mmss(s):
    s = int(round(s))
    return "%d:%02d" % (s // 60, s % 60) if s < 3600 else "%d:%02d:%02d" % (s // 3600, s // 60 % 60, s % 60)


def dur(s):
    s = int(round(s))
    return "%d s" % s if s < 60 else "%d min %02d s" % (s // 60, s % 60)


# ---------------------------------------------------------------- cards

class Card:
    def __init__(self, root, label="", serial="", kind=None):
        self.root = Path(root)
        self.label = label
        self.serial = serial
        has_ml = (self.root / "ML").is_dir()
        self.kind = kind or ("SD" if has_ml else "CF")
        self.key = (str(self.root), serial)

    def name(self):
        return "%s %s" % (self.kind, str(self.root).rstrip("\\/") + ("\\" if len(str(self.root)) <= 3 else ""))

    def folders(self):
        out = [self.root]
        d = self.root / "DCIM"
        if d.is_dir():
            out += sorted(p for p in d.iterdir() if p.is_dir())
        return out


def windows_drives():
    """(root, label, serial) of every drive with media that may be a card: removable or fixed, not the system drive"""
    k32 = ctypes.windll.kernel32
    k32.SetErrorMode(1)                     # SEM_FAILCRITICALERRORS: no "insert a disk" window for an empty slot
    mask = k32.GetLogicalDrives()
    sysd = os.environ.get("SystemDrive", "C:")[:1].upper()
    out = []
    for i, letter in enumerate(string.ascii_uppercase):
        if not (mask >> i) & 1 or letter == sysd:
            continue
        root = letter + ":\\"
        if k32.GetDriveTypeW(ctypes.c_wchar_p(root)) not in (2, 3):
            continue
        label = ctypes.create_unicode_buffer(261)
        fs = ctypes.create_unicode_buffer(261)
        serial, maxlen, flags = ctypes.c_uint32(), ctypes.c_uint32(), ctypes.c_uint32()
        if not k32.GetVolumeInformationW(ctypes.c_wchar_p(root), label, 261, ctypes.byref(serial), ctypes.byref(maxlen),
                                         ctypes.byref(flags), fs, 261):
            continue
        out.append((root, label.value, "%04X-%04X" % (serial.value >> 16, serial.value & 0xFFFF)))
    return out


def find_cards(test_folders=None):
    if test_folders:
        return [Card(f, Path(f).name, "test-" + Path(f).name) for f in test_folders if Path(f).is_dir()]
    cards = []
    for root, label, serial in windows_drives():
        try:
            if (Path(root) / "DCIM").is_dir():
                cards.append(Card(root, label, serial))
        except OSError:
            pass
    return cards


# ---------------------------------------------------------------- clips

class Part:
    def __init__(self, path, card):
        self.path = Path(path)
        self.card = card
        st = self.path.stat()
        self.size = st.st_size
        self.mtime = st.st_mtime
        with open(self.path, "rb") as f:
            b = f.read(52)
        if len(b) < 52 or b[:4] != b"MLVI":
            raise ValueError("not an MLV file")
        guid, self.file_num, fcount, flags, self.video_class, aclass, self.frames_hdr = struct.unpack("<QHHIHHI", b[16:40])
        self.guid = "%016x" % guid
        self.fps = struct.unpack("<II", b[44:52])


def frame_numbers(path):
    nums = []
    with open(path, "rb") as f:
        pos = 0
        while True:
            f.seek(pos)
            h = f.read(20)
            if len(h) < 20:
                break
            size = struct.unpack("<I", h[4:8])[0]
            if size < 16:
                break
            if h[:4] == b"VIDF":
                nums.append(struct.unpack("<I", h[16:20])[0])
            pos += size
    return nums


def scan_cards(cards):
    """{guid: {"name", "parts": {file_num: Part}}}, [MOV files]"""
    clips, movs = {}, []
    for c in cards:
        for d in c.folders():
            try:
                entries = sorted(d.iterdir())
            except OSError:
                continue
            for p in entries:
                if not p.is_file():
                    continue
                if convert_clip.is_part(p):
                    try:
                        part = Part(p, c)
                    except (OSError, ValueError):
                        continue
                    cl = clips.setdefault(part.guid, {"name": p.stem.upper(), "parts": {}})
                    cl["parts"].setdefault(part.file_num, part)
                elif p.suffix.upper() == ".MOV":
                    movs.append((p, c))
    return clips, movs


def holes(paths):
    """(frames, frame numbers missing between 0 and the last, frames twice) of the parts"""
    nums = []
    for p in paths:
        nums += frame_numbers(p)
    u = set(nums)
    if not u:
        return 0, 0, 0
    return len(u), max(u) + 1 - len(u), len(nums) - len(u)


# ---------------------------------------------------------------- the manifest

class Manifest:
    def __init__(self, dest):
        self.path = Path(dest) / MANIFEST
        self.lock = threading.Lock()
        self.d = {"version": 1, "clips": {}, "movs": {}, "white_by_iso": {}}
        if self.path.exists():
            self.d.update(json.loads(self.path.read_text(encoding="utf-8")))

    def save(self):
        with self.lock:
            tmp = self.path.with_suffix(".tmp")
            tmp.write_text(json.dumps(self.d, indent=1, ensure_ascii=False), encoding="utf-8")
            os.replace(tmp, self.path)

    def clip(self, guid):
        return self.d["clips"].get(guid)


# ---------------------------------------------------------------- copying

def sha256_file(path):
    h = hashlib.sha256()
    with open(path, "rb", buffering=0) as f:
        while True:
            b = f.read(CHUNK)
            if not b:
                break
            h.update(b)
    return h.hexdigest()


class Progress:
    def __init__(self, total):
        self.total = total
        self.done = 0
        self.lock = threading.Lock()

    def add(self, n):
        with self.lock:
            self.done += n


def copy_verified(src, dst, prog):
    """src -> dst (via dst.part); the SHA-256 of what was read from the card and of the copy read back must agree"""
    tmp = dst.with_name(dst.name + ".part")
    h = hashlib.sha256()
    n = 0
    with open(src, "rb", buffering=0) as fi, open(tmp, "wb") as fo:
        while True:
            b = fi.read(CHUNK)
            if not b:
                break
            h.update(b)
            fo.write(b)
            n += len(b)
            prog.add(len(b))
        fo.flush()
        os.fsync(fo.fileno())
    if n != os.path.getsize(src):
        tmp.unlink()
        raise IOError("read %d of %d bytes" % (n, os.path.getsize(src)))
    if sha256_file(tmp) != h.hexdigest():
        tmp.unlink()
        raise IOError("the SHA-256 of the copy differs from the one read from the card")
    os.replace(tmp, dst)
    return h.hexdigest()


def run_copies(jobs, total):
    """jobs: [(card, src, dst, done(sha))]; one thread per card; returns the errors"""
    prog = Progress(total)
    errors = []
    by_card = {}
    for j in jobs:
        by_card.setdefault(j[0].key, []).append(j)

    def worker(items):
        for card, src, dst, done in items:
            try:
                done(copy_verified(src, dst, prog))
            except Exception as e:      # a card taken out, a read error: the other parts go on
                errors.append("%s: %s" % (src, e))
    threads = [threading.Thread(target=worker, args=(items,), daemon=True) for items in by_card.values()]
    t0 = time.time()
    for t in threads:
        t.start()
    while any(t.is_alive() for t in threads):
        time.sleep(0.5)
        el = time.time() - t0
        rate = prog.done / max(el, 1e-3)
        left = (total - prog.done) / rate if rate > 0 else 0
        say.status("Copying: %s of %s (%d %%), %.0f MB/s, about %s left" % (
            gb(prog.done), gb(total), 100 * prog.done // max(total, 1), rate / 1e6, dur(left)))
    for t in threads:
        t.join()
    say.clear()
    return errors, time.time() - t0


# ---------------------------------------------------------------- one session of cards

def clip_folder_date(cl):
    p0 = cl["parts"].get(0)
    if p0:
        try:
            m = cdng.clip_meta(p0.path)
            if "rtc" in m:
                y, mo, d, hh, mi, ss = m["rtc"]
                return "%04d-%02d-%02d" % (y, mo, d), "%04d-%02d-%02d %02d:%02d:%02d" % m["rtc"]
        except (OSError, ValueError):
            pass
    t = min(p.mtime for p in cl["parts"].values())
    dt = datetime.datetime.fromtimestamp(t)
    return dt.strftime("%Y-%m-%d"), dt.strftime("%Y-%m-%d %H:%M:%S") + " (file time)"


def session(cards, dest, man, copy_only=False, list_only=False):
    """lists the clips of the cards, copies what is new; returns True when something was copied"""
    kinds = sorted(set(c.kind for c in cards))
    say("Cards: " + " · ".join("%s \"%s\" (%s, %s free)" % (c.name(), c.label, gb(shutil.disk_usage(c.root).total),
                                                              gb(shutil.disk_usage(c.root).free)) for c in cards))
    clips, movs = scan_cards(cards)
    if not clips and not movs:
        say("No clips on the cards.")
        return False
    jobs, total, rows = [], 0, []
    order = sorted(clips.items(), key=lambda kv: (min(p.mtime for p in kv[1]["parts"].values()), kv[1]["name"]))
    for guid, cl in order:
        name = cl["name"]
        rec = man.clip(guid)
        have = {int(k): v for k, v in (rec or {}).get("parts", {}).items()}
        new = [p for n, p in sorted(cl["parts"].items()) if not (n in have and have[n]["size"] == p.size)]
        size = sum(p.size for p in cl["parts"].values())
        frames = sum(p.frames_hdr for p in cl["parts"].values())
        fps = next(iter(cl["parts"].values())).fps
        secs = frames * fps[1] / fps[0] if fps[0] else 0
        on = ", ".join("%s %d" % (k, sum(1 for p in cl["parts"].values() if p.card.kind == k)) for k in kinds
                       if any(p.card.kind == k for p in cl["parts"].values()))
        if not new:
            conv = (rec or {}).get("converted")
            state = "already copied" + (", in Resolve: %s" % conv["dng"] if conv else "")
        else:
            # the parts on the cards and those copied before (an earlier card) together: is the clip whole?
            paths = [p.path for p in cl["parts"].values()]
            folder = (rec or {}).get("folder")
            for n, h in have.items():
                if n not in cl["parts"] and folder:
                    paths.append(dest / folder / "_originals" / name / h["file"])
            nums = set(cl["parts"]) | set(have)
            fr, miss, twice = holes(paths)
            if 0 not in nums:
                state = "new, INCOMPLETE: the .MLV file is missing (it is on the CF card)"
            elif miss:
                other = "SD" if "SD" not in kinds else ("CF" if "CF" not in kinds else None)
                state = "new, INCOMPLETE: %d frames missing%s" % (
                    miss, " - insert the %s card" % other if other else " (parts are missing on the cards as well)")
            else:
                state = "new"
            frames = fr
            secs = frames * fps[1] / fps[0] if fps[0] else 0
            for p in new:
                jobs.append((guid, cl, p))
            total += sum(p.size for p in new)
        rows.append("  %-9s %-19s %6s %5d fr. %9s  parts: %s  — %s" % (
            name, clip_folder_date(cl)[1][:19], mmss(secs), frames, gb(size), on, state))
    mov_jobs = []
    for p, c in movs:
        key = "%s|%d|%d" % (p.name.upper(), p.stat().st_size, int(p.stat().st_mtime))
        if key not in man.d["movs"]:
            mov_jobs.append((key, p, c))
            total += p.stat().st_size
        rows.append("  %-9s %-19s %6s %14s  Canon's file (H.264) — %s" % (
            p.stem, datetime.datetime.fromtimestamp(p.stat().st_mtime).strftime("%Y-%m-%d %H:%M:%S"), "", gb(p.stat().st_size),
            "already copied" if key in man.d["movs"] else "new"))
    say("Clips on the cards (%d):" % (len(clips) + len(movs)))
    for r in rows:
        say(r)
    if list_only:
        return False
    if not jobs and not mov_jobs:
        say("Nothing new to copy.")
        return False
    dest.mkdir(parents=True, exist_ok=True)
    free = shutil.disk_usage(dest).free
    need = total + (0 if copy_only else max(p.size for _, _, p in jobs) * 2 if jobs else 0) + (1 << 30)
    if free < need:
        say("NOT ENOUGH ROOM on %s: %s to copy, %s free. Nothing copied." % (dest, gb(total), gb(free)))
        return False
    say("To copy: %s (%s free on the disk)." % (gb(total), gb(free)))
    copy_jobs = []
    for guid, cl, p in jobs:
        rec = man.d["clips"].setdefault(guid, {"name": cl["name"], "parts": {}})
        if "folder" not in rec:
            rec["folder"], rec["start"] = clip_folder_date(cl)
        elif 0 in cl["parts"] and "(file time)" in rec.get("start", ""):
            rec["start"] = clip_folder_date(cl)[1]
        d = dest / rec["folder"] / "_originals" / cl["name"]
        d.mkdir(parents=True, exist_ok=True)

        def done(sha, rec=rec, p=p, man=man):
            with man.lock:
                rec["parts"][str(p.file_num)] = {"file": p.path.name, "size": p.size, "sha256": sha,
                                                 "card": "%s %s %s" % (p.card.kind, p.card.label, p.card.serial),
                                                 "copied": time.strftime("%Y-%m-%d %H:%M:%S")}
            man.save()
        copy_jobs.append((p.card, p.path, d / p.path.name, done))
    for key, p, c in mov_jobs:
        day = datetime.datetime.fromtimestamp(p.stat().st_mtime).strftime("%Y-%m-%d")
        d = dest / day
        d.mkdir(parents=True, exist_ok=True)

        def done_mov(sha, key=key, p=p, day=day, man=man):
            with man.lock:
                man.d["movs"][key] = {"file": "%s/%s" % (day, p.name), "sha256": sha,
                                      "copied": time.strftime("%Y-%m-%d %H:%M:%S")}
            man.save()
        copy_jobs.append((c, p, d / p.name, done_mov))
    errors, secs = run_copies(copy_jobs, total)
    for e in errors:
        say("COPY ERROR: %s" % e)
    ok = len(copy_jobs) - len(errors)
    say("Copied %d of %d files, %s in %s (%.0f MB/s), each checked by its SHA-256." % (
        ok, len(copy_jobs), gb(total), dur(secs), total / max(secs, 1e-3) / 1e6))
    if not errors:
        say(">>> THE CARDS CAN BE TAKEN OUT (nothing is ever written to them). <<<")
    return ok > 0


# ---------------------------------------------------------------- conversion

def pending(man, dest):
    """the clips copied whole and not converted yet (oldest first)"""
    out = []
    for guid, rec in man.d["clips"].items():
        if rec.get("converted") or not rec.get("parts"):
            continue
        folder = dest / rec["folder"] / "_originals" / rec["name"]
        paths = [folder / h["file"] for h in rec["parts"].values()]
        if "0" not in rec["parts"] or not all(p.exists() for p in paths):
            continue
        fr, miss, twice = holes(paths)
        rec["frames"], rec["missing"] = fr, miss
        if miss and not rec.get("force"):
            continue
        out.append((rec.get("start", ""), guid, rec, paths))
    out.sort()
    return [(g, r, p) for _, g, r, p in out]


def convert_one(guid, rec, paths, dest, man, jobs, keep_mlv):
    name = rec["name"]
    work = dest / rec["folder"] / "_originals" / name
    dng_dir = dest / rec["folder"] / name
    log = work / "conversion.log"
    t0 = time.time()
    meta = cdng.clip_meta(paths[0] if paths[0].suffix.upper() == ".MLV" else [p for p in paths if p.suffix.upper() == ".MLV"][0])
    size = sum(p.stat().st_size for p in paths)
    free = shutil.disk_usage(dest).free
    if free < 2.2 * size + (1 << 30):
        say("%s: NOT ENOUGH ROOM for the conversion (about %s needed, %s free) - skipped." % (name, gb(2.2 * size), gb(free)))
        return False
    if not meta.get("video_class", 0) & 0x20:
        say("%s: an MLV without lossless compression - not converted here (open it in MLV App)." % name)
        rec["converted"] = {"skipped": "MLV without compression", "at": time.strftime("%Y-%m-%d %H:%M:%S")}
        man.save()
        return False
    uhd = tuple(meta.get("res", (0, 0))) == (3840, 2160)
    opts = {} if uhd else {"--colfix": "off"}
    stages = {"sample": "1/4 sample for the stripe correction", "fit": "1/4 stripe profile", "measure": "2/4 stripe strength frame by frame",
              "convert": "3/4 converting the frames", "dng": "4/4 writing CinemaDNG"}

    def progress(stage, frac):
        say.status("%s: %s %3d %%  (%s)" % (name, stages.get(stage, stage), int(100 * frac), dur(time.time() - t0)))
    with open(log, "a", encoding="utf-8") as f:
        f.write("\n===== %s  %s, %d parts, %s, %d processes\n" % (time.strftime("%Y-%m-%d %H:%M:%S"), name, len(paths),
                                                                gb(size), jobs))
    say("%s: converting (%s, %d frames, about %s of clip)..." % (name, gb(size), rec.get("frames", 0),
                                                           mmss(rec.get("frames", 0) * 1001 / 24000)))
    run = convert_clip.Run(log=log, progress=progress, low=True)
    rc, outs = convert_clip.convert(name, paths, work, opts, fps=True, jobs=jobs, run=run, keep_ranges=True,
                                    keep_sample=True)
    sample = work / (name + "_colfix_sample.MLV")
    try:
        if rc:
            say.clear()
            say("%s: CONVERSION ERROR (row2conv %d) - details in %s" % (name, rc, log))
            rec["error"] = "row2conv %d, %s" % (rc, time.strftime("%Y-%m-%d %H:%M:%S"))
            man.save()
            return False
        m = cdng.clip_meta(outs[0])
        fr = cdng.frames(outs)
        progress("dng", 0.0)
        # the white level from the clipped highlights of frames NOT corrected (the stripe correction smears their hump):
        # the sample of the correction when there is one
        hump = cdng.white_level([sample]) if sample.exists() else cdng.white_level(outs, m, fr)
        iso = str(m.get("iso", 0))
        if hump:
            white = hump[0] - cdng.WHITE_UNDER_TOP
            how = "hump of clipped values: peak %d, quarter %d, highest %d" % hump
            man.d["white_by_iso"][iso] = white
        elif iso in man.d["white_by_iso"]:
            white = man.d["white_by_iso"][iso]
            how = "nothing clipped: the value of an earlier clip at ISO %s" % iso
        else:
            white = cdng.WHITE_DEFAULT
            how = "nothing clipped: the default (E102)"
        n = cdng.write_clip(outs, dng_dir, name, white, m, fr, progress=lambda x: progress("dng", x))
        if keep_mlv and [Path(p) for p in outs] != [work / (name + "_4K.MLV")]:
            convert_clip.merge_mlv(outs, work / (name + "_4K.MLV"))
        secs = time.time() - t0
        rec["converted"] = {"at": time.strftime("%Y-%m-%d %H:%M:%S"), "dng": "%s/%s" % (rec["folder"], name), "frames": n,
                            "white": white, "white_how": how, "black": m["black"], "seconds": round(secs),
                            "jobs": jobs, "mlv": keep_mlv}
        rec.pop("error", None)
        man.save()
        with open(log, "a", encoding="utf-8") as f:
            f.write("CinemaDNG: %s, %d frames, black %d, white %d (%s), %.0f s\n" % (dng_dir, n, m["black"], white, how, secs))
        write_report(rec, work, dng_dir, m, log)
        say.clear()
        say("%s: DONE - %d CinemaDNG frames in %s (%s; white %d)" % (name, n, dng_dir, dur(secs), white))
        return True
    finally:
        if sample.exists():
            sample.unlink()
        for p in outs:
            if Path(p).exists() and Path(p).parent == work and ".r" in Path(p).name:
                Path(p).unlink()
        if not keep_mlv and (work / (name + "_4K.MLV")).exists() and len(outs) == 1:
            (work / (name + "_4K.MLV")).unlink()


def write_report(rec, work, dng_dir, m, log):
    c = rec["converted"]
    lines = ["Clip %s, start %s (camera clock)" % (rec["name"], rec.get("start", "?")),
             "Frames: %d (%s at 23.976 fps), missing numbers: %d" % (c["frames"], mmss(c["frames"] * 1001 / 24000),
                                                                           rec.get("missing", 0)),
             "Exposure: ISO %s, shutter %s us, aperture f/%.1f, focal length %s mm, lens %s" % (
                 m.get("iso", "?"), m.get("shutter_us", "?"), m.get("aperture", 0) / 100.0, m.get("focal", "?"), m.get("lens", "?")),
             "White balance of the camera (WBAL): %s K, gains R %d G %d B %d -> AsShotNeutral in the DNG" % (
                 m["wbal"][1], m["wbal"][2], m["wbal"][3], m["wbal"][4]) if "wbal" in m else "White balance: no WBAL",
             "CinemaDNG: %s (%d files, lossless, 23.976 fps, time code from the start of the clip)" % (dng_dir, c["frames"]),
             "Black %d, white %d (%s)" % (c["black"], c["white"], c["white_how"]),
             "Parts from the cards (SHA-256):"]
    for k in sorted(rec["parts"], key=int):
        h = rec["parts"][k]
        lines.append("  %-14s %14d  %s  %s" % (h["file"], h["size"], h["sha256"], h["card"]))
    text = log.read_text(encoding="utf-8", errors="replace").split("\n===== ")[-1]
    keep = [s for s in text.splitlines() if s.startswith(("colfix", "M", "levels", "saturation", "profile")) and "frames" in s
            or s.startswith("colfix")]
    if keep:
        lines.append("Stripe correction (from conversion.log):")
        lines += ["  " + s for s in keep[:12]]
    lines.append("Conversion: %s, %d processes, %d s" % (c["at"], c["jobs"], c["seconds"]))
    (work / "report.txt").write_text("\n".join(lines) + "\n", encoding="utf-8")


def convert_pending(dest, man, jobs, keep_mlv, check_cards=None):
    todo = pending(man, dest)
    man.save()
    done = 0
    for k, (guid, rec, paths) in enumerate(todo):
        if check_cards and check_cards():
            say("(new cards - copying first)")
            return done, True
        say("Conversion %d of %d" % (k + 1, len(todo)))
        try:
            done += convert_one(guid, rec, paths, dest, man, jobs, keep_mlv)
        except Exception as e:      # one clip's failure: the others go on
            say.clear()
            say("%s: ERROR: %s" % (rec["name"], e))
            rec["error"] = str(e)
            man.save()
    return done, False


# ---------------------------------------------------------------- main

def main(argv):
    if hasattr(sys.stdout, "reconfigure"):
        sys.stdout.reconfigure(encoding="utf-8", errors="replace")
    dest, once, list_only, copy_only, keep_mlv = DEST_DEFAULT, False, False, False, False
    jobs, test_cards = convert_clip.jobs_default(), None
    k = 0
    while k < len(argv):
        a = argv[k]
        if a == "--dest":
            dest = Path(argv[k + 1])
            k += 2
        elif a == "--once":
            once = True
            k += 1
        elif a == "--list":
            list_only = once = True
            k += 1
        elif a == "--copy-only":
            copy_only = True
            k += 1
        elif a == "--mlv":
            keep_mlv = True
            k += 1
        elif a == "--jobs":
            jobs = int(argv[k + 1])
            k += 2
        elif a == "--cards":
            test_cards = []
            k += 1
            while k < len(argv) and not argv[k].startswith("--"):
                test_cards.append(argv[k])
                k += 1
            once = True
        else:
            print(__doc__)
            return 2
    dest = Path(dest)
    dest.mkdir(parents=True, exist_ok=True)
    say.log = dest / "offload.log"
    man = Manifest(dest)
    if list_only:
        cards = find_cards(test_cards)
        if not cards:
            say("No camera cards found (a drive with a DCIM folder).")
            return 1
        session(cards, dest, man, list_only=True)
        return 0
    say("===== Offload 4K RAW -> %s" % dest)
    write_readme(dest)
    last = None
    while True:
        cards = find_cards(test_cards)
        key = tuple(sorted(c.key for c in cards))
        if key != last and cards and not test_cards:
            # a reader shows its cards a moment apart: wait until the drives stay the same for 3 s
            time.sleep(3)
            if tuple(sorted(c.key for c in find_cards())) != key:
                continue
        if key != last:
            last = key
            if cards:
                session(cards, dest, man, copy_only)
            if not copy_only:
                # also what an earlier run left unconverted; new cards in the reader go first
                def new_cards(last=last):
                    return bool(set(c.key for c in find_cards()) - set(last))
                done, interrupted = convert_pending(dest, man, jobs, keep_mlv, None if test_cards else new_cards)
                if done:
                    say("In Resolve: Media page -> folder %s (each subfolder of a day = one CinemaDNG clip)." % dest)
                if interrupted:
                    last = None
                    continue
            if once:
                return 0
            say("Waiting for %scamera cards (a reader with the CF and SD cards; Ctrl+C ends)..." % ("more " if cards else ""))
        if once:
            return 0
        time.sleep(2)


def write_readme(dest):
    p = Path(dest) / "README.txt"
    if p.exists():
        return
    p.write_text(
        "4K RAW clips from the camera (pc/offload/offload.py)\n\n"
        "<date>\\<clip>\\        lossless CinemaDNG, 3840 x 2160, 23.976 fps, time code = the camera clock at the start of the clip\n"
        "<date>\\_originals\\    the card files (.MLV, .M00...), report.txt, conversion.log, the stripe correction's profile;\n"
        "                      the clip can be converted again from them - keep them until the edit is finished\n"
        "offloaded.json       what was copied (SHA-256) and converted; offload.log - what happened\n\n"
        "DaVinci Resolve: project 3840 x 2160, 23.976 fps; Media page - the folder of a day or of a clip into the Media Pool\n"
        "(each folder of DNG files = one clip). White balance \"As Shot\" = the camera's setting; the white level is just under\n"
        "clipping, so clipped highlights are neutral. The vertical stripes are corrected already - nothing to switch on in Resolve.\n",
        encoding="utf-8")


if __name__ == "__main__":
    try:
        sys.exit(main(sys.argv[1:]))
    except KeyboardInterrupt:
        say.clear()
        say("Stopped (Ctrl+C). The copied files are fine; an interrupted conversion is done again at the next start.")
        sys.exit(1)
