# Full 4K RAW on the Canon 5D Mark III (Magic Lantern)

RAW video at **3840 × 2160, 23.976 fps, 12-bit lossless**, written to the **CF and SD cards at once**, with a picture on
the camera's screen: Canon EOS 5D Mark III, firmware 1.2.3, Magic Lantern (crop_rec_4k branch).

> **Status: experimental research prototype, tested on one camera.** It runs the image sensor on a faster clock and
> writes registers Canon does not document. A test can freeze the camera until the battery is taken out. Read
> [docs/SAFETY.md](docs/SAFETY.md) before putting it on a camera. There is no warranty (see the license).

## What has been measured on the camera

| Result | Value |
| --- | --- |
| 12-bit Full 4K clip on CF + SD, with the picture on screen | 75 s, 1798 of 1798 frames, 23.974 fps; 124.8 MiB/s of video data, the cards 154.3 MiB/s; both cards moved to a new file at 4 GB |
| 12-bit, 60 s, on an ordinary scene, with the picture | 1439 of 1439 frames, 146.9 MiB/s |
| First whole Full 4K clip on the fast clock | 10-bit, 60 s, 1439 of 1439 frames |
| Recording started with the REC button | 714 frames, 30 s, whole (ISO 160, 134.5 MiB/s); one failed SD write was written again and went through |
| Files over 4 GB on exFAT cards | a 4.5 GB file written and read back on CF and on SD, three times; clips then keep one file per card |
| Video data and ISO (12-bit lossless) | ISO 200, bright scene: 130.5 MiB/s, a 60 s clip whole; ISO 800: 192.9 MiB/s, more than the two cards write (157-158 MiB/s): the clip stops after 1.5 s |
| Sensor read-out clock divider (0xC0400400) | 4 → 5: the line 23.1 → 27.7 µs and the frame × 1.2 |
| Huffman table "U" for Canon's lossless encoder | a whole frame decoded on the camera without a difference; 6-11 % less data |
| Correction of the vertical stripes (PC converter) | pattern 93.8 → 2.0 units at level 3391 |
| Two cards together | shared DMA ceiling 184 MiB/s, split evenly; 154-158 MiB/s as a pair with the picture on |

## Known limits

- From pressing REC to recording takes about 5 s (4.2-7.5 s in 21 clips; the aim was 3 s or less).
- The amount of 12-bit lossless data grows with ISO (noise compresses badly): ISO 200 fits on the two cards, ISO 800 and
  above do not; the limit in between is still to be measured.
- After power-on the picture is good after about 17 s.
- During a clip the picture is grey and coarse (one green sample per 4 × 2 screen pixels, about 2 pictures a second),
  so focusing during a clip is hard.
- Clips end at 160 s and at 60 °C; the fast clock runs at most 3 minutes at a time. In LiveView x5 at rest the camera
  warms from 28 to 50 °C in 55 minutes.
- The fast clock leaves vertical stripes (8 read-out channels); the PC converter corrects them. Faint wide bands and
  jumps of the analog chain every 1-2 s remain; their causes are unknown.
- HDMI has not been tested with the 4K mode.
- This repository holds version 28.6, the last one run on the camera (its two test runs: [docs/TESTING.md](docs/TESTING.md)).

## How it works

1. **Sensor clock** - the module switches the sensor's clock divider from /16 to /12 (32 MHz) while a clip records and
   back afterwards (clock block register 0xC0400028 and the GPClk1 word).
2. **crop_rec preset 15, "UHD 1:1 x5 (clock /12)"** - a 1:1 read-out in Canon's x5 zoom mode: a raw frame of
   4000 × 2220, of which 3840 × 2160 are recorded (from column 152, row 60).
3. **mlv_lite** - 12-bit lossless recording with Canon's lossless JPEG encoder, card spanning on CF and SD, and a split
   capture: the encoder is about 2 % too slow for a whole frame per frame period, so it encodes the top 2096 rows and the
   capture channel writes the last 64 rows raw into the frame.
4. **uhd32** - the module that runs the mode: REC key, clock switch, start screen, safety stops, the lean picture
   during clips, a log and a journal, a calibration clip and two test runs.
5. **On the PC** - `row2conv` puts every frame together (JPEG rows + raw rows), corrects the stripes and writes an
   ordinary lossless MLV; `offload` copies the clips off the cards and makes CinemaDNG for DaVinci Resolve.

Details and measurements: [docs/TECHNICAL.md](docs/TECHNICAL.md).

## Repository layout

| Folder | What is in it |
| --- | --- |
| `camera/` | the camera side: the `uhd32` module, the changed Magic Lantern files, tree preparation, build, PC tests ([camera/README.md](camera/README.md)) |
| `pc/` | the PC side: offload and CinemaDNG (`offload`), converter (`row2conv`), stripe correction (`colfix`) ([pc/README.md](pc/README.md)) |
| `docs/` | how it works, safety, testing |

## Quick start

1. Get the base Magic Lantern tree named in [camera/README.md](camera/README.md) and the
   [Arm GNU Toolchain 13.2.rel1](https://developer.arm.com/downloads/-/arm-gnu-toolchain-downloads).
2. `python camera/prepare_tree.py <base archive> work/tree`
3. `sh camera/build_all.sh work/tree build` → `build/crop_rec.mo`, `build/mlv_lite.mo`, `build/uhd32.mo`
4. `python camera/tools/run_tests.py --tree work/tree --build` → `ALL TESTS OK`
5. Copy the modules to the card and set the camera up as [camera/README.md](camera/README.md) says.
6. After shooting: `pc/offload/Offload_4K.bat` (or `python pc/offload/offload.py`) copies the clips and makes CinemaDNG.

## Testing

Every build is checked on the PC before it goes to a card: two builds must be byte for byte the same, no new compiler
warning, and model tests run the real code of `uhd32.c` and `mlv_lite.c` against stand-ins of the camera.
On the camera, two menu entries run the test runs (a scene, a gradient on a monitor). Both: [docs/TESTING.md](docs/TESTING.md).

## License

GPL-2.0-or-later, the license of Magic Lantern: this program is free software; you can redistribute it and/or modify it
under the terms of the GNU General Public License as published by the Free Software Foundation; either version 2 of the
License, or (at your option) any later version. The full text is in [LICENSE](LICENSE). Files taken from Magic Lantern
keep their notices. Credits: [CREDITS.md](CREDITS.md).

Canon's firmware, ROM dumps and recorded clips are not part of this repository.
