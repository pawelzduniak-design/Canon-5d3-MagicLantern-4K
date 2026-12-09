/**
 * uhd32, version 9.0 - one minute of 3840x2160 raw video with the fast sensor clock (5D Mark III,
 * firmware 1.2.3).
 *
 * Version 10.0 (2026-12-04), after version 9.0 on the camera (two selections, eight clips; the write-up is
 * uhd32v9_wynik_z_aparatu.md). Where it differs from the text below, this paragraph is right:
 *   - what the camera showed: the early capture start works (the next capture is started 160 to 185 us after
 *     the end of the one before, the data begin 3.2 ms after it; no frame broken in 552). The clip with the
 *     divider 13 and the fitted table was whole both times. But every clip with the divider 12 ended on full
 *     memory within 1.7 s: while the processor copied the raw rows, each card wrote at about 39 MiB/s instead
 *     of 75 to 95 - with the copy at the lowest priority, and about the same whether the copy ran 56 % of the
 *     time (192 rows) or 93 % (256 rows). And with 192 rows the encoder's call still took 41.75 ms.
 *   - so nothing is copied any more: the recorder of this package lets the capture channel itself write the
 *     frame's last rows into the frame's slot (mlv_lite.c, split_...: the frame as two blocks of lines with a
 *     jump between them). Magic Lantern never sets a capture up so; this module first has the recorder try it
 *     while no clip is recorded, three passes (exp_pass), and checks where every byte went.
 *   - a run: that trial; then the divider 13, 12 bit, fitted table, 10 s, with 192 rows written by the capture;
 *     then the clip the run is for: divider 12, 12 bit, table, 192 such rows, 60 s; if that is not ok the same
 *     with 256 rows, then with 10 bit and 256 rows. If the trial is not exact, the first clip is as in version 9
 *     and the others are control clips: the place of the rows is kept in every frame and nobody writes them
 *     (no picture in those rows) - what the encoder and the cards do when the rows cost nothing.
 *
 * Version 9.0 (2026-12-03), after version 8.0 on the camera (three selections, six clips; the write-up is
 * uhd32v8_wynik_z_aparatu.md). Where it differs from the text below, this paragraph is right:
 *   - what the camera showed: the encoder takes the fitted Huffman table (4308 KiB a frame against 6782 with
 *     Canon's; 10 s with the divider 13 and 12 bit recorded whole at 93 MiB/s); the table does not make the
 *     encoder faster (44.0 ms a frame with the divider 12, a frame has 41.7); with 256 raw rows a frame is done in
 *     39.9 ms, but while the rows were copied the cards took a third of their usual rate and the recorder's
 *     memory was full after 14 frames; and the module of version 8 then left out the clip the run was for.
 *     The frame that came to the encoder as noise with the divider 12: Magic Lantern starts the capture of
 *     the next raw frame in its vsync call, 2.8 ms after the end of the readout while recording, and with the
 *     divider 12 the next frame's data begin 3.2 ms after that end; the one call that took longer started the
 *     capture 18.5 rows into the frame.
 *   - the recorder of this package can start the capture when "readout done" reaches the EVF state machine,
 *     before Canon's handler of it (mlv_lite.c, arm9_...). This module asks for that in every clip, and logs
 *     the times ("capture start", "va" lines).
 *   - the copy of the raw rows runs at the lowest priority (0x1F, was 0x1B), the recorder notes every write to
 *     a card ("wr" lines), and the camera's tasks are listed with their priorities before the first clip.
 *   - a run (one selection): 1. the divider 13, 12 bit, fitted table, 10 s (as in version 8, now with the early
 *     capture start); 2. the divider 12, 12 bit, fitted table, 192 raw rows, 60 s: what the run is for;
 *     3. if that one is not ok: the same with 256 raw rows; 4. if that one is not ok either: with 10 bit and
 *     192 rows. The module no longer works out a number of rows and no longer leaves a clip out because of an
 *     estimate; a clip is left out only when the camera is not as it should be after the one before (LiveView
 *     not back, clock registers, card error). If clip 1 is not ok, the clips after it are recorded with the
 *     capture started in the vsync call, as in version 8.
 *   - the clips of versions 7 and 8 stay on the list for "UHD32 start at".
 *
 * Version 8.0 (2026-12-03), after version 7.0 on the camera (one selection, four clips; the write-up is
 * uhd32v7_wynik_z_aparatu.md). Where it differs from the text below, this paragraph is right:
 *   - what the camera showed: with the preview fix off the raw frame is whole with the dividers 13 and 12;
 *     60 s with the divider 13 and 10 bit were recorded whole (1328 frames); 12 bit with the divider 13 makes
 *     146 MiB/s and the cards took about 133; with the divider 12 the compressor (43.9 ms a frame) is slower
 *     than the frames come (41.76 ms), and the sixth frame came to the encoder as noise (22.5 MB out) while
 *     the seventh is, pixel for pixel, the fifth: the capture of the raw frame had stopped.
 *   - a run now starts with the clips that were never reached: the divider 13 with the fitted table (10 s),
 *     the divider 13 with the table and raw rows (10 s), the divider 12 with the table and raw rows (60 s, the
 *     aim), and, if the recorder does not keep up with that one, the same with 10 bit. The clips with Canon's
 *     table are still there for "UHD32 start at", and so is the divider 12 with the table alone.
 *   - if the encoder does not take the fitted table (the clip with it is not ok, with LiveView and the clock
 *     registers as they should be), the clips with raw rows are recorded with Canon's table: they will not
 *     fit the cards, but their first frames say what the copy of the rows takes and whether the capture holds.
 *   - after every clip: where the capture of the raw frame stood at each of the recorder's vsync calls and at
 *     the start and the end of each compression (the recorder of this package keeps the last 48 of each).
 *
 * Version 7.0 (2026-12-03), after version 6.0 on the camera (three selections, every clip ended within three
 * frames; the write-up is uhd32v6_wynik_z_aparatu.md). Where it differs from the text below, this paragraph
 * is right:
 *   - "UHD32 preview fix" is OFF unless the menu says otherwise, and off during every run whatever the menu
 *     says. Measured on the camera: with crop_rec's values in Canon's preview path (0xC0F38024, 0xC0F383D4,
 *     0xC0F383DC) the rows 0 to 1624 of the raw frame lie displaced by a few bytes in memory, differently from
 *     frame to frame; with Canon's own values every reading was right (43 of 43, 42 of 42, 44 of 44). The
 *     frames of the clips show the same band. A run that finds the fix on switches it off, has LiveView set
 *     up anew, and puts it back at its end.
 *   - a frame the recorder did not take: which error it was, the output size the encoder reported, the first
 *     word of its output, which of the two full-size buffers the frame was in (the recorder and the compressor
 *     of this package keep them; version 6 only counted such frames).
 *   - the recorder of this package writes the raw rows through the write buffer instead of past it (on the
 *     camera the copy of 256 rows took 60 ms; the estimate was 21 ms).
 *
 * Version 6.0 (2026-12-03), after version 5.0 on the camera (eight selections, no clip; the write-up is
 * uhd32v5_wynik_z_aparatu.md). Where it differs from the text below, this paragraph is right:
 *   - nothing this module reads from the raw frame stops a clip or locks the entry any more. On the camera
 *     its reading was wrong before the fast clock was on (dark columns at 7534 to 7785 instead of 2047), and
 *     four of the eight selections ended on that reading. The only lock left: clock registers not back.
 *   - what is in the raw frame's memory is measured and saved instead: the registers that scale the raw data
 *     (raw type, digital gain, ISO push), the first words of a row as they are, a scan that says at which byte
 *     offset the dark columns read as dark columns (three bands of rows, 2 s), and the whole frame memory
 *     written to the CF card (U6_N.RAW with the normal clock, U6_13.RAW and U6_12.RAW with the fast one).
 *   - the recorder of this package takes its memory again after a start it refused, says why it refused, and
 *     starts a clip of this module without a new detection of the raw frame (mlv_lite_test.h).
 *   - "raw frame 0x0" after power-on: the recorder is asked to free its memory, LiveView is set up anew (the
 *     raw frame of this preset needs 41 MB of its own and got none), and the recorder takes memory again.
 *   - when no clip of the run is ok, a clip of 5 s with the normal clock is recorded at the end.
 *   - last of all, and only if the scan found the frame misread: the same scan with crop_rec's preview
 *     registers off, and then with Magic Lantern's overlays off as well.
 *   - the package sets the recorder to 14-bit lossless: its 12-bit format scales the raw data with the
 *     camera's digital gain wherever the frame is small enough (zoom x1), and does not put the gain register
 *     back when it stops (raw.c, raw_lv_vsync).
 *
 * uhd32, version 5.0:
 *
 * Version 5.0 (2026-12-03; version 4.0 never ran on the camera). What it adds to version 4.0, described in
 * the next paragraph: "raw rows". By the figures so far the encoder needs 43.7 ms for a frame of 2160 rows
 * and a frame at 23.97 fps has 41.7 ms. So the last rows of every frame are not given to the encoder: the
 * recorder of this package (mlv_lite.c, rows_task) copies them as they are while the encoder compresses the
 * rows above them. A raw row is three times the bytes of a compressed one; the fitted Huffman table is what
 * makes room for that on the cards. In the file such a frame is: the rows that were copied (in the padding
 * the VIDF header counts in frameSpace), then a lossless JPEG that is that many rows less high. The frame is
 * 3840x2160 all the same; it has to be put together on the PC (tools/rows_join.py).
 *   - after the clips of version 4.0, and only if the divider 12 with the fitted table was too slow (or the
 *     divider 13 with it already):
 *       divider 13, 12 bit, 10 s, fitted table, raw rows - does the recorder make such frames at all, and how
 *         long do the encoder and the copy take;
 *       and if that clip is ok: divider 12, 12 bit, 60 s, fitted table, raw rows - 3840x2160 at 23.97 fps.
 *       Either of the two is recorded once more if the recorder did not keep up and the figures of that clip
 *       ask for another number of rows (the first number is worked out with a guess for the copy's speed).
 *   - how many rows: rows_pick.h, from the compression time of the clips before (divider 12) and, once it
 *     has been measured, the time of the copy.
 *
 * uhd32, version 4.0:
 *
 * Version 4.0 (2026-12-03; version 3.0 never ran on the camera). Where it differs from the text below,
 * this paragraph is right:
 *   - Canon's own live picture: crop_rec's values for Canon's preview path are ON as delivered ("UHD32
 *     preview fix"), and they stay on while the clips are recorded. With an HDMI monitor Magic Lantern's
 *     own live picture does not run at all (tweaks.c, display_filter_enabled), so Canon's is the only one
 *     there is. A third setting, "ON, middle", tells the path all 2220 lines and shows the very middle.
 *   - after the list of version 3 (divider 13: 12 bit, the same without Magic Lantern's live picture, 10 bit,
 *     8 bit; the next one only after a clip the recorder did not keep up with) the run goes on - whether a
 *     clip of the list was recorded whole or the recorder kept up with none - with three more clips:
 *       divider 12 (23.97 fps), 12 bit, Canon's table. By the figures so far the compressor is 2 ms a frame
 *         too slow for it, so it is expected to end after about a second: it shows whether the sensor
 *         read-out works at 32 MHz in this mode, and what the compressor does then;
 *       divider 13, 12 bit, 10 s, with a Huffman table fitted to the picture in the encoder. Canon's table
 *         is made for 14-bit noise. huf_fit.h says how the table is made, and what it keeps to so that no
 *         frame can outgrow the recorder's memory for a frame;
 *       and if that clip is ok: divider 12, 12 bit, 60 s, with the fitted table - the clip all this is for.
 *   - the encoder is timed stage by stage for 16 frames of every clip, and for the test compressions the
 *     recorder makes while idle (mlv_lite of this package: lossless_test.h). Only the microsecond counter
 *     and two EDMAC address registers are read for that.
 *
 * uhd32, version 3.0:
 *
 * Version 3.0, after version 2.0 on the camera (2026-12-03: seven selections, no clip; the text below
 * this paragraph is the description of 2.0, and where the two differ, this paragraph is right):
 *   - the clips, in this order: divider 13 (22.13 fps) at 12 bit with Magic Lantern's live picture on
 *     while recording; the same with it off; 10 bit; 8 bit. The next one only after a clip that was too
 *     slow, as before. The two clips with the divider 12 (23.97 fps; 12 bit, 8 bit) are the last two of
 *     the list and are only reached with "UHD32 start at": by the figures of both camera runs (a frame is
 *     compressed in 43.5 to 44.4 ms) the recorder cannot keep up with a frame every 41.7 ms.
 *   - a dark picture no longer keeps a clip from being recorded (on the camera the test refused twice for
 *     that, with a screen on which the picture could not be seen); the checks for a lost picture are left
 *     out in such a clip, and the log says so.
 *   - the module asks for the raw stream itself (raw_lv_request) for the time of a run, and when the
 *     recorder does not report the recording size (on the camera: 0x0 for two minutes after LiveView had
 *     been switched on, cause not found), it logs the state of the raw stream, has the description of the
 *     raw frame renewed, sets LiveView up anew and waits once more.
 *   - Canon's preview registers are left alone unless "UHD32 preview fix" is switched ON by hand; the
 *     live picture in this preset is Magic Lantern's own (drawn from the raw frame), which needs Global
 *     Draw ON - the package of versions 1 and 2 had it OFF, and so the screen showed Canon's picture,
 *     which is black with stripes when the lines have 4000 pixels.
 *
 * uhd32, version 2.0 - one minute of 3840x2160 raw video at 23.97 fps with the sensor clock at
 * 32 MHz (5D Mark III, firmware 1.2.3).
 *
 * What it builds on:
 *   - the module clk28 on the camera (2026-12-01 / 12-02): with 0xC0400028 = 0x1800 the sensor timing runs
 *     from the clock output GPClk1 (0xC0400088 = divider word, 0xC040008C = 1); the word 0x0001060B
 *     (divider 12) gives 384 / 12 = 32 MHz instead of 24 MHz, every frame takes 12/16 of its time, and
 *     writing 0xFB / 0 / 0 puts everything back; the word 0x0001060C (divider 13) likewise, with 13/16.
 *     All of that in 1080p (3x3) LiveView, for 3.7 s at most.
 *   - version 1.0 of this module on the camera (2026-12-02), with the normal clock only: the crop_rec
 *     preset "UHD 1:1 x5 (clock /12)" (x5 zoom, raw window 4000 x 2220, frame timers 555 x 2405) records
 *     complete, clean clips of 3840x2160 at 17.98 fps. At 12 bit the lossless compression of one frame
 *     took 43.7 ms, a frame had 6.6 MiB, and the cards took 152 MiB/s. With the divider 12 a frame has
 *     41.7 ms and 12 bit makes 159 MiB/s: by these figures neither the compression nor the cards keep
 *     up. Whether the compression is faster with fewer bits is not known; the frames get smaller by a
 *     tenth to a fifth only (the camera's Huffman table is made for 14 bit). After each clip LiveView
 *     came back with a frame period of 60427 us instead of 55616 us (cause not known), and that ended
 *     the run. Canon's live picture is black in this preset.
 * What is new here, and never run before: the fast clock in the 1:1 (x5) read-out, for a minute, while
 * mlv_lite records.
 *
 * Debug menu, entry "UHD32: 1 min 4K at /12". One run:
 *   1. checks, nothing is written: LiveView in movie mode, RAW video on and idle, this build of
 *      mlv_lite and crop_rec, the UHD preset selected and active in x5 zoom, lossless, clock registers
 *      0x10 / 0xFB / 0 / 0, frame window and timers of the preset, frame period 55616 us, card spanning on
 *      and both cards there with room, a picture that is not black.
 *   2. clips of 60 s of 3840x2160 with the fast clock, until one is recorded undamaged: with the
 *      divider 12 (23.97 fps, 1439 frames) at 12 bit and at 8 bit (the smallest frames: if the recorder
 *      does not keep up with these either, it will not with 10 or 9 bit); then with the divider 13
 *      (22.13 fps, 1328 frames; a frame then has 45.2 ms) at 12, 10, 9 and 8 bit. The next one is tried
 *      only after a clip that was spoilt by the recorder not keeping up and by nothing else: a frame
 *      compressed too late (the clip is ended there and then), or the recorder's memory full. The bit
 *      depth is set through crop_rec's "Bitdepth" and put back at the end. The entry "UHD32 start at"
 *      says which clip of this list a run starts with.
 *      Each clip: GPClk1 on (the divider word, 0xC040008C = 1), read back, 10 frames; 0xC0400028 =
 *      0x1800, read back; 24 frame periods in a row at 41712 us (divider 13: 45188 us); picture still
 *      there; then the recorder is started and watched.
 *   3. after each clip LiveView has to be back with the normal clock. If everything is, but for the frame
 *      period, the frame registers are logged and LiveView is set up anew once: zoom x1 and back, which
 *      is what crop_rec does every time the menu is closed. If the frame period is still another after
 *      a clip that was too slow, the run ends, "UHD32 start at" is set to the next clip, and the screen
 *      asks for the camera to be switched off and on (Magic Lantern saves the setting then).
 * The run ends at the first clip that is not as expected for any other reason.
 *
 * Putting the clock back (0xC0400028 = 0xFB, only while LiveView is on and the register does not read
 * 0; 0xC040008C = 0; 0xC0400088 = 0). At the end of every clip mlv_lite pauses LiveView, and Canon's
 * LiveView shutdown and restart have to run with the clock Canon knows:
 *   - a clip that is complete (or is ended for a frame compressed too late, or reached its time
 *     limit, or the entry was selected again): this
 *     module's task asks the recorder to stop, waits 50 ms for the frame being read out, and puts the
 *     clock back; the recorder pauses LiveView two frames after the stop request at the earliest;
 *   - at once, from this module's task: no frame for 150 ms, picture lost, 0xC0400028 changed by
 *     somebody else, LiveView, zoom or movie mode left, camera switched off, the recorder not starting;
 *     and Magic Lantern's menu opened before the recorder says "recording" (when that menu is closed
 *     again, crop_rec sets LiveView up anew by changing the zoom, and it only holds back from that
 *     while a clip is being recorded);
 *   - a clip the recorder ends itself (memory full, write error): this build of mlv_lite calls this
 *     module right before it pauses LiveView (mlv_lite_set_lv_pause_hook), and the clock is put back
 *     there, in the recorder's task. That call also waits until the normal clock has run for 180 ms.
 *   0xC0400028 never holds 0x1800 for more than 100 s.
 * Register writes of a run, and no others: 0xC0400088 = 0x0001060B (or 0x0001060C), 0xC040008C = 1,
 * 0xC0400028 = 0x1800, 0xC0400028 = 0xFB, 0xC040008C = 0, 0xC0400088 = 0 (once per clip; a register
 * that does not read its normal value afterwards gets its write-back up to two more times). Besides,
 * the module asks Magic Lantern for zoom x1 / x5 (see 3.), and sets two variables of other modules:
 * crop_rec's bit depth setting and its switch for the preview registers (below).
 *
 * Canon's live picture. crop_rec of this package can write three registers of Canon's preview path for
 * this preset (crop_rec.c, uhd32_preview_regs): the line length that path counts with, and the place of
 * the cut-out it shows. The values are worked out, not tried. The entry "UHD32 preview fix" says when:
 * OFF, ON, or "After test" (as delivered): off until a run that got as far as the fast clock has ended,
 * then switched on, and LiveView has to go on as without it - frames at the same period, the raw data
 * still a picture. If it does, the entry becomes ON, else OFF. During the clips of every run the fix is
 * off, so that they are recorded with Canon's own values in those registers, as in version 1.0.
 *
 * A lost picture (raw data of the middle of the frame at the dark level) is reported and locks the
 * entry until the camera has been switched off and on.
 *
 * Everything is written to UHD32.LOG (appended), never while a clip is being recorded.
 */

#include <module.h>
#include <dryos.h>
#include <property.h>
#include <propvalues.h>
#include <bmp.h>
#include <menu.h>
#include <config.h>
#include <fio-ml.h>
#include <string.h>
#include <util.h>
#include <timer.h>
#include <raw.h>
#include <lens.h>
#include <zebra.h>
#include <vram.h>                      /* version 28.1 (T5): get_yuv422_vram */
#include "mlv_lite_status.h"
#include "mlv_lite_test.h"
#include "lossless_test.h"
#include "lvinfo.h"                   /* version 27 (C1) */

#define VERSION         "28.6"

/* ---- registers ---- */
#define GATE_REG        0xC0400028      /* sensor clock switch */
#define GATE_NORMAL     0xFB
#define GATE_TEST       0x1800          /* sensor timing from GPClk1 */
#define GP1_DIV_REG     0xC0400088      /* GPClk1: divider word */
#define GP1_EN_REG      0xC040008C      /* GPClk1: on / off */
/* GPClk1 divider words, the ones of clk28 tests 6 and 5: 384 MHz / 12 = 32 MHz, 384 MHz / 13 = 29.54 MHz.
   Frame period with them: 555 x 2405 ticks (41711.7 us, 45187.7 us). Frames: 60 s. */
#define N_DIVS          3
#define DIV_NORMAL      2               /* the normal clock: 24 MHz = 384 MHz / 16; no register is written for it */
static const int      div_n[N_DIVS]      = { 12, 13, 16 };
static const uint32_t div_word[N_DIVS]   = { 0x0001060B, 0x0001060C, 0 };
static const int      div_period[N_DIVS] = { 41712, 45188, 55616 };
static const int      div_fps[N_DIVS]    = { 23974, 22130, 17981 };  /* x1000 */
static const int      div_frames[N_DIVS] = { 1439, 1328, 1079 };
#define REF_SECONDS     5               /* the clip with the normal clock */
static uint32_t gp1_word = 0;           /* the divider word of the clip in hand */
#define REG_7C          0xC040007C      /* read only here; must hold the boot loader's value */
#define REG_7C_NORMAL   0x10
#define US_TIMER_REG    0xC0242014      /* 20-bit microsecond counter; read only */
#define US_MASK         0xFFFFF

/* What the preset leaves in Canon's memory copy of the frame registers (shamem_read does not read
   the hardware): the raw window and the frame timers, each stored as value - 1. */
#define WINDOW_REG      0xC0F06804
#define WINDOW_UHD      0x08AE020B      /* last line 2222, last column unit 523 */
#define TIMER_A_REG     0xC0F06008
#define TIMER_A_UHD     0x022A022A      /* 555 - 1, stored twice */
#define TIMER_B_REG     0xC0F06014
#define TIMER_B_UHD     0x0964          /* 2405 - 1, low 16 bits */

#define RAW_W           4000            /* raw frame of the preset */
#define RAW_H           2220
#define RES_X           3840            /* what is recorded */
#define RES_Y           2160

#define PERIOD_24       55616           /* us: 555 x 2405 ticks at 24 MHz (55615.6) */

/* Canon's preview path: the registers crop_rec of this package writes for the preset, and its value for the first */
#define PREV_SIZE_REG   0xC0F38024
#define PREV_POS1_REG   0xC0F383D4
#define PREV_POS2_REG   0xC0F383DC
#define PREV_SIZE_OURS  0x056303E7

/* ---- the run ---- */
#define GP_FRAMES       10              /* GPClk1 on, 0xC0400028 untouched */
#define SETTLE_FRAMES   12              /* frame periods in a row that have to be right after the switch (27.6: 24 -> 12,
                                           0.5 s of the REC key's wait; a check only) */
#define READY_FRAMES    12              /* the same before a clip, with the normal clock (27.6: 30 -> 12, 1 s) */
#define PERIOD_TOL      3               /* per 1000: limit for the mean of such a row */
#define CLIP_TOL        5               /* per 1000: limit for the mean frame period of a whole clip */
#define SHORT_TOL       20              /* per 1000: the same for a clip of fewer than 300 frames */
#define STALL_MS        150             /* no frame for this long with the fast clock: write back at once */
#define SETTLE_MS       180             /* the normal clock runs this long (three frame periods and a bit) before LiveView is paused */
#define LAST_FRAME_MS   50              /* from the stop request to the write-back: the frame being read out is complete */
#define READY_LIMIT_MS  15000
#define SETTLE_LIMIT_MS 3000
#define START_LIMIT_MS  8000            /* from the start request to "recording" */
#define FINISH_LIMIT_MS 120000          /* from the end of a clip to "idle" (the buffer is written out) */
#define FAST_LIMIT_MS   180000          /* 0xC0400028 never holds 0x1800 longer than this (version 26, the user 2026-12-06:
                                           3 min, with the camera temperature logged every second; was 100 s) */
#define TEMP_C(t)       ((int) (t) * 60 / 100 - 65)     /* version 26: EFIC_CELSIUS of platform/5D3.123/consts.h */
#define TEMP_STOP_C     60              /* version 26: a clip ends at this camera temperature (Magic Lantern shows it red
                                           from 60, orange from 50: src/lens.c, temp_update) */
extern int efic_temp;                   /* src/propvalues.c: PROP_EFIC_TEMP, raw units */
#define MIN_SIGNAL      100             /* raw units above the dark border: less is "too dark to tell a lost picture" */
#define CF_MIN_MB       11000           /* version 25: a run puts about 9.7 GB on each card (60 s, 20 s, the card test, the control clip; was 5000) */
#define SD_MIN_MB       11000
#define LOG_FILE        "UHD32.LOG"
#define OUT_SIZE        40960           /* version 6: the scans are kept in memory until the clip they belong to has ended */

extern WEAK_FUNC(ret_0) int crop_rec_uhd32_state(void);    /* crop_rec.c of this build; 0 without it */

/* crop_rec's "Bitdepth" setting (1 = 8 bit, 2 = 9, 3 = 10, 4 = 12; 0 = 14); the same declaration as in
   mlv_lite.c. Without crop_rec this is a variable of no effect; that case is refused before it is used. */
static int no_bitdepth = 0;
extern int WEAK_FUNC(no_bitdepth) bitdepth;

/* crop_rec's switch for its writes to Canon's preview path in this preset (1 = on). Without this build
   of crop_rec it is a variable of no effect. */
static int no_preview = 0;
extern int WEAK_FUNC(no_preview) crop_rec_uhd32_preview;

/* the menu entry "UHD32 preview fix": what crop_rec writes to Canon's preview path in this preset */
#define PREVIEW_OFF     0               /* nothing: Canon's own values (on the camera: a black screen with stripes) */
#define PREVIEW_ON      1               /* lines of 4000 pixels, 1380 of them; the cut-out shown: lines 544 to 1336 */
#define PREVIEW_MIDDLE  2               /* all 2220 lines; the cut-out in the very middle (lines 744 to 1536): untried by anybody */
/* Version 7: OFF unless the menu says otherwise. On the camera (2026-12-03, version 6) PREVIEW_ON left the rows
   0 to 1624 of the raw frame displaced by a few bytes in memory; see run_fix_off. */
static CONFIG_INT("uhd32.preview", preview_fix, PREVIEW_OFF);

static int preview_applied = -1;        /* version 25.1: the setting crop_rec was told last */
static void preview_apply(void)
{
    crop_rec_uhd32_preview = preview_fix == PREVIEW_MIDDLE ? 2 : preview_fix == PREVIEW_ON ? 1 : 0;
    preview_applied = preview_fix;
}

extern void set_lv_zoom(int zoom);

#define N_DEPTHS        4
static const int depth_set[N_DEPTHS]  = {  4,  3, 2, 1 };
static const int depth_bits[N_DEPTHS] = { 12, 10, 9, 8 };

/* The clips of a run, in this order (index into div_... and depth_...; noview: Magic Lantern's live
   picture is off while the clip is recorded). A run goes down the list as far as N_AUTO clips; the ones
   after that (divider 12) are only reached when "UHD32 start at" names them. */
struct rung
{
    int dv, depth, noview, table;       /* table: with a Huffman table fitted to the picture */
    int rows;                           /* raw rows: the last rows of every frame copied instead of compressed */
};
#define N_RUNGS         10
#define N_AUTO          4
static const struct rung ladder[N_RUNGS] = { { 1, 0, 0, 0, 0 }, { 1, 0, 1, 0, 0 }, { 1, 1, 1, 0, 0 }, { 1, 3, 1, 0, 0 }, { 0, 0, 1, 0, 0 },
                                             { 1, 0, 1, 1, 0 }, { 0, 0, 1, 1, 0 }, { 1, 0, 1, 1, 1 }, { 0, 0, 1, 1, 1 },
                                             { 0, 1, 1, 1, 1 } };
/* Version 4: after the list (0 ... N_AUTO - 1) the run goes on with these three, the last only after the
   second is ok. (The clip "/12 8 bit" of version 3 is gone: on the camera the compression took the same time
   at every bit depth.) */
#define RUNG_12         4               /* divider 12, 12 bit */
#define RUNG_TABLE      5               /* divider 13, 12 bit, fitted Huffman table, TABLE_SECONDS */
#define RUNG_12T        6               /* divider 12, 12 bit, fitted Huffman table */
/* Version 5: and, when the last of these was too slow, with raw rows: */
#define RUNG_ROWS       7               /* divider 13, 12 bit, fitted table, raw rows, TABLE_SECONDS */
#define RUNG_12R        8               /* divider 12, 12 bit, fitted table, raw rows */
                                        /* (either of these two a second time with another number of rows, if the recorder
                                           did not keep up and the figures of the clip ask for another) */
/* Version 8: and, when the recorder did not keep up with that one: */
#define RUNG_12R10      9               /* divider 12, 10 bit, fitted table, raw rows */
#define RUNG_V12        N_RUNGS         /* "UHD32 start at" only: the series of version 12 (uhd32_task) */
#define N_CLIPS         (N_RUNGS + 2)   /* more than a run can have (version 8: 1, then 2, 2 and 2) */
#define TABLE_SECONDS   10              /* the clips RUNG_TABLE and RUNG_ROWS */
#define PROBE_FRAMES    16              /* compressions of a clip that are timed stage by stage */

/* Magic Lantern's overlays, and with them its live picture drawn from the raw frame, off and on again
   (zebra.c: a counter; every "off" needs its "on"). */
static int view_is_off = 0;
static int v15_whole = 0;       /* version 15: step 1 of the series (live picture on) was recorded whole */
static void view_off(void)
{
    if (!view_is_off)
    {
        view_is_off = 1;
        idle_globaldraw_dis();
    }
}
static void view_on(void)
{
    if (view_is_off)
    {
        view_is_off = 0;
        idle_globaldraw_en();
    }
}
static int raw_asked = 0;               /* this module has asked for the raw stream (raw_lv_request) */

/* the menu entry "UHD32 start at": the clip of that list a run starts with */
/* Version 8: a run starts at the fitted table. The clips before it on the list (Canon's table) were recorded
   on the camera on 2026-12-03; they are reached when this setting names them. */
static CONFIG_INT("uhd32.start12", start_at, RUNG_V12);

/* version 25 (handover/BUILD_ORDER_v25.md, H58): the menu entry "UHD32 picture after power-on". With the preview fix
   on (uhd32.preview), Magic Lantern's own picture in the UHD preset is drawn from a raw frame whose lines 0 to 1624 the
   fix has displaced: noise on the upper 71 % of the screen until a run takes the fix off (handover/EXPERIMENTS.md E66,
   E91). With the fix off from power-on Magic Lantern draws nothing at all (E69). So: once after power-on, when the
   picture is there, this module takes the fix off and sets LiveView up anew - the same step a run makes at its start -
   and a run no longer puts the fix back at its end. */
static CONFIG_INT("uhd32.pic_on", pic_on, 1);
/* version 27 (A6): 26.1 held Magic Lantern's picture back until the power-on step (no stripes); the one crash of that
   session came 9 s after power-on (H67, not proven): OFF by default until the journal says more.
   Version 27.6: the start screen (a black page while the 4K picture is set up), ON by default - the user, 2026-12-08:
   the stripes and zoom jumps "spoil the experience badly"; against H67 Magic Lantern draws again only after LiveView has
   been quiet for a second */
static CONFIG_INT("uhd32.pic_hold", pic_hold_on, 1);
/* version 27 (A4, C1, C3): the zoom key in the UHD preset */
static CONFIG_INT("uhd32.zoom_lock", zoom_lock, 1);
static volatile int pic_state = 0;      /* 0 waiting, 1 done, 2 not wanted (the fix is off or the entry is OFF), 3 gave up */
static volatile int pic_busy = 0;       /* the step is being made (pic_task) */

/* ---- small helpers ---- */

/* copy a text, turning spaces into line breaks so that no line is longer than `width` characters
   (NotifyBox keeps 98 characters and a line has 670 pixels, about 40 characters) */
#define SCREEN_LINE     38
static void wrap(char * dst, int size, const char * s, int width)
{
    int pos = 0, col = 0, space = -1;
    while (*s && pos < size - 1)
    {
        if (*s == ' ')
        {
            space = pos;
        }
        dst[pos++] = *s++;
        col++;
        if (col > width && space >= 0)
        {
            dst[space] = '\n';
            col = pos - space - 1;
            space = -1;
        }
    }
    dst[pos] = 0;
}

/* version 24.6: the SD driver's read latch (handover/EXPERIMENTS.md E29; pc/mlusb/cam.py, sd_latch / sd_unlatch).
   With the SD overclock on, a block read from the SD card fails now and then (never wrong data); Canon's sdReadBlk
   then sets sd_device[1] + 0x50 and refuses every later read, also those a new file or an append needs: no log
   write and no new clip file on the SD card until the camera is switched off (camera 2026-12-06, three runs).
   Writing 0 to that RAM word lets the driver set the card up again at the next access (+0x4c is 1 by then). */
#define SD_DEVICE       0x39960         /* platform/5D3.123/stubs.S:240 */
#define SD_READ_BLK     0xFF6BC848      /* the structure's first word in this firmware */
static int sd_cleared = 0;              /* times the read latch was found up and cleared, since the module was loaded */
static int sd_cleared_log = 0;          /* ... of them before or after a log write */

/* the SD device structure, or 0 when this is not the driver of 5D3 1.2.3 */
static uint32_t sd_dev(void)
{
    uint32_t dev = MEM(SD_DEVICE + 4);
    if (dev <= 0x1000 || dev >= 0x2000000 || (dev & 3) || MEM(dev) != SD_READ_BLK)
    {
        return 0;
    }
    return dev;
}

/* a word of the structure (0x50 read error, 0x54 write error, 0x4c set the card up again); -1: not this driver */
static int sd_flag(int off)
{
    uint32_t dev = sd_dev();
    return dev ? (int) MEM(dev + off) : -1;
}

/* 1 when the read latch was up and has been cleared */
static int sd_unlatch(void)
{
    uint32_t dev = sd_dev();
    if (dev && MEM(dev + 0x50))
    {
        MEM(dev + 0x50) = 0;
        sd_cleared++;
        return 1;
    }
    return 0;
}

static char out[OUT_SIZE];
static int out_pos = 0;
static int out_lost = 0;                /* characters that did not fit */

static void out_str(const char * s)
{
    while (*s)
    {
        if (out_pos < OUT_SIZE - 1)
        {
            out[out_pos++] = *s;
        }
        else
        {
            out_lost++;
        }
        s++;
    }
}

#define LOG(...) do { char l_[224]; snprintf(l_, sizeof(l_), __VA_ARGS__); out_str(l_); } while (0)

/* version 24.5: log writes */
#define LOG_FILE_CF     "A:/UHD32CF.LOG"
static int out_writes = 0;              /* asked for since the module was loaded */
static int out_fail = 0;                /* ... that did not return the size asked for, or whose end did not read back */
static int out_fail_at = 0;             /* the first of them: which write, */
static int out_fail_ret = 0;            /* what it returned */
static int out_fail_len = 0;            /* and what was asked for */
static int out_cf = 0;                  /* writes kept in LOG_FILE_CF */
static int out_again = 0;               /* version 24.6: writes that went through at the second try, the latch cleared */

/* 1 when the log file's last bytes read back as the last bytes of out[0 .. len) */
static int out_reads_back(int len)
{
    char back[16];
    uint32_t size = 0;
    int n = len < (int) sizeof(back) ? len : (int) sizeof(back);
    int got;
    FILE * f;
    if (FIO_GetFileSize(LOG_FILE, &size) != 0 || size < (uint32_t) n)
    {
        return 0;
    }
    f = FIO_OpenFile(LOG_FILE, O_RDONLY | O_SYNC);
    if (!f)
    {
        return 0;
    }
    FIO_SeekSkipFile(f, size - n, SEEK_SET);
    got = FIO_ReadFile(f, back, n);
    FIO_CloseFile(f);
    return got == n && memcmp(back, out + len - n, n) == 0;
}

/* To the card, but only while the recorder is idle (it has the cards to itself from the start of a
   clip until the last frame is saved). What cannot be written now stays here for the next call. */
static void out_flush(void)
{
    struct mlv_lite_status st;
    memset(&st, 0, sizeof(st));
    st.size = sizeof(st);
    if (mlv_lite_get_status(&st) && st.state != 0)
    {
        return;
    }
    if (out_pos)
    {
        FILE * f;
        int done = -1;
        if (sd_unlatch())
        {
            sd_cleared_log++;           /* version 24.6: the driver's read latch was up before this write */
        }
        f = FIO_CreateFileOrAppend(LOG_FILE);
        if (f)
        {
            done = FIO_WriteFile(f, out, out_pos);
            FIO_CloseFile(f);
        }
        if ((done != out_pos || !out_reads_back(out_pos)) && sd_unlatch())
        {
            /* version 24.6: the latch came up in this write: once more, the driver sets the card up again */
            sd_cleared_log++;
            done = -1;
            f = FIO_CreateFileOrAppend(LOG_FILE);
            if (f)
            {
                done = FIO_WriteFile(f, out, out_pos);
                FIO_CloseFile(f);
            }
            if (done == out_pos && out_reads_back(out_pos))
            {
                out_again++;
            }
        }
        /* version 24.5 (camera 2026-12-06: the last 42 KB and 185 KB of two runs' logs are not on the SD card: the
           file's length grew, its valid length did not): what the card did not take, or what does not read back,
           is kept in a file on the CF card */
        out_writes++;
        if (done != out_pos || !out_reads_back(out_pos))
        {
            FILE * g;
            if (!out_fail)
            {
                out_fail_at = out_writes;
                out_fail_ret = done;
                out_fail_len = out_pos;
            }
            out_fail++;
            g = FIO_CreateFileOrAppend(LOG_FILE_CF);
            if (g)
            {
                if (out_fail == 1)
                {
                    char head[160];
                    snprintf(head, sizeof(head), "\n===== uhd32 %s: log writes the SD card did not keep; the first: write %d, returned %d of %d bytes =====\n",
                        VERSION, out_fail_at, out_fail_ret, out_fail_len);
                    FIO_WriteFile(g, head, strlen(head));
                }
                FIO_WriteFile(g, out, out_pos);
                FIO_CloseFile(g);
                out_cf++;
            }
        }
        out_pos = 0;
    }
}

/* ---- what ended a clip ---- */
#define E_NONE          0
#define E_DONE          1               /* all frames, stopped by this module */
#define E_RECORDER      2               /* the recorder ended it itself */
#define E_STALL         3               /* no frame for 150 ms */
#define E_GATE          4               /* 0xC0400028 no longer 0x1800 */
#define E_PICTURE       5               /* raw data at the dark level */
#define E_LV            6
#define E_SHUTDOWN      7
#define E_STOP          8               /* entry selected again */
#define E_MODE          9               /* zoom or movie mode changed */
#define E_TIME          10              /* time limit */
#define E_NOSTART       11              /* the recorder did not start */
#define E_PREREC        12              /* the recorder went to "pre-recording": pre-record or a trigger is set */
#define E_BEHIND        13              /* a frame was compressed too late: ended by this module */
#define E_MENU          14              /* Magic Lantern's menu was opened before the recorder said "recording" */
#define E_BIG           15              /* with the fitted table a frame took more than 3/4 of the recorder's memory for a frame
                                           (version 25.3: in the run of version 25, more than 48 frames did not fit) */
#define E_BUTTON        16              /* version 26: the REC button pressed again */
#define E_HOT           17              /* version 26: the camera's temperature reached TEMP_STOP_C */

static const char * const end_text[] =
{
    "not recorded", "complete", "ended by the recorder", "frames stopped", "0xC0400028 changed",
    "picture lost", "LiveView ended", "camera switched off", "stopped by the user",
    "zoom or mode changed", "time limit", "the recorder did not start", "pre-record or trigger is on",
    "compression too slow", "menu opened", "frame too big with the table", "stopped with the REC button",
    "camera too warm",
};

/* ---- why a clip was not started ---- */
#define R_OK            0
#define R_STATE         1
#define R_MLV           2
#define R_CROP          3
#define R_RAWOFF        4
#define R_BUSY          5
#define R_PRESET        6
#define R_FORMAT        7
#define R_ZOOM          8
#define R_SIZE          9
#define R_REGS          10
#define R_WINDOW        11
#define R_PERIOD        12
#define R_SPAN          13              /* card spanning is off */
#define R_CARDS         14
#define R_SPACE         15
#define R_DARK          16
#define R_RAW           17              /* the raw frame is not the one of the preset, or cannot be read */
#define R_ENDED         18              /* switched off or stopped by the user while waiting */
#define R_GP            19              /* GPClk1 did not take its values, or the frames stopped with it on */
#define R_GATE          20              /* 0xC0400028 did not take 0x1800 */
#define R_FAST          21              /* frame period with the fast clock not as expected */
#define R_FASTPIC       22              /* no picture with the fast clock */
#define R_TABLE         23              /* no Huffman table could be fitted to the picture */

static const char * const refuse_text[] =
{
    "", "camera state", "mlv_lite build", "crop_rec build", "RAW video off", "recorder busy", "preset not selected",
    "not lossless", "preset not active", "recording size", "clock registers", "frame window or timers",
    "frame period", "card spanning off", "cards", "free space", "picture too dark", "raw frame not as expected",
    "ended while waiting", "GPClk1", "0xC0400028 did not take 0x1800", "frame period with the fast clock",
    "no picture with the fast clock", "no Huffman table fitted",
};

struct clip
{
    int rung;                           /* its place in the list */
    int arm;                            /* version 9: the early capture start was asked for */
    int a_state;                        /* ... lossless_test.arm_state after the clip */
    uint32_t a_why;                     /* ... and arm_why */
    int a_n, a_early, a_late, a_busy, a_other, a_short, a_wait;
    int a_spy_n, a_go_n;
    int a_vs[3], a_spy[3], a_go[3];     /* us after the capture's end: sum, smallest, largest */
    int rows;                           /* raw rows of every frame; 0: none */
    int rows_fits;                      /* by the figures the number was picked from, a frame is done in time with it */
    int rows_us;                        /* ... and takes this long, us */
    int pick_enc, pick_copy;            /* the figures: encoder and copy, 1/1000 us a row */
    int r_frames, r_refused, r_err, r_late;         /* raw rows as the recorder counted them: frames done so, not done, copies not made, copies done after the encoder */
    int r_enc, r_copy, r_run, r_copy_max;           /* us a frame: the encoder's call, the copy from the request, the copy running; the longest copy */
    int rmode;                          /* version 10, with rows: 1 the capture writes them, 2 nobody does (a control clip) */
    int gap;                            /* version 15: ms the recorder waits after every live picture it has drawn */
    int wprio;                          /* version 17: priority of both writing tasks (0: the recorder's own 0x19 / 0x1a) */
    int sat;                            /* version 21: the "saturated clip" (sat_...): what the cards cannot take is dropped */
    int pair;                           /* version 24: the writing tasks pick frames by memory block (lossless_test.h, sat_pair) */
    int lean;                           /* version 24: the lean live picture (mlv_lite/lean_view.h) */
    int rearm;                          /* version 24.4: every frame with the encoder's lean re-arm (lossless_test.h, rearm_clip) */
    int rows_hi;                        /* version 24.4: raw rows while the compressing task is behind (lossless_test.h, rows_hi) */
    int pauses;                         /* version 25, test B2: the CF card's writing task sleeps twice (pause25_...) */
    int sat_dropped;                    /* ... frames dropped so */
    int prio, wd, bus;                    /* version 12: the compressing task's priority; the timer behind "readout done" */
    int w_armed, w_fired, w_forced, w_retry, w_skip, c_prio_now, hk_n;  /* ... as the recorder counted (lossless_test.h) */
    uint32_t wr_task[2];                /* ... what task_create returned for the two writing tasks */
    int s_n, s_used, s_whole, s_noslot, s_regs, s_end, s_dropped;   /* as the recorder counted (lossless_test.h, split_...) */
    int table;                          /* recorded with the Huffman table fitted to the picture */
    int table_frames;                   /* compressions that had that table written */
    int kb_fit, kb_canon;               /* a frame by the sample the table was fitted to, KiB: with the table, with Canon's */
    int probe_from;                     /* the encoder is timed stage by stage from this frame of the clip on */
    int div;                            /* GPClk1 divider: 12 or 13 */
    uint32_t word;                      /* its word */
    int period;                         /* frame period with it, us */
    int fps;                            /* x1000 */
    int bits;                           /* 12, 10, 9, 8 */
    int noview;                         /* Magic Lantern's live picture off while recording */
    int dark;                           /* the picture before the clip was too dark to tell a lost picture */
    int refuse;                         /* R_...: why it was not started */
    int end;                            /* E_... */
    int tried;                          /* the checks before the clip were passed: the fast clock was switched on, or that was attempted */
    int ran;                            /* the recorder reached "recording" */
    int ok;
    int target;                         /* frames wanted */
    int frames;                         /* frames recorded, the recorder's count */
    int ms;                             /* from "recording" to the end of the watch */
    int per_n, per_mean, per_min, per_max, per_out;     /* frame periods while recording, us; out: more than 10 % off */
    int kb_frame;                       /* mean compressed frame, KiB */
    int max_kb;
    int rate;                           /* data produced, 0.01 MiB/s */
    int speed[2];                       /* write speed CF, SD when the watch ended, 0.01 MiB/s */
    int comp_n, comp_mean, comp_max, comp_over, comp_err, late, unshrunk;
    int err_code;                       /* version 7: the recorder's code for the last frame it did not take (lossless_test.h) */
    int overrun;                        /* frames compressed too late: the sensor may have written over them meanwhile */
    int slots, min_free;
    int buffer_full, card_error[2];
    int sig_base, sig_fast, sig_first, sig_min, sig_after;  /* middle of the raw frame above the dark border; -1: not read */
    int fast_mean;                      /* frame period after the switch, before the recorder was started */
    int idle_comp_us;                   /* compression of a 14-bit frame while idle, before the clip */
    int finish_ms;                      /* from the end of the watch to "idle" */
    int hook;                           /* the clock was put back by the recorder's task before it paused LiveView */
    int wb;                             /* 0xC0400028: 1 = 0xFB written back, -1 = left to the camera (LiveView off by then, or it read 0) */
    int back;                           /* LiveView back at the normal frame period, registers normal */
    int lv_back;                        /* LiveView back and frames coming, registers normal; the frame period may be another */
    int after_code;                     /* R_... of the check after the clip */
    int after_mean;
    int after_first;                    /* the frame period found first after the clip */
    int refreshed;                      /* LiveView was set up anew after the clip */
    uint32_t gate_fast, gate_hook, gate_after, div_after, en_after;
    int picture_lost;
    int start_refusal;                  /* MLV_LITE_START_... of this clip's start; -1: the recorder does not say */
    int kept_raw;                       /* the recorder started without a new detection of the raw frame */
};

static struct clip clips[N_CLIPS + 1];  /* + the clip with the normal clock */

static volatile int running = 0;
static volatile int stop_request = 0;
static volatile int btn_mode = 0;       /* version 26: this run is one clip started with the REC button */
static volatile int btn_stop = 0;       /* version 26: ... and the REC button was pressed again */
static int btn_presses = 0;
static int clip_temp0 = 0, clip_temp_max = 0;   /* version 26: the camera temperature, C, in the clip being recorded */
static int btn_t0 = 0, btn_t1 = 0;      /* version 27: get_ms_clock() at the REC key that started the clip, at the one that stopped it */
static int btn_rec_ms = -1;             /* version 27: from the REC key to the recorder's "recording" */
static int cap_probed = 0, cap_ok_saved = 0;    /* version 27: the capture trial of this power-on (A2) */
/* version 27.6: where the time from the REC key to "recording" goes (27.x: 6.7-17.5 s in 7 clips, goal 3 s; the log had
   only the sum): ms after the REC key at each step, -1 = not reached */
#define BTN_STEPS       12
static int btn_step_ms[BTN_STEPS];
static void btn_step(int k)
{
    if (btn_mode && k >= 0 && k < BTN_STEPS && btn_step_ms[k] < 0)
    {
        btn_step_ms[k] = get_ms_clock() - btn_t0;
    }
}
/* ---- version 28: the final test run (declarations). The user, 2026-12-08: "split these hypotheses into several tests; we can
   switch them on one by one, but I want to do as much as possible in one run - so as to bring the subject to an end" (E119).
   T1 the calibration clip K (ISO 100), T2 the REC key's speed with GPClk1 waits of 10 / 4 / 2 frame periods (the user, the
   same day: "you have my consent for the clocks"), T3 the longest clip with the temperature, T4 a bright scene (H59). ---- */
#define CAL_ISO_RAW     72              /* ISO 100: Magic Lantern's raw ISO code (the journal: "ISO setting / ISO 72 64") */
#define FINAL_WAIT_MS   300000          /* T4 waits this long for the REC key (the camera turned to a bright scene) */
#define FINAL_SECS_SPEED 5              /* T2: each of its clips */
#define FINAL_SECS_BRIGHT 60            /* T4 */
static CONFIG_INT("uhd32.t_cal", t_cal_on, 1);
static CONFIG_INT("uhd32.t_speed", t_speed_on, 1);
static CONFIG_INT("uhd32.t_long", t_long_on, 1);
static CONFIG_INT("uhd32.t_bright", t_bright_on, 1);
static volatile int final_running = 0;  /* the final test run is going on: between its clips the REC key belongs to it */
static int btn_gp = 0;                  /* GPClk1 wait before the sensor gate for the next clip, frame periods (0: GP_FRAMES) */
static int btn_res_whole = -1, btn_res_frames = 0, btn_res_target = 0, btn_res_rate = 0, btn_res_refuse = -1;
static int btn_res_temp = -1;           /* what the last clip of the REC key gave (btn_summary); whole -1: no result */
static int cal_in_run = 0;              /* cal_task called by the final test run: it keeps the exposure it has set */
static int cal_run_sh0 = -1, cal_run_av0 = -1, cal_run_v = -1, cal_run_clip = 0;
/* ---- end of the final test run's declarations (version 28) */
/* ---- version 28.1: three more tests of the final run (E123). The user, 2026-12-08: "you can build the test of the unknown
   registers; the preview registers' values - ok; the clips on the CF card are not needed, you can format it as exFAT".
   T0 files over 4 GB on each card, T5 Canon's live picture with crop_rec's preview values in mode 2, T6 the clock registers
   nobody writes (handover/ANALIZA_POTENCJALU_2026-12-08.md). ---- */
static CONFIG_INT("uhd32.t_big", t_big_on, 1);
static CONFIG_INT("uhd32.t_prev", t_prev_on, 1);
static CONFIG_INT("uhd32.t_clk", t_clk_on, 1);
/* T7 (added 2026-12-08, H82): Canon's focus data in the preset, read only (the user: "tak") */
static CONFIG_INT("uhd32.t_focus", t_focus_on, 1);
static volatile uint32_t fd_n = 0;      /* T7: Canon's focus numbers (PROP_LV_FOCUS_DATA) since the module started ... */
static volatile uint32_t fd_v[8];       /* ... and the last of them (the property handler at the end of the file) */
static int fd_clip_n = 0, fd_clip_ms = 0;       /* T7: the numbers while the clips of this run recorded, and for how long */
static int big_ok = 0;                 /* bit 0 CF, bit 1 SD: wrote and read back a file over 4 GB in T0 of this power-on */
static volatile int final_busy = 0;     /* a clip's task was still running when the run wanted its next clip */
static volatile int vs_meas = 0;        /* T6: the vsync callback counts the frames ... */
static volatile uint32_t vs_n = 0, vs_t0 = 0, vs_t1 = 0;        /* ... and keeps the time of the first and the last */
static volatile int frames_free = 0;    /* T5: the vsync callback counts the frames and their periods outside a clip as well
                                           (clock_on waits for frames, frames_coming for periods: both only counted while
                                           `running` before 28.1 - found in the review before the upload, E123) */
/* version 28.2 (E125): two runs (gradient / scene) that need nothing of the user, and the status box they show */
#define FINAL_GRADIENT  1
#define FINAL_SCENE     2
#define FINAL_HOLD_MS   300000          /* an open menu or LiveView off holds a run this long at most */
static char st_title[32], st_what[72];  /* the status box: the run, what the step does */
static int st_step = 0, st_steps = 0, st_t_end = 0;     /* step n of steps; when it should end (ms clock; 0 not known) */
static volatile int st_on = 0, st_hold = 0, st_quiet = 0;       /* box shown; the run held by a menu; no redraws (T6) */
static int final_gaveup = 0;            /* a hold ran out: the run stops (every later final_stop says so at once) */
static int st_box(char * buf, int size);
static void st_progress(const char * what);
static volatile int btn_auto_ms = 0;    /* version 28.3 (E127): a run's clip ends after this long of recording (run_tick) */
static void run_tick(void);
static void final_clip_task(void);
static volatile uint32_t fd_rec_n = 0;  /* version 28.3: Canon's focus numbers while a clip records (the property handler) */
/* version 28.4 (H84): T6's line time of the raw capture, from the address of its channel: the times at which it passes the
   lines T6L_FIRST, T6L_FIRST + T6L_STEP ... of a frame (T6L_POINTS of them) in up to T6L_FRAMES frames */
#define T6L_REG         0xC0400400      /* the only register T6 writes (E127: 4 -> 5 made the frame period x1.200) */
#define T6L_PITCH       7000            /* bytes a line of the preset's raw frame (RAW_W * 14 / 8) */
#define T6L_LINES       2220            /* lines of that frame (RAW_H) */
#define T6L_POINTS      11
#define T6L_FIRST       100
#define T6L_STEP        200
#define T6L_FRAMES      3
#define T6L_GAP_US      2000            /* a point passed in a wait this long between two readings: not timed */
#define T6L_LOST_US     20000           /* a wait this long: the frame is not used (the next one may have begun) */
#define T6L_MAX_US      600000          /* the whole measurement at most */
struct t6l { int line_ns, median_ns, inliers, span_ns, frames, lost, holes, resets, gap_max, segs, seg_ns[T6L_POINTS - 1]; };
static uint32_t t6l_ptr(void);
static int t6l_lclk(void);
static int t6l_res = -1;                /* 1: the line takes longer (the sensor's clock), 2: only the frame, 0: neither clear, -1: not measured */
static int t6l_ns[3] = { -1, -1, -1 };  /* line time, ns: as found, 0xC0400400 = 5, back */
static int t6l_frame[2] = { -1, -1 };   /* frame period, us: as found, 0xC0400400 = 5 */
/* version 28.5 (E130): T6's readings come from a timer every T6L_TICK_US (interrupt context, as sat_poll reads the same
   channel), not from a loop of the run's task: in 28.4 that task waited up to 136 ms between two readings (tasks above it),
   longer than a frame, and not one frame was measured */
#define T6L_TICK_US     200
static volatile struct { uint32_t last, ap, a0, now, tp; int f, k, first, done; } t6s;
static int t6t[T6L_FRAMES][T6L_POINTS];
static struct t6l t6acc;                /* the counts of the readings: frames not used, points not timed, set-ups, longest wait */
static void t6l_sample(uint32_t a, uint32_t c);
static void t6l_collect(void);
/* ---- end of version 28.1's declarations */
static void ev_add(int type, int a, int b);     /* version 27: the journal (A3) */
static void ev_log(void);
static int btn_where(const char ** why);        /* version 27 (A4) */
static int rec_btn_on(void);                    /* version 27 */
static volatile int cal_running = 0;            /* version 27.1: the calibration clip (cal_task) is being made */
static int select_n = 0, select_menu = 0;       /* version 12: how often a run was asked for, and with the menu open? */
static int locked = 0;                  /* 1: a clip lost the picture, 2: clock registers not back: nothing more until the camera is restarted */

/* ---- frames ---- */
static volatile int frames_seen = 0;
static volatile int have_last = 0;
static volatile uint32_t last_raw = 0;
static volatile uint32_t w_sum = 0, w_min = 0, w_max = 0;
static volatile int w_n = 0, w_out = 0;
static volatile uint32_t w_expect = 0;  /* periods more than 10 % from this are counted in w_out */
static volatile int w_hold = 0;         /* 1: the row is closed (the recorder is ending the clip); per_take opens a new one */

static unsigned int uhd32_vsync_cbr(unsigned int unused)
{
    if (vs_meas)
    {
        /* version 28.1 (T6): the frames while a clock register is changed */
        uint32_t t = MEM(US_TIMER_REG) & US_MASK;
        if (!vs_n)
        {
            vs_t0 = t;
        }
        vs_t1 = t;
        vs_n++;
    }
    if (running || frames_free)         /* version 28.1: frames_free (T5) */
    {
        uint32_t raw = MEM(US_TIMER_REG) & US_MASK;
        if (have_last && !w_hold && w_n < 4096)
        {
            uint32_t d = (raw - last_raw) & US_MASK;
            uint32_t e = w_expect;
            w_sum += d;
            if (!w_n || d < w_min) w_min = d;
            if (!w_n || d > w_max) w_max = d;
            if (e && (d * 10 < e * 9 || d * 10 > e * 11)) w_out++;
            w_n++;
        }
        last_raw = raw;
        have_last = 1;
        frames_seen++;
    }
    return 0;
}

struct per
{
    int n, mean, min, max, out;
    uint32_t sum;
};

/* the frame periods since the last call; starts a new row */
static void per_take(struct per * p, uint32_t expect)
{
    uint32_t old = cli();
    p->n = w_n;
    p->sum = w_sum;
    p->min = w_min;
    p->max = w_max;
    p->out = w_out;
    w_n = 0;
    w_sum = 0;
    w_out = 0;
    w_expect = expect;
    w_hold = 0;
    sei(old);
    p->mean = p->n ? (int) ((p->sum + p->n / 2) / p->n) : 0;
}

static int per_count(void)
{
    return w_n;
}

static int near(int us, int expect, int per_mille)
{
    int tol = expect * per_mille / 1000;
    return us >= expect - tol && us <= expect + tol;
}

/* ---- the clock ---- */
static volatile int gate_changed = 0;   /* 1 from this module's write to 0xC0400028 until its write-back, or until the register is left to the camera */
static volatile int gp_changed = 0;     /* 1 from the first GPClk1 write until GPClk1 is switched off again */
static volatile int lv_lost = 0;        /* LiveView was seen off: 0xFB must not be written any more */
static volatile int gate_back = 0;      /* 1 = 0xFB written back, -1 = left to the camera */
static volatile int hook_calls = 0;
static volatile int hook_restored = 0;
static volatile uint32_t hook_gate = 0;
static int fast_since = 0;              /* get_ms_clock() at the switch */
static volatile int clock_touched = 0;  /* this clip wrote to the clock registers */
static volatile int restored_ms = 0;    /* get_ms_clock() when the clock was last put back */

/* Call with interrupts off. Writes 0xFB back if that is allowed; if not, the register is left to the camera. */
static void gate_back_locked(void)
{
    if (gate_changed)
    {
        if (!lv)
        {
            lv_lost = 1;
        }
        /* 0 is what Canon writes when it shuts the sensor down */
        if (!lv_lost && MEM(GATE_REG) != 0)
        {
            MEM(GATE_REG) = GATE_NORMAL;
            gate_back = 1;
        }
        else
        {
            gate_back = -1;
        }
        gate_changed = 0;
    }
}

/* call with interrupts off */
static void gp_off_locked(void)
{
    if (gp_changed)
    {
        MEM(GP1_EN_REG) = 0;
        MEM(GP1_DIV_REG) = 0;
        gp_changed = 0;
    }
}

/* The one place everything is put back: first 0xC0400028 (if that is allowed), then GPClk1 off.
 * Safe to call any number of times, from any task. Returns 1 if there was something to put back. */
static int restore_all(void)
{
    uint32_t old = cli();
    int did = gate_changed || gp_changed;
    gate_back_locked();
    gp_off_locked();
    sei(old);
    if (did)
    {
        restored_ms = get_ms_clock();
    }
    return did;
}

/* Called by the recorder's task right before it pauses LiveView at the end of a clip. Canon's LiveView
 * shutdown and restart must run with the sensor clock Canon knows.
 * A clip this module ends has its clock put back by this module's own task, before the recorder comes
 * here. A clip the recorder ends itself (memory full, write error) comes here with the fast clock still
 * on, and with the recorder still saying "recording": the clock is put back here, and the watch of the
 * clip takes a call of this function as the end of the clip.
 * Either way LiveView is not paused before the normal clock has run for SETTLE_MS. */
static void uhd32_pause_hook(void)
{
    w_hold = 1;                         /* the frame periods of the clip end here: what follows is not the clip any more */
    hook_calls++;
    if (gate_changed || gp_changed)
    {
        hook_gate = MEM(GATE_REG);
        restore_all();
        hook_restored = 1;
    }
    if (clock_touched)
    {
        int left = SETTLE_MS - (get_ms_clock() - restored_ms);
        if (left > 0)
        {
            msleep(left > SETTLE_MS ? SETTLE_MS : left);
        }
    }
}

static int regs_normal(void)
{
    return MEM(REG_7C) == REG_7C_NORMAL && MEM(GATE_REG) == GATE_NORMAL && MEM(GP1_DIV_REG) == 0 && MEM(GP1_EN_REG) == 0;
}

static int preset_regs(void)
{
    return shamem_read(WINDOW_REG) == WINDOW_UHD && shamem_read(TIMER_A_REG) == TIMER_A_UHD
        && (shamem_read(TIMER_B_REG) & 0xFFFF) == TIMER_B_UHD;
}

/* ---- the recorder ---- */
static int rec_status(struct mlv_lite_status * s)
{
    memset(s, 0, sizeof(*s));
    s->size = sizeof(*s);
    return mlv_lite_get_status(s);
}

static int rec_timing(struct mlv_lite_timing * t)
{
    memset(t, 0, sizeof(*t));
    t->size = sizeof(*t);
    return mlv_lite_get_timing(t);
}

static int card_free_mb(int card_id)
{
    struct card_info * card = get_card(card_id);
    if (!card || card->cluster_size <= 0) return 0;
    return get_free_space_32k(card) / 32;
}

/* ---- the picture: raw data ---- */

static int raw_pixel(const uint8_t * base, int pitch, int x, int y)
{
    const struct raw_pixblock * p = (const struct raw_pixblock *) (base + y * pitch + (x / 8) * (int) sizeof(struct raw_pixblock));
    switch (x & 7)
    {
        case 0: return p->a;
        case 1: return p->b_lo | (p->b_hi << 12);
        case 2: return p->c_lo | (p->c_hi << 10);
        case 3: return p->d_lo | (p->d_hi << 8);
        case 4: return p->e_lo | (p->e_hi << 6);
        case 5: return p->f_lo | (p->f_hi << 4);
        case 6: return p->g_lo | (p->g_hi << 2);
        default: return p->h;
    }
}

/* Mean of a 64 x 64 block in the middle of the picture minus the mean of 64 columns of the dark border
 * at the left, same lines; raw units. The memory Magic Lantern has the raw data written to (in a clip:
 * every other frame goes there) is read through its uncached address, so the values are what is in
 * memory now. Returns -1 if the raw frame is not the one of the preset. Reads only. */
static int sig_centre = 0, sig_dark = 0;    /* the two means of the last reading, for the log */
static int sig_off = 0;                     /* version 6: the byte offset (0 ... 12) the reading is made at; see sig_align */

static int raw_signal(void)
{
    uint32_t a = ((uint32_t) raw_info.buffer) & ~0x40000000;
    if (raw_info.bits_per_pixel != 14 || raw_info.width != RAW_W || raw_info.height != RAW_H || raw_info.pitch != RAW_W * 14 / 8)
    {
        return -1;
    }
    if (a < 0x00100000 || a + (uint32_t) (RAW_W * 14 / 8 * RAW_H) > 0x20000000)
    {
        return -1;                      /* not an address in main memory */
    }
    const uint8_t * base = (const uint8_t *) (a | 0x40000000) + sig_off;
    int pitch = RAW_W * 14 / 8;
    int cx = ((raw_info.active_area.x1 + raw_info.active_area.x2) / 2 - 32) & ~7;
    int cy = ((raw_info.active_area.y1 + raw_info.active_area.y2) / 2 - 32) & ~1;
    if (raw_info.active_area.x1 < 112 || cx < raw_info.active_area.x1 || cx + 64 > RAW_W || cy < 0 || cy + 64 > RAW_H)
    {
        return -1;
    }
    uint32_t centre = 0, dark = 0;
    for (int y = cy; y < cy + 64; y++)
    {
        for (int x = 0; x < 64; x++)
        {
            centre += raw_pixel(base, pitch, cx + x, y);
            dark += raw_pixel(base, pitch, 32 + x, y);
        }
    }
    sig_centre = centre / 4096;
    sig_dark = dark / 4096;
    return sig_centre > sig_dark ? sig_centre - sig_dark : 0;
}

/* the same, with a few more tries when the description of the raw frame is just being renewed */
static int raw_signal_wait(void)
{
    int s = raw_signal();
    for (int i = 0; i < 5 && s < 0; i++)
    {
        msleep(60);
        s = raw_signal();
    }
    return s;
}

/* ---- version 6: what is in the raw frame's memory ----
 * On the camera (2026-12-03) the reading above gave 7534 to 7785 for the dark columns with the normal clock
 * and 8188 to 8204 with the fast one, where versions 1 and 2 read 2047. That is what a frame read 10 bits
 * (2 bits) late gives, and also what data multiplied by 1024 (by 4) and cut to 14 bits gives; the recorder's
 * test compressions of the same memory were those of a sound frame. Nothing below changes anything: it
 * reads memory and Canon's memory copy of registers, and writes files while the recorder is idle. */

static struct mlv_lite_mem rec_m;       /* the recorder's memory as last reported */
static int diag_done[N_DIVS];           /* per clock: frame_diag() was made in this run */
static int ab_wanted = 0;               /* the scan with the normal clock found the frame misread */
static int mem_freed = 0;               /* the recorder freed its memory for this module and has not taken it again */

/* MLV_LITE_MEM_...; 0: the mlv_lite on the card has no such call, or did not do it */
static int rec_mem(int op)
{
    memset(&rec_m, 0, sizeof(rec_m));
    rec_m.size = sizeof(rec_m);
    return mlv_lite_test_mem(op, &rec_m);
}

static const char * start_text(int code)
{
    switch (code)
    {
        case MLV_LITE_START_OK:      return "none";
        case MLV_LITE_START_RAW:     return "raw detect error";
        case MLV_LITE_START_FILE:    return "file create error";
        case MLV_LITE_START_HEADERS: return "card full";
        case MLV_LITE_START_CARDS:   return "needs CF + SD";
        case MLV_LITE_START_BUFFERS: return "no memory for frames";
        default:                     return "not told";
    }
}

/* the memory of the raw frame through its uncached address, if the frame is the one of the preset; else 0 */
static const uint8_t * frame_mem(void)
{
    uint32_t a = ((uint32_t) raw_info.buffer) & ~0x40000000;
    if (raw_info.bits_per_pixel != 14 || raw_info.width != RAW_W || raw_info.height != RAW_H || raw_info.pitch != RAW_W * 14 / 8)
    {
        return 0;
    }
    if (a < 0x00100000 || a + (uint32_t) (RAW_W * 14 / 8 * RAW_H) + 8192 > 0x20000000)
    {
        return 0;                       /* not an address in main memory */
    }
    return (const uint8_t *) (a | 0x40000000);
}

/* Canon's memory copy of the registers that pick or scale the raw data (raw.c, lv-img-engio.c): the stage the
 * raw data is taken from (0x10 as Magic Lantern sets it; 0x12 while the recorder's digital gain is on), the
 * digital gain (0xC0F08030; 0x1000 would be 1.0), the ISO push of the display (0xC0F42744), crop_rec's mark
 * for its bit depth (0xC0F0815C) and the packing (0xC0F08094; 0x30 = 14 bit). */
static void log_scale_regs(const char * when)
{
    LOG("%s: raw type %x, digital gain %x, ISO push %x, 815c %x, packing %x; black %d, white %d, raw buffer %x\n", when,
        shamem_read(0xC0F37014), shamem_read(0xC0F08030), shamem_read(0xC0F42744), shamem_read(0xC0F0815C),
        shamem_read(0xC0F08094), raw_info.black_level, raw_info.white_level, (uint32_t) raw_info.buffer);
}

/* 14 words (two blocks of 8 pixels) of row `y` as they are in memory: from column 48 (dark border) and from
 * column 2000 (picture) */
static void log_words(const char * when, const uint8_t * base, int y)
{
    int pitch = RAW_W * 14 / 8;
    for (int i = 0; i < 2; i++)
    {
        int x = i ? 2000 : 48;
        const uint16_t * w = (const uint16_t *) (base + y * pitch + (x / 8) * 14);
        LOG("%s: row %d from column %d: %04x %04x %04x %04x %04x %04x %04x  %04x %04x %04x %04x %04x %04x %04x\n", when, y, x,
            w[0], w[1], w[2], w[3], w[4], w[5], w[6], w[7], w[8], w[9], w[10], w[11], w[12], w[13]);
    }
}

/* The dark columns 48 to 111 of BAND_ROWS rows, read at each even byte offset 0 ... 12 (14 bytes are 8 pixels,
 * so these seven are all the ways a frame can lie shifted by whole 16-bit words). Where they are read as what
 * they are, they scatter by a few units around 2047; anywhere else by thousands. Data that are in their place
 * but multiplied (shifted left by bits) scatter little as well, around another level, and have their low bits
 * zero: that is told apart (kind 7). */
struct band
{
    int kind;                           /* 0 ... 6: read as dark columns at the byte offset 2 x kind; 7: at no offset, and at
                                           offset 0 every value has its low 2 bits zero; 8: at no offset */
    int s;                              /* the offset at which they scatter least (among those with the dark level, if any) */
    int mean, dev;                      /* mean and mean deviation there */
    int mean0, dev0;                    /* the same at offset 0 */
    int z2, z10;                        /* at offset 0: values with the low 2 bits zero, with the low 10 bits zero */
};
#define BAND_ROWS       8
#define BAND_COLS       64
#define BAND_PIX        (BAND_ROWS * BAND_COLS)
#define BAND_FIT        64              /* mean deviation below this, and ... */
#define DARK_LO         1500            /* ... a mean between these two (the dark columns are at about 2047): read as dark columns */
#define DARK_HI         2600
static short band_v[BAND_PIX];
static const int scan_rows[3] = { 200, 1104, 2000 };
static struct band scan_last[3];        /* the three bands of the last reading */
static int scan_bad = 0;                /* readings of the last series whose middle band was not "offset 0" */
static int scan_bad_all = 0, scan_n = 0;        /* version 28.1 (T5): readings with any band out of place; readings */

static void band_scan(const uint8_t * base, int y0, struct band * b)
{
    int pitch = RAW_W * 14 / 8;
    int fit_s = -1, fit_mean = 0, fit_dev = 0x7FFFFFFF;
    b->s = 0;
    b->mean = 0;
    b->dev = 0x7FFFFFFF;
    for (int s = 0; s < 14; s += 2)
    {
        int sum = 0, dev = 0, n = 0, mean, z2 = 0, z10 = 0;
        for (int r = 0; r < BAND_ROWS; r++)
        {
            for (int x = 0; x < BAND_COLS; x++)
            {
                int v = raw_pixel(base + s, pitch, 48 + x, y0 + r);
                band_v[n++] = (short) v;
                sum += v;
                if (!(v & 3)) z2++;
                if (!(v & 1023)) z10++;
            }
        }
        mean = sum / BAND_PIX;
        for (int i = 0; i < BAND_PIX; i++)
        {
            int d = band_v[i] - mean;
            dev += d < 0 ? -d : d;
        }
        dev /= BAND_PIX;
        if (s == 0)
        {
            b->mean0 = mean;
            b->dev0 = dev;
            b->z2 = z2;
            b->z10 = z10;
        }
        if (dev < b->dev)
        {
            b->dev = dev;
            b->mean = mean;
            b->s = s;
        }
        if (dev < BAND_FIT && mean > DARK_LO && mean < DARK_HI && dev < fit_dev)
        {
            fit_dev = dev;
            fit_mean = mean;
            fit_s = s;
        }
    }
    if (fit_s >= 0)
    {
        b->s = fit_s;
        b->mean = fit_mean;
        b->dev = fit_dev;
        b->kind = fit_s / 2;
    }
    else
    {
        b->kind = b->z2 == BAND_PIX ? 7 : 8;
    }
}

/* the offset the picture reading (raw_signal) is made at: where the middle band reads as dark columns; else 0 */
static void sig_align(void)
{
    const uint8_t * base = frame_mem();
    sig_off = 0;
    if (base)
    {
        band_scan(base, scan_rows[1], &scan_last[1]);
        if (scan_last[1].kind < 7)
        {
            sig_off = scan_last[1].s;
        }
    }
}

/* `ms` of readings of the three bands, one after the other. In the log one group per reading, a character per
 * band: a digit (the byte offset / 2 at which it reads as dark columns; 0 = where it should be), 'm' (at no
 * offset, and every value at offset 0 has its low 2 bits zero: data multiplied, not moved) or '-' (neither);
 * then '*' when a test compression of the recorder has finished since the reading before, '!' when the raw
 * type or the digital gain register has changed. */
static void scan_series(const char * when, int ms)
{
    char line[84];
    int pos = 0, n = 0, t0 = get_ms_clock();
    int count[3][9];
    uint32_t type = shamem_read(0xC0F37014), gain = shamem_read(0xC0F08030);
    int comps = rec_mem(MLV_LITE_MEM_REPORT) ? rec_m.idle_comps : -1;

    memset(count, 0, sizeof(count));
    scan_bad = 0;
    scan_bad_all = scan_n = 0;          /* version 28.1 */
    LOG("%s: scan, rows %d / %d / %d (digit = byte offset / 2 where the dark columns read as dark, m = multiplied, - = nowhere, * = test compression, ! = raw type or gain changed):\n",
        when, scan_rows[0], scan_rows[1], scan_rows[2]);
    while (get_ms_clock() - t0 < ms && !ml_shutdown_requested && lv)
    {
        const uint8_t * base = frame_mem();
        uint32_t ty, ga;
        int co;
        if (!base)
        {
            line[pos++] = '?';
            scan_bad++;
        }
        else
        {
            for (int i = 0; i < 3; i++)
            {
                int kind;
                band_scan(base, scan_rows[i], &scan_last[i]);
                kind = scan_last[i].kind;
                line[pos++] = kind < 7 ? '0' + kind : kind == 7 ? 'm' : '-';
                count[i][kind]++;
            }
            if (scan_last[1].kind != 0)
            {
                scan_bad++;
            }
            if (scan_last[0].kind != 0 || scan_last[1].kind != 0 || scan_last[2].kind != 0)
            {
                scan_bad_all++;         /* version 28.1 */
            }
        }
        co = rec_mem(MLV_LITE_MEM_REPORT) ? rec_m.idle_comps : -1;
        if (co != comps)
        {
            comps = co;
            line[pos++] = '*';
        }
        ty = shamem_read(0xC0F37014);
        ga = shamem_read(0xC0F08030);
        if (ty != type || ga != gain)
        {
            type = ty;
            gain = ga;
            line[pos++] = '!';
        }
        line[pos++] = ' ';
        n++;
        scan_n = n;                     /* version 28.1 */
        if (pos > 70)
        {
            line[pos] = 0;
            LOG("   %s\n", line);
            pos = 0;
        }
        msleep(20);
    }
    if (pos)
    {
        line[pos] = 0;
        LOG("   %s\n", line);
    }
    for (int i = 0; i < 3; i++)
    {
        const struct band * b = &scan_last[i];
        LOG("%s: rows %d, %d readings: offset 0: %d, 2: %d, 4: %d, 6: %d, 8: %d, 10: %d, 12: %d, multiplied: %d, nowhere: %d\n", when, scan_rows[i], n,
            count[i][0], count[i][1], count[i][2], count[i][3], count[i][4], count[i][5], count[i][6], count[i][7], count[i][8]);
        LOG("   last reading: best offset %d (mean %d, scatter %d); at offset 0: mean %d, scatter %d, low 2 bits zero in %d, low 10 bits zero in %d of %d\n",
            b->s, b->mean, b->dev, b->mean0, b->dev0, b->z2, b->z10, BAND_PIX);
    }
    sig_off = scan_last[1].kind < 7 ? scan_last[1].s : 0;
}

/* The whole memory of the raw frame, with DUMP_MARGIN bytes before it and after it, to a file on the CF card.
 * Only while the recorder is idle. LiveView goes on writing frames meanwhile, so the file holds parts of
 * several frames; for where a frame lies and how it is packed that does not matter. */
#define DUMP_MARGIN     4096
static void dump_frame(const char * when, const char * file)
{
    const uint8_t * base = frame_mem();
    struct mlv_lite_status st;
    int size = RAW_W * 14 / 8 * RAW_H + 2 * DUMP_MARGIN, wrote = -1, t0 = get_ms_clock();
    int inplace;
    uint32_t have = 0;
    FILE * f;

    if (!base || !rec_status(&st) || st.state != 0 || !is_dir("A:/"))
    {
        LOG("%s: %s not written (no raw frame of the preset, the recorder busy, or no CF card)\n", when, file);
        return;
    }
    /* version 15: a file that is there with this size is written in place. A file made anew leaves its old
       place as a hole in the card's free space (camera, 2026-12-05). */
    inplace = (FIO_GetFileSize(file, &have) == 0 && have == (uint32_t) size);
    f = inplace ? FIO_OpenFile(file, O_RDWR | O_SYNC) : FIO_CreateFile(file);
    if (f && f != (FILE *) -1)
    {
        wrote = FIO_WriteFile(f, (void *) (base - DUMP_MARGIN), size);
        FIO_CloseFile(f);
    }
    LOG("%s: %s: %d of %d bytes written in %d ms (%s); the frame is at %x, the file begins %d bytes before it\n", when, file, wrote, size,
        get_ms_clock() - t0, inplace ? "in place" : "a new file", (uint32_t) base & ~0x40000000, DUMP_MARGIN);
}

/* all of the above, once per clock and run */
static void frame_diag(const char * when, const char * file)
{
    const uint8_t * base = frame_mem();
    if (rec_mem(MLV_LITE_MEM_REPORT))
    {
        LOG("%s: recorder memory: shoot %d MB, SRM %d MB, %d slots; frame buffers %x %x, first slot %x; test compressions so far %d\n", when,
            rec_m.shoot_bytes >> 20, rec_m.srm_bytes >> 20, rec_m.slots, rec_m.full0, rec_m.full1, rec_m.slot0, rec_m.idle_comps);
    }
    log_scale_regs(when);
    if (!base)
    {
        LOG("%s: no raw frame of the preset to look at: %dx%d, %d bit, at %x\n", when, raw_info.width, raw_info.height,
            raw_info.bits_per_pixel, (uint32_t) raw_info.buffer);
        sig_off = 0;
        return;
    }
    log_words(when, base, scan_rows[1]);
    scan_series(when, 2000);
    dump_frame(when, file);
    if (!gate_changed && !gp_changed)
    {
        out_flush();                    /* the log itself is never written with the clock changed */
    }
}

/* ---- waiting ---- */

/* something that ends whatever is going on; 0: nothing */
static int ended(void)
{
    if (ml_shutdown_requested) return E_SHUTDOWN;
    if (!lv) return E_LV;
    if (stop_request) return E_STOP;
    return 0;
}

/* an end that is the user's or the camera's doing, not a finding about the clock */
static int by_user(int e)
{
    return e == E_STOP || e == E_SHUTDOWN || e == E_LV || e == E_MENU;
}

/* what the checks before a clip found last */
static struct mlv_lite_status rd_st;
static uint32_t rd_7c, rd_gate, rd_div, rd_en, rd_win, rd_ta, rd_tb;
static int rd_crop, rd_zoom, rd_mean, rd_min, rd_max, rd_cf_mb, rd_sd_mb, rd_cf, rd_sd;

/* the conditions that can be told at a glance, in the order in which they are reported */
static int ready_now(void)
{
    rd_7c = MEM(REG_7C);
    rd_gate = MEM(GATE_REG);
    rd_div = MEM(GP1_DIV_REG);
    rd_en = MEM(GP1_EN_REG);
    rd_win = shamem_read(WINDOW_REG);
    rd_ta = shamem_read(TIMER_A_REG);
    rd_tb = shamem_read(TIMER_B_REG);
    rd_zoom = lv_dispsize;
    rd_crop = crop_rec_uhd32_state();

    if (!lv || !is_movie_mode() || gui_menu_shown() || RECORDING)
    {
        return R_STATE;
    }
    if (!rec_status(&rd_st))
    {
        return R_MLV;
    }
    if (!rd_st.raw_enabled)
    {
        return R_RAWOFF;
    }
    if (rd_st.state != 0)
    {
        return R_BUSY;
    }
    if (rd_crop < 1)
    {
        return R_PRESET;
    }
    if (!rd_st.lossless)
    {
        return R_FORMAT;
    }
    if (rd_crop != 2 || rd_zoom != 5)
    {
        return R_ZOOM;
    }
    if (rd_7c != REG_7C_NORMAL || rd_gate != GATE_NORMAL || rd_div != 0 || rd_en != 0)
    {
        return R_REGS;
    }
    if (rd_win != WINDOW_UHD || rd_ta != TIMER_A_UHD || (rd_tb & 0xFFFF) != TIMER_B_UHD)
    {
        return R_WINDOW;
    }
    if (rd_st.res_x != RES_X || rd_st.res_y != RES_Y)
    {
        return R_SIZE;
    }
    return R_OK;
}

/* card spanning on, both cards there, and room for a clip on each (the recorder spreads a clip over the two) */
static int cards_ready(void)
{
    rd_cf = is_dir("A:/");
    rd_sd = is_dir("B:/");
    rd_cf_mb = card_free_mb(CARD_A);
    rd_sd_mb = card_free_mb(CARD_B);
    if (!rd_st.spanning)
    {
        return R_SPAN;                  /* one card alone is far too slow, and the result would say "cards" for a setting */
    }
    if (!rd_cf || !rd_sd)
    {
        return R_CARDS;
    }
    if (rd_cf_mb < CF_MIN_MB || rd_sd_mb < SD_MIN_MB)
    {
        return R_SPACE;
    }
    return R_OK;
}

/* Wait until LiveView runs the preset with the normal clock: every condition of ready_now() and
 * READY_FRAMES frame periods in a row at 55616 us. Returns R_OK, or what was wrong last.
 * `may_stop`: selecting the entry again ends the wait (not wanted after a clip: there the wait is what
 * tells whether everything is back). */
static int wait_ready(int limit_ms, int may_stop)
{
    struct per p;
    int t0 = get_ms_clock(), last = R_PERIOD, code, prev_mean = 0, steady = 0;
    rd_mean = rd_min = rd_max = 0;
    per_take(&p, PERIOD_24);
    for (;;)
    {
        msleep(20);
        if (ml_shutdown_requested || (may_stop && stop_request))
        {
            return R_ENDED;
        }
        code = ready_now();
        if (code != R_OK)
        {
            per_take(&p, PERIOD_24);
            last = code;
            prev_mean = 0;
            steady = 0;
        }
        else if (per_count() >= READY_FRAMES)
        {
            per_take(&p, PERIOD_24);
            rd_mean = p.mean;
            rd_min = p.min;
            rd_max = p.max;
            if (p.out == 0 && near(p.mean, PERIOD_24, PERIOD_TOL))
            {
                return R_OK;
            }
            /* three such rows in a row, regular and all at the same other frame period: waiting longer does
               not change that (on the camera, 2026-12-02: 60427 us after each clip, for as long as was waited) */
            steady = (prev_mean && (p.max - p.min) * 100 <= p.mean * 3 && near(p.mean, prev_mean, PERIOD_TOL)) ? steady + 1 : 0;
            prev_mean = p.mean;
            if (steady >= 2)
            {
                return R_PERIOD;
            }
            last = R_PERIOD;
        }
        if (get_ms_clock() - t0 >= limit_ms)
        {
            return last;
        }
    }
}

/* Wait for `want` frames. Returns 0, or E_... for what ended the wait (no frame for STALL_MS: E_STALL). */
static int wait_frames(int want, int limit_ms)
{
    int t0 = get_ms_clock(), t_prev = t0, idle = 0, e;
    int first = frames_seen, last_seen = first;
    for (;;)
    {
        msleep(10);
        int now = get_ms_clock();
        int seen = frames_seen;
        if (seen != last_seen)
        {
            last_seen = seen;
            idle = 0;
        }
        else
        {
            idle += now - t_prev;
        }
        t_prev = now;
        if ((e = ended())) return e;
        if (gui_menu_shown()) return E_MENU;
        if (RECORDING) return E_RECORDER;
        if (lv_dispsize != 5 || !is_movie_mode()) return E_MODE;
        if (idle >= STALL_MS) return E_STALL;
        if (seen - first >= want) return 0;
        if (now - t0 >= limit_ms) return E_TIME;
    }
}

/* After the switch: SETTLE_FRAMES frame periods in a row at `expect`. Returns 0 and the mean, or E_... */
static int wait_period(int expect, int limit_ms, int * mean)
{
    struct per p;
    int t0 = get_ms_clock(), t_prev = t0, idle = 0, e;
    int last_seen = frames_seen;
    *mean = 0;
    per_take(&p, expect);
    for (;;)
    {
        msleep(10);
        int now = get_ms_clock();
        int seen = frames_seen;
        if (seen != last_seen)
        {
            last_seen = seen;
            idle = 0;
        }
        else
        {
            idle += now - t_prev;
        }
        t_prev = now;
        if ((e = ended())) return e;
        if (gui_menu_shown()) return E_MENU;
        if (RECORDING) return E_RECORDER;
        if (lv_dispsize != 5 || !is_movie_mode()) return E_MODE;
        if (idle >= STALL_MS) return E_STALL;
        if (per_count() >= SETTLE_FRAMES)
        {
            per_take(&p, expect);
            *mean = p.mean;
            if (p.out == 0 && near(p.mean, expect, PERIOD_TOL))
            {
                return 0;
            }
        }
        if (now - t0 >= limit_ms) return E_TIME;
    }
}

/* ---- Canon's preview path, the frame registers, LiveView set up anew ---- */

static int refreshes = 0;               /* in this run */

static void log_preview(const char * when)
{
    LOG("%s: preview registers %x %x %x; crop_rec writes its values: %d, menu setting %d\n", when,
        shamem_read(PREV_SIZE_REG), shamem_read(PREV_POS1_REG), shamem_read(PREV_POS2_REG), crop_rec_uhd32_preview, preview_fix);
}

/* What Canon's memory copy holds of the registers that have to do with the frame timing, for the case that
   the frame period is not the one the window and the two timers checked in ready_now() stand for. */
static void log_frame_regs(const char * when)
{
    LOG("%s: 6008 %x, 600c %x, 6010 %x, 6014 %x, 6018 %x, 601c %x, 6020 %x, 6024 %x\n", when,
        shamem_read(0xC0F06008), shamem_read(0xC0F0600C), shamem_read(0xC0F06010), shamem_read(0xC0F06014),
        shamem_read(0xC0F06018), shamem_read(0xC0F0601C), shamem_read(0xC0F06020), shamem_read(0xC0F06024));
    LOG("%s: 6800 %x, 6804 %x, 6824 %x, 6828 %x, 682c %x, 6830 %x, 713c %x, 7150 %x\n", when,
        shamem_read(0xC0F06800), shamem_read(0xC0F06804), shamem_read(0xC0F06824), shamem_read(0xC0F06828),
        shamem_read(0xC0F0682C), shamem_read(0xC0F06830), shamem_read(0xC0F0713C), shamem_read(0xC0F07150));
    LOG("%s: zoom x%d, preset state %d, video mode %d / %d / %d, HDMI %d (code %d), shutter code %d, ISO %d\n", when,
        lv_dispsize, crop_rec_uhd32_state(), video_mode_resolution, video_mode_fps, video_mode_crop, ext_monitor_hdmi,
        hdmi_code, lens_info.raw_shutter, lens_info.iso);
    /* the registers themselves (the lines above are Canon's memory copy); they may not read back at all */
    LOG("%s: read from the hardware: 6008 %x, 600c %x, 6010 %x, 6014 %x\n", when,
        MEM(0xC0F06008), MEM(0xC0F0600C), MEM(0xC0F06010), MEM(0xC0F06014));
}

/* the screen the live picture goes to (propvalues.c: HDMI code 20 = mirroring on, 5 = 1080, 2 = 480p) */
static void log_display(const char * when)
{
    LOG("%s: display: %s (HDMI %d, code %d)\n", when,
        !ext_monitor_hdmi ? "the camera's own screen, no HDMI monitor" :
        hdmi_code == 20 ? "HDMI with mirroring ON" :
        hdmi_code == 5 ? "HDMI 1080, mirroring off" :
        hdmi_code == 2 ? "HDMI 480p" : "HDMI, mode not known",
        ext_monitor_hdmi, hdmi_code);
}

/* LiveView set up anew, the way crop_rec does it every time the menu is closed with a preset selected:
 * zoom x1, and back to x5. This asks for x1; crop_rec's polling goes back to x5 by itself when it sees x1
 * with this preset (x5, x1, x5). If the zoom has not been x5 for half a second after 4 s, this asks for it.
 * Only with the normal clock, the recorder idle and the menu closed. Returns 1 if it was done. */
static int lv_refresh(void)
{
    struct mlv_lite_status st;
    int t0, x5_since = 0;

    if (ml_shutdown_requested || !lv || !is_movie_mode() || gui_menu_shown() || RECORDING || gate_changed || gp_changed
        || !regs_normal() || !rec_status(&st) || st.state != 0)
    {
        return 0;
    }
    refreshes++;
    set_lv_zoom(1);
    t0 = get_ms_clock();
    for (;;)
    {
        msleep(50);
        int now = get_ms_clock();
        if (ml_shutdown_requested || !lv)
        {
            break;
        }
        if (lv_dispsize != 5)
        {
            x5_since = 0;
        }
        else if (!x5_since)
        {
            x5_since = now;
        }
        else if (now - x5_since >= 500)
        {
            break;
        }
        if (now - t0 >= 4000)
        {
            set_lv_zoom(5);
            break;
        }
    }
    return 1;
}

/* ---- version 22: the raw frame of the preset lost, and the way back ----
 *
 * Camera, 2026-12-05 19:10 (version 21, two selections, no clip): after "LiveView set up anew" at the start of
 * the run the raw frame was 2080x1318 with no buffer (the size of zoom x1), the recorder said 1920x1080 and had
 * no frame memories; LiveView set up anew five more times changed nothing, also not with the recorder's memory
 * free. In the 17 runs before the same step went well.
 * What Magic Lantern's raw.c says: the raw frame of the preset (15.5 MB) does not fit the camera's own raw
 * buffer (13.5 MB), so the raw backend holds a buffer of its own (39 MB, one of the camera's "SRM" buffers). It
 * looks at the frame size 500 ms after a change of the zoom at the earliest. If the zoom stays x1 that long
 * while LiveView is set up anew, it gives its buffer back and asks for it again at x5; if that request gets
 * nothing (who had the buffer then is NOT known), it notes the size as if it had one and never asks again
 * (raw_lv_realloc_buffer) - until the raw stream is switched off and on.
 * The same state was met on 2026-12-04 over the cable (E24): there "memory free, zoom x1 and back" alone did
 * not help either; what helped was to ask for the description of the raw frame WHILE the zoom was x1.
 * The way back, raw_back(): the recorder gives its memory back (so that there is memory to get); zoom x1 with
 * the description asked for there, and back to x5 (raw_x1_trip, the way of 2026-12-04); if the raw frame is
 * still missing, the recorder switches the raw stream off and on (mlv_lite_test_raw_cycle: what "RAW video"
 * off / on in the menu does); then the recorder takes what is left. */

extern WEAK_FUNC(ret_0) int mlv_lite_test_map(struct mlv_lite_map * m);    /* mlv_lite.c of version 22 */
extern WEAK_FUNC(ret_0) int mlv_lite_test_raw_cycle(void);

static struct mlv_lite_map rec_map;

/* the raw frame of the preset is there, with its buffer */
static int raw_there(void)
{
    return raw_lv_is_enabled() && raw_info.buffer && raw_info.width == RAW_W && raw_info.height == RAW_H;
}

/* what Magic Lantern's two small memory pools have left, and the raw frame as the backend describes it (reads only) */
static void mem_note(const char * when)
{
    LOG("%s: memory: AllocateMemory %d KiB free, malloc %d KiB free; raw stream %s, raw frame %dx%d at %x\n", when,
        GetFreeMemForAllocateMemory() >> 10, GetFreeMemForMalloc() >> 10, raw_lv_is_enabled() ? "on" : "OFF",
        raw_info.width, raw_info.height, (uint32_t) raw_info.buffer);
}

/* The recorder's memory piece by piece: what it got from the camera (address+KiB) and what it made of it (slot
   entries, address:KiB and f free, r reserved, c capturing, l locked, u full, w writing). */
static void map_log(const char * when)
{
    static const char st_ch[] = "frcluw";
    char line[200];
    int len = 0;
    memset(&rec_map, 0, sizeof(rec_map));
    rec_map.size = sizeof(rec_map);
    if (!mlv_lite_test_map(&rec_map))
    {
        LOG("%s: memory map: not told (the recorder is busy, or the mlv_lite on the card is not of this version)\n", when);
        return;
    }
    LOG("%s: memory map: a frame memory has %d bytes, the recorder's copy of the raw frame %d; pieces as address+KiB:\n", when,
        rec_map.frame_bytes, rec_map.raw_copy_bytes);
    for (int k = 0; k < 2; k++)
    {
        int n = MIN(rec_map.n_chunks[k], MLV_LITE_MAP_CHUNKS);
        unsigned kb = 0;
        len = 0;
        line[0] = 0;
        for (int i = 0; i < n; i++)
        {
            kb += rec_map.chunk_bytes[k][i] >> 10;
            len += snprintf(line + len, sizeof(line) - len, " %x+%d", rec_map.chunk_at[k][i], rec_map.chunk_bytes[k][i] >> 10);
            if (len > 150 || i == n - 1)
            {
                LOG("   %s:%s\n", k ? "SRM" : "shoot", line);
                len = 0;
                line[0] = 0;
            }
        }
        LOG("   %s: %d pieces, %d KiB in the %d listed\n", k ? "SRM" : "shoot", rec_map.n_chunks[k], kb, n);
    }
    {
        int n = MIN(rec_map.n_slots, MLV_LITE_MAP_SLOTS);
        unsigned kb = 0;
        len = 0;
        line[0] = 0;
        for (int i = 0; i < n; i++)
        {
            int st = rec_map.slot_status[i];
            kb += rec_map.slot_bytes[i] >> 10;
            /* version 25.2: no %c - the camera's snprintf repeats such a character to the end of the buffer (the "slots:"
               lines of every log since version 22 read "12048fffff..."; the end screen of version 25.1 "A1 PPPP...") */
            char ch[2];
            ch[0] = st < 6 ? st_ch[st] : '?';
            ch[1] = 0;
            len += snprintf(line + len, sizeof(line) - len, " %x:%d%s", rec_map.slot_at[i], rec_map.slot_bytes[i] >> 10, ch);
            if (len > 150 || i == n - 1)
            {
                LOG("   slots:%s\n", line);
                len = 0;
                line[0] = 0;
            }
        }
        LOG("   slots: %d entries (address:KiB, f free, r reserved, u full), %d KiB in the %d listed\n", rec_map.n_slots, kb, n);
    }
}

/* The raw frame of the preset there within `limit_ms`? (the description is asked for anew every 50 ms) */
static int raw_wait(int limit_ms)
{
    int t0 = get_ms_clock();
    while (!ml_shutdown_requested && lv && get_ms_clock() - t0 < limit_ms)
    {
        raw_update_params();
        if (raw_there())
        {
            return 1;
        }
        msleep(50);
    }
    return 0;
}

/* version 27.2 (E108): the calibration asks the trip below to measure the centre of Canon's own x1 frame (same shutter,
   aperture and ISO) for a comparison with the 4K preset; -1: not measured */
static volatile int x1_spot_want = 0, x1_spot = -1;
static int raw_spot(void);

/* The way that worked on the camera on 2026-12-04 (over the cable, E24; "memory free, zoom x1 and back" alone
   did not): zoom x1, and the description of the raw frame asked for THERE - raw.c then goes back to the
   camera's own buffer and forgets the size it had noted - and back to x5, where it asks for the big buffer
   again. crop_rec puts x5 back by itself; after 4 s this asks for it. Returns 1 if x1 was seen and asked. */
static int raw_x1_trip(const char * when)
{
    int t0, x5_since = 0, asked = 0, upd = -1, w = 0, h = 0;
    uint32_t at = 0;
    refreshes++;
    set_lv_zoom(1);
    t0 = get_ms_clock();
    for (;;)
    {
        int now;
        msleep(50);
        now = get_ms_clock();
        if (ml_shutdown_requested || !lv)
        {
            break;
        }
        if (lv_dispsize == 1 && !asked)
        {
            upd = raw_update_params();  /* waits until raw.c looks at the frame again (500 ms after the zoom changed) */
            asked = 1;
            w = raw_info.width;
            h = raw_info.height;
            at = (uint32_t) raw_info.buffer;
            if (x1_spot_want && lv_dispsize == 1)
            {
                x1_spot = raw_spot();   /* version 27.2: Canon's own frame at x1, before crop_rec puts x5 back */
            }
        }
        if (lv_dispsize == 5 && asked)
        {
            if (!x5_since)
            {
                x5_since = now;
            }
            else if (now - x5_since >= 500)
            {
                break;
            }
        }
        else
        {
            x5_since = 0;
        }
        if (now - t0 >= 4000)
        {
            set_lv_zoom(5);
            msleep(1000);
            break;
        }
    }
    LOG("%s: zoom x1 and back in %d ms (now x%d): at x1 raw_update_params %d, raw frame %dx%d at %x%s\n", when,
        get_ms_clock() - t0, lv_dispsize, upd, w, h, at, asked ? "" : " (x1 was never seen)");
    return asked;
}

/* The way back to the raw frame of the preset (see above). Returns 1 when the raw frame is there and the
   recorder has frame memories again. */
static int raw_back(const char * when)
{
    int freed, cyc = -1, raw_ok = 0, took = 0, mem_ok = 0, t0;
    mem_note(when);
    if (ml_shutdown_requested || !lv || !is_movie_mode() || gui_menu_shown() || RECORDING || gate_changed || gp_changed
        || !regs_normal())
    {
        /* as lv_refresh(): the zoom is changed only with the normal clock, the recorder idle and the menu closed */
        LOG("%s: raw frame missing; not LiveView in movie mode with the menu closed and the normal clock: nothing done\n", when);
        return 0;
    }
    freed = rec_mem(MLV_LITE_MEM_FREE);
    mem_freed = freed;
    LOG("%s: raw frame missing; recorder asked to free its memory: %s\n", when,
        freed ? "done" : "NOT done (it is busy, or the mlv_lite on the card is not of this version)");
    if (!freed)
    {
        return 0;
    }
    /* first the way that worked on 2026-12-04 */
    t0 = get_ms_clock();
    raw_x1_trip(when);
    raw_ok = raw_wait(3000);
    LOG("%s: %d ms after the zoom was changed the raw frame is %dx%d at %x: %s\n", when, get_ms_clock() - t0,
        raw_info.width, raw_info.height, (uint32_t) raw_info.buffer, raw_ok ? "back" : "NOT back");
    if (!raw_ok && !ml_shutdown_requested && lv && is_movie_mode() && !gui_menu_shown())
    {
        /* then the raw stream off and on (never tried on the camera before version 22) */
        if (raw_asked)
        {
            raw_lv_release();           /* this module's own request of the stream */
        }
        cyc = mlv_lite_test_raw_cycle();
        if (raw_asked)
        {
            raw_lv_request();
        }
        t0 = get_ms_clock();
        raw_ok = raw_wait(6000);
        LOG("%s: raw stream off and on: %s; %d ms later the raw frame is %dx%d at %x: %s\n", when,
            cyc == 3 ? "done" : cyc == 1 ? "asked, but it stayed on (somebody else holds it too)" : "NOT done",
            get_ms_clock() - t0, raw_info.width, raw_info.height, (uint32_t) raw_info.buffer, raw_ok ? "back" : "NOT back");
    }
    took = rec_mem(MLV_LITE_MEM_TAKE);
    mem_freed = 0;
    LOG("%s: recorder asked to take memory again: %s, shoot %d MB, SRM %d MB, %d slots\n", when, took ? "done" : "NOT done",
        rec_m.shoot_bytes >> 20, rec_m.srm_bytes >> 20, rec_m.slots);
    t0 = get_ms_clock();
    while (!ml_shutdown_requested && lv && get_ms_clock() - t0 < 12000)
    {
        if (rec_mem(MLV_LITE_MEM_REPORT) && rec_m.shoot_bytes > 0 && rec_m.slots >= 4)
        {
            mem_ok = 1;
            break;
        }
        msleep(250);
    }
    LOG("%s: %d ms later the recorder holds shoot %d MB, SRM %d MB, %d slots: %s\n", when, get_ms_clock() - t0,
        rec_m.shoot_bytes >> 20, rec_m.srm_bytes >> 20, rec_m.slots, mem_ok ? "enough" : "NOT enough");
    mem_note(when);
    return raw_ok && mem_ok;
}

static int nr_first = 0, nr_refreshed = 0;      /* of the last wait_normal(): the frame period found first; LiveView was set up anew */

/* wait_ready(); if all that is wrong then is the frame period, the frame registers are logged, LiveView is
 * set up anew, and wait_ready() once more. (On the camera, 2026-12-02: 60427 us after each clip, with
 * window, timers, zoom and clock registers as before; and 55616 us again at the start of the next run, after
 * the menu had been open - crop_rec sets LiveView up anew when the menu is closed.) */
static int wait_normal(int limit_ms, int may_stop, const char * when)
{
    int code = wait_ready(limit_ms, may_stop);
    nr_first = rd_mean;
    nr_refreshed = 0;
    if (code == R_SIZE)
    {
        /* On the camera, 2026-12-03: 0x0 for two minutes after LiveView had been switched on, with the
           preset, the zoom and the registers in place and raw_info still empty. What is known is logged,
           the description of the raw frame is asked for from here, and LiveView is set up anew. */
        int on = raw_lv_is_enabled();
        int upd = raw_update_params();
        LOG("%s: the recorder says %dx%d, not %dx%d; raw stream %s, raw_update_params %d, raw frame %dx%d, %d bit, at %x\n", when,
            rd_st.res_x, rd_st.res_y, RES_X, RES_Y, on ? "on" : "OFF", upd, raw_info.width, raw_info.height, raw_info.bits_per_pixel,
            (uint32_t) raw_info.buffer);
        /* Version 22, in place of version 6's "memory free, LiveView set up anew, memory taken" (which changed
           nothing on the camera on 2026-12-05): raw_back(), if the raw frame is what is missing. */
        if (!raw_there())
        {
            raw_back(when);
        }
        else
        {
            LOG("%s: the raw frame is there: the size is the recorder's own setting (RAW video: 4096, 16:9)\n", when);
        }
        code = wait_ready(limit_ms, may_stop);
        LOG("%s, after that: %s; the recorder says %dx%d, raw stream %s, raw frame %dx%d\n", when,
            code == R_OK ? "ready" : refuse_text[code], rd_st.res_x, rd_st.res_y, raw_lv_is_enabled() ? "on" : "OFF",
            raw_info.width, raw_info.height);
    }
    if (code == R_PERIOD)
    {
        LOG("%s: frame period %d us (%d..%d), not %d\n", when, rd_mean, rd_min, rd_max, PERIOD_24);
        log_frame_regs(when);
        if (lv_refresh())
        {
            nr_refreshed = 1;
            code = wait_ready(limit_ms, may_stop);
            LOG("%s, LiveView set up anew: %s, frame period %d us (%d..%d)\n", when,
                code == R_OK ? "ready" : refuse_text[code], rd_mean, rd_min, rd_max);
            if (code == R_PERIOD)
            {
                log_frame_regs(when);
            }
        }
    }
    return code;
}

/* Frames coming, with the preset in place, the recorder idle and the clock registers normal? Waits up to
 * `limit_ms` for the frame period of the preset; frames at another period count as well (rd_mean tells). */
static int frames_coming(int limit_ms)
{
    int code = wait_ready(limit_ms, 0);
    return code == R_OK || (code == R_PERIOD && rd_mean > 0);
}

/* ---- the encoder, timed stage by stage (mlv_lite of this package, lossless_test.h) ---- */

static uint32_t usd(uint32_t later, uint32_t earlier)
{
    return (later - earlier) & US_MASK;
}

/* the next `frames` compressions are logged by the compressor */
static void enc_probe_arm(int frames)
{
    struct lossless_test * lt = lossless_test5_get();
    if (lt)
    {
        lt->probe = 0;
        lt->count = 0;
        lt->probe = frames;
    }
}

static void enc_probe_stop(void)
{
    struct lossless_test * lt = lossless_test5_get();
    if (lt)
    {
        lt->probe = 0;
    }
}

/* ---- version 8: the capture of the raw frame during the clip, frame by frame (kept by the recorder of this
   package, lossless_test.h). Where the sensor's data were being written: "b0+N", "b1+N" = N bytes into the
   recorder's full-size buffer 0 or 1 (a row has RAW_W * 14 / 8 bytes, a frame RAW_H rows); else the address. ---- */
static void cap_where(char * out, int size, uint32_t ptr)
{
    uint32_t p = ptr & 0x1FFFFFFF;
    uint32_t b[2] = { rec_m.full0 & 0x1FFFFFFF, rec_m.full1 & 0x1FFFFFFF };
    uint32_t span = (uint32_t) (RAW_W * 14 / 8) * RAW_H;
    for (int i = 0; i < 2; i++)
    {
        if (b[i] && p >= b[i] && p - b[i] <= span + 0x8000)
        {
            snprintf(out, size, "b%d+%d", i, (int) (p - b[i]));
            return;
        }
    }
    snprintf(out, size, "%x", ptr);
}

/* The first 8 bytes of a row as the recorder read them (two words): the four pixels they hold, 14 bits each as
   Canon packs them. Returns 1 when all four are at the dark level, as at the beginning of every row of a whole frame. */
static int cap_px(char * out, int size, const uint32_t * s)
{
    uint32_t w0 = s[0] & 0xFFFF, w1 = s[0] >> 16, w2 = s[1] & 0xFFFF, w3 = s[1] >> 16;
    int px[4] = { (int) (w0 >> 2), (int) (((w0 & 3) << 12) | (w1 >> 4)), (int) (((w1 & 15) << 10) | (w2 >> 6)), (int) (((w2 & 63) << 8) | (w3 >> 8)) };
    int dark = 1;
    for (int i = 0; i < 4; i++)
    {
        if (px[i] <= DARK_LO || px[i] >= DARK_HI) dark = 0;
    }
    if (out)
    {
        snprintf(out, size, "%d %d %d %d", px[0], px[1], px[2], px[3]);
    }
    return dark;
}

/* a signed difference of two readings of the 20-bit microsecond counter */
static int us20(uint32_t later, uint32_t earlier)
{
    uint32_t d = (later - earlier) & US_MASK;
    return d >= (US_MASK + 1) / 2 ? (int) d - (int) (US_MASK + 1) : (int) d;
}

/* ---- version 9: the recorder's writes to the cards during the clip ---- */
static void wr_trace_log(const char * when, int all)
{
    struct lossless_test * lt = lossless_test5_get();
    int n, k, show;
    uint32_t prev;

    if (!lt)
    {
        return;
    }
    n = lt->wr_n;
    k = MIN(n, LOSSLESS_TEST_TRACE);
    show = all ? LOSSLESS_TEST_TRACE : 8;
    if (k <= 0)
    {
        LOG("%s: card writes: the recorder noted none\n", when);
        return;
    }
    LOG("%s: card writes during the clip: %d, the last %d were kept\n", when, n, k);
    LOG("   (began: us after the write before it began, by the 20-bit counter: right when that is less than a second)\n");
    prev = lt->wr[(n - k) % LOSSLESS_TEST_TRACE].t0;
    for (int i = n - k; i < n; i++)
    {
        const struct lossless_test_wr * w = &lt->wr[i % LOSSLESS_TEST_TRACE];
        if (i >= n - show)
        {
            int kib = (int) (w->bytes >> 10);
            int r10 = w->ms ? (int) ((uint32_t) kib * 10000 / w->ms / 1024) : 0;
            LOG("wr %4d: %s %6d KiB, %d frames, %4d ms (%d.%d MiB/s), began +%d us, free slots after it %d\n", i + 1,
                (w->info & 1) ? "SD" : "CF", kib, (int) ((w->info >> 8) & 0xFF), (int) w->ms, r10 / 10, r10 % 10,
                (int) usd(w->t0, prev), (int) ((w->info >> 16) & 0xFF));
        }
        prev = w->t0;
    }
}

/* ---- version 9: the camera's tasks and their priorities (a lower number runs first), as Magic Lantern's own
   task list reads them (src/tasks.c) ---- */
struct task_attr9
{
    unsigned int entry, args, stack, size, used;
    void * name;
    unsigned int off_18, flags;
    unsigned char wait_id, pri, state, fpu;
    unsigned int id;
};
extern int is_taskid_valid(int, int, void *);
extern unsigned int task_max;

static void log_tasks(void)
{
    struct task_attr9 a;
    char line[200];
    int len = 0, count = 0;

    LOG("tasks: priority (hex; a lower number runs first) and name. The recorder's own: compress_task f,\n");
    LOG("   the two writing tasks 19 and 1a, the copy of the raw rows 1f:\n");
    for (int id = 1; id <= (int) task_max && id < 512; id++)
    {
        memset(&a, 0, sizeof(a));
        if (is_taskid_valid(1, id, &a) == 0)
        {
            const char * name = a.name ? (const char *) a.name : "?";
            len += snprintf(line + len, sizeof(line) - len, "%s%x %s", len ? ", " : "   ", a.pri, name);
            count++;
            if (len > 150)
            {
                LOG("%s\n", line);
                len = 0;
            }
        }
    }
    if (len)
    {
        LOG("%s\n", line);
    }
    LOG("   %d tasks\n", count);
}

/* ---- version 10: the frame's last rows written by the capture itself (the recorder: mlv_lite.c, split_... and
   exp_...). Tried while no clip is recorded, with the recorder's own memory: three passes (lossless_test.h,
   exp_pass), each one frame. In passes 1 and 2 the place of the rows in a free slot is filled with a pattern
   first, from the slot's start to two rows past the rows; afterwards every word of the rows' place has to be
   changed and no word outside it. ---- */
#define EXP_ROWS        192
#define EXP_PAT(i)      (0xC3000000u | ((uint32_t) (i) & 0xFFFFFF))
static int cap_ok = 0;                  /* this run: all three passes were exact */

static int exp_wait(struct lossless_test * lt, int from, int ms)
{
    for (int t = 0; t < ms && lt->exp_ask == from; t += 10)
    {
        msleep(10);
    }
    return lt->exp_ask;
}

/* the first 8 bytes of the row at `at` (a cacheable address), read past the cache: as the recorder's cap_sig */
static void exp_sig(uint32_t * sig, uint32_t at)
{
    const volatile uint8_t * p = (const volatile uint8_t *) UNCACHEABLE(at);
    sig[0] = p[0] | (p[1] << 8) | (p[2] << 16) | ((uint32_t) p[3] << 24);
    sig[1] = p[4] | (p[5] << 8) | (p[6] << 16) | ((uint32_t) p[7] << 24);
}

static int exp_pass(struct lossless_test * lt, int pass)
{
    uint32_t buf, at, slot, w, h, rows, jump, end, want_end, words = 0, lo = 0, hi = 0, sig[2], over;
    uint32_t r[5];
    int ask, left = 0, outside = 0, first = -1, last = -1, dark = 0, regs_ok, end_ok, marks_ok, slot_ok = 1, calls, exact;
    int after = 0, stopped, at_done;

    lt->exp_rows = EXP_ROWS;
    lt->exp_pass = pass;
    lt->exp_ask = 1;
    ask = exp_wait(lt, 1, 1000);
    if (ask != 2)
    {
        LOG("rows by capture, pass %d: the recorder did not say where (%d, why %d)\n", pass, ask, lt->exp_res[19] & 0xFF);
        lt->exp_ask = 0;
        return 0;
    }
    buf = lt->exp_res[0];
    w = lt->exp_res[1];
    h = lt->exp_res[2];
    rows = lt->exp_res[3];
    at = lt->exp_res[4];
    jump = lt->exp_res[5];
    slot = lt->exp_res[6];
    LOG("rows by capture, pass %d: the frame to %x (%d rows of %d bytes), its last %d rows to %x: a jump of %d bytes; slot %d at %x\n",
        pass, buf, h, w, rows, at, (int) jump, lt->exp_res[7], slot);
    if (pass)
    {
        volatile uint32_t * p = (volatile uint32_t *) UNCACHEABLE(slot);
        lo = (at - slot) / 4;           /* words before the rows' place */
        hi = lo + rows * w / 4;         /* the first word after it */
        words = hi + 2 * w / 4;
        for (uint32_t i = 0; i < words; i++)
        {
            p[i] = EXP_PAT(i);
        }
    }
    lt->exp_ask = 3;
    ask = exp_wait(lt, 3, 1000);
    if (ask == 4)
    {
        ask = exp_wait(lt, 4, 1000);
    }
    for (int i = 0; i < 5; i++)
    {
        r[i] = lt->exp_res[8 + i];
    }
    if (ask != 5)
    {
        LOG("   not done (%d, why %d); the channel's registers read %x %x %x %x %x\n", ask, lt->exp_res[19] & 0xFF, r[0], r[1], r[2], r[3], r[4]);
        lt->exp_ask = 0;
        return 0;
    }
    lt->exp_ask = 0;

    regs_ok = r[0] == 0x10000 && r[1] == (w | ((rows - 1) << 16)) && r[2] == ((h - rows - 1) << 16) && r[3] == 0 && r[4] == jump;
    end = lt->exp_res[13] & 0x1FFFFFFF;
    want_end = (at + rows * w) & 0x1FFFFFFF;
    /* version 11 (camera, 2026-12-04): the channel does not end after the rows; it goes on to the end of the sensor's
       data, 13820 bytes further, and the recorder stops it there (state 0x101). Taken as usable: up to two rows
       further. In pass 0 that overwrites the marks behind the rows (the frame's last 64 bytes). */
    over = (end - want_end) & 0x1FFFFFFF;
    stopped = lt->exp_res[14] == 0x101 && over <= 2 * w;
    end_ok = stopped || (lt->exp_res[14] == 0 && (end == want_end || end == ((want_end + jump) & 0x1FFFFFFF)));
    marks_ok = lt->exp_res[17] == 0 && (lt->exp_res[15] == lt->exp_res[16] || (stopped && !pass));
    calls = (lt->exp_res[19] >> 8) & 0xFF;
    at_done = (int16_t) (lt->exp_res[19] >> 16) * 16;
    LOG("   when \"readout done\" came the channel was %d bytes from the rows' end; stopped %d bytes past it: %s\n",
        at_done, stopped ? (int) over : -1, stopped ? "went on to the end of the sensor's data, as on 2026-12-04" : "no");
    LOG("   registers %x %x %x %x %x: %s; the channel ended at %x (the rows end at %x), state %x: %s; \"complete\" calls: %d\n",
        r[0], r[1], r[2], r[3], r[4], regs_ok ? "as set" : "NOT as set", lt->exp_res[13], want_end, lt->exp_res[14],
        end_ok ? "ok" : "NOT ok", calls);
    LOG("   marks where it must not write: %d of %d untouched; marks where it has to: %d of %d still there: %s\n",
        lt->exp_res[15], lt->exp_res[16], lt->exp_res[17], lt->exp_res[18], marks_ok ? "ok" : "NOT ok");
    if (pass)
    {
        const volatile uint32_t * p = (const volatile uint32_t *) UNCACHEABLE(slot);
        for (uint32_t i = 0; i < words; i++)
        {
            int same = p[i] == EXP_PAT(i);
            if (i >= lo && i < hi)
            {
                if (same)
                {
                    left++;
                }
                else
                {
                    if (first < 0) first = (int) i;
                    last = (int) i;
                }
            }
            else if (!same)
            {
                if (i < lo) outside++; else after++;
            }
        }
        slot_ok = !left && !outside && first == (int) lo && last == (int) hi - 1 && (!after || stopped);
        LOG("   the slot: words of the rows' place still pattern: %d; first and last changed word %d, %d (to be %d, %d); changed before: %d, in the two rows after: %d: %s\n",
            left, first, last, lo, hi - 1, outside, after, slot_ok ? "ok" : "NOT ok");
    }
    for (uint32_t i = 0; i < rows; i++)
    {
        exp_sig(sig, at + i * w);
        dark += cap_px(0, 0, sig);
    }
    exact = regs_ok && end_ok && marks_ok && slot_ok && dark == (int) rows;
    LOG("   rows there that begin with dark pixels: %d of %d. Pass %d: %s\n", dark, rows, pass, exact ? "EXACT" : "NOT exact");
    return exact;
}

/* all three passes; cap_ok says how it went */
static void cap_probe(int quiet)
{
    struct lossless_test * lt = lossless_test5_get();
    cap_ok = 0;
    if (!lt)
    {
        LOG("rows by capture: no recorder of this package to ask\n");
        return;
    }
    LOG("\n--- rows by capture: the trial while no clip is recorded\n");
    /* the recorder's capture start (version 9) has to be in place: asked for as before a clip */
    lt->exp_ask = 0;
    lt->arm_early = 1;
    for (int t = 0; t < 1000 && (lt->arm_state & 7) != 3; t += 20)
    {
        msleep(20);
    }
    if ((lt->arm_state & 7) != 3)
    {
        LOG("the recorder's capture start is not in place (state %x, why %x): not tried\n", lt->arm_state, lt->arm_why);
    }
    else
    {
        cap_ok = 1;
        for (int pass = 0; pass < 3 && cap_ok; pass++)
        {
            cap_ok = exp_pass(lt, pass);
            msleep(200);
        }
    }
    lt->arm_early = 0;
    LOG("rows by capture: %s\n", cap_ok ? "EXACT in all three passes: the clips of this run have their last rows written by the capture"
        : "NOT usable: the first clip is as in version 9, the others are control clips (those rows written by nobody)");
    out_flush();
    if (!quiet)                         /* version 27.6: the REC key and the start screen go on at once */
    {
        NotifyBox(3000, "UHD32: rows by capture:\n%s", cap_ok ? "exact, clips follow." : "NOT exact: control clips.");
        msleep(1000);
    }
}

extern uint32_t raw_write_chan;                 /* version 24; edmac-memcpy.c: the channel the raw capture writes with */
extern uint32_t edmac_get_pointer(uint32_t channel);    /* edmac.c: the address a channel is at (one register read) */

/* ---- version 21: the "saturated clip" ----
   The user, 2026-12-05: the cards have to take 160 to 170 MiB/s for 12 bit; no further clip "to try" before they
   do. One clip of SAT_SECONDS in which the recorder's compressing task drops the frames the cards cannot take
   (mlv_lite.c, sat21_drop): capture and encoder work as in a real clip, both cards are busy all the time.
   The clip goes through phases of SAT_PHASE_MS, the first SAT_SETTLE_MS of each not counted (sat_def below).

   Version 23 (camera, 2026-12-05 22:37, version 22): the pair took 144-146 MiB/s, CF alone 111.5, SD alone 87.2;
   the live picture was never drawn, so its phases said nothing. The CF's DMA channel never stood while the SD
   wrote: it moved at about 82 or 95 KiB/ms where it moves at 130 alone, and even alone it slowed down for 4-8 ms
   once a frame. The SD's channel had been looked for at the wrong place: the card's driver (ROM FF7341A0) uses
   port 1 of the block, 0xC0530020, not 0xC0530040. So now:
     - readings of both channels at the right places; every reading also has the raw capture channel's address
       (where in the frame the sensor's data are), the compressing task's stage, and whether one of the block's
       three other channels is busy. SAT_SAMPLES readings a millisecond apart in every phase (a timer), and in
       four phases SAT_FAST_N readings at least SAT_FAST_US apart, taken by this task in a loop (about 45 ms);
     - three phases with the encoder idle (lossless_test.h, sat_stale): the cards get the same amount of data,
       the encoder's work and its memory traffic are gone. What do the cards take then?
   Only read: address, byte count, control word and flag word of the block's channels (Canon's own code reads
   these: FF734140, FF73420C; cfbus read the CF's on this camera) and the capture channel's address.

   Version 24 (camera, 2026-12-05 23:29 and 23:31, version 23, two runs alike): the pair took 145-147 MiB/s without
   the live picture and 130 with it; CF alone 110-111, SD alone 87.5. In the readings:
     - both channels always move at the same speed; reading from different 32 MB blocks of memory they were in a
       fast state (94 + 94 KiB/ms) 64 pct of the time, reading from the same block never (0 pct of 304 ms; then
       78 + 78): mean 172.0 against 144.6 KiB/ms. They shared a block 27 pct of the time;
     - while Magic Lantern draws a picture (53 ms, 5.2 a second) they run at 54 + 54;
     - once a frame, while this module's task did not get the processor for 5.6-6.0 ms (3 ms with the encoder
       idle), they ran at 46 + 46 (CF alone 78 where it does 130, SD alone 72 where it does 110);
     - the capture address was read at the wrong place (0xC0F26208 is not this camera's): always 0. The capture
       writes with channel raw_write_chan; edmac_get_pointer(raw_write_chan) is where it is, as the recorder
       reads it for every frame.
   So now (sat_def below), the first phase being the one meant to give the most with a picture on the screen:
     - the recorder's writing tasks pick frames by memory block (lossless_test.h, sat_pair) against "as they come";
     - the lean live picture (mlv_lite/lean_view.h) against the tree's;
     - two phases with loads in the picture's place, in the picture's task (LOAD24_...): which kind of processor
       work slows the cards down;
     - every frame takes at least SAT_PAD_KIB in the file (sat_pad), so that every phase is saturated whatever
       the scene (the second run above was not, without the picture);
     - a reading also has the frame memory the encoder is filling and whether the picture's task is at work.
   Nothing new is written to any register; the recorder's loads read the two channels' address and byte count,
   read the raw frame and write the screen buffer the picture is drawn into.
   Version 24.1 (before version 24 ran): a sixth load, reads of the camera's ROM through the cache (LOAD24_ROM):
   what slows the cards once a frame is Canon's own work (LiveView task, the encoder's stop and set-up), code in
   the ROM that is not in the cache; and every load's steps of work a millisecond. */
#define SAT_SECONDS     46
#define SAT_PHASES      7
#define SAT_START_MS    3000            /* the phases begin this long after the first frame */
#define SAT_HOLD_MS     300             /* ... and for this long neither card writes, so that frames queue up */
#define SAT_PHASE_MS    6000
#define SAT_SETTLE_MS   1000            /* of a phase: not counted */
#define SAT_BURST_MS    2500            /* into a phase: the readings a millisecond apart begin */
#define SAT_FAST_MS     3600            /* ... and the close ones (the others have ended by then) */
#define SAT_KEEP        2               /* frame memories kept free by dropping frames (4 are free when the cards keep up) */
#define SAT_SAMPLES     300             /* readings of a burst a millisecond apart */
#define SAT_SLOW        7               /* such bursts: one a phase */
#define SAT_FAST_N      600             /* close readings of a burst */
#define SAT_FAST        4               /* such bursts */
#define SAT_BURSTS      (SAT_SLOW + SAT_FAST)
#define SAT_POOL        (SAT_SLOW * SAT_SAMPLES + SAT_FAST * SAT_FAST_N)
#define SAT_TICK_US     1000
#define SAT_FAST_US     75              /* close readings: at least this far apart */
#define SAT_FAST_LIMIT  60000           /* ... and their loop ends after this many us with what it has */
#define DMA_BLOCK       0xC0530000      /* five channels of 0x20 bytes: + 0 address, + 4 bytes, + 0x10 control, + 0x14 flags */
#define DMA_CF          0xC0530000      /* port 3 (ROM FF733504) */
#define DMA_SD          0xC0530020      /* port 1 (ROM FF7341A0, called by sdDMAWriteBlk FF6BC42C) */
#define SAT_PAD_KIB     7300            /* version 24: a frame takes at least this much in the file (171 MiB/s at 23.976) */
#define SAT_LOAD_MS     1000            /* version 24: in the load phases the kind of load changes this often
                                           (24.1: six kinds in the two phases of 6 s) */
#ifndef SAT_SPIN
#define SAT_SPIN()                      /* the PC stand-in lets its clock go on here */
#endif

extern WEAK_FUNC(ret_0) int lossless_test21_size(void);     /* mlv_lite.c of this version: sizeof(struct lossless_test) */
static void log_speed(const char * name, int v);

struct sat_def
{
    int pause;                          /* lossless_test.sat_pause: 1 the CF task writes nothing, 2 the SD task */
    int noview;                         /* no live picture */
    int stale;                          /* the encoder idle (lossless_test.sat_stale) */
    int burst;                          /* which burst of readings a millisecond apart is taken in it; -1: none */
    int fast;                           /* which burst of close readings; -1: none */
    int pair;                           /* version 24: the writing tasks pick frames by memory block (lossless_test.sat_pair) */
    int kind;                           /* version 24: 0 the tree's picture, 1 the lean one, 2 loads in the picture's place */
    const char * name;
    int spread;                         /* version 24.3: a capture's frame memory chosen by 32 MB block (lossless_test.sat_spread) */
    int rearm;                          /* version 24.3: REARM_V_NONE: the frames compressed with the lean re-arm (lossless_test.rearm_clip) */
    int rows;                           /* version 24.3: raw rows a frame; 0: SAT243_ROWS */
    int gap;                            /* version 24.4: ms the recorder waits after every live picture (lossless_test.view_gap) */
    int split;                          /* version 25: each frame in two write calls (lossless_test.split_write; H61) */
};
#define SAT243_ROWS     256             /* raw rows of a phase that names none, and after the last phase */
/* version 24.4: this run's two clips (uhd32_task) */
#define ROWS244         64              /* raw rows a frame */
#define ROWS244_HI      128             /* ... while the compressing task is behind */
#define LAG244_US       3000            /* "behind": a compression ended this long after the next frame came */
#define GAP244_MS       300             /* pause after every live picture */
/* version 25 (handover/BUILD_ORDER_v25.md, test B3): every phase as the run's first clip (lean re-arm, 64 raw rows,
   the cards avoid the block being filled), one thing changed at a time, each change twice. H60: the lean picture every
   600 ms instead of every 300 ms (2 and 6 against 1 and 5). H61: what one more write call per frame costs (4 and 7
   against 3): each frame written in two calls, the file the same; frames written two in one call would gain about half
   of that. (Version 24.5's phases: handover/EXPERIMENTS.md E90.) */
#define GAP25_MS        600
static const struct sat_def sat_def[SAT_PHASES] =
{
    { 0, 0, 0, 0,  0, 2, 1, "picture every 300 ms (the configuration of clip 1)", 0, REARM_V_NONE, ROWS244, GAP244_MS, 0 },
    { 0, 0, 0, 1,  1, 2, 1, "picture every 600 ms (H60)", 0, REARM_V_NONE, ROWS244, GAP25_MS, 0 },
    { 0, 1, 0, 2,  2, 2, 0, "no picture", 0, REARM_V_NONE, ROWS244, 0, 0 },
    { 0, 1, 0, 3,  3, 2, 0, "no picture, each frame in two write calls (H61)", 0, REARM_V_NONE, ROWS244, 0, 1 },
    { 0, 0, 0, 4, -1, 2, 1, "picture every 300 ms, again", 0, REARM_V_NONE, ROWS244, GAP244_MS, 0 },
    { 0, 0, 0, 5, -1, 2, 1, "picture every 600 ms, again", 0, REARM_V_NONE, ROWS244, GAP25_MS, 0 },
    { 0, 1, 0, 6, -1, 2, 0, "no picture, two write calls, again", 0, REARM_V_NONE, ROWS244, 0, 1 },
};
static const struct sat_def sat_rest = { 0, 0, 0, -1, -1, 1, 1, "", 0, 0, 0, 0, 0 };   /* after the last phase */

/* the recorder's totals at one moment */
struct sat_mark
{
    int ms, views, frames;
    uint32_t blocks[2], wms[2], calls[2], last[2], dropped, skipped, view_us, stale, ask, yes;
    uint32_t picks, clash, moved, pad, lean;    /* version 24 */
    uint32_t spread[4], ready[4], over, late, std_n, std_us, rc_n, rc_us, rc_fail;      /* version 24.3 */
    uint32_t hi_n, lag_n, fill, fill_moved;     /* version 24.4 */
};
/* the counted part of a phase */
struct sat_res
{
    int done;                           /* 1 counted to its end, 2 the clip ended in it (counted as far as it got) */
    int ms, views, frames, min_free;
    uint32_t blocks[2], wms[2], calls[2], dropped, skipped, view_us, stale, ask, yes;
    uint32_t picks, clash, moved, pad, lean;    /* version 24 */
    uint32_t spread[4], ready[4], over, late, std_n, std_us, rc_n, rc_us, rc_fail;      /* version 24.3 */
    uint32_t hi_n, lag_n, fill, fill_moved;     /* version 24.4 */
    uint32_t span[2];                   /* ms from the end of the card's last write call before the counted part to
                                           the end of its last one in it: what blocks[] were written in */
};
static struct sat_res sat_res[SAT_PHASES];
static struct sat_mark sat_m;           /* at the start of the counted part */
static int sat_ph = -1;                 /* the phase the clip is in; -1 before the first, SAT_PHASES after the last */
static int sat_open = 0;                /* its counted part has begun */
static int sat_min_free = 0;
static int sat_done = 0;                /* phases counted to their end */
static uint32_t sat_ask = 0, sat_yes = 0;       /* lossless_test.view_ask / view_yes when the watch of the clip ended */
static int sat_views = 0;

/* one reading of the two DMA channels */
struct sat_sample
{
    uint32_t t;                         /* bits 0-19 the microsecond counter, 20-25 CF control & 0x3F, 26-31 SD control & 0x3F */
    uint32_t cf_addr, sd_addr;
    uint32_t left;                      /* bits 0-15 the CF's bytes left / 512 (0xFFFF: that or more), 16-31 the SD's */
    uint32_t cap;                       /* bits 0-28 the raw capture channel's address, 29-30 the compressing task's
                                           stage, 31: one of the block's three other channels has bytes left or runs */
    uint32_t fill;                      /* version 24: bits 0-28 the frame memory the encoder is filling, 31: the
                                           picture's task draws the lean picture or runs a load */
};
static struct sat_sample sat_s[SAT_POOL];
static uint32_t sat_head[SAT_BURSTS][20];       /* before the first reading: address, bytes, control, flags of the five channels */
static volatile int sat_taken[SAT_BURSTS];      /* readings of each */
static int sat_burst_ph[SAT_BURSTS];            /* the phase it was taken in; -1: not taken */
static volatile int sat_burst = -1;             /* the one the timer is taking now */
static struct lossless_test * volatile sat_ltp = 0;     /* for the timer's call */

static struct sat_sample * sat_at(int b)
{
    return b < SAT_SLOW ? &sat_s[b * SAT_SAMPLES] : &sat_s[SAT_SLOW * SAT_SAMPLES + (b - SAT_SLOW) * SAT_FAST_N];
}

/* both modules built from the same lossless_test.h: only then are the fields of versions 21 to 23 touched */
static int sat_ok(void)
{
    return lossless_test21_size() == (int) sizeof(struct lossless_test);
}

/* one reading (the timer's call or this module's task): registers read, nothing else */
static void sat_read(struct sat_sample * s)
{
    struct lossless_test * lt = sat_ltp;
    uint32_t c0 = MEM(DMA_CF + 0x10), c1 = MEM(DMA_SD + 0x10);
    uint32_t l0, l1, other;
    s->cf_addr = MEM(DMA_CF);
    l0 = MEM(DMA_CF + 4) >> 9;
    s->sd_addr = MEM(DMA_SD);
    l1 = MEM(DMA_SD + 4) >> 9;
    other = MEM(DMA_BLOCK + 0x44) | MEM(DMA_BLOCK + 0x64) | MEM(DMA_BLOCK + 0x84)
          | ((MEM(DMA_BLOCK + 0x50) | MEM(DMA_BLOCK + 0x70) | MEM(DMA_BLOCK + 0x90)) & 1);
    s->left = (l0 > 0xFFFF ? 0xFFFF : l0) | ((l1 > 0xFFFF ? 0xFFFF : l1) << 16);
    s->cap = (edmac_get_pointer(raw_write_chan) & 0x1FFFFFFF) | ((uint32_t) (lt ? (lt->c_stage & 3) : 0) << 29)
           | (other ? 0x80000000 : 0);
    s->fill = lt ? ((lt->fill_addr & 0x1FFFFFFF) | (lt->view_busy ? 0x80000000 : 0)) : 0;
    s->t = (GET_DIGIC_TIMER() & US_MASK) | ((c0 & 0x3F) << 20) | ((c1 & 0x3F) << 26);
}

static void sat_head_take(int b)
{
    for (int ch = 0; ch < 5; ch++)
    {
        uint32_t base = DMA_BLOCK + ch * 0x20;
        sat_head[b][ch * 4] = MEM(base);
        sat_head[b][ch * 4 + 1] = MEM(base + 4);
        sat_head[b][ch * 4 + 2] = MEM(base + 0x10);
        sat_head[b][ch * 4 + 3] = MEM(base + 0x14);
    }
}

/* the timer's call, every SAT_TICK_US while a burst is asked for (interrupt context) */
static void sat_poll(int last_expiry, void * unused)
{
    int b = sat_burst;
    int n = (b >= 0 && b < SAT_SLOW) ? sat_taken[b] : SAT_SAMPLES;
    if (n >= SAT_SAMPLES)
    {
        sat_burst = -1;
        return;
    }
    SetHPTimerNextTick(last_expiry, SAT_TICK_US, sat_poll, sat_poll, 0);
    sat_read(sat_at(b) + n);
    sat_taken[b] = n + 1;
}

static void sat_burst_start(int b, int ph)
{
    if (sat_burst >= 0 || b < 0 || b >= SAT_SLOW)
    {
        return;
    }
    sat_taken[b] = 0;
    sat_burst_ph[b] = ph;
    sat_head_take(b);
    sat_burst = b;
    SetHPTimerAfterNow(SAT_TICK_US, sat_poll, sat_poll, 0);
}

/* close readings, taken here in a loop (this module's task: anything else in the camera runs before it) */
static void sat_fast_take(int b, int ph)
{
    struct sat_sample * s = sat_at(b);
    uint32_t t0, last;
    int n = 1;
    if (b < SAT_SLOW || b >= SAT_BURSTS)
    {
        return;
    }
    sat_burst_ph[b] = ph;
    sat_head_take(b);
    sat_read(&s[0]);
    t0 = last = s[0].t & US_MASK;
    while (n < SAT_FAST_N)
    {
        uint32_t now = GET_DIGIC_TIMER() & US_MASK;
        SAT_SPIN();
        if (usd(now, t0) >= SAT_FAST_LIMIT)
        {
            break;
        }
        if (usd(now, last) >= SAT_FAST_US)
        {
            sat_read(&s[n]);
            last = s[n].t & US_MASK;
            n++;
        }
    }
    sat_taken[b] = n;
}

/* before the clip (arm_begin) */
static void sat_begin(struct clip * c, struct lossless_test * lt)
{
    if (!sat_ok())
    {
        return;
    }
    lt->sat_on = 0;
    lt->sat_pause = 0;
    lt->sat_noview = 0;
    lt->sat_stale = 0;
    lt->split_write = 0;                /* version 25 */
    /* version 24: any clip: how the writing tasks take frames and which picture is drawn */
    lt->sat_pad = 0;
    lt->sat_pair = (uint32_t) c->pair;
    lt->sat_spread = 0;                 /* version 24.3: any clip */
    /* version 24.4: any clip: the lean re-arm, more raw rows while the compressing task is behind; the counters */
    lt->rearm_clip = c->rearm ? REARM_V_NONE : 0;
    lt->rows_hi = (uint32_t) c->rows_hi;
    lt->lag_limit = LAG244_US;
    lt->lag_us = lt->lag_max = lt->lag_n = lt->rows_hi_n = 0;
    lt->pair_fill = lt->pair_fill_moved = 0;
    /* version 24.5: the recorder's alarms of this clip */
    for (int k = 0; k < 5; k++)
    {
        lt->alarm_n[k] = 0;
        lt->alarm_first[k] = 0;
    }
    lt->alarm_beeps = 0;
    lt->pad_mark_n = 0;
    /* version 24.6: the file is changed before the 4 GB limit; what the changes of this clip took */
    lt->chunk_pre = 1;
    lt->chunk_big = (uint32_t) big_ok;  /* version 28.1: the cards T0 found able to write files over 4 GB */
    lt->big_fail_n[0] = lt->big_fail_n[1] = 0;
    lt->sd_early = 0;                   /* version 25.4: set for the run of version 25 by v25_clip_begin */
    for (int k = 0; k < 2; k++)
    {
        lt->chunk246_n[k] = 0;
        lt->chunk246_fin_us[k] = 0;
        lt->chunk246_new_us[k] = 0;
        lt->chunk246_frame[k] = 0;
    }
    lt->rc_n = lt->rc_out_us = lt->rc_fail = lt->std_n = lt->std_out_us = lt->over_n = 0;
    for (int k = 0; k < 4; k++)
    {
        lt->pair_ready[k] = 0;
    }
    lt->view_kind = c->lean ? VIEW24_LEAN : VIEW24_TREE;
    lt->view_busy = 0;
    lt->wr_hi[0] = lt->wr_hi[1] = 0;
    lt->pair_picks = lt->pair_clash = lt->pair_moved = 0;
    lt->pad_n = 0;
    lt->lean_n = 0;
    if (!c->sat)
    {
        return;                         /* the figures of the saturated clip stay for the end of the run */
    }
    for (int k = 0; k < LOAD24_END; k++)
    {
        for (int j = 0; j < 2; j++)
        {
            lt->ld_n[k][j] = lt->ld_bad[k][j] = lt->ld_us[k][j] = lt->ld_cf[k][j] = lt->ld_sd[k][j] = 0;
        }
        lt->ld_work[k] = 0;
    }
    lt->sat_pad = SAT_PAD_KIB * 1024;
    lt->sat_spread = (uint32_t) sat_def[0].spread;      /* version 24.3: before the first phase as in it */
    for (int k = 0; k < 4; k++)
    {
        lt->spread_n[k] = lt->pair_ready[k] = 0;
    }
    for (int k = 0; k < SAT243_SLOTS; k++)
    {
        lt->slot_caps[k] = 0;
    }
    lt->occ_snap_n = 0;
    lt->rc_n = lt->rc_out_us = lt->rc_fail = lt->std_n = lt->std_out_us = lt->over_n = 0;
    memset(sat_res, 0, sizeof(sat_res));
    sat_ph = -1;
    sat_open = 0;
    sat_done = 0;
    sat_burst = -1;
    sat_ltp = lt;
    for (int b = 0; b < SAT_BURSTS; b++)
    {
        sat_taken[b] = 0;
        sat_burst_ph[b] = -1;
    }
    lt->sat_blocks[0] = lt->sat_blocks[1] = lt->sat_ms[0] = lt->sat_ms[1] = lt->sat_calls[0] = lt->sat_calls[1] = 0;
    lt->sat_last[0] = lt->sat_last[1] = 0;
    lt->sat_dropped = lt->sat_skipped = 0;
    lt->stale_n = 0;
    lt->occ_n = lt->occ_frames = lt->occ_used_kb = lt->occ_used_min = lt->occ_used_max = 0;    /* version 22 */
    lt->occ_cap_kb = lt->occ_free_kb = lt->occ_rest_kb = 0;
    lt->sat_keep = SAT_KEEP;
    lt->sat_pause = 3;                  /* until SAT_HOLD_MS into the clip (sat_step) */
    lt->sat_on = 1;
}

static void sat_mark_take(struct sat_mark * m, struct lossless_test * lt, const struct mlv_lite_status * st)
{
    uint32_t old = cli();               /* the writing tasks change these four together */
    m->ms = get_ms_clock();
    for (int i = 0; i < 2; i++)
    {
        m->blocks[i] = lt->sat_blocks[i];
        m->wms[i] = lt->sat_ms[i];
        m->calls[i] = lt->sat_calls[i];
        m->last[i] = lt->sat_last[i];
    }
    sei(old);
    m->dropped = lt->sat_dropped;
    m->skipped = lt->sat_skipped;
    m->stale = lt->stale_n;
    m->ask = lt->view_ask;
    m->yes = lt->view_yes;
    m->picks = lt->pair_picks;          /* version 24 */
    m->clash = lt->pair_clash;
    m->moved = lt->pair_moved;
    m->pad = lt->pad_n;
    m->lean = lt->lean_n;
    for (int k = 0; k < 4; k++)         /* version 24.3 */
    {
        m->spread[k] = lt->spread_n[k];
        m->ready[k] = lt->pair_ready[k];
    }
    m->over = lt->over_n;
    m->late = (uint32_t) lt->arm_late_n;
    m->std_n = lt->std_n;
    m->std_us = lt->std_out_us;
    m->rc_n = lt->rc_n;
    m->rc_us = lt->rc_out_us;
    m->rc_fail = lt->rc_fail;
    m->hi_n = lt->rows_hi_n;            /* version 24.4 */
    m->lag_n = lt->lag_n;
    m->fill = lt->pair_fill;
    m->fill_moved = lt->pair_fill_moved;
    m->views = lt->view_n;
    m->view_us = lt->view_us;
    m->frames = st->frames;
}

/* the counted part of phase sat_ph ends now */
static void sat_close(struct lossless_test * lt, const struct mlv_lite_status * st, int whole)
{
    struct sat_res * r = &sat_res[sat_ph];
    struct sat_mark e;
    sat_mark_take(&e, lt, st);
    r->ms = e.ms - sat_m.ms;
    for (int i = 0; i < 2; i++)
    {
        r->blocks[i] = e.blocks[i] - sat_m.blocks[i];
        r->wms[i] = e.wms[i] - sat_m.wms[i];
        r->calls[i] = e.calls[i] - sat_m.calls[i];
        r->span[i] = e.last[i] - sat_m.last[i];
    }
    r->dropped = e.dropped - sat_m.dropped;
    r->skipped = e.skipped - sat_m.skipped;
    r->stale = e.stale - sat_m.stale;
    r->ask = e.ask - sat_m.ask;
    r->yes = e.yes - sat_m.yes;
    r->picks = e.picks - sat_m.picks;   /* version 24 */
    r->clash = e.clash - sat_m.clash;
    r->moved = e.moved - sat_m.moved;
    r->pad = e.pad - sat_m.pad;
    r->lean = e.lean - sat_m.lean;
    for (int k = 0; k < 4; k++)         /* version 24.3 */
    {
        r->spread[k] = e.spread[k] - sat_m.spread[k];
        r->ready[k] = e.ready[k] - sat_m.ready[k];
    }
    r->over = e.over - sat_m.over;
    r->late = e.late - sat_m.late;
    r->std_n = e.std_n - sat_m.std_n;
    r->std_us = e.std_us - sat_m.std_us;
    r->rc_n = e.rc_n - sat_m.rc_n;
    r->rc_us = e.rc_us - sat_m.rc_us;
    r->rc_fail = e.rc_fail - sat_m.rc_fail;
    r->hi_n = e.hi_n - sat_m.hi_n;      /* version 24.4 */
    r->lag_n = e.lag_n - sat_m.lag_n;
    r->fill = e.fill - sat_m.fill;
    r->fill_moved = e.fill_moved - sat_m.fill_moved;
    r->views = e.views - sat_m.views;
    r->view_us = e.view_us - sat_m.view_us;
    r->frames = e.frames - sat_m.frames;
    r->min_free = sat_min_free;
    r->done = whole ? 1 : 2;
    if (whole)
    {
        sat_done++;
    }
    sat_open = 0;
}

static void sat_apply(struct lossless_test * lt, const struct sat_def * d)
{
    lt->view_gap = d->gap;              /* version 24.4 */
    lt->split_write = (uint32_t) d->split;      /* version 25 */
    lt->sat_noview = d->noview;
    lt->sat_stale = d->stale;
    lt->sat_pause = d->pause;
    lt->sat_pair = (uint32_t) d->pair;  /* version 24 */
    lt->sat_spread = (uint32_t) d->spread;      /* version 24.3 */
    lt->rearm_clip = (uint32_t) d->rearm;
    if (lt->raw_rows > 0)
    {
        lt->raw_rows = d->rows ? d->rows : SAT243_ROWS;     /* taken by the next capture */
    }
    lt->view_kind = d->kind == 2 ? LOAD24_FIRST : (uint32_t) d->kind;
}

/* while the clip is recorded, every 20 ms: el = ms since its first frame */
static void sat_step(int el, const struct mlv_lite_status * st)
{
    struct lossless_test * lt = lossless_test5_get();
    int ph, in;
    if (!lt || !sat_ok())
    {
        return;
    }
    if (el < SAT_START_MS)
    {
        int hold = el < SAT_HOLD_MS ? 3 : 0;
        if (lt->sat_pause != hold)
        {
            lt->sat_pause = hold;
        }
        return;
    }
    ph = (el - SAT_START_MS) / SAT_PHASE_MS;
    in = (el - SAT_START_MS) % SAT_PHASE_MS;
    if (ph > SAT_PHASES)
    {
        ph = SAT_PHASES;
    }
    if (ph != sat_ph)
    {
        if (sat_open)
        {
            sat_close(lt, st, 1);       /* before anything is changed */
        }
        sat_ph = ph;
        sat_apply(lt, ph < SAT_PHASES ? &sat_def[ph] : &sat_rest);
    }
    if (ph >= SAT_PHASES)
    {
        return;
    }
    if (sat_def[ph].kind == 2)
    {
        /* version 24: the kind of load changes every SAT_LOAD_MS, on through both load phases */
        uint32_t k = LOAD24_FIRST + (uint32_t) ((el - SAT_START_MS) / SAT_LOAD_MS) % (LOAD24_END - LOAD24_FIRST);
        if (lt->view_kind != k)
        {
            lt->view_kind = k;
        }
    }
    if (!sat_open && !sat_res[ph].done && in >= SAT_SETTLE_MS)
    {
        sat_mark_take(&sat_m, lt, st);
        sat_min_free = st->free_slots;
        sat_open = 1;
    }
    if (sat_open)
    {
        int b = sat_def[ph].burst, f = sat_def[ph].fast;
        if (st->free_slots < sat_min_free)
        {
            sat_min_free = st->free_slots;
        }
        if (b >= 0 && sat_burst_ph[b] < 0 && in >= SAT_BURST_MS)
        {
            sat_burst_start(b, ph);
        }
        if (f >= 0 && sat_burst_ph[SAT_SLOW + f] < 0 && in >= SAT_FAST_MS && sat_burst < 0)
        {
            sat_fast_take(SAT_SLOW + f, ph);
        }
    }
}

/* the recorder as always again (anywhere, any number of times) */
static void sat_off(void)
{
    struct lossless_test * lt = lossless_test5_get();
    sat_burst = -1;
    if (lt && sat_ok())
    {
        lt->sat_on = 0;
        lt->sat_pause = 0;
        lt->sat_noview = 0;
        lt->sat_stale = 0;
        lt->sat_spread = 0;             /* version 24.3 */
        lt->rearm_clip = 0;
        lt->rows_hi = 0;                /* version 24.4 */
        lt->view_gap = 0;               /* (a phase may have asked for a pause after a picture) */
        lt->sat_pair = 0;               /* version 24: a clip started by hand is recorded as always */
        lt->view_kind = VIEW24_TREE;
        lt->sat_pad = 0;
        lt->split_write = 0;            /* version 25 */
    }
}

/* the watch of the clip has ended (the recorder is still recording) */
static void sat_finish(struct clip * c, const struct mlv_lite_status * st)
{
    struct lossless_test * lt = lossless_test5_get();
    if (!lt || !sat_ok())
    {
        return;
    }
    if (sat_open && sat_ph >= 0 && sat_ph < SAT_PHASES)
    {
        sat_close(lt, st, 0);
    }
    c->sat_dropped = (int) lt->sat_dropped;
    sat_ask = lt->view_ask;
    sat_yes = lt->view_yes;
    sat_views = lt->view_n;
    sat_burst = -1;
    lt->sat_pause = 0;                  /* both cards write again; frames are dropped until the recorder has stopped */
    lt->sat_noview = 0;
    lt->sat_stale = 0;                  /* ... and the encoder works again */
    lt->view_gap = 0;
    lt->split_write = 0;                /* version 25 */
}

/* 0.01 MiB/s from blocks of 512 bytes and ms */
static int sat_rate(uint32_t blocks, uint32_t ms)
{
    return ms ? (int) (blocks * 100 / 2048 * 1000 / ms) : 0;
}

/* a card in a phase, 0.01 MiB/s: from write end to write end */
static int sat_card(const struct sat_res * r, int i)
{
    return sat_rate(r->blocks[i], r->span[i]);
}

static int sat_both(const struct sat_res * r)
{
    return sat_card(r, 0) + sat_card(r, 1);
}

/* counted to its end, and the cards were given more than they took */
static int sat_full(const struct sat_res * r)
{
    return r->done == 1 && r->dropped > 0;
}

static void sat_line(int i)
{
    const struct sat_res * r = &sat_res[i];
    if (!r->done)
    {
        LOG("phase %d (%s): not reached\n", i + 1, sat_def[i].name);
        return;
    }
    LOG("phase %d (%s)%s: %d ms: CF ", i + 1, sat_def[i].name, r->done == 2 ? " CUT SHORT" : "", r->ms);
    log_speed("", sat_card(r, 0));
    log_speed(" + SD ", sat_card(r, 1));
    log_speed(" = ", sat_both(r));
    LOG(" MiB/s%s\n", r->dropped ? "" : "  NOT SATURATED: the cards took all that came");
    LOG("   CF %d KiB in %d calls over %d ms, inside the calls ", (int) (r->blocks[0] >> 1), (int) r->calls[0], (int) r->span[0]);
    log_speed("", sat_rate(r->blocks[0], r->wms[0]));
    LOG(" MiB/s (%d pct of the time); SD %d KiB in %d calls over %d ms, inside the calls ",
        r->span[0] ? (int) (r->wms[0] * 100 / r->span[0]) : 0, (int) (r->blocks[1] >> 1), (int) r->calls[1], (int) r->span[1]);
    log_speed("", sat_rate(r->blocks[1], r->wms[1]));
    LOG(" MiB/s (%d pct)\n", r->span[1] ? (int) (r->wms[1] * 100 / r->span[1]) : 0);
    LOG("   frames %d, dropped %d, fewest free memories %d; encoder idle for %d of them; pictures drawn %d (%d us each), left out %d; "
        "asked for %d times, yes %d\n",
        r->frames, (int) r->dropped, r->min_free, (int) r->stale, r->views, r->views ? (int) (r->view_us / (uint32_t) r->views) : 0,
        (int) r->skipped, (int) r->ask, (int) r->yes);
    LOG("   frames taken while the other card wrote: %d; the oldest lay in a memory block of the other's: %d; another taken for it: %d; "
        "frames made longer: %d; lean pictures: %d\n",
        (int) r->picks, (int) r->clash, (int) r->moved, (int) r->pad, (int) r->lean);
    /* version 24.3 */
    LOG("   frames ready when one was taken while the other card wrote: 1 ready %d, 2 ready %d, 3 ready %d, more %d\n",
        (int) r->ready[0], (int) r->ready[1], (int) r->ready[2], (int) r->ready[3]);
    LOG("   captures given a memory by block: %d sharing no block with the two before, %d with the one two before, "
        "%d with the one before; none free %d\n",
        (int) r->spread[0], (int) r->spread[1], (int) r->spread[2], (int) r->spread[3]);
    LOG("   encoder: frames compressed too late %d, captures started late %d; Canon's sequence %d frames, %d us each "
        "outside the encoder's run\n",
        (int) r->over, (int) r->late, (int) r->std_n, r->std_n ? (int) (r->std_us / r->std_n) : 0);
    LOG("   encoder: lean re-arm %d frames, %d us each outside the encoder's run, failed %d\n",
        (int) r->rc_n, r->rc_n ? (int) (r->rc_us / r->rc_n) : 0, (int) r->rc_fail);
    /* version 24.4 */
    LOG("   compressions that ended after the next frame came: %d; captures given %d raw rows for that: %d; pause after a picture %d ms\n",
        (int) r->lag_n, ROWS244_HI, (int) r->hi_n, sat_def[i].gap);
    LOG("   the oldest waiting frame lay in the block being filled (and in none of the other card's): %d; another taken for it: %d\n",
        (int) r->fill, (int) r->fill_moved);
}

/* version 24: what each change gives. Phases: 1 picked by block + lean picture, 2 picked by block, 3 as they come,
   4 picked by block with the encoder idle, 5 and 6 loads, 7 as they come + the tree's picture */
static void sat_diff(const char * what, const struct sat_res * a, const struct sat_res * b)
{
    if (a->done == 1 && b->done == 1)
    {
        LOG("%s: ", what);
        log_speed("", sat_both(a));
        log_speed(" against ", sat_both(b));
        log_speed(" MiB/s: ", sat_both(a) - sat_both(b));
        LOG("%s\n", (sat_full(a) && sat_full(b)) ? "" : "  (NOT SATURATED in one of them: says little)");
    }
    else
    {
        LOG("%s: not both phases counted to their end\n", what);
    }
}

static const char * const sat_load_name[LOAD24_END] =
{
    "", "", "arithmetic in the processor's registers", "the tree's floating-point logarithm (library code, calls, stack)",
    "reads of the raw frame through the cache, 32 bytes apart (as today's picture)",
    "the same reads through the uncached address (as the lean picture)", "writes to the screen buffer",
    "reads of the camera's ROM through the cache, 32 bytes apart (as Canon's code that is not in the cache)",
};

/* 0.01 KiB/ms from blocks of 512 bytes and us */
static int sat_kib_ms(uint32_t blocks, uint32_t us)
{
    return us >= 100 ? (int) (blocks * 500 / (us / 100)) : 0;
}

static void sat_sum(void)
{
    const struct sat_res * p = sat_res;
    struct lossless_test * lt = lossless_test5_get();
    int loads = 0;
    /* version 25 (H60, H61; the verdicts: v25_verdicts) */
    sat_diff("the picture every 600 ms against every 300 ms (2 - 1)", &p[1], &p[0]);
    sat_diff("the same again (6 - 5)", &p[5], &p[4]);
    sat_diff("what the picture every 300 ms costs (3 - 1)", &p[2], &p[0]);
    sat_diff("what one more write call per frame costs (3 - 4)", &p[2], &p[3]);
    sat_diff("the same against the second such phase (3 - 7)", &p[2], &p[6]);
    sat_diff("repeat: phase 1 against phase 5 (1 - 5)", &p[0], &p[4]);
    for (int i = 0; i < SAT_PHASES; i++)
    {
        if (p[i].done == 1 && !sat_def[i].noview)
        {
            LOG("   phase %d: %d pictures, %d of them lean, %d us each\n", i + 1, p[i].views, (int) p[i].lean,
                p[i].views ? (int) (p[i].view_us / (uint32_t) p[i].views) : 0);
        }
    }
    if (lt)
    {
        LOG("   frames written in two calls: CF %d, SD %d (the whole clip)\n", (int) lt->split_calls[0], (int) lt->split_calls[1]);
    }
    for (int i = 0; i < SAT_PHASES; i++)
    {
        if (sat_def[i].kind == 2)
        {
            loads = 1;
        }
    }
    if (!lt || !sat_ok() || !loads)
    {
        return;                         /* version 24.4: no phase runs a load */
    }
    LOG("loads in the picture's task (priority 18): %d ms of work, then %d ms asleep; KiB/ms of the cards in the windows "
        "in which both stayed in one command\n", LOAD24_MS, LOAD24_MS);
    for (int k = LOAD24_FIRST; k < LOAD24_END; k++)
    {
        LOG("   load %d, %s:\n", k, sat_load_name[k]);
        for (int j = 0; j < 2; j++)
        {
            int cf = sat_kib_ms(lt->ld_cf[k][j], lt->ld_us[k][j]), sd = sat_kib_ms(lt->ld_sd[k][j], lt->ld_us[k][j]);
            LOG("      %s CF ", j ? "asleep: " : "at work:");
            log_speed("", cf);
            log_speed(" + SD ", sd);
            log_speed(" = ", cf + sd);
            LOG(" KiB/ms (%d windows, %d ms; %d not counted)\n", (int) lt->ld_n[k][j], (int) (lt->ld_us[k][j] / 1000),
                (int) lt->ld_bad[k][j]);
        }
        {
            /* version 24.1: all windows of work, counted or not */
            uint32_t ms = (lt->ld_n[k][0] + lt->ld_bad[k][0]) * LOAD24_MS;
            LOG("      at work: %d steps a ms (%d in %d ms)\n", ms ? (int) (lt->ld_work[k] / ms) : 0, (int) lt->ld_work[k],
                (int) ms);
        }
    }
}

static void sat_dump(int b)
{
    int n = sat_taken[b], ph = sat_burst_ph[b];
    const struct sat_sample * a = sat_at(b);
    const uint32_t * h = sat_head[b];
    uint32_t el = 0, prev;
    int lines = 0;
    if (ph < 0 || n <= 0)
    {
        LOG("dma %d: not taken\n", b + 1);
        return;
    }
    LOG("dma %d: phase %d (%s), %d readings %s; columns of version 24\n", b + 1, ph + 1, sat_def[ph].name, n,
        b < SAT_SLOW ? "1000 us apart" : "taken in a loop");
    LOG("   before the first (address, bytes, control, flags): CF %x %x %x %x; SD %x %x %x %x\n",
        h[0], h[1], h[2], h[3], h[4], h[5], h[6], h[7]);
    LOG("   ... the block's other channels: +40: %x %x %x %x; +60: %x %x %x %x; +80: %x %x %x %x\n",
        h[8], h[9], h[10], h[11], h[12], h[13], h[14], h[15], h[16], h[17], h[18], h[19]);
    LOG("   d <us since the first> <CF address> <CF bytes / 512> <CF control & 3f> <SD address> <SD bytes / 512> <SD control & 3f>"
        " <capture address> <stage>[o] <memory being filled>[v] [x alike]\n");
    prev = a[0].t & US_MASK;
    for (int i = 0; i < n; )
    {
        const struct sat_sample * s = &a[i];
        int same = 1;
        uint32_t at;
        el += usd(s->t & US_MASK, prev);
        prev = s->t & US_MASK;
        at = el;
        while (i + same < n)
        {
            const struct sat_sample * q = &a[i + same];
            if (q->cf_addr != s->cf_addr || q->sd_addr != s->sd_addr || q->left != s->left || q->cap != s->cap
                || q->fill != s->fill || (q->t >> 20) != (s->t >> 20))
            {
                break;
            }
            el += usd(q->t & US_MASK, prev);
            prev = q->t & US_MASK;
            same++;
        }
        LOG("d %d %x %x %x %x %x %x %x %d%s %x%s", (int) at, s->cf_addr, s->left & 0xFFFF, (s->t >> 20) & 0x3F, s->sd_addr, s->left >> 16,
            (s->t >> 26) & 0x3F, s->cap & 0x1FFFFFFF, (int) ((s->cap >> 29) & 3), (s->cap >> 31) ? "o" : "",
            s->fill & 0x1FFFFFFF, (s->fill >> 31) ? "v" : "");
        if (same > 1)
        {
            LOG(" x%d\n", same);
        }
        else
        {
            LOG("\n");
        }
        i += same;
        if ((++lines & 127) == 0)
        {
            out_flush();                /* the log's memory holds 40 KB; 600 lines are 32 KB */
        }
    }
    out_flush();
}

/* after the clip, the recorder idle */
static void sat_log(const struct clip * c)
{
    struct lossless_test * lt = lossless_test5_get();
    out_flush();
    if (!lt || !sat_ok())
    {
        return;
    }
    LOG("saturated clip: %d frames dropped on purpose (they are not in the file), %d made with the encoder idle (no pictures), %d live pictures left out\n",
        (int) lt->sat_dropped, (int) lt->stale_n, (int) lt->sat_skipped);
    LOG("   the whole clip: CF %d MiB in %d calls (%d ms), SD %d MiB in %d calls (%d ms); %d of %d phases counted to their end\n",
        (int) (lt->sat_blocks[0] >> 11), (int) lt->sat_calls[0], (int) lt->sat_ms[0], (int) (lt->sat_blocks[1] >> 11),
        (int) lt->sat_calls[1], (int) lt->sat_ms[1], sat_done, SAT_PHASES);
    LOG("   live picture: Magic Lantern asked the recorder %d times whether it may be drawn, the answer was yes %d times; drawn %d\n",
        (int) sat_ask, (int) sat_yes, sat_views);
    LOG("   version 24: every frame takes at least %d KiB in the file (%d frames made longer); lean pictures drawn %d, "
        "their tone table made %d time(s)\n", SAT_PAD_KIB, (int) lt->pad_n, (int) lt->lean_n, (int) lt->lean_tab);
    if (lt->occ_n)
    {
        /* version 22: the recorder's memory at the moments it was as full as it gets */
        int n = (int) lt->occ_n, f10 = (int) (lt->occ_frames * 10 / lt->occ_n);
        LOG("   memory when a frame was dropped (%d looks): %d.%d frames waiting or being written, %d MiB (least %d, most %d); "
            "a capture's memory %d MiB; free %d MiB; in pieces too small %d MiB\n",
            n, f10 / 10, f10 % 10, (int) (lt->occ_used_kb / lt->occ_n) >> 10, (int) lt->occ_used_min >> 10, (int) lt->occ_used_max >> 10,
            (int) (lt->occ_cap_kb / lt->occ_n) >> 10, (int) (lt->occ_free_kb / lt->occ_n) >> 10, (int) (lt->occ_rest_kb / lt->occ_n) >> 10);
    }
    if (lt->occ_snap_n)
    {
        /* version 24.3: what every frame memory was doing at some of those moments */
        LOG("   frame memories when a frame was dropped, in the order of the memory map (f free, c capture, u waits, "
            "w being written, l lent to sound, m no frame, r too small, . none):\n");
        for (int k = 0; k < (int) lt->occ_snap_n && k < SAT243_SNAPS; k++)
        {
            LOG("      look %d: %s\n", k + 1, lt->occ_snap[k]);
        }
    }
    LOG("   captures by frame memory, same order:");
    for (int k = 0; k < SAT243_SLOTS; k++)
    {
        LOG(" %d", (int) lt->slot_caps[k]);
    }
    LOG("\n");
    LOG("   a phase: %d ms, its first %d not counted; a card's MiB/s: what it wrote between the end of its last write call "
        "before the counted time and the end of its last one in it\n", SAT_PHASE_MS, SAT_SETTLE_MS);
    for (int i = 0; i < SAT_PHASES; i++)
    {
        sat_line(i);
    }
    sat_sum();
    LOG("readings: stage = the compressing task: 0 waits for a frame, 1 sets the encoder up, 2 the encoder runs, 3 stop and the recorder's own work; "
        "o = another channel of the block is busy\n");
    LOG("readings: v after the memory being filled = the picture's task draws the lean picture or runs a load\n");
    out_flush();
    for (int b = 0; b < SAT_BURSTS; b++)
    {
        sat_dump(b);
    }
}

/* the screen at the end of the run (98 characters, a line of 38); why: already in lines of 38.
   Version 24.4: first the run's first clip (first; 0: there was none), then the pair in the card test: with the
   picture every 300 ms (phase 1 / phase 2: the block being filled left / not), without a picture (3 / 4), with
   128 raw rows (6) and version 24.3's best phase (7) */
static void sat_screen(const char * why, const struct clip * first)
{
    const struct sat_res * p = sat_res;
    char l1[40];
    if (first && first->ran)
    {
        int whole = first->frames >= first->target && !first->buffer_full;
        snprintf(l1, sizeof(l1), "12 bit 60 s: %s, %d fr", first->ok ? "OK" : whole ? "whole, NOT ok" : "NOT whole", first->frames);
    }
    else
    {
        snprintf(l1, sizeof(l1), "12 bit 60 s: not recorded");
    }
    if (p[0].done == 1 && p[1].done == 1 && p[2].done == 1 && p[3].done == 1 && p[5].done == 1 && p[6].done == 1)
    {
        NotifyBox(60000, "%s\npair: pic %d/%d, none %d/%d\n128 rows %d, old %d MiB/s", l1,
            sat_both(&p[0]) / 100, sat_both(&p[1]) / 100, sat_both(&p[2]) / 100, sat_both(&p[3]) / 100,
            sat_both(&p[5]) / 100, sat_both(&p[6]) / 100);
    }
    else
    {
        char r[40];
        snprintf(r, sizeof(r), "%s", why);
        NotifyBox(60000, "%s\ncard test: %d of %d phases.\n%s", l1, sat_done, SAT_PHASES, r);
    }
}

/* ---- version 9: the early start of the raw capture (the recorder: mlv_lite.c, arm9_...) ---- */
#define FRAME_LINES     2405            /* lines of a frame in this preset (timer B, 0xC0F06014 = 0x964, + 1) */
static int arm_run = 1;                 /* this run asks for it (off after a first clip that was not ok) */

/* before a clip: the recorder's counters, and the request */
static void arm_begin(struct clip * c)
{
    struct lossless_test * lt = lossless_test5_get();
    c->arm = 0;
    if (lt)
    {
        lt->arm_n = lt->arm_early_n = lt->arm_late_n = lt->arm_busy = lt->arm_other = lt->arm_short = 0;
        lt->arm_wait_max = 0;
        lt->arm_spy_n = lt->arm_go_n = 0;
        for (int i = 0; i < 3; i++)
        {
            lt->arm_vs[i] = lt->arm_spy[i] = lt->arm_go[i] = 0;
        }
        lt->wr_n = 0;
        /* version 12 */
        lt->wd_armed = lt->wd_fired = lt->wd_forced = lt->wd_retry = lt->wd_skip = 0;
        lt->hk_n = 0;
        lt->ev_n = 0;
        lt->wd_period_us = c->period;
        lt->wd_on = c->wd;
        lt->bus = c->bus;               /* version 14 */
        lt->bus_done = 0;
        lt->bus_chan = 0;
        lt->view_gap = c->gap;          /* version 15 */
        lt->wr_prio[0] = lt->wr_prio[1] = c->wprio;     /* version 17 */
        lt->view_n = 0;
        if (sat_ok())
        {
            lt->view_ask = 0;           /* version 23 */
            lt->view_yes = 0;
        }
        lt->view_us = 0;
        lt->view_max = 0;
        sat_begin(c, lt);               /* version 21 */
        lt->comp_prio = c->prio ? c->prio : 0x0F;
        lt->arm_early = arm_run;
        c->arm = arm_run;
    }
}

/* after a clip: what the recorder counted (the request ends in enc_rows(0)) */
static void arm_take(struct clip * c)
{
    struct lossless_test * lt = lossless_test5_get();
    if (lt)
    {
        c->a_state = lt->arm_state;
        c->a_why = lt->arm_why;
        c->a_n = lt->arm_n;
        c->a_early = lt->arm_early_n;
        c->a_late = lt->arm_late_n;
        c->a_busy = lt->arm_busy;
        c->a_other = lt->arm_other;
        c->a_short = lt->arm_short;
        c->a_wait = (int) lt->arm_wait_max;
        c->a_spy_n = lt->arm_spy_n;
        c->a_go_n = lt->arm_go_n;
        c->w_armed = lt->wd_armed;
        c->w_fired = lt->wd_fired;
        c->w_forced = lt->wd_forced;
        c->w_retry = lt->wd_retry;
        c->w_skip = lt->wd_skip;
        c->c_prio_now = lt->comp_prio_now;
        c->hk_n = lt->hk_n;
        c->wr_task[0] = lt->wr_task[0];
        c->wr_task[1] = lt->wr_task[1];
        for (int i = 0; i < 3; i++)
        {
            c->a_vs[i] = lt->arm_vs[i];
            c->a_spy[i] = lt->arm_spy[i];
            c->a_go[i] = lt->arm_go[i];
        }
    }
}

/* version 12: the timer behind "readout done", the tasks, and how late every "readout done" came */
static void v12_log(const struct clip * c)
{
    struct lossless_test * lt = lossless_test5_get();
    static const int edge[7] = { -300, 300, 1000, 2000, 3000, 4000, 6000 };
    int hist[8], st[4], n, late_n = 0, shown = 0;
    if (!lt)
    {
        return;
    }
    LOG("tasks: compressing task priority %x asked for, %x in use (-1: it could not be made anew); writing tasks made: %x %x (an odd number: NOT made)\n",
        c->prio, c->c_prio_now, c->wr_task[0], c->wr_task[1]);
    LOG("timer behind \"readout done\": %s; set %d times; did the work %d times (%d of those with the capture not at its end);\n",
        c->wd ? "on" : "off", c->w_armed, c->w_fired, c->w_forced);
    LOG("   came back 250 us later %d times; \"readout done\" calls that found their work done: %d\n", c->w_retry, c->w_skip);
    n = MIN(c->hk_n, LOSSLESS_TEST_HK);
    for (int i = 0; i < 8; i++) hist[i] = 0;
    for (int i = 0; i < 4; i++) st[i] = 0;
    for (int i = 0; i < n; i++)
    {
        int late = lt->hk_late[i], b = 0;
        while (b < 7 && late >= edge[b]) b++;
        hist[b]++;
        if (late >= 300)
        {
            late_n++;
            st[lt->hk_flags[i] & 3]++;
        }
    }
    LOG("\"readout done\" against the frame period, us late (%d entries, %d kept): under -300: %d; to 300: %d; to 1000: %d; to 2000: %d; to 3000: %d; to 4000: %d; to 6000: %d; more: %d\n",
        c->hk_n, n, hist[0], hist[1], hist[2], hist[3], hist[4], hist[5], hist[6], hist[7]);
    LOG("   the %d that were 300 us late or more found the compressing task: waiting for a frame %d, setting the encoder up %d, waiting for the encoder %d, at work after the encoder %d\n",
        late_n, st[0], st[1], st[2], st[3]);
    for (int i = 0; i < n && shown < 24; i++)
    {
        int late = lt->hk_late[i], f = lt->hk_flags[i];
        if (late >= 300 || late < -300)
        {
            LOG("hk %4d: %6d us late; compressing task in stage %d for %d us%s\n", i + 1, late, f & 3, lt->hk_since[i],
                (f & 4) ? "; the TIMER did the work here" : (f & 8) ? "; this call found its work done" : "");
            shown++;
        }
    }
    for (int k = 0; k < MIN(lt->ev_n, LOSSLESS_TEST_EVS); k++)
    {
        LOG("ev %d: entry %d came %d us late; the EVF state machine's calls before it (input/state: us before this call, us it took):\n",
            k + 1, lt->ev_frame[k], lt->ev_late[k]);
        LOG("  ");
        for (int j = 0; j < LOSSLESS_TEST_EV; j++)
        {
            const struct lossless_test_ev * e = &lt->ev[k][j];
            LOG(" %d/%d: %d, %d;", e->input, e->state, us20(lt->ev_t[k], e->t_in), e->us);
        }
        LOG("\n");
    }
}

static void arm_log(const struct clip * c)
{
    int gap = (int) ((int64_t) c->period * (FRAME_LINES - RAW_H) / FRAME_LINES);
    LOG("capture start: %s asked for; the recorder's part: %s", c->arm ? "early (before Canon's handler of \"readout done\")" : "in the vsync call",
        (c->a_state & 4) ? "NOT possible" : (c->a_state & 3) == 3 ? "in place" : "not in place");
    if (c->a_state & 4)
    {
        LOG(" (reason %x)", c->a_why);
    }
    LOG("\n");
    LOG("   %d captures started early, %d in the vsync call (those counted while a call's entry was open)\n", c->a_early, c->a_late);
    LOG("   \"readout done\" found the capture still running after 500 us: %d times (longest wait %d us); idle but not at its end: %d;\n",
        c->a_busy, c->a_wait, c->a_short);
    LOG("   started early and then again at another place in the vsync call: %d\n", c->a_other);
    if (c->a_n)
    {
        LOG("   from the end of a frame's capture (%d timed) to the vsync call: mean %d us (%d to %d)\n", c->a_n,
            c->a_vs[0] / c->a_n, c->a_vs[1], c->a_vs[2]);
    }
    else
    {
        LOG("   no end of a capture was timed (the capture's \"complete\" call did not come, or the recorder's part is not in place)\n");
    }
    if (c->a_spy_n)
    {
        LOG("   ... to \"readout done\" reaching the recorder: mean %d us (%d to %d), %d timed\n", c->a_spy[0] / c->a_spy_n,
            c->a_spy[1], c->a_spy[2], c->a_spy_n);
    }
    if (c->a_go_n)
    {
        LOG("   ... to the start of the next capture: mean %d us (%d to %d), %d timed;\n", c->a_go[0] / c->a_go_n, c->a_go[1],
            c->a_go[2], c->a_go_n);
        LOG("   the next frame's data begin about %d us after that end (%d lines of %d): the latest start left %d us\n", gap,
            FRAME_LINES - RAW_H, FRAME_LINES, gap - c->a_go[2]);
    }
    v12_log(c);
}

/* Of the vsync calls the recorder kept of the last clip (all but the oldest): how many found the frame that had just
   ended beginning its three sampled rows with pixels at the dark level; *of: how many calls that is. */
static int cap_trace_whole(int * of)
{
    struct lossless_test * lt = lossless_test5_get();
    int nv, kv, whole = 0;
    *of = 0;
    if (!lt)
    {
        return 0;
    }
    nv = lt->vs_n;
    kv = MIN(nv, LOSSLESS_TEST_TRACE);
    for (int i = nv - kv + 1; i < nv; i++)
    {
        const struct lossless_test_vs * v = &lt->vs[i % LOSSLESS_TEST_TRACE];
        (*of)++;
        if (cap_px(0, 0, &v->sig[0]) && cap_px(0, 0, &v->sig[2]) && cap_px(0, 0, &v->sig[4])) whole++;
    }
    return whole;
}

/* Version 13. Camera, 2026-12-04: from one clip on no data reached the capture channel any more (it stood at the
   start of its buffer, "running", at every vsync call), every frame recorded after that was an old buffer, and the
   run went on for nine more clips. 1: the channel was running at every vsync call the recorder kept (8 or more). */
static int cap_trace_dead(void)
{
    struct lossless_test * lt = lossless_test5_get();
    int nv, kv, running = 0, of = 0;
    if (!lt)
    {
        return 0;
    }
    nv = lt->vs_n;
    kv = MIN(nv, LOSSLESS_TEST_TRACE);
    for (int i = nv - kv + 1; i < nv; i++)
    {
        const struct lossless_test_vs * v = &lt->vs[i % LOSSLESS_TEST_TRACE];
        of++;
        if (v->state) running++;
    }
    return of >= 8 && running == of;
}

/* all: every entry kept; else the last 8 of each kind */
static void cap_trace_log(const char * when, int all)
{
    struct lossless_test * lt = lossless_test5_get();
    char w0[24], w1[24], p0[28], p1[28], p2[28];
    int nv, nc, kv, kc, show, running = 0, at_end = 0, whole = 0;
    uint32_t org, prev, el = 0;
    const uint32_t span = (uint32_t) (RAW_W * 14 / 8) * RAW_H;

    if (!lt)
    {
        return;
    }
    nv = lt->vs_n;
    nc = lt->cp_n;
    kv = MIN(nv, LOSSLESS_TEST_TRACE);
    kc = MIN(nc, LOSSLESS_TEST_TRACE);
    show = all ? LOSSLESS_TEST_TRACE : 8;
    if (kv <= 0)
    {
        LOG("%s: raw capture: the recorder kept no vsync call\n", when);
        return;
    }
    for (int i = nv - kv + 1; i < nv; i++)
    {
        const struct lossless_test_vs * v = &lt->vs[i % LOSSLESS_TEST_TRACE];
        const struct lossless_test_vs * u = &lt->vs[(i - 1) % LOSSLESS_TEST_TRACE];
        if (v->state) running++;
        if (u->arm && (v->ptr & 0x1FFFFFFF) == (u->arm & 0x1FFFFFFF) + span) at_end++;
        if (cap_px(0, 0, &v->sig[0]) && cap_px(0, 0, &v->sig[2]) && cap_px(0, 0, &v->sig[4])) whole++;
    }
    LOG("%s: raw capture: %d vsync calls of the recorder, %d compressions; the last %d and %d were kept.\n", when, nv, nc, kv, kc);
    LOG("   At %d of %d calls the capture channel was still running; at %d its address was the end of the buffer armed the call before\n",
        running, kv - 1, at_end);
    LOG("   At %d of %d calls the frame that had just ended began its rows 64, %d and %d with four pixels at the dark level\n",
        whole, kv - 1, RAW_H / 2, RAW_H - 4);
    LOG("   (us since the oldest call kept; b0, b1: the two full-size buffers, %d bytes a row, %d a frame)\n", RAW_W * 14 / 8, (int) span);
    org = prev = lt->vs[(nv - kv) % LOSSLESS_TEST_TRACE].t;
    for (int i = nv - kv; i < nv; i++)
    {
        const struct lossless_test_vs * v = &lt->vs[i % LOSSLESS_TEST_TRACE];
        el += usd(v->t, prev);
        prev = v->t;
        if (i >= nv - show)
        {
            cap_where(w0, sizeof(w0), v->ptr);
            if (v->arm)
            {
                cap_where(w1, sizeof(w1), v->arm);
            }
            else
            {
                snprintf(w1, sizeof(w1), "nothing");
            }
            cap_px(p0, sizeof(p0), &v->sig[0]);
            cap_px(p1, sizeof(p1), &v->sig[2]);
            cap_px(p2, sizeof(p2), &v->sig[4]);
            LOG("vs %4d: %8d us, frame %4d: capture at %s, %s; next capture to %s; b%d begins %s / %s / %s\n", i + 1, (int) el,
                (int) v->frame, w0, v->state ? "running" : "idle", w1,
                (v->got & 0x1FFFFFFF) == (rec_m.full0 & 0x1FFFFFFF) ? 0 : (v->got & 0x1FFFFFFF) == (rec_m.full1 & 0x1FFFFFFF) ? 1 : 9, p0, p1, p2);
            {
                /* version 9: the same call's times, counted from the end of the capture of the frame that has just ended */
                const struct lossless_test_va * a = &lt->va[i % LOSSLESS_TEST_TRACE];
                if (a->flags & 1)
                {
                    char s1[48], s2[72];
                    s1[0] = s2[0] = 0;
                    if (a->flags & 2)
                    {
                        snprintf(s1, sizeof(s1), "\"readout done\" %d us, ", us20(a->spy, a->done));
                    }
                    if (a->flags & 4)
                    {
                        snprintf(s2, sizeof(s2), "; next capture started %d us after it (%s)", us20(a->go, a->done),
                            (a->flags & 8) ? "early" : "in the call");
                    }
                    LOG("va %4d: after the end of the capture: %sthis call %d us%s\n", i + 1, s1, us20(v->t, a->done), s2);
                }
            }
        }
    }
    if (kc > 0)
    {
        const struct lossless_test_cp * c0 = &lt->cp[(nc - kc) % LOSSLESS_TEST_TRACE];
        uint32_t d = usd(c0->t0, org);
        int t = d > 0x80000 ? (int) d - 0x100000 : (int) d;     /* the oldest compression kept began before the oldest call kept */
        prev = c0->t0;
        for (int i = nc - kc; i < nc; i++)
        {
            const struct lossless_test_cp * c = &lt->cp[i % LOSSLESS_TEST_TRACE];
            t += usd(c->t0, prev);
            prev = c->t0;
            if (i >= nc - show)
            {
                cap_where(w0, sizeof(w0), c->ptr0);
                cap_px(p0, sizeof(p0), c->sig);
                if (c->done)
                {
                    cap_where(w1, sizeof(w1), c->ptr1);
                    LOG("cp %4d: %8d us, frame %4d from b%d (begins %s): capture at %s; done %d us later: capture at %s; %d bytes\n",
                        i + 1, t, (int) c->frame, (int) c->buf, p0, w0, usd(c->t1, c->t0), w1, (int) c->size);
                }
                else
                {
                    LOG("cp %4d: %8d us, frame %4d from b%d (begins %s): capture at %s; not done\n", i + 1, t, (int) c->frame,
                        (int) c->buf, p0, w0);
                }
            }
        }
    }
}

/* what was logged, one line a compression */
static void enc_probe_log(const char * when)
{
    struct lossless_test * lt = lossless_test5_get();
    int n;
    if (!lt)
    {
        LOG("%s: encoder stages: the mlv_lite on the card does not log them\n", when);
        return;
    }
    lt->probe = 0;
    n = lt->count;
    if (n > LOSSLESS_TEST_FRAMES)
    {
        n = LOSSLESS_TEST_FRAMES;
    }
    LOG("%s: encoder stages of %d compressions, us: set-up, to the start, start call | start to complete, task woken | "
        "stop, release = whole call\n", when, n);
    for (int i = 0; i < n; i++)
    {
        const struct lossless_test_frame * f = &lt->f[i];
        LOG("enc %2d: %5d %4d %4d | %5d %4d | %4d %4d = %5d; out %d%s%s", i + 1,
            usd(f->t_prepared, f->t_call), usd(f->t_start, f->t_prepared), usd(f->t_started, f->t_start),
            usd(f->t_cbr, f->t_start), usd(f->t_woken, f->t_cbr),
            usd(f->t_stopped, f->t_woken), usd(f->t_end, f->t_stopped), usd(f->t_end, f->t_call),
            f->out_bytes, f->table ? " T" : "", f->err ? " WAIT RAN OUT" : "");
        for (int j = 0; j < (int) f->s_n && j < 2; j++)
        {
            LOG("; at %d: in %d, out %d", usd(f->s_t[j], f->t_start),
                (int) ((f->s_rd[j] & 0x1FFFFFFF) - (f->rd_start & 0x1FFFFFFF)),
                (int) ((f->s_wr[j] & 0x1FFFFFFF) - (f->wr_start & 0x1FFFFFFF)));
        }
        if (f->rows)
        {
            LOG("; %d rows copied from %d to %d, known at %d", f->rows, usd(f->r_t0, f->r_go), usd(f->r_t1, f->r_go),
                usd(f->r_got, f->r_go));
        }
        if (i + 1 < n)
        {
            LOG("; next call %d later", usd(lt->f[i + 1].t_call, f->t_end));
        }
        LOG("\n");
    }
    if (n)
    {
        LOG("   (\"at T: in A, out B\": T us after the start the input was being read A bytes into the frame\n");
        LOG("    and the output written B bytes in; input: %d bytes of a line read, %d skipped, %d lines)\n",
            lt->f[0].rd_line, lt->f[0].rd_skip, lt->f[0].rd_lines);
        if (lt->f[0].rows)
        {
            LOG("   (\"N rows copied from A to B, known at C\": us after the copy was asked for, right before the compressor's call)\n");
        }
    }
}

/* ---- a Huffman table fitted to the picture ----
 * huf_fit.h makes the table from a histogram, and says what the table keeps to whatever the picture is.
 * Here: the histogram. The categories (number of bits) of the differences between neighbours of the same
 * colour, counted on two lines of every 32 and four pixels of every 32 of the part of the frame that is
 * recorded (32640 differences).
 * The table as the encoder takes it: 12 words (ROM FF2922FC, called by the set-up FF3DCC5C of every frame,
 * writes that many to each of 0xC0E20400 and 0xC0E20440). */
#include "huf_fit.h"
#include "lj92_check.h"                 /* version 25 */

static uint32_t huf_words[12];
static uint32_t huf_hist[HUF_SYMS];
static uint8_t huf_len[HUF_SYMS];
static int huf_n = 0;
static int huf_kb_fit = 0, huf_kb_canon = 0;    /* a frame by the sample, KiB: with the fitted table, with Canon's */

/* KiB a frame of RES_X x RES_Y takes at `bits` for the huf_n differences of the sample */
static int huf_frame_kb(uint32_t bits)
{
    uint32_t mb = huf_n ? bits * 1000 / huf_n : 0;      /* 1/1000 bit a pixel; bits is below 2^20 */
    return mb * (RES_X * RES_Y / 4096) / 2000;          /* x pixels / 8 / 1024 / 1000 */
}

/* Fits the table to the raw frame that is in memory now (reads only). `shift`: the recorder gets the data
 * with that many bits fewer than they have now (crop_rec makes them fewer only while a clip is recorded:
 * crop_rec.c, reg_override_bits). Returns 1 with the table in huf_words. */
static int huf_fit(int shift)
{
    uint8_t bank[48];
    uint32_t a = ((uint32_t) raw_info.buffer) & ~0x40000000;
    int pitch = RAW_W * 14 / 8;
    char hex[80];

    if (shift < 0 || shift > 6 || raw_info.bits_per_pixel != 14 || raw_info.width != RAW_W || raw_info.height != RAW_H
        || raw_info.pitch != pitch || a < 0x00100000 || a + (uint32_t) (pitch * RAW_H) > 0x20000000)
    {
        LOG("Huffman table: the raw frame is not the one of the preset (%dx%d, %d bit)\n", raw_info.width, raw_info.height,
            raw_info.bits_per_pixel);
        return 0;
    }
    const uint8_t * base = (const uint8_t *) (a | 0x40000000);
    /* the part of the frame the recorder takes (mlv_lite.c: the left edge on a multiple of 8, the top on an even line) */
    int x0 = (raw_info.active_area.x1 + 7) & ~7;
    int y0 = raw_info.active_area.y1 & ~1;
    if (x0 < 0 || y0 < 0 || x0 + RES_X > RAW_W || y0 + RES_Y > RAW_H)
    {
        LOG("Huffman table: picture from %d,%d does not hold %dx%d\n", x0, y0, RES_X, RES_Y);
        return 0;
    }

    memset(huf_hist, 0, sizeof(huf_hist));
    huf_n = 0;
    for (int y = y0; y < y0 + RES_Y; y += 32)
    {
        for (int row = y; row < y + 2; row++)
        {
            for (int x = x0; x < x0 + RES_X; x += 32)
            {
                int p0 = raw_pixel(base, pitch, x, row) >> shift, p1 = raw_pixel(base, pitch, x + 1, row) >> shift;
                int p2 = raw_pixel(base, pitch, x + 2, row) >> shift, p3 = raw_pixel(base, pitch, x + 3, row) >> shift;
                huf_hist[huf_cat(p2 - p0)]++;
                huf_hist[huf_cat(p3 - p1)]++;
                huf_n += 2;
            }
        }
    }

    if (!huf_build((const unsigned *) huf_hist, huf_len, bank))
    {
        LOG("Huffman table: no table made from %d differences\n", huf_n);
        return 0;
    }
    /* what the table has to keep to (huf_fit.h), looked at once more here */
    {
        uint32_t used = 0;
        int n = 0;
        for (int i = 0; i < HUF_SYMS; i++)
        {
            if (huf_len[i] < HUF_MINLEN || huf_len[i] > huf_limit[i])
            {
                LOG("Huffman table: a code of %d bits for differences of %d bits\n", huf_len[i], i);
                return 0;
            }
            used += HUF_UNITS >> huf_len[i];
        }
        for (int i = 0; i < 16; i++)
        {
            n += bank[i];
        }
        if (used > HUF_UNITS - 1 || n != HUF_SYMS || bank[0] || bank[31])
        {
            LOG("Huffman table: does not add up (%d codes, %d of %d units)\n", n, used, HUF_UNITS);
            return 0;
        }
    }
    memcpy(huf_words, bank, sizeof(bank));
    huf_kb_fit = huf_frame_kb(huf_bits((const unsigned *) huf_hist, huf_len));
    huf_kb_canon = huf_frame_kb(huf_bits((const unsigned *) huf_hist, huf_canon));

    LOG("Huffman table fitted to the picture from %d,%d, values / %d: %d differences; how many have 0, 1, 2 ... 14 bits:\n  ",
        x0, y0, 1 << shift, huf_n);
    for (int i = 0; i < HUF_SYMS; i++)
    {
        LOG(" %d", huf_hist[i]);
    }
    LOG("\n   code lengths for 0, 1, 2 ... 14 bits:");
    for (int i = 0; i < HUF_SYMS; i++)
    {
        LOG(" %d", huf_len[i]);
    }
    LOG(" (Canon's: 5 6 5 4 3 3 2 3 3 4 5 8 7 9 10)\n");
    for (int i = 0; i < 31; i++)
    {
        snprintf(hex + 2 * i, 3, "%02x", bank[i]);
    }
    LOG("   table (16 counts, 15 categories): %s\n", hex);
    LOG("   Canon's table:                    0001040203010101010100000000000006040805070309000a02010c0b0d0e\n");
    LOG("   a frame by this sample: %d KiB with the fitted table, %d KiB with Canon's\n", huf_kb_fit, huf_kb_canon);
    return 1;
}

/* the encoder gets the fitted table for every compression from now on (1), or Canon's own again (0: returns how
   many compressions had the fitted one) */
/* ---- version 25 (handover/BUILD_ORDER_v25.md): the encoder's table and predictor for a clip, the recorder's frame
   memories, a writing task's pause. What the tests while idle (v25_tests, part A) found decides what the clips use. ---- */
#define T_NONE          0
#define T_PASS          1
#define T_FAIL          2
#define T_SKIP          3
static const char * const t_text[4] = { "NOT RUN", "PASS", "FAIL", "SKIPPED" };
static int v25_on = 0;                  /* the run of version 25 is in its clips */
static int v25_use_u = 0;               /* the clips get table U (A1 passed) */
static int v25_pred = 1;                /* ... and this predictor (5 when A2 passed and it gives less by the sample) */
static uint32_t v25_mem = 0;            /* bytes of a frame memory asked of the recorder (0: its own) */
static int v25_kb1 = 0, v25_kb5 = 0;    /* a clip's frame by the sample, KiB, with table U: predictor 1, predictor 5 */
static uint32_t u_words[12], ls_words[12];      /* table U and the limited table for one histogram (v25_tables) */
static uint8_t u_len[HUF_SYMS], ls_len[HUF_SYMS];
static uint32_t v25_hist_n[HUF_SYMS];
static int v25_over14 = 0;              /* differences of the samples (v25_hist) with more than 14 bits, since the start */
static int u_kb = 0, ls_kb = 0;         /* a frame of RES_X x RES_Y by that histogram, KiB */
#define CAPROWS_BYTES   450560          /* the place of 64 raw rows in a frame memory (frameSpace 450592 = 32 + this; E90) */
#define ROWS_LESS_BYTES 4096            /* rows_copy.h, ROWS_LESS */
#define MEM_22          7499776         /* 1831 x 4096: 22 frame memories from the recorder's memory of 2026-12-06 (E91) */
#define MEM_15          8998912         /* 2197 x 4096: 15 */
#define MEM_OWN         12337152        /* the recorder's own (85 pct of a 14-bit frame) */
#define BTN_SECONDS     160             /* version 26: a clip started with the REC button ends here at the latest (the
                                           fast clock's limit less 15 s for the switch and the recorder's start) */
#define B1_SECONDS      75              /* test B1: the goal (60 s whole) and the files' change at 4 GB (H52): with table U a
                                           card gets about 68 MiB/s, its file reaches 4 GB after about 63 s */

/* the sample of huf_fit (2 lines every 32, every 32nd column, both components) with predictor pred, on the raw frame
   that is in memory now, its values >> shift. pred 1: the left neighbour of the same colour (as huf_fit); 4 to 7 also
   take the line above, which in the encoder's line is a line of the other colours. Returns how many differences. */
static int v25_hist(int shift, int pred, uint32_t * hist)
{
    uint32_t a = ((uint32_t) raw_info.buffer) & ~0x40000000;
    int pitch = RAW_W * 14 / 8, n = 0;
    if (shift < 0 || shift > 6 || pred < 1 || pred > 7 || raw_info.bits_per_pixel != 14 || raw_info.width != RAW_W
        || raw_info.height != RAW_H || raw_info.pitch != pitch || a < 0x00100000 || a + (uint32_t) (pitch * RAW_H) > 0x20000000)
    {
        return 0;
    }
    const uint8_t * base = (const uint8_t *) (a | 0x40000000);
    int x0 = (raw_info.active_area.x1 + 7) & ~7;
    int y0 = raw_info.active_area.y1 & ~1;
    if (x0 < 0 || y0 < 2 || x0 + RES_X > RAW_W || y0 + RES_Y > RAW_H)
    {
        return 0;
    }
    memset(hist, 0, HUF_SYMS * sizeof(uint32_t));
    for (int y = y0; y < y0 + RES_Y; y += 32)
    {
        for (int row = y; row < y + 2; row++)
        {
            for (int x = x0; x < x0 + RES_X; x += 32)
            {
                for (int j = 0; j < 2; j++)
                {
                    int px = raw_pixel(base, pitch, x + 2 + j, row) >> shift, ra = raw_pixel(base, pitch, x + j, row) >> shift;
                    int p = ra;
                    if (pred > 1)
                    {
                        int rb = raw_pixel(base, pitch, x + 2 + j, row - 1) >> shift;
                        int rc = raw_pixel(base, pitch, x + j, row - 1) >> shift;
                        p = pred == 2 ? rb : pred == 3 ? rc : pred == 4 ? ra + rb - rc : pred == 5 ? ra + ((rb - rc) >> 1)
                          : pred == 6 ? rb + ((ra - rc) >> 1) : (ra + rb) >> 1;
                    }
                    {
                        /* a difference of more than 14 bits has no code in a table of 15 categories (14-bit values with
                           the predictors 4 to 6 only): counted, and as one of 14 bits */
                        int cat = huf_cat(px - p);
                        if (cat >= HUF_SYMS)
                        {
                            v25_over14++;
                            cat = HUF_SYMS - 1;
                        }
                        hist[cat]++;
                    }
                    n++;
                }
            }
        }
    }
    return n;
}

/* table U (huf_free) and the limited table (huf_limit) for the sample with this shift and predictor; KiB a frame of
   RES_X x RES_Y with each (u_kb, ls_kb). Returns 1 with both in u_words, ls_words. */
static int v25_tables(int shift, int pred, const char * what)
{
    uint8_t bank[48];
    int n = v25_hist(shift, pred, v25_hist_n);
    if (n <= 0)
    {
        LOG("version 25, tables %s: the raw frame is not the one of the preset\n", what);
        return 0;
    }
    if (!huf_build_lim((const unsigned *) v25_hist_n, u_len, bank, huf_free))
    {
        LOG("version 25, tables %s: no table U\n", what);
        return 0;
    }
    memcpy(u_words, bank, sizeof(bank));
    if (!huf_build_lim((const unsigned *) v25_hist_n, ls_len, bank, huf_limit))
    {
        LOG("version 25, tables %s: no limited table\n", what);
        return 0;
    }
    memcpy(ls_words, bank, sizeof(bank));
    {
        /* as huf_frame_kb: 1/1000 bit a pixel (the bits are below 2^22), then KiB of RES_X x RES_Y */
        uint32_t bu = huf_bits((const unsigned *) v25_hist_n, u_len), bl = huf_bits((const unsigned *) v25_hist_n, ls_len);
        u_kb = (int) (bu * 1000 / (uint32_t) n * (RES_X * RES_Y / 4096) / 2000);
        ls_kb = (int) (bl * 1000 / (uint32_t) n * (RES_X * RES_Y / 4096) / 2000);
    }
    LOG("version 25, tables %s (values / %d, predictor %d, %d differences):\n", what, 1 << shift, pred, n);
    LOG("   table U %d KiB a frame, limited %d KiB (U = %d.%d pct of it); lengths U",
        u_kb, ls_kb, ls_kb ? u_kb * 100 / ls_kb : 0, ls_kb ? u_kb * 1000 / ls_kb % 10 : 0);
    for (int i = 0; i < HUF_SYMS; i++)
    {
        LOG(" %d", u_len[i]);
    }
    LOG(", limited");
    for (int i = 0; i < HUF_SYMS; i++)
    {
        LOG(" %d", ls_len[i]);
    }
    LOG("\n");
    return 1;
}

/* the guard of a clip: the JPEG part of a frame may take this much of the memory it is given before the recorder
   changes to the limited table */
static uint32_t v25_guard(void)
{
    uint32_t fm = v25_mem ? v25_mem : MEM_OWN;
    return (fm - CAPROWS_BYTES - ROWS_LESS_BYTES) / 100 * 92;
}

/* the encoder gets the fitted table for every compression from now on (1), or Canon's own again (0: returns how
   many compressions had the fitted one) */
static int enc_table(int on)
{
    struct lossless_test * lt = lossless_test5_get();
    int n = 0;
    if (lt)
    {
        if (on)
        {
            lt->table_frames = 0;
            lt->table = huf_words;
            if (v25_on)
            {
                /* version 25: table U with the limited one as the recorder's fallback, or the limited one alone (both
                   made for the clip's bit depth and predictor by v25_tables before the clip); the predictor */
                lt->table = v25_use_u ? u_words : ls_words;
                lt->table_safe = v25_use_u ? ls_words : 0;
                lt->guard_bytes = v25_use_u ? v25_guard() : 0;
                lt->pred_word = 0;      /* version 25.1: never 0x502 again (E93: it stalls the encoder) */
            }
        }
        else
        {
            lt->table = 0;
            n = lt->table_frames;
            lt->table_safe = 0;         /* version 25 */
            lt->guard_bytes = 0;
            lt->pred_word = 0;
        }
    }
    return n;
}

/* version 25: before a clip, the recorder's counters of version 25 */
static void v25_clip_begin(void)
{
    struct lossless_test * lt = lossless_test5_get();
    if (lt && sat_ok())
    {
        lt->guard_n = lt->guard_first = lt->jpg_max = lt->jpg_room = 0;
        lt->too_big_n = lt->too_big_first = lt->eoi_bad_n = lt->eoi_first = lt->pred_n = 0;
        lt->pause_ms[0] = lt->pause_ms[1] = lt->pause_n[0] = lt->pause_n[1] = 0;
        lt->split_calls[0] = lt->split_calls[1] = 0;
        /* version 25.4: the SD card's file change 512 MiB before the CF card's (camera, 2026-12-06 18:03: both at frame
           1530, 2 of 22 frame memories were left), and the recorder's SD read latch counters of this clip */
        lt->sd_early = v25_on ? 512u * 1024 * 1024 : 0;
        lt->sd_unlatch_n = lt->sd_create_retry_n = 0;
        lt->sd_wr_fail_n = lt->sd_wr_latch_n = lt->sd_wr_retry_n = lt->sd_wr_retry_ok = 0;     /* version 28.5 */
        lt->sd_wr_first_ret = 0;
    }
}

/* ---- version 25, test B2 (H57): the CF card's writing task sleeps twice in a real clip ---- */
struct pause25
{
    int at_ms, ms;                      /* when (ms into the clip) and how long */
    int set, done;                      /* asked for; free memories back where they were */
    int t0, free_before, min_free, min_at, back_ms, queued_max;
};
static struct pause25 p25[2];
static struct pause25 p25_b2[2];        /* version 26: B2's records for the verdict (the next clip sets p25 anew: zeros in
                                           the TEST B2 line of 2026-12-06 18:25) */
static int p25_on = 0;

static void pause25_begin(int on)
{
    memset(p25, 0, sizeof(p25));
    p25[0].at_ms = 5000;
    p25[0].ms = 800;
    p25[1].at_ms = 12000;
    p25[1].ms = 1500;
    p25_on = on;
}

/* while the clip is recorded, every 20 ms: el = ms since its first frame */
static void pause25_step(int el, const struct mlv_lite_status * st)
{
    struct lossless_test * lt = lossless_test5_get();
    if (!p25_on || !lt || !sat_ok())
    {
        return;
    }
    for (int i = 0; i < 2; i++)
    {
        struct pause25 * p = &p25[i];
        if (!p->set && el >= p->at_ms && (i == 0 || p25[0].set))
        {
            p->set = 1;
            p->t0 = el;
            p->free_before = p->min_free = st->free_slots;
            p->queued_max = st->queued_frames;
            lt->pause_ms[0] = (uint32_t) p->ms;
        }
        else if (p->set && !p->done)
        {
            if (st->free_slots < p->min_free)
            {
                p->min_free = st->free_slots;
                p->min_at = el - p->t0;
            }
            if (st->queued_frames > p->queued_max)
            {
                p->queued_max = st->queued_frames;
            }
            if (el - p->t0 > p->ms && st->free_slots >= p->free_before)
            {
                p->done = 1;
                p->back_ms = el - p->t0;
            }
        }
    }
}

static void pause25_log(int step)
{
    struct lossless_test * lt = lossless_test5_get();
    memcpy(p25_b2, p25, sizeof(p25));   /* version 26 */
    for (int i = 0; i < 2; i++)
    {
        const struct pause25 * p = &p25[i];
        LOG("version 25, step %d (B2): the CF task asleep %d ms at %d ms into the clip: %s; free frame memories %d before, "
            "fewest %d (%d ms after the start of the sleep)\n",
            step, p->ms, p->at_ms, p->set ? "asked" : "NOT reached", p->free_before, p->min_free, p->min_at);
        LOG("   frames waiting at most %d; free again as before after %d ms%s\n", p->queued_max, p->back_ms,
            p->set && !p->done ? " (NOT within the clip)" : "");
    }
    if (lt)
    {
        LOG("version 25, step %d (B2): sleeps done by the CF task %d, by the SD task %d\n", step, (int) lt->pause_n[0],
            (int) lt->pause_n[1]);
    }
}

/* after a clip of the run: what version 25 changed, as the recorder counted it */
static int b1_chunk_n[2], b1_chunk_us[2];       /* test B1, H52: the file changes at 4 GB of the first clip (24.6's figures) */
static int b1_slots = 0, b1_too_big = 0, b1_eoi = 0, b1_guard = 0;
static void v25_clip_log(int step)
{
    struct lossless_test * lt = lossless_test5_get();
    if (!lt || !sat_ok())
    {
        return;
    }
    if (step == 1)
    {
        for (int k = 0; k < 2; k++)
        {
            b1_chunk_n[k] = (int) lt->chunk246_n[k];
            b1_chunk_us[k] = (int) (lt->chunk246_fin_us[k] + lt->chunk246_new_us[k]);
        }
        b1_slots = (int) lt->slots_now;
        b1_too_big = (int) lt->too_big_n;
        b1_eoi = (int) lt->eoi_bad_n;
        b1_guard = (int) lt->guard_n;
    }
    LOG("version 25, step %d: table %s, predictor %d (scan word written %d times); frame memories of %d bytes: %d (%s)\n",
        step, v25_use_u ? "U (limited as the fallback)" : "limited", v25_pred, (int) lt->pred_n,
        lt->frame_mem_now ? (int) lt->frame_mem_now : MEM_OWN, (int) lt->slots_now, lt->frame_mem_now ? "the test's" : "the recorder's own");
    LOG("version 25, step %d: JPEG part of a frame: largest %d bytes of the %d it had; over the guard (%d): %d frames (first %d)\n",
        step, (int) lt->jpg_max, (int) lt->jpg_room, (int) lt->guard_bytes, (int) lt->guard_n, (int) lt->guard_first);
    LOG("version 25, step %d: frames that did not fit: %d (first %d); with no end mark: %d (first %d)\n", step,
        (int) lt->too_big_n, (int) lt->too_big_first, (int) lt->eoi_bad_n, (int) lt->eoi_first);
    LOG("version 25.4, step %d: SD file change %d MiB before the limit; the recorder cleared the SD read latch %d times, "
        "made the SD card's next file at the second try %d times\n", step, (int) (lt->sd_early >> 20),
        (int) lt->sd_unlatch_n, (int) lt->sd_create_retry_n);
    LOG("version 28.5, step %d: SD writes that failed before 4 GB: %d (the first returned %d), the read latch up at %d; written "
        "again %d, went through %d\n", step, (int) lt->sd_wr_fail_n, (int) lt->sd_wr_first_ret, (int) lt->sd_wr_latch_n,
        (int) lt->sd_wr_retry_n, (int) lt->sd_wr_retry_ok);
}

/* ---- raw rows (rows_pick.h; the recorder: mlv_lite.c, rows_task) ---- */
/* version 9: the number of raw rows is fixed (rows_pick.h, which worked one out from the figures of the clip before,
   is no longer used: on the camera its estimate ended the run of version 8 before the clip the run was for).
   By the camera's figures of 2026-12-03 (divider 12: the encoder 43975 us for 2160 rows; the copy 118 us a row):
   192 rows: encoder about 40.1 ms of the 41.7 a frame has, copy 22.6 ms, 121 MiB/s;
   256 rows: encoder about 38.8 ms, copy 30.2 ms, 129 MiB/s (the cards took 131 to 136 together).
   The recorder needs a multiple of 64 rows (rows_copy.h, rows_fit). */
#define ROWS_FIRST      192
#define ROWS_SECOND     256

/* the recorder copies the last `rows` rows of every frame of the clips from now on instead of compressing
   them (0: none any more) */
static int enc_rows_mode = 0;           /* version 10: how the rows of the next clip are written (lossless_test.h, rows_mode) */

static void enc_rows(int rows)
{
    struct lossless_test * lt = lossless_test5_get();
    if (lt)
    {
        if (rows)
        {
            lt->raw_frames = lt->raw_refused = lt->raw_err = lt->raw_late = 0;
            lt->raw_enc_us = lt->raw_copy_us = lt->raw_run_us = lt->raw_copy_max = 0;
            lt->split_n = lt->split_used = lt->split_whole = lt->split_noslot = 0;
            lt->split_regs = lt->split_end = lt->split_dropped = 0;
            lt->rows_mode = enc_rows_mode;
        }
        else
        {
            lt->arm_early = 0;          /* version 9: nothing asked of the recorder between the clips */
            lt->wd_on = 0;              /* version 12: likewise; the compressing task as Magic Lantern has it */
            lt->comp_prio = 0x0F;       /* (it is made so again when the next clip of any kind starts) */
        }
        lt->raw_rows = rows;
    }
}

/* what the recorder counted for the clip that has just ended */
static void enc_rows_take(struct clip * c)
{
    struct lossless_test * lt = lossless_test5_get();
    if (lt && c->rows)
    {
        int n = lt->raw_frames;
        c->r_frames = n;
        c->r_refused = lt->raw_refused;
        c->r_err = lt->raw_err;
        c->r_late = lt->raw_late;
        c->r_enc = n ? lt->raw_enc_us / n : 0;
        c->r_copy = n ? lt->raw_copy_us / n : 0;
        c->r_run = n ? lt->raw_run_us / n : 0;
        c->r_copy_max = lt->raw_copy_max;
        c->s_n = lt->split_n;
        c->s_used = lt->split_used;
        c->s_whole = lt->split_whole;
        c->s_noslot = lt->split_noslot;
        c->s_regs = lt->split_regs;
        c->s_end = lt->split_end;
        c->s_dropped = lt->split_dropped;
    }
}

/* GPClk1 on, ten frames, then the sensor timing to GPClk1. Returns R_OK with the fast clock on;
 * otherwise everything is back as it was (as far as that is allowed) and the return value says why. */
static int clock_on(struct clip * c)
{
    uint32_t old, v = 0;
    int ok = 0, e;

    if (c->word != div_word[0] && c->word != div_word[1])
    {
        return R_REGS;                  /* cannot happen; no other word is ever written */
    }
    gp1_word = c->word;
    old = cli();
    if (lv && !RECORDING && MEM(REG_7C) == REG_7C_NORMAL && MEM(GATE_REG) == GATE_NORMAL
        && MEM(GP1_DIV_REG) == 0 && MEM(GP1_EN_REG) == 0)
    {
        gp_changed = 1;
        MEM(GP1_DIV_REG) = gp1_word;
        MEM(GP1_EN_REG) = 1;
        ok = 1;
    }
    sei(old);
    if (!ok)
    {
        return R_REGS;
    }
    clock_touched = 1;
    if (MEM(GP1_DIV_REG) != gp1_word || MEM(GP1_EN_REG) != 1 || MEM(GATE_REG) != GATE_NORMAL)
    {
        LOG("GPClk1 on: reads %x / %x, 0xC0400028 = %x\n", MEM(GP1_DIV_REG), MEM(GP1_EN_REG), MEM(GATE_REG));
        restore_all();
        return R_GP;
    }
    e = wait_frames(btn_gp > 0 ? btn_gp : GP_FRAMES, 2000);      /* version 28: T2 of the final test run */
    if (e)
    {
        LOG("GPClk1 on: %s\n", end_text[e]);
        restore_all();
        return by_user(e) ? R_ENDED : R_GP;
    }

    ok = 0;
    old = cli();
    if (lv && !lv_lost && !RECORDING && !stop_request && !ml_shutdown_requested && lv_dispsize == 5
        && MEM(GATE_REG) == GATE_NORMAL && MEM(GP1_DIV_REG) == gp1_word && MEM(GP1_EN_REG) == 1)
    {
        gate_back = 0;
        gate_changed = 1;
        MEM(GATE_REG) = GATE_TEST;
        v = MEM(GATE_REG);
        if (v == 0)
        {
            /* The value did not stick and the register now reads like Canon's "sensor off". Later that
               could not be told from Canon's own 0, so it is undone here, where nothing else can run. */
            MEM(GATE_REG) = GATE_NORMAL;
            gate_changed = 0;
            gate_back = 1;
        }
        ok = 1;
    }
    sei(old);
    fast_since = get_ms_clock();
    c->gate_fast = v;
    if (!ok || v != GATE_TEST)
    {
        LOG("0xC0400028: %s, reads %x\n", ok ? "written" : "not written (conditions changed)", MEM(GATE_REG));
        restore_all();
        return R_GATE;
    }
    return R_OK;
}

/* ---- one clip ---- */

static const char * clip_name(const struct clip * c, char * buf, int size)
{
    snprintf(buf, size, "/%d %db%s%s", c->div, c->bits, c->table ? " T" : "", c->rows ? " R" : "");
    return buf;
}



/* version 16: Magic Lantern draws nothing in LiveView - no overlays, no live picture from the raw frame - while
   Canon's own symbols are on the screen (propvalues.c: lv_disp_mode is 1 then; zebra.c: get_global_draw wants 0).
   The INFO button steps through Canon's screens; one of them has no symbols. Returns 1 when they are off. */
extern volatile int idle_globaldraw_disable;
extern void display_filter_get_buffers(uint32_t ** src_buf, uint32_t ** dst_buf);     /* version 23 (vram.h) */
extern int GetSizeOfMaxRegion(int * max_region);        /* version 24.3 (Canon's, used by src/mem.c) */
static int info_presses = 0;
static int canon_symbols_off(void)
{
    for (int i = 0; i < 6 && lv_disp_mode; i++)
    {
        if (!lv || gui_menu_shown() || gui_state != GUISTATE_IDLE)
        {
            break;
        }
        module_send_keypress(MODULE_KEY_INFO);
        info_presses++;
        for (int k = 0; k < 8; k++)
        {
            msleep(100);
        }
    }
    return !lv_disp_mode;
}
static void log_draw_state(const char * when, int drawn)
{
    LOG("%s: live picture: Canon's symbols %s, global draw %d (setting %d, switched off by a module %d), screen idle %d, "
        "overlays may run %d, half-shutter %d, drawn so far %d\n", when, lv_disp_mode ? "ON (nothing is drawn)" : "off",
        get_global_draw(), get_global_draw_setting(), idle_globaldraw_disable, liveview_display_idle(), zebra_should_run(),
        get_halfshutter_pressed(), drawn);
    {
        /* version 23: what Magic Lantern's display filter has to work with. tweaks.c calls the recorder's picture
           function only when both buffers are there: the output buffer is 691 KB asked for when the filter comes
           on; the source is the buffer Canon's LiveView wrote before the one it writes now, so it stays 0 until
           that address has changed once since the camera was switched on. */
        struct lossless_test * lt = lossless_test5_get();
        uint32_t * src = 0, * dst = 0;
        int counted = lt && sat_ok();
        display_filter_get_buffers(&src, &dst);
        LOG("%s: display filter: source buffer %x, output buffer %x, Canon's LiveView writes to %x; asked %d times, yes %d\n", when,
            (uint32_t) src, (uint32_t) dst, shamem_read(0xC0F04508), counted ? (int) lt->view_ask : -1, counted ? (int) lt->view_yes : -1);
        {
            /* version 24.3: the pool the output buffer comes from when the shooting memory cannot give it */
            int big = 0;
            GetSizeOfMaxRegion(&big);
            LOG("%s: AllocateMemory %d KiB free, its largest free block %d KiB (the output buffer needs 676)\n", when,
                GetFreeMemForAllocateMemory() >> 10, big >> 10);
        }
    }
}
static void log_speed(const char * name, int v)
{
    if (v < 0)
    {
        LOG("%s-%d.%02d", name, (-v) / 100, (-v) % 100);     /* version 24 */
        return;
    }
    LOG("%s%d.%02d", name, v / 100, v % 100);
}

/* registers after a clip: a register that does not read its normal value gets its write-back up to two more times */
static void write_back_check(struct clip * c)
{
    uint32_t old;
    c->gate_after = MEM(GATE_REG);
    for (int i = 0; i < 2 && gate_back == 1 && c->gate_after != GATE_NORMAL && c->gate_after != 0; i++)
    {
        old = cli();
        gate_changed = 1;
        gate_back_locked();
        sei(old);
        c->gate_after = MEM(GATE_REG);
    }
    c->div_after = MEM(GP1_DIV_REG);
    c->en_after = MEM(GP1_EN_REG);
    for (int i = 0; i < 2 && (c->div_after != 0 || c->en_after != 0); i++)
    {
        old = cli();
        gp_changed = 1;
        gp_off_locked();
        sei(old);
        c->div_after = MEM(GP1_DIV_REG);
        c->en_after = MEM(GP1_EN_REG);
    }
}

/* Records one clip. `k`: its number (1...), for the log. */
static void run_clip(struct clip * c, int k)
{
    struct mlv_lite_status st;
    struct mlv_lite_timing tm, tm_end;
    struct per p;
    char name[16];
    int e, started = 0, switched = 0, hook0 = hook_calls, frames_back;
    int normal = c->div == 16;          /* the clip with the normal clock: no clock register is written */
    int fps = c->fps;
    int expect = c->period;
    int stall_ms = STALL_MS;
    uint32_t clip_us = 0;
    clip_temp0 = clip_temp_max = TEMP_C(efic_temp);     /* version 26 */

    clip_name(c, name, sizeof(name));
    c->sig_base = c->sig_fast = c->sig_first = c->sig_min = c->sig_after = -1;
    c->min_free = -1;
    hook_restored = 0;
    hook_gate = 0;
    gate_back = 0;
    lv_lost = 0;
    clock_touched = 0;
    memset(&st, 0, sizeof(st));
    memset(&tm, 0, sizeof(tm));
    memset(&tm_end, 0, sizeof(tm_end));

    LOG("\n--- clip %d (%s): sensor clock 384 MHz / %d, %dx%d, %d bit, %d frames wanted, live picture while recording %s\n", k, name,
        c->div, RES_X, RES_Y, c->bits, c->target, c->noview ? "off" : "on");
    if (c->table)
    {
        LOG("this clip: the encoder gets a Huffman table fitted to the picture instead of Canon's own\n");
    }
    if (c->rows)
    {
        LOG("this clip: the last %d rows of every frame are copied as they are (raw rows), the encoder gets the %d above them\n",
            c->rows, RES_Y - c->rows);
    }

    /* ---- the camera as it has to be, with the normal clock */
    c->refuse = wait_normal(READY_LIMIT_MS, 1, "before");
    if (c->refuse == R_OK)
    {
        c->refuse = cards_ready();
    }
    /* frame slots: after a start it refused, the recorder of this package takes its memory again by itself
       within a second or two (version 6; on the camera version 5 had "slots 0" from then on) */
    for (int w = 0; c->refuse == R_OK && rd_st.total_slots < 2 && w < 60 && !ml_shutdown_requested && !stop_request; w++)
    {
        msleep(100);
        rec_status(&rd_st);
    }
    btn_step(5);
    LOG("before: %s; zoom x%d, preset state %d, recorder state %d, %dx%d, lossless %d, slots %d\n",
        c->refuse == R_OK ? "ready" : refuse_text[c->refuse], rd_zoom, rd_crop, rd_st.state, rd_st.res_x, rd_st.res_y,
        rd_st.lossless, rd_st.total_slots);
    LOG("before: registers %x %x %x %x, window %x, timers %x / %x, frame period %d us\n",
        rd_7c, rd_gate, rd_div, rd_en, rd_win, rd_ta, rd_tb, rd_mean);
    LOG("before: raw frame %dx%d, %d bit, picture from %d,%d; free: CF %d MB, SD %d MB\n", raw_info.width, raw_info.height,
        raw_info.bits_per_pixel, raw_info.active_area.x1, raw_info.active_area.y1, rd_cf_mb, rd_sd_mb);
    log_preview("before");
    if (k == 1)
    {
        log_frame_regs("before");       /* to compare with, should the frame period be another after a clip */
        log_display("before");
        /* the recorder's own test compressions while idle (one every 2 s), asked for when the run started:
           up to 5 s more for two of them */
        if (c->refuse == R_OK)
        {
            struct lossless_test * lt = lossless_test5_get();
            for (int w = 0; lt && !btn_mode && lt->count < 2 && w < 50 && !ml_shutdown_requested && !stop_request; w++)
            {
                msleep(100);
            }
        }
        enc_probe_log("idle, normal clock");
    }
    if (c->refuse == R_OK)
    {
        /* version 6: what the frame's memory holds is measured and saved, once per run; in the other clips
           only the offset for the picture reading is looked up. Nothing of it stops the clip. */
        if (!diag_done[DIV_NORMAL] && !btn_mode)        /* version 27: no scan and no dump for the REC button */
        {
            diag_done[DIV_NORMAL] = 1;
            frame_diag("before", "A:/U6_N.RAW");
            if (scan_bad)
            {
                ab_wanted = 1;
            }
        }
        else
        {
            sig_align();
            log_scale_regs("before");
        }
        c->sig_base = raw_signal_wait();
        rec_timing(&tm);
        c->idle_comp_us = tm.last_us;
        LOG("before: picture %d above dark (%d - %d) read at byte offset %d, test compression %d us (%d bytes), ISO %d, shutter code %d, aperture code %d\n",
            c->sig_base, sig_centre, sig_dark, sig_off, tm.last_us, tm.last_bytes, lens_info.iso, lens_info.raw_shutter, lens_info.raw_aperture);
        if (c->sig_base < 0)
        {
            c->refuse = R_RAW;
        }
    }
    btn_step(6);
    if (c->refuse == R_OK && c->table)
    {
        if (!lossless_test5_get())
        {
            c->refuse = R_MLV;
        }
        else if (!huf_fit(14 - c->bits))
        {
            c->refuse = R_TABLE;
        }
        else if (v25_on && !v25_tables(14 - c->bits, v25_pred, "for this clip"))
        {
            c->refuse = R_TABLE;        /* version 25: table U and the limited one for the clip's bit depth and predictor */
        }
        else
        {
            c->kb_fit = v25_on ? (v25_use_u ? u_kb : ls_kb) : huf_kb_fit;
            c->kb_canon = huf_kb_canon;
        }
    }
    out_flush();
    if (c->refuse != R_OK)
    {
        return;                         /* nothing was changed */
    }

    btn_step(7);
    /* ---- the fast clock (not in the clip with the normal clock) */
    c->tried = 1;
    if (!normal)
    {
        c->refuse = clock_on(c);
        switched = c->refuse == R_OK;
    }
    btn_step(8);
    if (switched)
    {
        e = wait_period(expect, SETTLE_LIMIT_MS, &c->fast_mean);
        if (e)
        {
            restore_all();              /* at once */
            LOG("after the switch: %s, frame period %d us\n", end_text[e], c->fast_mean);
            c->refuse = by_user(e) ? R_ENDED : R_FAST;
        }
    }
    btn_step(9);
    if (c->refuse == R_OK && switched)
    {
        /* Version 6: measured and saved once per divider and run; whatever is read, the clip is recorded. */
        int dv = c->div == 12 ? 0 : 1;
        if (!diag_done[dv] && !btn_mode)   /* version 27: no scan and no dump for the REC button */
        {
            diag_done[dv] = 1;
            frame_diag(dv ? "fast clock /13" : "fast clock /12", dv ? "A:/U6_13.RAW" : "A:/U6_12.RAW");
        }
        else
        {
            sig_align();
            log_scale_regs("fast clock on");
        }
        c->sig_fast = raw_signal_wait();
        LOG("fast clock on: 0xC0400028 reads %x, frame period %d us, picture %d above dark (%d - %d) read at byte offset %d\n",
            MEM(GATE_REG), c->fast_mean, c->sig_fast, sig_centre, sig_dark, sig_off);
    }

    /* ---- the clip */
    if (c->refuse == R_OK)
    {
        int t0 = get_ms_clock(), t_prev = t0, idle = 0, last_seen = frames_seen, prep = 0;
        hook0 = hook_calls;
        {
            struct lossless_test * lt = lossless_test5_get();
            if (lt)
            {
                lt->clip_err_count = lt->clip_err_code = lt->clip_err_frame = lt->clip_err_buf = lt->clip_err_bytes = 0;
                lt->clip_err_us = 0;
                lt->vs_n = lt->cp_n = 0;        /* version 8: the capture of this clip, frame by frame */
            }
        }
        arm_begin(c);                   /* version 9: the early capture start, and the recorder's counters for it */
        v25_clip_begin();               /* version 25 */
        pause25_begin(c->pauses);
        if (c->table)
        {
            enc_table(1);               /* until the recorder is idle again (below: "everything back") */
        }
        if (c->rows)
        {
            enc_rows_mode = c->rmode;
            enc_rows(c->rows);          /* likewise */
        }
        btn_step(10);
        if (gui_menu_shown())
        {
            c->end = E_MENU;            /* the recorder's start would close it (see E_MENU) */
        }
        else if ((c->noview ? view_off() : (void) 0), !mlv_lite_test_rec(MLV_LITE_REC_START | MLV_LITE_REC_KEEP_RAW))
        {
            c->end = E_NOSTART;
        }
        else
        {
            for (;;)
            {
                msleep(20);
                int now = get_ms_clock();
                int seen = frames_seen;
                if (seen != last_seen)
                {
                    last_seen = seen;
                    idle = 0;
                }
                else
                {
                    idle += now - t_prev;
                }
                t_prev = now;
                rec_status(&st);
                if (st.state == 2)                                      { started = 1; break; }
                if (st.state == 4)                                      { c->end = E_PREREC; break; }
                if (st.state != 0)                                      prep = 1;
                if ((e = ended()))                                      { c->end = e; break; }
                if (gui_menu_shown())                                   { c->end = E_MENU; break; }
                if (lv_dispsize != 5 || !is_movie_mode())               { c->end = E_MODE; break; }
                if (idle >= stall_ms)                                   { c->end = E_STALL; break; }
                if (switched && MEM(GATE_REG) != GATE_TEST)             { c->end = E_GATE; break; }
                /* idle again after "preparing", or never anything but idle: the recorder gave up */
                if (st.state == 0 && (prep || now - t0 > 1500))         { c->end = E_NOSTART; break; }
                if (now - t0 >= START_LIMIT_MS)                         { c->end = E_NOSTART; break; }
            }
        }
    }
    if (c->refuse == R_OK)
    {
        /* version 6: did the recorder keep its description of the raw frame, and if it did not start, why */
        if (rec_mem(MLV_LITE_MEM_REPORT))
        {
            c->start_refusal = rec_m.start_refusal;
            c->kept_raw = rec_m.kept_raw;
        }
        else
        {
            c->start_refusal = -1;
        }
    }
    if (started)
    {
        int t_rec = get_ms_clock(), t_prev = t_rec, idle = 0, last_seen = frames_seen;
        int next_log = 1000, next_sig = 600;
        int target_ms = c->target * 1000 / fps * 1000 + c->target * 1000 % fps * 1000 / fps;
        int limit_ms = target_ms + target_ms * 3 / 10 + 5000;
        int sec_frames = 0, armed = 0;

        c->ran = 1;
        if (btn_mode && btn_rec_ms < 0)
        {
            btn_rec_ms = get_ms_clock() - btn_t0;  /* version 27 (A2): from the REC key to "recording" */
            btn_step(11);
            ev_add(7, 2, btn_rec_ms);
        }
        c->slots = st.total_slots;
        per_take(&p, expect);
        for (;;)
        {
            msleep(20);
            int now = get_ms_clock();
            int el = now - t_rec;
            int seen = frames_seen;
            uint32_t gate = MEM(GATE_REG);
            if (seen != last_seen)
            {
                last_seen = seen;
                idle = 0;
            }
            else
            {
                idle += now - t_prev;
            }
            t_prev = now;

            rec_status(&st);
            if (st.state == 2)
            {
                c->frames = st.frames;
                if (c->min_free < 0 || st.free_slots < c->min_free)
                {
                    c->min_free = st.free_slots;
                }
            }
            if (st.buffer_full)   c->buffer_full = 1;
            if (st.card_error[0]) c->card_error[0] = 1;
            if (st.card_error[1]) c->card_error[1] = 1;
            rec_timing(&tm);
            if (c->sat && st.state == 2)
            {
                sat_step(el, &st);      /* version 21: the phases of the saturated clip */
            }
            if (st.state == 2)
            {
                pause25_step(el, &st);  /* version 25, test B2 (only when that clip asked for it) */
            }
            if (!armed && st.state == 2 && st.frames >= c->probe_from)
            {
                armed = 1;
                enc_probe_arm(PROBE_FRAMES);    /* the next compressions are timed stage by stage */
            }

            e = 0;
            if (st.state != 2 || st.buffer_full)                            e = E_RECORDER;
            else if (ended())                                               e = ended();
            else if (lv_dispsize != 5 || !is_movie_mode())                  e = E_MODE;
            else if (idle >= stall_ms)                                      e = E_STALL;
            else if (switched && gate != GATE_TEST)                         e = E_GATE;
            else if (switched && now - fast_since >= FAST_LIMIT_MS)         e = E_TIME;
            else if (btn_mode && btn_stop)                                  e = E_BUTTON;   /* version 26 */
            else if (TEMP_C(efic_temp) >= TEMP_STOP_C)                      e = E_HOT;      /* version 26 */
            else if (tm.overrun && !c->sat)                                 e = E_BEHIND;
            /* version 25.3: with the run of version 25 the recorder watches the frames' size itself (from 92 pct of a
               frame's room the table with the length limits; a frame that does not fit is dropped and counted):
               the clip ends only when more than 48 frames (2 s) did not fit. The old rule (3/4 of the frame memory)
               ended every clip after 24 frames with frame memories of 7,499,776 bytes (camera, 2026-12-06 17:44) */
            else if (c->table && !v25_on && st.frames >= 24 && tm.last_bytes > st.frame_size / 4 * 3)   e = E_BIG;
            else if (v25_on && lossless_test5_get() && lossless_test5_get()->too_big_n > 48)      e = E_BIG;
            else if (st.frames >= c->target)                                e = E_DONE;
            else if (el >= limit_ms)                                        e = E_TIME;

            if (!e && el >= next_sig)
            {
                int s = raw_signal();
                next_sig += 500;
                if (c->sig_first < 0)
                {
                    c->sig_first = c->sig_min = s;
                }
                else if (s >= 0)
                {
                    if (s < c->sig_min) c->sig_min = s;     /* for the log only (version 6) */
                }
            }

            /* The recorder is ending the clip itself (it calls the hook before it pauses LiveView, and with
               its memory full it does that while it still says "recording"): whatever was seen above -
               LiveView off, no frames, 0xC0400028 back at 0xFB - is that, and nothing else. */
            if (hook_calls != hook0)
            {
                e = E_RECORDER;
            }
            if (e)
            {
                c->end = e;
                break;
            }

            if (el >= next_log)
            {
                next_log += 1000;
                per_take(&p, expect);
                c->per_n += p.n;
                clip_us += p.sum;
                c->per_out += p.out;
                if (p.n && (!c->per_min || p.min < c->per_min)) c->per_min = p.min;
                if (p.max > c->per_max) c->per_max = p.max;
                LOG("%3d s: %4d frames (+%d), free %d of %d, queued %d, CF ", el / 1000, st.frames, st.frames - sec_frames,
                    st.free_slots, st.total_slots, st.queued_frames);
                log_speed("", st.speed[0]);
                log_speed(" SD ", st.speed[1]);
                if (btn_mode)
                {
                    /* version 27 (C2): REC m:ss on the screen; BUFFER when few frame memories are free */
                    int s27 = el / 1000;
                    bmp_printf(FONT(FONT_MED, COLOR_WHITE, COLOR_RED), 20, 40, " REC %d:%02d %s", s27 / 60, s27 % 60,
                        st.free_slots < 4 ? "BUFFER " : "");
                }
                if (TEMP_C(efic_temp) > clip_temp_max)
                {
                    clip_temp_max = TEMP_C(efic_temp);  /* version 26 */
                }
                LOG(", comp %d us (max %d, over %d, late %d, behind %d), size %d pct, period %d (%d..%d), picture %d, %d C\n",
                    tm.last_us, tm.max_us, tm.over_period, tm.late_compression, tm.overrun, st.compression_pct,
                    p.mean, p.min, p.max, c->sig_first < 0 ? -1 : raw_signal(), TEMP_C(efic_temp));
                sec_frames = st.frames;
                if (el / 1000 == 2 || el / 1000 == 12 || el / 1000 == 41)    /* version 23: 41 s = the saturated clip's last phase */
                {
                    struct lossless_test * lt16 = lossless_test5_get();
                    log_draw_state("      ", lt16 ? lt16->view_n : -1);
                }
            }
        }
        c->ms = get_ms_clock() - t_rec;
        if (c->sat)
        {
            sat_finish(c, &st);         /* version 21 */
        }
        enc_probe_stop();
        if (c->end == E_BIG)
        {
            enc_table(0);               /* Canon's table for whatever is compressed from now on */
        }
        /* the frame periods of the clip (the hook has closed the row if the recorder ended the clip) */
        per_take(&p, PERIOD_24);
        c->per_n += p.n;
        clip_us += p.sum;
        c->per_out += p.out;
        if (p.n && (!c->per_min || p.min < c->per_min)) c->per_min = p.min;
        if (p.max > c->per_max) c->per_max = p.max;
        c->per_mean = c->per_n ? (int) ((clip_us + c->per_n / 2) / c->per_n) : 0;
        c->speed[0] = st.speed[0];
        c->speed[1] = st.speed[1];
        rec_timing(&tm_end);
    }

    /* ---- the end of the clip: the clock back, the recorder stopped.
       A clip that is ended from here in good order (complete, a frame compressed too late, time limit, entry
       selected again) has its
       last frame let through first: stop request (the recorder says "finishing" at once and takes no
       further frame; it pauses LiveView two frames later at the earliest), LAST_FRAME_MS, then the clock.
       Everything else: the clock at once. When the recorder is ending the clip itself, its task puts the
       clock back before it pauses LiveView (uhd32_pause_hook), or finds that done. */
    if (c->refuse == R_OK)
    {
        int t0, w;
        int last_first = started && (c->end == E_DONE || c->end == E_STOP || c->end == E_TIME || c->end == E_BEHIND);
        if (!last_first)
        {
            restore_all();
        }
        if (started && c->end != E_RECORDER)
        {
            mlv_lite_test_rec(0);
        }
        if (last_first)
        {
            msleep(LAST_FRAME_MS);
            restore_all();
        }

        /* until the recorder is idle: it writes out what it has in memory, then LiveView comes back */
        t0 = get_ms_clock();
        for (;;)
        {
            msleep(50);
            rec_status(&st);
            if (st.state == 0 && !RECORDING) break;
            w = get_ms_clock() - t0;
            if (w >= FINISH_LIMIT_MS) break;
            if (ml_shutdown_requested && w >= 2000) break;
            /* a recorder that records now (it started late, or started another clip by itself) is told to stop */
            if ((st.state == 2 && !st.buffer_full) || st.state == 4) mlv_lite_test_rec(0);
        }
        c->finish_ms = get_ms_clock() - t0;
    }

    /* ---- everything back (does nothing where it is already back) */
    restore_all();
    view_on();
    sat_off();                          /* version 21 */
    {
        int with_table = enc_table(0);
        c->table_frames = c->table ? with_table : 0;
    }
    enc_rows_take(c);
    arm_take(c);
    enc_rows(0);
    c->hook = hook_restored;
    c->gate_hook = hook_gate;
    if (clock_touched)
    {
        write_back_check(c);
    }
    else
    {
        c->gate_after = MEM(GATE_REG);
        c->div_after = MEM(GP1_DIV_REG);
        c->en_after = MEM(GP1_EN_REG);
    }
    c->wb = gate_back;

    /* ---- the figures of the clip */
    rec_status(&st);
    rec_timing(&tm);
    if (started)
    {
        if (tm.frames < tm_end.frames)
        {
            tm = tm_end;                /* the recorder has started another clip since: the figures of this one as last seen */
        }
        else if (st.state == 0 && st.frames >= c->frames)
        {
            c->frames = st.frames;
            if (st.buffer_full)   c->buffer_full = 1;
            if (st.card_error[0]) c->card_error[0] = 1;
            if (st.card_error[1]) c->card_error[1] = 1;
        }
        c->comp_n = tm.frames;
        c->comp_mean = tm.frames ? tm.sum_us / tm.frames : 0;
        c->comp_max = tm.max_us;
        c->comp_over = tm.over_period;
        c->comp_err = tm.errors;
        {
            struct lossless_test * lt = lossless_test5_get();
            if (lt)
            {
                /* frames that came out larger than they may be are not among the compressor's errors */
                if (lt->clip_err_count > c->comp_err) c->comp_err = lt->clip_err_count;
                c->err_code = lt->clip_err_code;
            }
        }
        c->late = tm.late_compression;
        c->unshrunk = tm.unshrunk;
        c->overrun = tm.overrun;
        c->kb_frame = tm.frames ? tm.sum_kb / tm.frames : 0;
        c->max_kb = tm.max_bytes / 1024;
        c->rate = c->kb_frame * fps / 10240;
    }

    /* ---- LiveView back with the normal clock, the picture back */
    if (ml_shutdown_requested)
    {
        c->after_code = R_ENDED;
    }
    else
    {
        c->after_code = wait_normal(c->end == E_LV ? 2000 : READY_LIMIT_MS, 0, "after");
        c->after_first = nr_first;
        c->refreshed = nr_refreshed;
    }
    c->after_mean = rd_mean;
    /* Frames come again with the preset in place: at the frame period of the preset, or - as after each clip
       of version 1.0 on the camera - at another one, which a new set-up of LiveView did not put right either.
       The second does not spoil the clip that was recorded; it only means that no further clip can be tried. */
    frames_back = c->after_code == R_OK || (c->after_code == R_PERIOD && rd_mean > 0);
    c->lv_back = frames_back && regs_normal();
    c->back = c->after_code == R_OK && regs_normal();
    c->sig_after = frames_back ? raw_signal_wait() : -1;
    /* version 13: the capture channel did not move at any vsync call kept, or the picture is all but gone */
    /* version 27 (A1): in a clip with the REC button the scene moves (camera, 2026-12-06 19:49: before 10403, after 1250,
       the picture there the whole clip): only a capture channel that stood still is a lost picture */
    c->picture_lost = c->ran && (cap_trace_dead()
        || (!btn_mode && frames_back && c->sig_base >= 100 && c->sig_after >= 0 && c->sig_after * 8 < c->sig_base));

    c->ok = c->ran && c->end == E_DONE && c->frames >= c->target && !c->buffer_full && !c->card_error[0] && !c->card_error[1]
        && !c->comp_err && !c->overrun && near(c->per_mean, expect, c->target >= 300 ? CLIP_TOL : SHORT_TOL) && c->lv_back && !c->picture_lost
        && (normal || c->wb == 1) && c->gate_after == GATE_NORMAL && c->div_after == 0 && c->en_after == 0;
    if (c->rows && (!c->r_frames || c->r_refused || c->r_err))
    {
        c->ok = 0;                      /* frames of the clip do not have their raw rows */
    }
    if (c->rows && c->rmode == 1 && (c->s_regs || c->s_end || !c->s_used || c->a_short))
    {
        c->ok = 0;                      /* version 10: a capture did not put the rows where they belong */
    }
    if (c->sat)
    {
        c->ok = 0;                      /* version 21: a clip that only measures: frames were dropped on purpose */
    }

    /* ---- the log */
    if (c->refuse != R_OK)
    {
        LOG("NOT RECORDED: %s\n", refuse_text[c->refuse]);
    }
    else
    {
        LOG("end: %s after %d ms, %d frames (wanted %d), recorder idle %d ms later\n", end_text[c->end], c->ms, c->frames,
            c->target, c->finish_ms);
        LOG("version 26: camera temperature %d C at the clip's start, highest %d C, now %d C (raw %d); a clip ends at %d C\n",
            clip_temp0, clip_temp_max, TEMP_C(efic_temp), efic_temp, TEMP_STOP_C);
        LOG("start: the recorder %s; its reason for a start that ended before the first frame: %s\n",
            c->kept_raw ? "kept its description of the raw frame" : "detected the raw frame anew (or does not say)", start_text(c->start_refusal));
    }
    if (started)
    {
        LOG("frame period while recording: mean %d us over %d (%d..%d), %d more than a tenth off; expected %d\n",
            c->per_mean, c->per_n, c->per_min, c->per_max, c->per_out, expect);
        LOG("compression: %d frames, mean %d us, max %d us, %d longer than a frame period (%d us), %d errors, late %d, slot kept %d\n",
            c->comp_n, c->comp_mean, c->comp_max, c->comp_over, tm.period_us, c->comp_err, c->late, c->unshrunk);
        LOG("compressed too late (the sensor may have written over the frame meanwhile): %d frames\n", c->overrun);
        {
            struct lossless_test * lt = lossless_test5_get();
            if (lt && (lt->clip_err_count || c->comp_err))
            {
                LOG("frames not taken: %d; the last: code %d, frame %d of the clip, full-size buffer %d, the call took %d us, size %d\n",
                    lt->clip_err_count, lt->clip_err_code, lt->clip_err_frame, lt->clip_err_buf, (int) lt->clip_err_us, lt->clip_err_bytes);
                LOG("   the compressor's last failed call (%d since power-on): code %d, the encoder reported %d bytes, its output at %x begins %x, its input at %x\n",
                    lt->err_count, lt->err_code, (int) lt->err_out, lt->err_wr, lt->err_word, lt->err_rd);
                LOG("   (-2: encoder not done after 1 s; -3: output does not begin c4ffd8ff; -4: raw rows not copied; -5: larger than uncompressed; -6: larger than a slot)\n");
            }
        }
        if (c->table)
        {
            LOG("Huffman table fitted to the picture: written for %d compressions; a frame by the sample: %d KiB, with Canon's %d KiB\n",
                c->table_frames, c->kb_fit, c->kb_canon);
        }
        if (c->rows && c->rmode)
        {
            LOG("raw rows: %d a frame (%d KiB), written by %s; the encoder's call %d us a frame (%d frames)\n", c->rows,
                c->rows * (RAW_W * 14 / 8) / 1024, c->rmode == 1 ? "the capture" : "NOBODY (control clip: no picture in them)",
                c->r_enc, c->r_frames);
        }
        if (c->rows && c->rmode == 1)
        {
            LOG("   captures started so: %d; frames with their rows from the capture: %d, compressed whole instead: %d\n",
                c->s_n, c->s_used, c->s_whole);
            LOG("   no slot free at a capture start: %d; registers not as set: %d; capture not at its end: %d; slots given back: %d\n",
                c->s_noslot, c->s_regs, c->s_end, c->s_dropped);
        }
        if (c->rows && !c->rmode)
        {
            LOG("raw rows: %d a frame (%d KiB), %d frames made so, %d not (frame size or no task), %d copies not made in time\n",
                c->rows, c->rows * (RES_X * 14 / 8) / 1024, c->r_frames, c->r_refused, c->r_err);
            LOG("raw rows: the encoder's call %d us a frame; the copy done %d us after it was asked for (longest %d), of which it ran %d;\n",
                c->r_enc, c->r_copy, c->r_copy_max, c->r_run);
            LOG("   %d copies were done only after the encoder (the compression figures above count a frame until both are done)\n",
                c->r_late);
        }
        arm_log(c);
        enc_probe_log(name);
        /* version 8: every entry for a clip with the divider 12 and for one that did not get to its end */
        cap_trace_log(name, c->div == 12 || c->end != E_DONE || c->comp_err);
        wr_trace_log(name, c->rows || c->end != E_DONE || c->comp_err);
        if (c->sat)
        {
            sat_log(c);                 /* version 21 */
        }
        LOG("data: %d KiB per frame (largest %d), ", c->kb_frame, c->max_kb);
        log_speed("", c->rate);
        log_speed(" MiB/s produced; written at the end: CF ", c->speed[0]);
        log_speed(", SD ", c->speed[1]);
        LOG(" MiB/s\n");
        LOG("buffer: %d slots, fewest free %d, memory full %d, card errors %d / %d\n", c->slots, c->min_free, c->buffer_full,
            c->card_error[0], c->card_error[1]);
        LOG("picture above dark: before %d, fast clock %d, first in the clip %d, least in the clip %d, afterwards %d\n",
            c->sig_base, c->sig_fast, c->sig_first, c->sig_min, c->sig_after);
    }
    if (clock_touched)
    {
        if (c->hook)
        {
            LOG("clock back: by the recorder's task before it paused LiveView (0xC0400028 read %x there)", c->gate_hook);
        }
        else
        {
            LOG("clock back: by this module's task");
        }
        LOG("; now %x, GPClk1 %x / %x; write-back %d%s\n", c->gate_after, c->div_after, c->en_after, c->wb,
            c->wb == -1 ? " (0xC0400028 left to the camera: LiveView was off by then, or the register read 0)" : "");
    }
    LOG("after: %s; registers %x %x %x %x, frame period %d us (%d..%d), picture %d above dark\n",
        c->after_code == R_OK ? "LiveView back" : refuse_text[c->after_code], rd_7c, rd_gate, rd_div, rd_en,
        c->after_mean, rd_min, rd_max, c->sig_after);
    if (c->refreshed)
    {
        LOG("after: the frame period was %d us at first; LiveView was set up anew\n", c->after_first);
    }
    LOG("clip %d (%s): %s%s\n", k, name, c->ok ? "ok" : "NOT ok", c->picture_lost ? " - PICTURE LOST" : "");
    out_flush();
}

/* ---- the run ---- */

static void say_refused(const struct clip * c)
{
    switch (c->refuse)
    {
        case R_STATE:
            NotifyBox(10000, "UHD32: %s.\nNeeds LiveView in movie mode.\nNothing written.",
                !is_movie_mode() ? "not in movie mode" : !lv ? "LiveView is off" : RECORDING ? "the camera is recording" : "menu open");
            break;
        case R_MLV:
            NotifyBox(15000, "UHD32: mlv_lite on the card is not\nthe UHD32 build (or not loaded).\nNothing written.");
            break;
        case R_CROP:
        case R_PRESET:
            NotifyBox(15000, "UHD32: Movie > Crop mode: choose\nUHD 1:1 x5 (clock /12).\nNothing written.");
            break;
        case R_RAWOFF:
            NotifyBox(10000, "UHD32: Movie menu: RAW video\nmust be ON. Nothing written.");
            break;
        case R_BUSY:
            NotifyBox(10000, "UHD32: the recorder is busy\n(state %d). Nothing written.", rd_st.state);
            break;
        case R_FORMAT:
            NotifyBox(15000, "UHD32: RAW video > Data format\nmust be lossless.\nNothing written.");
            break;
        case R_ZOOM:
            NotifyBox(15000, "UHD32: the UHD preset is not active\n(zoom x%d, state %d).\nNothing written.", rd_zoom, rd_crop);
            break;
        case R_SIZE:
            if (!raw_there())
            {
                /* version 22: 95 characters, lines of 34, 29 and 30 */
                NotifyBox(30000, "UHD32: no raw frame from LiveView.\nSwitch the camera off and on,\nselect again. Nothing written.");
            }
            else
            {
                NotifyBox(15000, "UHD32: size is %dx%d, not\n%dx%d. RAW video: 4096, 16:9.\nNothing written.",
                    rd_st.res_x, rd_st.res_y, RES_X, RES_Y);
            }
            break;
        case R_SPAN:
            NotifyBox(15000, "UHD32: RAW video > Card Spanning\nmust be ON (CF + SD).\nNothing written.");
            break;
        case R_REGS:
            NotifyBox(15000, "UHD32: registers hold %x %x %x %x,\nnot 10 fb 0 0. Nothing written.", rd_7c, rd_gate, rd_div, rd_en);
            break;
        case R_WINDOW:
            /* Magic Lantern's FPS override writes the frame timers past crop_rec, every 100 ms */
            NotifyBox(15000, "UHD32: window %x, timers\n%x / %x: not the preset.\nFPS override OFF? Nothing written.", rd_win, rd_ta, rd_tb & 0xFFFF);
            break;
        case R_PERIOD:
            /* Magic Lantern's FPS override; or LiveView as it came back after a clip (the camera, 2026-12-02: 60427 us) */
            NotifyBox(15000, "UHD32: frame period %d us, not\n%d. FPS override OFF? Else camera\noff/on. Nothing written.", rd_mean, PERIOD_24);
            break;
        case R_CARDS:
            NotifyBox(15000, "UHD32: needs both cards:\nCF %s, SD %s.\nNothing written.", rd_cf ? "is there" : "is MISSING",
                rd_sd ? "is there" : "is MISSING");
            break;
        case R_SPACE:
            NotifyBox(15000, "UHD32: free: CF %d MB (needs %d),\nSD %d MB (needs %d).\nNothing written.",
                rd_cf_mb, CF_MIN_MB, rd_sd_mb, SD_MIN_MB);
            break;
        case R_DARK:
            NotifyBox(15000, "UHD32: picture too dark (%d < %d).\nMore light or a longer exposure.\nNothing written.",
                c->sig_base, MIN_SIGNAL);
            break;
        case R_RAW:
            NotifyBox(15000, "UHD32: raw frame is %dx%d,\n%d bit, not 4000x2220, 14 bit.\nNothing written.",
                raw_info.width, raw_info.height, raw_info.bits_per_pixel);
            break;
        default:
            NotifyBox(10000, "UHD32: stopped before the first\nclip. Nothing written.");
            break;
    }
}

/* Clock registers that do not read their normal values after the clip, although they were written back
   (three times by then: see write_back_check). 0xC0400028 left to the camera - LiveView was off - is not that. */
static int regs_left(const struct clip * c)
{
    return (c->wb == 1 && c->gate_after != GATE_NORMAL) || c->div_after != 0 || c->en_after != 0;
}

/* why a clip is not ok, for the screen (at most 60 characters) */
static void clip_reason(const struct clip * c, char * buf, int size)
{
    int expect = c->period;
    if (c->refuse != R_OK)
    {
        snprintf(buf, size, "%s", refuse_text[c->refuse]);
    }
    else if (c->ran && c->div != 16 && c->wb != 1 && (c->end == E_LV || c->end == E_RECORDER))
    {
        snprintf(buf, size, "LiveView went off with the fast clock");
    }
    else if (c->comp_err)
    {
        snprintf(buf, size, "%d compression errors (code %d)", c->comp_err, c->err_code);
    }
    else if (c->rows && c->ran && (c->r_err || c->r_refused || !c->r_frames))
    {
        snprintf(buf, size, "raw rows: %d made, %d refused, %d lost", c->r_frames, c->r_refused, c->r_err);
    }
    else if (c->rows && c->ran && c->rmode == 1 && (c->s_regs || c->s_end || !c->s_used))
    {
        snprintf(buf, size, "rows by capture: %d ok, %d regs, %d end", c->s_used, c->s_regs, c->s_end);
    }
    else if (c->card_error[0] || c->card_error[1])
    {
        snprintf(buf, size, "card write error (CF %d, SD %d)", c->card_error[0], c->card_error[1]);
    }
    else if (c->end == E_NOSTART && c->start_refusal > 0)
    {
        snprintf(buf, size, "no start: %s", start_text(c->start_refusal));
    }
    else if (c->end == E_NOSTART || c->end == E_PREREC)
    {
        snprintf(buf, size, "%s", end_text[c->end]);
    }
    else if (c->end == E_RECORDER && c->buffer_full && c->overrun)
    {
        snprintf(buf, size, "compression too slow, %d s (%d frames)", c->ms / 1000, c->frames);
    }
    else if (c->end == E_RECORDER && c->buffer_full)
    {
        snprintf(buf, size, "memory full after %d s (%d frames)", c->ms / 1000, c->frames);
    }
    else if (c->end == E_BEHIND)
    {
        snprintf(buf, size, "compression %d us a frame, limit %d", c->comp_mean, c->period);
    }
    else if (c->end != E_DONE)
    {
        snprintf(buf, size, "%s at %d s (%d frames)", end_text[c->end], c->ms / 1000, c->frames);
    }
    else if (c->sat)
    {
        snprintf(buf, size, "measuring clip, %d frames dropped on purpose", c->sat_dropped);
    }
    else if (c->overrun)
    {
        snprintf(buf, size, "%d frames compressed too late", c->overrun);
    }
    else if (c->frames < c->target)
    {
        snprintf(buf, size, "%d frames of %d", c->frames, c->target);
    }
    else if (!near(c->per_mean, expect, CLIP_TOL))
    {
        snprintf(buf, size, "frame period %d us, not %d", c->per_mean, expect);
    }
    else if (!c->lv_back)
    {
        snprintf(buf, size, "LiveView not back: %s", refuse_text[c->after_code]);
    }
    else
    {
        snprintf(buf, size, "see %s", LOG_FILE);
    }
}

/* Was this clip spoilt only by the recorder not keeping up - its memory ran full (the cards, or the
   compressor), or a frame was compressed too late (the clip was ended there, or was complete by then) -
   with everything else as it should be? Then fewer bits, or the next divider, are worth a try.
   A clip that was ended after a few frames has too few frame periods for the limit of a whole clip, and one
   of fewer than 8 none to speak of: there the 24 periods right before the clip have to do (wait_period). */
static int too_slow(const struct clip * c)
{
    int full = c->end == E_RECORDER && c->buffer_full;
    int behind = (c->end == E_BEHIND || (c->end == E_DONE && c->frames >= c->target)) && c->overrun;
    int period_ok = c->per_n < 8 || near(c->per_mean, c->period, c->per_n >= 300 ? CLIP_TOL : SHORT_TOL);
    return c->ran && (full || behind) && !c->comp_err && !c->card_error[0] && !c->card_error[1]
        && period_ok && c->lv_back && !c->picture_lost
        && c->wb == 1 && c->gate_after == GATE_NORMAL && c->div_after == 0 && c->en_after == 0;
}

/* Version 8. A clip that was not ok, but with the camera as it should be afterwards: LiveView back, the clock
   registers normal, no card error. (The next clip may be recorded.) */
/* version 25.4: as sound(), with a card error allowed (camera, 2026-12-06 18:03: the SD card's file change failed at
   63.9 s; the clips B2 and B3 were not recorded because of it) */
static int sound25(const struct clip * c)
{
    return c->ran && c->lv_back && !c->picture_lost
        && c->wb == 1 && c->gate_after == GATE_NORMAL && c->div_after == 0 && c->en_after == 0;
}

static int sound(const struct clip * c)
{
    return c->ran && c->lv_back && !c->picture_lost && !c->card_error[0] && !c->card_error[1]
        && c->wb == 1 && c->gate_after == GATE_NORMAL && c->div_after == 0 && c->en_after == 0;
}

/* Version 8. The clip ended on a frame the encoder made no lossless JPEG of (code -3) while the compressor
   took longer than the frames came: on the camera (2026-12-03, divider 12) that was the capture of the raw
   frame stopping. For the order of a run this counts as "the recorder did not keep up". */
static int choked(const struct clip * c)
{
    return sound(c) && c->comp_err && c->err_code == -3 && c->comp_n >= 2 && c->comp_mean > c->period;
}

/* version 24.1: the encoder's time by width and height. After the run's clips, with the recorder idle and the
   normal clock, its own test compressions (one every 2 s) take another rectangle of the raw frame (lossless_test.h,
   probe_w / probe_h), each timed stage by stage. Camera, 2026-12-05: 19.62 us a line of 3840 recorded pixels, read
   with 160 more skipped in memory, and one width cannot tell 5.11 ns a pixel from 5.0 ns a pixel + 0.42 us a line,
   nor from 4.9 ns for each of the 4000 (then a narrower raw frame would give the encoder 4 per cent). Nothing of
   it is recorded and nothing new is written to a register: the recorder's ordinary call with another size. */
static void width_probe(void)
{
    static const struct { int w, h; } g[] = { { 0, 0 }, { 1920, 0 }, { 4000, 0 }, { 0, 1080 } };
    struct lossless_test * lt = lossless_test5_get();
    if (!lt || !sat_ok())
    {
        return;
    }
    LOG("\nencoder time by width and height: the recorder's test compressions while idle, normal clock\n");
    for (int i = 0; i < COUNT(g) && lv && !ml_shutdown_requested && !stop_request; i++)
    {
        char name[40];
        lt->probe_done_w = lt->probe_done_h = 0;
        lt->probe_w = (uint32_t) g[i].w;
        lt->probe_h = (uint32_t) g[i].h;
        enc_probe_arm(1);
        for (int w = 0; lt->count < 1 && w < 50 && lv && !ml_shutdown_requested && !stop_request; w++)
        {
            msleep(100);
        }
        if (lt->count < 1)
        {
            LOG("probe %d (%d x %d asked, 0 = as recorded): no test compression in 5 s\n", i + 1, g[i].w, g[i].h);
            break;
        }
        snprintf(name, sizeof(name), "idle, %d x %d", (int) lt->probe_done_w, (int) lt->probe_done_h);
        enc_probe_log(name);
    }
    enc_probe_stop();
    lt->probe_w = lt->probe_h = 0;
    out_flush();
}

/* ---- version 24.2: the encoder's "lean re-arm", tried while idle ----
   The second menu entry. No clip, the clock as it is, nothing recorded. Between two frames of a clip Canon's
   routines take the encoder's path down and set it up anew: 0.9 ms of set-up and 0.7 ms of stop and release
   (camera, 2026-12-05), which is what keeps a clip at 128 raw rows a frame. Here the recorder is asked
   (lossless_test.h, REARM_...) to compress one frozen raw frame by Canon's whole sequence and then three times
   with the resources locked once and less and less of the set-up and stop, one variant after the other. A variant
   whose three frames have the reference's bytes can replace Canon's sequence in a clip; the log has every frame's
   stage times. Registers written: Canon's own, with Canon's values, by Canon's routines; fewer of them in
   variants 2 to 4 (the encoder's register tests need no approval: the user, 2026-12-06). */
extern WEAK_FUNC(ret_0) int mlv_lite_rearm_input(int op, uint32_t * sum, uint32_t * info);

static volatile int rearm_running = 0;

static const char * rearm_name(int v)
{
    static const char * const name[REARM_VARIANTS + 1] = { "?", "lock held", "set-up list of 9",
        "no stop list, 4 reset words", "no lists", "set-up step by step" };
    return name[(v >= 1 && v <= REARM_VARIANTS) ? v : 0];
}

static const char * rearm_result(int r)
{
    static const char * const name[7] = { "?", "SAME BYTES", "REFERENCE FRAME FAILED", "OTHER BYTES",
        "WAIT RAN OUT", "refused", "group not begun" };
    return name[(r >= 1 && r <= 6) ? r : 0];
}

/* us of a frame's call that are not the encoder's run (the call, less start to complete) */
static int rearm_over(const struct lossless_rearm_frame * f)
{
    return (int) usd(f->t_end, f->t_call) - (int) usd(f->t_cbr, f->t_start);
}

/* one variant: asked for, waited for, logged. Returns REARM_..., or 0: the recorder made no trial.
   ref_us: the reference frame's time outside the encoder's run; lean_us: the same of the group's middle frame */
static int rearm_one(struct lossless_test * lt, int variant, int * ref_us, int * lean_us)
{
    const struct lossless_rearm * r = &lt->rearm;
    uint32_t before = lt->rearm_done;

    lt->rearm_ask = variant;
    for (int w = 0; lt->rearm_done == before && w < 300 && lv && !ml_shutdown_requested; w++)
    {
        msleep(100);
    }
    if (lt->rearm_done == before)
    {
        lt->rearm_ask = 0;
        LOG("variant %d (%s): no trial in 30 s (the recorder made no test compression while idle)\n", variant,
            rearm_name(variant));
        return 0;
    }
    LOG("variant %d (%s): %s", variant, rearm_name(variant), rearm_result(r->result));
    if (r->result == REARM_REFUSED || r->result == REARM_LOCK)
    {
        LOG(" (code %d)", (int) r->why);
    }
    LOG("; %d x %d at %d, %d; lock %d us, unlock %d us\n", (int) r->w, (int) r->h, (int) r->x, (int) r->y,
        (int) r->lock_us, (int) r->unlock_us);
    for (int k = 0; k < r->frames && k < REARM_FRAMES; k++)
    {
        const struct lossless_rearm_frame * f = &r->f[k];
        LOG("  frame %d: %5d %4d %4d | %5d %4d | %4d %4d = %5d, not run %4d; lists %03x; out %d sum %08x %08x first %08x%s\n",
            k, usd(f->t_prepared, f->t_call), usd(f->t_start, f->t_prepared), usd(f->t_started, f->t_start),
            usd(f->t_cbr, f->t_start), usd(f->t_woken, f->t_cbr),
            usd(f->t_stopped, f->t_woken), usd(f->t_end, f->t_stopped), usd(f->t_end, f->t_call), rearm_over(f),
            (int) f->lists, (int) f->size, f->sum[0], f->sum[1], f->first, f->err ? " WAIT RAN OUT" : "");
        if (f->lists & 0x100)
        {
            LOG("           set-up steps, us: callbacks %d, core %d, read channel %d, write channel %d, list %d\n",
                (int) f->step[0], (int) f->step[1], (int) f->step[2], (int) f->step[3], (int) f->step[4]);
        }
    }
    if (r->frames >= 1 && r->f[0].size > 0 && !r->f[0].err)
    {
        *ref_us = rearm_over(&r->f[0]);
    }
    if (r->result == REARM_OK)
    {
        *lean_us = rearm_over(&r->f[2]);
    }
    return r->result;
}

static void rearm_task(void * arg)
{
    struct lossless_test * lt = lossless_test5_get();
    struct mlv_lite_status st;
    struct tm now;
    uint32_t in0[2] = { 0, 0 }, in1[2] = { 0, 0 }, info[2] = { 0, 0 };
    int lean[REARM_VARIANTS + 1];
    int ref_us = 0, tried = 0, same = 0, best = 0, in_ok, comps0, errs0;
    const char * why = 0;

    memset(lean, 0, sizeof(lean));
    memset(&st, 0, sizeof(st));
    msleep(1500);                       /* the menu has just been closed */
    LoadCalendarFromRTC(&now);
    LOG("\n===== rearm %s, %04d-%02d-%02d %02d:%02d:%02d =====\n", VERSION, now.tm_year + 1900, now.tm_mon + 1, now.tm_mday,
        now.tm_hour, now.tm_min, now.tm_sec);
    if (!lt || !sat_ok())
    {
        why = "mlv_lite.mo is another build";
    }
    else if (!lv || !is_movie_mode())
    {
        why = "needs LiveView, movie mode";
    }
    else if (!rec_status(&st) || !st.raw_enabled || st.state != 0 || !st.lossless)
    {
        why = "RAW video (lossless) on + idle";
    }
    else if (!mlv_lite_rearm_input(1, in0, info))
    {
        why = "no copy of the raw frame";
    }
    if (why)
    {
        LOG("refused: %s\n", why);
        NotifyBox(10000, "UHD32 re-arm: refused,\n%s", why);
        goto end;
    }
    NotifyBox(5000, "UHD32 re-arm test: about 40 s,\nno clip. Wait for the result.");
    errs0 = lt->err_count;
    LOG("frozen raw frame: %d bytes at %x, sums %08x %08x; recorded %d x %d\n", (int) info[0], info[1], in0[0], in0[1],
        st.res_x, st.res_y);
    LOG("a trial: frame 0 = Canon's whole sequence (the recorder's routine), frames 1 to 3 = the variant, resources locked once\n");
    LOG("columns, us: set-up, to the start, start call | start to complete, task woken | stop, release = whole call, "
        "of it not the encoder's run\n");
    LOG("lists: last digit the set-up list (0 Canon's 117 registers, 1 its first 9, 2 the 4 reset words, 3 none), "
        "middle the stop list (0 Canon's 9, 3 none), first 1: set-up step by step\n");
    for (int v = 1; v <= REARM_VARIANTS && lv && !ml_shutdown_requested; v++)
    {
        int res = rearm_one(lt, v, &ref_us, &lean[v]);
        tried++;
        out_flush();
        if (res == REARM_OK)
        {
            same++;
            if (!best || lean[v] < lean[best])
            {
                best = v;
            }
        }
        else if (res != REARM_DIFF && res != REARM_WAIT)
        {
            LOG("no more variants: %s\n", res == REARM_REF_BAD ? "the encoder is not well (switch the camera off and on)"
                : "this one could not be tried");
            break;
        }
    }

    /* the comparisons hold only for a raw frame that stayed as it was */
    in_ok = mlv_lite_rearm_input(0, in1, info) && in1[0] == in0[0] && in1[1] == in0[1];
    LOG("frozen raw frame after the trials: sums %08x %08x: %s\n", in1[0], in1[1],
        in_ok ? "unchanged" : "CHANGED, the comparisons are void");

    /* the recorder's own test compressions after the trials: the path is as Canon's sequence leaves it? */
    rec_mem(MLV_LITE_MEM_REPORT);
    comps0 = rec_m.idle_comps;
    for (int w = 0; w < 60 && rec_m.idle_comps < comps0 + 2 && lv && !ml_shutdown_requested; w++)
    {
        msleep(100);
        rec_mem(MLV_LITE_MEM_REPORT);
    }
    LOG("after the trials: %d of the recorder's own test compressions; its routine's errors since the start: %d\n",
        rec_m.idle_comps - comps0, (int) (lt->err_count - errs0));

    LOG("verdict: %d of %d variants gave Canon's bytes", same, tried);
    if (best)
    {
        LOG("; a frame's time outside the encoder's run: Canon's sequence %d us, variant %d (%s) %d us, %d less", ref_us,
            best, rearm_name(best), lean[best], ref_us - lean[best]);
    }
    LOG("\n");
    if (!in_ok)
    {
        NotifyBox(20000, "UHD32 re-arm: the input changed,\nresult void. Log on the card.");
    }
    else
    {
        NotifyBox(20000, "UHD32 re-arm: %d of %d same\nus: Canon %d, best %d (v%d)\nLog on the card.", same, tried, ref_us,
            best ? lean[best] : 0, best);
    }

end:
    out_flush();
    rearm_running = 0;
}
/* ---- version 24.2: end of the re-arm trial ---- */

/* ---- version 25, part A (handover/BUILD_ORDER_v25.md): the encoder while idle, before the clips ----
   A1 (H54) table U: the frozen raw frame compressed with it, its size against the limited table's, the output decoded
      on the camera (lj92_check.h) and compared with the raw frame sample by sample.
   A2 (H56) predictor 5: the scan word 0xC0E20094 = 0x502 after Canon's set-up (Canon writes 0x102), the output decoded
      with the predictor its header names; then the predictors 4, 6, 7 for their sizes (128 lines decoded).
   A3 (H55) the output given 2 MB at the start of a free frame memory, the rest of that memory filled with a pattern:
      does the encoder write past the end of its memory? (A precondition of smaller frame memories.)
   After every test the reference compression once more (the limited table, Canon's scan word): the same bytes, or the
   run ends ("switch the camera off and on"). Registers written: the two table banks (24 words) as in every clip, and
   0xC0E20094 for A2. The frozen frame is 14 bit (crop_rec takes the bits away only while a clip is recorded): the sizes
   here are of 14-bit data; the clips' sizes come from the sample at 12 bit (v25_tables). */
#define A3_ROOM         (2 * 1024 * 1024)
#define V25_LINES       128             /* version 25.1: lines decoded in part A (the whole frame took 45 s on the camera,
                                           2026-12-06; table U was found right over every line of it twice: E93) */
#define A3_FILE         "UHD32A3.TXT"   /* "A3 started" before the trial, "A3 done ..." after it: a trial that did not end
                                           (the camera stopped) is not tried again */
static struct lj92_check v25_dc;
static int v25_bad_diff = 0;            /* v25_check: the difference the encoder had to code at the first different sample */
static uint32_t l14_words[12], u14_words[12];
static int ref_size = 0;
static uint32_t ref_sum[2];
static int a1 = T_NONE, a2 = T_NONE, a3 = T_NONE, v25_healthy = 1, v25_frozen = 0;
static int a_ref = 0, a_u = 0, a_p5 = 0, a_info[8];
static int a_ref_ms = 0, a_u_ms = 0;
static struct lossless_v25 a3v;
static char a1_why[64], a2_why[80], a3_why[96];
static int b4_ran = 0, b4_sd_mb = 0, b4_cf_mb = 0, b4_sd_calls = 0, b4_log_fail = 0, b4_cleared = 0;     /* test B4 */

static void v25_yield(void)
{
    msleep(1);
}

/* one compression of the frozen frame by the recorder (mlv_lite.c, v25_trial), into free frame memory `mem` */
static int v25_comp(struct lossless_test * lt, int op, int mem, int room, const uint32_t * table, uint32_t pred, const char * what)
{
    const struct lossless_v25 * v = &lt->v25;
    uint32_t before = lt->v25_done;
    lt->table = table;
    lt->pred_word = pred;
    lt->v25.mem = mem;
    lt->v25.room = room;
    lt->v25_ask = op;
    for (int w = 0; lt->v25_done == before && w < 200 && lv && !ml_shutdown_requested; w++)
    {
        msleep(100);
    }
    lt->table = 0;
    lt->pred_word = 0;
    if (lt->v25_done == before)
    {
        lt->v25_ask = 0;
        LOG("version 25, %s: no compression in 20 s (the recorder made no test compression while idle)\n", what);
        return 0;
    }
    LOG("version 25, %s: %s; returned %d (error %d) in %d us; first word %x, its last two bytes %x\n", what,
        v->why ? "NOT DONE" : "done", (int) v->size, (int) v->err, (int) v->us, v->first, v->end2);
    LOG("   sums %08x %08x; frame memory %d from %x, %d bytes; the encoder's channel stopped at %x (%d from the start)\n",
        v->sum[0], v->sum[1], (int) v->mem, v->out, (int) v->mem_bytes, v->wr_addr,
        (int) ((v->wr_addr & 0x1FFFFFFF) - (v->out & 0x1FFFFFFF)));
    if (v->why)
    {
        LOG("   not done: %s\n", v->why == 1 ? "no frozen raw frame" : v->why == 2 ? "no such free frame memory"
            : v->why == 3 ? "no memory suite" : "a wrong request");
    }
    return !v->why;
}

/* the last compression's output decoded and compared with the frozen raw frame (lines 0: all of them) */
static int v25_check(const struct lossless_v25 * v, int lines, const char * what, int * ms_out)
{
    struct lj92_check * c = &v25_dc;
    int t0, ok, ms, good;
    memset(c, 0, sizeof(*c));
    if (v->size <= 0 || v->size + 2 > (int) v->mem_bytes)
    {
        LOG("version 25, %s: nothing to decode (%d bytes)\n", what, (int) v->size);
        return 0;
    }
    c->jpg = (const uint8_t *) UNCACHEABLE(v->out);
    c->jpg_bytes = MIN((int) v->size + 64, (int) v->mem_bytes);
    c->raw = (const uint8_t *) UNCACHEABLE(v->in_addr);
    c->raw_pitch = raw_info.pitch;
    c->raw_w = raw_info.width;
    c->raw_h = raw_info.height;
    c->x0 = (int) v->x;
    c->y0 = (int) v->y;
    c->lines_max = lines;
    c->yield = v25_yield;
    t0 = get_ms_clock();
    ok = lj92_check_run(c);
    ms = get_ms_clock() - t0;
    if (ms_out)
    {
        *ms_out = ms;
    }
    good = ok && !c->dec_err && !c->mismatch && c->lines == (lines ? lines : c->height)
        && (lines || (c->end_marker == 0xFFD9 && c->end_at + 2 == v->size));
    LOG("version 25, %s, decoded on the camera in %d ms: %s; %dx%d, precision %d, predictor %d, %d tables; lines %d, ",
        what, ms, !ok ? "HEADERS NOT TAKEN" : good ? "EVERY SAMPLE EQUAL" : "NOT EQUAL", c->width, c->height,
        c->precision, c->predictor, c->tables, c->lines);
    LOG("samples %d, different %d; header error %d, data error %d; end mark %x at %d (+ 2 = %d)\n", (int) c->samples,
        (int) c->mismatch, c->hdr_err, c->dec_err, c->end_marker, c->end_at, c->end_at + 2);
    v25_bad_diff = 0;
    if (c->mismatch && c->predictor >= 1 && c->predictor <= 7)
    {
        /* the first different sample: the difference the encoder had to code there, by the header's predictor and the
           raw frame (equal to the decoded samples before it). More than 14 bits has no code in a table of 15
           categories: then the predictor is not to blame. */
        int x = (int) v->x + c->bad_col, y = (int) v->y + c->bad_line, line = c->bad_line, col = c->bad_col, p;
        const uint8_t * raw = (const uint8_t *) UNCACHEABLE(v->in_addr);
        int px = raw_pixel(raw, raw_info.pitch, x, y);
        int ra = col >= 2 ? raw_pixel(raw, raw_info.pitch, x - 2, y) : 0;
        int rb = line >= 1 ? raw_pixel(raw, raw_info.pitch, x, y - 1) : 0;
        int rc = col >= 2 && line >= 1 ? raw_pixel(raw, raw_info.pitch, x - 2, y - 1) : 0;
        switch (col < 2 ? (line ? 2 : 0) : line == 0 ? 1 : c->predictor)
        {
            case 0: p = 1 << (c->precision - 1); break;
            case 1: p = ra; break;
            case 2: p = rb; break;
            case 3: p = rc; break;
            case 4: p = ra + rb - rc; break;
            case 5: p = ra + ((rb - rc) >> 1); break;
            case 6: p = rb + ((ra - rc) >> 1); break;
            default: p = (ra + rb) >> 1; break;
        }
        v25_bad_diff = px - p;
        LOG("   first different: line %d, sample %d: decoded %d, raw %d; raw left %d, above %d, above left %d; difference to code %d\n",
            line, col, c->bad_got, c->bad_want, ra, rb, rc, v25_bad_diff);
    }
    return good;
}

/* the reference compression once more: the same bytes? */
static int v25_health(struct lossless_test * lt, const char * when)
{
    int ok = v25_comp(lt, V25_COMPRESS, 3, 0, l14_words, 0, when)
        && lt->v25.size == ref_size && lt->v25.sum[0] == ref_sum[0] && lt->v25.sum[1] == ref_sum[1];
    LOG("version 25, %s: the encoder %s\n", when, ok ? "gives the reference's bytes again" : "does NOT give the reference's bytes");
    if (!ok)
    {
        v25_healthy = 0;
    }
    return ok;
}

/* the file of A3: 0 none, 1 "started" without "done", 2 "done" */
static int a3_file_state(void)
{
    char buf[80];
    int n = 0, state = 0;
    FILE * f = FIO_OpenFile(A3_FILE, O_RDONLY | O_SYNC);
    if (!f)
    {
        return 0;
    }
    memset(buf, 0, sizeof(buf));
    n = FIO_ReadFile(f, buf, sizeof(buf) - 1);
    FIO_CloseFile(f);
    for (int i = 0; i + 4 <= n; i++)
    {
        if (!memcmp(buf + i, "done", 4))
        {
            return 2;
        }
        if (i + 7 <= n && !memcmp(buf + i, "started", 7))
        {
            state = 1;
        }
    }
    return state;
}

static void a3_file_write(const char * text)
{
    FILE * f = FIO_CreateFile(A3_FILE);
    if (f)
    {
        FIO_WriteFile(f, text, strlen(text));
        FIO_CloseFile(f);
    }
}

/* a / b in tenths of a per cent, for sizes of up to 64 MB (no 64-bit division in a module) */
static int pct10(int a, int b)
{
    return a >= 0 && b >= 16 ? (int) ((uint32_t) (a / 16) * 1000u / (uint32_t) (b / 16)) : 0;
}

/* returns 0 when the run is to end (the encoder does not give the reference's bytes any more) */
static int v25_tests(void)
{
    struct lossless_test * lt = lossless_test5_get();
    uint32_t in0[2] = { 0, 0 }, in1[2] = { 0, 0 }, info[2] = { 0, 0 };
    /* version 25.1: A3 is at the end of the run (v25_test_a3) */

    a1 = a2 = a3 = T_NONE;
    v25_healthy = 1;
    a_ref = a_u = a_p5 = 0;
    memset(a_info, 0, sizeof(a_info));
    memset(&a3v, 0, sizeof(a3v));
    b4_ran = b4_sd_mb = b4_cf_mb = b4_sd_calls = b4_log_fail = b4_cleared = 0;     /* the figures of this run's clips */
    b1_chunk_n[0] = b1_chunk_n[1] = b1_chunk_us[0] = b1_chunk_us[1] = 0;
    b1_slots = b1_too_big = b1_eoi = b1_guard = 0;
    pause25_begin(0);
    snprintf(a1_why, sizeof(a1_why), "not run");
    snprintf(a2_why, sizeof(a2_why), "not run");
    snprintf(a3_why, sizeof(a3_why), "not run");
    NotifyBox(5000, "UHD32 v27: B\ntable check, a few s.\nThen 4 clips. WAIT.");
    LOG("\n--- version 25, part A: the encoder while idle (no clip)\n");
    if (!lt || !sat_ok() || !mlv_lite_rearm_input(1, in0, info))
    {
        LOG("version 25, part A: no copy of the raw frame (the recorder: another build, or not idle): A1 to A3 not run\n");
        a1 = a2 = a3 = T_SKIP;
        snprintf(a1_why, sizeof(a1_why), "no frozen raw frame");
        snprintf(a2_why, sizeof(a2_why), "no frozen raw frame");
        snprintf(a3_why, sizeof(a3_why), "no frozen raw frame");
        return 1;
    }
    v25_frozen = 1;
    LOG("version 25, part A: frozen raw frame %d bytes at %x, sums %08x %08x\n", (int) info[0], info[1], in0[0], in0[1]);

    /* the tables for the frozen frame (14 bit: shift 0), predictor 1 */
    if (!v25_tables(0, 1, "for the frozen frame, predictor 1"))
    {
        a1 = a2 = a3 = T_SKIP;
        snprintf(a1_why, sizeof(a1_why), "no tables");
        return 1;
    }
    memcpy(l14_words, ls_words, sizeof(l14_words));
    memcpy(u14_words, u_words, sizeof(u14_words));

    /* the reference: the limited table (as in every clip so far), Canon's scan word */
    if (!v25_comp(lt, V25_COMPRESS, 0, 0, l14_words, 0, "reference (limited table)") || lt->v25.size <= 0)
    {
        a1 = a2 = a3 = T_SKIP;
        snprintf(a1_why, sizeof(a1_why), "the reference compression failed");
        out_flush();
        return 1;
    }
    ref_size = lt->v25.size;
    ref_sum[0] = lt->v25.sum[0];
    ref_sum[1] = lt->v25.sum[1];
    a_ref = ref_size;
    if (!v25_check(&lt->v25, V25_LINES, "reference", &a_ref_ms))
    {
        /* the checker itself, or the way the camera's memory is read, is not right: no verdict by decoding */
        LOG("version 25: the reference does not decode as the raw frame: A1 and A2 cannot be judged\n");
        a1 = a2 = T_SKIP;
        snprintf(a1_why, sizeof(a1_why), "the reference does not decode (checker)");
        snprintf(a2_why, sizeof(a2_why), "the reference does not decode (checker)");
    }
    out_flush();

    /* A1: table U */
    if (a1 == T_NONE)
    {
        int ok = v25_comp(lt, V25_COMPRESS, 1, 0, u14_words, 0, "A1 (H54): table U");
        const struct lossless_v25 * v = &lt->v25;
        a_u = v->size;
        if (!ok || v->size <= 0 || v->err || v->first != 0xC4FFD8FF)
        {
            a1 = T_FAIL;
            snprintf(a1_why, sizeof(a1_why), "no JPEG (returned %d, error %d)", (int) v->size, (int) v->err);
        }
        else if (!v25_check(v, V25_LINES, "A1 (H54): table U", &a_u_ms))
        {
            a1 = T_FAIL;
            snprintf(a1_why, sizeof(a1_why), "decoded NOT equal (%d samples)", (int) v25_dc.mismatch);
        }
        else
        {
            a1 = v->size <= ref_size ? T_PASS : T_FAIL;
            snprintf(a1_why, sizeof(a1_why), "%d bytes = %d.%d pct of the limited table's, every sample equal", (int) v->size,
                pct10(v->size, ref_size) / 10, pct10(v->size, ref_size) % 10);
        }
        out_flush();
        if (!v25_health(lt, "after A1"))
        {
            return 0;
        }
    }

    /* A2 (H56): left out from version 25.1 on. Camera, 2026-12-06 16:35 and 16:39 (two runs, the camera switched off and
       on between them): with 0xC0E20094 = 0x502 the encoder wrote nothing and its wait ran out (991 / 994 ms); the
       reference compression after it timed out as well (7.8 MB written, no "complete") - the encoder stayed so until the
       camera was switched off (handover/EXPERIMENTS.md E93). Not tried again. */
    a2 = T_SKIP;
    snprintf(a2_why, sizeof(a2_why), "left out: 0x502 stalls the encoder until power-off (E93)");
    /* A3 (H55): at the end of the run (v25_test_a3), after the clips */

    /* the frozen frame stayed as it was? */
    if (!mlv_lite_rearm_input(0, in1, info) || in1[0] != in0[0] || in1[1] != in0[1])
    {
        LOG("version 25, part A: the frozen raw frame CHANGED during the tests (sums %08x %08x): the decoding verdicts are void\n",
            in1[0], in1[1]);
        if (a1 == T_PASS || a1 == T_FAIL) a1 = T_SKIP;
        if (a2 == T_PASS || a2 == T_FAIL) a2 = T_SKIP;
    }
    LOG("version 25, part A: A1 %s, A2 %s, A3 %s\n", t_text[a1], t_text[a2], t_text[a3]);
    out_flush();
    return 1;
}

/* version 25.1: A3 (H55) at the end of the run, after the clips: a test that may leave the encoder stalled (as 0x502 did
   in A2) must not cost the clips. Its own frozen frame, tables and reference. Returns 0 when the encoder no longer
   gives the reference's bytes (the camera has to be switched off and on). */
static int __attribute__((unused)) v25_test_a3(void)
{
    struct lossless_test * lt = lossless_test5_get();
    uint32_t in0[2] = { 0, 0 }, info[2] = { 0, 0 };
    int st;

    NotifyBox(4000, "UHD32 v27: G\nencoder test A3, a few s.\nWAIT for the result.");
    LOG("\n--- version 25.1, A3 at the end of the run (no clip)\n");
    if (!lt || !sat_ok() || !mlv_lite_rearm_input(1, in0, info) || !v25_tables(0, 1, "for A3's frozen frame"))
    {
        a3 = T_SKIP;
        snprintf(a3_why, sizeof(a3_why), "no frozen raw frame or no tables");
        return 1;
    }
    memcpy(l14_words, ls_words, sizeof(l14_words));
    if (!v25_comp(lt, V25_COMPRESS, 0, 0, l14_words, 0, "reference for A3") || lt->v25.size <= 0)
    {
        a3 = T_SKIP;
        snprintf(a3_why, sizeof(a3_why), "the reference compression failed");
        return 1;
    }
    ref_size = lt->v25.size;
    ref_sum[0] = lt->v25.sum[0];
    ref_sum[1] = lt->v25.sum[1];
    /* A3: the output given 2 MB */
    st = a3_file_state();
    if (st == 1)
    {
        a3 = T_SKIP;
        snprintf(a3_why, sizeof(a3_why), "%s says the last try did not end: not tried again", A3_FILE);
        LOG("version 25, A3 (H55): %s\n", a3_why);
    }
    else
    {
        int ok, h;
        a3_file_write("A3 started\n");
        ok = v25_comp(lt, V25_SHORT, 4, A3_ROOM, l14_words, 0, "A3 (H55): output given 2 MB");
        memcpy(&a3v, &lt->v25, sizeof(a3v));
        LOG("version 25, A3 (H55): pattern after the 2 MB: %d words, %d changed (from byte %d to %d of the frame memory)\n",
            (int) a3v.pat_words, (int) a3v.pat_changed, (int) a3v.pat_first, (int) a3v.pat_last);
        {
            char note[96];
            snprintf(note, sizeof(note), "A3 done: returned %d, error %d, %d of %d pattern words changed\n", (int) a3v.size,
                (int) a3v.err, (int) a3v.pat_changed, (int) a3v.pat_words);
            a3_file_write(note);
        }
        h = v25_health(lt, "after A3");
        a3 = ok && a3v.pat_words && !a3v.pat_changed && h ? T_PASS : T_FAIL;
        snprintf(a3_why, sizeof(a3_why), "returned %d (error %d), %d us; past the 2 MB %d words changed; encoder well after it: %s",
            (int) a3v.size, (int) a3v.err, (int) a3v.us, (int) a3v.pat_changed, h ? "yes" : "NO");
        out_flush();
        if (!h)
        {
            return 0;
        }
    }

    return 1;
}

/* what the clips get from part A, and the frame memories */
static void v25_decide(void)
{
    struct lossless_test * lt = lossless_test5_get();
    int est = 0;
    uint32_t need = 0;

    v25_use_u = (a1 == T_PASS);
    v25_pred = 1;
    v25_kb1 = v25_kb5 = 0;
    if (v25_tables(2, 1, "of the clips, predictor 1"))
    {
        v25_kb1 = v25_use_u ? u_kb : ls_kb;
    }
    if (a2 == T_PASS && v25_tables(2, 5, "of the clips, predictor 5"))
    {
        v25_kb5 = v25_use_u ? u_kb : ls_kb;
        if (v25_kb1 && v25_kb5 * 100 <= v25_kb1 * 99)
        {
            v25_pred = 5;
        }
    }
    est = v25_pred == 5 ? v25_kb5 : v25_kb1;
    /* a frame of the clip: the place of 64 raw rows, the JPEG of the lines above them, 15 % to spare */
    if (est > 0)
    {
        uint32_t jpg = (uint32_t) est * 1024 / RES_Y * (RES_Y - ROWS244);
        need = 64 + CAPROWS_BYTES + ROWS_LESS_BYTES + jpg / 100 * 115;
    }
    v25_mem = 0;
    if (need)
    {
        /* version 25.1: not waiting for A3 (at the end of the run now); the guard and a frame that does not fit are the
           recorder's (lossless_test.h, guard_bytes; codes -7 / -8): on a still scene a frame takes about 80 pct */
        v25_mem = need <= MEM_22 ? MEM_22 : need <= MEM_15 ? MEM_15 : 0;
    }
    LOG("version 25, the clips: table %s, predictor %d (by the sample at 12 bit, KiB a frame: predictor 1 %d, predictor 5 %d)\n",
        v25_use_u ? "U" : "limited", v25_pred, v25_kb1, v25_kb5);
    LOG("version 25, the clips: a frame needs %d bytes with 15 pct to spare; frame memories: %d bytes (%s)\n", (int) need,
        v25_mem ? (int) v25_mem : MEM_OWN,
        v25_mem ? "smaller; A3 (H55) at the end of the run" : "the recorder's own: a frame needs more");
    if (lt && v25_mem)
    {
        int w = 0;
        lt->frame_mem = v25_mem;
        for (; w < 50 && lt->frame_mem_now != v25_mem; w++)
        {
            msleep(100);
        }
        LOG("version 25: the recorder set its buffers up %s: %d frame memories of %d bytes (waited %d ms)\n",
            lt->frame_mem_now == v25_mem ? "anew" : "NOT anew", (int) lt->slots_now, (int) lt->frame_mem_now, w * 100);
        if (lt->frame_mem_now != v25_mem)
        {
            lt->frame_mem = 0;
            v25_mem = 0;
        }
        map_log("version 25, frame memories");
    }
    out_flush();
}

/* the recorder's own frame memories again (before the control clip, and at the end) */
static void v25_mem_back(void)
{
    struct lossless_test * lt = lossless_test5_get();
    if (lt && lt->frame_mem)
    {
        int w = 0;
        lt->frame_mem = 0;
        for (; w < 50 && lt->frame_mem_now; w++)
        {
            msleep(100);
        }
        LOG("version 25: the recorder's own frame memories again: %s (%d memories, waited %d ms)\n",
            lt->frame_mem_now ? "NOT YET" : "yes", (int) lt->slots_now, w * 100);
    }
    v25_mem = 0;
}

/* 0.01 units with their sign, for the log and the screen ("+1.25", "-0.40") */
static const char * fx(char * b, int size, int v, int decimals)
{
    int a = v < 0 ? -v : v;
    if (decimals == 1)
    {
        snprintf(b, size, "%s%d.%d", v < 0 ? "-" : "+", a / 100, a % 100 / 10);
    }
    else
    {
        snprintf(b, size, "%s%d.%02d", v < 0 ? "-" : "+", a / 100, a % 100);
    }
    return b;
}

static const char * t_letter(int t)
{
    return t == T_PASS ? "P" : t == T_FAIL ? "F" : t == T_SKIP ? "S" : "-";
}

/* version 25: one line a test (handover/BUILD_ORDER_v25.md), and the screen at the end (state G) */
static void v25_verdicts(int n_main)
{
    const struct clip * b1 = n_main >= 1 ? &clips[0] : 0, * b2 = n_main >= 2 ? &clips[1] : 0, * b3 = n_main >= 3 ? &clips[2] : 0;
    const struct sat_res * p = sat_res;
    int t_b1 = T_NONE, t_h52 = T_NONE, t_b2 = T_NONE, t_h60 = T_NONE, t_h61 = T_NONE, t_b4 = T_NONE;
    int pair1 = 0, h60 = 0, h61 = 0, rep = 0, all = 0;
    char s1[16], s2[16], scr[120];

    LOG("\nVERDICTS (version 25; handover/BUILD_ORDER_v25.md):\n");
    LOG("TEST A1 H54 (the encoder takes table U): %s: %s\n", t_text[a1], a1_why);
    LOG("TEST A2 H56 (the core predicts by 0xC0E20094): %s: %s\n", t_text[a2], a2_why);
    LOG("TEST A3 H55 (the encoder stops at the end of its memory): %s: %s\n", t_text[a3], a3_why);
    if (b1 && b1->ran)
    {
        int whole = b1->frames >= b1->target && !b1->buffer_full;
        t_b1 = whole && !b1_too_big && !b1_eoi ? T_PASS : T_FAIL;
        LOG("TEST B1 (the goal: 12 bit, whole; %d s, so that the files pass 4 GB): %s: %d of %d frames (60 s = %d: %s), ", B1_SECONDS,
            t_text[t_b1], b1->frames, b1->target, div_frames[0], b1->frames >= div_frames[0] ? "reached" : "NOT reached");
        LOG("%d KiB a frame, ", b1->kb_frame);
        log_speed("produced ", b1->rate);
        log_speed(" MiB/s, the cards at the end ", b1->speed[0] + b1->speed[1]);
        LOG("; table %s, predictor %d, %d frame memories; did not fit %d, no end mark %d, over the guard %d\n",
            v25_use_u ? "U" : "limited", v25_pred, b1_slots, b1_too_big, b1_eoi, b1_guard);
        t_h52 = !b1_chunk_n[0] && !b1_chunk_n[1] ? T_NONE : (b1_chunk_us[0] < 150000 && b1_chunk_us[1] < 150000) ? T_PASS : T_FAIL;
        LOG("TEST B1 H52 (the file change before 4 GB takes less than 150 ms): %s: CF %d changes, the longest %d us; SD %d, %d us\n",
            t_text[t_h52], b1_chunk_n[0], b1_chunk_us[0], b1_chunk_n[1], b1_chunk_us[1]);
    }
    else
    {
        LOG("TEST B1: NOT RUN\n");
    }
    if (b2 && b2->ran && b2->pauses)
    {
        int whole = b2->frames >= b2->target && !b2->buffer_full;
        t_b2 = whole ? T_PASS : T_FAIL;
        LOG("TEST B2 H57 (%d frame memories hold while the CF card writes nothing for 800 / 1500 ms): %s: %d of %d frames; ",
            b2->slots, t_text[t_b2], b2->frames, b2->target);
        LOG("800 ms: free %d, fewest %d, back after %d ms; 1500 ms: free %d, fewest %d, back after %d ms\n", p25_b2[0].free_before,
            p25_b2[0].min_free, p25_b2[0].back_ms, p25_b2[1].free_before, p25_b2[1].min_free, p25_b2[1].back_ms);
    }
    else
    {
        LOG("TEST B2 H57: NOT RUN\n");
    }
    if (b3 && b3->ran && b3->sat)
    {
        all = 1;
        for (int i = 0; i < SAT_PHASES; i++)
        {
            if (p[i].done != 1)
            {
                all = 0;
            }
        }
        pair1 = sat_both(&p[0]);
        rep = all && (sat_both(&p[0]) - sat_both(&p[4]) <= 100 && sat_both(&p[4]) - sat_both(&p[0]) <= 100);
        h60 = all ? (sat_both(&p[1]) + sat_both(&p[5]) - sat_both(&p[0]) - sat_both(&p[4])) / 2 : 0;
        h61 = all ? sat_both(&p[2]) - (sat_both(&p[3]) + sat_both(&p[6])) / 2 : 0;
        t_h60 = !all || !rep ? T_SKIP : h60 >= 100 ? T_PASS : T_FAIL;
        t_h61 = !all || !rep ? T_SKIP : h61 / 2 >= 300 ? T_PASS : T_FAIL;
        LOG("TEST B3 (card test): %d of %d phases counted; the pair with the picture every 300 ms ", sat_done, SAT_PHASES);
        log_speed("", sat_both(&p[0]));
        log_speed(" and ", sat_both(&p[4]));
        LOG(" MiB/s (phases 1, 5; the repeat within 1 MiB/s: %s), no picture ", rep ? "yes" : "NO, the phases are void");
        log_speed("", sat_both(&p[2]));
        LOG(" MiB/s\n");
        LOG("TEST B3 H60 (the picture every 600 ms gives 1 MiB/s or more): %s: %s MiB/s\n", t_text[t_h60], fx(s1, sizeof(s1), h60, 2));
        LOG("TEST B3 H61 (two frames a write call give 3 MiB/s or more): %s: one more call a frame costs %s MiB/s\n",
            t_text[t_h61], fx(s1, sizeof(s1), h61, 2));
        LOG("   so two frames a write call would give about %s MiB/s\n", fx(s2, sizeof(s2), h61 / 2, 2));
    }
    else
    {
        LOG("TEST B3: NOT RUN\n");
    }
    t_b4 = !b4_ran ? T_NONE : b4_sd_mb > 0 && !b4_log_fail ? T_PASS : T_FAIL;
    LOG("TEST B4 H53 (the SD card takes writes after the card test): %s: control clip on the SD %d MB in %d calls\n",
        t_text[t_b4], b4_sd_mb, b4_sd_calls);
    LOG("   log writes not on the SD %d, read latch cleared %d times\n", b4_log_fail, b4_cleared);
    LOG("TEST C H58 (the picture): after power-on %s; the user's look at the screen in the states A to G decides\n",
        pic_state == 1 ? "set up" : pic_state == 2 ? "not wanted (fix off or entry OFF)" : pic_state == 3 ? "NOT set up (no frames)"
        : "not yet set up");

    /* the screen: at most 98 characters, 38 a line */
    snprintf(scr, sizeof(scr), "v27 G: A1 %s\nB1 %d/%d, %d.%d MiB/s\nB2 %s B4 %s, cards %d.%d\nH60 %s H61 %s",
        t_letter(a1), b1 ? b1->frames : 0, b1 ? b1->target : 0, b1 ? b1->rate / 100 : 0,
        b1 ? b1->rate % 100 / 10 : 0, t_letter(t_b2), t_letter(t_b4), pair1 / 100, pair1 % 100 / 10,
        t_h60 == T_SKIP || t_h60 == T_NONE ? "-" : fx(s1, sizeof(s1), h60, 1),
        t_h61 == T_SKIP || t_h61 == T_NONE ? "-" : fx(s2, sizeof(s2), h61 / 2, 1));
    scr[97] = 0;
    NotifyBox(60000, "%s", scr);
    LOG("screen: %s\n", scr);
}

/* ---- version 25, part C (H58): the picture after power-on ---- */
/* version 26.1: until the step, Magic Lantern does not draw its own picture: with the preview fix on it is made from a
   raw frame whose lines 0 to 1624 are displaced (stripes; the user, 2026-12-06: "the picture appears after power-on,
   then goes, some artefacts, it comes back only after those 10 s"). Canon's picture, right with the fix, stays.
   LiveView's start sets the switch back (src/zebra.c, PROP_LV_ACTION): it is set again every 100 ms. */
static void pic_hold(int on)
{
    if (on && !running && !rearm_running)
    {
        idle_globaldraw_disable = 1;
    }
    else if (!on)
    {
        idle_globaldraw_disable = 0;
    }
}

/* ---- version 27.6: the start screen. The user, 2026-12-08: "there are still artefacts in the preview ... the picture jumps,
   stripes appear, some rectangles, it spoils the experience badly" and "couldn't the loading and preparing of the camera
   look [...] more civilised". The camera, 2026-12-07 20:25 (27.2, E118): from the module's start Magic Lantern drew its picture
   from the raw frame the preview fix displaces (stripes) for 7 s; the step's "LiveView set up anew" made two zoom trips in
   1.1 s and left Canon's x1 frame described (E114), so the first REC made the way back again. Now Magic Lantern's picture
   is held and the screen is a black page saying what is being done; the step makes the way back to the raw frame (one zoom
   trip) and the capture trial; the picture comes back after LiveView has been quiet for a second (H67: 26.1's crash came
   when Magic Lantern's picture started together with LiveView's restart and the recorder's memory). ---- */
#define PIC_FIRST_MS    1500            /* the step's first look after the module's start (27.5: 5000) */
#define PIC_LOOK_MS     500             /* between two looks that have to find LiveView ready (27.5: 1000) */
#define PIC_SOURCE_MS   6000            /* without a display filter source the step comes after this long anyway */
#define PIC_QUIET_MS    1000            /* LiveView without a change for this long before Magic Lantern draws again */
#define PIC_QUIET_LIMIT 5000
#define PREP_TRIES      2               /* ways back after the step, until the raw frame of the preset is there again */
#define COVER_LIMIT_MS  20000           /* the start screen never stays longer (unless a way back is being made) */

extern int ml_started;                  /* src/boot-hack.c: 1 when Magic Lantern is fully loaded */
static volatile int cover_on = 0;       /* the start screen is up */
static volatile int cover_what = 0;     /* what it says: 1 starting, 2 the 4K picture, 3 the 4K picture once more */
static int cover_t0 = 0, cover_drawn = 0;
static int prep_n = 0;                  /* ways back the start screen covered since power-on */

/* the black page: whole once, then only its text (no flicker); whole again where something else drew on it */
static void cover_draw(void)
{
    static const char * const what[] = { "", "starting", "setting the 4K picture up", "4K picture once more" };
    if (!cover_on || !ml_started || !lv || gui_menu_shown())
    {
        cover_drawn = 0;                /* Magic Lantern's menu is drawn over it: whole again afterwards */
        return;
    }
    if (!cover_drawn || bmp_getpixel(20, 20) != COLOR_BLACK || bmp_getpixel(700, 460) != COLOR_BLACK
        || bmp_getpixel(360, 60) != COLOR_BLACK || bmp_getpixel(360, 420) != COLOR_BLACK)
    {
        bmp_fill(COLOR_BLACK, 0, 0, 720, 480);
        cover_drawn = 1;
    }
    bmp_printf(FONT(FONT_LARGE, COLOR_WHITE, COLOR_BLACK), 60, 170, "UHD32 4K 3840x2160");
    bmp_printf(FONT(FONT_MED, COLOR_WHITE, COLOR_BLACK), 60, 230, "%s... %d s   ", what[cover_what & 3],
        (get_ms_clock() - cover_t0) / 1000);
}

static void cover_show(int what)
{
    if (!pic_hold_on || crop_rec_uhd32_state() < 1)
    {
        return;                         /* "UHD32 start screen" OFF (as 27.5), or not the 4K preset */
    }
    if (!cover_on)
    {
        cover_t0 = get_ms_clock();
        cover_drawn = 0;
    }
    cover_what = what;
    cover_on = 1;
    pic_hold(1);
    ev_add(23, what, 0);
}

static void cover_hide(void)
{
    if (cover_on)
    {
        cover_on = 0;
        cover_drawn = 0;
        if (ml_started && lv && !gui_menu_shown())
        {
            clrscr();                   /* the black page goes; Magic Lantern draws its picture and its bars again */
        }
        ev_add(23, 0, get_ms_clock() - cover_t0);
    }
    pic_hold(0);
}

/* LiveView quiet: no change of zoom, LiveView or preset state for PIC_QUIET_MS (PIC_QUIET_LIMIT at most); the ms waited */
static int pic_quiet(void)
{
    int t0 = get_ms_clock(), since = t0;
    int z = lv_dispsize, l = lv, c = crop_rec_uhd32_state();
    while (!ml_shutdown_requested)
    {
        int now;
        msleep(100);
        now = get_ms_clock();
        if (lv_dispsize != z || lv != l || crop_rec_uhd32_state() != c)
        {
            z = lv_dispsize;
            l = lv;
            c = crop_rec_uhd32_state();
            since = now;
        }
        if (now - since >= PIC_QUIET_MS || now - t0 >= PIC_QUIET_LIMIT)
        {
            break;
        }
    }
    return get_ms_clock() - t0;
}

/* the way back to the raw frame of the preset under the start screen; first: the step after power-on (with the capture
   trial of this power-on). 1: the raw frame is there */
static int prep(int first)
{
    int t0 = get_ms_clock(), ref0 = refreshes, r, how = 1, q, probe = -1;
    struct tm now;
    pic_busy = 1;                       /* a run selected now waits for this (uhd32_task); REC says "wait" (btn_where) */
    ev_add(12, first ? 1 : 3, 0);
    cover_show(first ? 2 : 3);
    crop_rec_uhd32_preview = 0;
    r = raw_back(first ? "power-on step" : "after a LiveView restart");
    if (refreshes == ref0)
    {
        /* no zoom trip made (LiveView not as it has to be, or the recorder could not free its memory): the step of
           27.5, so that at least the fix is off */
        how = 2;
        r = first ? lv_refresh() : 0;
    }
    if (first && how == 1 && raw_there() && !cap_probed)
    {
        cap_probe(1);                   /* the capture trial of this power-on: the first REC does not make it */
        probe = cap_ok;
        if (cap_ok)
        {
            cap_probed = 1;             /* kept only when exact: otherwise the first REC tries once more, as in 27.5 */
            cap_ok_saved = 1;
        }
    }
    q = pic_quiet();
    LoadCalendarFromRTC(&now);
    LOG("\n----- uhd32 %s %s, %02d:%02d:%02d: preview fix off, %s %s; raw frame %dx%d\n", VERSION,
        first ? "picture after power-on" : "after a LiveView restart", now.tm_hour, now.tm_min, now.tm_sec,
        how == 1 ? "way back to the raw frame" : "LiveView set up anew", r ? "done" : "NOT done", raw_info.width,
        raw_info.height);
    LOG("version 27.6, start screen: capture trial %s; LiveView quiet after %d ms; up for %d ms\n",
        probe < 0 ? "not made" : probe ? "EXACT" : "NOT exact", q, get_ms_clock() - t0);
    out_flush();
    cover_hide();
    pic_busy = 0;
    prep_n++;
    ev_add(12, first ? 2 : 4, r);
    return raw_there();
}

/* after the step: the raw frame of the preset missing while nothing else runs and LiveView shows the preset at x5 */
static int prep_wanted(void)
{
    return pic_state == 1 && !locked && lv && is_movie_mode() && lv_dispsize == 5 && crop_rec_uhd32_state() == 2
        && !gui_menu_shown() && !running && !rearm_running && !cal_running && !final_running && !raw_there();
}
/* ---- end of the start screen (version 27.6) */

/* msleep that holds Magic Lantern's picture back meanwhile (version 26.1) */
static void pic_wait(int ms)
{
    int wanted = cover_on;              /* version 27.6: the start screen (27 A6: pic_hold_on and the fix) */
    for (int t = 0; t < ms; t += 100)
    {
        pic_hold(wanted);
        msleep(100);
    }
}

/* version 27 (C4): one message after power-on: is REC ready to record 4K, and if not, why */
static void pic_message(void)
{
    const char * why;
    int w = btn_where(&why);
    if (!rec_btn_on())
    {
        return;
    }
    if (w == 1)
    {
        NotifyBox(5000, "UHD32 4K ready.\nREC records 3840x2160, 12 bit.");
    }
    else if (w == 2)
    {
        NotifyBox(6000, "UHD32 4K NOT ready:\n%s", why);
    }
}

static void pic_task(void * arg)
{
    int ok_n = 0, miss_n = 0, tries = 0, t_start = get_ms_clock();
    if (pic_on && preview_fix != PREVIEW_OFF && !locked)
    {
        cover_show(1);                  /* version 27.6: the start screen from the module's start (4K preset only) */
    }
    pic_wait(PIC_FIRST_MS);
    while (!ml_shutdown_requested)
    {
        if (pic_state == 0)
        {
            uint32_t * s = 0, * d = 0;
            int r;
            /* version 25.1: by the saved setting, not by crop_rec's switch (which this task itself takes off: after a
               first try that found no frames - the menu had been opened - version 25 took the step for "not wanted") */
            if (!pic_on || preview_fix == PREVIEW_OFF || locked)
            {
                pic_state = 2;
                cover_hide();
                continue;
            }
            if (running || rearm_running)
            {
                ok_n = 0;               /* a run takes the fix off itself and leaves it off (pic_state 1 at its end) */
                cover_hide();           /* version 26.1: the run draws as it wants */
                msleep(1000);
                continue;
            }
            if (crop_rec_uhd32_state() < 1)
            {
                cover_hide();           /* version 27.6: not the 4K preset (any more): no start screen */
            }
            display_filter_get_buffers(&s, &d);
            r = ready_now();
            /* version 27.6: R_SIZE too - with Canon's x1 frame described the recorder says 1920x1080 and 27.5 never made
               the step; the step itself brings the raw frame back. A display filter source is waited for PIC_SOURCE_MS */
            if ((r == R_OK || r == R_SIZE) && (s || get_ms_clock() - t_start >= PIC_SOURCE_MS))
            {
                ok_n++;
            }
            else
            {
                ok_n = 0;
            }
            if (ok_n >= 2 && !running)
            {
                prep(1);                /* version 27.6: in place of 27.5's "preview fix off, LiveView set up anew" */
                pic_state = 1;
                pic_message();          /* version 27 (C4): the 4K state, not the letter A */
                continue;
            }
            pic_wait(PIC_LOOK_MS);
            continue;
        }
        /* version 27.6: after the step, the raw frame of the preset missing while nothing runs (a LiveView restart leaves
           Canon's x1 frame described, E114): brought back under the start screen, at most PREP_TRIES times until it is
           there again (two looks 1 s apart, so that a trip of the REC key's own is not taken for it) */
        if (prep_wanted())
        {
            miss_n++;
        }
        else
        {
            miss_n = 0;
            if (raw_there())
            {
                tries = 0;
            }
        }
        if (miss_n >= 2 && tries < PREP_TRIES)
        {
            tries++;
            miss_n = 0;
            prep(0);
        }
        msleep(1000);
    }
    cover_hide();
}

/* ---- version 27 (A3): the journal. Every key (Magic Lantern's key code), every change of the state that matters for the 4K
   preset, the REC key's decisions, the runs, the power-on step, and the two RAM words Canon's assert hLvJob->hJpegMemSuite
   depends on when its job queue is empty (0x38, 0x7C: handover/EXPERIMENTS.md:52, notes 5d3-firmware-re-notes). Kept in
   RAM by any task (keys: Magic Lantern's GUI task, no card write there), written to UHD32.LOG by ev_task within about 100 ms
   while the recorder is idle and no run goes on; during a run with the run's own log writes. The user, 2026-12-06: "at the
   crash I pressed nothing wrong" - the log has to say what happened. ---- */
#define EV_N            128
struct ev27 { int ms, type, a, b; };
static struct ev27 ev_buf[EV_N];
static volatile uint32_t ev_head = 0, ev_tail = 0;
static volatile uint32_t ev_lost = 0;
static volatile int ev_busy = 0;        /* ev_task is writing the log */
static volatile uint32_t ev_low = 0x38; /* RAM 0x38 (and 0x7C = +0x44), read through a variable: GCC takes a constant address near zero for a bug */
static volatile int ev_key_ms = -100000;        /* version 27.1: get_ms_clock() at the last key (not 0) or dial step */
static const char * const ev_name[] =
{
    "?", "module start", "key", "REC key", "zoom", "ML menu", "LiveView / movie mode", "recorder state", "preset state",
    "display filter buffers", "RAM 0x38 / 0x7C", "run", "power-on step", "camera off", "frame memories", "zoom key blocked",
    /* version 27.1 (E106): what the screen shows and the exposure. The user, 2026-12-07: "I have had a problem setting the
       aperture and the settings for a while, because of these disappearing pictures of the menus" */
    "shutter / aperture code", "ISO setting / ISO", "Canon's symbols (INFO)", "Canon's graphics off (Kill Canon GUI)",
    "screen idle", "calibration", "Kill Canon GUI setting",
    /* version 27.6: the start screen up (a = what it says) or down (a = 0, b = ms it was up) */
    "start screen",
    /* version 28: the final test run began (a = 1) or ended (a = 0, b = s it took); 28.1: a = 2 the camera was switched off
       during the run (its exposure then stays the test's: ISO 100, 1/30 after T1) */
    "final run",
};

static void ev_add(int type, int a, int b)
{
    uint32_t old = cli();
    uint32_t h = ev_head;
    if (type == 2)
    {
        /* version 27.1: the exposure box only follows the user's own keys and dials; version 27.2 (E108): the main dial
           reaches the module as key 0 (1-3 of them before every change of the shutter code), so key 0 counts too */
        ev_key_ms = get_ms_clock();
    }
    if (h - ev_tail >= EV_N)
    {
        ev_lost++;
    }
    else
    {
        struct ev27 * e = &ev_buf[h % EV_N];
        e->ms = get_ms_clock();
        e->type = type;
        e->a = a;
        e->b = b;
        ev_head = h + 1;
    }
    sei(old);
}

/* the events not yet in the log, as lines of it (the caller writes the log to the card) */
static void ev_log(void)
{
    while (ev_tail != ev_head)
    {
        const struct ev27 * e = &ev_buf[ev_tail % EV_N];
        int t = e->type >= 0 && e->type < (int) COUNT(ev_name) ? e->type : 0;
        LOG("ev %d ms: %s %d %x\n", e->ms, ev_name[t], e->a, e->b);
        ev_tail++;
    }
    if (ev_lost)
    {
        LOG("ev: %d events did not fit\n", (int) ev_lost);
        ev_lost = 0;
    }
}

/* version 27 (C1): the 4K state for the screen, worked out by ev_task while no run goes on (the info bar must not call
   ready_now: its values are shared with a run) */
static volatile int st_where = 0;       /* btn_where(): 0 not the UHD preset, 1 ready, 2 not now */
static const char * volatile st_why = "";

/* ---- version 27.1 (E106): the exposure where the user sees it. Canon's own display of it is off in the 4K preset: before
   every clip this module presses INFO until Canon's symbols are off (canon_symbols_off: Magic Lantern draws nothing over
   them), and Magic Lantern's "Kill Canon GUI" (ON on the user's card since 2026-11-19 at least) switches Canon's graphics
   off while the screen is idle and the symbols are off (src/powersave.c). ---- */
extern int kill_canon_gui_mode;                 /* src/tweaks.c (Display: Kill Canon GUI) */
extern int canon_gui_front_buffer_disabled();   /* src/gui-common.h */

static void expo_text(char * buf, int size)
{
    const char * s = lens_format_shutter(lens_info.raw_shutter);
    const char * a = lens_info.raw_aperture ? lens_format_aperture(lens_info.raw_aperture) : "f/?";
    if (lens_info.raw_iso)
    {
        snprintf(buf, size, "%s %s ISO %d", s, a, (int) lens_info.iso);
    }
    else
    {
        snprintf(buf, size, "%s %s ISO auto", s, a);
    }
}

static void expo_box(int ms)
{
    char t[40];
    expo_text(t, sizeof(t));
    NotifyBox(ms, "%s", t);
}

/* a change of the exposure is shown when the user made it: a key or dial step in the last 2 s (not when Canon changes it
   itself: P, Av, Tv, movie auto exposure, src/lens.c PROP_..._AUTO), not the first reading, not in a clip or the menu */
static int expo_box_wanted(int first)
{
    return !first && !running && !cal_running && lv && !gui_menu_shown() && get_ms_clock() - ev_key_ms < 2000;
}

/* version 27.2 (E108; the user 2026-12-07: "the settings that are set have to be logged as well"): the camera's settings as
   they are, in codes and words, five lines (the camera's LOG keeps 223 characters a call) */
extern int shooting_mode;
extern int get_htp();
extern int get_alo();
extern int get_expsim();
extern const char * get_picstyle_name(int raw_picstyle);
extern int get_current_shutter_reciprocal_x1000();
static const char * mode_text(int m)
{
    static const char * const t[] = { "P", "Tv", "Av", "M", "B", "A-DEP" };
    return m >= 0 && m < (int) COUNT(t) ? t[m] : "other";
}
static void log_settings(void)
{
    char t[40];
    expo_text(t, sizeof(t));
    LOG("settings: exposure %s; mode %d (%s), movie mode %d\n", t, shooting_mode, mode_text(shooting_mode), is_movie_mode());
    LOG("settings: ISO setting %d (0 = auto), ISO %d, auto ISO %d, analog %d, digital %d/8 EV, HTP %d, ALO %d\n",
        lens_info.raw_iso, (int) lens_info.iso, (int) lens_info.iso_auto, (int) lens_info.iso_analog_raw,
        lens_info.iso_digital_ev, get_htp(), get_alo());
    LOG("settings: shutter code %d (1/%d s by Magic Lantern), aperture code %d (widest %d, narrowest %d), exp. comp %d/8 EV, "
        "ExpSim %d\n", lens_info.raw_shutter, get_current_shutter_reciprocal_x1000() / 1000, lens_info.raw_aperture,
        lens_info.raw_aperture_min, lens_info.raw_aperture_max, lens_info.ae, get_expsim());
    LOG("settings: lens %s, %d mm, focus %d cm\n", lens_info.name, (int) lens_info.focal_len, (int) lens_info.focus_dist);
    LOG("settings: WB mode %d, %d K; picture style %s; Kill Canon GUI %d, Canon's symbols %d, global draw %d\n",
        (int) lens_info.wb_mode, (int) lens_info.kelvin, get_picstyle_name(lens_info.raw_picstyle), kill_canon_gui_mode,
        lv_disp_mode, get_global_draw());
}

static void ev_task(void * arg)
{
    int zoom = -1, menu = -1, lvm = -1, rec = -1, crop = -1, slots = -1, n = 0;
    uint32_t src = 1, dst = 1, w38 = 1, w7c = 1;
    int sh = -1, av = -1, iso = -1, disp = -1, killed = -1, idle = -1, kill_set = -1;    /* version 27.1 */
    ev_add(1, 0, 0);
    while (!ml_shutdown_requested)
    {
        run_tick();                     /* version 28.3: a run's clip end and status box (E127) */
        /* version 27.6: the start screen. Canon draws on it while LiveView changes; LiveView's start sets the hold back */
        if (cover_on)
        {
            if (!pic_busy && (crop_rec_uhd32_state() < 1 || get_ms_clock() - cover_t0 > COVER_LIMIT_MS))
            {
                cover_hide();
            }
            else
            {
                pic_hold(1);
                cover_draw();
            }
        }
        /* version 27.1 (E106): Canon's display mode (INFO), Magic Lantern's "Kill Canon GUI" and whether it has switched
           Canon's graphics off, the screen idle, and the exposure; a change of shutter, aperture or ISO setting is shown in
           a box for 2 s (Canon's own display of it may be off). Reads only. */
        int sh_now = lens_info.raw_shutter, av_now = lens_info.raw_aperture, iso_now = lens_info.raw_iso;
        int disp_now = lv_disp_mode, killed_now = canon_gui_front_buffer_disabled() ? 1 : 0;
        int idle_now = (lv && liveview_display_idle()) ? 1 : 0;     /* it reads Canon's current GUI task: only in LiveView */
        int kill_now = kill_canon_gui_mode;
        if (kill_now != kill_set)
        {
            ev_add(22, kill_now, kill_set);
            kill_set = kill_now;
        }
        if (disp_now != disp)
        {
            ev_add(18, disp_now, disp);
            disp = disp_now;
        }
        if (killed_now != killed)
        {
            ev_add(19, killed_now, lv_disp_mode);
            killed = killed_now;
        }
        if (idle_now != idle)
        {
            ev_add(20, idle_now, 0);
            idle = idle_now;
        }
        if (sh_now != sh || av_now != av || iso_now != iso)
        {
            int first = sh < 0;
            if (sh_now != sh || av_now != av)
            {
                ev_add(16, sh_now, av_now);
            }
            if (iso_now != iso)
            {
                ev_add(17, iso_now, (int) lens_info.iso);
            }
            sh = sh_now;
            av = av_now;
            iso = iso_now;
            if (expo_box_wanted(first))
            {
                expo_box(2000);
            }
        }
        struct mlv_lite_status st;
        uint32_t * s = 0, * d = 0;
        int lvm_now = (lv ? 1 : 0) | (is_movie_mode() ? 2 : 0);
        int menu_now = gui_menu_shown() ? 1 : 0;
        int crop_now = crop_rec_uhd32_state();
        if (lv_dispsize != zoom)
        {
            ev_add(4, lv_dispsize, zoom);
            zoom = lv_dispsize;
        }
        if (menu_now != menu)
        {
            ev_add(5, menu_now, 0);
            menu = menu_now;
        }
        if (lvm_now != lvm)
        {
            ev_add(6, lvm_now, 0);
            lvm = lvm_now;
        }
        if (crop_now != crop)
        {
            ev_add(8, crop_now, crop);
            crop = crop_now;
        }
        if (mlv_lite_get_status(&st))
        {
            if (st.state != rec)
            {
                ev_add(7, st.state, st.frames);
                rec = st.state;
            }
            if (st.total_slots != slots)
            {
                ev_add(14, st.total_slots, 0);
                slots = st.total_slots;
            }
        }
        display_filter_get_buffers(&s, &d);
        /* version 27.5 (E114, camera 2026-12-07): Canon's LiveView picture goes through its buffers in turn, so the
           source differs at every look. Up to 27.4 that made a journal line and a card write for every look (about 7
           a second while LiveView was on; the journal's last 948 lines were all of this kind) and events that did not
           fit (30 in the 27.2 run). A state is the destination (Magic Lantern's own buffer) and whether there is a
           source at all. */
        if ((uint32_t) d != dst || ((uint32_t) s != 0) != (src != 0))
        {
            ev_add(9, (int) (uint32_t) s, (int) (uint32_t) d);
        }
        src = (uint32_t) s;
        dst = (uint32_t) d;
        if (MEM(ev_low) != w38 || MEM(ev_low + 0x44) != w7c)
        {
            w38 = MEM(ev_low);
            w7c = MEM(ev_low + 0x44);
            ev_add(10, (int) w38, (int) w7c);
        }
        if (!running && rec <= 0 && !pic_busy && !rearm_running && !cal_running)    /* the log is written by one task at a time */
        {
            const char * why = "";
            if (++n % 5 == 0 && !gui_menu_shown())     /* version 28: kept while a menu is open (its Status) */
            {
                st_where = btn_where(&why);     /* every 500 ms */
                st_why = why;
            }
            if (ev_tail != ev_head || ev_lost)
            {
                ev_busy = 1;
                ev_log();
                out_flush();
                ev_busy = 0;
            }
        }
        msleep(100);
    }
}

/* version 27 (C1): the info bar: 4K READY (green) / 4K WAIT (yellow) / 4K OFF (red) in the UHD preset; 4K REC in a clip */
static LVINFO_UPDATE_FUNC(uhd32_lvinfo)
{
    LVINFO_BUFFER(16);
    int w = st_where;
    const char * why = st_why;
    if (!rec_btn_on())
    {
        return;
    }
    if (running)
    {
        snprintf(buffer, sizeof(buffer), btn_mode ? "4K REC" : "4K TEST");
        item->color_bg = COLOR_RED;
        return;
    }
    if (w == 1)
    {
        snprintf(buffer, sizeof(buffer), "4K READY");
        item->color_bg = COLOR_GREEN1;
    }
    else if (w == 2)
    {
        snprintf(buffer, sizeof(buffer), why[0] == 'w' ? "4K WAIT" : "4K OFF");
        item->color_bg = why[0] == 'w' ? COLOR_YELLOW : COLOR_RED;
    }
}

/* version 27.1 (E106): shutter, aperture and ISO setting next to it, in the UHD preset */
static LVINFO_UPDATE_FUNC(uhd32_expo_lvinfo)
{
    LVINFO_BUFFER(28);
    if (!rec_btn_on() || (!running && !cal_running && st_where == 0))
    {
        return;
    }
    expo_text(buffer, sizeof(buffer));
}

static struct lvinfo_item uhd32_info_items[] =
{
    {
        .name = "UHD32 4K",
        .which_bar = LV_TOP_BAR_ONLY,
        .update = uhd32_lvinfo,
        .preferred_position = 40,
        .priority = 10,
    },
    {
        .name = "UHD32 exposure",
        .which_bar = LV_TOP_BAR_ONLY,
        .update = uhd32_expo_lvinfo,
        .preferred_position = 41,
        .priority = 10,
    },
};

/* version 27 (A3, C3): every key into the journal; in the UHD preset at x5 the zoom key does nothing (zoom_lock): a change of
   zoom takes the preset away and is a known trigger of Canon's assert hLvJob->hJpegMemSuite (handover/EXPERIMENTS.md:277) */
static unsigned int uhd32_keypress_cbr(unsigned int key)
{
    ev_add(2, (int) key, lv_dispsize);
    if (key == MODULE_KEY_PRESS_ZOOMIN && zoom_lock && rec_btn_on() && lv && is_movie_mode() && lv_dispsize == 5
        && !gui_menu_shown() && crop_rec_uhd32_state() >= 1)
    {
        ev_add(15, (int) key, lv_dispsize);
        NotifyBox(2000, "UHD32: zoom stays x5 in the 4K\npreset (Movie, 4K RAW: Zoom lock).");
        return 0;
    }
    return 1;
}

/* version 26: what a clip started with the REC button gave, on the screen and in the log */
static void btn_summary(const struct clip * c, int n)
{
    int t10 = c->frames * (c->period / 100) / 1000;     /* tenths of a second */
    int whole = n > 0 && c->ran && !c->buffer_full && !c->card_error[0] && !c->card_error[1] && !c->comp_err;
    btn_res_whole = whole;              /* version 28: for the final test run */
    btn_res_frames = c->frames;
    btn_res_target = c->target;
    btn_res_rate = c->rate;
    btn_res_refuse = c->refuse;
    btn_res_temp = clip_temp_max;
    {
        /* version 28.1: files over 4 GB (T0); a card whose write at the limit failed all the same changes its files at
           4 GB again from the next clip on */
        struct lossless_test * lt281 = lossless_test5_get();
        if (lt281)
        {
            LOG("version 28.1: files over 4 GB allowed: CF %s, SD %s; file changes in this clip: CF %d, SD %d; writes failed at 4 GB "
                "on such a card: CF %d, SD %d\n", (big_ok & 1) ? "yes" : "no", (big_ok & 2) ? "yes" : "no", (int) lt281->chunk246_n[0],
                (int) lt281->chunk246_n[1], (int) lt281->big_fail_n[0], (int) lt281->big_fail_n[1]);
            for (int k = 0; k < 2; k++)
            {
                if (lt281->big_fail_n[k])
                {
                    big_ok &= ~(1 << k);
                }
            }
        }
    }
    if (c->s_regs || c->s_end || !c->s_used)
    {
        cap_probed = 0;                 /* version 27: the next clip makes the capture trial again */
    }
    LOG("version 26, REC button: %d frames (%d.%d s), %s; end: %s; REC presses %d; camera %d C at the start, highest %d C\n",
        c->frames, t10 / 10, t10 % 10, whole ? "whole" : "NOT whole", end_text[c->end], btn_presses, clip_temp0, clip_temp_max);
    if (whole)
    {
        NotifyBox(10000, "UHD32 4K clip: %d frames\n%d.%d s, saved whole.\n%s", c->frames, t10 / 10, t10 % 10, end_text[c->end]);
    }
    else
    {
        NotifyBox(15000, "UHD32 4K clip: %d frames\n%d.%d s, NOT WHOLE.\n%s", c->frames, t10 / 10, t10 % 10, end_text[c->end]);
    }
}

static void uhd32_task(void * arg)
{
    struct tm now;
    char name[16], reason[80], text[88];
    int old_bitdepth = -1, n = 0, between = 0, code;
    int v12 = 0, v12_step = 0;          /* versions 12 and 13: the series of clips (13: three steps) */
    int fix_was = 0;                    /* version 7: crop_rec's preview values were on when the run began (and are off for it) */
    int pos = 0, nofit = 0;
    int resume_at = -1;                 /* the clip the next run is to start with, when this one cannot go on */
    int n_main = 0;                     /* clips of the list (the clip with the normal clock comes after them) */
    const struct clip * ref = 0;        /* the clip with the normal clock, if it was recorded */
    int finished = 0;                   /* the run got to its end */
    int rows_next = 0;                  /* 1: the next clip has raw rows as rows_probe says (worked out after the clip before) */
    int rows_again = 0;                 /* clips with raw rows that were recorded a second time: bit 0 RUNG_ROWS, bit 1 RUNG_12R,
                                           bit 2 RUNG_12R10 */
    int table_bad = 0;                  /* version 8: the clip with the fitted table was not ok: the clips after it have Canon's */

    memset(clips, 0, sizeof(clips));
    memset(diag_done, 0, sizeof(diag_done));
    arm_run = 1;
    ab_wanted = 0;
    mem_freed = 0;
    sig_off = 0;
    hook_calls = 0;
    have_last = 0;
    frames_seen = 0;
    refreshes = 0;

    /* the menu has just been closed: Magic Lantern saves its settings to the card now, and crop_rec sets
       LiveView up anew (zoom x1 and back) to put its preset in place */
    msleep(btn_mode ? 200 : 3000);      /* version 26: no menu to close after the REC button */
    for (int w = 0; ev_busy && w < 50; w++)
    {
        msleep(10);                     /* version 27: a journal write */
    }
    for (int w = 0; pic_busy && w < 150; w++)
    {
        msleep(100);                    /* version 25: the step after power-on is being made (pic_task) */
    }
    for (int k = 0; k < BTN_STEPS; k++)
    {
        btn_step_ms[k] = -1;            /* version 27.6 */
    }
    btn_step(0);

    ev_add(11, 1, btn_mode);            /* version 27: the journal */
    LoadCalendarFromRTC(&now);
    LOG("\n===== uhd32 %s%s, %04d-%02d-%02d %02d:%02d:%02d =====\n", VERSION, btn_mode ? ", REC button" : "", now.tm_year + 1900,
        now.tm_mon + 1, now.tm_mday, now.tm_hour, now.tm_min, now.tm_sec);
    LOG("version 26: camera temperature %d C (raw %d); a clip ends at %d C; the fast clock is held %d s at most\n",
        TEMP_C(efic_temp), efic_temp, TEMP_STOP_C, FAST_LIMIT_MS / 1000);
    log_settings();                     /* version 27.2 */

    /* ---- what cannot be right in a few seconds is refused at once */
    code = ready_now();
    if (code == R_OK || code == R_ZOOM || code == R_REGS || code == R_WINDOW || code == R_SIZE || code == R_BUSY)
    {
        code = R_OK;                    /* these get their time in wait_ready */
    }
    if (code == R_OK && !mlv_lite_set_lv_pause_hook(uhd32_pause_hook))
    {
        code = R_MLV;
    }
    if (code == R_OK && !sat_ok())
    {
        code = R_MLV;                   /* version 21: the mlv_lite on the card is not the one built with this module */
    }
    if (code == R_OK)
    {
        struct mlv_lite_timing tm;
        if (!rec_timing(&tm))
        {
            code = R_MLV;
        }
    }
    {
        int cards = cards_ready();
        LOG("cards: CF %s, %d MB free; SD %s, %d MB free; card spanning %d\n", rd_cf ? "there" : "missing", rd_cf_mb,
            rd_sd ? "there" : "missing", rd_sd_mb, rd_st.spanning);
        if (code == R_OK)
        {
            code = cards;
        }
    }
    btn_step(1);
    if (code != R_OK)
    {
        clips[0].refuse = code;
        LOG("not started: %s (zoom x%d, preset state %d, recorder state %d, RAW video %d, lossless %d)\n", refuse_text[code],
            rd_zoom, rd_crop, rd_st.state, rd_st.raw_enabled, rd_st.lossless);
        out_flush();
        say_refused(&clips[0]);
        goto end;
    }

    /* the raw stream: mlv_lite asks for it as well; this module reads raw frames itself and so asks too */
    LOG("raw stream %s, raw frame %dx%d; Global Draw %s\n", raw_lv_is_enabled() ? "on" : "OFF", raw_info.width, raw_info.height,
        get_global_draw_setting() ? "on" : "OFF (no live picture in this preset)");
    raw_lv_request();
    raw_asked = 1;
    log_display("start");
    if (rec_mem(MLV_LITE_MEM_REPORT))
    {
        LOG("start: recorder memory: shoot %d MB, SRM %d MB, %d slots; frame buffers %x %x, first slot %x; last start refused: %s\n",
            rec_m.shoot_bytes >> 20, rec_m.srm_bytes >> 20, rec_m.slots, rec_m.full0, rec_m.full1, rec_m.slot0, start_text(rec_m.start_refusal));
    }
    else
    {
        LOG("start: the mlv_lite on the card does not report its memory (not the build of version 6)\n");
    }
    if (!btn_mode)
    {
        map_log("start");               /* version 22 (version 27: not for the REC button) */
    }
    log_scale_regs("start");
    if (!btn_mode)
    {
        enc_probe_arm(2);               /* the recorder's next two test compressions while idle are timed stage by stage */
    }

    /* Version 7: crop_rec's values for Canon's preview path are off while this module records. With them the
       raw frame's rows 0 to 1624 lay displaced in memory (camera, 2026-12-03); Canon's own values come back
       when LiveView is set up anew, and with those every reading of version 6 was right. */
    if (crop_rec_uhd32_preview)
    {
        int ok;
        fix_was = crop_rec_uhd32_preview;
        crop_rec_uhd32_preview = 0;
        ok = lv_refresh() && frames_coming(8000);
        LOG("preview fix was on (%d): off for this run, LiveView set up anew, %s\n", fix_was, ok ? "frames coming" : "NO frames yet");
        log_preview("fix off");
    }
    /* version 22: the raw frame of the preset has to be there now; if it is not, the way back at once
       (raw_back), and no clip without it */
    mem_note("start");
    if (!raw_there())
    {
        int back = raw_wait(2000);      /* a frame size that has just changed */
        if (!back)
        {
            back = raw_back("start") && frames_coming(8000);
            LOG("start: the raw frame of the preset was missing: %s\n", back ? "back, frames coming" : "NOT back");
            if (!back)
            {
                clips[0].refuse = R_SIZE;
                LOG("not started: no raw frame of the preset; switch the camera off and on, and select the entry again\n");
                out_flush();
                say_refused(&clips[0]);
                goto end;
            }
            map_log("start, raw frame back");
        }
    }

    btn_step(2);
    old_bitdepth = bitdepth;
    if (start_at < 0 || start_at > RUNG_V12)
    {
        start_at = RUNG_V12;            /* a saved value that is not on the list */
    }
    v12 = (start_at == RUNG_V12) || btn_mode;     /* version 26: the REC button records as the run's B1 */
    pos = v12 ? RUNG_12R10 : start_at;
    LOG("crop_rec bit depth setting was %d; the run starts with clip %d of the list (UHD32 start at)\n", old_bitdepth, pos + 1);
    log_preview("start");
    if (!btn_mode)
    {
        log_tasks();
    }
    LOG("this run: selection number %d since the camera was switched on; the menu was %s when it came\n", select_n,
        select_menu ? "open" : "NOT open");
    out_flush();                        /* version 12: the head of a run is on the card before anything is tried */
    if (!btn_mode || !cap_probed)
    {
        cap_probe(btn_mode);            /* version 10 (version 27: for the REC button once after power-on) */
        cap_probed = 1;
        cap_ok_saved = cap_ok;
    }
    else
    {
        cap_ok = cap_ok_saved;
        LOG("version 27: rows by capture: the trial of this power-on again (%s)\n", cap_ok ? "EXACT" : "NOT exact");
    }
    btn_step(3);
    if (btn_mode && !cap_ok)
    {
        LOG("version 27: REC button: the capture trial is not exact: no clip\n");
        NotifyBox(10000, "UHD32 4K: capture trial failed.\nNo clip. Switch the camera\noff and on.");
        cap_probed = 0;
        out_flush();
        goto end;
    }

    /* ---- version 25, part A: the encoder while idle; what it finds decides the clips' table, predictor and frame
       memories (v25_decide). A test that fails does not stop the run; an encoder that no longer gives the reference's
       bytes does. */
    v25_on = 0;
    if (v12)
    {
        if (btn_mode)
        {
            /* version 26: table U (PASS on the camera six times, E93-E99), predictor 1; no idle test before the clip */
            a1 = T_PASS;
            a2 = T_SKIP;
            LOG("version 26: REC button: table U, predictor 1, no idle test\n");
        }
        else if (!v25_tests())
        {
            LOG("version 25: the encoder does not give the reference's bytes after a test: no clip in this run; "
                "switch the camera off and on\n");
            NotifyBox(60000, "UHD32 v25: the encoder is not\nwell after a test. No clip.\nSwitch the camera off and on.");
            out_flush();
            goto end;
        }
        v25_decide();
        v25_on = 1;
    }
    btn_step(4);

    /* ---- the clips. The list (clips 1 to N_AUTO): the next one after a clip the recorder did not keep up with.
       Then, whether a clip of the list was recorded whole or the recorder kept up with none: the divider 12
       with Canon's table, the divider 13 with the fitted table, and - if that one is ok - the divider 12 with it.
       If the recorder did not keep up with the fitted table: the divider 13 and then the divider 12 with raw rows. */
    for (;;)
    {
        struct clip * c = &clips[n];
        int dv = ladder[pos].dv, depth = ladder[pos].depth, next = -1;
        int secs = (pos == RUNG_TABLE || pos == RUNG_ROWS) ? TABLE_SECONDS : 60;
        if (v12)
        {
            /* version 12, all with the divider 12, the fitted table and the last rows written by the capture:
               step 1: 20 s as on 2026-12-04 (10 bit, 256 rows, no timer): only measures how late "readout done" comes
                       and why (that clip had 11 in 100 frames displaced; this one is expected to be NOT ok the same way);
               step 2: the same for 60 s with the timer behind "readout done";
               step 3: the compressing task above the EVF task and 128 rows, 20 s;
               step 4 (only when step 3 was not ok): the same with 192 rows;
               step 5: 12 bit, 60 s, with the fewest rows that were ok */
            /* version 13 (in place of the five steps above): 10 bit, the compressing task BELOW the EVF task
               (priority 0x10), no timer; step 1: 128 rows for 60 s; only when that is not ok: step 2, 192 rows
               for 20 s, and step 3, 256 rows for 20 s */
            /* version 14 (card throughput; in place of the three steps above): 256 rows, the compressing task
               at priority 0xF (the settings of the whole clip of 2026-12-04 21:27), and load taken off the
               memory bus: step 1: 12 bit 60 s, all three switches; step 2 (only when step 1 was not whole):
               10 bit 60 s, all three; step 3: 12 bit 20 s with ML's preview drawn; step 4: 12 bit 20 s as
               before, for comparison */
            /* version 15 (live picture; in place of the four steps above): 12 bit, 256 rows, switches 1 + 2;
               step 1: 60 s with Magic Lantern's live picture ON (in version 14 every clip had it off: the
               screen showed Canon's stripes); step 2: live picture off and switch 8, as step 1 of version
               14 - 60 s when step 1 was not whole, else 20 s; step 3 (only when step 1 was not whole): 20 s,
               live picture on with a pause of 500 ms after every picture; step 4: 20 s, compressing task at
               priority 0x10 (below the EVF task), live picture as in the step that was whole */
            /* version 16 (in place of the four steps above; the live picture was never drawn because Canon's
               symbols were on the screen): 256 rows, switches 1 + 2; step 1: 12 bit 60 s with the live picture;
               step 2 (only when step 1 was not whole): 10 bit 60 s with the live picture; step 3: 12 bit 20 s,
               live picture off and switch 8 (what the picture costs); step 4: 12 bit 20 s with the live
               picture, compressing task at priority 0x10 */
            /* version 17 (in place of the four steps above; the user: 12 bit is required): the task that draws the
               live picture has priority 0x18, the two writing tasks 0x19 and 0x1a, so every picture held the
               writers back. Step 1: 60 s, live picture, writers at 0x11; step 2 (only when step 1 was not
               whole): 60 s, a pause of 300 ms after every picture, writers at 0x17; step 3: 20 s without the
               picture, writers at 0x11; step 4: 20 s without the picture, writers as always */
            /* version 20 (in place of the four steps above; camera 2026-12-05 16:00): with 256 raw rows the
               encoder ends right at "readout done", so the compressing task sometimes works just when the EVF
               task has to (displaced frames), and 256 rows are the most data. All steps: live picture, writers
               at 0x11, switches 1 + 2. Step 1: 128 raw rows, 60 s; step 2: 192 rows, 60 s when step 1 was not
               whole, else 30 s; step 3: 256 rows, 20 s (the comparison) */
            /* version 21 (in place of the three steps above; the user, 2026-12-05: the cards have to take 160
               to 170 MiB/s, no further clip "to try" before they do): ONE clip of SAT_SECONDS that only
               measures, the "saturated clip" (sat_...): 12 bit, 256 raw rows (the most data: the cards stay
               behind on any normally lit scene), switches 1 + 2, writers at 0x11; the compressing task
               drops the frames the cards cannot take */
            /* version 24.4 (camera 2026-12-06 12:48: the lean re-arm worked in the clip, 64 raw rows too; the
               pair took 156 MiB/s): TWO clips. Step 1: a real clip, 12 bit, 60 s, 64 raw rows (128 while the
               compressing task is behind), every frame with the lean re-arm, the lean picture with a pause of
               300 ms, the cards leave each other's memory block and the block being filled. Step 2: the
               saturated clip, recorded the same way before its first phase (sat_def) */
            depth = 0;
            secs = v12_step == 0 ? (btn_mode ? BTN_SECONDS : B1_SECONDS) : v12_step == 1 ? 20 : SAT_SECONDS;   /* version 25: B1, B2, B3 */
        }
        if (ml_shutdown_requested || stop_request || !lv || n >= N_CLIPS)
        {
            between = n + 1;            /* ended before this clip */
            break;
        }
        c->rung = pos;
        c->table = ladder[pos].table && !table_bad;
        c->div = div_n[dv];
        c->word = div_word[dv];
        c->period = div_period[dv];
        c->fps = div_fps[dv];
        c->bits = depth_bits[depth];
        c->noview = ladder[pos].noview;
        c->target = secs == 60 ? div_frames[dv] : secs * div_fps[dv] / 1000;
        c->probe_from = dv == 0 ? 4 : 48;       /* with the divider 12 a clip may end within a second */
        bitdepth = depth_set[depth];
        LOG("\ncrop_rec bit depth setting to %d\n", depth_set[depth]);
        if (ladder[pos].rows || (pos == RUNG_TABLE && cap_ok))
        {
            /* version 10: written by the capture, or (the trial was not exact) by nobody: a control clip. A fixed
               number; the larger one when the clip is recorded a second time, and with 10 bit */
            c->rows = rows_next ? ROWS_SECOND : ROWS_FIRST;
            c->rmode = cap_ok ? 1 : 2;
            LOG("raw rows: %d a frame, written by %s\n", c->rows, cap_ok ? "the capture" : "NOBODY (a control clip: its frames have no picture in those rows)");
            rows_next = 0;
        }
        c->prio = 0x0F;
        c->wd = 0;
        c->bus = 0;
        c->gap = 0;
        c->wprio = 0;
        c->pair = 0;
        c->lean = 0;
        c->rearm = 0;                   /* version 24.4 */
        c->rows_hi = 0;
        if (v12)
        {
            c->rows = ROWS244;          /* version 24.4 (version 21: 256) */
            c->rows_hi = ROWS244_HI;
            c->rearm = 1;
            c->sat = (v12_step == 2);   /* version 25: B1 and B2 are real clips, B3 the card test */
            c->pauses = (v12_step == 1);        /* version 25, B2 */
            c->prio = 0x0F;
            c->wprio = 0x11;
            c->pair = 2;                /* version 24.4 (version 24: 1); before the first phase the clip is recorded as in it */
            c->lean = 1;
            c->wd = 0;
            c->noview = 0;
            c->bus = c->noview ? 0xB : 0x3;
            c->gap = GAP244_MS;         /* version 24.4 (version 23: none) */
            if (!c->noview)
            {
                int was = lv_disp_mode, before = info_presses;
                int off = canon_symbols_off();
                LOG("version 16: Canon's symbols on the screen were %s; INFO pressed %d times; now %s\n", was ? "ON" : "off",
                    info_presses - before, off ? "off: Magic Lantern may draw" : "STILL ON: no live picture in this clip");
                if (!btn_mode || info_presses != before)
                {
                    msleep(1500);           /* version 27: the REC button sleeps only when INFO was pressed */
                }
                {
                    /* version 24.3: the display filter's output buffer (asked for by Magic Lantern's core whenever
                       the filter is on and the buffer is not there): without it no live picture is drawn */
                    uint32_t * s243 = 0, * d243 = 0;
                    int waited = 0;
                    for (; waited < 3000; waited += 100)
                    {
                        display_filter_get_buffers(&s243, &d243);
                        if (d243)
                        {
                            break;
                        }
                        msleep(100);
                    }
                    LOG("version 24.3: the display filter's output buffer is %s (waited %d ms)\n",
                        d243 ? "there" : "NOT THERE: no live picture in this clip", waited);
                }
                log_draw_state("before the clip", 0);
            }
            LOG("version 21, step %d: %d bit, %d raw rows, %d s, compressing task at priority %x, bus switches %x (1 Canon's LV/HD channels silent, 2 exposure task suspended, 8 global draw off), Magic Lantern's live picture %s, pause after a picture %d ms\n",
                v12_step + 1, c->bits, c->rows, secs, c->prio, c->bus, c->noview ? "off" : "ON", c->gap);
            LOG("version 21, writing tasks: priority %x (0: the recorder's own 19 and 1a; the live picture is drawn at 18)\n", c->wprio);
            if (c->sat)
            {
                LOG("version 24: frames picked by memory block and the lean live picture where a phase says so; every frame at least %d KiB\n",
                    SAT_PAD_KIB);
            }
            {
                /* version 24.6 */
                int rd246 = sd_flag(0x50), wr246 = sd_flag(0x54), re246 = sd_flag(0x4C);
                int cl246 = sd_unlatch();
                LOG("version 24.6, step %d: SD driver's flags before the clip: read error %d, write error %d, set up again %d (-1: not this driver); read error cleared now: %d\n",
                    v12_step + 1, rd246, wr246, re246, cl246);
            }
            LOG("version 24.4, step %d: %s; every frame with the encoder's lean re-arm; %d raw rows, %d while a compression ends more than %d us after the next frame came\n",
                v12_step + 1, c->sat ? "the card test, before its first phase" : "a real clip", c->rows, c->rows_hi, LAG244_US);
            LOG("version 24.4, step %d: the lean picture; the writing tasks leave a frame in a memory block the other one reads or the encoder fills, when another waits\n",
                v12_step + 1);
        }
        if (v12 && v12_step == 0 && btn_mode)
        {
            NotifyBox(3000, "UHD32 4K: the clip starts.\nREC again: stop. At most %d s.", BTN_SECONDS);
            msleep(300);
        }
        else if (v12 && v12_step == 0)
        {
            /* version 25: the letters of the states (C to F) are for the user's look at the screen (H58) */
            NotifyBox(4000, "UHD32 v27: C\nclip 1 of 4: 12 bit, %d s.\nWAIT for the result.", B1_SECONDS);
            msleep(2500);
        }
        else if (v12 && v12_step == 1)
        {
            NotifyBox(4000, "UHD32 v27: D\nclip 2 of 4: 20 s, the CF\ncard pauses twice.");
            msleep(2500);
        }
        else if (c->sat)
        {
            NotifyBox(4000, "UHD32 v27: E\nclip 3 of 4: card test, %d s.\nWAIT for the result.", secs);
            msleep(2500);
        }
        else
        {
            NotifyBox(2000, "UHD32: clip %d: %d s at /%d,\n%dx%d, %d bit%s%s.", n + 1, secs, c->div,
                RES_X, RES_Y, c->bits, c->table ? ", table" : "", c->rows ? ", raw rows" : "");
            msleep(300);
        }
        n++;
        run_clip(c, n);

        if (v12)
        {
            struct lossless_test * lt14 = lossless_test5_get();
            if (lt14)
            {
                int clip_ms = c->frames * (c->period / 100) / 10;
                int per10 = clip_ms > 0 ? lt14->view_n * 10000 / clip_ms : 0;
                LOG("version 21, step %d: live picture %s: %d drawn in %d ms (%d.%d a second), %d us each, longest %d us\n", v12_step + 1,
                    c->noview ? "off" : "ON", lt14->view_n, clip_ms, per10 / 10, per10 % 10,
                    lt14->view_n ? lt14->view_us / (uint32_t) lt14->view_n : 0, lt14->view_max);
                if (sat_ok())
                {
                    LOG("version 23: Magic Lantern asked the recorder %d times whether the picture may be drawn, the answer was yes %d times\n",
                        (int) lt14->view_ask, (int) lt14->view_yes);
                }
                if (sat_ok())
                {
                    /* version 24.4: the whole clip (the card test's phases: sat_line) */
                    LOG("version 24.4, step %d: lean re-arm %d frames, %d us each outside the encoder's run, failed %d; Canon's sequence %d frames; compressed too late %d\n",
                        v12_step + 1, (int) lt14->rc_n, lt14->rc_n ? (int) (lt14->rc_out_us / lt14->rc_n) : 0, (int) lt14->rc_fail,
                        (int) lt14->std_n, (int) lt14->over_n);
                    LOG("version 24.4, step %d: compressions that ended after the next frame came %d, by at most %d us; captures given %d raw rows for that: %d\n",
                        v12_step + 1, (int) lt14->lag_n, (int) lt14->lag_max, c->rows_hi, (int) lt14->rows_hi_n);
                    LOG("version 24.4, step %d: frames taken while the other card wrote %d, the oldest in a block of its %d, another taken %d; ",
                        v12_step + 1, (int) lt14->pair_picks, (int) lt14->pair_clash, (int) lt14->pair_moved);
                    LOG("the oldest in the block being filled %d, another taken %d; ready then: 1: %d, 2: %d, 3: %d, more: %d\n",
                        (int) lt14->pair_fill, (int) lt14->pair_fill_moved, (int) lt14->pair_ready[0], (int) lt14->pair_ready[1],
                        (int) lt14->pair_ready[2], (int) lt14->pair_ready[3]);
                    LOG("version 24.4, step %d: lean pictures %d; the idle test compression's frame memory was set free %d times since the camera was switched on\n",
                        v12_step + 1, (int) lt14->lean_n, (int) lt14->slot0_freed);
                    /* version 24.5 */
                    LOG("version 24.5, step %d: the recorder's alarms (message and beep): frame check, mark gone %d (first at frame %d), data end with the mark %d (first at %d); ",
                        v12_step + 1, (int) lt14->alarm_n[0], (int) lt14->alarm_first[0], (int) lt14->alarm_n[1], (int) lt14->alarm_first[1]);
                    LOG("frame not saved %d (first at %d); queue overflow %d; slot check %d; beeps %d; frames made longer whose end was the capture's mark (set right): %d\n",
                        (int) lt14->alarm_n[2], (int) lt14->alarm_first[2], (int) lt14->alarm_n[3], (int) lt14->alarm_n[4],
                        (int) lt14->alarm_beeps, (int) lt14->pad_mark_n);
                    LOG("version 24.5, step %d: log writes so far %d; not on the SD card as written: %d (the first: write %d, returned %d of %d bytes); kept on the CF card (%s): %d\n",
                        v12_step + 1, out_writes, out_fail, out_fail_at, out_fail_ret, out_fail_len, LOG_FILE_CF, out_cf);
                    /* version 24.6 */
                    LOG("version 24.6, step %d: file changes at 4 GB: CF %d (closing the full file %d us, the next file and its headers %d us, at frame %d), SD %d (%d us, %d us, at frame %d)\n",
                        v12_step + 1, (int) lt14->chunk246_n[0], (int) lt14->chunk246_fin_us[0], (int) lt14->chunk246_new_us[0], (int) lt14->chunk246_frame[0],
                        (int) lt14->chunk246_n[1], (int) lt14->chunk246_fin_us[1], (int) lt14->chunk246_new_us[1], (int) lt14->chunk246_frame[1]);
                    LOG("version 24.6, step %d: SD driver's flags after the clip: read error %d, write error %d, set up again %d; read error cleared %d times so far (%d at a log write); log writes good at the second try %d\n",
                        v12_step + 1, sd_flag(0x50), sd_flag(0x54), sd_flag(0x4C), sd_cleared, sd_cleared_log, out_again);
                    lt14->rows_hi = 0;  /* a clip started by hand is recorded as always */
                }
                LOG("version 21, step %d: bus switches asked %x, done %x, channels silenced %x; ", v12_step + 1, c->bus, lt14->bus_done, lt14->bus_chan);
                log_speed("produced ", c->rate);
                log_speed(" MiB/s, written at the end CF ", c->speed[0]);
                log_speed(" + SD ", c->speed[1]);
                log_speed(" = ", c->speed[0] + c->speed[1]);
                LOG(" MiB/s, %d frames of %d\n", c->frames, c->target);
                lt14->bus = 0;          /* a clip started by hand is recorded as always */
                lt14->view_gap = 0;
                lt14->wr_prio[0] = lt14->wr_prio[1] = 0;
                lt14->pause_ms[0] = lt14->pause_ms[1] = 0;      /* version 25 */
            }
            v25_clip_log(v12_step + 1); /* version 25 */
            if (c->pauses)
            {
                pause25_log(v12_step + 1);
            }
            out_flush();                /* version 24.4: a clip's lines are on the card before the next clip */
            if (btn_mode)
            {
                finished = 1;           /* version 26: the REC button records one clip */
                break;
            }
            if (!c->ok && !sound(c) && !(v25_on && sound25(c)))
            {
                finished = c->ran;      /* the camera is not as it should be: the run ends here */
                break;
            }
            if (v12_step >= 2)
            {
                finished = 1;           /* version 25: the three clips were recorded (version 24.4: two) */
                break;
            }
            if (v12_step == 0)
            {
                v15_whole = (c->frames >= c->target && !c->buffer_full);
            }
            v12_step += 1;              /* version 20: every step is recorded */
            if (!c->back || n >= N_CLIPS)
            {
                break;                  /* LiveView is not at its frame period again: no further clip in this run */
            }
            continue;
        }

        if (pos < N_AUTO)
        {
            if (c->ok)
            {
                next = RUNG_12;
            }
            else if (!too_slow(c))
            {
                break;                  /* not ok for another reason: the run ends here */
            }
            else if (pos + 1 < N_AUTO)
            {
                next = pos + 1;
            }
            else
            {
                nofit = 1;              /* the recorder did not keep up in any clip of the list */
                next = RUNG_12;
            }
        }
        else if (pos == RUNG_12)
        {
            if (!c->ok && !too_slow(c))
            {
                break;
            }
            next = RUNG_TABLE;
        }
        else if (pos == RUNG_TABLE || pos == RUNG_ROWS)
        {
            /* version 9: on to the clip the run is for, whatever this one's figures, as long as the camera is as it
               should be (LiveView back, the clock registers normal, no card error) */
            if (!c->ok && !sound(c))
            {
                finished = c->ran;
                break;
            }
            if (!c->ok && pos == RUNG_TABLE && c->rmode == 1)
            {
                /* version 10: only what the rows themselves did wrong changes the clips after this one */
                if (c->s_regs || c->s_end || c->comp_err || !c->s_used)
                {
                    LOG("\nclip %d is not ok with its last rows written by the capture: the clips after it are control clips\n", n);
                    cap_ok = 0;
                }
            }
            else if (!c->ok && pos == RUNG_TABLE)
            {
                if (c->comp_err)
                {
                    LOG("\nthe encoder failed with the fitted table: the clips after this one are recorded with Canon's table\n");
                    table_bad = 1;
                }
                if (arm_run)
                {
                    /* this clip was recorded whole on the camera on 2026-12-03; the early capture start is what is new in it */
                    LOG("\nclip %d is not ok: the clips after it are recorded with the capture started in the vsync call, as in version 8\n", n);
                    arm_run = 0;
                }
            }
            if (pos == RUNG_TABLE && arm_run && !(c->rows && c->rmode == 1))
            {
                /* ... and so are they when the clip counts as ok but its last frames are not whole in memory
                   (version 12: not asked of a clip whose last rows the capture writes elsewhere - row 2216 of
                   the buffer is then an old one, and this check gave a false alarm on 2026-12-04) */
                int of = 0, whole = cap_trace_whole(&of);
                if (whole < of)
                {
                    LOG("\nclip %d: only %d of its last %d frames begin their rows with dark pixels: the clips after it are\n", n, whole, of);
                    LOG("recorded with the capture started in the vsync call, as in version 8\n");
                    arm_run = 0;
                }
            }
            next = RUNG_12R;
        }
        else if (pos == RUNG_12T)
        {
            if (c->ok || !sound(c))
            {
                finished = 1;           /* 23.97 fps with the table alone; or the camera is not as it should be */
                break;
            }
            next = RUNG_12R;
        }
        else
        {
            /* RUNG_12R or RUNG_12R10: the clip the run is for. Not ok, the camera as it should be: once more with
               more raw rows, then with 10 bit. No estimate decides here (version 9). */
            if (c->ok || !sound(c) || n >= N_CLIPS)
            {
                finished = 1;
                break;
            }
            if (pos == RUNG_12R && !(rows_again & 2))
            {
                LOG("\nnot ok with %d raw rows: the same clip with %d\n", c->rows, ROWS_SECOND);
                rows_next = 1;
                rows_again |= 2;
                next = RUNG_12R;
            }
            else if (pos == RUNG_12R)
            {
                LOG("\nnot ok with %d raw rows either: the same with 10 bit and %d rows\n", c->rows, ROWS_SECOND);
                rows_next = 1;
                next = RUNG_12R10;
            }
            else
            {
                finished = 1;
                break;
            }
        }
        if (!c->back)
        {
            resume_at = next;           /* LiveView is not at its frame period again: no further clip in this run */
            break;
        }
        pos = next;
    }

    if (btn_mode)
    {
        btn_summary(&clips[0], n);      /* version 26: no control clip, no verdicts */
        goto btn_tail;
    }

    /* ---- version 6: no clip ok, and the run got as far as a clock switch: REF_SECONDS with the normal clock.
       Does the recorder record at all in this preset, and what do its frames look like? */
    n_main = n;
    {
        int any_ok = 0, tried = 0, left = 0;
        for (int i = 0; i < n; i++)
        {
            if (clips[i].ok) any_ok = 1;
            if (clips[i].tried) tried = 1;
            if (regs_left(&clips[i]) || clips[i].picture_lost) left = 1;    /* version 13: no control clip then */
        }
        /* version 25: in the run of version 25 always (test B4, H53: does the SD card take the clip after the card test?) */
        if ((!any_ok || v25_on) && tried && !left && !between && resume_at < 0 && !ml_shutdown_requested && !stop_request && lv
            && !gate_changed && !gp_changed && regs_normal())
        {
            struct clip * c = &clips[n];
            struct lossless_test * lt25 = lossless_test5_get();
            uint32_t sd0 = 0, cf0 = 0, calls0 = 0;
            int fail0 = out_fail, cleared0 = sd_cleared;
            if (v25_on)
            {
                v25_mem_back();         /* Canon's table and the whole frame in this clip: the recorder's own memories */
                NotifyBox(4000, "UHD32 v27: F\nclip 4 of 4: control, %d s.\nWAIT for the result.", REF_SECONDS);
                msleep(2500);
                {
                    int rd = sd_flag(0x50), wr = sd_flag(0x54), re = sd_flag(0x4C), cl = sd_unlatch();
                    LOG("\nversion 25, B4 (H53): SD driver's flags before the control clip: read error %d, write error %d, "
                        "set up again %d; read error cleared now: %d\n", rd, wr, re, cl);
                }
                if (lt25)
                {
                    sd0 = lt25->sat_blocks[1];
                    cf0 = lt25->sat_blocks[0];
                    calls0 = lt25->sat_calls[1];
                }
            }
            c->rung = N_RUNGS;          /* none of the list */
            c->div = div_n[DIV_NORMAL];
            c->word = 0;
            c->period = div_period[DIV_NORMAL];
            c->fps = div_fps[DIV_NORMAL];
            c->bits = depth_bits[0];
            c->target = REF_SECONDS * div_fps[DIV_NORMAL] / 1000;
            c->probe_from = 4;
            if (v12)
            {
                /* version 24: after the saturated clip, the clip with the normal clock is recorded the way the test
                   would record now: switches 1 + 2, writers at 0x11, frames picked by memory block, the lean picture
                   (on 2026-12-05 the plain one failed twice: with the tree's picture and without the switches the
                   cards took 116-119 MiB/s of the 121.5 it makes) */
                c->bus = 0x3;
                c->wprio = 0x11;
                c->pair = 1;
                c->lean = 1;
            }
            bitdepth = depth_set[0];
            LOG("\nno clip of this run is ok: one of %d s with the normal clock%s\n", REF_SECONDS,
                v12 ? "; switches 1 + 2, writers at 11, frames picked by memory block, lean picture" : "");
            NotifyBox(2000, "UHD32: clip %d: %d s with the\nnormal clock, %dx%d, %d bit.", n + 1, REF_SECONDS, RES_X, RES_Y, c->bits);
            msleep(300);
            out_flush();                /* version 24.4: on 2026-12-06 the run was cut in this clip, the log's last part lost */
            n++;
            run_clip(c, n);
            ref = c;
            {
                struct lossless_test * lt24 = lossless_test5_get();
                if (lt24 && v12)
                {
                    LOG("version 24, the clip with the normal clock: %d pictures drawn, %d of them lean, %d us each, longest %d us\n",
                        lt24->view_n, sat_ok() ? (int) lt24->lean_n : -1, lt24->view_n ? (int) (lt24->view_us / (uint32_t) lt24->view_n) : 0,
                        (int) lt24->view_max);
                    if (sat_ok())
                    {
                        LOG("   frames taken while the other card wrote: %d; the oldest lay in a memory block of the other's: %d; another taken for it: %d\n",
                            (int) lt24->pair_picks, (int) lt24->pair_clash, (int) lt24->pair_moved);
                    }
                    lt24->bus = 0;      /* a clip started by hand is recorded as always */
                    lt24->wr_prio[0] = lt24->wr_prio[1] = 0;
                }
            }
            if (v25_on && lt25)
            {
                /* version 25, B4: what the SD card took in this clip, and the log writes since */
                b4_ran = c->ran;
                b4_sd_mb = (int) ((lt25->sat_blocks[1] - sd0) / 2048);
                b4_cf_mb = (int) ((lt25->sat_blocks[0] - cf0) / 2048);
                b4_sd_calls = (int) (lt25->sat_calls[1] - calls0);
                b4_log_fail = out_fail - fail0;
                b4_cleared = sd_cleared - cleared0;
                LOG("version 25, B4 (H53): in the control clip the SD card took %d MB in %d write calls, the CF card %d MB\n",
                    b4_sd_mb, b4_sd_calls, b4_cf_mb);
                LOG("version 25, B4 (H53): SD driver's flags after it: read error %d, write error %d, set up again %d; "
                    "read error cleared %d times since before it\n", sd_flag(0x50), sd_flag(0x54), sd_flag(0x4C), b4_cleared);
                out_flush();
                b4_log_fail = out_fail - fail0;
                LOG("version 25, B4 (H53): log writes that did not reach the SD card since before the control clip: %d\n", b4_log_fail);
            }
        }
    }

    /* ---- version 25.2: A3 (H55) is closed - PASS on the camera, 2026-12-06 17:0x (version 25.1): given 2 MB, the
       encoder wrote its 7.8 MB round and round within them and nothing past them, and was well after it (E94) */
    if (v25_on)
    {
        a3 = T_SKIP;
        snprintf(a3_why, sizeof(a3_why), "closed: PASS in E94 (the encoder stays within its memory)");
    }

    /* ---- version 6, last: the frame was misread with the normal clock - the same scan with crop_rec's preview
       registers off (Canon's own values come back when LiveView is set up anew), then with Magic Lantern's
       overlays off as well. Nothing is recorded; everything is put back. */
    if (ab_wanted && !ml_shutdown_requested && !stop_request && lv && !gui_menu_shown() && !gate_changed && !gp_changed && regs_normal())
    {
        int old_preview = crop_rec_uhd32_preview;
        LOG("\n--- the raw frame was misread with the normal clock: the scan with other settings\n");
        if (frames_coming(8000))
        {
            log_preview("as found");
            log_scale_regs("as found");
            scan_series("as found", 1000);
        }
        crop_rec_uhd32_preview = 0;
        if (lv_refresh() && frames_coming(8000))
        {
            log_preview("preview fix off");
            log_scale_regs("preview fix off");
            scan_series("preview fix off", 1000);
            view_off();
            msleep(600);
            log_scale_regs("preview fix off, overlays off");
            scan_series("preview fix off, overlays off", 1000);
            view_on();
        }
        else
        {
            LOG("preview fix off: LiveView did not come back as before (%s)\n", refuse_text[ready_now()]);
        }
        crop_rec_uhd32_preview = old_preview;
        lv_refresh();
        out_flush();
    }

    /* Where the next run starts: at the clip this run could not go on to, when that was only because LiveView
       did not come back at its frame period (the camera has to be switched off and on first, and Magic Lantern
       saves this setting when it is); at the top of the list after a run that got to its end; otherwise where
       this run started. */
    if (resume_at >= 0)
    {
        start_at = resume_at;
    }
    else if (finished)
    {
        start_at = v12 ? RUNG_V12 : RUNG_TABLE;
    }

    /* version 24.4: left out (the encoder's time by width and height is known: handover/EXPERIMENTS.md E85) */
    if (0 && n && clips[0].sat && clips[0].ran && lv && !mem_freed && !ml_shutdown_requested && !stop_request)
    {
        width_probe();                  /* version 24.1: after the card test, before its result */
    }

    /* ---- the result: the clips one by one in the log; on the screen what the run is for */
    {
        const struct clip * last = &clips[n_main ? n_main - 1 : 0];
        const struct clip * a = 0, * b = 0, * t = 0, * bt = 0, * r = 0, * br = 0;
        char l1[20], l2[35], l3[35];

        LOG("\nRESULT:\n");
        for (int i = 0; i < n; i++)
        {
            const struct clip * c = &clips[i];
            if (c->rung < N_AUTO && (!a || !a->ok)) a = c;      /* the clip of the list that is ok, else the last of them */
            if (c->rung == RUNG_12)    b = c;
            if (c->rung == RUNG_TABLE) t = c;
            if (c->rung == RUNG_12T)   bt = c;
            if (c->rung == RUNG_ROWS)  r = c;
            if (c->rung == RUNG_12R || c->rung == RUNG_12R10) br = c;      /* the last of them */
            clip_reason(c, text, sizeof(text));
            LOG("clip %d (%s, %d.%03d fps): %s%s\n", i + 1, clip_name(c, name, sizeof(name)), c->fps / 1000, c->fps % 1000,
                c->ok ? "ok" : "NOT ok: ", c->ok ? "" : text);
            if (c->ran)
            {
                LOG("   %d frames of %d, frame period %d us, compression mean %d us (max %d), %d KiB a frame, ", c->frames, c->target,
                    c->per_mean, c->comp_mean, c->comp_max, c->kb_frame);
                log_speed("", c->rate);
                log_speed(" MiB/s produced; written CF ", c->speed[0]);
                log_speed(" + SD ", c->speed[1]);
                LOG(" MiB/s\n");
            }
            if (c->ran && c->table)
            {
                LOG("   fitted table: by the sample taken before the clip a frame has %d KiB, and %d KiB with Canon's table\n",
                    c->kb_fit, c->kb_canon);
            }
            if (c->ran && c->rows)
            {
                LOG("   raw rows: %d a frame, %d frames; encoder %d us a frame; written by %s\n", c->rows, c->r_frames, c->r_enc,
                    c->rmode == 1 ? "the capture" : c->rmode == 2 ? "NOBODY (control clip)" : "the processor's copy");
            }
            if (c->ran)
            {
                LOG("   capture start: %d early, %d in the vsync call; latest %d us after the end of the capture before (%d timed)\n",
                    c->a_early, c->a_late, c->a_go_n ? c->a_go[2] : 0, c->a_go_n);
            }
        }
        if (n_main >= 2 && clips[1].sat && clips[1].ran)
        {
            sat_sum();                  /* version 21; version 24.4: the card test is the second clip */
        }
        if (v25_on && n_main >= 3 && clips[2].sat && clips[2].ran)
        {
            sat_sum();                  /* version 25: the card test is the third clip */
        }
        if (v25_on)
        {
            v25_verdicts(n_main);       /* version 25: one line a test, and the screen (state G) */
        }
        if (nofit)
        {
            LOG("no clip of 60 s with the divider 13 and Canon's table recorded whole: the recorder did not keep up in any.\n");
        }
        if (between)
        {
            LOG("ended before clip %d: %s\n", between, ml_shutdown_requested ? "camera switched off" : !lv ? "LiveView ended" : "stopped by the user");
        }
        if (resume_at >= 0)
        {
            LOG("LiveView came back with a frame period of %d us, not %d, also after it was set up anew: no further clip in this run.\n",
                last->after_mean, PERIOD_24);
            LOG("\"UHD32 start at\" is set to the next clip: switch the camera off and on, and select the entry again.\n");
        }

        if (!n)
        {
            NotifyBox(15000, "UHD32: stopped before clip 1.\nNothing written.");
        }
        else if (n_main == 1 && !ref && last->refuse != R_OK && last->refuse < R_ENDED)
        {
            LOG("not started: %s\n", refuse_text[last->refuse]);
            say_refused(last);
        }
        else if (v25_on)
        {
            /* version 25: the screen was written by v25_verdicts */
        }
        else if (n_main >= 2 && clips[1].sat && clips[1].ran)
        {
            /* version 24.4: the first clip, and what the cards took in the card test (version 21) */
            clip_reason(&clips[1], text, sizeof(text));
            wrap(reason, sizeof(reason), text, SCREEN_LINE);
            sat_screen(reason, &clips[0]);
        }
        else if (!b && !t && !bt && !r && !br && !last->ok && !between && resume_at < 0)
        {
            /* the run ended at a clip of the list */
            clip_reason(last, text, sizeof(text));
            wrap(reason, sizeof(reason), text, SCREEN_LINE);
            if (ref)
            {
                reason[48] = 0;         /* the screen message keeps 98 characters */
                NotifyBox(60000, "Clip %d %s: NOT ok\nNormal clock: %s\n%s", n_main, clip_name(last, name, sizeof(name)),
                    ref->ok ? "OK" : "NOT ok", reason);
            }
            else
            {
                NotifyBox(60000, "UHD32 NOT ok, clip %d (%s):\n%s", n_main, clip_name(last, name, sizeof(name)), reason);
            }
        }
        else
        {
            l1[0] = l2[0] = l3[0] = 0;
            /* first line: the list */
            if (a)
            {
                snprintf(l1, sizeof(l1), "/%d %d bit: %s", a->div, a->bits, a->ok ? "OK" : "NOT ok");
            }
            else
            {
                snprintf(l1, sizeof(l1), "from clip %d", clips[0].rung + 1);
            }
            /* second line: the divider 12 with Canon's table; what the fitted table makes of a frame */
            if (b)
            {
                if (b->ok)
                {
                    snprintf(l2, sizeof(l2), "/12: OK");
                }
                else if (b->ran)
                {
                    snprintf(l2, sizeof(l2), "/12: %d fr", b->frames);
                }
                else
                {
                    snprintf(l2, sizeof(l2), "/12: no clip");
                }
            }
            if (t)
            {
                int len = strlen(l2);
                const char * sep = len ? ". " : "";
                if (t->ok)
                {
                    /* against the clip of the list when that one had the same bit depth, else against the sample */
                    snprintf(l2 + len, sizeof(l2) - len, "%sTable %d/%d KiB", sep, t->kb_frame,
                        (a && a->ran && a->bits == t->bits && a->kb_frame) ? a->kb_frame : t->kb_canon);
                }
                else
                {
                    snprintf(l2 + len, sizeof(l2) - len, "%sTable %s", sep, t->ran ? "NOT ok" : "no clip");
                }
            }
            /* third line: the divider 12 with raw rows, or with the fitted table alone, or what is to be done, or why
               the run ended */
            if (resume_at >= 0)
            {
                snprintf(l3, sizeof(l3), "Camera off/on, then select again");
            }
            else if (br && br->ok)
            {
                /* the line has 34 characters */
                snprintf(l3, sizeof(l3), br->rmode == 2 ? "/12 %d bit %d rows: control OK" : "/12 %d bit, %d rows: 60 s OK", br->bits, br->rows);
            }
            else if (br && br->ran)
            {
                snprintf(l3, sizeof(l3), "/12 %db %d rows: %d fr %d us", br->bits, br->rows, br->frames, br->comp_mean);
            }
            else if (r && !r->ok)
            {
                snprintf(l3, sizeof(l3), "raw rows at /13: %s", r->ran ? "NOT ok" : "no clip");
            }
            else if (bt && bt->ok)
            {
                snprintf(l3, sizeof(l3), "/12 + table: 60 s OK, %d.%02d fps", bt->fps / 1000, bt->fps % 1000 / 10);
            }
            else if (bt && bt->ran)
            {
                snprintf(l3, sizeof(l3), "/12+table: %d fr, compr %d us", bt->frames, bt->comp_mean);
            }
            else if (between)
            {
                snprintf(l3, sizeof(l3), "stopped before clip %d", between);
            }
            else if (!last->ok)
            {
                clip_reason(last, text, sizeof(text));
                snprintf(l3, sizeof(l3), "%s", text);
            }
            else
            {
                snprintf(l3, sizeof(l3), "Log: %s", LOG_FILE);
            }
            if (!l2[0])
            {
                snprintf(l2, sizeof(l2), "%s", l3);
                snprintf(l3, sizeof(l3), "Log: %s", LOG_FILE);
            }
            NotifyBox(60000, "UHD32: %s\n%s\n%s", l1, l2, l3);
        }
    }

btn_tail:
    /* A clip that lost the picture or left clock registers changed: nothing more until the camera has been
       switched off and on. */
    for (int i = 0; i < n && !locked; i++)
    {
        const struct clip * c = &clips[i];
        if (regs_left(c))
        {
            locked = 2;
            LOG("CLOCK REGISTERS NOT BACK after clip %d: 0xC0400028 reads %x, GPClk1 %x / %x, after three write-backs.\n",
                i + 1, c->gate_after, c->div_after, c->en_after);
            LOG("The entry is locked until the camera has been switched off and on.\n");
            NotifyBox(60000, "UHD32: clock registers NOT back\n(%x %x %x). Switch the camera\noff and on. %s",
                c->gate_after, c->div_after, c->en_after, LOG_FILE);
        }
        else if (c->picture_lost)
        {
            locked = 1;
            LOG("PICTURE LOST in clip %d. The entry is locked until the camera has been switched off and on.\n", i + 1);
            NotifyBox(60000, "UHD32: PICTURE LOST (clip %d).\nSwitch the camera off and on.\nLocked until then. %s", i + 1, LOG_FILE);
        }
    }

end:
    if (old_bitdepth >= 0)
    {
        bitdepth = old_bitdepth;
    }
    if (!crop_rec_uhd32_preview && pic_on)
    {
        pic_state = 1;                  /* version 25.2: the fix is off now: the step after power-on is not needed any more */
    }
    if (fix_was && pic_on)
    {
        /* version 25 (H58): the fix stays off after the run, so that Magic Lantern's picture is right (with the fix on it
           is drawn from a raw frame whose lines 0 to 1624 are displaced: noise on the upper 71 % of the screen) */
        LOG("version 25: the preview fix stays off after the run (\"UHD32 picture after power-on\" is ON)\n");
        pic_state = 1;
    }
    else if (fix_was)
    {
        /* as it was before the run; crop_rec writes its values when LiveView is set up anew */
        int done;
        crop_rec_uhd32_preview = fix_was;
        done = lv_refresh();
        LOG("preview fix on again (%d), LiveView set up anew: %s\n", fix_was, done ? "done" : "not now (the values come with the next mode change)");
        /* version 22: this step can lose the raw frame (camera, 2026-12-05); the camera is not left that way */
        if (done && lv && is_movie_mode() && !ml_shutdown_requested)
        {
            if (!raw_wait(3000))
            {
                int back = raw_back("end");
                LOG("end: the raw frame of the preset was missing after that: %s\n",
                    back ? "back" : "NOT back (switch the camera off and on before recording)");
            }
        }
    }
    if (mem_freed)
    {
        rec_mem(MLV_LITE_MEM_TAKE);     /* the recorder's memory, should a wait have ended in between */
        mem_freed = 0;
    }
    restore_all();
    view_on();
    sat_off();                          /* version 21 */
    enc_probe_stop();
    enc_table(0);
    enc_rows(0);
    if (v25_on || v25_mem)
    {
        /* version 25: the recorder's own frame memories, no pause asked for, no test switch left on */
        struct lossless_test * lt25 = lossless_test5_get();
        v25_mem_back();
        if (lt25)
        {
            lt25->pause_ms[0] = lt25->pause_ms[1] = 0;
            lt25->split_write = 0;
        }
        v25_on = 0;
    }
    mlv_lite_set_lv_pause_hook(0);
    if (raw_asked)
    {
        raw_asked = 0;
        raw_lv_release();
    }
    if (out_lost)
    {
        LOG("(%d characters of the log did not fit)\n", out_lost);
        out_lost = 0;
    }
    LOG("hook calls %d, LiveView set up anew %d times; registers at the end: %x %x %x %x\n", hook_calls, refreshes,
        MEM(REG_7C), MEM(GATE_REG), MEM(GP1_DIV_REG), MEM(GP1_EN_REG));
    {
        struct mlv_lite_status st;
        rec_status(&st);
        if (st.state == 0)
        {
            out_flush();
        }
    }
    if (btn_mode)
    {
        LOG("version 27, REC button: recording %d ms after the REC key; ready again %d ms after the second REC\n",
            btn_rec_ms, btn_t1 ? get_ms_clock() - btn_t1 : -1);
        LOG("version 27.6, REC key steps, ms after it: task %d, checks %d, raw frame %d, capture trial %d, tables %d\n",
            btn_step_ms[0], btn_step_ms[1], btn_step_ms[2], btn_step_ms[3], btn_step_ms[4]);
        LOG("version 27.6, REC key steps: camera normal %d, signal %d, table %d, clock %d, settled %d, start %d, rec %d\n",
            btn_step_ms[5], btn_step_ms[6], btn_step_ms[7], btn_step_ms[8], btn_step_ms[9], btn_step_ms[10],
            btn_step_ms[11]);
    }
    ev_add(11, 0, btn_mode);
    ev_log();
    out_flush();
    stop_request = 0;
    btn_mode = 0;
    btn_stop = 0;
    running = 0;
}

/* ---- version 26: the REC button records one clip the way the run's clip B1 is recorded (the user, 2026-12-06): the
   UHD preset, 12 bit, table U, 22 frame memories, 64 raw rows by the capture, the lean picture; REC again stops it,
   BTN_SECONDS at most, TEMP_STOP_C ends it. The recorder (mlv_lite.c of version 26) asks this module first. ---- */
static CONFIG_INT("uhd32.rec_btn", rec_btn, 1);
static int rec_btn_on(void)
{
    return rec_btn;
}
extern WEAK_FUNC(ret_0) int mlv_lite_set_rec_key_hook(int (*hook)(void));      /* mlv_lite.c of version 26 */

/* version 27 (A4): where the REC key goes. 0: the recorder's own (not the UHD preset, or Magic Lantern's menu open); 1: a clip of
   this module can start (its own start checks the rest, as after the menu); 2: the UHD preset, but no clip now: the key is taken
   and *why says why (26.1 gave such a key to the recorder or to Canon; the user, 2026-12-06: "I do not know which mode I am in") */
static int btn_where(const char ** why)
{
    int r = ready_now();
    *why = "";
    if (rd_crop < 1 || gui_menu_shown())
    {
        return 0;
    }
    if (!lv)
    {
        /* version 27.4 (E114): LiveView off (Canon switches it off when the USB cable is plugged in): START / STOP is
           Canon's way to switch it on again. Up to 27.3 the key was taken here ("no clip now, camera state") and
           LiveView could not come back by the key - neither by Magic Lantern's force_liveview(). */
        return 0;
    }
    if (locked)
    {
        *why = "locked: switch the camera\noff and on";
        return 2;
    }
    if (pic_busy || rearm_running)
    {
        *why = pic_busy ? "wait: power-on step" : "wait: encoder test";
        return 2;
    }
    if (r == R_OK || r == R_ZOOM || r == R_REGS || r == R_WINDOW || r == R_SIZE)
    {
        return 1;
    }
    *why = refuse_text[r];
    return 2;
}

/* called by the recorder's key handler (Magic Lantern's GUI task) when REC is pressed; 1: this module took the key */
static int uhd32_rec_key(void)
{
    const char * why;
    int w;
    if (final_running)
    {
        /* version 28.2 (E125): during a run of tests the REC key does nothing, also during the run's clips (they end by
           themselves; the status box says what goes on). 28: between the clips only, and at T4 it started the clip */
        ev_add(3, 6, running);
        return 1;
    }
    if (cal_running && !running)
    {
        ev_add(3, 5, 0);                /* version 27.1: the calibration clip is being prepared: the key does nothing */
        return 1;
    }
    if (running)
    {
        if (btn_mode)
        {
            if (!btn_stop)
            {
                btn_t1 = get_ms_clock();
            }
            btn_stop = 1;               /* the watch ends the clip at its next look (20 ms) and puts everything back */
            btn_presses++;
            ev_add(3, 3, btn_presses);
            return 1;
        }
        ev_add(3, 4, 0);
        return 0;                       /* a test run: the recorder's own REC, as before */
    }
    if (!rec_btn)
    {
        ev_add(3, 0, -1);
        return 0;                       /* the recorder's own REC */
    }
    w = btn_where(&why);
    ev_add(3, w, rd_crop);
    if (w == 0)
    {
        return 0;                       /* not the UHD preset, or the menu: the recorder's own REC */
    }
    if (w == 2)
    {
        NotifyBox(5000, "UHD32 4K: no clip now.\n%s", why);
        return 1;
    }
    btn_mode = 1;
    btn_stop = 0;
    btn_presses = 1;
    btn_t0 = get_ms_clock();
    btn_t1 = 0;
    btn_rec_ms = -1;
    stop_request = 0;
    running = 1;
    NotifyBox(3000, "UHD32 4K: getting ready...");
    task_create("uhd32_btn", 0x1e, 0x4000, uhd32_task, 0);
    return 1;
}

/* ---- version 27.1 (E106): the calibration clip of the stripes (handover/BUILD_ORDER_paski.md part K). The first one
   (2026-12-07, M07-1749 / 1750: ISO 100, 1/96) was 5.5 EV too dark, and the user cannot set aperture or shutter while
   Canon's display of them is off. One selection: the widest aperture and 1/30 (Canon's slowest in movie mode at 24p), the
   brightness of three bands of the raw frame, then a clip of CAL_SECONDS with the REC button's settings, then the user's
   shutter and aperture back (Magic Lantern's lens_set_rawshutter / lens_set_rawaperture: the properties Canon's dials
   change). The ISO is not changed. ---- */
#define CAL_SECONDS     10
#define CAL_SAT_IDLE    14153           /* version 27.3 (E110): white above black of the frame BEFORE a clip (16200 - 2047) */
#define CAL_SHUTTER     96              /* lens_info.raw_shutter of 1/30 */
#define CAL_OK_PCT      80              /* the bright end at least this share of the white: as wanted */
#define CAL_MIN_PCT     40              /* below this: no clip (too dark to be of use) */
#define CAL_BRIGHT_PCT  95              /* the middle band at or above this: too bright (shorter shutter, up to 3 EV) */
#define CAL_UP_PCT      85              /* version 28.6: too dark - the ISO up while the bright end stays at most this */
#define CAL_ISO_MAX     112             /* version 28.6: ... up to ISO 3200 (Magic Lantern's raw ISO code) */
enum { CAL_OK, CAL_DARKISH, CAL_DARK, CAL_BRIGHT, CAL_NORAW };
static const char * const cal_text[] = { "ok", "a bit dark (recorded)", "TOO DARK (no clip)", "too bright", "raw frame not readable" };
extern int get_current_shutter_reciprocal_x1000();

/* version 27.3 (E110): the white of the frame the calibration measures. It is measured before the clip, on the 14-bit frame
   at full gain (white 16200, black 2047: 14153 above black); crop_rec's 12 bit lowers the gain only while recording
   (crop_rec.c:1312-1349), so the white of a recorded clip (3514, E105) is 4 times lower and must not be used here.
   27.1 / 27.2 did: a frame judged 4 times too bright (M07-2026 recorded at 1/250 with 20 pct of white). At ISO 100 the
   share of the white is the same before and in the clip (camera: picture 2815 before, 661 in the clip; white 14153 / 3514) */
static int cal_sat(void)
{
    int sat = (int) raw_info.white_level - (int) raw_info.black_level;
    return (sat >= 8000 && sat <= 16383) ? sat : CAL_SAT_IDLE;
}

/* the mean of 32 rows of the raw frame (every 7th pixel across the picture) above the dark columns' mean in the same rows:
   part 0 the top, 1 the middle, 2 the bottom of the picture; -1: the raw frame is not as expected */
static int raw_band(int part)
{
    uint32_t a = ((uint32_t) raw_info.buffer) & ~0x40000000;
    int x1 = raw_info.active_area.x1, x2 = raw_info.active_area.x2, y1 = raw_info.active_area.y1, y2 = raw_info.active_area.y2;
    if (raw_info.bits_per_pixel != 14 || raw_info.width != RAW_W || raw_info.height != RAW_H || raw_info.pitch != RAW_W * 14 / 8)
    {
        return -1;
    }
    if (a < 0x00100000 || a + (uint32_t) (RAW_W * 14 / 8 * RAW_H) > 0x20000000)
    {
        return -1;
    }
    if (x1 < 112 || x2 > RAW_W || x2 - x1 < 1000 || y1 < 0 || y2 > RAW_H || y2 - y1 < 400)
    {
        return -1;
    }
    const uint8_t * base = (const uint8_t *) (a | 0x40000000) + sig_off;
    int pitch = RAW_W * 14 / 8;
    int y0 = part == 0 ? y1 + 16 : part == 1 ? (y1 + y2) / 2 - 16 : y2 - 48;
    uint32_t sum = 0, dark = 0;
    int n = 0, nd = 0;
    for (int y = y0; y < y0 + 32; y++)
    {
        for (int x = x1 + 32; x < x2 - 32; x += 7)
        {
            sum += raw_pixel(base, pitch, x, y);
            n++;
        }
        for (int x = 32; x < 96; x++)
        {
            dark += raw_pixel(base, pitch, x, y);
            nd++;
        }
    }
    int m = (int) (sum / n), d = (int) (dark / nd);
    return m > d ? m - d : 0;
}

/* version 27.2 (E108): the mean of a centre box of the raw frame above the mean of the dark columns in the same rows, for
   the preset's frame at x5 (324 x 180 pixels) and Canon's own at x1 (108 x 60: the 5D3's x1 frame reads every third
   line and puts three columns in one; HYPOTHESIS: so both boxes cover the same piece of the sensor). Without dark columns
   left of the picture the black level of the description is taken. -1: not readable */
static int raw_spot(void)
{
    uint32_t a = ((uint32_t) raw_info.buffer) & ~0x40000000;
    int w = raw_info.width, h = raw_info.height, pitch = raw_info.pitch;
    int x1 = raw_info.active_area.x1, x2 = raw_info.active_area.x2, y1 = raw_info.active_area.y1, y2 = raw_info.active_area.y2;
    int big = w >= 3000, bw = big ? 324 : 108, bh = big ? 180 : 60;
    if (raw_info.bits_per_pixel != 14 || w < 1000 || h < 600 || pitch != w * 14 / 8)
    {
        return -1;
    }
    if (a < 0x00100000 || a + (uint32_t) (pitch * h) > 0x20000000)
    {
        return -1;
    }
    if (x1 < 0 || x2 > w || x2 - x1 < 2 * bw || y1 < 0 || y2 > h || y2 - y1 < 2 * bh)
    {
        return -1;
    }
    const uint8_t * base = (const uint8_t *) (a | 0x40000000) + (big ? sig_off : 0);
    int cx = ((x1 + x2) / 2) & ~7, cy = ((y1 + y2) / 2) & ~1;
    uint32_t sum = 0, dark = 0;
    int n = 0, nd = 0;
    for (int y = cy - bh / 2; y < cy + bh / 2; y++)
    {
        for (int x = cx - bw / 2; x < cx + bw / 2; x++)
        {
            sum += raw_pixel(base, pitch, x, y);
            n++;
        }
        for (int x = 8; x < x1 - 8; x++)
        {
            dark += raw_pixel(base, pitch, x, y);
            nd++;
        }
    }
    int m = (int) (sum / n), d = nd >= 32 * bh ? (int) (dark / nd) : raw_info.black_level;
    return m > d ? m - d : 0;
}

/* the gradient may run either way: its bright end is the brighter of top and bottom */
static int cal_verdict(int bright, int mid, int sat)
{
    if (bright < 0 || mid < 0)
    {
        return CAL_NORAW;
    }
    if (mid * 100 >= sat * CAL_BRIGHT_PCT)
    {
        return CAL_BRIGHT;
    }
    if (bright * 100 < sat * CAL_MIN_PCT)
    {
        return CAL_DARK;
    }
    if (bright * 100 < sat * CAL_OK_PCT)
    {
        return CAL_DARKISH;
    }
    return CAL_OK;
}

/* version 28.6 (E132): how many EV more the gradient takes - its bright end at most CAL_UP_PCT of white afterwards */
static int cal_ev_up(int bright, int sat)
{
    int ev = 0;
    if (bright < 1)
    {
        bright = 1;
    }
    while (ev < 6 && (bright << (ev + 1)) <= sat * CAL_UP_PCT / 100)
    {
        ev++;
    }
    return ev;
}

/* version 28.6: ISO from Magic Lantern's raw code (whole stops from ISO 100; else the code) */
static int cal_iso_num(int raw)
{
    return raw >= 72 && (raw - 72) % 8 == 0 && raw <= 136 ? 100 << ((raw - 72) / 8) : raw;
}

/* version 28.6 (E132): the gradient's brightness at the exposure as it is, before the test changes anything - a log line */
static void cal_look(const char * when)
{
    char t[40];
    raw_lv_request();
    msleep(500);
    raw_update_params();
    expo_text(t, sizeof(t));
    if (raw_there())
    {
        int top = raw_band(0), mid = raw_band(1), bot = raw_band(2), b = top > bot ? top : bot;
        LOG("version 28.6, calibration %s: %s, 1/%d s by Magic Lantern\n", when, t, get_current_shutter_reciprocal_x1000() / 1000);
        LOG("   top %d, middle %d, bottom %d above black; bright end %d pct of white\n", top, mid, bot,
            b > 0 ? b * 100 / CAL_SAT_IDLE : 0);
    }
    else
    {
        LOG("version 28.6, calibration %s: %s; raw frame %dx%d, not the preset's: not measured\n", when, t, raw_info.width,
            raw_info.height);
    }
    raw_lv_release();
}

static void cal_task(void * arg)
{
    struct tm now;
    const char * why = "";
    char t0[40], t[40];
    int sh0 = lens_info.raw_shutter, av0 = lens_info.raw_aperture;
    int sh_set = 0, av_set = 0, top = -1, mid = -1, bot = -1, bright = -1, v = CAL_NORAW, clip = 0, w, back;
    int sat = CAL_SAT_IDLE;                                     /* version 27.3 */
    int asked = 0;
    int iso0 = lens_info.raw_iso, iso_up = 0, n_short = 0;    /* version 28.6 */

    for (int i = 0; i < 30 && (gui_menu_shown() || ev_busy); i++)
    {
        msleep(100);
    }
    msleep(1000);                       /* the menu has just been closed */
    expo_text(t0, sizeof(t0));
    LoadCalendarFromRTC(&now);
    LOG("\n===== uhd32 %s, calibration clip, %04d-%02d-%02d %02d:%02d:%02d =====\n", VERSION, now.tm_year + 1900, now.tm_mon + 1,
        now.tm_mday, now.tm_hour, now.tm_min, now.tm_sec);
    LOG("version 27.1, calibration: before: %s (shutter code %d, aperture code %d, widest %d, ISO setting %d)\n", t0, sh0, av0,
        lens_info.raw_aperture_min, lens_info.raw_iso);
    LOG("version 27.1, calibration: Kill Canon GUI %d, Canon's symbols %d, screen idle %d\n", kill_canon_gui_mode, lv_disp_mode,
        lv ? liveview_display_idle() : -1);
    log_settings();                     /* version 27.2 */
    ev_add(21, 1, 0);
    w = btn_where(&why);
    if (w != 1 || running)
    {
        LOG("version 27.1, calibration: no clip now (%s)\n", w == 0 ? "not the UHD preset, or the menu open" : why);
        NotifyBox(10000, "UHD32 calibration: no clip now.\n%s", w == 0 ? "Needs the UHD preset at x5." : why);
        goto end;
    }
    if (!cal_in_run)
    {
        cal_look("before the test");   /* version 28.6 */
    }
    if (lens_info.raw_aperture_min && av0 != lens_info.raw_aperture_min)
    {
        av_set = 1;
        lens_set_rawaperture(lens_info.raw_aperture_min);
    }
    if (sh0 > CAL_SHUTTER)
    {
        static const int codes[] = { CAL_SHUTTER, CAL_SHUTTER + 3, CAL_SHUTTER + 5, CAL_SHUTTER + 8 };
        sh_set = 1;
        for (int i = 0; i < (int) COUNT(codes) && codes[i] < sh0; i++)
        {
            if (lens_set_rawshutter(codes[i]))
            {
                break;
            }
        }
    }
    raw_lv_request();
    asked = 1;
    x1_spot = -1;
    msleep(500);
    raw_update_params();
    if (!raw_there())
    {
        /* version 27.2 (E108): right after power-on the raw frame is Canon's 2080x1318; the REC button's way back (raw_back:
           zoom x1 and back) gives the preset's frame, and on the way Canon's own x1 frame is measured */
        LOG("version 27.2, calibration: raw frame %dx%d, not the preset's 4000x2220: the way back of the REC button\n",
            raw_info.width, raw_info.height);
        x1_spot_want = 1;
        raw_back("calibration");
        x1_spot_want = 0;
    }
    for (int step = 0; ; step++)
    {
        msleep(1500);                   /* the new exposure in the frames */
        raw_update_params();
        top = raw_band(0);
        mid = raw_band(1);
        bot = raw_band(2);
        bright = top > bot ? top : bot;
        sat = cal_sat();
        v = cal_verdict(bright, mid, sat);
        expo_text(t, sizeof(t));
        LOG("version 27.1, calibration: %s (shutter code %d, 1/%d s by Magic Lantern, aperture code %d)\n", t, lens_info.raw_shutter,
            get_current_shutter_reciprocal_x1000() / 1000, lens_info.raw_aperture);
        LOG("version 27.3, calibration: top %d, middle %d, bottom %d above black; bright end %d pct of white (%d): %s\n", top,
            mid, bot, bright > 0 ? bright * 100 / sat : 0, sat, cal_text[v]);
        ev_add(21, 10 + v, bright);
        if (step == 0)
        {
            int s5 = raw_spot();
            if (x1_spot >= 0)
            {
                LOG("version 27.2, calibration: centre, same settings: Canon's own x1 %d, the 4K preset %d above black: 4K / x1 = "
                    "%d/1000\n", x1_spot, s5, x1_spot > 0 && s5 >= 0 ? s5 * 1000 / x1_spot : -1);
            }
            else
            {
                LOG("version 27.2, calibration: centre of the 4K preset %d above black; x1 not measured (no zoom change needed)\n",
                    s5);
            }
        }
        if (v == CAL_BRIGHT && n_short < 3 && lens_info.raw_shutter + 8 <= 152)
        {
            n_short++;
            sh_set = 1;
            lens_set_rawshutter(lens_info.raw_shutter + 8);     /* 1 EV shorter */
            continue;
        }
        if ((v == CAL_DARK || v == CAL_DARKISH) && iso_up < 2 && lens_info.raw_iso > 0 && lens_info.raw_iso < CAL_ISO_MAX)
        {
            /* version 28.6 (E132): too dark - the ISO up, the bright end at most CAL_UP_PCT of white */
            int ev = cal_ev_up(bright, sat), from = lens_info.raw_iso, to = from + 8 * ev;
            if (to > CAL_ISO_MAX)
            {
                to = CAL_ISO_MAX;
            }
            if (to > from)
            {
                LOG("version 28.6, calibration: %s - ISO %d -> %d (code %d -> %d), %d EV more light wanted\n",
                    v == CAL_DARK ? "too dark" : "a bit dark", cal_iso_num(from), cal_iso_num(to), from, to, ev);
                lens_set_rawiso(to);
                iso_up++;
                continue;
            }
        }
        break;
    }
    if (v == CAL_DARK)
    {
        NotifyBox(20000, "UHD32 calibration: TOO DARK at\nISO %d, no clip. Bright end %d\npct of white.",
            cal_iso_num(lens_info.raw_iso), bright * 100 / sat);
        goto restore;
    }
    if (v == CAL_BRIGHT || v == CAL_NORAW)
    {
        NotifyBox(20000, v == CAL_BRIGHT ? "UHD32 calibration: too bright,\nno clip. Monitor darker."
            : "UHD32 calibration: raw frame not\nreadable, no clip.");
        goto restore;
    }
    if (running)
    {
        LOG("version 27.1, calibration: a run began meanwhile: no clip\n");
        goto restore;
    }

    /* the clip: as one started with the REC button (uhd32_rec_key), ended after CAL_SECONDS of recording */
    if (v == CAL_DARKISH)
    {
        NotifyBox(5000, "UHD32 calibration: %d pct of\nwhite (80 wanted). Recording\n%d s...", bright * 100 / sat, CAL_SECONDS);
    }
    else
    {
        NotifyBox(5000, "UHD32 calibration: %d pct of\nwhite. Recording %d s...", bright * 100 / sat, CAL_SECONDS);
    }
    out_flush();
    btn_mode = 1;
    btn_stop = 0;
    btn_presses = 1;
    btn_t0 = get_ms_clock();
    btn_t1 = 0;
    btn_rec_ms = -1;
    stop_request = 0;
    running = 1;
    clip = 1;
    if (cal_in_run)
    {
        btn_auto_ms = CAL_SECONDS * 1000;
        final_clip_task();              /* version 28.3 (E127): in the run's own task, ended by the journal task */
        btn_auto_ms = 0;
    }
    else
    {
        task_create("uhd32_btn", 0x1e, 0x4000, uhd32_task, 0);
    }
    for (int ms = 0; running && btn_rec_ms < 0 && ms < 60000; ms += 50)
    {
        msleep(50);
    }
    for (int ms = 0; running && !btn_stop && btn_rec_ms >= 0 && ms < CAL_SECONDS * 1000; ms += 50)
    {
        msleep(50);
    }
    if (running && !btn_stop)
    {
        btn_t1 = get_ms_clock();
        btn_stop = 1;                   /* as REC pressed again: the watch ends the clip */
        ev_add(21, 2, btn_rec_ms);
    }
    for (int ms = 0; running && ms < 120000; ms += 100)
    {
        msleep(100);
    }

restore:
    if (cal_in_run)
    {
        /* version 28: the final test run keeps the calibration's exposure for its next clips and puts it back itself */
        cal_run_sh0 = sh0;
        cal_run_av0 = av0;
        cal_run_v = v;
        cal_run_clip = clip;
        goto end;
    }
    if (sh_set && lens_info.raw_shutter != sh0)
    {
        lens_set_rawshutter(sh0);
    }
    if (av_set && lens_info.raw_aperture != av0)
    {
        lens_set_rawaperture(av0);
    }
    if (iso_up && lens_info.raw_iso != iso0)
    {
        lens_set_rawiso(iso0);          /* version 28.6 */
    }
    back = lens_info.raw_shutter == sh0 && lens_info.raw_aperture == av0 && lens_info.raw_iso == iso0;
    expo_text(t, sizeof(t));
    LOG("version 27.1, calibration: %s; the user's exposure %s: %s (shutter code %d, was %d; aperture code %d, was %d)\n",
        clip ? "clip made" : "no clip", back ? "back" : "NOT BACK", t, lens_info.raw_shutter, sh0, lens_info.raw_aperture, av0);
    ev_add(21, 3, back);
    if (clip || !back)
    {
        if (clip)
        {
            msleep(5000);               /* the clip's own message first */
        }
        if (back)
        {
            NotifyBox(10000, "UHD32 calibration: clip done.\nExposure back:\n%s", t);
        }
        else
        {
            NotifyBox(30000, "UHD32 calibration: set back by\nhand: %s", t0);
        }
    }

end:
    if (asked)
    {
        raw_lv_release();
    }
    ev_log();
    out_flush();
    cal_running = 0;
}

static MENU_SELECT_FUNC(cal_select)
{
    if (running || rearm_running || cal_running || pic_busy || final_running)
    {
        NotifyBox(3000, "UHD32: busy, try again in a moment.");
        return;
    }
    if (locked)
    {
        NotifyBox(15000, "UHD32: locked until the camera has\nbeen switched off and on.");
        return;
    }
    cal_running = 1;
    gui_stop_menu();
    task_create("uhd32_cal", 0x1e, 0x4000, cal_task, 0);
}

/* ---- version 28: the final test run (E119) ---- */
/* one clip of the run, as one started with the REC key (uhd32_rec_key), the REC key "pressed again" after `secs` s of
   recording. 1: whole (btn_summary) */
static int final_clip(int secs)
{
    if (running)
    {
        /* version 28.1: the task of the clip before is still there - no second one beside it; the run stops */
        final_busy = 1;
        LOG("version 28.1: a clip's task is still running: no new clip, the run stops\n");
        return 0;
    }
    btn_res_whole = -1;
    btn_res_frames = btn_res_target = btn_res_rate = 0;
    btn_res_refuse = -1;
    btn_res_temp = -1;
    btn_mode = 1;
    btn_stop = 0;
    btn_presses = 1;
    btn_t0 = get_ms_clock();
    btn_t1 = 0;
    btn_rec_ms = -1;
    stop_request = 0;
    running = 1;
    {
        /* version 28.3 (E127): the clip in the run's own task, ended by the journal task after `secs` of recording (28.2: a task
           of its own, the recorder's SD writer was not made). T7: Canon's focus numbers while it records (fd_rec_n) */
        uint32_t fd0 = fd_rec_n;
        btn_auto_ms = secs * 1000;
        final_clip_task();
        btn_auto_ms = 0;
        if (btn_rec_ms >= 0)
        {
            fd_clip_n += (int) (fd_rec_n - fd0);
            fd_clip_ms += (btn_t1 ? btn_t1 : get_ms_clock()) - btn_t0 - btn_rec_ms;
        }
    }
    if (running)
    {
        final_busy = 1;                 /* version 28.1 */
        LOG("version 28.3: the clip did not end: the run stops\n");
    }
    if (btn_res_whole < 0)
    {
        btn_res_refuse = clips[0].refuse;       /* not recorded: why (uhd32_task's refusal) */
    }
    return btn_res_whole == 1;
}

/* the run goes on only with the camera as it should be */
static int final_stop(void)
{
    /* version 28.2 (E125: the user opened the menu during T0; the tests after it were refused, the run stopped): an open menu
       (Magic Lantern pauses LiveView under it) or LiveView off for a moment holds the run up to FINAL_HOLD_MS, the status box
       saying so, instead of ending it */
    int t0 = get_ms_clock();
    if (final_gaveup)
    {
        return 1;
    }
    while (!locked && !final_busy && !ml_shutdown_requested && (gui_menu_shown() || !lv || !is_movie_mode())
           && get_ms_clock() - t0 < FINAL_HOLD_MS)
    {
        st_hold = 1;
        msleep(200);
    }
    st_hold = 0;
    if (gui_menu_shown() || !lv || !is_movie_mode())
    {
        final_gaveup = 1;               /* held FINAL_HOLD_MS in vain */
    }
    return final_gaveup || locked || final_busy || ml_shutdown_requested || !lv || !is_movie_mode();
}

static const char * final_res(int on, int r)
{
    return !on ? "off" : r < 0 ? "not run" : r ? "ok" : "NOT ok";
}

/* version 28.1: the same for the screen */
static const char * final_mark(int on, int r)
{
    return !on ? "-" : r < 0 ? "?" : r ? "ok" : "NO";
}

/* ---- version 28.1: what the three new tests need of the camera (in the PC model: stand-ins) ---- */
/* T6: the busy loop and the microsecond counter */
static void clk_spin(int n)
{
    for (volatile int i = 0; i < n; i++)
    {
    }
}

static uint32_t clk_us(void)
{
    return MEM(US_TIMER_REG) & US_MASK;
}

/* T5 and T6 run only with LiveView x5, the normal clock and the recorder idle (T5: and the preset's raw frame) */
static int t5_ready(void)
{
    struct mlv_lite_status st;
    return lv && lv_dispsize == 5 && regs_normal() && !gate_changed && !gp_changed && !RECORDING && rec_status(&st) && st.state == 0
        && frame_mem();
}

static int t6_ready(void)
{
    return lv && lv_dispsize == 5 && regs_normal() && !gate_changed && !gp_changed && !RECORDING;
}

struct t5r { int bad, n, luma, dev; };

/* T5: the luma of Canon's live picture (YUV 4:2:2, Y on the odd bytes): mean and mean deviation over three lines; -1: none */
static void t5_luma(int * mean, int * dev)
{
    uint32_t * s = 0, * d = 0;
    struct vram_info * v = get_yuv422_vram();
    const volatile uint8_t * p;
    int sum = 0, n = 0, ad = 0, mm, pitch, w, h;
    display_filter_get_buffers(&s, &d);
    p = (const volatile uint8_t *) (s ? (void *) s : v ? (void *) v->vram : 0);
    *mean = *dev = -1;
    if (!p || !v || v->width < 64 || v->height < 64)
    {
        return;
    }
    pitch = v->pitch;
    w = v->width;
    h = v->height;
    for (int y = h / 4; y < h; y += h / 4)
    {
        for (int x = 0; x < w; x += 4)
        {
            sum += p[y * pitch + 2 * x + 1];
            n++;
        }
    }
    mm = n ? sum / n : 0;
    for (int y = h / 4; y < h; y += h / 4)
    {
        for (int x = 0; x < w; x += 4)
        {
            int dd = (int) p[y * pitch + 2 * x + 1] - mm;
            ad += dd < 0 ? -dd : dd;
        }
    }
    *mean = mm;
    *dev = n ? ad / n : 0;
}

/* T5: the raw frame's dark columns for 1.5 s and the luma of Canon's picture */
static void t5_scan(const char * when, struct t5r * r)
{
    msleep(500);
    scan_series(when, 1500);
    r->bad = scan_bad_all;
    r->n = scan_n;
    t5_luma(&r->luma, &r->dev);
    LOG("%s: %d of %d readings with a band out of place; Canon's picture: luma %d, deviation %d\n", when, r->bad, r->n, r->luma, r->dev);
    out_flush();
}

/* T5: the fast clock (/12) with the clips' own switch (clock_on); R_OK when it is on (restore_all puts it back) */
static int t5_fast_on(void)
{
    static struct clip t5c;
    memset(&t5c, 0, sizeof(t5c));
    t5c.word = div_word[0];
    return clock_on(&t5c);
}

/* T5: the preview values as before; Canon's own come back only with a new LiveView; the raw frame back if it went. 1: LiveView
   set up anew */
static int t5_lv_back(int m0)
{
    int back = 0;
    crop_rec_uhd32_preview = m0;
    if (!m0)
    {
        back = lv_refresh() && frames_coming(8000);
    }
    if (!frame_mem())
    {
        raw_back("version 28.1, T5 end");
    }
    log_preview("version 28.1, T5 after");
    return back;
}

/* version 28.3 (E127): what the journal task (ev_task, every 500 ms) does for a run - it ends a run's clip after btn_auto_ms
   of recording (the clip runs in the run's own task: as REC pressed again, the watch ends it) and draws the status box. No task
   of its own: in 28.2 the run's task, a status task and a clip task took the camera's last tasks and the recorder's SD writer
   was not made (every clip wrote to CF only and ended after 2-4 s) */
static int st_last = 0;
static void run_tick(void)
{
    if (btn_auto_ms > 0 && running && btn_mode && !btn_stop && btn_rec_ms >= 0
        && get_ms_clock() - btn_t0 - btn_rec_ms >= btn_auto_ms)
    {
        btn_t1 = get_ms_clock();
        btn_stop = 1;
    }
    if (st_on && !st_quiet && !gui_menu_shown() && get_ms_clock() - st_last >= 1000)
    {
        char buf[100];
        st_last = get_ms_clock();
        st_box(buf, sizeof(buf));
        NotifyBox(1500, "%s", buf);
    }
}

static void st_start(void)
{
    st_last = 0;
    st_on = 1;
}

static void st_stop(void)
{
    st_on = 0;
    msleep(600);                        /* the journal task has drawn its last box */
}

/* version 28.3: a clip of a run, in the run's own task (uhd32_task returns when the clip has ended and all is back) */
static void final_clip_task(void)
{
    uhd32_task(0);
}

/* T7 runs with LiveView x5, the preset's raw frame and the recorder idle (the clock as it is) */
static int t7_ready(void)
{
    struct mlv_lite_status st;
    return lv && lv_dispsize == 5 && !RECORDING && rec_status(&st) && st.state == 0 && frame_mem();
}

/* T7: Canon's focus number (v2 + v3, as Magic Lantern's focus.c reads it on the 5D3) and how many have come */
static int t7_canon(uint32_t * n)
{
    uint32_t a = fd_v[2], b = fd_v[3];
    *n = fd_n;
    return (int) ((a + b) & 0x7FFFFFFF);
}
/* version 28.4 (H84): the raw capture channel's address (one register read, as the recorder's EDMAC spy does,
   mlv_lite.c edmac_spy_poll) and whether the clock the channels' registers need is on (the spy reads them only then) */
static uint32_t t6l_ptr(void)
{
    return edmac_get_pointer(raw_write_chan) & 0x1FFFFFFF;
}

static int t6l_lclk(void)
{
    return (MEM(0xC0400008) & 0x2) != 0;
}

/* version 28.5 (E130): one reading every T6L_TICK_US, from the timer (interrupt context; only register reads) */
static void t6l_tick(int last_expiry, void * unused)
{
    if (t6s.done)
    {
        return;
    }
    SetHPTimerNextTick(last_expiry, T6L_TICK_US, t6l_tick, t6l_tick, 0);
    if (t6l_lclk())
    {
        t6l_sample(t6l_ptr(), clk_us());
    }
}

/* the readings of one measurement: the timer started, this task waits until they are done (1 s at most) */
static void t6l_collect(void)
{
    SetHPTimerAfterNow(T6L_TICK_US, t6l_tick, t6l_tick, 0);
    for (int ms = 0; ms < 1000 && !t6s.done; ms += 10)
    {
        msleep(10);
    }
    t6s.done = 1;
    msleep(10);                         /* the timer's last call has returned */
}

/* ---- end of version 28.1's camera parts */

/* ---- version 28.1: the three new tests (the PC model runs this code) ---- */

/* ---- T0: files over 4 GB ----
   Canon's own movie writer never makes a file over 4 GB: the largest file size it takes is 32 bit (ROM FF0EA7A4,
   FF0EA7D8-FF0EA7E4), so whether its file system writes one on exFAT was never shown on this camera. Per card: a file of
   BIG_CHUNKS x BIG_CHUNK bytes (4.5 GB) out of a frame memory the idle recorder does not use, every chunk with its number at
   its start; every write call has to take all its bytes; afterwards the file's first chunk must hold its own number still (a
   position that wrapped at 4 GB would have written over it), the first chunk past 4 GiB and the last one theirs; then the
   file is removed. A card that passes records its clip files without the change at 4 GB (lossless_test.h chunk_big). */
#define BIG_CHUNK       (7u << 20)      /* 7 MiB; a frame memory is 7,499,776 bytes */
#define BIG_CHUNKS      615             /* 4305 MiB = 4.51 GB: 209 MiB past 4 GiB */
#define BIG_MAGIC       0x55483332u
#define BIG_FREE_MB     4700            /* the card needs this much free room */

/* a frame memory of the idle recorder that is free (not the first: the recorder compresses test frames into it); uncached */
static uint8_t * big_buffer(void)
{
    int best = -1;
    memset(&rec_map, 0, sizeof(rec_map));
    rec_map.size = sizeof(rec_map);
    if (!mlv_lite_test_map(&rec_map))
    {
        return 0;
    }
    for (int i = 1; i < rec_map.n_slots && i < MLV_LITE_MAP_SLOTS; i++)
    {
        if (rec_map.slot_status[i] == 0 && rec_map.slot_bytes[i] >= BIG_CHUNK + 4096
            && (best < 0 || rec_map.slot_bytes[i] > rec_map.slot_bytes[best]))
        {
            best = i;
        }
    }
    return best < 0 ? 0 : (uint8_t *) UNCACHEABLE(rec_map.slot_at[best]);
}

/* the number written at the start of chunk k of the open file: >= 0; -1 none there, -2 the seek failed, -3 the read */
static int big_head(FILE * f, int k, uint8_t * b)
{
    volatile uint32_t * w = (volatile uint32_t *) b;
    int64_t at = (int64_t) k * BIG_CHUNK;
    if (FIO_SeekSkipFile(f, at, SEEK_SET) != at)
    {
        return -2;
    }
    w[0] = w[1] = w[2] = 0;
    if (FIO_ReadFile(f, b, 512) != 512)
    {
        return -3;
    }
    return w[0] == BIG_MAGIC && w[2] == ~w[1] ? (int) w[1] : -1;
}

/* T0 on one card (0 CF, 1 SD): 1 passed, 0 failed, -1 not run (no room, no memory, the camera not as it should be) */
static int big_card(int card)
{
    const char * path = card ? "B:/UHD32BIG.DAT" : "A:/UHD32BIG.DAT";
    const char * name = card ? "SD" : "CF";
    uint8_t * buf = big_buffer();
    volatile uint32_t * w = (volatile uint32_t *) buf;
    int free_mb = card_free_mb(card ? CARD_B : CARD_A), k, r = 0, t0, ms, h0 = -9, h4 = -9, hn = -9, ok, stopped = 0;
    int latch = -1, rm;                 /* version 28.2: the SD driver's latch after a failed write; the removal */
    int k4 = (int) ((0x100000000ull + BIG_CHUNK - 1) / BIG_CHUNK);
    FILE * f;
    if (!buf || free_mb < BIG_FREE_MB || !lv || ml_shutdown_requested)
    {
        LOG("version 28.1, T0 %s: not run (%s; free %d MB)\n", name, !buf ? "no free frame memory of the recorder"
            : free_mb < BIG_FREE_MB ? "too little room" : "not in LiveView", free_mb);
        return -1;
    }
    f = FIO_CreateFile(path);
    if (!f)
    {
        LOG("version 28.1, T0 %s: %s not made\n", name, path);
        return -1;
    }
    t0 = get_ms_clock();
    for (k = 0; k < BIG_CHUNKS; k++)
    {
        w[0] = BIG_MAGIC;
        w[1] = (uint32_t) k;
        w[2] = ~(uint32_t) k;
        w[3] = (uint32_t) card;
        r = FIO_WriteFile(f, buf, BIG_CHUNK);
        if (r != (int) BIG_CHUNK)
        {
            break;
        }
        if (k % 8 == 7)
        {
            char what[48];
            snprintf(what, sizeof(what), "T0: %s card, %d of %d MB written", name, (k + 1) * 7, BIG_CHUNKS * 7);
            st_progress(what);
        }
        if (final_stop())               /* version 28.2: an open menu holds the writes (E125: the SD write broke off with it) */
        {
            stopped = 1;
            k++;
            break;
        }
    }
    ms = get_ms_clock() - t0;
    FIO_CloseFile(f);
    if (card && k < BIG_CHUNKS && !stopped)
    {
        latch = sd_unlatch();           /* version 28.2 (E125): was the SD driver's latch up after the failed write? */
    }
    f = FIO_OpenFile(path, O_RDONLY | O_SYNC);
    if (f)
    {
        h0 = big_head(f, 0, buf + BIG_CHUNK);
        if (k == BIG_CHUNKS)
        {
            h4 = big_head(f, k4, buf + BIG_CHUNK);
            hn = big_head(f, BIG_CHUNKS - 1, buf + BIG_CHUNK);
        }
        FIO_CloseFile(f);
    }
    rm = FIO_RemoveFile(path);
    if (rm != 0)
    {
        if (card)
        {
            sd_unlatch();
        }
        rm = FIO_RemoveFile(path);      /* version 28.2 (E125): once more, the latch cleared */
    }
    ok = !stopped && k == BIG_CHUNKS && h0 == 0 && h4 == k4 && hn == BIG_CHUNKS - 1;
    LOG("version 28.1, T0 %s: %d of %d chunks of 7 MiB written in %d ms (%d MB/s)", name, k, BIG_CHUNKS, ms,
        ms > 0 ? (int) ((long long) k * BIG_CHUNK / 1000 / ms) : 0);
    if (k < BIG_CHUNKS && !stopped)
    {
        LOG("; chunk %d: the write call took %d of %d bytes, SD latch %d", k, r, (int) BIG_CHUNK, latch);
    }
    LOG("\n");
    LOG("version 28.1, T0 %s: read back: chunk 0 -> %d, chunk %d (past 4 GiB) -> %d, chunk %d -> %d (-1 none, -2 seek, -3 read, -9 "
        "not read): %s\n", name, h0, k4, h4, BIG_CHUNKS - 1, hn, ok ? "FILES OVER 4 GB OK" : stopped ? "stopped" : "NOT OK");
    if (rm != 0)
    {
        LOG("version 28.2, T0 %s: %s could not be removed (%d)\n", name, path, rm);
    }
    out_flush();
    return ok ? 1 : stopped ? -1 : 0;
}

/* ---- T5: Canon's live picture with crop_rec's preview values in mode 2 ----
   With the values of mode 1 Canon's preview path shows its picture, but the capture channel of the raw frame stops at
   lines 595.6 and 1624.2 (E25) and the rows 0 to 1624 lie displaced (E15) - WHY (E122): the path (Canon's "SSLT") cannot keep
   up with 4000 pixels a line and holds back the common source. Mode 2 tells it all 2220 lines and the cut-out in the middle;
   nobody has tried it. With the recorder idle: the dark columns of the raw frame (scan_series, rows 200 / 1104 / 2000) and the
   luma of Canon's live picture, with mode 1 (the control: displaced rows expected), mode 2, and mode 2 with the fast clock
   (clock_on, the clips' own switch; restore_all); then the state from before, LiveView set up anew when Canon's own values
   have to come back. */

/* crop_rec's preview values in this mode; 1 when its polling has written them (the size register says so within 2 s) */
static int t5_mode(int mode)
{
    uint32_t want = mode == 2 ? 0x08AB : 0x0563;        /* lines - 1 */
    crop_rec_uhd32_preview = mode;
    for (int i = 0; i < 40; i++)
    {
        if ((shamem_read(PREV_SIZE_REG) >> 16) == want)
        {
            return 1;
        }
        msleep(50);
    }
    return 0;
}

/* 1: mode 2 keeps the raw frame whole at /12; 0: it does not; -1: not found out */
static int t5_run(struct t5r * r)
{
    int m0 = crop_rec_uhd32_preview, res = -1, e = -1, back;
    for (int i = 0; i < 3; i++)
    {
        r[i].bad = r[i].n = 0;
        r[i].luma = r[i].dev = -1;
    }
    if (!t5_ready())
    {
        LOG("version 28.1, T5: not run (LiveView x5 with the normal clock, the recorder idle and the raw frame needed)\n");
        return -1;
    }
    log_preview("version 28.1, T5 before");
    frames_free = 1;                    /* clock_on and frames_coming count frames outside a clip */
    if (!t5_mode(1))
    {
        LOG("version 28.1, T5: crop_rec did not write the values of mode 1\n");
        goto back;
    }
    t5_scan("version 28.1, T5 fix 1 (control)", &r[0]);
    if (!t5_mode(2))
    {
        LOG("version 28.1, T5: crop_rec did not write the values of mode 2\n");
        goto back;
    }
    t5_scan("version 28.1, T5 fix 2", &r[1]);
    e = t5_fast_on();
    if (e == R_OK)
    {
        t5_scan("version 28.1, T5 fix 2 at /12", &r[2]);
        restore_all();
        msleep(SETTLE_MS + 300);
        res = r[2].n > 0 ? r[2].bad == 0 : -1;
    }
    else
    {
        LOG("version 28.1, T5: the fast clock did not switch (%d)\n", e);
    }
back:
    back = t5_lv_back(m0);
    frames_free = 0;
    LOG("version 28.1, T5: preview values as before (%d)%s\n", m0, m0 ? "" : back ? ", LiveView set up anew" : ", LiveView NOT set up anew");
    out_flush();
    return res;
}

/* ---- T6: the clock registers nobody writes ----
   E122: Canon's engine power manager (Pwrcnt.c, FF2942C0) switches the engines' clocks on and off only; a divider of the
   encoder's clock, if there is one, can only be among the registers of the clock block whose addresses no code of ROM0 or
   ROM1 has (docs/firmware-re/2026-12-08-analiza/05). One at a time, the recorder idle and the normal clock: the value + 1 for
   a few seconds, the recorder's next test compression timed (encoder "start to complete"), the processor (a fixed loop
   against the microsecond counter), the microsecond counter against DryOS's milliseconds, the frame period; then the value
   back. Nothing sleeps while a register is changed (DryOS's tick might be what it changes): busy loops with a limit in turns.
   Left out: 0x45C (beside the SD clock registers sd_uhs writes), 0x488 and 0x498 (beside the sensor link's LVDS calibration).
   The user, 2026-12-08: "you can build the test of the unknown registers" (SAFETY.md §1: clock registers without asking). */
#define CLK_N           8
static const struct { uint32_t reg, expect, test; } clk_list[CLK_N] =
{
    { 0xC04000A8, 0x00000003, 0x00000004 },
    { 0xC0400070, 0x00000002, 0x00000003 },
    { 0xC0400054, 0x00000001, 0x00000002 },
    { 0xC0400400, 0x00000004, 0x00000005 },
    { 0xC0400408, 0x00000003, 0x00000004 },
    { 0xC04000A4, 0x00000707, 0x00000708 },
    { 0xC04000E4, 0x060E0C17, 0x060E0C18 },
    { 0xC04000E0, 0x060E0C17, 0x060E0C18 },
};
struct clkm { int enc_us, cpu_us, us, ms, frames, frame_us; };
static uint32_t clk_turns_ms = 1;       /* calls of clk_spin(64) in a millisecond, with the normal clock */

/* the processor: 2000 calls of clk_spin(64), us (the least of three) */
static int clk_cpu(void)
{
    int best = 0x7FFFFFFF;
    for (int j = 0; j < 3; j++)
    {
        uint32_t t0 = clk_us();
        int d;
        for (int i = 0; i < 2000; i++)
        {
            clk_spin(64);
        }
        d = (int) usd(clk_us(), t0);
        if (d < best)
        {
            best = d;
        }
    }
    return best;
}

static void clk_measure(struct clkm * m)
{
    struct lossless_test * lt = lossless_test5_get();
    uint32_t t0, i;
    int ms0;
    m->cpu_us = clk_cpu();
    t0 = clk_us();
    ms0 = get_ms_clock();
    for (i = 0; i < 300 * clk_turns_ms; i++)
    {
        clk_spin(64);
    }
    m->us = (int) usd(clk_us(), t0);
    m->ms = get_ms_clock() - ms0;
    vs_n = 0;
    vs_meas = 1;
    for (i = 0; i < 1500 * clk_turns_ms && vs_n < 12; i++)
    {
        clk_spin(64);
    }
    vs_meas = 0;
    m->frames = (int) vs_n;
    m->frame_us = vs_n >= 2 ? (int) (usd(vs_t1, vs_t0) / (vs_n - 1)) : -1;
    m->enc_us = -1;
    if (lt)
    {
        enc_probe_arm(1);
        for (i = 0; i < 4500 * clk_turns_ms && lt->count < 1; i++)
        {
            clk_spin(64);
        }
        if (lt->count >= 1)
        {
            m->enc_us = (int) usd(lt->f[0].t_cbr, lt->f[0].t_start);
        }
        enc_probe_stop();
    }
}

static int clk_permille(int v, int base)
{
    return base > 0 && v > 0 ? (int) ((v - base) * 1000LL / base) : 0;
}

/* version 28.4 (H84), 28.5 (E130): the raw capture's line time. t6l_sample takes one reading (the channel's address a, the
   microsecond counter c), from the timer every T6L_TICK_US: in each of up to T6L_FRAMES frames the times at which the channel
   passes the lines T6L_FIRST, T6L_FIRST + T6L_STEP ... (interpolated between the two readings around each point). A new frame:
   the address goes back, or forward by more than a line in 10 us (the channel set up anew, maybe at another buffer). A point
   passed while no reading came for more than T6L_GAP_US is not timed (a hole); a wait over T6L_LOST_US loses the frame. */
static void t6l_begin(void)
{
    memset(&t6acc, 0, sizeof(t6acc));
    t6s.f = 0;
    t6s.k = -1;
    t6s.now = t6s.tp = 0;
    t6s.first = 1;
    t6s.done = 0;
}

static void t6l_sample(uint32_t a, uint32_t c)
{
    uint32_t d, ap = t6s.ap;
    int f = t6s.f, k = t6s.k;
    if (t6s.done)
    {
        return;
    }
    if (t6s.first)
    {
        t6s.first = 0;
        t6s.ap = a;
        t6s.last = c;
        return;
    }
    d = usd(c, t6s.last);
    t6s.last = c;
    t6s.now += d;
    if ((int) d > t6acc.gap_max)
    {
        t6acc.gap_max = (int) d;
    }
    if (d > T6L_LOST_US)
    {
        if (k >= 0)
        {
            t6acc.lost++;
        }
        k = -1;                         /* this frame is not used: the next one */
    }
    else if (a < ap || a - ap > (uint32_t) T6L_PITCH * (d / 10 + 8))
    {
        t6acc.resets++;                 /* the channel set up anew: a frame begins at a */
        t6s.a0 = a;
        k = 0;
    }
    else if (k >= 0 && a != ap)
    {
        uint32_t a0 = t6s.a0, now = t6s.now, tp = t6s.tp;
        while (k < T6L_POINTS && a >= a0 + (uint32_t) (T6L_FIRST + k * T6L_STEP) * T6L_PITCH)
        {
            uint32_t thr = a0 + (uint32_t) (T6L_FIRST + k * T6L_STEP) * T6L_PITCH;
            if (d > T6L_GAP_US)
            {
                t6t[f][k] = -1;         /* passed while no reading came: not timed */
                t6acc.holes++;
            }
            else
            {
                /* ap < thr <= a; a - ap <= 7000 x 208 B and now - tp <= 2000 us: the product fits in 32 bits */
                t6t[f][k] = (int) (tp + (thr - ap) * (now - tp) / (a - ap));
            }
            k++;
        }
        if (k == T6L_POINTS)
        {
            f++;
            k = -1;
        }
    }
    t6s.ap = a;
    t6s.tp = t6s.now;
    t6s.f = f;
    t6s.k = k;
    if (f >= T6L_FRAMES || t6s.now >= T6L_MAX_US)
    {
        t6s.done = 1;
    }
}

/* Line time = the mean of the stretches of T6L_STEP lines with both ends timed that lie within 5 pct of their median (a stand
   of the channel, E25, is one long stretch, left out; neighbouring stretches share their ends, so the mean is about as exact
   as the span); also the median, the mean over the whole span (frames with both ends timed) and the first frame's stretches
   (-1: a hole). */
static void t6l_result(struct t6l * r)
{
    static int seg[T6L_FRAMES * (T6L_POINTS - 1)];
    int f = t6s.f, n = 0, span = 0, spans = 0;
    r->lost = t6acc.lost;
    r->holes = t6acc.holes;
    r->resets = t6acc.resets;
    r->gap_max = t6acc.gap_max;
    r->frames = f;
    for (int i = 0; i < f; i++)
    {
        if (t6t[i][0] >= 0 && t6t[i][T6L_POINTS - 1] >= 0)
        {
            span += t6t[i][T6L_POINTS - 1] - t6t[i][0];
            spans++;
        }
        for (int j = 0; j < T6L_POINTS - 1; j++)
        {
            int v, q;
            if (t6t[i][j] < 0 || t6t[i][j + 1] < 0)
            {
                continue;
            }
            v = (t6t[i][j + 1] - t6t[i][j]) * 1000 / T6L_STEP;
            q = n++;
            while (q > 0 && seg[q - 1] > v)
            {
                seg[q] = seg[q - 1];
                q--;
            }
            seg[q] = v;
        }
    }
    r->segs = n;
    if (n > 0)
    {
        int med = seg[n / 2], sum = 0, c = 0;
        for (int i = 0; i < n; i++)
        {
            if ((seg[i] - med) * 20 <= med && (med - seg[i]) * 20 <= med)
            {
                sum += seg[i];
                c++;
            }
        }
        r->median_ns = med;
        r->inliers = c;
        r->line_ns = c ? sum / c : med;
    }
    if (spans > 0)
    {
        r->span_ns = span * 1000 / (spans * (T6L_POINTS - 1) * T6L_STEP);
    }
    for (int j = 0; j < T6L_POINTS - 1; j++)
    {
        r->seg_ns[j] = f > 0 && t6t[0][j] >= 0 && t6t[0][j + 1] >= 0 ? (t6t[0][j + 1] - t6t[0][j]) * 1000 / T6L_STEP : -1;
    }
}

static void t6_lines(struct t6l * r)
{
    memset(r, 0, sizeof(*r));
    r->line_ns = r->median_ns = r->span_ns = -1;
    if (!t6l_lclk())
    {
        return;
    }
    t6l_begin();
    t6l_collect();
    t6l_result(r);
}

static void t6_lines_log(const char * when, struct t6l * r)
{
    LOG("version 28.5, T6 line time %s: %d ns a line (%d of %d stretches near their median %d); span %d ns, %d frames\n",
        when, r->line_ns, r->inliers, r->segs, r->median_ns, r->span_ns, r->frames);
    LOG("   frames not used %d, points not timed %d, set-ups %d, longest wait between readings %d us (timer every %d us)\n", r->lost,
        r->holes, r->resets, r->gap_max, T6L_TICK_US);
    if (r->frames > 0)
    {
        LOG("   first frame, ns a line from line %d by %d: %d %d %d %d %d %d %d %d %d %d\n", T6L_FIRST, T6L_STEP, r->seg_ns[0],
            r->seg_ns[1], r->seg_ns[2], r->seg_ns[3], r->seg_ns[4], r->seg_ns[5], r->seg_ns[6], r->seg_ns[7], r->seg_ns[8],
            r->seg_ns[9]);
    }
}

/* version 28.4 (H84): T6 writes only T6L_REG (4 -> 5 for a few s, then 4), with the encoder's and the frame's time as before
   and now the raw capture's line time as found, changed and back. Returns 1: the encoder's time changed; 0: it did not; -1: not
   run; -2: stopped (the camera not back as it was). t6l_res: 1 the line takes longer too (the divider is the sensor's clock),
   2 only the frame (a frame timer's clock), 0 neither clear, -1 not measured. */
static int t6_run(char * found, int size)
{
    struct clkm b0, b1, a, z;
    struct t6l l0, l1, l2;
    int res = 0, pos = 0, c, lines_ok;
    found[0] = 0;
    t6l_res = -1;
    t6l_ns[0] = t6l_ns[1] = t6l_ns[2] = -1;
    t6l_frame[0] = t6l_frame[1] = -1;
    if (!t6_ready())
    {
        LOG("version 28.1, T6: not run (LiveView x5 with the normal clock and the recorder idle needed)\n");
        return -1;
    }
    c = clk_cpu();
    clk_turns_ms = c > 0 ? (uint32_t) (2000 * 1000 / c) : 1;
    if (clk_turns_ms < 1)
    {
        clk_turns_ms = 1;
    }
    clk_measure(&b0);
    clk_measure(&b1);
    LOG("version 28.1, T6 as found: encoder %d / %d us, processor %d / %d us, %d us in %d ms, frame %d us (%d frames)\n",
        b0.enc_us, b1.enc_us, b0.cpu_us, b1.cpu_us, b1.us, b1.ms, b1.frame_us, b1.frames);
    if (b0.enc_us <= 0 || b1.enc_us <= 0)
    {
        LOG("version 28.1, T6: not run (no test compression of the recorder in 4.5 s)\n");
        return -1;
    }
    lines_ok = raw_info.width == 4000 && raw_info.height == T6L_LINES;
    if (!lines_ok)
    {
        LOG("version 28.4, T6: line time not measured (raw frame %dx%d, not the preset's)\n", raw_info.width, raw_info.height);
    }
    else
    {
        t6_lines(&l0);
        t6_lines_log("as found", &l0);
    }
    for (int k = 0; k < CLK_N && !ml_shutdown_requested && lv; k++)
    {
        uint32_t reg = clk_list[k].reg, v, back;
        int de, dc, df;
        if (reg != T6L_REG)
        {
            continue;                   /* version 28.4: E127, the other seven change nothing */
        }
        v = MEM(reg);
        if (v != clk_list[k].expect)
        {
            LOG("version 28.1, T6 %d: 0x%x reads %x, not %x: left alone\n", k + 1, reg, v, clk_list[k].expect);
            continue;
        }
        LOG("version 28.1, T6 %d of %d: 0x%x = %x -> %x for a few s (should the camera freeze now: this register)\n", k + 1, CLK_N,
            reg, v, clk_list[k].test);
        out_flush();
        msleep(300);
        MEM(reg) = clk_list[k].test;
        clk_measure(&a);
        if (lines_ok)
        {
            t6_lines(&l1);
        }
        MEM(reg) = v;
        back = MEM(reg);
        msleep(300);
        clk_measure(&z);
        if (lines_ok)
        {
            t6_lines(&l2);
        }
        de = clk_permille(a.enc_us, b1.enc_us);
        dc = clk_permille(a.cpu_us, b1.cpu_us);
        df = clk_permille(a.frame_us, b1.frame_us);
        LOG("version 28.1, T6 %d: changed: encoder %d us (%d per mille), processor %d us (%d), %d us in %d ms, frame %d us (%d, %d frames)\n",
            k + 1, a.enc_us, de, a.cpu_us, dc, a.us, a.ms, a.frame_us, df, a.frames);
        LOG("version 28.1, T6 %d: back (%x): encoder %d us, processor %d us, frame %d us (%d frames)\n", k + 1, back, z.enc_us, z.cpu_us,
            z.frame_us, z.frames);
        if (lines_ok)
        {
            t6_lines_log("at 5", &l1);
            t6_lines_log("back at 4", &l2);
            t6l_ns[0] = l0.line_ns;
            t6l_ns[1] = l1.line_ns;
            t6l_ns[2] = l2.line_ns;
            t6l_frame[0] = b1.frame_us;
            t6l_frame[1] = a.frame_us;
            if (l0.line_ns > 0 && l1.line_ns > 0 && l2.line_ns > 0 && df > 100)
            {
                int dl = clk_permille(l1.line_ns, l0.line_ns), dz = clk_permille(l2.line_ns, l0.line_ns);
                t6l_res = (dz > 20 || dz < -20) ? 0 : dl * 2 > df ? 1 : (dl < 30 && dl > -30) ? 2 : 0;
            }
            else if (l0.line_ns > 0 && l1.line_ns > 0)
            {
                t6l_res = 0;
            }
        }
        if (a.enc_us > 0 && (de > 15 || de < -15) && pos < size - 24)
        {
            pos += snprintf(found + pos, size - pos, "%s%x %s%d", pos ? ", " : "", reg & 0xFFF, de >= 0 ? "+" : "-", de >= 0 ? de : -de);
            res = 1;
        }
        else if (a.enc_us <= 0 && pos < size - 24)
        {
            pos += snprintf(found + pos, size - pos, "%s%x no compression", pos ? ", " : "", reg & 0xFFF);
            res = 1;
        }
        out_flush();
        if (back != v || z.enc_us <= 0 || z.frames < 6)
        {
            LOG("version 28.1, T6: STOPPED after 0x%x: not back as it was (reads %x, encoder %d us, %d frames) - switch the camera off and on\n",
                reg, back, z.enc_us, z.frames);
            res = -2;
            break;
        }
    }
    if (MEM(T6L_REG) != 4)
    {
        LOG("version 28.4, T6: 0x%x reads %x at the end, 4 before\n", T6L_REG, MEM(T6L_REG));
    }
    out_flush();
    return res;
}
/* ---- version 28.2: the status of a run (st_box: the text the status task shows) ---- */
static void st_begin(const char * title, int steps)
{
    snprintf(st_title, sizeof(st_title), "%s", title);
    st_steps = steps;
    st_step = 0;
    st_what[0] = 0;
    st_t_end = 0;
    st_hold = st_quiet = 0;
    st_start();
}

/* step n of the run: what it does (at most 44 characters), about how many seconds it takes */
static void st_set(int step, int secs, const char * what)
{
    st_step = step;
    snprintf(st_what, sizeof(st_what), "%s", what);
    st_t_end = secs > 0 ? get_ms_clock() + secs * 1000 : 0;
    LOG("version 28.2, %s, step %d of %d: %s\n", st_title, step, st_steps, what);
}

/* what the step does now (T0's progress), the same step and time */
static void st_progress(const char * what)
{
    snprintf(st_what, sizeof(st_what), "%s", what);
}

static int st_box(char * buf, int size)
{
    char what[45];
    int left = st_t_end ? (st_t_end - get_ms_clock()) / 1000 : -1;
    snprintf(what, sizeof(what), "%s", st_what);
    if (st_hold)
    {
        snprintf(buf, size, "%s %d/%d\nMenu open or LiveView off:\nthe test waits for it.", st_title, st_step, st_steps);
    }
    else if (left >= 0)
    {
        snprintf(buf, size, "%s %d/%d\n%s\nHands off. About %d:%02d left.", st_title, st_step, st_steps, what, left / 60, left % 60);
    }
    else
    {
        snprintf(buf, size, "%s %d/%d\n%s\nHands off.%s", st_title, st_step, st_steps, what, st_t_end ? " Nearly done." : "");
    }
    return (int) strlen(buf);
}

/* ---- T7 (version 28.2: read only, nothing asked of the user): Canon's focus data in the 4K preset (H82) - how many of
   Canon's focus numbers (PROP_LV_FOCUS_DATA) come at rest in T7_MS, and how many came while the clips of this run recorded
   (final_clip). The focus ring and AF-ON of 28.1 are gone: the run needs nothing of the user (E125). ---- */
#define T7_MS           10000
struct t7r { int ms, ev, cmin, cmax, clip_n, clip_ms; };

/* 1: Canon's number comes at rest (one in 2 s at least); 0: it does not; -1: not found out */
static int t7_run(struct t7r * r)
{
    uint32_t n0, n;
    int t0, v, res;
    memset(r, 0, sizeof(*r));
    r->cmin = 0x7FFFFFFF;
    r->cmax = -1;
    if (!t7_ready())
    {
        LOG("version 28.2, T7: not run (LiveView x5 with the preset's raw frame and the recorder idle needed)\n");
        return -1;
    }
    t7_canon(&n0);
    n = n0;
    t0 = get_ms_clock();
    while (get_ms_clock() - t0 < T7_MS && !final_stop())
    {
        uint32_t m;
        v = t7_canon(&m);
        if (m != n)
        {
            n = m;
            r->cmin = v < r->cmin ? v : r->cmin;
            r->cmax = v > r->cmax ? v : r->cmax;
        }
        msleep(50);
    }
    t7_canon(&n);
    r->ev = (int) (n - n0);
    r->ms = get_ms_clock() - t0;
    r->clip_n = fd_clip_n;
    r->clip_ms = fd_clip_ms;
    if (r->cmax < 0)
    {
        r->cmin = r->cmax = 0;
    }
    res = r->ms < T7_MS / 2 ? -1 : r->ev * 2000 >= r->ms;
    LOG("version 28.2, T7: at rest %d Canon focus numbers in %d ms (values %d ... %d); while the clips recorded %d in %d ms\n",
        r->ev, r->ms, r->cmin, r->cmax, r->clip_n, r->clip_ms);
    return res;
}
/* ---- end of version 28.1's tests */

/* ---- version 28.2 (E125): the final test run as two runs that need nothing of the user while they go (the user, 2026-12-08:
   "the tests should switch themselves on ... I have to do the tests myself"; "split the tests into those with the calibration
   file and those with a scene"). GRADIENT (a monitor with the gradient, lens out of focus): T1 calibration clip K, T2 REC speed,
   T3 long clip, with the calibration's exposure and the user's back after them. SCENE (any bright, detailed scene): T0 files
   over 4 GB, T4 a 60 s clip of the scene (no REC asked), T7 Canon's focus data (read only), T5 Canon's picture with fix 2, T6
   clock registers. A status box says all the time which test runs and how long it still takes (run_tick, 28.3); the REC key does
   nothing during a run (uhd32_rec_key); an open menu holds the run (final_stop). ---- */
static void final_task(void * arg)
{
    static const int gp[3] = { GP_FRAMES, 4, 2 };
    int mode = (int) (intptr_t) arg;
    struct tm now;
    char t0[40], t[40], what[48];
    const char * why = "";
    int iso0 = lens_info.raw_iso, sh0 = -1, av0 = -1, stopped = 0, t_start = get_ms_clock(), back = 1;
    int k = -1, k_v = -1, sp_ok[3] = { -1, -1, -1 }, sp_ms[3] = { -1, -1, -1 }, sp_ref[3] = { -1, -1, -1 };
    int lg = -1, lg_frames = 0, lg_target = 0, lg_t0 = -1, lg_t1 = -1, lg_ms = -1;
    int br = -1, br_frames = 0, br_target = 0, br_rate = 0, br_ms = -1;
    int bg[2] = { -1, -1 }, pv = -1, ck = -1, fo = -1, step = 0, steps;
    struct t5r pvr[3];
    struct t7r fr;
    char ckf[100];

    for (int i = 0; i < 30 && (gui_menu_shown() || ev_busy); i++)
    {
        msleep(100);
    }
    msleep(1000);                       /* the menu has just been closed */
    expo_text(t0, sizeof(t0));
    LoadCalendarFromRTC(&now);
    LOG("\n===== uhd32 %s, final test run, %s, %04d-%02d-%02d %02d:%02d:%02d =====\n", VERSION,
        mode == FINAL_GRADIENT ? "gradient" : "scene", now.tm_year + 1900, now.tm_mon + 1, now.tm_mday, now.tm_hour, now.tm_min,
        now.tm_sec);
    LOG("version 28.2: %s tests; T0 %s, T1 %s, T2 %s, T3 %s, T4 %s, T7 %s, T5 %s, T6 %s; before: %s\n",
        mode == FINAL_GRADIENT ? "gradient" : "scene", t_big_on ? "ON" : "off", t_cal_on ? "ON" : "off", t_speed_on ? "ON" : "off",
        t_long_on ? "ON" : "off", t_bright_on ? "ON" : "off", t_focus_on ? "ON" : "off", t_prev_on ? "ON" : "off",
        t_clk_on ? "ON" : "off", t0);
    log_settings();
    ev_add(24, 1, mode);
    final_busy = 0;
    final_gaveup = 0;
    ckf[0] = 0;
    memset(pvr, 0, sizeof(pvr));
    memset(&fr, 0, sizeof(fr));
    fd_clip_n = fd_clip_ms = 0;
    if (btn_where(&why) != 1)
    {
        LOG("version 28, final run: not now (%s)\n", why[0] ? why : "not the 4K preset at x5, or the menu open");
        NotifyBox(10000, "UHD32 tests: not now.\n%s", why[0] ? why : "Needs the 4K preset at x5.");
        goto end;
    }

    if (mode == FINAL_GRADIENT)
    {
        steps = !!t_cal_on + !!t_speed_on + !!t_long_on;
        st_begin("UHD32 gradient tests", steps);
        /* the gradient on the monitor, ISO 100 and the calibration's exposure for T1, T2 and T3 */
        if (t_cal_on)
        {
            cal_look("before the run");    /* version 28.6 */
        }
        if (iso0 != CAL_ISO_RAW)
        {
            lens_set_rawiso(CAL_ISO_RAW);
            msleep(500);
        }
        if (t_cal_on && !(stopped = final_stop()))
        {
            st_set(++step, 40, "T1: calibration clip of the gradient");
            cal_in_run = 1;
            cal_running = 1;
            cal_task(0);                /* the calibration clip K; it keeps the exposure it set */
            cal_in_run = 0;
            k = cal_run_clip;
            k_v = cal_run_v;
            sh0 = cal_run_sh0;
            av0 = cal_run_av0;
            stopped = final_stop();
        }
        if (t_speed_on && !stopped)
        {
            step++;
            for (int i = 0; i < 3 && !(stopped = final_stop()); i++)
            {
                snprintf(what, sizeof(what), "T2: REC speed, clip %d of 3 (%d s)", i + 1, FINAL_SECS_SPEED);
                st_set(step, FINAL_SECS_SPEED + 12, what);
                btn_gp = gp[i];
                LOG("\nversion 28, T2 REC speed %d of 3: GPClk1 wait %d frame periods before the sensor gate\n", i + 1, gp[i]);
                sp_ok[i] = final_clip(FINAL_SECS_SPEED);
                sp_ms[i] = btn_rec_ms;
                sp_ref[i] = btn_res_refuse;
                btn_gp = 0;
                if (!sp_ok[i] && (sp_ref[i] == R_GP || sp_ref[i] == R_GATE || sp_ref[i] == R_FAST))
                {
                    break;              /* the switch did not take with this wait: a shorter one is not tried */
                }
            }
            stopped = stopped || final_stop();
        }
        if (t_long_on && !stopped)
        {
            snprintf(what, sizeof(what), "T3: long clip, %d s", BTN_SECONDS);
            st_set(++step, BTN_SECONDS + 15, what);
            lg_t0 = TEMP_C(efic_temp);
            lg = final_clip(BTN_SECONDS);
            lg_frames = btn_res_frames;
            lg_target = btn_res_target;
            lg_t1 = btn_res_temp;
            lg_ms = btn_rec_ms;
            stopped = final_stop();
        }
        /* the user's exposure back */
        if (sh0 >= 0 && lens_info.raw_shutter != sh0)
        {
            lens_set_rawshutter(sh0);
        }
        if (av0 >= 0 && lens_info.raw_aperture != av0)
        {
            lens_set_rawaperture(av0);
        }
        if (lens_info.raw_iso != iso0)
        {
            lens_set_rawiso(iso0);      /* version 28.6: also when the calibration raised it (the user's ISO 100 too) */
        }
        msleep(500);
        back = (sh0 < 0 || lens_info.raw_shutter == sh0) && (av0 < 0 || lens_info.raw_aperture == av0)
            && lens_info.raw_iso == iso0;
        expo_text(t, sizeof(t));
        LOG("version 28, final run: the user's exposure %s: %s (before: %s)\n", back ? "back" : "NOT BACK", t, t0);
    }
    else
    {
        steps = !!t_big_on + !!t_bright_on + !!t_focus_on + !!t_prev_on + !!t_clk_on;
        st_begin("UHD32 scene tests", steps);
        /* T0 files over 4 GB, before the clip (the clip uses its result) */
        if (t_big_on)
        {
            step++;
            big_ok = 0;
            for (int card = 0; card < 2 && !(stopped = final_stop()); card++)
            {
                st_set(step, 100, card ? "T0: SD card, a file over 4 GB" : "T0: CF card, a file over 4 GB");
                bg[card] = big_card(card);
                if (bg[card] == 1)
                {
                    big_ok |= 1 << card;
                }
            }
        }
        /* T4: a clip of the scene in front of the camera, with the user's exposure, no REC asked */
        if (t_bright_on && !(stopped = stopped || final_stop()))
        {
            snprintf(what, sizeof(what), "T4: a %d s clip of this scene", FINAL_SECS_BRIGHT);
            st_set(++step, FINAL_SECS_BRIGHT + 15, what);
            br = final_clip(FINAL_SECS_BRIGHT);
            br_frames = btn_res_frames;
            br_target = btn_res_target;
            br_rate = btn_res_rate;
            br_ms = btn_rec_ms;
            stopped = final_stop();
        }
        /* T7: Canon's focus data at rest (read only); its numbers during T4 are counted by final_clip */
        if (t_focus_on && !stopped)
        {
            st_set(++step, T7_MS / 1000 + 2, "T7: Canon's focus data, read only");
            fo = t7_run(&fr);
            stopped = final_stop();
        }
        /* T5 and T6 last: each may leave the camera needing to be switched off and on; the log is on the card before each */
        if (t_prev_on && !stopped)
        {
            st_set(++step, 30, "T5: Canon's picture; screen may flicker");
            out_flush();
            pv = t5_run(pvr);
            stopped = final_stop();
        }
        if (t_clk_on && !stopped)
        {
            char buf[100];
            st_set(++step, 30, "T6: line time; frozen 2 min: battery out");
            st_box(buf, sizeof(buf));
            NotifyBox(150000, "%s", buf);
            st_quiet = 1;               /* no redraws while the clock registers are measured */
            out_flush();
            ck = t6_run(ckf, sizeof(ckf));
            st_quiet = 0;
            stopped = final_stop();
        }
    }
    st_stop();

    /* the result: the lines of this run's tests */
    LOG("\n----- uhd32 %s, final test run, %s: VERDICTS (%s)\n", VERSION, mode == FINAL_GRADIENT ? "gradient" : "scene",
        stopped ? "STOPPED: the camera was not as it should be" : "all asked");
    if (mode == FINAL_GRADIENT)
    {
        LOG("TEST T1 calibration clip K: %s, verdict %d (exposure back: %s)\n", !t_cal_on ? "off" : k < 0 ? "not run" : k ? "clip made"
            : "NO clip", k_v, back ? "yes" : "NO");
        for (int i = 0; i < 3; i++)
        {
            LOG("TEST T2 REC speed, GPClk1 wait %d: %s, recording %d ms after start, refusal %d\n", gp[i],
                final_res(t_speed_on, sp_ok[i]), sp_ms[i], sp_ref[i]);
        }
        LOG("TEST T3 long clip: %s, %d of %d frames, recording %d ms after start, %d -> %d C\n", final_res(t_long_on, lg), lg_frames,
            lg_target, lg_ms, lg_t0, lg_t1);
    }
    else
    {
        LOG("TEST T0 files over 4 GB: CF %s, SD %s (clips of this power-on: without the change at 4 GB on CF %s, SD %s)\n",
            final_res(t_big_on, bg[0]), final_res(t_big_on, bg[1]), (big_ok & 1) ? "yes" : "no", (big_ok & 2) ? "yes" : "no");
        LOG("TEST T4 bright scene: %s, %d of %d frames, %d.%02d MiB/s, recording %d ms after start\n", final_res(t_bright_on, br),
            br_frames, br_target, br_rate / 100, br_rate % 100, br_ms);
        LOG("TEST T7 Canon focus data: %s; at rest %d in %d ms (values %d ... %d); while the clips recorded %d in %d ms\n",
            final_res(t_focus_on, fo), fr.ev, fr.ms, fr.cmin, fr.cmax, fr.clip_n, fr.clip_ms);
        LOG("TEST T5 Canon's picture with fix 2: %s; out of place: fix 1 %d of %d, fix 2 %d of %d, at /12 %d of %d\n",
            final_res(t_prev_on, pv), pvr[0].bad, pvr[0].n, pvr[1].bad, pvr[1].n, pvr[2].bad, pvr[2].n);
        LOG("TEST T5 Canon's picture luma / deviation: fix 1 %d / %d, fix 2 %d / %d, fix 2 at /12 %d / %d\n", pvr[0].luma, pvr[0].dev,
            pvr[1].luma, pvr[1].dev, pvr[2].luma, pvr[2].dev);
        LOG("TEST T6 clock registers: %s; changed the encoder: %s\n", !t_clk_on ? "off" : ck == -1 ? "not run" : ck == -2 ? "STOPPED"
            : ck == 1 ? "FOUND" : "none", ckf[0] ? ckf : "-");
        LOG("TEST T6 line time at 0xC0400400 = 5 (H84): %s; line %d ns -> %d ns, back %d ns; frame %d us -> %d us\n",
            !t_clk_on ? "off" : t6l_res == 1 ? "the line takes longer: the sensor's clock" : t6l_res == 2 ? "only the frame: a frame timer"
            : t6l_res == 0 ? "not clear" : "not measured", t6l_ns[0], t6l_ns[1], t6l_ns[2], t6l_frame[0], t6l_frame[1]);
    }
    {
        char scr[100];
        /* short marks: ok, NO, - off, ? not run */
        if (mode == FINAL_GRADIENT)
        {
            snprintf(scr, sizeof(scr), "UHD32 gradient tests done%s.\nT1 %s  T2 %s %s %s  T3 %s\nExposure back: %s",
                stopped ? " (STOPPED)" : "", !t_cal_on ? "-" : k > 0 ? "ok" : "NO", final_mark(t_speed_on, sp_ok[0]),
                final_mark(t_speed_on, sp_ok[1]), final_mark(t_speed_on, sp_ok[2]), final_mark(t_long_on, lg), back ? "yes" : "NO");
        }
        else
        {
            snprintf(scr, sizeof(scr), "UHD32 scene tests done%s.\nT0 %s %s  T4 %s  T7 %s\nT5 %s  T6 %s %s",
                stopped ? " (STOPPED)" : "", final_mark(t_big_on, bg[0]), final_mark(t_big_on, bg[1]), final_mark(t_bright_on, br),
                final_mark(t_focus_on, fo), final_mark(t_prev_on, pv), !t_clk_on ? "-" : ck == 1 ? "FOUND" : ck == 0 ? "none" : "?",
                !t_clk_on ? "" : t6l_res == 1 ? "line" : t6l_res == 2 ? "frame" : "?");
        }
        scr[97] = 0;
        NotifyBox(60000, "%s", scr);
        LOG("screen: %s\n", scr);
    }

end:
    st_on = 0;
    final_running = 0;
    ev_add(24, 0, (get_ms_clock() - t_start) / 1000);
    ev_log();
    out_flush();
}

/* version 28.2: a run of tests from the menu (FINAL_GRADIENT or FINAL_SCENE) */
static void final_start(int mode)
{
    if (running || rearm_running || cal_running || pic_busy || final_running)
    {
        NotifyBox(3000, "UHD32: busy, try again in a moment.");
        return;
    }
    if (locked)
    {
        NotifyBox(15000, "UHD32: locked until the camera has\nbeen switched off and on.");
        return;
    }
    final_running = 1;
    gui_stop_menu();
    task_create("uhd32_final", 0x1e, 0x4000, final_task, (void *) (intptr_t) mode);
}

static MENU_SELECT_FUNC(final_select)
{
    final_start(FINAL_GRADIENT);
}

static MENU_SELECT_FUNC(final_select_scene)
{
    final_start(FINAL_SCENE);
}

/* the menu's Status: READY / WAIT / OFF as before the menu was opened (ev_task, every 500 ms) */
static MENU_UPDATE_FUNC(status_update)
{
    if (final_running)
    {
        MENU_SET_VALUE("TEST RUN");
        MENU_SET_WARNING(MENU_WARN_INFO, "The final test run is going on.");
    }
    else if (!rec_btn)
    {
        MENU_SET_VALUE("OFF");
        MENU_SET_WARNING(MENU_WARN_INFO, "REC records 4K is OFF: REC is the recorder's own.");
    }
    else if (st_where == 1)
    {
        MENU_SET_VALUE("READY");
    }
    else if (st_where == 2)
    {
        MENU_SET_VALUE("WAIT");
        MENU_SET_WARNING(MENU_WARN_ADVICE, "%s", st_why);
    }
    else
    {
        MENU_SET_VALUE("OFF");
        MENU_SET_WARNING(MENU_WARN_ADVICE, "Needs Crop mode UHD 1:1 x5 (clock /12) at x5, in LiveView.");
    }
}
/* ---- end of the final test run (version 28) */

static MENU_SELECT_FUNC(uhd32_select)
{
    if (rearm_running || cal_running)
    {
        return;                         /* version 24.2: the re-arm trial has the encoder (about 40 s); 27.1: calibration */
    }
    select_n++;
    select_menu = gui_menu_shown();
    if (running)
    {
        /* second press: end the clip, everything back. The menu is closed, so that the checks after the
           clip (LiveView back, the picture still there) see LiveView. */
        stop_request = 1;
        gui_stop_menu();
        return;
    }
    if (locked == 2)
    {
        NotifyBox(15000, "UHD32: clock registers were not\nback. Locked until the camera has\nbeen switched off and on.");
        return;
    }
    if (locked)
    {
        NotifyBox(15000, "UHD32: a clip lost the picture.\nLocked until the camera has been\nswitched off and on.");
        return;
    }
    stop_request = 0;
    running = 1;
    gui_stop_menu();
    task_create("uhd32_task", 0x1e, 0x4000, uhd32_task, 0);
}

/* version 24.2: the second entry. One selection, one series of trials; it ends itself. */
static MENU_SELECT_FUNC(rearm_select)
{
    if (running || rearm_running || cal_running)
    {
        return;
    }
    if (locked)
    {
        NotifyBox(15000, "UHD32: locked until the camera has\nbeen switched off and on.");
        return;
    }
    rearm_running = 1;
    gui_stop_menu();
    task_create("uhd32_rearm", 0x1e, 0x4000, rearm_task, 0);
}

/* the menu entry changes preview_fix; crop_rec is told here (not when locked: then nothing is changed any
   more until the camera has been switched off and on) */
static MENU_UPDATE_FUNC(preview_update)
{
    /* version 25.1: only when the user has changed the entry. Before, every drawing of the Debug menu told crop_rec the
       saved setting again - also after the fix had been taken off for Magic Lantern's picture (camera, 2026-12-06
       16:35: taken off after power-on, on again 15 s later, when the menu was opened to select the run). */
    if (!locked && !running && !pic_busy && preview_fix != preview_applied)
    {
        preview_apply();
    }
}

/* version 28 (the user, 2026-12-08: "the new menu I would like to see too"; handover/MENU_PROPOSAL.md): one place for 4K in
   Movie. The old test entries (full run v27, encoder re-arm test, start at) are gone (the user: "remove the old tests") */
static struct menu_entry uhd32_menu[] =
{
    {
        .name       = "4K RAW (UHD32)",
        .select     = menu_open_submenu,
        .update     = status_update,
        .icon_type  = IT_SUBMENU,
        .help       = "Full 4K 3840x2160 RAW, 12 bit, 23.976 fps on CF + SD (uhd32 28).",
        .help2      = "Needs Crop mode UHD 1:1 x5 (clock /12). SET: the settings.",
        .children   = (struct menu_entry[])
        {
            {
                .name       = "REC records 4K",
                .priv       = &rec_btn,
                .max        = 1,
                .choices    = CHOICES("OFF", "ON"),
                .help       = "In the 4K preset REC records 4K (12 bit); REC again: stop.",
                .help2      = "At most 160 s; ends at 60 C. OFF: the recorder's own REC.",
            },
            {
                .name       = "Status",
                .update     = status_update,
                .icon_type  = IT_ALWAYS_ON,
                .help       = "READY: REC records 4K now. WAIT / OFF: the reason is shown.",
            },
            {
                .name       = "Zoom lock",
                .priv       = &zoom_lock,
                .max        = 1,
                .choices    = CHOICES("OFF", "ON"),
                .help       = "In the 4K preset at x5 the zoom key does nothing (the preset",
                .help2      = "needs x5; a zoom change is a known trigger of Canon's crash).",
            },
            {
                .name       = "Start screen",
                .priv       = &pic_hold_on,
                .max        = 1,
                .choices    = CHOICES("OFF", "ON"),
                .help       = "ON: a black page while the 4K picture is set up (no stripes,",
                .help2      = "no zoom jumps). OFF: the picture as in 27.5.",
            },
            {
                .name       = "Calibration clip 10 s",
                .select     = cal_select,
                .icon_type  = IT_ACTION,
                .help       = "Stripes reference: gradient on a monitor, ISO 100. Sets 1/30 and",
                .help2      = "the widest aperture, records 10 s, puts shutter and aperture back.",
            },
            {
                .name       = "Gradient tests (T1 T2 T3)",
                .select     = final_select,
                .icon_type  = IT_ACTION,
                .help       = "Gradient on a monitor, lens out of focus, tripod. About 5 min.",
                .help2      = "Nothing to do: the screen says what runs and how long.",
            },
            {
                .name       = "Scene tests (T0 T4 T7 T5 T6)",
                .select     = final_select_scene,
                .icon_type  = IT_ACTION,
                .help       = "A bright, detailed scene, tripod. About 7 min, nothing to do.",
                .help2      = "T6: should the camera freeze over 2 min, take the battery out.",
            },
            {
                .name       = "Tests of the two runs",
                .select     = menu_open_submenu,
                .icon_type  = IT_SUBMENU,
                .help       = "Which tests the gradient and the scene runs make.",
                .children   = (struct menu_entry[])
                {
                    {
                        .name       = "T0 files over 4 GB",
                        .priv       = &t_big_on,
                        .max        = 1,
                        .choices    = CHOICES("OFF", "ON"),
                        .help       = "First: a 4.5 GB file on each card, read back, removed. A card",
                        .help2      = "that passes records its clips without the change at 4 GB.",
                    },
                    {
                        .name       = "T1 calibration clip",
                        .priv       = &t_cal_on,
                        .max        = 1,
                        .choices    = CHOICES("OFF", "ON"),
                        .help       = "The stripes reference K: 10 s of the gradient at ISO 100.",
                    },
                    {
                        .name       = "T2 REC speed",
                        .priv       = &t_speed_on,
                        .max        = 1,
                        .choices    = CHOICES("OFF", "ON"),
                        .help       = "Three 5 s clips: time from REC to recording, GPClk1 wait",
                        .help2      = "10 / 4 / 2 frames before the clock switch.",
                    },
                    {
                        .name       = "T3 long clip 160 s",
                        .priv       = &t_long_on,
                        .max        = 1,
                        .choices    = CHOICES("OFF", "ON"),
                        .help       = "The longest clip, temperature every second (stripes vs heat).",
                    },
                    {
                        .name       = "T4 bright scene 60 s",
                        .priv       = &t_bright_on,
                        .max        = 1,
                        .choices    = CHOICES("OFF", "ON"),
                        .help       = "Scene tests: a 60 s clip of the scene with your exposure, by",
                        .help2      = "itself (no REC): do the cards keep up?",
                    },
                    {
                        .name       = "T7 Canon focus data",
                        .priv       = &t_focus_on,
                        .max        = 1,
                        .choices    = CHOICES("OFF", "ON"),
                        .help       = "Scene tests, read only: do Canon's focus numbers come in the 4K",
                        .help2      = "preset, at rest and during the T4 clip? Nothing to do.",
                    },
                    {
                        .name       = "T5 Canon picture, fix 2",
                        .priv       = &t_prev_on,
                        .max        = 1,
                        .choices    = CHOICES("OFF", "ON"),
                        .help       = "Preview values of mode 2: does the raw frame stay whole (also at",
                        .help2      = "the fast clock)? Canon's colour picture during clips if so.",
                    },
                    {
                        .name       = "T6 clock divider, line time",
                        .priv       = &t_clk_on,
                        .max        = 1,
                        .choices    = CHOICES("OFF", "ON"),
                        .help       = "Last: 0xC0400400 4 -> 5 for seconds (E127: frame x1.2). Does the",
                        .help2      = "sensor's line take longer too? Freeze: battery out.",
                    },
                    MENU_EOL,
                },
            },
            {
                .name       = "Advanced",
                .select     = menu_open_submenu,
                .icon_type  = IT_SUBMENU,
                .help       = "Technical settings of the 4K preset.",
                .children   = (struct menu_entry[])
                {
                    {
                        .name       = "Preview fix",
                        .priv       = &preview_fix,
                        .max        = 2,
                        .choices    = CHOICES("OFF", "ON", "ON, middle"),
                        .update     = preview_update,
                        .help       = "Canon's own live picture in the 4K preset (HDMI shows it).",
                        .help2      = "ON spoils the raw frame; the module takes it off when needed.",
                    },
                    {
                        .name       = "Picture after power-on",
                        .priv       = &pic_on,
                        .max        = 1,
                        .choices    = CHOICES("OFF", "ON"),
                        .help       = "After power-on the preview fix is taken off once, so that",
                        .help2      = "Magic Lantern's 4K picture is right. Needs the fix ON.",
                    },
                    MENU_EOL,
                },
            },
            MENU_EOL,
        },
    },
};

static unsigned int uhd32_init()
{
    if (!is_camera("5D3", "1.2.3"))
    {
        /* register addresses and values are only known for this camera and firmware */
        return 1;
    }
    if (preview_fix < PREVIEW_OFF || preview_fix > PREVIEW_MIDDLE)
    {
        preview_fix = PREVIEW_OFF;
    }
    preview_apply();                    /* the saved setting (Magic Lantern has read it by now) */
    menu_add("Movie", uhd32_menu, COUNT(uhd32_menu));     /* version 28: Movie > 4K RAW (UHD32) */
    mlv_lite_set_rec_key_hook(uhd32_rec_key);   /* version 26 (0 with a recorder that does not have it) */
    lvinfo_add_items(uhd32_info_items, COUNT(uhd32_info_items));     /* version 27 (C1) */
    task_create("uhd32_ev", 0x1e, 0x2000, ev_task, 0);              /* version 27 (A3) */
    if (pic_on)
    {
        task_create("uhd32_pic", 0x1e, 0x2000, pic_task, 0);    /* version 25 (H58): once after power-on */
    }
    return 0;
}

/* Magic Lantern calls this when the camera is switched off (it does not take modules out of memory).
   A run in progress ends itself: its task stops the recorder, and takes the hook away when it is done.
   Until then the hook has to stay, because the recorder may still have to pause LiveView, and the hook
   is what makes it wait for the normal clock. Nothing here waits: the camera is being switched off. */
static unsigned int uhd32_deinit()
{
    mlv_lite_set_rec_key_hook(0);       /* version 26 */
    ev_add(13, running, btn_mode);      /* version 27: the journal (written if the card still takes it) */
    if (cal_running)
    {
        ev_add(21, 4, 0);               /* version 27.1: off during the calibration: the exposure stays as it set it */
    }
    if (final_running)
    {
        ev_add(24, 2, 0);               /* version 28.1: off during the final test run */
    }
    stop_request = 1;
    restore_all();
    if (!running)
    {
        mlv_lite_set_lv_pause_hook(0);
        enc_probe_stop();
        enc_table(0);
        enc_rows(0);
    }
    return 0;
}

MODULE_INFO_START()
    MODULE_INIT(uhd32_init)
    MODULE_DEINIT(uhd32_deinit)
MODULE_INFO_END()

/* version 28.1 (T7, H82): Canon's focus data (PROP_LV_FOCUS_DATA, the number behind Magic Zoom's green border) - copied and
   counted, nothing else; Magic Lantern's focus.c has its own handler for it beside this one */
PROP_HANDLER(PROP_LV_FOCUS_DATA)
{
    int k = (int) (len / 4);
    if (k > 8)
    {
        k = 8;
    }
    for (int i = 0; i < k; i++)
    {
        fd_v[i] = buf[i];
    }
    fd_n++;
    if (running && btn_mode && btn_rec_ms >= 0 && !btn_stop)
    {
        fd_rec_n++;                     /* version 28.3: while a clip records */
    }
}

MODULE_PROPHANDLERS_START()
    MODULE_PROPHANDLER(PROP_LV_FOCUS_DATA)
MODULE_PROPHANDLERS_END()

MODULE_CBRS_START()
    MODULE_CBR(CBR_VSYNC, uhd32_vsync_cbr, 0)
    MODULE_CBR(CBR_KEYPRESS, uhd32_keypress_cbr, 0)
MODULE_CBRS_END()

MODULE_CONFIGS_START()
    MODULE_CONFIG(preview_fix)
    MODULE_CONFIG(start_at)
    MODULE_CONFIG(pic_on)
    MODULE_CONFIG(rec_btn)
    MODULE_CONFIG(pic_hold_on)
    MODULE_CONFIG(zoom_lock)
    MODULE_CONFIG(t_cal_on)
    MODULE_CONFIG(t_speed_on)
    MODULE_CONFIG(t_long_on)
    MODULE_CONFIG(t_bright_on)
    MODULE_CONFIG(t_big_on)
    MODULE_CONFIG(t_prev_on)
    MODULE_CONFIG(t_clk_on)
    MODULE_CONFIG(t_focus_on)
MODULE_CONFIGS_END()
