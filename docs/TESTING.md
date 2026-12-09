# Testing

A build goes to a card only after `camera/tools/run_tests.py --build` ends with `ALL TESTS OK`. On the camera, one menu
selection runs a test run, and its results are read from the log.

## PC tests (camera/tools)

| Test | What it checks |
| --- | --- |
| build | two builds byte for byte the same; no compiler warning beyond `warnings_baseline.txt` (Magic Lantern's own) |
| rec | the recorder's decisions on the real code of `mlv_lite.c`: frame memories on the camera's memory map, split captures |
| big281 | the 4 GB file limit per card on the real code of `mlv_lite.c` (exFAT, FAT32, a card wrongly taken for exFAT) |
| mod | the module's logic on the real code of `uhd32.c`: start screen, REC key, every test of the two runs, the stops |
| formats | no `%c` / `%%` / `%u` in the camera's print calls, GCC's argument check, screen message lengths |
| loglen* | no log line longer than the camera's 223 characters |
| sat, lean, log | the card test block, the lean picture during clips, the log writes |

The model tests cut the real functions out of the sources and compile them with stand-ins of the camera (Visual Studio's
C compiler; Windows). A bug found on the camera first gets a test case here, then the fix.

PC tools: `pc/colfix/test_colfix.py` (stripe correction; the cases on recorded clips are skipped without clips) and
`pc/offload/test_offload.py` (offload and CinemaDNG; needs a recorded clip, `UHD32_TEST_CLIPS`).

## The test runs on the camera (version 28.6)

Two menu entries in Movie → 4K RAW (UHD32): **Scene tests (T0 T4 T7 T5 T6)** and **Gradient tests (T1 T2 T3)**. Each
runs by itself (about 7 and 5 minutes); the screen says what runs and for how long, a menu opened during a run holds it.
Which tests a run makes is chosen in "Tests of the two runs".

### Before the start

- CF and SD in the camera, at least 4.7 GB free on each; a full battery; a tripod.
- Scene tests: a bright, detailed scene, your exposure set for it.
- Gradient tests: a monitor showing a full-screen grey gradient at maximum brightness, filling the frame, the lens
  **out of focus** on it. The run sets its own exposure (ISO 100, raised when the gradient is too dark) and gives yours back.
- No Magic Lantern power saving that turns LiveView off.

### The tests and what version 28.6 gave on the camera

| Test | Checks | Result (2026-12-08) |
| --- | --- | --- |
| T0 | a 4.5 GB file on each card, three pieces read back, deleted: may the cards hold files over 4 GB? | CF ok, SD ok (three runs) |
| T4 | a 60 s clip of the scene with your exposure | ISO 200: whole, 130.5 MiB/s; ISO 800: 192.9 MiB/s, stops after 1.5 s (memory full) |
| T7 | does Canon's contrast focus number come in the 4K preset? Read only | at rest 181 in 10 s; during clips 17 in 3.8 s |
| T5 | Canon's preview with crop_rec's values for all 2220 lines (mode 2): is the raw frame whole, also at /12? | 0 of 15 readings out of place at /16, 0 of 14 at /12 |
| T6 | 0xC0400400 4 → 5 for a few seconds: does the sensor's line take longer? | line 23 124 → 27 749 ns, frame 55 616 → 66 739 µs: it divides the sensor's clock |
| T1 | 10 s calibration clip of the gradient (stripe reference) | made at ISO 1600 (the monitor was dark); 36 frames, see T3 |
| T2 | three 5 s clips: time to recording with 10 / 4 / 2 frame periods of wait before the clock switch | 7.5 / 6.0 / 4.6 s; the switch worked with 2 |
| T3 | a 160 s clip, temperature before and after | not whole yet: at ISO 1600 the data are more than the cards write |

T5 and T6 come last in their run: either may leave the camera needing to be switched off and on (frozen over 2 min:
take the battery out). Everything is in `UHD32.LOG` from the line "===== uhd32 28.6, final test run, scene" (or
"gradient"); the verdicts are under "VERDICTS", one line per test.
