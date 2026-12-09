# Camera side: build, install, use

## What is here

| Path | What |
| --- | --- |
| `modules/uhd32/` | the module that runs the 4K mode (`uhd32.c`) and its headers |
| `modules/mlv_lite/` | Magic Lantern's recorder with this project's changes (split capture, card spanning, 4 GB limit per card, lean picture) |
| `modules/silent/` | `lossless.c` (Canon's lossless encoder as Magic Lantern drives it) and `lossless_test.h` (the shared state of recorder and module) |
| `modules/crop_rec/` | crop_rec with preset 15 "UHD 1:1 x5 (clock /12)" |
| `modules/sd_uhs/`, `modules/mlv_snd/`, `src/module.c` | smaller fixes: SD overclock that leaves the card alone when a patch fails, sound off by default, module loading after an unclean shutdown |
| `ml-tree.diff` | all of the above against the base tree, for review |
| `prepare_tree.py` | makes the build tree: the base tree with these files laid over it |
| `build_all.sh`, `build_modules.sh` | build `crop_rec.mo`, `mlv_lite.mo` and `uhd32.mo` with the same compiler and flags as Magic Lantern's makefiles |
| `tools/` | the PC tests (`run_tests.py` runs them all) |

## Base tree

Magic Lantern, crop_rec_4k branch as of 2024-03-27:
`magiclantern_asintes-crop_rec_4k_mlv_snd_isogain_1x3_presets_ultrafast_fsq_2024Mar27`
(zip archive of 2418 entries, SHA-256 `25d930d7549bf0931161bac37060fd9aef899bace020ed807c4a6b69c68bcfdf`).
`prepare_tree.py` checks that SHA-256; another snapshot of the branch may need the changes merged by hand
(`ml-tree.diff`).

## Build

Needs: Python 3.10 or later, a POSIX `sh` (on Windows: Git Bash), the Arm GNU Toolchain 13.2.rel1
(`arm-none-eabi-gcc` 13.2.1; in `$ARM_TC`, or `~/gcc-arm-none-eabi-13.2.rel1/bin`).

```
python camera/prepare_tree.py <base archive .zip> work/tree
sh camera/build_all.sh work/tree build
python camera/tools/run_tests.py --tree work/tree --build
```

The model tests compile C with Visual Studio 2022 Build Tools (`vcvars64.bat`), so `run_tests.py` needs Windows.

The core (`autoexec.bin`, with `src/module.c`) and the `sd_uhs` and `mlv_snd` modules are built with the tree's own
makefiles (`platform/5D3.123`); `build_all.sh` builds the three modules of the 4K mode.

## Install

1. Copy `crop_rec.mo`, `mlv_lite.mo` and `uhd32.mo` into `ML/modules/` of a card that runs Magic Lantern built from the
   same tree. Keep a copy of the card's `ML` folder first.
2. Load `uhd32` in Magic Lantern's Modules menu (a module outside the core list loads only with its
   `ML/SETTINGS/UHD32.EN`).
3. Settings used on the test camera: Crop mode preset 15 "UHD 1:1 x5 (clock /12)", RAW video lossless 12-bit,
   card spanning on, SD overclock on (`sd_uhs`), sound off, Global Draw on, FPS override off.
4. CF formatted as exFAT on a PC: files over 4 GB after test T0 passed (version 28.6); FAT32 works with a new file every 4 GB.

## Use

1. Movie mode, the preset above. After a few seconds "UHD32 4K ready", or the reason it is not; the top bar shows
   "4K READY" (green), "4K WAIT" (yellow) or "4K OFF" (red).
2. REC starts a clip ("REC m:ss" on screen), REC again stops it. A clip ends at 160 s or at 60 °C.
3. Movie → 4K RAW (UHD32): calibration clip (10 s of a gradient for the stripe correction), start screen, two test runs
   ([docs/TESTING.md](../docs/TESTING.md)).
4. Clips are spread over both cards: copy and convert them with `pc/offload` ([pc/README.md](../pc/README.md)).
