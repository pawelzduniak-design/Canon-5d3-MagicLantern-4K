#ifndef _mlv_lite_test_h_
#define _mlv_lite_test_h_

/* For test modules (uhd32). Kept apart from mlv_lite_status.h: that structure is shared with usbctrl
 * and must not change.
 * Every function falls back to ret_0 (returns 0) when mlv_lite is not loaded, or when the mlv_lite on
 * the card is a build without them. */

/* how long the lossless compression of one frame takes; the caller sets .size */
struct mlv_lite_timing
{
    int size;
    int last_us;            /* the last frame compressed, microseconds (also the test compressions while idle) */
    int last_bytes;         /* its compressed size; negative: error code of the compressor */
    /* the rest: since the start of the current clip (of the last clip when idle) */
    int frames;             /* frames compressed */
    int sum_us;             /* their compression time added up, microseconds */
    int max_us;             /* the longest */
    int over_period;        /* frames that took longer than one frame period */
    int period_us;          /* the frame period they were compared with (from the frame rate at the start of the clip) */
    int sum_kb;             /* compressed size added up, KiB */
    int max_bytes;          /* the largest compressed frame */
    int errors;             /* frames the compressor refused */
    int late_compression;   /* frames that finished compressing after the next one had started */
    int unshrunk;           /* frames that kept part of their slot unused for another reason */
    int overrun;            /* lossless only: frames whose compression started after the next frame had come, or was not
                               done 9/10 of a frame period after that. The sensor writes into a frame's buffer again from
                               the next frame on (double buffering), so such a frame may be damaged. */
};

/* ---- version 6 of the UHD test ---- */

/* why the last start of a clip ended before its first frame (mlv_lite_mem.start_refusal) */
#define MLV_LITE_START_OK        0   /* it did not: the clip started (or no start was asked for yet) */
#define MLV_LITE_START_RAW       1   /* "Raw detect error": the description of the raw frame could not be made */
#define MLV_LITE_START_FILE      2   /* "File create error" */
#define MLV_LITE_START_HEADERS   3   /* "Card Full": the file headers could not be written */
#define MLV_LITE_START_CARDS     4   /* "Card spanning requires CF + SD" */
#define MLV_LITE_START_BUFFERS   5   /* no memory for the frames (no full-size buffer or no frame slot) */

/* the recorder's memory, and what a test module wants to know about its last start; the caller sets .size */
struct mlv_lite_mem
{
    int size;
    int shoot_bytes;        /* shoot memory the recorder holds; 0: none */
    int srm_bytes;          /* SRM memory it holds; 0: none */
    int slots;              /* frame slots it has made of them */
    unsigned full0;         /* its two full-size frame buffers (the second is Magic Lantern's raw buffer) */
    unsigned full1;
    unsigned slot0;         /* where its first frame slot begins */
    int hold;               /* 1: a test module has had the memory freed, and it stays free until it says otherwise */
    int idle_comps;         /* test compressions while idle that have finished since the module was loaded */
    int start_refusal;      /* MLV_LITE_START_... of the last start */
    int kept_raw;           /* 1: the last start kept the description of the raw frame (MLV_LITE_REC_KEEP_RAW) */
};

/* mlv_lite_test_mem: what to do before the structure is filled */
#define MLV_LITE_MEM_REPORT   0     /* nothing */
#define MLV_LITE_MEM_FREE     1     /* give all memory back to the camera, and keep it that way */
#define MLV_LITE_MEM_TAKE     2     /* take all memory again (as the recorder does when the video mode changes) */

/* mlv_lite_test_rec: start a clip without a new detection of the raw frame, when the recorder has a description
 * of it from its last look while idle (it looks four times a second). Without this a start begins with a
 * new detection, and ends there if that fails. */
#define MLV_LITE_REC_START      1
#define MLV_LITE_REC_KEEP_RAW   2

#ifdef MLV_LITE_STATUS_PROVIDER
int mlv_lite_get_timing(struct mlv_lite_timing * timing);
int mlv_lite_set_lv_pause_hook(void (*hook)(void));
int mlv_lite_test_rec(int start);
int mlv_lite_test_mem(int op, struct mlv_lite_mem * mem);
#else
/* returns 1 and fills the structure */
extern WEAK_FUNC(ret_0) int mlv_lite_get_timing(struct mlv_lite_timing * timing);

/* `hook` (or 0 for none) is called by the recording task right before it pauses LiveView at the end of
 * a clip, whatever ended the clip. Returns 1. */
extern WEAK_FUNC(ret_0) int mlv_lite_set_lv_pause_hook(void (*hook)(void));

/* start (MLV_LITE_REC_START, with MLV_LITE_REC_KEEP_RAW or without) or stop (0) a clip, as the record button
 * does. Returns 1 if the recorder took the request: RAW video on, LiveView in movie mode, and the recorder
 * idle (start) or recording / pre-recording (stop). */
extern WEAK_FUNC(ret_0) int mlv_lite_test_rec(int start);

/* MLV_LITE_MEM_...; returns 1 and fills the structure (0: this build has no such function, or the recorder
 * is not idle and `op` asked for a change). Free and take wait until the recorder is done with them. */
extern WEAK_FUNC(ret_0) int mlv_lite_test_mem(int op, struct mlv_lite_mem * mem);
#endif

#endif
