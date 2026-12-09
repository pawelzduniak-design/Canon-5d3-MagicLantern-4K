# PC side: from the cards to DaVinci Resolve

A 4K clip lies on both cards (the `.MLV` and some `.M0x` parts on CF, the others on SD), and its frames hold a JPEG plus
64 raw rows that ordinary MLV tools cannot read. These tools put the clip together, correct the stripes of the fast
sensor clock and make CinemaDNG.

Needs: Windows, Python 3.10 or later with `numpy` and `rawpy` (`pip install -r requirements.txt`), and Visual Studio 2022
Build Tools to build the converter once: `python pc/row2conv/build.py` → `pc/row2conv/row2conv.exe`.

## offload: from the cards to CinemaDNG

`offload` waits for the cards in the reader, copies every clip part not
copied yet (SHA-256 of the card's file = SHA-256 of the copy read back; it never writes to a card), converts every
complete clip and writes CinemaDNG for DaVinci Resolve.

```
pc\offload\Offload_4K.bat                     wait for cards, copy, convert, wait for the next ones (Ctrl+C ends)
python pc/offload/offload.py --list           only list the clips on the cards
python pc/offload/offload.py --once --mlv     the cards in the reader now, also <clip>_4K.MLV for MLV App
                            --dest <folder>   default: %USERPROFILE%/Videos/4K RAW
                            --jobs N          converter processes at once (default: logical processors, at most 16)
```

Output: `<date>/<clip>/<clip>_000000.dng ...` (one folder per clip: drag the date folder into Resolve's Media Pool),
`<date>/_originals/<clip>/` with the card files, `report.txt` and `conversion.log`; `offloaded.json` with what was
copied and converted; `offload.log` with what happened.

## row2conv: one ordinary lossless MLV

```
python pc/row2conv/convert_clip.py <clip, e.g. M06-1826> <output folder> <card or copy folder> [...] [--fps-23976] [--jobs N]
```

Writes `<clip>_4K.MLV` for MLV App (switch off MLV App's "Fix vertical stripes": the stripes are already corrected).
`row2conv` puts every frame together, encodes it again as one lossless JPEG, decodes it and compares every pixel.

## colfix: the stripe correction

An 8-phase model of the sensor's read-out channels at the /12 clock, a strength measured for every frame, and a column
table. `pc/colfix/ref/cols_M07-1956.*` is the column table measured on the camera this was developed on; another camera
needs its own, from a gradient clip (the module's calibration clip).

## Tests

`python pc/colfix/test_colfix.py` (the cases that need recorded clips are skipped without them) and
`python pc/offload/test_offload.py` (needs a recorded 4K clip; folder in `UHD32_TEST_CLIPS`).
