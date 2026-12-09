# Safety

This mode changes how the camera's hardware runs. It has been developed and tested on **one** 5D Mark III (firmware
1.2.3). Use it at your own risk; the license gives no warranty.

## What the modules do to the hardware

| What | Risk | Kept safe by |
| --- | --- | --- |
| Sensor clock /12 (clock block 0xC0400028 + GPClk1) | heat, a black picture with a wrong word | only the tried words; back to Canon's clock after every clip; at most 3 min at a time; clip stop at 60 °C |
| GPClk1 words 0x0001060F and 0x00010A0F | **black picture until the camera is switched off** | never written; never below /12 |
| SD overclock (`sd_uhs`) | a card that does not take the speed can lose data | firmware patches undone and the card left as Canon set it up when one of them fails (this repository's `sd_uhs.c`) |
| Test T6 (versions 28.1-28.6): clock block registers + 1 for a few seconds each (28.6: only 0xC0400400) | unknown function: the camera may freeze | at rest only, each value written back, the log written to the card before every change |
| Test T5: Canon's preview with crop_rec's values for all lines | the preview path crashed with other values at /12 | at rest, Canon's values back with a new LiveView |
| Test T0: a 4.5 GB file on each card | needs 4.7 GB free; the file is deleted after the test | the recorder's idle frame memory only, nothing else on the card touched |

Nothing is flashed, the ROM is not changed: switching the camera off and on brings Canon's values back.

## Settings that cause trouble

| Setting or action | What happens | What to do |
| --- | --- | --- |
| FPS override on | Magic Lantern freezes, battery out | keep FPS override off; 24p / 25p from Canon's menu |
| Zoom key in the 4K preset | crop_rec assert (`hJpegMemSuite`) | the module locks x5 in the preset; do not change zoom during tests |
| Preview fix during a clip | the raw frame is displaced | the module switches it off for every clip |
| Global Draw off | black screen (no Magic Lantern picture) | Global Draw on |
| Long file names | not created on the card | 8.3 names only |
| `%c`, `%%`, `%u` in a print format on the camera | Canon's formatter repeats a character to the end of the buffer, shifts the arguments or prints the letter u | `%d` and `%s` only (the PC tests check every format) |

## When something goes wrong

1. **The camera does not respond:** switch it off; if that does not work, take the battery out. A file
   `ML/modules/LOADING.LCK` may stay; this repository's `src/module.c` removes it at the next start and skips the modules
   once ("restart camera"). Copy any `CRASH*.LOG` from the card for analysis.
2. **Black picture after a clock change:** switch the camera off and on; Canon writes its own values at start.
3. **LiveView with a wrong frame period after a clip:** leave and enter LiveView, or switch zoom x1 → x5 (the module
   does this itself).
4. **Magic Lantern does not start:** card into a reader, compare `autoexec.bin` and the modules with a backup copy.
5. **A module breaks the start:** delete its `ML/SETTINGS/<NAME>.EN` (modules outside the core then do not load).
6. **Back to ordinary recording:** set Crop mode to a 3.5K / 3.3K preset and switch the uhd32 module off.

Keep a copy of the card's `ML` folder before installing anything.
