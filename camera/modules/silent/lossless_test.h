#ifndef _lossless_test_h_
#define _lossless_test_h_

/* For the test module uhd32 (5D3 1.2.3): the lossless encoder as mlv_lite uses it, timed stage by stage
 * while it compresses the frames of a clip, a Huffman table other than Canon's for it, and (version 5)
 * "raw rows": the last rows of every frame of a clip copied as they are instead of compressed.
 * lossless_test5_get() falls back to ret_0 (returns 0) when the mlv_lite on the card is a build without it.
 * (Version 4 had lossless_test_get() and a shorter structure: the name is another one on purpose, so that
 * a test module and a recorder of different versions never share the structure.) */

#define LOSSLESS_TEST_FRAMES    24

/* One compression. Times: the 20-bit microsecond counter 0xC0242014 as it read at that moment.
 * Addresses: what the hardware reports for the two EDMAC channels of the path (register +0x08), read only. */
struct lossless_test_frame
{
    uint32_t t_call;            /* the compressor was called */
    uint32_t t_prepared;        /* Canon's set-up has returned (resources locked, registers written) */
    uint32_t t_start;           /* right before Canon's start call */
    uint32_t t_started;         /* the start call has returned */
    uint32_t t_cbr;             /* the encoder's "complete" call */
    uint32_t t_woken;           /* the compressing task runs again */
    uint32_t t_stopped;         /* Canon's stop call has returned */
    uint32_t t_end;             /* resources released: the compressor returns */
    uint32_t s_n;               /* looks at the running path: 0, 1 or 2 */
    uint32_t s_t[2];            /* a look: the time, ... */
    uint32_t s_rd[2];           /* ... the address the input was being read at, ... */
    uint32_t s_wr[2];           /* ... the address the output was being written at */
    uint32_t rd_start;          /* address of the first input byte */
    uint32_t wr_start;          /* address of the first output byte */
    uint32_t rd_line;           /* input: bytes read of a line, ... */
    uint32_t rd_skip;           /* ... bytes skipped after it, ... */
    uint32_t rd_lines;          /* ... lines */
    int32_t  out_bytes;         /* output size as Canon reports it */
    int32_t  err;               /* 0, or: the wait for the encoder ran out */
    uint32_t table;             /* 1: the test's Huffman table was written for this frame */
    /* raw rows of this frame (filled in by the recorder, mlv_lite.c; rows = 0: none) */
    uint32_t rows;              /* rows copied instead of compressed */
    uint32_t r_go;              /* the copy was asked for (before the compressor was called) */
    uint32_t r_t0;              /* the copying task began */
    uint32_t r_t1;              /* ... and was done */
    uint32_t r_got;             /* the compressing task knew the copy was done (after the compressor had returned) */
};

#define LOSSLESS_TEST_TRACE     48

/* Version 8. A vsync call of the recorder while it records, before the capture of the next frame is armed. */
struct lossless_test_vs
{
    uint32_t t;                 /* the time */
    uint32_t ptr;               /* where the sensor's data are being written (the capture armed at the vsync before) */
    uint32_t state;             /* that channel: 0 idle, 1 running */
    uint32_t arm;               /* the buffer the next capture is sent to; 0: none asked for (the clip is ending) */
    uint32_t frame;             /* the recorder's frame counter */
    uint32_t got;               /* the buffer the frame that has just ended was sent to */
    uint32_t sig[6];            /* the first 8 bytes (two words) of three of its rows as they read at this call:
                                   row 64, the middle row, the fourth row from the end */
};

/* Version 8. The compression of one frame of a clip. */
struct lossless_test_cp
{
    uint32_t t0;                /* the compressing task took the frame */
    uint32_t ptr0;              /* where the sensor's data were being written then */
    uint32_t t1;                /* the compressor (and the copy of the raw rows) had returned */
    uint32_t ptr1;              /* where the sensor's data were being written then */
    int32_t  size;              /* the frame's size in the file, or the error code */
    uint32_t buf;               /* which of the two full-size buffers the frame was read from */
    uint32_t frame;             /* its number in the clip (1 = the first) */
    uint32_t done;              /* 1: t1, ptr1 and size are filled in */
    uint32_t sig[2];            /* the first 8 bytes of the middle row of the buffer the frame is read from, at t0 */
};

/* Version 9. A vsync call of the recorder while it records (same index as vs[]): when the capture of the frame
   that has just ended was complete, and when the capture of the next one was started. */
struct lossless_test_va
{
    uint32_t done;              /* the capture channel's "complete" call (interrupt) */
    uint32_t spy;               /* "readout done" reached the recorder, before Canon's handler of it */
    uint32_t go;                /* the capture of the next frame was started */
    uint32_t flags;             /* bit 0: `done` is there; bit 1: `spy` is there; bit 2: `go` is there;
                                   bit 3: started before Canon's handler (else in the vsync call, as in version 8) */
};

/* Version 9. One write of the recorder to a card. */
struct lossless_test_wr
{
    uint32_t t0;                /* it began (the 20-bit microsecond counter) */
    uint32_t ms;                /* it took this long, ms */
    uint32_t bytes;
    uint32_t info;              /* bit 0: 0 = CF, 1 = SD; bits 8-15: frames in it; bits 16-23: free frame slots after it */
};

/* Version 12. One call of the EVF state machine (any input): the ones before a late "readout done" are kept. */
struct lossless_test_ev
{
    uint32_t t_in;              /* the call began (the 20-bit microsecond counter) */
    uint16_t us;                /* it took this long (0xFFFF: longer) */
    uint8_t input, state;
};
#define LOSSLESS_TEST_HK    1536    /* "readout done" calls of a clip that are kept (the first ones) */
#define LOSSLESS_TEST_EV    12      /* calls of the state machine kept before a late "readout done" */
#define LOSSLESS_TEST_EVS   3       /* late ones kept so */

/* version 24: lossless_test.view_kind */
#define VIEW24_TREE     0       /* the tree's live picture */
#define VIEW24_LEAN     1       /* the lean one (mlv_lite/lean_view.h) */
#define LOAD24_FIRST    2       /* from here on: no picture, a load in the picture's task */
#define LOAD24_ARITH    2       /* arithmetic in the processor's registers */
#define LOAD24_LOG      3       /* the tree's floating-point logarithm (raw_to_ev): library code, calls, stack */
#define LOAD24_MISS     4       /* reads of the raw frame through the cache, 32 bytes apart: every one fetches a
                                   cache line, as the samples of the picture the camera draws today do */
#define LOAD24_DIRECT   5       /* the same reads through the uncached address, as the lean picture's samples */
#define LOAD24_WRITE    6       /* writes to the screen buffer */
#define LOAD24_ROM      7       /* version 24.1: reads of the camera's ROM through the cache, 32 bytes apart:
                                   every one fetches a cache line from the ROM, as Canon's code does when
                                   it is not in the cache */
#define LOAD24_END      8
#define LOAD24_ROM_AT   0xFF0C0000      /* Canon's code begins here in the ROM */
#define LOAD24_ROM_WORDS 0x100000       /* 4 MB of it, counted in words */
#define LOAD24_MS       20      /* a load lasts this long, then the task sleeps as long */

/* ---- version 24.2: the encoder's "lean re-arm", tried while idle ----
   Canon's sequence for a frame: lock the engine resources, set the path up (the core's callbacks and parameters,
   two EDMAC channels, 117 registers), start, wait, stop (9 registers, the channels taken down), unlock.
   A trial compresses one frozen raw frame four times: frame 0 by the recorder's own routine (Canon's whole
   sequence: the reference), frames 1 to 3 as a group with the resources locked once and a variant of the set-up
   and stop. A variant passes when all three give the reference's bytes. */
#define REARM_FRAMES    4
#define REARM_STEPS     5
#define REARM_VARIANTS  5
#define REARM_V_LOCK    1       /* the resources locked once; Canon's set-up and stop for every frame, its lists */
#define REARM_V_ON      2       /* ... and frames 2, 3 get a set-up list of 9 registers (Canon's first 9: four reset
                                   words, five that switch the modules on) instead of Canon's 117 */
#define REARM_V_RESET   3       /* ... frames 1, 2 no list at stop (Canon's: the four reset words, five that switch
                                   the modules off); frames 2, 3 a set-up list of the four reset words */
#define REARM_V_NONE    4       /* ... frames 1, 2 no list at stop; frames 2, 3 no set-up list at all */
#define REARM_V_OWN     5       /* as REARM_V_LOCK, the set-up made of Canon's steps called one by one and timed */

#define REARM_OK        1       /* frames 1 to 3 gave the reference's size and check sums */
#define REARM_REF_BAD   2       /* the reference frame failed: the encoder is not well, nothing was tried */
#define REARM_DIFF      3       /* a frame of the variant gave other bytes */
#define REARM_WAIT      4       /* a frame of the variant did not complete in 1 s (the group ended there) */
#define REARM_REFUSED   5       /* not tried; .why: 1 no such variant, 2 no frozen raw frame, 3 fewer than three
                                   free whole frame memories, 4 no memory suite */
#define REARM_LOCK      6       /* the group could not begin; .why: lossless_rearm_begin's code (-1 not this camera,
                                   -2 Canon's lists are not the ones read in the ROM, -3 the resources' lock) */

struct lossless_rearm_frame
{
    uint32_t t_call;            /* as lossless_test_frame: the microsecond counter, 20 bits */
    uint32_t t_prepared;
    uint32_t t_start;
    uint32_t t_started;
    uint32_t t_cbr;
    uint32_t t_woken;
    uint32_t t_stopped;
    uint32_t t_end;             /* frame 0: resources released; frames 1 to 3: the size read */
    uint32_t step[REARM_STEPS]; /* REARM_V_OWN: us of the set-up's steps: the core's callbacks and interrupt; its type,
                                   parameters and tables; the read channel; the write channel; register list 1 */
    uint32_t lists;             /* bits 0-3 the set-up list: 0 Canon's, 1 the 9 registers, 2 the 4 reset words, 3 none;
                                   bits 4-7 the stop list: 0 Canon's, 3 none; bit 8: the set-up was made step by step */
    int32_t  size;              /* output bytes; negative: the compressor's error */
    int32_t  err;               /* not 0: the wait for the encoder ran out */
    uint32_t sum[2];            /* check sums over every output byte */
    uint32_t first;             /* the first output word (0xC4FFD8FF: a JPEG begins) */
};

struct lossless_rearm
{
    int32_t  variant;           /* REARM_V_... */
    int32_t  result;            /* REARM_OK ... */
    int32_t  why;               /* see REARM_REFUSED, REARM_LOCK */
    int32_t  frames;            /* frames compressed, the reference included */
    uint32_t x, y, w, h;        /* the rectangle of the raw frame */
    uint32_t in_addr;           /* the frozen raw frame */
    uint32_t lock_us;           /* locking the resources before frame 1 ... */
    uint32_t unlock_us;         /* ... and unlocking them after the group */
    struct lossless_rearm_frame f[REARM_FRAMES];
};

/* ---- version 25: one compression of the frozen raw frame while idle, for the test module (handover/BUILD_ORDER_v25.md,
   tests A1-A3). The recorder compresses into a free whole frame memory with the table and scan word the test module has
   set (lossless_test.table, pred_word) and leaves the output there: nothing uses free frame memories while the recorder
   is idle, so the test module can read and decode it afterwards. ---- */
#define V25_COMPRESS    1       /* the output may take the whole frame memory */
#define V25_SHORT       2       /* the output is given only `room` bytes at the start of the frame memory; the rest of that
                                   memory is filled with a pattern before, and looked at after the compression (test A3:
                                   does the encoder write past the end of the memory it was given?) */
#define V25_PAT         0x5A250000u     /* the pattern: this | (word number & 0xFFFF) */

struct lossless_v25
{
    int32_t  op;                /* V25_..., as asked */
    int32_t  mem;               /* asked by the test module: which free whole frame memory (0 = the first free one) */
    int32_t  room;              /* asked by the test module (V25_SHORT): bytes the output is given (a multiple of 4096) */
    int32_t  why;               /* not done: 1 no frozen raw frame, 2 no such free frame memory, 3 no memory suite,
                                   4 a wrong request */
    int32_t  size;              /* what the compressor returned: the output's size, or its error code */
    int32_t  err;               /* ltest.err_code if this compression failed (0: it did not) */
    uint32_t out;               /* the output's first byte */
    uint32_t mem_bytes;         /* bytes of the frame memory from `out` on */
    uint32_t us;                /* the compressor's call, us */
    uint32_t first;             /* the first output word (0xC4FFD8FF: a lossless JPEG begins) */
    uint32_t end2;              /* the last two bytes the compressor says it wrote (size - 2, size - 1): 0xFFD9 = the JPEG's end */
    uint32_t sum[2];            /* check sums over min(size, given) bytes of the output */
    uint32_t pat_words;         /* V25_SHORT: words of the pattern after `room` */
    uint32_t pat_changed;       /* ... of them changed */
    uint32_t pat_first;         /* ... the first changed one, as a byte offset from `out` (0: none) */
    uint32_t pat_last;          /* ... the last changed one, likewise */
    uint32_t wr_addr;           /* the address the encoder's write channel reports after the call (EDMAC + 0x08) */
    uint32_t in_addr;           /* the frozen raw frame */
    uint32_t x, y, w, h;        /* the rectangle of it that was compressed */
    uint32_t pred_word;         /* lossless_test.pred_word during the compression */
    uint32_t table;             /* lossless_test.table during it (an address; 0: Canon's) */
};

/* ---- version 24.3 ---- */
#define SAT243_SLOTS    48      /* entries of the recorder's table of frame memories that are looked at */
#define SAT243_SNAPS    10      /* looks at their states that are kept */

struct lossless_test
{
    volatile int probe;                   /* compressions still to be logged: set by the test module */
    volatile int count;                     /* compressions logged so far: set to 0 by the test module */
    const uint32_t * volatile table;        /* 12 words for each of the two table banks, or 0 for Canon's own */
    volatile int table_frames;              /* compressions done with that table */
    struct lossless_test_frame f[LOSSLESS_TEST_FRAMES];
    volatile int last;                      /* index in f[] of the compression that returned last, -1: it was not logged */

    /* ---- raw rows: asked for by the test module, done by the recorder for the frames of a clip ---- */
    volatile int raw_rows;                  /* this many rows at the bottom of every frame are copied, not compressed; 0: none */
    volatile int raw_frames;                /* frames done so                 (this and the rest: set to 0 by the test module) */
    volatile int raw_refused;               /* frames for which the recorder could not do it (frame size, no task) */
    volatile int raw_err;                   /* copies that were not done 10 s after the compressor had returned */
    volatile int raw_late;                  /* copies that were done after the compressor had returned */
    volatile uint32_t raw_enc_us;           /* added up over those frames, us: the compressor's call, ... */
    volatile uint32_t raw_copy_us;          /* ... from asking for the copy to the copy being done (includes waiting for the processor), ... */
    volatile uint32_t raw_run_us;           /* ... from the copying task's first row to its last */
    volatile uint32_t raw_copy_max;         /* the longest "asked for ... done" */

    /* ---- version 7: the last compression that failed (at the end of the structure: the rest is as in version 5) ----
       Set by the compressor for every failed call, also the recorder's test compressions while idle: */
    volatile int err_count;                 /* failed calls since the module was loaded */
    volatile int err_code;                  /* what the last one returned: -2 the encoder was not done after 1 s,
                                               -3 its output does not begin as a lossless JPEG */
    volatile int32_t err_out;               /* the output size Canon reported for it */
    volatile uint32_t err_word;             /* the first word of its output memory (a lossless JPEG: 0xC4FFD8FF) */
    volatile uint32_t err_wr;               /* where its output began */
    volatile uint32_t err_rd;               /* where its input began */
    /* set by the recorder for a frame of a clip it could not take (set to 0 by the test module): */
    volatile int clip_err_count;            /* such frames in the clip */
    volatile int clip_err_code;             /* the last one: the compressor's code; -4: its raw rows were not copied;
                                               -5: more bytes than the uncompressed frame; -6: more than a frame slot holds;
                                               version 25, with the test's smaller frame memories (frame_mem), the clip
                                               going on: -7 it did not fit its memory, -8 no JPEG end mark where the
                                               encoder said the JPEG ends */
    volatile int clip_err_frame;            /* which frame of the clip (1 = the first) */
    volatile int clip_err_buf;              /* which of the two full-size buffers it was read from (0, 1) */
    volatile int clip_err_bytes;            /* the size it would have had in the file (codes -5, -6) */
    volatile uint32_t clip_err_us;          /* how long the compressor's call took */

    /* ---- version 8: the raw capture of a clip, frame by frame (kept by the recorder; the two counters are set
       to 0 by the test module before a clip). Entry number n is at index n % LOSSLESS_TEST_TRACE: the last
       LOSSLESS_TEST_TRACE of each kind are there. Times: the 20-bit microsecond counter. "Where the sensor's
       data are being written": the address the EDMAC channel of the raw capture reports (register +0x08). */
    volatile int vs_n;                      /* the recorder's vsync calls while it records */
    struct lossless_test_vs vs[LOSSLESS_TEST_TRACE];
    volatile int cp_n;                      /* frames of the clip the compressing task has begun */
    struct lossless_test_cp cp[LOSSLESS_TEST_TRACE];

    /* ---- version 9 (at the end: the rest is as in version 8) ----
       The capture of the next raw frame started early. Asked for by the test module: */
    volatile int arm_early;                 /* 1: the recorder starts the capture of the next frame when "readout done"
                                               reaches the EVF state machine, before Canon's handler of it runs (version 8
                                               and Magic Lantern itself: after it, in the vsync call) */
    /* set by the recorder: */
    volatile int arm_state;                 /* bit 0: the EVF state machine calls the recorder first; bit 1: Magic Lantern's
                                               capture start goes through the recorder; bit 2: asked for and not possible */
    volatile uint32_t arm_why;              /* not possible: 1 not this camera, 2 no EVF state object where expected,
                                               3 it has no handler; else the first word of Magic Lantern's capture start
                                               (another build of it than the one this was made for) */
    /* counted by the recorder for a clip (set to 0 by the test module): */
    volatile int arm_n;                     /* vsync calls with the time of the capture's end */
    volatile int arm_early_n;               /* captures started before Canon's handler */
    volatile int arm_late_n;                /* captures started in the vsync call */
    volatile int arm_busy;                  /* "readout done" came, and 500 us later the capture was still running */
    volatile int arm_other;                 /* started early, and the vsync call asked for another place: started again */
    volatile int arm_short;                 /* "readout done" found the capture idle, but not at the end of its buffer */
    volatile uint32_t arm_wait_max;         /* the longest wait for the capture's end at "readout done", us */
    /* us from the capture's end to ... ([0] the sum, for the mean; [1] the smallest; [2] the largest): */
    volatile int32_t arm_vs[3];             /* ... the vsync call (arm_n of them) */
    volatile int32_t arm_spy[3];            /* ... "readout done" reaching the recorder (arm_spy_n of them) */
    volatile int arm_spy_n;
    volatile int32_t arm_go[3];             /* ... the start of the next capture (arm_go_n of them) */
    volatile int arm_go_n;
    struct lossless_test_va va[LOSSLESS_TEST_TRACE];
    /* the recorder's writes to the cards during a clip (wr_n: set to 0 by the test module; the last
       LOSSLESS_TEST_TRACE are kept) */
    volatile int wr_n;
    struct lossless_test_wr wr[LOSSLESS_TEST_TRACE];

    /* ---- version 10 (at the end: the rest is as in version 9) ----
       The last raw_rows rows of a frame written to their place in the frame's memory by the capture itself: the
       capture channel is given two blocks of lines and a jump between them, and nothing is copied (the copy by
       the processor halved the cards' speed on the camera, 2026-12-04). Asked for by the test module: */
    volatile int rows_mode;                 /* with raw_rows: 0 the recorder copies the rows (rows_task, versions 5 to 9);
                                               1 the capture writes them (whole rows of the raw frame; a frame whose
                                               capture was not started so is compressed whole);
                                               2 nobody writes them (a control clip: the rows hold no picture) */
    /* counted by the recorder for a clip (set to 0 by the test module): */
    volatile int split_n;                   /* captures started with their last rows to a frame's memory */
    volatile int split_used;                /* frames whose rows the capture had written */
    volatile int split_whole;               /* frames compressed whole instead */
    volatile int split_noslot;              /* captures started whole: no memory free for the coming frame */
    volatile int split_regs;                /* captures started whole: the channel's registers did not read back as set */
    volatile int split_end;                 /* split captures "readout done" did not find at the end of their rows */
    volatile int split_dropped;             /* frame memories taken for a capture and given back unused */
    /* The same tried once while no clip is recorded (mlv_lite.c, exp_...): */
    volatile int exp_ask;                   /* set by the test module: 1 say where the rows would go; 3 the place is filled
                                               with the pattern: start one capture so. Set by the recorder: 2 exp_res 0-7
                                               say where; 4 started; 5 that frame has ended: exp_res is complete;
                                               -1 not done: exp_res[19] says why */
    volatile int exp_pass;                  /* 0: the frame to the recorder's own frame buffer, its last rows 64 bytes
                                               before their place in it; 1: the frame to that buffer, the rows into the
                                               recorder's last free slot; 2: the frame to Canon's own raw buffer (the other
                                               frame buffer of a clip), the rows into that slot */
    volatile int exp_rows;                  /* how many rows */
    volatile uint32_t exp_res[20];          /* 0 the frame's place, 1 bytes a row, 2 rows of the frame, 3 rows that go
                                               elsewhere, 4 where they go, 5 the jump from the end of the rows before them,
                                               6 the slot's memory (0 in pass 0), 7 the slot;
                                               8-12 the channel's registers after they were set (base + 0x0C, 0x10, 0x14,
                                               0x18, 0x28);
                                               13 the channel's address and 14 its state when the frame had ended (bit 8:
                                               it was still running and was stopped); 15 marks found untouched of the
                                               16 put where the capture must not write; 17 marks still there of the
                                               18 put where it has to write; 19: why not (1 not this camera or frame,
                                               2 no memory, 3 no free slot, 4 the jump is no multiple of 64, 5 the memory
                                               has changed since, 6 the registers did not read back as set, 7 a clip is
                                               being recorded), in bits 8-15 of it the "complete" calls of the channel
                                               during the frame */

    /* ---- version 12 (at the end: the rest is as in version 11) ----
       Asked for by the test module before a clip: */
    volatile int wd_on;                     /* 1: a timer stands behind every "readout done": 1.4 ms after it was due the
                                               timer's interrupt does its work (stops the capture, starts the next one)
                                               unless the EVF task has done it by then */
    volatile int wd_period_us;              /* the frame period, us: "readout done" is due this long after the one before */
    volatile int comp_prio;                 /* the priority the compressing task is to have from the next clip on
                                               (0x0C-0x12; 0: as it is) */
    volatile int wr_prio[2];                /* priorities of the two writing tasks (0: 0x19 and 0x1a) */
    /* set by the recorder: */
    volatile int comp_prio_now;             /* what the compressing task runs at (-1: it could not be made anew) */
    volatile uint32_t wr_task[2];           /* what task_create returned for the two writing tasks of the last clip
                                               (an odd number: not made; 0xFFFFFFFF: not asked for) */
    volatile int c_stage;                   /* the compressing task: 0 waits for a frame, 1 sets the encoder up,
                                               2 waits for the encoder, 3 after the encoder (stop, release, its own work) */
    volatile uint32_t c_stage_us;           /* ... since then (the 20-bit microsecond counter) */
    /* counted by the recorder for a clip (set to 0 by the test module): */
    volatile int wd_armed;                  /* timers set */
    volatile int wd_fired;                  /* timer calls that found the work not done and did it */
    volatile int wd_forced;                 /* ... of those: the capture was not at its end even 1 ms later */
    volatile int wd_retry;                  /* timer calls that found the capture not at its end and came back 250 us later */
    volatile int wd_skip;                   /* "readout done" calls that found their work done by the timer */
    volatile int hk_n;                      /* entries below (the first LOSSLESS_TEST_HK are kept) */
    int16_t hk_late[LOSSLESS_TEST_HK];      /* us after it was due */
    uint16_t hk_since[LOSSLESS_TEST_HK];    /* us the compressing task had been in its stage then (0xFFFF: longer) */
    uint8_t hk_flags[LOSSLESS_TEST_HK];     /* bits 0-1: that stage; bit 2: this entry is the timer doing the work;
                                               bit 3: a "readout done" call that found its work done */
    volatile int ev_n;                      /* late "readout done" calls (1 ms or more) kept below */
    int32_t ev_late[LOSSLESS_TEST_EVS];     /* how late */
    int32_t ev_frame[LOSSLESS_TEST_EVS];    /* its entry above (1 = the first) */
    uint32_t ev_t[LOSSLESS_TEST_EVS];       /* when it came (the 20-bit microsecond counter) */
    struct lossless_test_ev ev[LOSSLESS_TEST_EVS][LOSSLESS_TEST_EV];    /* the state machine's calls before it, oldest first */
    /* version 14: load taken off the memory bus while a clip is recorded (mlv_lite.c, bus14) */
    volatile int bus;                       /* asked for by the test module for the next clip: bit 0 Canon's
                                               LV / HD channels get no rows, bit 1 exposure task suspended,
                                               bit 3 no global draw while recording */
    volatile int bus_done;                  /* what the recorder did in the last clip (same bits) */
    volatile uint32_t bus_chan;             /* the channels it silenced (bit n = channel n) */
    /* version 15: Magic Lantern's live picture while a clip is recorded (mlv_lite.c, raw_rec_update_preview) */
    volatile int view_gap;                  /* asked for by the test module: ms the recorder waits after every
                                               picture it has drawn, on top of its own pause (0: none) */
    volatile int view_n;                    /* pictures drawn while recording (set to 0 by the test module) */
    volatile uint32_t view_us;              /* the time they took, us, added up */
    volatile uint32_t view_max;             /* the longest */
    /* ---- version 21 (at the end: the rest is as in version 20): the "saturated clip". The cards are given more
       data than they can take for a whole clip, and what would not fit is dropped, so capture and encoder
       work as in a real clip and both cards have frames waiting all the time (mlv_lite.c, sat21_drop).
       Asked for by the test module: */
    volatile int sat_on;                    /* 1: after every frame the compressing task takes the oldest frames that
                                               wait for a card out of the queue, unwritten, while fewer than sat_keep
                                               frame memories are free */
    volatile int sat_keep;                  /* ... that many (0: 2) */
    volatile int sat_pause;                 /* bit 0: the CF task writes nothing, bit 1: the SD task writes nothing */
    volatile int sat_noview;                /* 1: no live picture is drawn (the screen keeps the last one) */
    /* counted by the recorder, never set back by it (the test module sets them to 0 before a clip): */
    volatile uint32_t sat_blocks[2];        /* written by the CF / SD task, in blocks of 512 bytes */
    volatile uint32_t sat_ms[2];            /* what their write calls took, ms */
    volatile uint32_t sat_calls[2];         /* write calls */
    volatile uint32_t sat_last[2];          /* when the last of them returned (get_ms_clock) */
    volatile uint32_t sat_dropped;          /* frames taken out of the queue unwritten */
    volatile uint32_t sat_skipped;          /* live pictures not drawn */
    /* ---- version 22 (at the end: the rest is as in version 21): what the recorder's memory holds every time
       the compressing task drops a frame of the saturated clip - the memory is as full as it gets then.
       Counted by the recorder (the test module sets them to 0 before the clip): */
    volatile uint32_t occ_n;                /* drops looked at */
    volatile uint32_t occ_frames;           /* frames in memory then (waiting for a card or being written), added up */
    volatile uint32_t occ_used_kb;          /* KiB in them, added up */
    volatile uint32_t occ_used_min;         /* ... the least, KiB */
    volatile uint32_t occ_used_max;         /* ... the most, KiB */
    volatile uint32_t occ_cap_kb;           /* KiB of the memory a frame is being captured into, added up */
    volatile uint32_t occ_free_kb;          /* KiB in frame memories free for a capture, added up */
    volatile uint32_t occ_rest_kb;          /* KiB in pieces too small for a capture ("reserved"), added up */
    /* ---- version 23 (at the end: the rest is as in version 22): a part of the saturated clip with the encoder
       idle. Set by the test module; the compressing task then gives a frame the size of the last one the encoder
       made in this clip and leaves, after the frame's raw rows, whatever that memory held. Only for frames whose
       last rows the capture has written. Such frames are not pictures. */
    volatile uint32_t sat_stale;            /* 1: asked for */
    volatile uint32_t stale_n;              /* frames made so (counted by the recorder) */
    /* ---- version 23: why no live picture? (camera, 2026-12-05 22:37: none drawn in a clip of 46 s, none left out)
       Magic Lantern's display filter first asks the recorder whether the picture may be drawn; counted here */
    volatile uint32_t view_ask;             /* times asked (set to 0 by the test module) */
    volatile uint32_t view_yes;             /* times the answer was yes */
    /* ---- version 24 (at the end: the rest is as in version 23) ----
       Camera, 2026-12-05 23:29 / 23:31: with both card channels reading from the same 32 MB block of memory the
       pair was never in its fast state (0 pct of 304 ms; in different blocks 64 pct of 824 ms). */
    volatile uint32_t sat_pair;             /* 1: a writing task whose oldest waiting frame lies in a 32 MB block the
                                               other task's running write call reads from takes the next waiting
                                               frame that does not (mlv_lite/lean_view.h, pair24_...) */
    volatile uint32_t wr_lo[2], wr_hi[2];   /* the memory the CF / SD task's running write call reads: first byte, the
                                               byte after the last; hi = 0: not in a call (set by the recorder) */
    volatile uint32_t pair_picks;           /* frames taken while the other task was in a write call (counted by the
                                               recorder whatever sat_pair is; set to 0 by the test module) */
    volatile uint32_t pair_clash;           /* ... of those: the oldest waiting frame lay in a block of the other's */
    volatile uint32_t pair_moved;           /* ... of those: another frame was taken in its place */
    volatile uint32_t sat_pad;              /* saturated clip: a frame takes at least this many bytes in the file (after
                                               the encoder's data: whatever the memory held); 0: as made */
    volatile uint32_t pad_n;                /* frames made longer so */
    volatile uint32_t fill_addr;            /* the frame memory the compressing task is filling: its first byte */
    volatile uint32_t view_kind;            /* the live picture while recording: VIEW24_..., or a load: LOAD24_... */
    volatile uint32_t view_busy;            /* 1 while the picture's task draws the lean picture or runs a load */
    volatile uint32_t lean_n;               /* lean pictures drawn */
    volatile uint32_t lean_tab;             /* times their tone table was made */
    /* loads (LOAD24_...): windows in which both cards stayed in one command; [kind][0 the load, 1 the sleep after it] */
    volatile uint32_t ld_n[LOAD24_END][2];  /* windows counted */
    volatile uint32_t ld_bad[LOAD24_END][2];        /* ... not counted (a card began a new command, or did not move) */
    volatile uint32_t ld_us[LOAD24_END][2]; /* their length, us, added up */
    volatile uint32_t ld_cf[LOAD24_END][2]; /* bytes / 512 the CF's channel moved in them */
    volatile uint32_t ld_sd[LOAD24_END][2]; /* ... the SD's */
    volatile uint32_t ld_work[LOAD24_END];  /* version 24.1: steps of work the loads did, added up (reads,
                                               writes, calls or rounds of arithmetic) */
    /* version 24.1: the encoder's time by width and height. A test compression of the recorder while idle
       (never a frame of a clip) takes another rectangle of the raw frame: */
    volatile uint32_t probe_w;              /* this many pixels a line (a multiple of 8; 0: as recorded) */
    volatile uint32_t probe_h;              /* this many lines (even; 0: as recorded) */
    volatile uint32_t probe_done_w;         /* what the last test compression while idle took */
    volatile uint32_t probe_done_h;
    /* version 24.2: the encoder's "lean re-arm" (REARM_...) */
    /* ---- version 24.3 ---- */
    volatile uint32_t sat_spread;           /* 1: the frame memory a capture is given is chosen by 32 MB block: one that
                                               shares no block with the memories of the two captures before it, if
                                               there is one (mlv_lite.c, spread24_pick; mlv_lite/lean_view.h) */
    volatile uint32_t spread_n[4];          /* captures given a memory by that rule: [0] it shares no block with the
                                               two before, [1] with the one two before only, [2] with the one before;
                                               [3] asked, but no memory was free */
    volatile uint32_t pair_ready[4];        /* frames taken while the other task was in a write call (pair_picks):
                                               1, 2, 3, 4 or more frames were ready to be taken */
    volatile uint16_t slot_caps[SAT243_SLOTS];  /* captures each frame memory was given, by its place in the recorder's
                                               table (the order of the test's memory map) */
    volatile uint32_t occ_snap_n;           /* looks kept in occ_snap */
    char occ_snap[SAT243_SNAPS][SAT243_SLOTS + 4];  /* the state of every entry of the table when a frame was dropped
                                               (the first 4 drops and every 16th): f free, c a capture's, u a frame
                                               that waits, w being written, l lent to another module (sound), m a
                                               block that is no frame, r a piece too small, . nothing */
    volatile uint32_t rearm_clip;           /* REARM_V_NONE: the frames of a clip are compressed with the lean re-arm
                                               (the engine resources stay locked, Canon's set-up list for the first
                                               frame only, no stop list; silent/lossless.c, lossless_rearm_clip_...);
                                               0: Canon's whole sequence for every frame, as before */
    volatile uint32_t rc_n;                 /* frames of a clip compressed so */
    volatile uint32_t rc_out_us;            /* us of their calls that were not the encoder's run, added up */
    volatile uint32_t rc_fail;              /* the group could not begin, or a frame failed (the frames after it go
                                               through Canon's whole sequence again) */
    volatile uint32_t std_n;                /* compressions by Canon's whole sequence */
    volatile uint32_t std_out_us;           /* us of their calls that were not the encoder's run, added up */
    volatile uint32_t over_n;               /* frames of a clip compressed too late (the recorder's comp_overrun) */

    /* version 24.4 */
    volatile uint32_t rows_hi;              /* raw rows a capture is given in place of raw_rows while the compressing
                                               task is behind (a multiple of 64, more than raw_rows; 0: never) */
    volatile uint32_t lag_limit;            /* "behind": a compression ended more than this many us after the next
                                               frame came; until one ends before the next frame comes */
    volatile uint32_t lag_us;               /* us after the next frame came that the last compression ended (0: before) */
    volatile uint32_t lag_max;              /* the most in the clip */
    volatile uint32_t lag_n;                /* compressions of the clip that ended after the next frame came */
    volatile uint32_t rows_hi_n;            /* captures given rows_hi */
    volatile uint32_t pair_fill;            /* sat_pair 2 (as 1, and a frame in a 32 MB block the compressing task is
                                               filling is left as well when another one waits): frames taken when
                                               the oldest waiting one lay in such a block and in none of the other
                                               task's */
    volatile uint32_t pair_fill_moved;      /* ... of those: another frame was taken in its place */
    volatile uint32_t slot0_freed;          /* times the frame memory of the test compression while idle was set
                                               free again (before, it stayed "full" and no clip could use it) */

    /* version 24.5: the recorder's alarms (a message on the screen and a beep) */
    volatile uint32_t alarm_n[5];           /* since the test set them to 0: [0] frame check: the mark after the
                                               frame's data is gone, [1] frame check: the data end with the mark
                                               ("not complete"), [2] a frame not saved (its memory was not
                                               "full"), [3] queue overflow, [4] slot check error */
    volatile uint32_t alarm_first[5];       /* the frame number at the first of each kind */
    volatile uint32_t alarm_beeps;          /* beeps asked for (at most one in a second) */
    volatile uint32_t pad_mark_n;           /* frames made longer (sat_pad) whose last 4 bytes were the mark the
                                               capture's start had put there: set to 0, or the frame check calls
                                               a whole frame "not complete" */

    /* version 24.6: a clip file at the 4 GB limit */
    volatile uint32_t chunk_pre;            /* 1: the recorder closes a file and begins the next one BEFORE the write
                                               that would pass 4 GB, from the first clip on (without it: only
                                               after a first write has failed at the limit) */
    volatile uint32_t chunk246_n[2];           /* file changes in the clip, per writing task (0 CF, 1 SD) */
    volatile uint32_t chunk246_fin_us[2];      /* the longest: the header and the closing of the full file, */
    volatile uint32_t chunk246_new_us[2];      /* making the next file and writing its headers */
    volatile uint32_t chunk246_frame[2];       /* frames the clip had at the last one */

    volatile int32_t rearm_ask;             /* the test module: REARM_V_... to try before the recorder's next
                                               test compression while idle (the recorder sets it back to 0) */
    volatile uint32_t rearm_done;           /* trials the recorder has finished */
    struct lossless_rearm rearm;            /* the last one */

    /* ---- version 25 (at the end: the rest is as in version 24.6; handover/BUILD_ORDER_v25.md) ---- */
    /* the encoder's table and scan word */
    const uint32_t * volatile table_safe;   /* 12 words: the table with the length limits (uhd32/huf_fit.h); 0: none. The
                                               compressing task puts it in `table`'s place for the rest of a clip from the
                                               frame after one whose JPEG part was more than guard_bytes, or did not fit */
    volatile uint32_t guard_bytes;          /* 0: no such guard */
    volatile uint32_t guard_n;              /* frames of the clip that were more (counted by the recorder) */
    volatile uint32_t guard_first;          /* the first of them (its number in the clip) */
    volatile uint32_t jpg_max;              /* the largest JPEG part of a frame of the clip */
    volatile uint32_t jpg_room;             /* bytes the JPEG part of the clip's last frame was given */
    volatile uint32_t pred_word;            /* 0: as Canon sets it (0x102); else written to the Jp57 core's scan word
                                               0xC0E20094 after Canon's set-up of every compression (bits 8-15: the predictor) */
    volatile uint32_t pred_n;               /* compressions it was written for */
    /* the recorder's frame memories */
    volatile uint32_t frame_mem;            /* bytes of a frame memory from the recorder's next set-up of its buffers on (a
                                               multiple of 4096, at least 4 MB, less than the recorder's own; 0: its own,
                                               85 pct of a 14-bit frame). While it is used the recorder makes no test
                                               compressions while idle (a 14-bit frame would not fit) */
    volatile uint32_t frame_mem_now;        /* set by the recorder: the size its last set-up used when it was frame_mem, else 0 */
    volatile uint32_t slots_now;            /* ... and the whole frame memories that set-up made */
    volatile uint32_t too_big_n;            /* frames of the clip whose output did not fit their memory (with frame_mem only:
                                               not saved, the clip goes on) */
    volatile uint32_t too_big_first;        /* the first of them */
    volatile uint32_t eoi_bad_n;            /* frames of the clip whose JPEG does not end with FF D9 where the encoder said
                                               it ends (with frame_mem: not saved, like too_big; without: only counted) */
    volatile uint32_t eoi_first;
    /* the idle trial (V25_...) */
    volatile int32_t v25_ask;               /* the test module: V25_...; the recorder sets it back to 0 */
    volatile uint32_t v25_done;             /* trials finished */
    struct lossless_v25 v25;                /* the last one (mem and room are set by the test module before v25_ask) */
    /* a writing task's pause in a clip (test B2) */
    volatile uint32_t pause_ms[2];          /* the CF / SD task sleeps this long before it takes its next frame, once (the
                                               recorder sets it back to 0 when the sleep begins) */
    volatile uint32_t pause_n[2];           /* such sleeps done */
    /* each frame in two write calls (test B3, H61: what one more call per frame costs) */
    volatile uint32_t split_write;          /* 1: a writing task writes the bytes of a frame (a group) of 2 MB or more in two
                                               calls, the first half rounded down to 512 bytes; the file is the same */
    volatile uint32_t split_calls[2];       /* groups written so, CF / SD */

    /* ---- version 25.4: the clip files' change at the 4 GB limit (handover/EXPERIMENTS.md E98) ---- */
    volatile uint32_t sd_early;             /* the SD card's writing task changes its file this many bytes before the limit
                                               (the two cards' file changes then do not stall at the same moment; 0: at it) */
    volatile uint32_t sd_unlatch_n;         /* times the recorder cleared Canon's SD read latch before making the next file */
    volatile uint32_t sd_create_retry_n;    /* times the SD card's next file was made at the second try */

    /* ---- version 28.1: files over 4 GB (the test module's T0, handover/EXPERIMENTS.md E123) ---- */
    volatile uint32_t chunk_big;            /* bit 0 CF, bit 1 SD: the card wrote and read back a file over 4 GB in this
                                               power-on (exFAT); with chunk_pre its files are NOT changed before 4 GB */
    volatile uint32_t big_fail_n[2];        /* a write at the 4 GB limit failed on such a card all the same (the card then
                                               changes its file as before) */
    /* ---- version 28.5: the SD card's writes that fail before 4 GB (camera 2026-12-08 19:41, E130) ---- */
    volatile uint32_t sd_wr_fail_n;         /* SD writes of a clip that did not take the whole group, before 4 GB */
    volatile int32_t sd_wr_first_ret;       /* what the first of them returned */
    volatile uint32_t sd_wr_latch_n;        /* ... at how many the driver's read latch was up (cleared then) */
    volatile uint32_t sd_wr_retry_n;        /* groups written once more (the file set back to the group's start) */
    volatile uint32_t sd_wr_retry_ok;       /* ... and that went through */
};

#ifdef LOSSLESS_TEST_PROVIDER
struct lossless_test * lossless_test5_get(void);
#else
extern WEAK_FUNC(ret_0) struct lossless_test * lossless_test5_get(void);
#endif

/* ---- version 22: the recorder's memory piece by piece, for the test module (mlv_lite.c, mlv_lite_test_map;
   reads only). The caller sets .size. */
#define MLV_LITE_MAP_CHUNKS 24
#define MLV_LITE_MAP_SLOTS  48
struct mlv_lite_map
{
    int size;
    int frame_bytes;                        /* a frame memory (the recorder's max_frame_size) */
    int raw_copy_bytes;                     /* the recorder's own copy of a raw frame, taken from the same memory */
    int n_chunks[2];                        /* pieces of the shoot [0] / SRM [1] memory the recorder holds (all of
                                               them, also those past the end of the lists) */
    unsigned chunk_at[2][MLV_LITE_MAP_CHUNKS];
    unsigned chunk_bytes[2][MLV_LITE_MAP_CHUNKS];
    int n_slots;                            /* slot entries, the reserved ones included (all of them) */
    unsigned slot_at[MLV_LITE_MAP_SLOTS];
    unsigned slot_bytes[MLV_LITE_MAP_SLOTS];
    unsigned char slot_status[MLV_LITE_MAP_SLOTS];  /* 0 free, 1 reserved, 2 capturing, 3 locked, 4 full, 5 writing */
};

#endif
