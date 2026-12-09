# How the Full 4K RAW mode works

The 5D Mark III reads 3840 × 2160 at 23.976 fps only when its sensor runs faster than Canon runs it, and the camera can
store that only with lossless compression on two cards at once. Each section below is one part of that chain, with
what was measured on the camera.

Camera: Canon EOS 5D Mark III, firmware 1.2.3. Magic Lantern: the crop_rec_4k branch as of 2024-03-27 (base tree in
[camera/README.md](../camera/README.md)). Frame period at 23.976 fps: 41.71 ms.

## 1. The sensor clock

- The sensor's clock comes from the clock block at 0xC0400000. Writing 0x1800 to 0xC0400028 and a divider word through
  GPClk1 (0xC0400088, then 0xC040008C = 1) changes it in software and can be undone (0x028 = 0xFB, 0x08C = 0, 0x088 = 0).
- Words tried on the camera: /16 0x0001080F (Canon's period), /15 0x0001070E, /14 0x0001070D, /13 0x0001060C,
  **/12 0x0001060B (32 MHz, the period × 12/16)**. Never below /12.
- **0x0001060F and 0x00010A0F turn the picture black until the camera is switched off: they must never be written.**
- `uhd32` switches to /12 at the start of a clip and back after it, with Canon's sensor gate and LiveView paused around
  the switch; the fast clock runs at most 3 minutes at a time.
- At /12 the sensor's 8 read-out channels drift apart: the picture gets a pattern of 8 columns (up to ±4.6 %). The PC
  converter corrects it (section 6).
- Changing the PLL (PLLS) is not a way to more speed: Canon's own code stops the RAM while it changes it.

## 2. The crop_rec preset

- Preset 15, "UHD 1:1 x5 (clock /12)", in crop_rec: a 1:1 read-out (every sensor pixel one image pixel) on Canon's x5
  zoom mode; raw frame 4000 × 2220 (14-bit in LiveView, 12-bit while recording).
- Recorded: 3840 × 2160 from column 152, row 60.
- Canon's own preview cannot follow 4000-pixel lines at /12: with crop_rec's preview values it holds the raw capture
  channel at lines 595.6 and 1624.2 and the rows 0-1624 land displaced. So the preview fix is off during clips, and the
  picture during a clip is the module's own (section 5).

## 3. Lossless compression and the split capture

- Canon's lossless JPEG encoder (the engine Magic Lantern's `silent` / `mlv_lite` use) takes, measured,
  5.038 ns a pixel + 0.231 µs a line + 128 µs a frame: **42.42 ms for a whole 3840 × 2160 frame, against a period of
  41.71 ms** - about 2 % too slow.
- So the frame is split: the encoder compresses the top **2096 rows**, and the capture channel writes the last **64 rows**
  raw (14-bit packed) into the frame memory behind a "ROW2" tag. A frame is then a JPEG plus raw rows; ordinary MLV tools
  cannot read it, `row2conv` can (section 6).
- Huffman table "U" instead of the encoder's default table: 6-11 % less data; a whole frame decoded on the camera
  matches the raw frame sample for sample.

## 4. Two cards

- `mlv_lite`'s card spanning writes the frames in turns to CF (thread 0) and SD (thread 1); the SD card runs with the
  `sd_uhs` overclock.
- Measured: CF alone 96-110 MiB/s; the shared DMA path of both cards has a ceiling of **184 MiB/s**, split evenly; as a
  pair with the picture on, **154 MiB/s**. A copy made by the processor during a clip halves both, so nothing is copied.
- While a clip records, `mlv_lite` stops the EDMAC transfers of Canon's LiveView and HD image buffers, which frees memory
  bandwidth.
- The 75 s clip: 124.8 MiB/s of video data, both cards changed to their next file at 4 GB.
- Canon's own movie writer keeps file sizes in 32 bits, so it never writes a file over 4 GB. Test T0 writes and reads back a
  4.5 GB file on each card: on exFAT both cards passed (three runs), and a card that passes records without the change of
  file at 4 GB until the camera is switched off.
- With the picture on, the pair has written up to 157-158 MiB/s. A failed SD write before 4 GB is written once more
  (Canon's read latch cleared first); on the camera one such write went through and the 30 s clip stayed whole.
- 12-bit lossless data grow with ISO, because noise compresses badly: on the same dark gradient 100.8 MiB/s at ISO 100 and
  184.6 MiB/s at ISO 1600; a bright scene 130.5 MiB/s at ISO 200 and 192.9 MiB/s at ISO 800. Above the pair's 157-158
  MiB/s a clip stops when the frame memories are full (about 1.5 s).

## 5. The `uhd32` module

- REC = start ("REC m:ss" on screen), REC again = stop. Clips end at 160 s and at 60 °C.
- Before a clip it checks LiveView x5, the preset, the frame period and the recorder; the top bar shows
  "4K READY" (green), "4K WAIT" (yellow) or "4K OFF" (red) with the reason.
- After power-on a start screen stands in for the picture until the preset is set up; the zoom key is locked at x5 in
  the preset (a zoom change there triggers a known crop_rec assert).
- During a clip: a lean picture made from the raw frame (one green sample per 4 × 2 screen pixels, grey, about 2 a second;
  measured cost 1.5 MiB/s of the card budget).
- A log (`UHD32.LOG`) and a journal of keys and states; a 10 s calibration clip of a gradient; two test runs of several
  tests each, one menu selection per run (version 28.6: T0-T7, [TESTING.md](TESTING.md)).
- Sound is off (`mlv_snd` holds two frame memories when on).

## 6. On the PC

- `row2conv` (C): finds every part of a clip on both cards, puts each frame together (JPEG rows + raw rows), encodes the
  whole frame again as one lossless JPEG in the layout of Canon's encoder, decodes it and compares every pixel, and writes
  one ordinary lossless MLV in frame order. Runs as several processes on ranges of frames (`--jobs`).
- Stripe correction (`colfix`): an 8-phase model of the read-out channels, a strength measured for every frame and a
  column table; on a gradient the pattern drops from 93.8 to 2.0 units at level 3391. The column table in
  `pc/colfix/ref` was measured on one camera.
- `offload`: waits for the cards, copies the clip parts with SHA-256 checks (it never writes to a card), converts every
  complete clip and writes CinemaDNG for DaVinci Resolve (frames' lossless JPEG kept as it is, 23.976 fps, time code of the
  camera clock).

## 7. Open questions

- What makes the analog chain jump every 1-2 s, and the faint wide bands.
- Which clock makes the encoder about 2 % too slow for a whole frame: + 1 on the lowest field of 8 clock block registers
  nobody writes changed nothing; the other fields are still to be tried. 0xC0400400 divides the sensor's read-out clock
  (test T6).
- Where the limit of ISO lies for 12-bit lossless on the two cards (between ISO 200 and 800), and whether a faster SD card
  raises the pair's 157-158 MiB/s.
- Canon's preview with values for all 2220 lines kept the raw frame whole at rest, also at /12 (test T5); whether that
  holds during a clip, for a colour picture, is not known yet. Canon's contrast focus data reach the 4K preset at rest and
  during clips (test T7), for a focus meter or a one-shot AF before REC. The 5D3 has no phase-detect AF in LiveView, so
  continuous AF during a clip is not a goal.
- HDMI with the 4K mode.

## About the code comments

The comments cite the entries of the project's lab notebook (E1-E133 experiments, H1-H85 hypotheses, version numbers);
the notebook itself is not part of this repository. Comments that quote "the user" quote the project owner's
instructions. Much of the code was written with an AI coding assistant, and every version was checked by the PC tests
in `camera/tools` and on the camera.
