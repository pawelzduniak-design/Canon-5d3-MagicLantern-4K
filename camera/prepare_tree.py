"""Makes the Magic Lantern source tree the camera modules are built in: the base tree, with the changed files of this
folder laid over it (see camera/README.md and camera/ml-tree.diff).

usage: python prepare_tree.py <base archive .zip | unpacked base tree> <new tree folder> [--replace] [--any-base]

  base      magiclantern_asintes-crop_rec_4k_mlv_snd_isogain_1x3_presets_ultrafast_fsq_2024Mar27 (the crop_rec_4k branch of
            Magic Lantern as of 2024-03-27); the archive this repository was made against has the SHA-256 below
  --replace remove the new tree folder first if it exists
  --any-base go on when the archive's SHA-256 differs (the changed files may then not fit)
"""
import hashlib
import shutil
import sys
import zipfile
from pathlib import Path

BASE_NAME = "magiclantern_asintes-crop_rec_4k_mlv_snd_isogain_1x3_presets_ultrafast_fsq_2024Mar27"
BASE_SHA256 = "25d930d7549bf0931161bac37060fd9aef899bace020ed807c4a6b69c68bcfdf"
HERE = Path(__file__).resolve().parent
OVERLAY = ["modules/crop_rec/crop_rec.c", "modules/mlv_lite/mlv_lite.c", "modules/mlv_lite/lean_view.h",
           "modules/mlv_lite/mlv_lite_status.h", "modules/mlv_lite/mlv_lite_test.h", "modules/mlv_lite/rows_copy.h",
           "modules/silent/lossless.c", "modules/silent/lossless_test.h", "modules/sd_uhs/sd_uhs.c",
           "modules/mlv_snd/mlv_snd.c", "src/module.c"]


def main():
    args = [a for a in sys.argv[1:] if not a.startswith("--")]
    if len(args) != 2:
        sys.exit(__doc__)
    base, new = Path(args[0]).resolve(), Path(args[1]).resolve()
    if new.exists():
        if "--replace" not in sys.argv:
            sys.exit("%s exists (--replace to make it anew)" % new)
        shutil.rmtree(new)
    if base.is_file():
        sha = hashlib.sha256(base.read_bytes()).hexdigest()
        if sha != BASE_SHA256:
            print("the archive's SHA-256 is %s, not %s" % (sha, BASE_SHA256))
            if "--any-base" not in sys.argv:
                sys.exit("not the base this repository was made against (--any-base to go on anyway)")
        z = zipfile.ZipFile(base)
        root = z.namelist()[0].split("/")[0]
        new.mkdir(parents=True)
        top = new.resolve()
        n = 0
        for info in z.infolist():
            name = info.filename
            if not name.startswith(root + "/") or name.endswith("/"):
                continue
            parts = [p for p in name[len(root) + 1:].split("/") if p not in ("", ".", "..")]
            dest = new.joinpath(*parts)
            if top not in dest.resolve().parents:
                continue                # nothing outside the new tree
            dest.parent.mkdir(parents=True, exist_ok=True)
            dest.write_bytes(z.read(info))
            n += 1
        print("base: %d files from %s" % (n, base.name))
    elif base.is_dir():
        shutil.copytree(base, new)
        print("base: copied %s" % base)
    else:
        sys.exit("%s: neither an archive nor a folder" % base)
    for rel in OVERLAY:
        src = HERE / rel
        dest = new / rel
        dest.parent.mkdir(parents=True, exist_ok=True)
        dest.write_bytes(src.read_bytes())
    print("laid over the base: %d files (%s)" % (len(OVERLAY), ", ".join(Path(r).name for r in OVERLAY)))
    print("tree ready: %s" % new)


if __name__ == "__main__":
    main()
