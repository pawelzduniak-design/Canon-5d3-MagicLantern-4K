#ifndef _mlv_lite_status_h_
#define _mlv_lite_status_h_

/* Snapshot of the RAW recorder, for other modules (e.g. usbctrl).
 * The caller sets .size = sizeof(struct mlv_lite_status); returns 1 on success. */
struct mlv_lite_status
{
    int size;
    int raw_enabled;        /* RAW video ON in menu */
    int state;              /* 0 idle, 1 preparing, 2 recording, 3 finishing, 4 pre-recording */
    int frames;             /* frames recorded (last clip when idle) */
    int fps_x1000;
    int res_x;
    int res_y;
    int bpp;                /* bit depth actually used */
    int lossless;           /* compressed output */
    int compression_pct;    /* last compressed frame size vs uncompressed */
    int free_slots;         /* free full-size buffer slots */
    int total_slots;        /* full-size buffer slots */
    int queued_frames;      /* frames waiting to be written */
    int speed[2];           /* active write speed per card, 0.01 MiB/s (CF, SD) */
    int idle_pct[2];        /* share of time the writer waited for frames */
    int spanning;           /* CF + SD */
    int buffer_full;        /* stopped (or stopping) because memory was full */
    int late_compression;   /* frames padded because compression finished late */
    int card_error[2];      /* write error on CF / SD */
    int frame_size;         /* full-size slot, bytes */
};

#ifdef MLV_LITE_STATUS_PROVIDER
int mlv_lite_get_status(struct mlv_lite_status * status);
#else
/* other modules: falls back to ret_0 (returns 0) when mlv_lite is not loaded */
extern WEAK_FUNC(ret_0) int mlv_lite_get_status(struct mlv_lite_status * status);
#endif

#endif
