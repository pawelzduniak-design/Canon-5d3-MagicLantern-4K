/**
 * RAW recording. Similar to lv_rec, with some different internals:
 * 
 * - buffering strategy:
 *      - group the frames in contiguous chunks, up to 32MB, to maximize writing speed
 *        (speed profile depends on buffer size: http://www.magiclantern.fm/forum/index.php?topic=5471 )
 *      - always write if there's something to write, even if that means using a small buffer
 *        (this minimizes idle time for the writing task, keeps memory free in the startup phase,
 *        and has no impact on the sustained write speeds
 *      - always choose the largest unused chunk => this maximizes the sustained writing speed 
 *        (small chunks will only be used in extreme situations, to squeeze the last few frames)
 *      - use any memory chunks that can contain at least one video frame
 *        (they will only be used when recording is about to stop, so no negative impact in sustained write speed)
 * 
 * - edmac_copy_rectangle: we can crop the image and trim the black borders!
 * - edmac operation done outside the LV task (in background, synchronized)
 * - on buffer overflow, it stops or skips frames (user-selected)
 * - using generic raw routines, no hardcoded stuff (should be easier to port)
 * - only for RAW in a single file (do one thing and do it well)
 * - goal #1: 1920x1080 on 1000x cards (achieved and exceeded, reports say 1920x1280 continuous!)
 * - goal #2: maximize number of frames for any given resolution + buffer + card speed configuration
 *   (see buffering strategy; I believe it's close to optimal, though I have no idea how to write a mathematical proof for it)
 */

/*
 * Copyright (C) 2013 Magic Lantern Team
 * 
 * This program is free software; you can redistribute it and/or
 * modify it under the terms of the GNU General Public License
 * as published by the Free Software Foundation; either version 2
 * of the License, or (at your option) any later version.
 * 
 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 * 
 * You should have received a copy of the GNU General Public License
 * along with this program; if not, write to the
 * Free Software Foundation, Inc.,
 * 51 Franklin Street, Fifth Floor,
 * Boston, MA  02110-1301, USA.
 */

#define __MLV_LITE_C__

#include <module.h>
#include <dryos.h>
#include <property.h>
#include <bmp.h>
#include <menu.h>
#include <config.h>
#include <math.h>
#include <cropmarks.h>
#include <screenshot.h>
#include "../lv_rec/lv_rec.h"
#include "edmac.h"
#include "edmac-memcpy.h"
#include "../file_man/file_man.h"
#include "patch.h"
#include "lvinfo.h"
#include "beep.h"
#include "raw.h"
#include "zebra.h"
#include "lens.h"
#include "focus.h"
#include "fps.h"
#include "../mlv_rec/mlv.h"
#include "../mlv_rec/mlv_rec_interface.h"
#include "../trace/trace.h"
#include "powersave.h"
#include "shoot.h"
#include "fileprefix.h"
#include "timer.h"
#include "ml-cbr.h"
#include "../silent/lossless.h"
#define MLV_LITE_STATUS_PROVIDER
#include "mlv_lite_status.h"
#include "mlv_lite_test.h"
#define LOSSLESS_TEST_PROVIDER
#include "../silent/lossless_test.h"
#include "lean_view.h"                  /* version 24 */
#include "ml-cbr.h"
#include "mlv_lite.h"

THREAD_ROLE(RawRecTask);            /* our raw recording task */
THREAD_ROLE(ShootTask);             /* polling CBR */

static GUARDED_BY(GuiMainTask) int show_graph = 0;
static GUARDED_BY(GuiMainTask) int show_edmac = 0;

/* from mlv_play module */
extern WEAK_FUNC(ret_0) void mlv_play_file(char *filename);

/* camera-specific tricks */
static int cam_eos_m = 0;
static int cam_5d2 = 0;
static int cam_50d = 0;
static int cam_500d = 0;
static int cam_550d = 0;
static int cam_6d = 0;
static int cam_600d = 0;
static int cam_650d = 0;
static int cam_7d = 0;
static int cam_700d = 0;
static int cam_60d = 0;
static int cam_70d = 0;
static int cam_100d = 0;
static int cam_1100d = 0;

static int cam_5d3 = 0;
static int cam_5d3_113 = 0;
static int cam_5d3_123 = 0;

static int cam_dualcard = 0; /* For cameras with spanning capability */

/* Frame rate x1000 as it really is. Magic Lantern works it out from the frame timers and a sensor
 * clock of 24 MHz. On the 5D3 1.2.3 a test module (uhd32) can move the sensor timing to the clock
 * output GPClk1 (0xC0400028 = 0x1800, 0xC0400088 = divider word with N - 1 in the low byte,
 * 0xC040008C = 1); the clock is then 384 MHz / N and the frames come 16 / N times as fast
 * (measured on the camera on 2026-12-02 for N = 12 ... 17). Without this the file header, the
 * buffer forecast and the compression time limit would all be off by that factor. Only reads. */
static int sensor_fps_x1000()
{
    int fps = fps_get_current_x1000();
    if (cam_5d3_123 && MEM(0xC0400028) == 0x1800 && (MEM(0xC040008C) & 1))
    {
        int n = (MEM(0xC0400088) & 0xFF) + 1;
        if (n >= 12 && n <= 16)
        {
            fps = fps * 16 / n;
        }
    }
    return fps;
}
/**
 * resolution (in pixels) should be multiple of 16 horizontally (see http://www.magiclantern.fm/forum/index.php?topic=5839.0)
 * furthermore, resolution (in bytes) should be multiple of 8 in order to use the fastest EDMAC flags ( http://magiclantern.wikia.com/wiki/Register_Map#EDMAC ),
 * which copy 16 bytes at a time, but only check for overflows every 8 bytes (can be verified experimentally)
 * => if my math is not broken, this traslates to resolution being multiple of 32 pixels horizontally
 * use roughly 10% increments
 **/

static const int resolution_presets_x[] = {   640,  960,  1280,  1600,  1920,  2240,  2560,  2880,  3072,  3520,  4096,  5796 };
#define  RESOLUTION_CHOICES_X       CHOICES("640","960","1280","1600","1920","2240","2560","2880","3072","3520","4096","5796")

static const int aspect_ratio_presets_num[]      = {    5,    4,    3,       8,      25,     239,     235,      22,    2,     185,     16,    5,    3,    4,     12,     1175,    1,    1 };
static const int aspect_ratio_presets_den[]      = {    1,    1,    1,       3,      10,     100,     100,      10,    1,     100,      9,    3,    2,    3,     10,     1000,    1,    2 };
static const char * aspect_ratio_choices[] =       {"5:1","4:1","3:1","2.67:1","2.50:1","2.39:1","2.35:1","2.20:1","2:1","1.85:1", "16:9","5:3","3:2","4:3","1.2:1","1.175:1","1:1","1:2"};

static int should_restart_recording = 0;

/* config variables */

//dummy enabler
static int bits = 0; /* coming from crop_rec.c */
extern int WEAK_FUNC(bits) bitdepth;
#define OUTPUT_8BIT (bitdepth == 1)
#define OUTPUT_9BIT (bitdepth == 2)
#define OUTPUT_10BIT (bitdepth == 3)
#define OUTPUT_12BIT (bitdepth == 4)

//dummy enabler. Will disable whitelevel routines from crop rec if set to OFF
static int crop_presets = 0; /* coming from crop_rec.c */
extern int WEAK_FUNC(crop_presets) crop_preset_index;

static int isoau = 0; /* coming from crop_rec.c */
extern int WEAK_FUNC(isoau) isoauto;

CONFIG_INT("raw.video.enabled", raw_video_enabled, 1);
static CONFIG_INT("raw.killgd", kill_gd, 0);

/* Card spanning */
static CONFIG_INT("raw.card_spanning", card_spanning, 0);
#define MAX_WRITER_THREADS 2

/* Preferred card */
static CONFIG_INT("raw.pref_card", pref_card, 0);

static CONFIG_INT("raw.res_x", resolution_index_x, 11);
static CONFIG_INT("raw.res_x_fine", res_x_fine, 0);
static CONFIG_INT("raw.aspect.ratio", aspect_ratio_index, 17);

static CONFIG_INT("raw.write.speed", measured_write_speed, 0);
static int measured_write_speed_thread[MAX_WRITER_THREADS] = {0};
static int measured_compression_ratio = 0;

static CONFIG_INT("raw.pre-record", pre_record, 0);
static int pre_record_triggered = 0;    /* becomes 1 once you press REC twice */
static int pre_record_num_frames = 0;   /* how many frames we should pre-record */
static int pre_record_first_frame = 0;  /* first frame index from pre-recording buffer */

static CONFIG_INT("raw.rec-trigger", rec_trigger, 0);
#define REC_TRIGGER_HALFSHUTTER_START_STOP 1
#define REC_TRIGGER_HALFSHUTTER_HOLD 2
#define REC_TRIGGER_HALFSHUTTER_PRE_ONLY 3

static CONFIG_INT("raw.dolly", dolly_mode, 0);
#define FRAMING_CENTER (dolly_mode == 0)
#define FRAMING_PANNING (dolly_mode == 1)
static CONFIG_INT("raw.movie_restart", movie_restart, 0);
static CONFIG_INT("raw.CropRecPreview", prevmode, 1);

static CONFIG_INT("raw.preview", preview_mode, 2);
#define PREVIEW_AUTO   (preview_mode == 0)
#define PREVIEW_CANON  (preview_mode == 1)
#define PREVIEW_ML     (preview_mode == 2)
#define PREVIEW_HACKED (preview_mode == 3)

static CONFIG_INT("raw.framed-preview-engine", framed_preview_engine, FRAMED_PREVIEW_PARAM__ENGINE__LEGACY);
static CONFIG_INT("raw.framed-preview-idle-style", framed_preview_idle_style, FRAMED_PREVIEW_PARAM__STYLE__COLORED);
static CONFIG_INT("raw.framed-preview-idle-resolution", framed_preview_idle_resolution, FRAMED_PREVIEW_PARAM__RESOLUTION_HALF);
static CONFIG_INT("raw.framed-preview-recording-style", framed_preview_recording_style, FRAMED_PREVIEW_PARAM__STYLE__GRAYSCALED);
static CONFIG_INT("raw.framed-preview-recording-resolution", framed_preview_recording_resolution, FRAMED_PREVIEW_PARAM__RESOLUTION_QUARTER);
static CONFIG_INT("raw.framed-preview-timing", framed_preview_timing, FRAMED_PREVIEW_PARAM__TIMING__LEGACY);
static CONFIG_INT("raw.framed-preview-statistics", framed_preview_statistics, FRAMED_PREVIEW_PARAM__STATISTICS_OFF);

static CONFIG_INT("raw.warm.up", warm_up, 0);
static CONFIG_INT("raw.use.srm.memory", use_srm_memory, 1);
static CONFIG_INT("raw.small.hacks", small_hacks, 1);
static CONFIG_INT("raw.more.hacks", more_hacks, 1);
static CONFIG_INT("raw.one.more.hack", one_more_hack, 0);

static CONFIG_INT("raw.h264.proxy", h264_proxy_menu, 0);
static CONFIG_INT("raw.sync_beep", sync_beep, 1);

static CONFIG_INT("raw.output_format", output_format, 3);
#define OUTPUT_14BIT_NATIVE 0
#define OUTPUT_12BIT_UNCOMPRESSED 1
#define OUTPUT_10BIT_UNCOMPRESSED 2
#define OUTPUT_14BIT_LOSSLESS 3
#define OUTPUT_12BIT_LOSSLESS 4
#define OUTPUT_AUTO_BIT_LOSSLESS 5
#define OUTPUT_COMPRESSION (output_format>2)

/* container BPP (variable for uncompressed, always 14 for lossless JPEG) */
static const int bpp_container[] = { 14, 12, 10, 14, 14, 14, 14, 14, 14 };

/* "fake" lower bit depths using digital gain (for lossless JPEG) */
//static const int bpp_digi_gain[] = { 14, 14, 14, 14, 12, 11, 10,  9,  8 };

#define BPP     bpp_container[output_format]
#define BPP_D   (raw_digital_gain_ok() ? bpp_digital_gain() : 14)

static int bpp_digital_gain()
{
    if (output_format <= OUTPUT_14BIT_LOSSLESS)
    {
        return 14;
    }

    if (output_format == OUTPUT_12BIT_LOSSLESS)
    {
        return 12;
    }

    /* auto, depending on ISO */
    /* 5D3 noise levels (raw_diag, dark frame, 1/50, ISO 100-25600, ~50C):
     * octave code to get recommendations (copy/paste):
     * see https://theory.uchicago.edu/~ejm/pix/20d/tests/noise/noise-p3.html (third figure)
           isos   = [100 200 400 800 1600 3200 6400 12800 25600];
           noises = [6.7 6.9 7.1 7.8  9.0 11.7 16.8  33.6  66.7];   % 3x3 (1080p; 720p is very close)
           noisez = [6.1 6.4 7.1 8.6 11.8 18.4 31.4  62.5 123.5];   % 1:1 (5x zoom, crop modes)
           divide = [1 4 8 16 32 64];
           for i = 1:6,
               fullhd = [log2(2**14/divide(i)), isos(noises/divide(i) < 2.5 & noises/divide(i) > 0.49 )]
               crop11 = [log2(2**14/divide(i)), isos(noisez/divide(i) < 2.5 & noisez/divide(i) > 0.49 )]
           end
     */

    int sampling_x   = raw_capture_info.binning_x + raw_capture_info.skipping_x;
    int sampling_y   = raw_capture_info.binning_y + raw_capture_info.skipping_y;
    int is_crop = (sampling_x == 1 && sampling_y == 1);

    if (lens_info.raw_iso == 0)
    {
        /* no auto ISO, please */
        return 11;
    }

    if (lens_info.iso_analog_raw <= (is_crop ? ISO_400 : ISO_800))
    {
        return 11;
    }

    if (lens_info.iso_analog_raw <= (is_crop ? ISO_1600 : ISO_3200))
    {
        return 10;
    }

    if (lens_info.iso_analog_raw <= (is_crop ? ISO_3200 : ISO_6400))
    {
        return 9;
    }

    return 8;
}

static int raw_digital_gain_ok()
{
    if (output_format > OUTPUT_14BIT_LOSSLESS)
    {
        /* fixme: not working in modes with higher resolution */
        /* the numbers here are an upper bound that should cover all models */
        /* our hi-res crop_rec modes will go higher than these limits, so this heuristic should be OK */
        int default_width  = (lv_dispsize > 1) ? 3744 : 2080;
        int default_height = (lv_dispsize > 1) ? 1380 : video_mode_fps <= 30 ? 2080 : 728;

        if (raw_info.width > default_width || raw_info.height > default_height)
        {
            return 0;
        }
    }

    /* no known contraindications */
    /* note: temporary overrides such as half-shutter
     * are handled in setup_bit_depth_digital_gain */
    return 1;
}

/* Recording Status Indicator Options */
#define INDICATOR_OFF        0
#define INDICATOR_IN_LVINFO  1
#define INDICATOR_ON_SCREEN  2
#define INDICATOR_RAW_BUFFER 3

/* auto-choose the indicator style based on global draw settings */
/* GD off: only "on screen" works, obviously */
/* GD on: place it on the info bars to be minimally invasive */
#define indicator_display (show_graph ? INDICATOR_RAW_BUFFER : get_global_draw() ? INDICATOR_IN_LVINFO : INDICATOR_ON_SCREEN)

/* state variables */
static struct semaphore * settings_sem = 0;

/* fixme: resolution parameters are updated from multiple tasks */
/* (though they do not run all at the same time) */
static GUARDED_BY(settings_sem) int res_x = 0;
static GUARDED_BY(settings_sem) int res_y = 0;
static GUARDED_BY(settings_sem) int max_res_x = 0;
static GUARDED_BY(settings_sem) int max_res_y = 0;
static GUARDED_BY(settings_sem) float squeeze_factor = 0;
static GUARDED_BY(settings_sem) int max_frame_size = 0;
static volatile int v25_mem_on = 0;     /* version 25: max_frame_size is the test module's (lossless_test.h, frame_mem) */
static GUARDED_BY(settings_sem) int frame_size_uncompressed = 0;
static GUARDED_BY(settings_sem) int configured_max_frame_size = 0;
static GUARDED_BY(settings_sem) int configured_fullres_buf_size = 0;
static GUARDED_BY(settings_sem) int configured_pre_recording_settings = 0;

static GUARDED_BY(LiveViewTask) int skip_x = 0;
static GUARDED_BY(LiveViewTask) int skip_y = 0;
static GUARDED_BY(LiveViewTask) int frame_offset_x = 0;
static GUARDED_BY(LiveViewTask) int frame_offset_y = 0;
static GUARDED_BY(GuiMainTask)  int frame_offset_delta_x = 0;
static GUARDED_BY(GuiMainTask)  int frame_offset_delta_y = 0;

#define RAW_IDLE      0
#define RAW_PREPARING 1
#define RAW_RECORDING 2
#define RAW_FINISHING 3
#define RAW_PRE_RECORDING 4

static volatile int raw_recording_state = RAW_IDLE;

#define RAW_IS_IDLE      (raw_recording_state == RAW_IDLE)
#define RAW_IS_PREPARING (raw_recording_state == RAW_PREPARING)
#define RAW_IS_RECORDING (raw_recording_state == RAW_RECORDING || \
                          raw_recording_state == RAW_PRE_RECORDING)
#define RAW_IS_FINISHING (raw_recording_state == RAW_FINISHING)

#define VIDF_HDR_SIZE 64

/* one video frame */
struct frame_slot
{
    void* ptr;          /* image data */
    int size;           /* total size, including overheads (VIDF, padding);
                           max_frame_size for uncompressed data, lower for compressed */
    int payload_size;   /* size effectively used by image data */
    int pad_size;       /* unused tail of the slot: included in size, but not written to card (see shrink_slot) */
    int frame_number;   /* from 0 to n */
    int is_meta;        /* when used by some other module and does not contain VIDF, disables consistency checks used for video frame slots */
    enum {
        SLOT_FREE,          /* available for image capture */
        SLOT_RESERVED,      /* it may become available when resizing the previous slots */
        SLOT_CAPTURING,     /* in progress */
        SLOT_LOCKED,        /* locked by some other module */
        SLOT_FULL,          /* contains fully captured image data */
        SLOT_WRITING        /* it's being saved to card */
    } status;
};

static GUARDED_BY(settings_sem) struct memSuite * shoot_mem_suite = 0;  /* memory suite for our buffers */
static GUARDED_BY(settings_sem) struct memSuite * srm_mem_suite = 0;

static GUARDED_BY(settings_sem) void * fullsize_buffers[2];         /* original image, before cropping, double-buffered */
static GUARDED_BY(LiveViewTask) int fullsize_buffer_pos = 0;        /* which of the full size buffers (double buffering) is currently in use */

/* Semaphore for protecting frame slots and the queue, for card spanning where
 * two threads will be accessing this stuff */
static struct semaphore * queue_sem = 0;

static volatile                 struct frame_slot slots[1023];      /* frame slots */
static GUARDED_BY(settings_sem) int total_slot_count = 0;           /* how many frame slots we have (including the reserved ones) */
static GUARDED_BY(settings_sem) int valid_slot_count = 0;           /* total minus reserved */
static volatile                 int full_slot_count = 0;            /* full-size slots in the current buffer layout (does not change while recording) */
static GUARDED_BY(LiveViewTask) int capture_slot = -1;              /* in what slot are we capturing now (index) */
static volatile                 int force_new_buffer = 0;           /* if some other task decides it's better to search for a new buffer */


static GUARDED_BY(LiveViewTask) int writing_queue[COUNT(slots)+1];  /* queue of completed frames (slot indices) waiting to be saved */
static GUARDED_BY(LiveViewTask) int writing_queue_tail = 0;         /* place captured frames here */
static GUARDED_BY(RawRecTask)   int writing_queue_head = 0;         /* extract frames to be written from here */

static GUARDED_BY(LiveViewTask) int frame_count = 0;                /* how many frames we have processed */
static GUARDED_BY(LiveViewTask) int skipped_frames = 0;             /* how many frames we had to drop (only done during pre-recording) */
static GUARDED_BY(RawRecTask)   int chunk_frame_count[MAX_WRITER_THREADS] = {0};          /* how many frames in the current file chunk */
static volatile                 int buffer_full = 0;                /* true when the memory becomes full */
       GUARDED_BY(RawRecTask)   char * raw_movie_filename;          /* file name for current (or last) movie */
static GUARDED_BY(RawRecTask)   char chunk_filename[MAX_WRITER_THREADS][MAX_PATH];          /* file name for current movie chunk */
static GUARDED_BY(RawRecTask)   int64_t written_total[MAX_WRITER_THREADS] = {0};          /* how many bytes we have written in this movie */
static GUARDED_BY(RawRecTask)   int64_t written_chunk[MAX_WRITER_THREADS] = {0};          /* same for current chunk */
static GUARDED_BY(RawRecTask)   int writing_time[MAX_WRITER_THREADS] = {0};               /* time spent by raw_video_rec_task in FIO_WriteFile calls */
static GUARDED_BY(RawRecTask)   int idle_time[MAX_WRITER_THREADS] = {0};                  /* time spent by raw_video_rec_task doing something else */
static volatile                 int writer_task_done[MAX_WRITER_THREADS] = {1, 1};
static volatile                 int writer_loop_done[MAX_WRITER_THREADS] = {1, 1};  /* card spanning: main loop finished (no write in progress) */
static volatile                 int writer_flush_done[MAX_WRITER_THREADS] = {1, 1}; /* card spanning: writer finished (or skipped) flushing */
static volatile                 int writer_failed[MAX_WRITER_THREADS] = {0, 0};     /* write error on this card */
static                          int retry_slots[256];               /* card spanning: frames from a failed write, to be saved on the other card */
static volatile                 int retry_count = 0;                /* how many entries in retry_slots */
static volatile                 int retry_done = 0;                 /* how many of them were already saved while flushing */
static volatile                 int late_compression_count = 0;     /* frames that finished compressing after the next frame had started (see shrink_slot) */
static volatile                 int unshrunk_slot_count = 0;        /* frames that kept part of their slot unused for another reason (a slot after them holds an older frame or audio) */

/* compression time of the frames (for mlv_lite_get_timing); written by compress_task only */
static volatile                 int comp_last_us = 0;               /* the last frame compressed, also the test compressions while idle */
static volatile                 int comp_last_bytes = 0;
static volatile                 int comp_frames = 0;                /* the rest: frames of the current clip */
static volatile                 int comp_sum_us = 0;
static volatile                 int comp_max_us = 0;
static volatile                 int comp_over_period = 0;
static volatile                 int comp_period_us = 0;             /* frame period at the start of the clip */
static volatile                 int comp_sum_kb = 0;
static volatile                 int comp_sum_rem = 0;               /* bytes not yet counted in comp_sum_kb */
static volatile                 int comp_max_bytes = 0;
static volatile                 int comp_errors = 0;
/* Double buffering: the sensor data of the frame after the next one goes into the same full-size buffer
 * again, so the compressor has a frame to itself for one frame period only. A frame whose compression
 * starts after the next frame has come, or is not done 9/10 of a frame period after that, may have been
 * overwritten from the top while it was read: such frames are counted in comp_overrun. */
#define COMP_MSG_QUIT           0x7FFFFFFE                          /* version 12: compress_task ends (it is made anew with another priority) */
static volatile int comp_task_alive = 0;                            /* version 12: compress_task runs */
static int comp_task_prio = 0x0F;                                   /* ... at this priority */
#define COMP_MSG_CLIP           (1 << 17)                           /* in a message to compress_task: a frame of a clip, not a test compression */
static volatile                 int comp_posted = 0;                /* frames of the clip handed to compress_task (written at vsync) */
static volatile                 uint32_t comp_post_us = 0;          /* microsecond counter when the last of them was handed over */
static volatile                 int comp_taken = 0;                 /* frames of the clip compress_task has started on */
static volatile                 int comp_overrun = 0;
static                          void (* volatile lv_pause_hook)(void) = 0;  /* see mlv_lite_set_lv_pause_hook */
static                          int (* volatile rec_key_hook)(void) = 0;    /* version 26: see mlv_lite_set_rec_key_hook */

/* UHD test, version 6 (mlv_lite_test.h) */
static volatile                 int test_mem_hold = 0;              /* 1: a test module had the memory freed; it is not taken again until it says so */
static volatile                 int test_keep_raw = 0;              /* 1: the start that was just asked for keeps the description of the raw frame */
static volatile                 int test_kept_raw = 0;              /* the last start did */
static volatile                 int start_refusal = 0;              /* MLV_LITE_START_...: why the last start ended before the first frame */
static volatile                 int idle_comp_count = 0;            /* test compressions while idle that have finished */

/* "Raw rows" (UHD test, version 5). At the test module's request (lossless_test.raw_rows) the last rows of
 * every frame of a clip are not given to the encoder: a task of low priority (rows_task) copies them as
 * they are, 14 bit packed, to the front of the frame's memory, while the encoder compresses the rows above
 * them into the memory right after. The encoder then has that many rows less to do in a frame period.
 * In the file (rows_copy.h has the offsets): VIDF header, a tag of four words, the raw rows, and - where the
 * header's frameSpace says - the lossless JPEG of the rows above them, which is that many rows less high than
 * the frame of the RAWI block. tools/mlv_frame.py puts the two parts together. */
#define ROWS_TASK_PRIO          0x1F                                /* version 9: as low as Magic Lantern's own lowest tasks. With 0x1B (below the
                                                                       two writing tasks, 0x19 and 0x1a) the cards took a third of their usual
                                                                       rate while it copied (camera, 2026-12-03): something the writes need runs
                                                                       below 0x1B */
#define ROWS_COPY_ATTR          FAST
#include "rows_copy.h"
static struct semaphore * rows_go_sem = 0;                          /* compress_task -> rows_task: there is a copy to make */
static struct semaphore * rows_done_sem = 0;                        /* rows_task -> compress_task: made */
static volatile                 int rows_go_seq = 0;                /* copies asked for (compress_task) */
static volatile                 int rows_done_seq = 0;              /* copies made (rows_task) */
static volatile                 int rows_stuck = 0;                 /* a copy was not made in 10 s: rows_task leaves it, and no more are asked for */
static uint8_t * volatile       rows_dst = 0;                       /* the copy in hand: to, */
static const uint8_t * volatile rows_src = 0;                       /* from (its first row), */
static volatile                 int rows_count = 0;                 /* rows, */
static volatile                 int rows_row_bytes = 0;             /* bytes of a row that are copied, */
static volatile                 int rows_pitch = 0;                 /* bytes from one row of the source to the next */
static volatile                 int rows_shift = 0;                 /* the first row begins this many bytes into the place of the raw rows (0 to 3) */
static volatile                 uint32_t rows_go_us = 0;            /* microsecond counter: the copy was asked for, */
static volatile                 uint32_t rows_t0 = 0;               /* begun, */
static volatile                 uint32_t rows_t1 = 0;               /* made */
static volatile                 uint32_t edmac_active = 0;
static volatile                 uint32_t skip_frames = 0;

/* for compress_task */
static struct msg_queue * compress_mq = 0;

static GUARDED_BY(RawRecTask)   mlv_file_hdr_t file_hdr[MAX_WRITER_THREADS];
static GUARDED_BY(RawRecTask)   mlv_rawi_hdr_t rawi_hdr;
static GUARDED_BY(RawRecTask)   mlv_rawc_hdr_t rawc_hdr;
static GUARDED_BY(RawRecTask)   mlv_idnt_hdr_t idnt_hdr;
static GUARDED_BY(RawRecTask)   mlv_expo_hdr_t expo_hdr;
static GUARDED_BY(RawRecTask)   mlv_lens_hdr_t lens_hdr;
static GUARDED_BY(RawRecTask)   mlv_rtci_hdr_t rtci_hdr;
static GUARDED_BY(RawRecTask)   mlv_wbal_hdr_t wbal_hdr;
static GUARDED_BY(LiveViewTask) mlv_vidf_hdr_t vidf_hdr;
static GUARDED_BY(RawRecTask)   uint64_t mlv_start_timestamp = 0;
       GUARDED_BY(RawRecTask)   uint32_t raw_rec_trace_ctx = TRACE_ERROR;

static int raw_rec_should_preview(void);

/* old mlv_rec interface stuff here */
struct msg_queue *mlv_block_queue = NULL;
/* registry of all other modules CBRs */
static cbr_entry_t registered_cbrs[32];


/* allow modules to set how many frames should be skipped */
void mlv_rec_skip_frames(uint32_t count)
{
    skip_frames = count;
}

/* register a callback function that is called when one of the events specified happens.
   event can be a OR'ed list of the events specified in mlv_rec_interface.h
 */
uint32_t mlv_rec_register_cbr(uint32_t event, event_cbr_t cbr, void *ctx)
{
    if(RAW_IS_RECORDING)
    {
        return 0;
    }
    
    uint32_t ret = 0;
    uint32_t old_int = cli();
    for(int pos = 0; pos < COUNT(registered_cbrs); pos++)
    {
        if(registered_cbrs[pos].cbr == NULL)
        {
            registered_cbrs[pos].event = event;
            registered_cbrs[pos].cbr = cbr;
            registered_cbrs[pos].ctx = ctx;
            ret = 1;
            break;
        }
    }
    sei(old_int);
    
    return ret;
}

/* unregister the specified CBR from all registered events */
uint32_t mlv_rec_unregister_cbr(event_cbr_t cbr)
{
    if(RAW_IS_RECORDING)
    {
        return 0;
    }
    
    uint32_t ret = 0;
    uint32_t old_int = cli();
    for(int pos = 0; (registered_cbrs[pos].cbr != NULL) && (pos < COUNT(registered_cbrs)); pos++)
    {
        /* is this the callback routine to be unregistered? */
        if(registered_cbrs[pos].cbr == cbr)
        {
            /* if so, just shift all entries below one entry up. this keeps a void-less list with all CBRs to improve performance */
            int32_t remaining = COUNT(registered_cbrs) - pos - 1;
            
            registered_cbrs[pos].cbr = NULL;
            
            if(remaining > 0)
            {
                memcpy(&registered_cbrs[pos], &registered_cbrs[pos + 1], remaining * sizeof(cbr_entry_t));
                registered_cbrs[COUNT(registered_cbrs)-1].ctx = NULL;
                ret = 1;
                break;
            }
        }
    }
    sei(old_int);
    
    return ret;
}

/* call registered callbacks for the events specified */
static void mlv_rec_call_cbr(uint32_t event, mlv_hdr_t *hdr)
{
    for(int pos = 0; (registered_cbrs[pos].cbr != NULL) && (pos < COUNT(registered_cbrs)); pos++)
    {
        /* there is still a possible race condition - if a module unregisters it's CBR during this function being called.
           while this is unlikely to ever happen (all current modules register their CBRs upon init and not within a CBR,
           this is still something that should be hardened. locks might be a bit too expensive.
           copying every entry to stack also a bit costly, but will cause other side effects.
        */
        if(registered_cbrs[pos].event & event)
        {
            registered_cbrs[pos].cbr(event, registered_cbrs[pos].ctx, hdr);
        }
    }
}

/* helper to write a MLV block into a FILE* and return if successful */
static int32_t mlv_write_hdr(FILE* f, mlv_hdr_t *hdr)
{
    mlv_rec_call_cbr(MLV_REC_EVENT_BLOCK, hdr);

    uint32_t written = FIO_WriteFile(f, hdr, hdr->blockSize);

    return written == hdr->blockSize;
}

/* return details about allocated slot */
void mlv_rec_get_slot_info(int32_t slot, uint32_t *size, void **address)
{
    if(slot < 0 || slot >= total_slot_count)
    {
        *address = NULL;
        *size = 0;
        return;
    }
    
    *address = slots[slot].ptr;
    *size = slots[slot].size;
}

/* this can be called from anywhere to get a free memory slot. must be submitted using mlv_rec_release_slot() */
int32_t mlv_rec_get_free_slot()
{
    int32_t ret = -1;
    
    for (int i = 0; (i < total_slot_count) && (ret == -1); i++)
    {
        uint32_t old_int = cli();
        if (slots[i].status == SLOT_FREE)
        {
            slots[i].status = SLOT_LOCKED;
            ret = i;
        }
        sei(old_int);
    }
    
    return ret;
}

/* mark a previously with mlv_rec_get_free_slot() allocated slot for being reused or written into the file */
void mlv_rec_release_slot(int32_t slot, uint32_t write)
{
    if(slot < 0 || slot >= total_slot_count)
    {
        return;
    }

    if(write)
    {
        uint32_t old_int = cli();
        slots[slot].status = SLOT_FULL;
        slots[slot].is_meta = 1;
        writing_queue[writing_queue_tail] = slot;
        INC_MOD(writing_queue_tail, COUNT(writing_queue));
        sei(old_int);
    }
    else
    {
        slots[slot].status = SLOT_FREE;
    }
}

/* set the timestamp relative to recording start */
void mlv_rec_set_rel_timestamp(mlv_hdr_t *hdr, uint64_t timestamp)
{
    hdr->timestamp = timestamp - mlv_start_timestamp;
}

/* queuing of blocks from other modules */
uint32_t mlv_rec_queue_block(mlv_hdr_t *hdr)
{
    mlv_set_timestamp(hdr, mlv_start_timestamp);
    msg_queue_post(mlv_block_queue, (uint32_t) hdr);
    
    return 1;
}

static inline int pre_recording_buffer_full()
{
    /* fixme: not very accurate with variable frame sizes */
    return 
        raw_recording_state == RAW_PRE_RECORDING &&
        frame_count - pre_record_first_frame >= pre_record_num_frames;
}

static inline int pre_recorded_frames()
{
    return (raw_recording_state == RAW_PRE_RECORDING)
        ? frame_count - pre_record_first_frame
        : 0;
}

static void refresh_cropmarks()
{
    if (lv_dispsize > 1 || raw_rec_should_preview() || !raw_video_enabled)
    {
        reset_movie_cropmarks();
    }
    else
    {
        int x = RAW2BM_X(skip_x);
        int y = RAW2BM_Y(skip_y);
        int w = RAW2BM_DX(res_x);
        int h = RAW2BM_DY(res_y);
        set_movie_cropmarks(x, y, w, h);
    }
}

static int calc_res_y(int res_x, int max_res_y, int num, int den, float squeeze)
{
    int res_y;
    
    if (squeeze != 1.0f)
    {
        /* image should be enlarged vertically in post by a factor equal to "squeeze" */
        res_y = (int)(roundf(res_x * den / num / squeeze) + 1);
    }
    else
    {
        /* assume square pixels */
        res_y = (res_x * den / num + 1);
    }
    
    res_y = MIN(res_y, max_res_y);

    if (OUTPUT_COMPRESSION)
    {
        /* no W*H alignment restrictions in this case */
        /* just make sure res_y is even */
        return res_y & ~1;
    }

    /* res_x * res_y must be modulo 16 bytes */
    switch (MOD(res_x * BPP / 8, 8))
    {
        case 0:     /* res_x is modulo 8 bytes, so res_y must be even */
            return res_y & ~1;

        case 4:     /* res_x is modulo 4 bytes, so res_y must be modulo 4 as well */
            return res_y & ~3;
        
        case 2:
        case 6:     /* res_x is modulo 2 bytes, so res_y must be modulo 8 */
            return res_y & ~7;

        default:    /* should be unreachable */
            return res_y & ~15;
    }
}

/* fixme: called from many tasks */
static REQUIRES(LiveViewTask)
void update_cropping_offsets()
{
    /* fixme: left_margin duplicate */
    int left_margin = (raw_info.active_area.x1 + 7) & ~7;
    int top_margin  = (raw_info.active_area.y1 + 1) & ~1;

    int sx = left_margin + (max_res_x - res_x) / 2;
    int sy = top_margin  + (max_res_y - res_y) / 2;

    if (FRAMING_PANNING)
    {
        sx += frame_offset_x;
        sy += frame_offset_y;
    }
    else if (FRAMING_CENTER && lv_dispsize > 1)
    {
        /* try to center the recording window on the YUV frame */
        int delta_x, delta_y;
        int ok = focus_box_get_raw_crop_offset(&delta_x, &delta_y);
        if (ok)
        {
            sx = COERCE(sx - delta_x, raw_info.active_area.x1, raw_info.active_area.x2 - res_x);
            sy = COERCE(sy - delta_y, raw_info.active_area.y1, raw_info.active_area.y2 - res_y);
            /* The window is recorded from the next multiple of 8 columns (process_frame, and cropPosX
             * in the file). With a window as wide as the picture allows - 3840 of 3852 columns in the
             * UHD preset - that could be 8 columns further right than fits, and every frame would end
             * in the two columns of the right border. */
            if (((sx + 7) & ~7) + res_x > raw_info.active_area.x2)
            {
                sx = (raw_info.active_area.x2 - res_x) & ~7;
            }
        }
    }

    skip_x = sx;
    skip_y = sy;
    
    refresh_cropmarks();
    
    /* mv640crop needs this to center the recorded image */
    if (is_movie_mode() && video_mode_resolution == 2 && video_mode_crop)
    {
        skip_x = skip_x + 51;
        skip_y = skip_y - 6;
    }
}

static REQUIRES(settings_sem)
void update_resolution_params()
{
    /* max res X */
    /* make sure we don't get dead pixels from rounding */
    int left_margin  = (raw_info.active_area.x1 + 7) & ~7;   /* ceil rounding to multiple of 8 pixels */
    int right_margin = (raw_info.active_area.x2 + 0) & ~7;   /* floor rounding */
    int max = (right_margin - left_margin);
    
    /* max image width is modulo 2 bytes and 8 pixels */
    /* (EDMAC requires W x H to be modulo 16 bytes) */
    /* (processing tools require W modulo 8 pixels for struct raw_pixblock) */
    
    max_res_x = max;
    
    /* max res Y */
    max_res_y = raw_info.jpeg.height & ~1;

    /* squeeze factor */
    int sampling_x   = raw_capture_info.binning_x + raw_capture_info.skipping_x;
    int sampling_y   = raw_capture_info.binning_y + raw_capture_info.skipping_y;

    squeeze_factor = sampling_y * 1.0 / sampling_x;

    /* res X */
    res_x = MIN(resolution_presets_x[resolution_index_x] + res_x_fine, max_res_x);

    /* res Y */
    int num = aspect_ratio_presets_num[aspect_ratio_index];
    int den = aspect_ratio_presets_den[aspect_ratio_index];
    res_y = calc_res_y(res_x, max_res_y, num, den, squeeze_factor);

    if (!OUTPUT_COMPRESSION)
    {
        /* check EDMAC restrictions (W * H multiple of 16 bytes) */
        ASSERT((res_x * BPP / 8 * res_y) % 16 == 0);
    }

    /* frame size */
    /* should be multiple of 512, so there's no write speed penalty (see http://chdk.setepontos.com/index.php?topic=9970 ; confirmed by benchmarks) */
    /* let's try 64 for EDMAC alignment */
    /* 64 at the front for the VIDF header */
    /* 4 bytes after for checking EDMAC operation */
    int frame_size_padded = (VIDF_HDR_SIZE + (res_x * res_y * BPP/8) + 4 + 511) & ~511;
    
    /* frame size without padding */
    /* must be multiple of 4 */
    frame_size_uncompressed = res_x * res_y * BPP/8;
    ASSERT(frame_size_uncompressed % 4 == 0);
    
    max_frame_size = frame_size_padded;

    if (OUTPUT_COMPRESSION)
    {
        /* assume the compressed output will not exceed uncompressed frame size */
        /* max frame size for the lossless routine also has unusual alignment requirements */
/* is this working with reduced gain presets in crop_rec.c for 100d and eosm? Let´s try it out */
        if ((max_frame_size > 10*1024*1024) || (cam_eos_m || cam_100d))
        {
            /* at very high resolutions, restricting compressed frame size to 85%
             * (relative to uncompressed size) will help allocating more buffers */
            max_frame_size = (max_frame_size / 100 * 85) & ~4095;
        }
        else
        {
            max_frame_size &= ~4095;
        }

        /* version 25 (lossless_test.h, frame_mem): the test module's size of a frame memory. A 12-bit frame of the
           test takes 6.2 to 7.1 MiB, the memory above 11.8 (85 pct of a 14-bit frame): with 7,499,776 bytes the
           same memory gives 22 frame memories instead of 10 (handover/EXPERIMENTS.md E91). Only smaller than the
           recorder's own; while it is used, no test compressions while idle (measure_compression_ratio): a 14-bit
           frame would not fit. */
        v25_mem_on = 0;
        {
            struct lossless_test * lt25 = lossless_test5_get();
            uint32_t fm = lt25 ? lt25->frame_mem : 0;
            if (fm >= 4 * 1024 * 1024 && (fm & 4095) == 0 && (int) fm < max_frame_size)
            {
                max_frame_size = (int) fm;
                v25_mem_on = 1;
            }
        }
    }

    update_cropping_offsets();
}

static char* guess_aspect_ratio(int res_x, int res_y)
{
    static char msg[20];
    int best_num = 0;
    int best_den = 0;
    float ratio = (float)res_x / res_y;
    float minerr = 100;
    /* common ratios that are expressed as integer numbers, e.g. 3:2, 16:9, but not 2.35:1 */
    static int common_ratios_x[] = {1, 2, 3, 4, 5, 3, 4, 16, 5, 5};
    static int common_ratios_y[] = {1, 1, 1, 1, 1, 2, 3, 9,  4, 3};
    for (int i = 0; i < COUNT(common_ratios_x); i++)
    {
        int num = common_ratios_x[i];
        int den = common_ratios_y[i];
        float err = ABS((float)num / den - ratio);
        if (err < minerr)
        {
            minerr = err;
            best_num = num;
            best_den = den;
        }
    }
    
    if (minerr < 0.05)
    {
        int h = calc_res_y(res_x, max_res_y, best_num, best_den, squeeze_factor);
        /* if the difference is 1 pixel, consider it exact */
        char* qualifier = ABS(h - res_y) > 1 ? "almost " : "";
        snprintf(msg, sizeof(msg), "%s%d:%d", qualifier, best_num, best_den);
    }
    else if (ratio > 1)
    {
        int r = (int)roundf(ratio * 100);
        /* is it 2.35:1 or 2.353:1? */
        int h = calc_res_y(res_x, max_res_y, r, 100, squeeze_factor);
        char* qualifier = ABS(h - res_y) > 1 ? "almost " : "";
        if (r%100) snprintf(msg, sizeof(msg), "%s%d.%02d:1", qualifier, r/100, r%100);
    }
    else
    {
        int r = (int)roundf((1/ratio) * 100);
        int h = calc_res_y(res_x, max_res_y, 100, r, squeeze_factor);
        char* qualifier = ABS(h - res_y) > 1 ? "almost " : "";
        if (r%100) snprintf(msg, sizeof(msg), "%s1:%d.%02d", qualifier, r/100, r%100);
    }
    return msg;
}

static int count_free_slots()
{
    int free_slots = 0;
    for (int i = 0; i < total_slot_count; i++)
        if (slots[i].status == SLOT_FREE)
            free_slots++;
    return free_slots;
}

static int get_estimated_compression_ratio()
{
    if (OUTPUT_COMPRESSION == 0)
    {
        /* no compression (100%) */
        return 100;
    }

    if (measured_compression_ratio)
    {
        /* we have a measurement from a recent frame */
        return measured_compression_ratio;
    }

    /* reasonable defaults */
    switch (output_format)
    {
        case OUTPUT_14BIT_LOSSLESS:
            return 60;
        case OUTPUT_12BIT_LOSSLESS:
            return 52;
        default:
            /* handle possible overflows from old config */
            output_format = OUTPUT_AUTO_BIT_LOSSLESS;
            return 50;
    }
    
    /* should be unreachable */
    ASSERT(0);
    return 0;
}

static int predict_frames(int write_speed, int available_slots)
{
    int fps = sensor_fps_x1000();
    int avg_frame_size = (OUTPUT_COMPRESSION)
         ? frame_size_uncompressed / 100 * get_estimated_compression_ratio()
         : max_frame_size;
    int capture_speed = avg_frame_size / 1000 * fps;
    int buffer_fill_speed = capture_speed - write_speed;

    if (buffer_fill_speed <= 0)
        return INT_MAX;
    
    float buffer_fill_time = available_slots * avg_frame_size / (float) buffer_fill_speed;
    int frames = buffer_fill_time * fps / 1000;
    return frames;
}

/* how many frames can we record with current settings, without dropping? */
static char* guess_how_many_frames()
{
    if (!measured_write_speed) return "";

    /* assume some variation around the measured value */
    int write_speed    = measured_write_speed * 1024 / 100 * 1024;
    int write_speed_lo = measured_write_speed * 1024 / 100 * 1024 / 100 * 95;
    int write_speed_hi = measured_write_speed * 1024 / 100 * 1024 / 100 * 105;

    int f_lo = predict_frames(write_speed_lo / 100 * 97, valid_slot_count);
    int f_hi = predict_frames(write_speed_hi / 100 * 97, valid_slot_count);
    
    static char msg[50];
    if (f_lo < 5000)
    {
        f_hi = MIN(f_hi, 10000);
        write_speed = (write_speed * 10 + 512 * 1024) / (1024 * 1024);
        if (f_lo != f_hi)
            snprintf(msg, sizeof(msg), "Expect %d-%d frames at %d.%dMB/s.", f_lo, f_hi, write_speed / 10, write_speed % 10);
        else
            snprintf(msg, sizeof(msg), "Expect around %d frames at %d.%dMB/s.", f_lo, write_speed / 10, write_speed % 10);
    }
    else
    {
        snprintf(msg, sizeof(msg), "Continuous recording OK.");
    }
    
    return msg;
}

static MENU_UPDATE_FUNC(write_speed_update)
{
    int fps = sensor_fps_x1000();
    int speed = (res_x * res_y * BPP/8 / 1024) * fps / 1024
        * get_estimated_compression_ratio() / 100 / 10;
    int ok = speed < measured_write_speed;
    speed /= 10;

    if (max_frame_size % 512)
    {
        MENU_SET_WARNING(MENU_WARN_ADVICE, "Frame size not multiple of 512 bytes!");
    }
    else
    {
        char compress[8];
        snprintf(compress, sizeof(compress),
            OUTPUT_COMPRESSION ? " (%d%%)" : "",
            get_estimated_compression_ratio(), 0
        );
        MENU_SET_WARNING(ok ? MENU_WARN_INFO : MENU_WARN_ADVICE, 
            "%d.%d MB/s, %dx%s, %d.%03dp%s. %s",
            speed/10, speed%10,
            valid_slot_count, format_memory_size(max_frame_size),
            fps/1000, fps%1000,
            compress, guess_how_many_frames()
        );
    }
}

static MENU_SELECT_FUNC(card_spanning_toggle)
{
    if (!RAW_IS_IDLE)
    {
        return;
    }

    if (!is_dir("A:/") || !is_dir("B:/"))
    {
        card_spanning = 0;
        return;
    }

    menu_numeric_toggle(&card_spanning, delta, 0, 1);
}

static MENU_UPDATE_FUNC(card_spanning_update)
{
    if (!RAW_IS_IDLE)
    {
        MENU_SET_WARNING(MENU_WARN_NOT_WORKING, "Stop recording before changing card spanning.");
    }
    else if (!is_dir("A:/") || !is_dir("B:/"))
    {
        MENU_SET_WARNING(MENU_WARN_NOT_WORKING, "Both CF and SD cards are required.");
    }
}

/* for lossless compression: on recording start/stop, in standby
 * we configure this in standby to estimate compression ratio
 * when BPP_D is 14, it will restore default settings */
static REQUIRES(settings_sem)
void setup_bit_depth_digital_gain(int force_off)
{
    static int prev_bpp_d = 0;
    int bpp_d = BPP_D;

    if (RAW_IS_IDLE && (lv_dispsize == 10 || get_halfshutter_pressed()))
    {
        /* undo bit depth setup while focusing */
        bpp_d = 14;
    }

    if (force_off)
    {
        bpp_d = 14;
    }

    if (bpp_d != prev_bpp_d)
    {
        int div = 1 << (14 - bpp_d);
        raw_lv_request_digital_gain(bpp_d == 14 ? 0 : 4096 / div);
        wait_lv_frames(2);
        prev_bpp_d = bpp_d;
    }
}

/* called when starting to record */
static REQUIRES(settings_sem)
void setup_bit_depth()
{
    raw_lv_request_bpp(BPP);
    setup_bit_depth_digital_gain(0);
}

/* called when recording ends, or when raw video is turned off */
static REQUIRES(settings_sem)
void restore_bit_depth()
{
    raw_lv_request_bpp(14);
    setup_bit_depth_digital_gain(1);
}

static void free_slot(int slot_index);  /* version 24.4 */

static void measure_compression_ratio()
{
    ASSERT(RAW_IS_IDLE);

    /* compress the current frame to estimate the ratio */
    /* assume we have at least one valid slot */
    /* note: we have the shooting memory pre-allocated while idle */
    if (valid_slot_count == 0)
    {
        /* no valid buffers yet? */
    return; 
    }
    
    ASSERT(slots[0].ptr);
    ASSERT(fullsize_buffers[0]);

    slots[0].status = SLOT_CAPTURING;

    msg_queue_post(compress_mq, INT_MAX);
    msg_queue_post(compress_mq, 1 << 16);
    msg_queue_post(compress_mq, INT_MIN);

    /* compression ratio will be updated in compress_task */
    while (slots[0].status == SLOT_CAPTURING)
    {
        msleep(10);
    }

    {
        /* version 24.4: that frame is nobody's. Its memory stayed "full" for good: nothing set it free, and the
           memories are not laid out anew while the configuration stays (setup_buffers), so no clip could use it
           (camera, 2026-12-06: 9 of the 10 frame memories took part in the clips). Free again. Nothing is shrunk
           while idle, so it has its whole size; if a recording began meanwhile and it was shrunk, the recorder's
           own routine puts the pieces together. */
        struct lossless_test * lt244 = lossless_test5_get();
        uint32_t old244 = cli();
        int full244 = (slots[0].status == SLOT_FULL);
        int whole244 = (slots[0].size == max_frame_size);
        if (full244 && whole244)
        {
            slots[0].status = SLOT_FREE;
        }
        sei(old244);
        if (full244 && !whole244)
        {
            free_slot(0);
        }
        if (full244 && lt244)
        {
            lt244->slot0_freed++;
        }
    }

    /* fixme: may not succeed from the first try (allow some retries) */
    //ASSERT(measured_compression_ratio);
}

static int setup_buffers();

static EXCLUDES(settings_sem)
void refresh_raw_settings(int force)
{

    /* if (!lv) return; */
    
    if (!RAW_IS_IDLE) return; 

    take_semaphore(settings_sem, 0);

    /* if we got the semaphore before raw_rec_task started, all fine */
    /* if we got it afterwards, RAW_IS_IDLE is no longer true => stop */
    /* raw_rec_task is unable to change the state while we have the semaphore */

    if (!RAW_IS_IDLE) goto end;

    /* autodetect the resolution (update 4 times per second) */
    static int aux = INT_MIN;
    static int aux2 = INT_MIN;
    if (force || should_run_polling_action(250, &aux))
    {
        if (raw_update_params())
        {
            update_resolution_params();
            setup_buffers();
            setup_bit_depth_digital_gain(0);

            /* update compression ratio once every 2 seconds */
            /* version 25: not with the test module's smaller frame memories (v25_mem_on): a 14-bit frame would not fit */
            if (OUTPUT_COMPRESSION && compress_mq && should_run_polling_action(2000, &aux2) && !v25_mem_on)
            {
        measure_compression_ratio(); 
            }
        }
    }

end:
    give_semaphore(settings_sem);
}

static int calc_crop_factor()
{
    int sensor_res_x = raw_capture_info.sensor_res_x;
    int camera_crop  = raw_capture_info.sensor_crop;
    int sampling_x   = raw_capture_info.binning_x + raw_capture_info.skipping_x;

    if (res_x == 0) return 0;
    return camera_crop * (sensor_res_x / sampling_x) / res_x;
}

static MENU_UPDATE_FUNC(raw_main_update)
{
    // reset_movie_cropmarks if raw_rec is disabled
    refresh_cropmarks();
    
    if (!raw_video_enabled) return;
    
    refresh_raw_settings(0);

    if (!RAW_IS_IDLE)
    {
        MENU_SET_VALUE(RAW_IS_RECORDING ? "Recording..." : RAW_IS_PREPARING ? "Starting..." : RAW_IS_FINISHING ? "Stopping..." : "err");
        MENU_SET_ICON(MNI_RECORD, 0);
    }
    else
    {
        MENU_SET_VALUE("ON, %dx%d", res_x, res_y);
        int crop_factor = calc_crop_factor();
/* exclude eosm. Too many inconsistencies due to crop_rec preset */
        if (crop_factor && !cam_eos_m) MENU_SET_RINFO("%s%d.%02dx", FMT_FIXEDPOINT2( crop_factor ));
    }

    write_speed_update(entry, info);
}

static MENU_UPDATE_FUNC(aspect_ratio_update_info)
{
    if (squeeze_factor == 1.0f)
    {
        char* ratio = guess_aspect_ratio(res_x, res_y);
        MENU_SET_HELP("%dx%d (%s).", res_x, res_y, ratio);

        if (!streq(ratio, info->value))
        {
            /* aspect ratio different from requested value? */
            MENU_SET_RINFO("%s", ratio);
        }
    }
    else
    {
        int num = aspect_ratio_presets_num[aspect_ratio_index];
        int den = aspect_ratio_presets_den[aspect_ratio_index];
        int sq100 = (int)roundf(squeeze_factor*100);
        int res_y_corrected = calc_res_y(res_x, max_res_y*squeeze_factor, num, den, 1.0f);
        MENU_SET_HELP("%dx%d. Stretch by %s%d.%02dx to get %dx%d (%s) in post.", res_x, res_y, FMT_FIXEDPOINT2(sq100), res_x, res_y_corrected, aspect_ratio_choices[aspect_ratio_index]);
    }
}

static MENU_UPDATE_FUNC(resolution_update)
{
    if (!raw_video_enabled || !lv)
    {
        MENU_SET_WARNING(MENU_WARN_NOT_WORKING, "Enable RAW video first.");
        MENU_SET_VALUE("N/A");
        return;
    }
    
    refresh_raw_settings(1);

    MENU_SET_VALUE("%dx%d", res_x, res_y);
    int crop_factor = calc_crop_factor();
/* exclude eosm. Too many inconsistencies due to crop_rec preset */
    if (crop_factor && !cam_eos_m) MENU_SET_RINFO("%s%d.%02dx", FMT_FIXEDPOINT2( crop_factor ));

    int selected_x = resolution_presets_x[resolution_index_x] + res_x_fine;
    
    if (selected_x > max_res_x)
    {
        MENU_SET_HELP("%d is not possible in current video mode (max %d).", selected_x, max_res_x);
    }
    else
    {
        aspect_ratio_update_info(entry, info);
    }

    write_speed_update(entry, info);
    
    if (!get_menu_edit_mode())
    {
        int len = strlen(info->help);
        if (len < 20)
        {
            snprintf(info->help + len, MENU_MAX_HELP_LEN - len,
                " Fine-tune with LEFT/RIGHT or top scrollwheel."
            );
        }
    }
}

static MENU_SELECT_FUNC(resolution_change_fine_value)
{
    if (!raw_video_enabled || !lv)
    {
        return;
    }
    
    if (get_menu_edit_mode()) {
        /* pickbox: select a preset */
        resolution_index_x = COERCE(resolution_index_x + delta, 0, COUNT(resolution_presets_x) - 1);
        res_x_fine = 0;
        return;
    }
    
    /* fine-tune resolution in small increments */
    int cur_res = ((resolution_presets_x[resolution_index_x] + res_x_fine) + 15) & ~15;
    cur_res = COERCE(cur_res + delta * 16, resolution_presets_x[0], max_res_x); 

    /* select the closest preset */
    int max_delta = INT_MAX;
    for (int i = 0; i < COUNT(resolution_presets_x); i++)
    {
        int preset_res = resolution_presets_x[i];
        int delta = MAX(cur_res * 1024 / preset_res, preset_res * 1024 / cur_res);
        if (delta < max_delta)
        {
            resolution_index_x = i;
            max_delta = delta;
        }
    }
    res_x_fine = cur_res - resolution_presets_x[resolution_index_x];
}

static MENU_UPDATE_FUNC(aspect_ratio_update)
{
    if (!raw_video_enabled || !lv)
    {
        MENU_SET_WARNING(MENU_WARN_NOT_WORKING, "Enable RAW video first.");
        MENU_SET_VALUE("N/A");
        return;
    }
    
    refresh_raw_settings(0);

    int num = aspect_ratio_presets_num[aspect_ratio_index];
    int den = aspect_ratio_presets_den[aspect_ratio_index];
    int selected_y = calc_res_y(res_x, max_res_y, num, den, squeeze_factor);
    
    if (selected_y > max_res_y + 2)
    {
        char* ratio = guess_aspect_ratio(res_x, res_y * squeeze_factor);
        MENU_SET_VALUE(ratio);
        MENU_SET_HELP("Could not get %s. Max vertical resolution: %d.", aspect_ratio_choices[aspect_ratio_index], res_y);
    }
    else
    {
        aspect_ratio_update_info(entry, info);
    }
    write_speed_update(entry, info);
}

static MENU_UPDATE_FUNC(output_format_update)
{
    refresh_raw_settings(0);

    switch (output_format)
    {
        case OUTPUT_14BIT_NATIVE:
            break;
        case OUTPUT_12BIT_UNCOMPRESSED:
            MENU_SET_RINFO("85%%");
            break;
        case OUTPUT_10BIT_UNCOMPRESSED:
            MENU_SET_RINFO("70%%");
            break;
        default:
            MENU_SET_RINFO("~%d%%", get_estimated_compression_ratio());
            break;
    }

    if (output_format > OUTPUT_14BIT_LOSSLESS)
    {
        MENU_SET_VALUE("%d-bit lossless", BPP_D);

        if (!raw_digital_gain_ok())
        {
            MENU_SET_WARNING(MENU_WARN_NOT_WORKING, "Lossless 8...12-bit not working in video modes with increased resolution.");
        }
    }
}

static int pre_record_calc_max_frames(int slot_count)
{
    /* reserve at least 10 frames for buffering 
     * but no more than half of available RAM */
    int max_frames = MAX(slot_count / 2, slot_count - 10);

    /* if resolution is very high, reserve more, to avoid running out of steam */
    /* heuristic: reserve enough to get 500 frames with 90% of the measured write speed */
    /* but not more than half of available memory */
    int assumed_write_speed = measured_write_speed  * 1024 / 100 * 1024 * 9 / 10;
    while (max_frames > slot_count / 2 &&
        predict_frames(assumed_write_speed, slot_count - max_frames) < 500)
    {
        max_frames--;
    }

    /* if we only have to save the pre-recorded frames,
     * we can simply use the entire buffer for pre-recording
     * (one frame is required for capturing)
     */
    if (rec_trigger == REC_TRIGGER_HALFSHUTTER_PRE_ONLY)
    {
        max_frames = slot_count - 1;
    }

    ASSERT(max_frames > 0);
    return max_frames;
}

static int pre_record_calc_num_frames(int slot_count, int max_frames)
{
    int requested_seconds = pre_record;
    int requested_frames = (requested_seconds * sensor_fps_x1000() + 500) / 1000;
    return COERCE(requested_frames, 1, max_frames);
}

static MENU_UPDATE_FUNC(pre_recording_update)
{
    MENU_SET_VALUE(
        pre_record ? "%d second%s" : "OFF",
        pre_record, pre_record == 1 ? "" : "s"
    );

    if (rec_trigger == REC_TRIGGER_HALFSHUTTER_PRE_ONLY && !pre_record)
    {
        MENU_SET_VALUE("1 frame");
        MENU_SET_ENABLED(1);
        MENU_SET_WARNING(MENU_WARN_INFO, "Half-shutter trigger uses pre-recording internally.");
    }

    int slot_count = valid_slot_count;
    if (slot_count)
    {
        int max_frames = pre_record_calc_max_frames(slot_count);
        int pre_frames = pre_record_calc_num_frames(slot_count, max_frames);
        if (pre_frames == max_frames)
        {
            int fps = sensor_fps_x1000();
            int total_sec = (slot_count * 1000 * 10 + fps/2) / fps;
            int pre_sec   = (pre_frames * 1000 * 10 + fps/2) / fps;
            MENU_SET_RINFO("max %d.%d", pre_sec/10, pre_sec%10);
            MENU_SET_WARNING(
                MENU_WARN_INFO,
                "Using %d.%ds (%d frames) out of %d.%ds (%d frames) for pre-recording.",
                pre_sec/10, pre_sec%10, pre_frames,
                total_sec/10, total_sec%10, slot_count
            );
        }
    }
}

static MENU_UPDATE_FUNC(framed_preview_engine_update)
{
    set_framed_preview_param(FRAMED_PREVIEW_PARAM__ENGINE, framed_preview_engine);
}

static MENU_UPDATE_FUNC(framed_preview_idle_style_update)
{
    set_framed_preview_param(FRAMED_PREVIEW_PARAM__IDLE_STYLE, framed_preview_idle_style);
}

static MENU_UPDATE_FUNC(framed_preview_idle_resolution_update)
{
    set_framed_preview_param(FRAMED_PREVIEW_PARAM__IDLE_RESOLUTION, framed_preview_idle_resolution);
}

static MENU_UPDATE_FUNC(framed_preview_recording_style_update)
{
    set_framed_preview_param(FRAMED_PREVIEW_PARAM__RECORDING_STYLE, framed_preview_recording_style);
}

static MENU_UPDATE_FUNC(framed_preview_recording_resolution_update)
{
    set_framed_preview_param(FRAMED_PREVIEW_PARAM__RECORDING_RESOLUTION, framed_preview_recording_resolution);
}

static MENU_UPDATE_FUNC(framed_preview_timing_update)
{
    set_framed_preview_param(FRAMED_PREVIEW_PARAM__TIMING, framed_preview_timing);
}

static MENU_UPDATE_FUNC(framed_preview_statistics_update)
{
    set_framed_preview_param(FRAMED_PREVIEW_PARAM__STATISTICS, framed_preview_statistics);
}

static MENU_UPDATE_FUNC(h264_proxy_update)
{
    if (h264_proxy_menu)
    {
        if (lv_dispsize == 5)
        {
            MENU_SET_WARNING(MENU_WARN_NOT_WORKING, "Not compatible with x5 zoom.");
        }

        /* fixme: duplicate code */
        int default_width  = 2080;
        int default_height = video_mode_fps <= 30 ? 2080 : 692;

        if (raw_info.width > default_width)
        {
            MENU_SET_WARNING(MENU_WARN_NOT_WORKING, "Not working in video modes with broken preview.");
        }

        if (raw_info.height > default_height)
        {
            MENU_SET_WARNING(MENU_WARN_ADVICE, "Framing in H.264 is not accurate in modes with higher vertical resolution.");
        }

        if (get_shooting_card()->drive_letter[0] == 'A')
        {
            MENU_SET_WARNING(MENU_WARN_ADVICE, "For best performance, record H.264 on SD. RAW is always saved on CF.");
        }
    }
}

static inline int use_h264_proxy()
{
    if (!h264_proxy_menu)
    {
        return 0;
    }

    if (lv_dispsize == 5)
    {
        return 0;
    }

    int default_width  = 2080;
    if (raw_info.width > default_width)
    {
        return 0;
    }

    /* no known contraindications */
    return 1;
}

static void * alloc_fullsize_buffer(struct memSuite * mem_suite, int fullres_buf_size)
{
    void * best_buffer = 0;
    int min_wasted_space = INT_MAX;

    if(mem_suite)
    {
        /* use all chunks larger than max_frame_size for recording */
        struct memChunk * chunk = GetFirstChunkFromSuite(mem_suite);
        while(chunk)
        {
            int size = GetSizeOfMemoryChunk(chunk);
            intptr_t ptr = (intptr_t) GetMemoryAddressOfMemoryChunk(chunk);

            /* pick the buffer with the least amount of wasted space */
            if (size >= fullres_buf_size)
            {
                int wasted = (size - fullres_buf_size - 64) % max_frame_size;
                if (wasted < min_wasted_space)
                {
                    /* found a better one */ 
                    best_buffer = (void *) ptr;
                    min_wasted_space = wasted;
                }
            }

            /* next chunk */
            chunk = GetNextMemoryChunk(mem_suite, chunk);
        }
    }

    if (best_buffer)
    {
        printf("Using double-buffering (frame size %s", format_memory_size(max_frame_size));
        printf(", wasted %s).\n", format_memory_size(min_wasted_space));
    }

    return best_buffer;
}

/* reserved slot entries added per full-size slot in each group (see allocate_frame_slots) */
static GUARDED_BY(settings_sem) int reserved_slots_per_frame = 1;

static REQUIRES(settings_sem)
void add_reserved_slots(void * ptr, int n)
{
    /* each group has some additional (empty) slots,
     * to be used when frames are compressed
     * (we don't know the compressed size in advance,
     * so we'll resize them on the fly) */
    for (int i = 0; i < n && total_slot_count < COUNT(slots); i++)
    {
        slots[total_slot_count].ptr = ptr;
        slots[total_slot_count].size = 0;
        slots[total_slot_count].pad_size = 0;
        slots[total_slot_count].is_meta = 0;
        slots[total_slot_count].status = SLOT_RESERVED;
        total_slot_count++;
    }
}

static REQUIRES(settings_sem)
int add_mem_suite(struct memSuite * mem_suite, int chunk_index, int max_frame_size, int fullres_buf_size)
{
    if(mem_suite)
    {
        /* use all chunks larger than max_frame_size for recording */
        struct memChunk * chunk = GetFirstChunkFromSuite(mem_suite);
        while(chunk)
        {
            int size = GetSizeOfMemoryChunk(chunk);
            intptr_t ptr = (intptr_t) GetMemoryAddressOfMemoryChunk(chunk);

            /* already used for a full-size buffer? */
            if ((void*)ptr == fullsize_buffers[0])
            {
                ptr += fullres_buf_size;
                size -= fullres_buf_size;
                printf("%x: %s after full-res buffer.\n", ptr, format_memory_size(size));
            }

            /* align pointer at 64 bytes */
            intptr_t ptr_raw = ptr;
            ptr   = (ptr + 63) & ~63;
            size -= (ptr - ptr_raw);

            /* fit as many frames as we can */
            int group_size = 0;
            while (size >= max_frame_size && total_slot_count < COUNT(slots))
            {
                slots[total_slot_count].ptr = (void*) ptr;
                slots[total_slot_count].status = SLOT_FREE;
                slots[total_slot_count].size = max_frame_size;
                slots[total_slot_count].pad_size = 0;
                slots[total_slot_count].is_meta = 0;    /* may be left over from the previous clip */

                /* fixme: duplicate code (shrink_slot, frame_size_uncompressed etc) */
                slots[total_slot_count].payload_size = 
                    (OUTPUT_COMPRESSION) ? max_frame_size - VIDF_HDR_SIZE - 4
                                         : frame_size_uncompressed ;
                int checked_size = (slots[total_slot_count].payload_size + VIDF_HDR_SIZE + 4 + 511) & ~511;
                ASSERT(checked_size == slots[total_slot_count].size);

                ptr += max_frame_size;
                size -= max_frame_size;
                group_size += max_frame_size;
                total_slot_count++;
                valid_slot_count++;
                //printf("slot #%d: %x\n", total_slot_count, ptr);

                /* split the group at 32M-512K */
                /* (after this number, write speed decreases) */
                /* (CFDMA can write up to FFFF sectors at once) */
                /* (FFFE just in case) */
                if (group_size + max_frame_size > 0xFFFE * 512)
                {
                    /* insert a small gap to split the group here */
                    add_reserved_slots((void*)ptr, group_size / max_frame_size * reserved_slots_per_frame);
                    ptr += 64;
                    size -= 64;
                    group_size = 0;
                }
            }
        
            add_reserved_slots((void*)ptr, group_size / max_frame_size * reserved_slots_per_frame);

            /* next chunk */
            chunk = GetNextMemoryChunk(mem_suite, chunk);
        }
    }
    
    return chunk_index;
}

/* lay out frame slots in both memory suites; returns the number of full-size slots */
static REQUIRES(settings_sem)
int allocate_frame_slots(int fullres_buf_size, int reserved_per_frame)
{
    total_slot_count = 0;
    valid_slot_count = 0;
    reserved_slots_per_frame = reserved_per_frame;

    int chunk_index = 0;
    chunk_index = add_mem_suite(shoot_mem_suite, chunk_index, max_frame_size, fullres_buf_size);
    printf("%d slots from shoot_malloc.\n", valid_slot_count);
    chunk_index = add_mem_suite(srm_mem_suite, chunk_index, max_frame_size, fullres_buf_size);

    return valid_slot_count;
}

static REQUIRES(settings_sem)
void free_buffers()
{
    /* invalidate current buffers */
    configured_max_frame_size = 0;
    configured_fullres_buf_size = 0;
    configured_pre_recording_settings = 0;
    total_slot_count = 0;
    valid_slot_count = 0;
    full_slot_count = 0;

    /* this buffer is allocated from one of the suites -> nothing to do */
    fullsize_buffers[0] = 0;

    if (fullsize_buffers[1] && raw_info.buffer)
    {
        ASSERT(fullsize_buffers[1] == UNCACHEABLE(raw_info.buffer));
    }
    fullsize_buffers[1] = 0;

    if (shoot_mem_suite)
    {
        shoot_free_suite(shoot_mem_suite);
        shoot_mem_suite = 0;
    }
    if (srm_mem_suite)
    {
        srm_free_suite(srm_mem_suite);
        srm_mem_suite = 0;
    }
}

#define SHOOT_SPARE_243 (2 * 1024 * 1024)       /* version 24.3: shooting memory the recorder leaves */
static REQUIRES(settings_sem)
void realloc_buffers()
{
    /* reallocate all memory from Canon */
    info_led_on();
    free_buffers();

    /* allocate the entire memory, but only use large chunks */
    /* yes, this may be a bit wasteful, but at least it works */
    /* note: full memory allocation is very slow (1-2 seconds) */
    shoot_mem_suite = shoot_malloc_suite(0);
    /* The SRM memory is taken WHILE the whole shooting memory is held, as before: src/exmem.c
       (srm_alloc_internal) keeps the camera's one SRM buffer for us only then; taken after the step below it
       would be thrown away, and with it 3 of the 10 frame memories. */
    srm_mem_suite = use_srm_memory ? srm_malloc_suite(0) : 0;
    if (shoot_mem_suite && shoot_mem_suite->size > 64 * 1024 * 1024)
    {
        /* version 24.3: Magic Lantern's allocator takes the shooting memory for full while somebody holds the
           "whole" allocation (src/exmem.c, _shoot_get_free_space), although 1 to 5 MB of it stay unallocated. The
           display filter's output buffer (691 KB, malloc in src/tweaks.c) then has only the AllocateMemory pool to
           come from, and without that buffer the recorder's live picture is never drawn (camera, 2026-12-06).
           So: the same memory less 2 MB, asked for by its size; the allocator then tries the shooting memory.
           (Camera map of 2026-12-06: 1.78 MB were left free by the whole allocation, so 3.78 MB with this, which
           is inside the 1 to 5 MB the whole allocation itself may leave.) Both callers hold the UI lock. */
        int whole = shoot_mem_suite->size;
        shoot_free_suite(shoot_mem_suite);
        shoot_mem_suite = shoot_malloc_suite(whole - SHOOT_SPARE_243);
        if (!shoot_mem_suite)
        {
            shoot_mem_suite = shoot_malloc_suite(0);    /* as before */
        }
    }
    info_led_off();

    printf("Shoot memory: %s\n", shoot_mem_suite ? format_memory_size(shoot_mem_suite->size) : "N/A");
    printf("SRM memory: %s\n", srm_mem_suite ? format_memory_size(srm_mem_suite->size) : "N/A");
}

/* internal memory management - allocate frame slots and fullsize raw buffers
 * from memory suites already allocated from Canon with realloc_buffers
 * this routine is fast and will get called every time we refresh the raw parameters */
static REQUIRES(settings_sem)
int setup_buffers()
{
    /* allocate memory for double buffering */
    /* (we need a single large contiguous chunk) */

    /* the EDMAC on old models might copy a little more,
     * depending on how the EDMAC size was interpreted back then
     * todo: double-check (for now, allocate a bit more, just in case)
     */
    int fullres_buf_size = raw_info.width * (raw_info.height + 2) * BPP/8;

    int pre_recording_settings = pre_record | (rec_trigger << 8);

    if (configured_max_frame_size == max_frame_size &&
        configured_fullres_buf_size == fullres_buf_size &&
        configured_pre_recording_settings == pre_recording_settings)
    {
        /* current configuration still valid, nothing to do */
        return 2;
    }

    if (!shoot_mem_suite && !srm_mem_suite)
    {
        printf("No memory suites.\n");
        return 0;
    }

    printf("Setting up buffers (frame size %s, ", format_memory_size(max_frame_size));
    printf("fullres size %s)\n", format_memory_size(fullres_buf_size));

    /* discard old full-size buffers */
    fullsize_buffers[0] = fullsize_buffers[1] = 0;

    if (fullres_buf_size > 20 * 1024 * 1024 - 1024 && !OUTPUT_COMPRESSION)
    {
        /* large buffers? assume single-buffering is safe for uncompressed output */
        printf("Using single buffering (check with Show EDMAC).\n");
        fullsize_buffers[0] = UNCACHEABLE(raw_info.buffer);
    }

    /* allocate a full-size buffer, if we haven't one already */
    if (!fullsize_buffers[0])
    {
        printf("Trying double buffering (shoot, full size %s)...\n", format_memory_size(fullres_buf_size));
        fullsize_buffers[0] = alloc_fullsize_buffer(shoot_mem_suite, fullres_buf_size);
    }
    if (!fullsize_buffers[0])
    {
        printf("Trying double buffering (SRM)...\n");
        fullsize_buffers[0] = alloc_fullsize_buffer(srm_mem_suite, fullres_buf_size);
    }
    if (!fullsize_buffers[0])
    {
        /* still unsuccessful? */
        printf("Falling back to single buffering (check with Show EDMAC).\n");
        fullsize_buffers[0] = UNCACHEABLE(raw_info.buffer);
    }

    /* reuse Canon's buffer */
    fullsize_buffers[1] = UNCACHEABLE(raw_info.buffer);

    /* anything wrong? */
    if(fullsize_buffers[0] == 0 || fullsize_buffers[1] == 0)
    {
        /* buffers will be freed by caller in the cleanup section */
        printf("Could not allocate full-size buffers.\n");
        return 0;
    }

    /* allocate frame slots from the two memory suites */
    int full_slots = allocate_frame_slots(fullres_buf_size, 1);

    if (OUTPUT_COMPRESSION && full_slots > 0)
    {
        /* every compressed frame needs its own slot entry; with only one reserved entry
         * per full-size slot, frames compressed below ~45% run out of entries, and the
         * leftover space at the end of each group is lost until recording stops.
         * Use up to 3 reserved entries per full-size slot, as long as they fit in slots[]. */
        int per_frame = MIN(COUNT(slots) / full_slots - 1, 3);
        if (per_frame > 1 && allocate_frame_slots(fullres_buf_size, per_frame) != full_slots)
        {
            /* should not happen; fall back to the original layout */
            allocate_frame_slots(fullres_buf_size, 1);
        }
        printf("Slot entries: %d (%d per frame reserved).\n", total_slot_count, reserved_slots_per_frame);
    }

    /* for mlv_lite_get_status: valid_slot_count grows while compressed frames are in the buffer */
    full_slot_count = valid_slot_count;

    if (0)
    {
        /* keeping SRM allocated will block the half-shutter
         * and may show BUSY on the screen. */
        /* assuming no other task will allocate during recording, 
         * this intentional use-after-free should be fine */
        srm_free_suite(srm_mem_suite);
        srm_mem_suite = 0;
    }

    printf("Allocated %d slots.\n", valid_slot_count);

    /* we need at least 2 slots */
    if (valid_slot_count < 2)
    {
        return 0;
    }

    /* note: rec_trigger is implemented via pre_recording
     * even if pre_record is turned off, we still reuse its state machine
     * for the rec_trigger feature - with an empty pre-recording buffer
     */
    if (pre_record || rec_trigger)
    {
        /* how much should we pre-record? */
        int max_frames = pre_record_calc_max_frames(valid_slot_count);
        pre_record_num_frames = pre_record_calc_num_frames(valid_slot_count, max_frames);
        printf("Pre-rec: %d frames (max %d)\n", pre_record_num_frames, max_frames);
    }

    configured_max_frame_size = max_frame_size;
    {
        /* version 25: what the test module asked for (lossless_test.h, frame_mem) was used, and how many memories */
        struct lossless_test * lt25 = lossless_test5_get();
        if (lt25)
        {
            lt25->frame_mem_now = v25_mem_on ? (uint32_t) max_frame_size : 0;
            lt25->slots_now = (uint32_t) valid_slot_count;
        }
    }
    configured_fullres_buf_size = fullres_buf_size;
    configured_pre_recording_settings = pre_recording_settings;
    return 1;
}

#define BUFFER_DISPLAY_X 30
#define BUFFER_DISPLAY_Y 50

static void show_buffer_status()
{
    if (!liveview_display_idle()) return;
    
    if (show_graph == 1)
    {
        int y = BUFFER_DISPLAY_Y + 50;
        uint32_t chunk_start = (uint32_t) slots[0].ptr;

        for (int i = 0; i < total_slot_count; i++)
        {
            if (i > 0 && slots[i].ptr != slots[i-1].ptr + slots[i-1].size)
            {
                /* new chunk */
                chunk_start = (uint32_t) slots[i].ptr;
                y += 10;
                if (y > 400) return;
            }

            int color = slots[i].status == SLOT_FREE      ? COLOR_GRAY(10) :
                        slots[i].is_meta                  ? COLOR_BLUE :
                        slots[i].status == SLOT_WRITING   ? COLOR_GREEN1 :
                        slots[i].status == SLOT_FULL      ? COLOR_LIGHT_BLUE :
                        slots[i].status == SLOT_RESERVED  ? COLOR_GRAY(50) :
                        slots[i].status == SLOT_LOCKED    ? COLOR_YELLOW :
                                                            COLOR_RED ;

            uint32_t x1 = (uint32_t) slots[i].ptr - chunk_start;
            uint32_t x2 = x1 + slots[i].size;
            x1 = 650 * (x1/1024) / (32*1024) + BUFFER_DISPLAY_X;
            x2 = 650 * (x2/1024) / (32*1024) + BUFFER_DISPLAY_X;
            x1 = COERCE(x1, 0, 720);
            x2 = COERCE(x2, 0, 720);

            for (uint32_t x = x1; x < x2; x++)
            {
                draw_line(x, y, x, y+7, color);
            }
            draw_line(x1, y, x1, y+7, COLOR_BLACK);
            draw_line(x2, y, x2, y+7, COLOR_BLACK);
        }
    }
    else
    {
        int free = count_free_slots();
        int x = frame_count % 720;
        int ymin = 120;
        int ymax = 400;
        int y = ymin + free * (ymax - ymin) / valid_slot_count;
        fill_circle(x, y, 3, COLOR_BLACK);
        static int prev_x = 0;
        static int prev_y = 0;
        if (prev_x && prev_y && prev_x < x)
        {
            draw_line(prev_x, prev_y, x, y, COLOR_BLACK);
        }
        prev_x = x;
        prev_y = y;
        bmp_draw_rect(COLOR_BLACK, 0, ymin, 720, ymax-ymin);

        /* absolute estimation of number of frames, with current write speed */
        int xp = predict_frames(
            measured_write_speed * 1024 / 100 * 1024,
            valid_slot_count
        ) % 720;
        draw_line(xp, ymax, xp, ymin, COLOR_RED);

        /* relative estimation, from now on*/
        int xr = predict_frames(
            measured_write_speed * 1024 / 100 * 1024,
            free
        ) % 720;

        draw_line(x, y, x+xr, ymin, COLOR_YELLOW);
    }
}

static REQUIRES(LiveViewTask)
void panning_update()
{
    if (!FRAMING_PANNING) return;

    int sx = raw_info.active_area.x1 + (max_res_x - res_x) / 2;
    int sy = raw_info.active_area.y1 + (max_res_y - res_y) / 2;

    frame_offset_x = COERCE(
        frame_offset_x + frame_offset_delta_x, 
        raw_info.active_area.x1 - sx,
        raw_info.active_area.x1 + max_res_x - res_x - sx
    );
    
    frame_offset_y = COERCE(
        frame_offset_y + frame_offset_delta_y, 
        raw_info.active_area.y1 - sy,
        raw_info.active_area.y1 + max_res_y - res_y - sy
    );

    update_cropping_offsets();
}

static REQUIRES(ShootTask) EXCLUDES(settings_sem)
void raw_video_enable()
{
    take_semaphore(settings_sem, 0);

    /* toggle the lv_save_raw flag from raw.c */
    raw_lv_request();
    
    msleep(50);

    give_semaphore(settings_sem);
}

static REQUIRES(ShootTask) EXCLUDES(settings_sem)
void raw_video_disable()
{
    take_semaphore(settings_sem, 0);
    restore_bit_depth();
    raw_lv_release();
    give_semaphore(settings_sem);
}

static volatile int raw_lv_requested = 0;      /* version 22: outside the function, for mlv_lite_test_raw_cycle */

static REQUIRES(ShootTask)
void raw_lv_request_update()
{
    if (raw_video_enabled && lv && is_movie_mode())
    {
        if (!raw_lv_requested)
        {
            raw_video_enable();
            raw_lv_requested = 1;
        }
    }
    else if (RAW_IS_IDLE)
    {
        if (raw_lv_requested)
        {
            raw_video_disable();
            raw_lv_requested = 0;
        }
    }
}

/* returns color */
static int update_status(char * buffer, int buffer_size)
{
    /* Calculate the stats */
    int fps = sensor_fps_x1000();  /* FPS x1000 */
    int p = pre_recorded_frames();      /* pre-recorded frames */
    int r = (frame_count - 1 - p);      /* recorded frames */
    int t = (r * 1000) / fps;           /* recorded time - truncated */

    /* estimate how many number of frames we can record from now on */
    int predicted_frames_left = predict_frames(
        measured_write_speed * 1024 / 105 * 1024,
        count_free_slots()
    );

    /* estimate time left */
    int time_left = predicted_frames_left * 1000 / fps;

    /* string length */
    int len = 0;

    if (!buffer_full) 
    {
        /* time display while recording */
        len = snprintf(buffer, buffer_size, "%02d:%02d", t/60, t%60);

        /* special display for pre-recording */
        if (raw_recording_state == RAW_PRE_RECORDING)
        {
            /* display as recorded + pre-recorded (optionally with frames) */
            /* sequence at 7.4 fps: 0.0, 0.1 ... 0.7, 1.0, 1.1 ... 1.6, 2.0, 2.1 ... 2.7, 3.0 ... */
            /* (full seconds considered at 0, 8, 15, 23, 30, 37, 45, 52, 60, 67, 74...) */
            int P = (p * 1000) / fps;
            int R = (r * 1000) / fps;
            int rm = R / 60;
            int rs = R % 60;
            int rf = r - ((rs + rm * 60) * fps + 999) / 1000;
            int ps = P % 60;
            int pf = p - (ps * fps + 999) / 1000;

            /* show decimals? */
            /* recorded time: only for very short times (otherwise it's visual clutter) */
            /* pre-recorded: only when buffer is limited by available memory */
            int rd = rf && R < 5;
            int pd = pf && pre_recording_buffer_full();

            /* build the string */
            len = 0;
            if (1)  len += snprintf(buffer + len, buffer_size - len, "%02d:%02d", rm, rs);
            if (rd) len += snprintf(buffer + len, buffer_size - len, ".%df", rf);
            if (1)  len += snprintf(buffer + len, buffer_size - len, " + %02d", ps);
            if (pd) len += snprintf(buffer + len, buffer_size - len, ".%df", pf);

            /* display in blue */
            return COLOR_BLUE;
        }
        else if (predicted_frames_left > 10000)
        {
            /* assume continuous recording */
            return COLOR_GREEN1;
        }
        else if (RAW_IS_RECORDING)
        {
            if (time_left < 100)
            {
                len += snprintf(buffer + len, buffer_size - len, " ~ %02d", time_left);
            }

            /* warning - recording not continuous */
            return (time_left < 10) ? COLOR_DARK_RED : COLOR_ORANGE;
        }
        else
        {
            /* preparing, finishing */
            return COLOR_YELLOW;
        }
    } 
    else 
    {
        /* recording stopped - show number of frames */ 
        len = snprintf(buffer, buffer_size, "%d frames", frame_count - 1);
        return COLOR_DARK_RED;
    }
}

/* Display recording status in top info bar */
static LVINFO_UPDATE_FUNC(recording_status)
{
    static int aux = 0;
    static int prev_color = 0;
    if (!should_run_polling_action(800, &aux))
    {
        /* don't update much more often than 1 second */
        item->color_bg = prev_color;
        return;
    }

    LVINFO_BUFFER(24);

    if ((indicator_display != INDICATOR_IN_LVINFO) || RAW_IS_IDLE) return;
    if (!measured_write_speed) return;

    prev_color = item->color_bg = update_status(buffer, sizeof(buffer));
}

/* Display the 'Recording...' icon and status */
static REQUIRES(ShootTask)
void show_recording_status()
{
    static int auxrec = INT_MIN;
    int redraw_interval = (show_graph == 2) ? 50 : 1000;
    if (!should_run_polling_action(redraw_interval, &auxrec))
    {
        /* don't update very often */
        return;
    }

    /* update average write speed */
    int speed[MAX_WRITER_THREADS] = {0};
    int idle_percent[MAX_WRITER_THREADS] = {0};
    int num_threads = (card_spanning) ? MAX_WRITER_THREADS : 1;

    if (RAW_IS_RECORDING && !buffer_full)
    {
        measured_write_speed = 0;
        for (int thread = 0; thread < num_threads; ++thread)
        {
            if (writing_time[thread])
            { /* TODO: include SD speed */
                speed[thread] += written_total[thread] * 100 / 1024 / writing_time[thread]; // KiB and msec -> MiB/s x100
                idle_percent[thread] = idle_time[thread] * 100 / (writing_time[thread] + idle_time[thread]);
                measured_write_speed_thread[thread] = speed[thread];
                measured_write_speed += measured_write_speed_thread[thread];
                speed[thread] /= 10;
            }
        }
    }

    /* Determine if we should redraw */
    if (!RAW_IS_IDLE && liveview_display_idle())
    {
        switch (indicator_display)
        {
            case INDICATOR_IN_LVINFO:
                /* If displaying in the info bar, force a refresh */
                lens_display_set_dirty();
                break;

            case INDICATOR_RAW_BUFFER:
                show_buffer_status();
                /* fall-through */
                break;

            case INDICATOR_ON_SCREEN:
            {
                /* Position the Recording Icon */
                int rl_x = 500;
                int rl_y = 40;
                int rl_icon_width=0;

                /* Use the same status as the LVInfo indicator */
                char status[16];
                int rl_color = update_status(status, sizeof(status));
                int len = strlen(status);
                snprintf(status + len, sizeof(status) - len, "               ");

                /* Draw the movie camera icon */
                rl_icon_width = bfnt_draw_char(
                    ICON_ML_MOVIE,
                    rl_x, rl_y,
                    rl_color, NO_BG_ERASE
                );

                /* Display the Status */
                bmp_printf(
                    FONT(FONT_MED, COLOR_WHITE, COLOR_BG_DARK),
                    rl_x+rl_icon_width+5, rl_y+5,
                    status
                );

                /* Additional info over the LVInfo indicator */
                /* (recording speed etc), write a separate line for each card */
                for (int thread = 0; thread < num_threads; ++thread)
                {
                    if (writing_time[thread])
                    {
                        char msg[64];
                        snprintf(msg, sizeof(msg), "%d.%01dMB/s", speed[thread]/10, speed[thread]%10);
                        if (idle_time[thread])
                        {
                            if (idle_percent[thread]) { STR_APPEND(msg, ", %d%% idle", idle_percent[thread]); }
                            else { STR_APPEND(msg,", %dms idle", idle_time[thread]); }
                        }
                        bmp_printf (FONT(FONT_SMALL, COLOR_WHITE, COLOR_BG_DARK), rl_x+rl_icon_width+5, rl_y+5+font_med.height+font_small.height*thread, "%s  ", msg);
                    }
                }
            }
        }
    }
}

static REQUIRES(ShootTask) EXCLUDES(settings_sem)
unsigned int raw_rec_polling_cbr(unsigned int unused)
{
    if (!compress_mq) return 0;

    raw_lv_request_update();

    /* auto-disable raw video in photo mode or outside LiveView */
    int raw_video_active = raw_video_enabled && lv && is_movie_mode();

    /* when Canon state changes, their memory layout may change too
     * reallocate the memory when this happens */
    static int prev_state = -1;
    static int realloc = 0;
    int current_state =
        (raw_video_active   ? 1 : 0) |      /* force realloc when re-enabling */
        (RECORDING_H264     ? 2 : 0) ;      /* this one can be tricky */
      //(lv_dispsize == 1   ? 4 : 0) ;      /* needed? */

    /* changing video mode or picture quality
     * may also require reallocation
     * squeeze everything here (a bit hackish) */
    current_state ^= (pic_quality << 4);
    current_state ^= (video_mode_resolution << 8);
    current_state ^= (video_mode_fps << 16);
    current_state ^= (video_mode_crop << 24);

    if (current_state != prev_state)
    {
        realloc = 1;
    }
    prev_state = current_state;

    /* A start that was refused frees the memory (cleanup of raw_video_rec_task) without any change of the
     * state above: nothing took it again, and the next clip had no frame slots (camera, 2026-12-03).
     * Take it again; not while a test module wants it free; at most once a second. */
    if (raw_video_active && RAW_IS_IDLE && !shoot_mem_suite && !srm_mem_suite && !test_mem_hold)
    {
        static int aux_mem = INT_MIN;
        if (should_run_polling_action(1000, &aux_mem))
        {
            realloc = 1;
        }
    }

    /* caveat: we may get out of LiveView before recording fully stops
     * don't free the resources if the raw video task is still active */
    if (!raw_video_active && RAW_IS_IDLE)
    {
        /* raw video turned off? free any resources we might have got */
        if (shoot_mem_suite || srm_mem_suite)
        {
            gui_uilock(UILOCK_EVERYTHING);
            take_semaphore(settings_sem, 0);
            free_buffers();
            give_semaphore(settings_sem);
            gui_uilock(UILOCK_NONE);
        }
        return 0;
    }

    /* reallocate buffers if needed (only if not recording) */
    if (realloc && (RAW_IS_IDLE || RAW_IS_PREPARING) && gui_state == GUISTATE_IDLE && !test_mem_hold)
    {
        gui_uilock(UILOCK_EVERYTHING);
        take_semaphore(settings_sem, 0);
        realloc_buffers();
        realloc = 0;
        give_semaphore(settings_sem);
        gui_uilock(UILOCK_NONE);
    }

    /* update settings when changing video modes (outside menu) */
    if (RAW_IS_IDLE && !gui_menu_shown())
    {
        refresh_raw_settings(0);
    }
    
    /* update status messages */
    show_recording_status();

    return 0;
}

/* version 14: the test module may ask, for one clip, for what the menu has as "Preview: Frozen LV" (Canon's
   channels that write the LV and HD pictures get no rows), "More hacks: lvface + aewb" and "Global draw: off
   while recording": bits 0, 1 and 3 of lossless_test.bus. Camera, 2026-12-04: the two cards take 127-138 MiB/s
   together and each alone more (CF 96-110), and a copy made by the processor halved both, so what else moves
   data in memory while a clip is recorded is taken away. What was done is noted for the test's log. */
extern uint32_t raw_write_chan;
static int bus14(int bits)
{
    struct lossless_test * lt = lossless_test5_get();
    return lt ? (lt->bus & bits) : 0;
}
static void bus14_note(int bit, int channel)
{
    struct lossless_test * lt = lossless_test5_get();
    if (!lt) return;
    lt->bus_done |= bit;
    if (channel >= 0) lt->bus_chan |= 1u << channel;
}

static void unhack_liveview_vsync(int unused);
static REQUIRES(LiveViewTask)
void FAST hack_liveview_vsync()
{

/* Finding regs
if (get_halfshutter_pressed())
{ 
         NotifyBox(5000, "shamem_read(0xc0f383d4) 0x%x", shamem_read(0xc0f383d4));
 }
else
{
    NotifyBox(5000, "shamem_read(0xc0f383dc) 0x%x", shamem_read(0xc0f383dc));
}
*/
        
    if (RAW_IS_RECORDING && (PREVIEW_HACKED || bus14(1)) && frame_count == 0)
    {
        for (int channel = 0; channel < 32; channel++)
        {
            /* silence out the EDMACs used for HD and LV buffers */
            int pitch = edmac_get_length(channel) & 0xFFFF;
            if ((pitch == vram_lv.pitch || pitch == vram_hd.pitch) && channel != (int) raw_write_chan)
            {
                uint32_t reg = edmac_get_base(channel);
                //printf("Hack %d %x %dx%d\n", channel, reg, shamem_read(reg + 0x10) & 0xFFFF, shamem_read(reg + 0x10) >> 16);
                *(volatile uint32_t *)(reg + 0x10) = shamem_read(reg + 0x10) & 0xFFFF;
                bus14_note(1, channel);
            }
        }
    }
    /* note: we are pausing and resuming LiveView at the end anyway
     * so undoing this hack is no longer needed */
}

int is_more_hacks_selected()
{
    return more_hacks == 0 ? 0 : 1;
}

static int WillSuspendAeWbTask = 0; // flag tells that we are going to suspend AeWb task

int AeWbTask_Disabled()
{
    return WillSuspendAeWbTask;
}

static REQUIRES(RawRecTask)
void hack_liveview(int unhack)
{
    if (kill_gd || bus14(8))
    {
        if (!unhack)
        {
            idle_globaldraw_dis();
            clrscr();
            if (bus14(8)) bus14_note(8, -1);    /* version 15: said in the test's log */
        }
        else
        {
            idle_globaldraw_en();
        }
    }
    if (small_hacks)
    {
        /* disable canon graphics (gains a little speed) */
        static int canon_gui_was_enabled;
        if (!unhack)
        {
            canon_gui_was_enabled = !canon_gui_front_buffer_disabled();
            canon_gui_disable_front_buffer();
        }
        else if (canon_gui_was_enabled)
        {
            canon_gui_enable_front_buffer(0);
            canon_gui_was_enabled = 0;
        }

        /* disable auto exposure and auto white balance */
    if (((cam_eos_m || cam_100d) && small_hacks == 0x1) || (!cam_eos_m && !cam_100d))
    {
        call("aewb_enableaewb", unhack ? 1 : 0);  /* for new cameras */
        call("lv_ae",           unhack ? 1 : 0);  /* for old cameras */
        call("lv_wb",           unhack ? 1 : 0);
    }
        
        /* change dialog refresh timer from 50ms to 8192ms */
        uint32_t dialog_refresh_timer_addr = /* in StartDialogRefreshTimer */
            cam_50d ? 0xffa84e00 :
            cam_5d2 ? 0xffaac640 :
            cam_5d3_113 ? 0xff4acda4 :
            cam_5d3_123 ? 0xFF4B7648 :
            cam_550d ? 0xFF2FE5E4 :
            cam_600d ? 0xFF37AA18 :
            cam_650d ? 0xFF527E38 :
            cam_6d   ? 0xFF52C684 :
            cam_eos_m ? 0xFF539C1C :
            cam_700d ? 0xFF52BB60 :
            cam_7d  ? 0xFF345788 :
            cam_60d ? 0xff36fa3c :
            cam_70d ? 0xFF558FF0 :
            cam_100d ? 0xFF542580 :
            cam_500d ? 0xFF2ABEF8 :
            cam_1100d ? 0xFF373384 :
            /* ... */
            0;
        uint32_t dialog_refresh_timer_orig_instr = 0xe3a00032; /* mov r0, #50 */
        uint32_t dialog_refresh_timer_new_instr  = 0xe3a00a02; /* change to mov r0, #8192 */

        if (dialog_refresh_timer_addr)
        {
            if (!unhack) /* hack */
            {
                int err = patch_instruction(
                    dialog_refresh_timer_addr, dialog_refresh_timer_orig_instr, dialog_refresh_timer_new_instr, 
                    "raw_rec: slow down Canon dialog refresh timer"
                );
                
                if (err)
                {
                    NotifyBox(1000, "Hack error at %x:\nexpected %x, got %x", dialog_refresh_timer_addr, dialog_refresh_timer_orig_instr, *(volatile uint32_t*)dialog_refresh_timer_addr);
                    beep_custom(1000, 2000, 1);
                }
            }
            else /* unhack */
            {
                unpatch_memory(dialog_refresh_timer_addr);
            }
        }
    }
}

static REQUIRES(LiveViewTask) FAST
void hack_liveview_more()
{
    if ((more_hacks || bus14(2)) && shamem_read(0xc0f383d4) != 0x4f0010) /* excludes mcm mode on eosm */
    {
        void (*aewbSuspend)() =
        cam_eos_m ? 0xff2606f4 :
        cam_5d3_113 ? 0xff23bc60 :
        cam_5d3_123 ? 0xff23ff10 :
        0;
        
        void (*lvfaceEnd)() =
        cam_eos_m ? 0xff177ff8 :
        cam_5d3_113 ? 0xff16d77c :
        cam_5d3_123 ? 0xff16e318 :
        0;

        WillSuspendAeWbTask = 1; // we are going to suspend AeWb task (check code around shutter_blanking_idle in crop_rec.c)
        msleep(20);
        
        lvfaceEnd();
        
        if (more_hacks == 2 || bus14(2))
        {
            aewbSuspend();
            bus14_note(2, -1);
        }
    }
    
// Causes freeze on eosm
    if (one_more_hack)
    {
        void (*CartridgeCancel)() =
        cam_eos_m ? 0xffa7e7d8 :
        cam_5d3_113 ? 0xff17fd68 :
        cam_5d3_123 ? 0xff181340 :
        0;
        CartridgeCancel();
        msleep(40);
    }
}

/* version 24.3 (lossless_test.h, sat_spread; lean_view.h, spread24_...): the frame memory for the next capture by
   32 MB block. The camera, 2026-12-06: the two cards write frames captured one after the other, and while both
   read the same 32 MB block of memory the pair is slower (144.5 against 166.6 KiB/ms); with the rule below
   ("keep on rolling") 39 per cent of the captures shared a block with the one before. Any free slot can take a
   capture (a free slot has the full size), so this only chooses another one of them. -1: not asked, or none
   free (the rule below then says the same). */
static uint32_t spread_before[2];           /* the blocks of the memories the last two captures were given */
static int spread_est = 0;                  /* bytes the last compressed frame took in its slot (shrink_slot) */
/* version 24.4 (lossless_test.h, rows_hi): 1 while the compressing task is behind (set by it, read where a
   capture is given its raw rows) */
static volatile int lag244_on = 0;

static NO_THREAD_SAFETY_ANALYSIS
int spread24_pick(void)
{
    struct lossless_test * lt = lossless_test5_get();
    int best = -1, best_score = 4;
    uint32_t best_m = 0, est;
    if (!lt || !lt->sat_spread)
    {
        return -1;
    }
    est = spread_est > 0 ? (uint32_t) spread_est : (uint32_t) max_frame_size / 8 * 5;
    /* the first free slot with the lowest score (lean_view.h, spread24_score); nothing big on the stack: this
       may run in the timer's interrupt */
    for (int i = 0; i < total_slot_count && best_score; i++)
    {
        if (slots[i].status == SLOT_FREE)
        {
            uint32_t lo = (uint32_t) slots[i].ptr;
            uint32_t m = pair24_blocks(lo, lo + est);
            int sc = spread24_score(m, spread_before[0], spread_before[1]);
            if (sc < best_score)
            {
                best = i;
                best_score = sc;
                best_m = m;
            }
        }
    }
    if (best < 0)
    {
        lt->spread_n[3]++;
        return -1;
    }
    spread_before[1] = spread_before[0];
    spread_before[0] = best_m;
    lt->spread_n[best_score > 2 ? 2 : best_score]++;
    return best;
}

int choose_next_capture_slot()
{
    {
        /* version 24.3: by 32 MB block, when the test module asks for it */
        int s243 = spread24_pick();
        if (s243 >= 0)
        {
            force_new_buffer = 0;
            return s243;
        }
    }

    /* keep on rolling? */
    /* O(1) */
    if (
        capture_slot >= 0 && 
        capture_slot + 1 < total_slot_count && 
        slots[capture_slot + 1].ptr == slots[capture_slot].ptr + slots[capture_slot].size && 
        slots[capture_slot + 1].status == SLOT_FREE &&
        !force_new_buffer
       )
        return capture_slot + 1;

    /* choose a new buffer? */
    /* choose the largest contiguous free section */
    /* O(n), n = total_slot_count */
    int len = 0;
    void* prev_ptr = PTR_INVALID;
    int prev_size = 0;
    int best_len = 0;
    int best_index = -1;
    for (int i = 0; i < total_slot_count; i++)
    {
        if (slots[i].status == SLOT_FREE)
        {
            if (slots[i].ptr == prev_ptr + prev_size)
            {
                len++;
                prev_ptr = slots[i].ptr;
                prev_size = slots[i].size;
                if (len > best_len)
                {
                    best_len = len;
                    best_index = i - len + 1;
                }
            }
            else
            {
                len = 1;
                prev_ptr = slots[i].ptr;
                prev_size = slots[i].size;
                if (len > best_len)
                {
                    best_len = len;
                    best_index = i;
                }
            }
        }
        else
        {
            len = 0;
            prev_ptr = PTR_INVALID;
        }
    }

    /* fixme: */
    /* avoid 32MB writes, they are slower (they require two DMA calls) */
    /* go back a few K and the speed is restored */
    //~ best_len = MIN(best_len, (32*1024*1024 - 8192) / max_frame_size);
    
    force_new_buffer = 0;

    return best_index;
}

/* How many of the dif_size bytes released by a shrinking slot can not be taken over
 * by the slots after it? first = the slot right after the shrinking one (free or
 * reserved, and adjacent). The bytes travel down the chain: every free slot is moved
 * back and keeps its full size, until a reserved slot absorbs what is left. If the
 * chain ends at a slot that is in use, the rest has nowhere to go (see shrink_slot).
 * Called with interrupts disabled. */
static NO_THREAD_SAFETY_ANALYSIS
int shrink_excess(int first, int dif_size)
{
    for (int j = first; ; j++)
    {
        int size = slots[j].size + dif_size;

        if (size <= max_frame_size)
        {
            /* absorbed here */
            return 0;
        }

        /* this slot keeps max_frame_size and passes the rest on */
        dif_size = size - max_frame_size;

        int next_linked =
            (j+1 < total_slot_count) &&
            (slots[j+1].status == SLOT_FREE || slots[j+1].status == SLOT_RESERVED) &&
            (slots[j+1].ptr == slots[j].ptr + slots[j].size);

        if (!next_linked)
        {
            return dif_size;
        }
    }
}

static NO_THREAD_SAFETY_ANALYSIS    /* fixme */
void shrink_slot(int slot_index, int new_frame_size)
{
    uint32_t old_int = cli();

    int i = slot_index;

    /* round to 512 multiples for file write speed - see frame_size_padded */
    int new_size = (VIDF_HDR_SIZE + new_frame_size + 4 + 511) & ~511;
    int old_size = slots[i].size;
    int dif_size = old_size - new_size;
    ASSERT(dif_size >= 0);

    //printf("Shrink slot %d from %d to %d.\n", i, old_size, new_size);
    
    if (dif_size ==  0)
    {
        /* same slot size; still remember how much of it is image data
         * (a reused slot keeps the value from its previous frame, and
         * frame_fake_edmac_check would put its marker inside the new one) */
        slots[i].payload_size = new_frame_size;
        sei(old_int);
        return;
    }

    int next_adjacent =
        (i+1 < total_slot_count) &&
        (slots[i+1].ptr == slots[i].ptr + old_size);

    int linked = next_adjacent &&
        (slots[i+1].status == SLOT_FREE || slots[i+1].status == SLOT_RESERVED);

    /* part of dif_size that stays in this slot as an unused tail */
    int keep_size = 0;

    if (slots[i].status == SLOT_CAPTURING)
    {
        /* A frame was just compressed; the rest of its slot (dif_size) goes to the
         * slots after it, so they can hold further frames. That only works while
         * those slots are free or reserved. If the next slot, or one further down
         * the chain, is in use, some or all of these bytes have nowhere to go:
         * - late compression: vsync already started capturing into the next slot,
         *   assuming this one still had full size;
         * - or a slot after it holds an older frame / audio that was not saved yet.
         * Cutting them off would leave a gap that free_slot never reclaims (lost
         * until recording stops). Keep them in this slot instead and remember that
         * its tail is unused: the writers save size - pad_size bytes, and free_slot
         * gets everything back. */
        keep_size = linked ? shrink_excess(i+1, dif_size) : dif_size;

        if (keep_size)
        {
            if (next_adjacent && slots[i+1].status == SLOT_CAPTURING)
            {
                late_compression_count++;
            }
            else
            {
                unshrunk_slot_count++;
            }
        }
    }

    if (slots[i].status == SLOT_CAPTURING)
    {
        spread_est = new_size;          /* version 24.3: what a frame takes (spread24_pick) */
    }
    slots[i].size = new_size + keep_size;
    slots[i].pad_size = keep_size;
    slots[i].payload_size = new_frame_size;
    ((mlv_vidf_hdr_t*)slots[i].ptr)->blockSize = new_size;

    /* only this much is handed over to the next slot */
    dif_size -= keep_size;

    if (linked && dif_size)
    {
        /* adjust the next slot from the same chunk (increase its size) */
        slots[i+1].ptr  -= dif_size;
        slots[i+1].size += dif_size;
        
        /* if it's big enough, mark it as available */
        if (slots[i+1].size >= max_frame_size)
        {
            if (slots[i+1].status == SLOT_RESERVED)
            {
                //printf("Slot %d becomes available (%d >= %d).\n", i, slots[i+1].size, max_frame_size);
                slots[i+1].status = SLOT_FREE;
                valid_slot_count++;
            }
            else
            {
                /* existing free slots will get shifted, without changing their size */
                ASSERT(slots[i+1].size - dif_size == max_frame_size);
                ASSERT(slots[i+1].status == SLOT_FREE);
            }
            shrink_slot(i+1, max_frame_size - VIDF_HDR_SIZE - 4);
            ASSERT(slots[i+1].size == max_frame_size);
        }
    }

    sei(old_int);
}

static NO_THREAD_SAFETY_ANALYSIS    /* fixme */
void free_slot(int slot_index)
{
    /* this is called from both vsync and raw_rec_task */
    uint32_t old_int = cli();

    int i = slot_index;

    slots[i].status = SLOT_RESERVED;
    slots[i].pad_size = 0;
    slots[i].is_meta = 0;       /* otherwise the next frame captured here would be counted as audio */
    valid_slot_count--;

    if (slots[i].size == max_frame_size && !OUTPUT_COMPRESSION)
    {
        slots[i].status = SLOT_FREE;
        valid_slot_count++;
        sei(old_int);
        return;
    }

    /* compressed output: a slot can have full size here as well (audio, or a frame
     * that could not shrink, see shrink_slot). Do not return early in that case:
     * the leftover pieces before and after it (reserved slots) would stay apart
     * until some other slot of this chunk is freed, although together they may be
     * large enough for one more frame. */
    ASSERT(slots[i].size <= max_frame_size);

    /* re-allocate all reserved slots from this chunk to full frames */
    /* the remaining reserved slots will be moved at the end */

    /* find first slot from this chunk */
    while ((i-1 >= 0) &&
           (slots[i-1].status == SLOT_FREE || slots[i-1].status == SLOT_RESERVED) &&
           (slots[i].ptr == slots[i-1].ptr + slots[i-1].size))
    {
        i--;
    }
    int start = i;

    /* find last slot from this chunk */
    i = slot_index;
    while ((i+1 < total_slot_count) &&
           (slots[i+1].status == SLOT_FREE || slots[i+1].status == SLOT_RESERVED) &&
           (slots[i+1].ptr == slots[i].ptr + slots[i].size))
    {
        i++;
    }
    int end = i;

    //printf("Reallocating slots %d...%d.\n", start, end);
    void * start_ptr = slots[start].ptr;
    void * end_ptr = slots[end].ptr + slots[end].size;
    void * ptr = start_ptr;
    for (i = start; i <= end; i++)
    {
        slots[i].ptr = ptr;
        
        if (slots[i].status == SLOT_FREE)
        {
            valid_slot_count--;
        }

        if (ptr + max_frame_size <= end_ptr)
        {
            slots[i].status = SLOT_FREE;
            slots[i].size = max_frame_size;
            valid_slot_count++;
        }
        else
        {
            /* first reserved slot will have non-zero size */
            /* all others 0 */
            slots[i].status = SLOT_RESERVED;
            slots[i].size = end_ptr - ptr;
            ASSERT(slots[i].size < max_frame_size);
        }
        ptr += slots[i].size;
    }

    sei(old_int);
}

static REQUIRES(LiveViewTask)
void FAST pre_record_discard_frame()
{
    /* discard old frames */
    /* also adjust frame_count so all frames start from 1,
     * just like the rest of the code assumes */

    for (int i = 0; i < total_slot_count; i++)
    {
        /* at the moment of this call, there should be no slots in progress */
        ASSERT(slots[i].status != SLOT_CAPTURING);

        /* first frame is "pre_record_first_frame" */
        if (slots[i].status == SLOT_FULL)
        {
            if (slots[i].frame_number == pre_record_first_frame)
            {
                free_slot(i);
                frame_count--;
            }
            else if (slots[i].frame_number > pre_record_first_frame)
            {
                slots[i].frame_number--;
                ((mlv_vidf_hdr_t*)slots[i].ptr)->frameNumber
                    = slots[i].frame_number - 1;
            }
        }
    }
}

static REQUIRES(LiveViewTask)
void FAST pre_record_queue_frames()
{
    /* queue all captured frames for writing */
    /* (they are numbered from 1 to frame_count-1; frame 0 is skipped) */
    /* they are not ordered, which complicates things a bit */
    printf("Pre-rec: queueing frames %d to %d.\n", pre_record_first_frame, frame_count-1);

    int i = 0;
    for (int current_frame = pre_record_first_frame; current_frame < frame_count; current_frame++)
    {
        /* consecutive frames tend to be grouped, 
         * so this loop will not run every time */
        while (slots[i].status != SLOT_FULL || slots[i].frame_number != current_frame)
        {
            INC_MOD(i, total_slot_count);
        }
        
        writing_queue[writing_queue_tail] = i;
        INC_MOD(writing_queue_tail, COUNT(writing_queue));
        INC_MOD(i, total_slot_count);
    }
}

static REQUIRES(LiveViewTask)
void pre_record_discard_frame_if_no_free_slots()
{
    for (int i = 0; i < total_slot_count; i++)
    {
        if (slots[i].status == SLOT_FREE)
        {
            return;
        }
    }

    pre_record_discard_frame();
}

static REQUIRES(LiveViewTask)
void FAST pre_record_vsync_step()
{
    if (raw_recording_state == RAW_RECORDING)
    {
        if (!pre_record_triggered)
        {
            /* return to pre-recording state */
            pre_record_first_frame = frame_count;
            raw_recording_state = RAW_PRE_RECORDING;
            printf("Pre-rec: back to pre-recording (frame %d).\n", pre_record_first_frame);
            /* fall through the next block */
        }
    }

    if (raw_recording_state == RAW_PRE_RECORDING)
    {
        ASSERT(pre_record_num_frames);

        if (!pre_record_first_frame)
        {
            /* start pre-recording (first attempt) */
            pre_record_first_frame = frame_count;
            printf("Pre-rec: starting from frame %d.\n", pre_record_first_frame);
        }

        if (pre_record_triggered)
        {
            /* make sure we have a free slot, no matter what */
            pre_record_discard_frame_if_no_free_slots();

            pre_record_queue_frames();
    
            if (rec_trigger != REC_TRIGGER_HALFSHUTTER_PRE_ONLY)
            {
                /* done, from now on we can just record normally */
                raw_recording_state = RAW_RECORDING;
            }
            else
            {
                /* do not resume recording; just start a new pre-recording "session" */
                /* trick to allow reusing all frames for pre-recording */
                pre_record_triggered = 0;
                pre_record_first_frame = frame_count;
            }
        }
        else if (pre_recording_buffer_full())
        {
            pre_record_discard_frame();
        }
    }
}

#define FRAME_SENTINEL 0xA5A5A5A5 /* for double-checking EDMAC operations */

static REQUIRES(LiveViewTask)
void frame_add_checks(int slot_index)
{
    ASSERT(slots[slot_index].ptr);
    void* ptr = slots[slot_index].ptr + VIDF_HDR_SIZE;
    uint32_t edmac_size = (slots[slot_index].payload_size + 3) & ~3;
    uint32_t* frame_end = ptr + edmac_size - 4;
    uint32_t* after_frame = ptr + edmac_size;
    uint32_t* last_valid = slots[slot_index].ptr + slots[slot_index].size - 4;
    ASSERT(after_frame <= last_valid);
    *(volatile uint32_t*) frame_end = FRAME_SENTINEL; /* this will be overwritten by EDMAC */
    *(volatile uint32_t*) after_frame = FRAME_SENTINEL; /* this shalt not be overwritten */
}

static void frame_fake_edmac_check(int slot_index)
{
    ASSERT(slots[slot_index].ptr);
    void* ptr = slots[slot_index].ptr + VIDF_HDR_SIZE;
    uint32_t edmac_size = (slots[slot_index].payload_size + 3) & ~3;
    uint32_t* after_frame = ptr + edmac_size;
    *(volatile uint32_t*) after_frame = FRAME_SENTINEL;
}

static REQUIRES(RawRecTask)
int frame_check_saved(int slot_index)
{
    ASSERT(slots[slot_index].ptr);
    void* ptr = slots[slot_index].ptr + VIDF_HDR_SIZE;
    uint32_t edmac_size = (slots[slot_index].payload_size + 3) & ~3;
    uint32_t* frame_end = ptr + edmac_size - 4;
    uint32_t* after_frame = ptr + edmac_size;
    if (*(volatile uint32_t*) after_frame != FRAME_SENTINEL)
    {
        /* EDMAC overflow */
        return -1;
    }
    
    if (*(volatile uint32_t*) frame_end == FRAME_SENTINEL)
    {
        /* frame not yet complete */
        return 0;
    }
    
    /* looks alright */
    return 1;
}

/* version 24.5: the recorder's alarms (a message on the screen and a beep). beep() waits in steps of 20 ms while
   the beep before it still plays (src/beep.c, unsafe_beep), so an alarm for every frame takes a writing task
   about a quarter of its time (camera 2026-12-06 13:47: 27 ms a frame outside the write call). Every alarm is
   counted for the test's log (lossless_test.h, alarm_n); a beep is asked for at most once in ALARM245_MS. */
#define ALARM245_MS 1000
static volatile int alarm245_last = 0;

static void alarm245(int kind, int frame)
{
    struct lossless_test * lt = lossless_test5_get();
    if (lt && kind >= 0 && kind < 5)
    {
        if (!lt->alarm_n[kind])
        {
            lt->alarm_first[kind] = (uint32_t) frame;
        }
        lt->alarm_n[kind]++;
    }
    int now = get_ms_clock();
    if (alarm245_last && now - alarm245_last < ALARM245_MS)
    {
        return;
    }
    alarm245_last = now ? now : 1;
    if (lt)
    {
        lt->alarm_beeps++;
    }
    beep();
}

/* log EDMAC state every X microseconds */
static const int LOG_INTERVAL = 500;

static uint32_t edmac_start_clock = 0;

/* from edmac-memcpy.c */
extern uint32_t edmac_read_chan;
extern uint32_t raw_write_chan;

static uint32_t edmac_read_base;
static uint32_t edmac_wraw_base;
static uint32_t edmac_frame_duration;

static volatile uint32_t edmac_spy_active = 0;

static void FAST edmac_spy_poll(int last_expiry, void* unused)
{
    if (!edmac_spy_active)
    {
        /* finished */
        return;
    }

    /* schedule next call */
    SetHPTimerNextTick(last_expiry, LOG_INTERVAL, edmac_spy_poll, edmac_spy_poll, 0);

    /* this routine requires LCLK enabled */
    if (!(MEM(0xC0400008) & 0x2))
    {
        return;
    }

    /* both pointers are operating on raw buffer */
    /* make sure read is always in advance of write */
    uint32_t rd = MEM(edmac_read_base + 8);
    uint32_t wr = MEM(edmac_wraw_base + 8);

    /* only check when the channels are operating on raw buffer */
    uint32_t buf = (uint32_t) CACHEABLE(raw_info.buffer);
    uint32_t end = (uint32_t) CACHEABLE(raw_info.buffer) + raw_info.frame_size;
    if (rd < buf || rd > end) return;
    if (wr < buf || wr > end) return;

    /* plot the read and write pointers */
    uint32_t clock = GET_DIGIC_TIMER();
    uint32_t r_active = MEM(edmac_read_base);
    uint32_t w_active = MEM(edmac_wraw_base);
    int x  = 50 + (clock - edmac_start_clock) * 512 / edmac_frame_duration;
    if (x < 0 || x > 700) return;
    int yr = 360 - ((rd - buf) / 128) * 200 / (raw_info.frame_size / 128);
    int yw = 360 - ((wr - buf) / 128) * 200 / (raw_info.frame_size / 128);
    bmp_putpixel(x, yr, r_active ? COLOR_GREEN1 : COLOR_GRAY(50));
    bmp_putpixel(x, yw, w_active ? COLOR_RED : COLOR_BLACK);
}

static void edmac_start_spy()
{
    /* double-check whether we can use single-buffering */
    /* read from raw buffer is done on edmac_read_chan (edmac-memcpy) or 8 (5D3 lossless) */
    /* write to raw buffer is always done on raw_write_chan (EDMAC_RAW_SLURP) */
    edmac_read_base = edmac_get_base(OUTPUT_COMPRESSION ? 8 : edmac_read_chan);
    edmac_wraw_base = edmac_get_base(raw_write_chan);
    edmac_frame_duration = 1e9 / sensor_fps_x1000();
    if (show_edmac && !edmac_spy_active && !RAW_IS_IDLE)
    {
        edmac_spy_active = 1;
        SetHPTimerAfterNow(LOG_INTERVAL, edmac_spy_poll, edmac_spy_poll, 0);
    }
}

static void edmac_stop_spy()
{
    edmac_spy_active = 0;
}


static void edmac_cbr_r(void *ctx)
{
}

static void edmac_cbr_w(void *ctx)
{
    edmac_active = 0;
    edmac_copy_rectangle_adv_cleanup();
}

/* ---- raw rows (see the comment at ROWS_TASK_PRIO) ---- */

/* how many rows of a clip's frame are copied instead of compressed: what the test module asks for, if it
   can be done with this frame; 0: none */
static NO_THREAD_SAFETY_ANALYSIS
int rows_wanted()
{
    struct lossless_test * lt = lossless_test5_get();
    int rows = lt ? lt->raw_rows : 0;
    int row_bytes = res_x * 14 / 8;
    if (rows <= 0 || lt->rows_mode)
    {
        return 0;
    }
    if (rows_stuck || !rows_go_sem || !rows_done_sem || !cam_5d3_123
        || raw_info.pitch != raw_info.width * 14 / 8 || (raw_info.pitch & 3)
        || !rows_fit(rows, res_x, res_y, raw_info.bits_per_pixel)
        /* the encoder keeps at least 80 % of the uncompressed size of its rows for its output (a whole frame has 85 %);
           version 25.2: 40 % with the test's smaller frame memories (v25_mem_on): a frame that does not fit is the
           recorder's to drop (the encoder stays within its memory: camera, 2026-12-06, test A3) */
        || (max_frame_size - rows * row_bytes - ROWS_LESS) / (v25_mem_on ? 2 : 4) * 5 < (res_y - rows) * row_bytes)
    {
        lt->raw_refused++;
        return 0;
    }
    return rows;
}

/* Asks rows_task for the copy of the last `rows` rows of the recorded part of the frame in `fullsize_buffer`
   to `dst` (their place in the frame's memory; the first row begins rows_shift bytes into it, so that the
   copy goes from aligned words to aligned words). rows_task runs when nothing of higher priority does: while
   compress_task waits for the encoder, and in rows_finish.
   The source is read through the cache (a copy of 1 MB and more through a cache of a few KB leaves nothing of
   an older frame in it); a frame's last rows are the last the sensor writes over again, almost two frame
   periods from now.
   Version 7: the destination is written through the write buffer (the cacheable address; nobody reads these
   places through the cache, so the words do not stay in it). Written past cache and write buffer, as in
   version 5, the copy of 256 rows took 60 ms on the camera (2026-12-03): 28 MB/s. rows_task has the cache
   written out and emptied before it calls the copy made: what goes to the card is what is in the memory
   itself, and the next copy reads nothing old. */
static NO_THREAD_SAFETY_ANALYSIS
void rows_start(void * dst, void * fullsize_buffer, int rows)
{
    const uint8_t * src = (const uint8_t *) CACHEABLE(fullsize_buffer)
        + ((skip_y & ~1) + res_y - rows) * (raw_info.width * 14 / 8) + ((skip_x + 7) & ~7) * 14 / 8;
    rows_shift = ((uint32_t) src - (uint32_t) dst) & 3;
    rows_dst = (uint8_t *) CACHEABLE(dst) + rows_shift;
    rows_src = src;
    rows_count = rows;
    rows_row_bytes = res_x * 14 / 8;
    rows_pitch = raw_info.width * 14 / 8;
    rows_go_us = GET_DIGIC_TIMER();
    rows_go_seq++;
    give_semaphore(rows_go_sem);
}

/* Waits for that copy (the compressor has returned; `comp_t0`: when it was called) and adds the figures up
   for the test module. Returns 1 when the copy is made, 0 if it was not within 10 s: then rows_task is told
   to leave it (rows_stuck; it writes one more row at most), and the frame is lost. */
static int rows_finish(uint32_t comp_t0, int rows)
{
    struct lossless_test * lt = lossless_test5_get();
    uint32_t t_enc = GET_DIGIC_TIMER();
    int late = rows_done_seq != rows_go_seq;
    for (int tries = 0; rows_done_seq != rows_go_seq && tries < 5; )
    {
        /* a "made" left from a copy that was ready before it was waited for comes back at once: look again */
        if (take_semaphore(rows_done_sem, 2000))
        {
            tries++;
        }
    }
    uint32_t t_got = GET_DIGIC_TIMER();
    if (rows_done_seq != rows_go_seq)
    {
        rows_stuck = 1;
        if (lt) lt->raw_err++;
        return 0;
    }
    if (lt)
    {
        uint32_t copy_us = (rows_t1 - rows_go_us) & 0xFFFFF;
        int rec = lt->last;
        lt->raw_frames++;
        if (late) lt->raw_late++;
        lt->raw_enc_us += (t_enc - comp_t0) & 0xFFFFF;
        lt->raw_copy_us += copy_us;
        lt->raw_run_us += (rows_t1 - rows_t0) & 0xFFFFF;
        if (copy_us > lt->raw_copy_max) lt->raw_copy_max = copy_us;
        if (rec >= 0 && rec < LOSSLESS_TEST_FRAMES)
        {
            struct lossless_test_frame * f = &lt->f[rec];
            f->rows = rows;
            f->r_go = rows_go_us;
            f->r_t0 = rows_t0;
            f->r_t1 = rows_t1;
            f->r_got = t_got;
        }
    }
    return 1;
}

static void rows_task()
{
    while (1)
    {
        take_semaphore(rows_go_sem, 0);
        int seq = rows_go_seq;
        if (seq == rows_done_seq)
        {
            continue;                   /* nothing asked for */
        }
        rows_t0 = GET_DIGIC_TIMER();
        {
            uint8_t * dst = rows_dst;
            const uint8_t * src = rows_src;
            int bytes = rows_row_bytes, pitch = rows_pitch;
            for (int n = rows_count; n > 0 && !rows_stuck; n--)
            {
                rows_copy(dst, src, bytes);
                dst += bytes;
                src += pitch;
            }
        }
        {
            /* version 7 (see rows_start): write buffer and cache out to the memory, the cache left empty */
            uint32_t old = cli();
            _clean_d_cache();
            sei(old);
        }
        rows_t1 = GET_DIGIC_TIMER();
        rows_done_seq = seq;
        give_semaphore(rows_done_sem);
    }
}

/* one frame went through the compressor: `us` on the microsecond counter, result `bytes` (negative: error) */
static void comp_timing_add(uint32_t us, int bytes)
{
    comp_last_us = us;
    comp_last_bytes = bytes;
    if (RAW_IS_IDLE)
    {
        idle_comp_count++;
        return;                         /* a test compression while idle (measure_compression_ratio) */
    }
    comp_frames++;
    comp_sum_us += us;
    if ((int) us > comp_max_us) comp_max_us = us;
    if (comp_period_us && (int) us > comp_period_us) comp_over_period++;
    if (bytes > 0)
    {
        int rem = comp_sum_rem + bytes;
        comp_sum_kb += rem >> 10;
        comp_sum_rem = rem & 1023;
        if (bytes > comp_max_bytes) comp_max_bytes = bytes;
    }
    else
    {
        comp_errors++;
    }
}

/* the recording task is about to pause LiveView at the end of a clip */
static void call_lv_pause_hook()
{
    void (*hook)(void) = lv_pause_hook;
    if (hook)
    {
        hook();
    }
}

/* version 8: the raw capture of a clip, frame by frame, for the test module (lossless_test.h). Reads only. */
extern uint32_t raw_write_chan;

/* the first 8 bytes of a row of a full-size buffer as they read now, past the cache (a whole frame begins every
   row with four pixels at the dark level) */
static void cap_sig(uint32_t * sig, void * buf, int row)
{
    sig[0] = sig[1] = 0;
    if (buf && raw_info.pitch >= 8 && row >= 0 && row < raw_info.height)
    {
        const volatile uint8_t * p = (const volatile uint8_t *) UNCACHEABLE((uint32_t) buf + (uint32_t) row * raw_info.pitch);
        sig[0] = p[0] | (p[1] << 8) | (p[2] << 16) | ((uint32_t) p[3] << 24);
        sig[1] = p[4] | (p[5] << 8) | (p[6] << 16) | ((uint32_t) p[7] << 24);
    }
}

/* ---- version 9: the capture of the next raw frame started earlier ----
   What the camera run of version 8 showed (2026-12-03; tools/hook_margin.py on its log): Magic Lantern starts the
   capture of the next raw frame in its vsync call, and that call comes after Canon's handler of "readout done" has
   run: 2.3 ms after the end of the readout while idle, 2.8 ms while a clip is recorded. The next frame's data begin
   185 lines after that end: 3.2 ms with the divider 12. That left 0.16 to 0.55 ms while recording, and the one call
   that took longer started the capture 18.5 rows into the frame: that frame displaced, the next one not captured.
   Here the capture is started when "readout done" reaches the EVF state machine, before Canon's handler of it: the
   recorder puts its own function in front of the state machine's (as Magic Lantern does for its vsync call), and
   Magic Lantern's capture start (edmac_raw_slurp, called in the vsync call) is made to go through arm9_slurp, which
   leaves a capture alone that has already been started for the same place.
   Only when the test module asks (lossless_test.arm_early), only in this camera with this build of Magic Lantern
   (the two words of edmac_raw_slurp that are replaced are compared first), and early only while a clip is recorded.
   Once in place, arm9_slurp does what edmac_raw_slurp did and notes the times. */
#include "state-object.h"
extern void edmac_raw_slurp(void * dst, int w, int h);
extern void sync_caches(void);

#define ARM9_EVF_STATE      (*(struct state_object **) 0x25F1C)     /* 5D3 1.2.3 (platform/5D3.123/include/platform/state-object.h) */
#define ARM9_SLURP_W0       0xE92D41F0      /* edmac_raw_slurp in the Magic Lantern of this package: push {r4-r8, lr} */
#define ARM9_SLURP_W1       0xE59F4090      /*                                                       ldr r4, [pc, #0x90] */
#define ARM9_JUMP           0xE51FF004      /* ldr pc, [pc, #-4]: go on at the address in the next word */
#define ARM9_WAIT_US        500             /* the trial (exp_end) waits this long at most for the capture that is ending */
#define ARM9_END_WAIT_US    40              /* version 13: ... and "readout done" of a clip this long (see arm9_readout_done) */
#define SPLIT_OVER_ROWS     3               /* version 11: a split capture is taken as done when the channel is at the end
                                               of its rows or less than this many rows further (camera: 13820 bytes) */

static int (*arm9_prev)(struct state_object *, int, int, int, int) = 0;    /* the state machine's function before ours */
static volatile int arm9_spied = 0;             /* the EVF state machine calls arm9_spy */
static volatile int arm9_patched = 0;           /* edmac_raw_slurp goes on in arm9_slurp */
static int arm9_w = 0, arm9_h = 0;              /* bytes a row and rows of the capture, as Magic Lantern last asked for */
static void * arm9_cur = 0;                     /* where the capture started last writes to */
static void * arm9_early = 0;                   /* the capture of the coming frame was started early, to this place; 0: not */
static volatile uint32_t arm9_done_us = 0;      /* the channel's last "complete" call ... */
static volatile int arm9_done_n = 0;            /* ... and how many there were */
static int arm9_done_seen = 0;
static uint32_t arm9_spy_us = 0;                /* this frame's "readout done" reached arm9_spy */
static int arm9_spy_set = 0;
static uint32_t arm9_go_us = 0;                 /* the capture of the coming frame was started early */
static int arm9_go_set = 0;
static uint32_t arm9_end_ptr = 0;               /* the address of the channel as "readout done" found it (idle) */
static int arm9_end_set = 0;
static struct lossless_test_va * arm9_va = 0;   /* this vsync call's entry, for a start that comes after it */
static uint32_t arm9_va_done = 0;
static int arm9_va_has_done = 0;

/* a signed difference of two readings of the 20-bit microsecond counter */
static int32_t arm9_us(uint32_t later, uint32_t earlier)
{
    uint32_t d = (later - earlier) & 0xFFFFF;
    return d >= 0x80000 ? (int32_t) d - 0x100000 : (int32_t) d;
}

/* s[0] sum, s[1] smallest, s[2] largest; n: values before this one */
static void arm9_stat(volatile int32_t * s, int n, int32_t d)
{
    s[0] += d;
    if (!n || d < s[1]) s[1] = d;
    if (!n || d > s[2]) s[2] = d;
}

/* interrupt: the capture channel has written its last byte */
static void arm9_complete_cbr(void * ctx)
{
    arm9_done_us = GET_DIGIC_TIMER();
    arm9_done_n++;
}

static void arm9_other_cbr(void * ctx)
{
}

/* ---- version 10: the last rows of a frame written into the frame's slot by the capture itself ----
   What the camera run of version 9 showed (2026-12-04): while the processor copied the raw rows (rows_task), each
   card wrote at about 39 MiB/s instead of 75 to 95, with the copy at the lowest priority and whether it ran 56 % or
   93 % of the time. So nothing is copied here: the capture channel is given the frame as two blocks of lines with a
   jump between them (Canon's SetEDmac: ya + 1 lines, then off3 bytes further, then yb + 1 lines), and the second
   block is the frame's last rows, written straight to the front of the slot the frame will be recorded in. That
   slot has to be known when the capture starts, a frame earlier than process_frame chooses it: split_rotate.
   Magic Lantern itself never sets a capture up so. Whether the channel does what this geometry says is tried first
   while no clip is recorded (exp_..., below), and every such start reads the channel's registers back before it
   lets the channel go. */
static int split_cur = -1;                      /* the slot the capture now running writes its last rows to; -1: none */
static int split_cur_rows = 0;
static uint32_t split_cur_at = 0;               /* where those rows begin (0: the capture was not started so) */
static int split_done = -1;                     /* the same for the capture that has ended, until process_frame takes it */
static int split_done_rows = 0;
static uint32_t split_done_at = 0;
static int split_rot = 0;                       /* "readout done" has called split_rotate for the coming vsync call */
static int split_off = 0;                       /* no more of it in this clip (the registers did not read back as set) */
static int split_clip = 0;                      /* this clip had slots kept a frame ahead: every frame then keeps the rest of
                                                   its slot, which is no "late compression" */
static uint16_t caprows_n[COUNT(slots)];        /* per slot: rows of its frame that are not the encoder's; bit 15: nobody wrote them */
static uint32_t caprows_at[COUNT(slots)];       /* ... and where they begin */
static uint8_t caprows_short[COUNT(slots)];     /* version 12: 1 = the capture that wrote them was not at its end: rows missing */
static int split_cur_short = 0, split_done_short = 0;
static uint32_t arm9_end_a = 0, arm9_end_b = 0; /* the channel's address once the capture started last is complete: one of these */
static int arm9_end_split = 0;                  /* that capture has its last rows elsewhere */
static uint32_t arm9_regs_last[5];              /* the channel's registers as the last such start read them back */

/* the bytes kept at the front of a frame's place for `rows` whole rows of the raw frame: the first one begins up to
   63 bytes in (caprows_place), and the encoder's memory behind them has to be whole 4096 from a multiple of 64 */
static int caprows_area(int rows)
{
    return (rows * raw_info.pitch + 64 + 4095) & ~4095;
}

/* where the capture to `buf` puts them in the slot at slot_ptr: at the front, as many bytes (0 to 63) further as it
   takes for the jump from the end of the rows above them to be a multiple of 64 bytes */
static uint32_t caprows_place(void * buf, int w, int h, int rows, void * slot_ptr)
{
    uint32_t a_end = (uint32_t) CACHEABLE(buf) + (uint32_t) (h - rows) * (uint32_t) w;
    uint32_t base = (uint32_t) CACHEABLE(slot_ptr) + VIDF_HDR_SIZE;
    return base + ((a_end - base) & 63);
}

/* rows of the coming frames that the capture is to write (mode 1) or nobody (mode 2: a control clip), as the test
   module asks; 0: none */
static NO_THREAD_SAFETY_ANALYSIS
int caprows_wanted(int mode)
{
    struct lossless_test * lt = lossless_test5_get();
    int rows = lt ? lt->raw_rows : 0;
    if (!lt || lt->rows_mode != mode || rows <= 0)
    {
        return 0;
    }
    /* version 24.4 (lossless_test.h, rows_hi): more raw rows while the compressing task is behind */
    int hi244 = (mode == 1 && lag244_on && (int) lt->rows_hi > rows);
    if (hi244)
    {
        rows = (int) lt->rows_hi;
    }
    if (!cam_5d3_123 || raw_recording_state != RAW_RECORDING || !OUTPUT_COMPRESSION
        || raw_info.pitch != raw_info.width * 14 / 8 || (raw_info.pitch & 7)
        || (rows & 63) || rows > res_y / 2
        /* the recorded part ends with the raw frame's last row */
        || (skip_y & ~1) + res_y != raw_info.height
        /* the encoder keeps at least 80 % of the uncompressed size of its rows for its output, as with rows_task;
           version 25.2: 40 % with the test's smaller frame memories (camera, 2026-12-06 17:02, version 25.1: with
           7,499,776 bytes the 80 % rule refused every split capture, every frame was compressed whole, too slowly) */
        || (max_frame_size - caprows_area(rows) - ROWS_LESS) / (v25_mem_on ? 2 : 4) * 5 < (res_y - rows) * (res_x * 14 / 8))
    {
        return 0;
    }
    if (hi244)
    {
        lt->rows_hi_n++;
    }
    return rows;
}

/* what edmac_raw_slurp does (src/edmac-memcpy.c), with the "complete" call noted.
   version 10: with rows > 0 the last `rows` rows of the frame go to rows_at instead (a cacheable address; the jump
   to it has to be a multiple of 64 bytes). Returns 1 when the capture was started so; 0: started whole (rows 0, or
   the channel's registers did not read back as set). */
static int arm9_start(void * dst, int w, int h, int rows, uint32_t rows_at)
{
    struct edmac_info info;
    uint32_t a_end = (uint32_t) dst + (uint32_t) (h - rows) * (uint32_t) w;
    uint32_t jump = rows_at - a_end;
    int split = rows > 0 && rows < h && !(jump & 63);
    memset(&info, 0, sizeof(info));
    info.xb = w;
    info.yb = h - 1;
    if (split)
    {
        info.ya = h - rows - 1;
        info.yn = 1;
        info.yb = rows - 1;
        info.off3 = (int32_t) jump;
    }
    if (edmac_get_state(raw_write_chan))
    {
        /* version 11: the capture before this one had its last rows elsewhere, and such a capture does not end by
           itself (camera, 2026-12-04).
           version 13: any capture still at work is stopped before the channel is set up again, not only such
           a one. Camera, 2026-12-04: a whole-frame capture that had begun late was still running when the
           start in the vsync call came; the channel was set up as it was, took 140 bytes and went idle, and
           from then on no data reached it until the camera was switched off. */
        AbortEDmac(raw_write_chan);
    }
    RegisterEDmacCompleteCBR(raw_write_chan, &arm9_complete_cbr, 0);
    RegisterEDmacAbortCBR(raw_write_chan, &arm9_other_cbr, 0);
    RegisterEDmacPopCBR(raw_write_chan, &arm9_other_cbr, 0);
    ConnectWriteEDmac(raw_write_chan, 0);
    SetEDmac(raw_write_chan, dst, &info, EDMAC_8_BYTES_PER_TRANSFER);
    if (split)
    {
        uint32_t base = edmac_get_base(raw_write_chan);
        uint32_t * r = arm9_regs_last;
        r[0] = shamem_read(base + 0x0C);        /* xn | yn << 16 */
        r[1] = shamem_read(base + 0x10);        /* xb | yb << 16 */
        r[2] = shamem_read(base + 0x14);        /* xa | ya << 16 */
        r[3] = shamem_read(base + 0x18);        /* off1b */
        r[4] = shamem_read(base + 0x28);        /* off3 */
        if (r[0] != 0x10000 || r[1] != ((uint32_t) w | ((uint32_t) (rows - 1) << 16))
            || r[2] != ((uint32_t) (h - rows - 1) << 16) || r[3] != 0 || r[4] != jump)
        {
            /* not what was set: the whole frame to dst, as always */
            split = 0;
            memset(&info, 0, sizeof(info));
            info.xb = w;
            info.yb = h - 1;
            SetEDmac(raw_write_chan, dst, &info, EDMAC_8_BYTES_PER_TRANSFER);
        }
    }
    StartEDmac(raw_write_chan, 0);
    arm9_cur = dst;
    arm9_end_split = split;
    arm9_end_a = (split ? rows_at + (uint32_t) rows * (uint32_t) w : (uint32_t) dst + (uint32_t) w * (uint32_t) h) & 0x1FFFFFFF;
    arm9_end_b = split ? (arm9_end_a + jump) & 0x1FFFFFFF : arm9_end_a;
    return split;
}

/* no clip is being recorded: no slot is kept */
static void split_idle(void)
{
    split_cur = split_done = -1;
    spread_before[0] = spread_before[1] = 0;    /* version 24.3 */
    spread_est = 0;
    split_cur_at = split_done_at = 0;
    split_rot = 0;
    split_off = 0;
}

/* a slot kept for a capture whose frame is not recorded: free again */
static NO_THREAD_SAFETY_ANALYSIS
void split_give_back(int slot)
{
    struct lossless_test * lt = lossless_test5_get();
    if (slot >= 0)
    {
        free_slot(slot);
        if (lt) lt->split_dropped++;
    }
}

/* The capture that has ended leaves its slot for process_frame; the one about to be started gets a slot of its
   own. Once for every capture start while a clip is recorded: at "readout done" (the early start), or else in the
   recorder's vsync call before process_frame (the capture is then started right after that call, arm9_slurp).
   The slot is marked as in use at once: shrink_slot then leaves it where it is, and the frame before it keeps the
   unused rest of its slot until it is written (pad_size). */
static NO_THREAD_SAFETY_ANALYSIS
void split_rotate(void)
{
    struct lossless_test * lt = lossless_test5_get();
    int rows;
    split_give_back(split_done);                /* not taken: there was no vsync call between two capture starts */
    split_done = split_cur;
    split_done_rows = split_cur_rows;
    split_done_at = split_cur_at;
    split_done_short = split_cur_short;
    split_cur_short = 0;
    split_cur = -1;
    split_cur_at = 0;
    rows = (split_off || buffer_full) ? 0 : caprows_wanted(1);
    if (rows)
    {
        int keep = capture_slot, s;
        /* version 12: chosen and marked in one piece (a compressing task above this one may shrink the slot before
           it, which moves a free slot; this function may also run in the timer's interrupt) */
        uint32_t old_int = cli();
        if (split_done >= 0)
        {
            capture_slot = split_done;          /* the slot after that one, if it is free (choose_next_capture_slot) */
        }
        s = choose_next_capture_slot();
        capture_slot = keep;
        if (s >= 0)
        {
            slots[s].pad_size = 0;
            slots[s].status = SLOT_CAPTURING;
            split_clip = 1;
            split_cur = s;
            split_cur_rows = rows;
        }
        else if (lt)
        {
            lt->split_noslot++;
        }
        sei(old_int);
    }
}

/* starts the capture of the coming frame to dst: with its last rows to the slot kept for it, if there is one */
static NO_THREAD_SAFETY_ANALYSIS
void arm9_go(void * dst, int w, int h)
{
    struct lossless_test * lt = lossless_test5_get();
    if (split_cur >= 0)
    {
        split_cur_at = 0;
        if (raw_recording_state == RAW_RECORDING && !buffer_full)
        {
            uint32_t at = caprows_place(dst, w, h, split_cur_rows, slots[split_cur].ptr);
            if (arm9_start(dst, w, h, split_cur_rows, at))
            {
                split_cur_at = at;
                if (lt) lt->split_n++;
            }
            else
            {
                /* the registers did not read back as set: this frame was started whole, and so will the ones after it be
                   (its slot stays its slot: process_frame sees that no rows are in it) */
                split_off = 1;
                if (lt) lt->split_regs++;
            }
            return;
        }
    }
    arm9_start(dst, w, h, 0, 0);
}

/* process_frame: a frame of a clip gets its slot */
static void caprows_count(int rows)
{
    struct lossless_test * lt = lossless_test5_get();
    if (lt && lt->raw_rows > 0 && lt->rows_mode == 1)
    {
        if (rows) lt->split_used++; else lt->split_whole++;
    }
}

/* compress_task: the encoder is done with a frame whose last rows are not its own */
static void caprows_note(uint32_t comp_t0)
{
    struct lossless_test * lt = lossless_test5_get();
    if (lt)
    {
        lt->raw_frames++;
        lt->raw_enc_us += (GET_DIGIC_TIMER() - comp_t0) & 0xFFFFF;
    }
}

/* ---- version 10: the same tried once while no clip is recorded (lossless_test.h: exp_ask, exp_pass, exp_res) ----
   The test module asks (exp_ask 1) with a pass and a number of rows; the recorder says where the rows would go (2);
   the module fills that place with a pattern and says go (3); the recorder starts one capture so (4), and when
   "readout done" of that frame comes it notes where the channel stands, stops it if it is still running, and looks
   at its marks (5). The marks are two words at the start of a row: put where the capture must not write (the rows'
   own places in the frame) and where it has to (rows of the first block; in pass 0 the last row of the second).
   pass 0: the frame to the recorder's own frame buffer, its last rows EXP_BACK bytes before their place in it. A
           jump of 64 bytes backwards: even if the channel made it after every line and not once, each line would
           still begin after the one before it, so nothing outside that buffer can be written;
   pass 1: the frame to the recorder's own frame buffer, the rows into the recorder's last free slot;
   pass 2: the frame to the other frame buffer of a clip (Canon's own raw buffer), the rows into that slot (the
           longest jump a clip has). */
#define EXP_BACK            64
#define EXP_UP              8               /* marks of 8 bytes that fill those EXP_BACK bytes at the frame's end */
#define EXP_MARK            0x4D41524Bu
static uint32_t exp_buf = 0, exp_at = 0, exp_slot_ptr = 0;
static int exp_slot = -1, exp_rows = 0, exp_w = 0, exp_h = 0, exp_done0 = 0;
static uint32_t exp_stay[EXP_UP], exp_gone[3];
static int exp_stay_n = 0, exp_gone_n = 0;

static void exp_fail(struct lossless_test * lt, int why)
{
    lt->exp_res[19] = why;
    lt->exp_ask = -1;
}

static void exp_mark(uint32_t at)
{
    volatile uint32_t * p = (volatile uint32_t *) UNCACHEABLE(at);
    p[0] = EXP_MARK;
    p[1] = ~EXP_MARK;
}

static int exp_marked(uint32_t at)
{
    volatile uint32_t * p = (volatile uint32_t *) UNCACHEABLE(at);
    return p[0] == EXP_MARK && p[1] == ~EXP_MARK;
}

static NO_THREAD_SAFETY_ANALYSIS
void exp_plan(struct lossless_test * lt, void * dst, int w, int h)
{
    int rows = lt->exp_rows, pass = lt->exp_pass, i;
    uint32_t a_end;
    for (i = 0; i < 20; i++)
    {
        lt->exp_res[i] = 0;
    }
    if (!cam_5d3_123 || !arm9_patched || w != raw_info.pitch || h != raw_info.height || (w & 7) || rows < 2 * EXP_UP
        || rows > h / 2 || pass < 0 || pass > 2)
    {
        exp_fail(lt, 1);
        return;
    }
    if (!fullsize_buffers[0] || !fullsize_buffers[1] || total_slot_count < 2)
    {
        exp_fail(lt, 2);
        return;
    }
    exp_buf = (uint32_t) CACHEABLE(fullsize_buffers[pass == 2]);
    a_end = exp_buf + (uint32_t) (h - rows) * (uint32_t) w;
    exp_slot = -1;
    exp_slot_ptr = 0;
    if (pass == 0)
    {
        exp_at = a_end - EXP_BACK;
    }
    else
    {
        for (i = total_slot_count - 1; i >= 1; i--)
        {
            if (slots[i].status == SLOT_FREE && slots[i].size == max_frame_size && slots[i].ptr)
            {
                break;
            }
        }
        if (i < 1 || (int) VIDF_HDR_SIZE + 64 + (rows + 2) * w > max_frame_size)
        {
            exp_fail(lt, 3);
            return;
        }
        exp_slot = i;
        exp_slot_ptr = (uint32_t) slots[i].ptr;
        exp_at = caprows_place((void *) exp_buf, w, h, rows, slots[i].ptr);
    }
    if ((exp_buf & 3) || ((exp_at - a_end) & 63))
    {
        exp_fail(lt, 4);
        return;
    }
    exp_rows = rows;
    exp_w = w;
    exp_h = h;
    lt->exp_res[0] = exp_buf;
    lt->exp_res[1] = w;
    lt->exp_res[2] = h;
    lt->exp_res[3] = rows;
    lt->exp_res[4] = exp_at;
    lt->exp_res[5] = exp_at - a_end;
    lt->exp_res[6] = (uint32_t) CACHEABLE(exp_slot_ptr);
    lt->exp_res[7] = exp_slot;
    lt->exp_ask = 2;
}

/* returns 1 when it has started a capture (in place of the one Magic Lantern asked for) */
static NO_THREAD_SAFETY_ANALYSIS
int exp_start(struct lossless_test * lt, void * dst, int w, int h)
{
    int pass = lt->exp_pass, rows = exp_rows, i, split;
    uint32_t a_end = exp_buf + (uint32_t) (h - rows) * (uint32_t) w;
    /* everything still as it was when the place was given? */
    if (w != exp_w || h != exp_h || !fullsize_buffers[0] || !fullsize_buffers[1] || exp_buf != (uint32_t) CACHEABLE(fullsize_buffers[pass == 2])
        || (pass && (exp_slot < 1 || exp_slot >= total_slot_count || (uint32_t) slots[exp_slot].ptr != exp_slot_ptr
                     || slots[exp_slot].status != SLOT_FREE || slots[exp_slot].size != max_frame_size)))
    {
        exp_fail(lt, 5);
        return 0;
    }
    exp_stay_n = exp_gone_n = 0;
    exp_gone[exp_gone_n++] = exp_buf;                                       /* the frame's first row */
    if (pass == 0)
    {
        uint32_t f_end = exp_buf + (uint32_t) h * (uint32_t) w;
        for (i = 0; i < EXP_UP; i++)
        {
            exp_stay[exp_stay_n++] = f_end - EXP_BACK + 8 * i;             /* the frame's last EXP_BACK bytes: not written */
        }
        exp_gone[exp_gone_n++] = a_end - EXP_BACK;                          /* the first 8 bytes of the moved rows */
        exp_gone[exp_gone_n++] = f_end - EXP_BACK - 8;                      /* ... and their last 8 */
    }
    else
    {
        exp_stay[exp_stay_n++] = a_end;                                     /* the rows' own places: first, middle, last */
        exp_stay[exp_stay_n++] = a_end + (uint32_t) (rows / 2) * (uint32_t) w;
        exp_stay[exp_stay_n++] = a_end + (uint32_t) (rows - 1) * (uint32_t) w;
        exp_gone[exp_gone_n++] = a_end - (uint32_t) w;                      /* the last row of the first block */
    }
    for (i = 0; i < exp_stay_n; i++)
    {
        exp_mark(exp_stay[i]);
    }
    for (i = 0; i < exp_gone_n; i++)
    {
        exp_mark(exp_gone[i]);
    }
    exp_done0 = arm9_done_n;
    for (i = 0; i < 5; i++)
    {
        arm9_regs_last[i] = 0;
    }
    split = arm9_start((void *) exp_buf, w, h, rows, exp_at);
    for (i = 0; i < 5; i++)
    {
        lt->exp_res[8 + i] = arm9_regs_last[i];
    }
    if (!split)
    {
        exp_fail(lt, 6);                /* started whole (to exp_buf) */
        return 1;
    }
    lt->exp_ask = 4;
    return 1;
}

/* the experiment's frame has ended */
static void exp_end(struct lossless_test * lt)
{
    uint32_t t0 = GET_DIGIC_TIMER(), waited = 0, state, ptr;
    /* version 11: where the channel is right now, as the rows' end sees it, in units of 16 bytes (-32768..32767) */
    int32_t d0 = (int32_t) ((edmac_get_pointer(raw_write_chan) & 0x1FFFFFFF) - ((exp_at + (uint32_t) exp_rows * (uint32_t) exp_w) & 0x1FFFFFFF)) / 16;
    int i, stay = 0, gone = 0;
    d0 = d0 < -32768 ? -32768 : d0 > 32767 ? 32767 : d0;
    while (edmac_get_state(raw_write_chan) && waited < ARM9_WAIT_US)
    {
        waited = (GET_DIGIC_TIMER() - t0) & 0xFFFFF;
    }
    state = edmac_get_state(raw_write_chan);
    ptr = edmac_get_pointer(raw_write_chan);
    if (state)
    {
        /* still waiting for data, the frame has no more: not one byte of the next frame for it */
        AbortEDmac(raw_write_chan);
        state |= 0x100;
    }
    for (i = 0; i < exp_stay_n; i++)
    {
        stay += exp_marked(exp_stay[i]);
    }
    for (i = 0; i < exp_gone_n; i++)
    {
        gone += exp_marked(exp_gone[i]);
    }
    lt->exp_res[13] = ptr;
    lt->exp_res[14] = state;
    lt->exp_res[15] = stay;
    lt->exp_res[16] = exp_stay_n;
    lt->exp_res[17] = gone;
    lt->exp_res[18] = exp_gone_n;
    lt->exp_res[19] = (((uint32_t) (arm9_done_n - exp_done0) & 0xFF) << 8) | (((uint32_t) d0 & 0xFFFF) << 16);
    lt->exp_ask = 5;
}

/* arm9_slurp, with exp_ask 1 to 4. Returns 1 when the experiment's capture was started in place of the one asked for. */
static NO_THREAD_SAFETY_ANALYSIS
int exp_step(struct lossless_test * lt, void * dst, int w, int h)
{
    if (lt->exp_ask == 4)
    {
        exp_end(lt);                    /* "readout done" did not come by arm9_spy */
        return 0;
    }
    if (lt->exp_ask != 1 && lt->exp_ask != 3)
    {
        return 0;
    }
    if (!RAW_IS_IDLE)
    {
        exp_fail(lt, 7);
        return 0;
    }
    if (lt->exp_ask == 1)
    {
        exp_plan(lt, dst, w, h);
        return 0;
    }
    return exp_start(lt, dst, w, h);
}

/* Magic Lantern's edmac_raw_slurp goes on here (arm9_install): called in its vsync call, after the modules' */
static NO_THREAD_SAFETY_ANALYSIS
void arm9_slurp(void * dst, int w, int h)
{
    void * early = arm9_early;
    struct lossless_test * lt = lossless_test5_get();
    arm9_early = 0;
    arm9_w = w;
    arm9_h = h;
    if (lt && lt->exp_ask > 0 && lt->exp_ask < 5 && exp_step(lt, dst, w, h))
    {
        arm9_va = 0;
        return;                         /* version 10: the experiment's capture was started in place of this one */
    }
    if (early && early == dst)
    {
        return;                         /* started for this very frame when "readout done" came */
    }
    if (early && lt)
    {
        lt->arm_other++;                /* the vsync call wants another place: start again, as in version 8 */
    }
    arm9_go(dst, w, h);
    if (lt && arm9_va)
    {
        /* a clip is being recorded, and this vsync call has its entry (cap_trace_vsync) */
        uint32_t now = GET_DIGIC_TIMER();
        lt->arm_late_n++;
        arm9_va->go = now;
        arm9_va->flags |= 4;
        if (arm9_va_has_done)
        {
            arm9_stat(lt->arm_go, lt->arm_go_n, arm9_us(now, arm9_va_done));
            lt->arm_go_n++;
        }
    }
    arm9_va = 0;
}

/* ---- version 12: a timer behind "readout done", and how late every "readout done" comes ----
   Camera, 2026-12-04 (version 11, divider 12, 60 s): in 157 of 1439 frames the capture of the next frame was started
   3.4 to 3.9 ms after the end of the frame before instead of 0.15 ms, 13 to 41 rows into the sensor's data: those
   frames are displaced. The start is made by the EVF task when "readout done" reaches it, so something kept that
   task from running. Whatever it was: the sensor's frames come one frame period apart, so the time the next
   "readout done" is due is known, and a timer is set for WD_AFTER_US after it. Its call comes in interrupt context;
   if the EVF task has not done the work by then, the timer's call does it (the same function), and the EVF task's
   call, when it comes at last, finds it done. The next frame's data begin 3.2 ms after the frame's end (divider 12).
   Only when the test module asks (lossless_test.wd_on) and gives the frame period. */
#define WD_AFTER_US         1400            /* the timer comes this long after "readout done" was due */
#define WD_RETRY_US         250             /* ... and again this much later while the capture is not at its end, ... */
#define WD_RETRIES          4               /* ... at most this many times; then it does the work as it is */
#define EV_RING             16
static volatile int wd_in_hook = 0;         /* the EVF task is in its "readout done" call right now */
static volatile int wd_seq = 0;             /* counts the work of "readout done", whoever did it */
static volatile int wd_owed = 0;            /* done by the timer: "readout done" calls still to come for it */
static volatile int wd_tries = 0;
static uint32_t wd_ref = 0;                 /* when the last "readout done" came, or was due (the 20-bit counter) */
static int wd_ref_set = 0;
static struct lossless_test_ev ev_ring[EV_RING];    /* the EVF state machine's last calls */
static int ev_pos = 0;
static void wd_cbr(int ts, void * arg);

/* one "readout done" (flags 0), the timer in its place (4), or a call that found its work done (8) */
static void hk_note(struct lossless_test * lt, uint32_t now, int32_t late, int flags)
{
    int k = lt->hk_n;
    if (k >= 0 && k < LOSSLESS_TEST_HK)
    {
        uint32_t since = (now - lt->c_stage_us) & 0xFFFFF;
        lt->hk_late[k] = late > 32767 ? 32767 : late < -32768 ? -32768 : late;
        lt->hk_since[k] = since > 0xFFFF ? 0xFFFF : since;
        lt->hk_flags[k] = (lt->c_stage & 3) | flags;
    }
    lt->hk_n = k + 1;
    if (!(flags & 4) && late >= 1000 && lt->ev_n >= 0 && lt->ev_n < LOSSLESS_TEST_EVS)
    {
        /* a late call of the state machine: what it was called for before this */
        int e = lt->ev_n;
        for (int i = 0; i < LOSSLESS_TEST_EV; i++)
        {
            lt->ev[e][i] = ev_ring[(ev_pos + EV_RING - LOSSLESS_TEST_EV + i) % EV_RING];
        }
        lt->ev_late[e] = late;
        lt->ev_frame[e] = k + 1;
        lt->ev_t[e] = now;
        lt->ev_n = e + 1;
    }
}

/* "readout done" has reached the EVF state machine while a clip is recorded; Canon's handler has not run yet */
static NO_THREAD_SAFETY_ANALYSIS
int arm9_readout_done(int by_timer)
{
    /* version 12: by_timer 1 = called by the timer behind "readout done" (interrupt context: no waiting).
       Returns 1 when the next capture was started here. */
    struct lossless_test * lt = lossless_test5_get();
    uint32_t now = GET_DIGIC_TIMER(), waited = 0;
    /* version 13: no long wait. Camera, 2026-12-04 (version 12): a frame is displaced when the EVF task's work
       after "readout done" ends after the next frame's data have begun (about 0.3 ms to spare while a clip is
       recorded), and a capture that is not at its end when "readout done" comes never gets there: the sensor's
       frame is over. The 500 us spent here on such a capture made the next frame late as well. */
    uint32_t wait_max = by_timer ? 0 : ARM9_END_WAIT_US;
    void * dst;
    arm9_spy_us = now;
    arm9_spy_set = 1;
    arm9_end_set = 0;
    arm9_go_set = 0;
    if (!lt || !lt->arm_early || !arm9_patched || arm9_w <= 0 || arm9_h <= 0 || buffer_full || !raw_video_enabled || !compress_mq)
    {
        return 0;
    }
    {
        /* version 12: when was this "readout done" due? One frame period after the one before. */
        int period = lt->wd_period_us;
        int32_t late = 0;
        if (lt->hk_n == 0)
        {
            wd_ref_set = 0;             /* the first of a clip */
        }
        if (by_timer)
        {
            wd_ref = (wd_ref + (uint32_t) period) & 0xFFFFF;
            late = arm9_us(now, wd_ref);
        }
        else if (wd_ref_set && period > 0)
        {
            uint32_t due = (wd_ref + (uint32_t) period) & 0xFFFFF;
            late = arm9_us(now, due);
            /* a call does not come before its event: an early or punctual one is the new reference; so is one
               that is far off (frames without a call in between) */
            wd_ref = (late < 300 || late > period / 2) ? now : due;
        }
        else
        {
            wd_ref = now;
            wd_ref_set = 1;
        }
        hk_note(lt, now, late, by_timer ? 4 : 0);
    }
    if (arm9_cur && arm9_end_split)
    {
        /* version 11. On the camera (2026-12-04, over the cable, four trials) a capture with its last rows elsewhere
           made its jump and wrote the rows, and then did not end: it took the sensor's data to their end, 13884
           bytes more than the frame has, and waited for more. So it is stopped here, once it is past the rows' end;
           what it wrote after the rows lies in the same slot, where the encoder's output of this frame comes later. */
        uint32_t over = (uint32_t) arm9_w * SPLIT_OVER_ROWS;
        while ((((edmac_get_pointer(raw_write_chan) & 0x1FFFFFFF) - arm9_end_a) & 0x1FFFFFFF) >= over && waited < wait_max)
        {
            waited = (GET_DIGIC_TIMER() - now) & 0xFFFFF;
        }
        arm9_end_ptr = edmac_get_pointer(raw_write_chan);
        if (edmac_get_state(raw_write_chan))
        {
            AbortEDmac(raw_write_chan);
        }
        waited = (GET_DIGIC_TIMER() - now) & 0xFFFFF;           /* with the time the stop took */
        if (waited > lt->arm_wait_max)
        {
            lt->arm_wait_max = waited;
        }
        arm9_end_set = 1;
        if ((((arm9_end_ptr & 0x1FFFFFFF) - arm9_end_a) & 0x1FFFFFFF) >= over)
        {
            lt->split_end++;            /* not all of its rows are there (or it went further than ever seen) */
            split_cur_short = 1;        /* version 12: marked in the file */
        }
        else
        {
            /* for the trace (cap_trace_vsync): where a capture of the whole frame to this place ends */
            arm9_end_ptr = (uint32_t) arm9_cur + (uint32_t) arm9_w * (uint32_t) arm9_h;
        }
    }
    else
    {
    /* the capture of the frame that is ending has to be complete */
    while (edmac_get_state(raw_write_chan) && waited < wait_max)
    {
        waited = (GET_DIGIC_TIMER() - now) & 0xFFFFF;
    }
    if (waited > lt->arm_wait_max)
    {
        lt->arm_wait_max = waited;
    }
    arm9_end_ptr = edmac_get_pointer(raw_write_chan);
    if (edmac_get_state(raw_write_chan))
    {
        /* version 13: the sensor's frame is over and this capture is not: it began late and waits for rows that
           will not come. Left running (versions 8 to 12), it took the first rows of the next frame, and the start
           in the vsync call set a channel up that was still at work; after that (camera, 2026-12-04) no data
           reached the channel any more. It is stopped here, as the captures with their last rows elsewhere are
           in every frame, and the next one is started as always. Counted: arm_busy, and arm_short below. */
        lt->arm_busy++;
        AbortEDmac(raw_write_chan);
    }
    arm9_end_set = 1;
    if (arm9_cur)
    {
        uint32_t end = arm9_end_ptr & 0x1FFFFFFF;
        if (end != arm9_end_a && end != arm9_end_b)
        {
            if (arm9_end_split) { lt->split_end++; split_cur_short = 1; } else lt->arm_short++;
        }
        else if (arm9_end_split)
        {
            /* for the trace (cap_trace_vsync): where a capture of the whole frame to this place ends */
            arm9_end_ptr = (uint32_t) arm9_cur + (uint32_t) arm9_w * (uint32_t) arm9_h;
        }
    }
    }
    /* version 10: the slot of the capture that has ended is process_frame's now; one for the capture started here */
    split_rotate();
    split_rot = 1;
    /* the place raw_rec_vsync_cbr will ask for in the vsync call of this same "readout done" */
    dst = (void *) CACHEABLE(fullsize_buffers[fullsize_buffer_pos % 2]);
    arm9_go(dst, arm9_w, arm9_h);
    arm9_early = dst;
    arm9_go_us = GET_DIGIC_TIMER();
    arm9_go_set = 1;
    lt->arm_early_n++;
    /* version 12: the timer behind the next "readout done" */
    wd_seq++;
    wd_tries = 0;
    if (lt->wd_on && lt->wd_period_us > 0)
    {
        int32_t d = arm9_us((wd_ref + (uint32_t) lt->wd_period_us + WD_AFTER_US) & 0xFFFFF, GET_DIGIC_TIMER());
        if (d > 2000 && d < 200000)
        {
            SetHPTimerAfterNow(d, wd_cbr, wd_cbr, (void *) wd_seq);
            lt->wd_armed++;
        }
    }
    return 1;
}

/* version 12: the timer's call (interrupt context), WD_AFTER_US after a "readout done" was due */
static NO_THREAD_SAFETY_ANALYSIS
void wd_cbr(int ts, void * arg)
{
    struct lossless_test * lt = lossless_test5_get();
    int at_end;
    if (!lt || !lt->wd_on || !RAW_IS_RECORDING || (int) arg != wd_seq || wd_in_hook)
    {
        return;                         /* "readout done" has come meanwhile, or the EVF task is at it right now */
    }
    if (arm9_cur && arm9_end_split)
    {
        at_end = (((edmac_get_pointer(raw_write_chan) & 0x1FFFFFFF) - arm9_end_a) & 0x1FFFFFFF) < (uint32_t) arm9_w * SPLIT_OVER_ROWS;
    }
    else
    {
        at_end = !edmac_get_state(raw_write_chan);
    }
    if (!at_end && wd_tries < WD_RETRIES)
    {
        /* the frame has not ended by the capture's count: not yet */
        wd_tries++;
        lt->wd_retry++;
        SetHPTimerAfterNow(WD_RETRY_US, wd_cbr, wd_cbr, arg);
        return;
    }
    if (!at_end)
    {
        lt->wd_forced++;
    }
    lt->wd_fired++;
    if (arm9_readout_done(1))
    {
        wd_owed++;
    }
}

/* in front of the EVF state machine's own function (input 5 in state 5: "readout done", the event Magic Lantern's
   vsync call hangs on, after Canon's handler) */
static NO_THREAD_SAFETY_ANALYSIS
int arm9_spy(struct state_object * self, int x, int input, int z, int t)
{
    uint32_t t_in = GET_DIGIC_TIMER();
    int state_in = self->current_state, r;
    if (input == 5 && state_in == 5)
    {
        if (RAW_IS_RECORDING)
        {
            struct lossless_test * lt = lossless_test5_get();
            wd_in_hook = 1;             /* version 12: from here on the timer leaves the work to this call */
            if (lt && wd_owed > 0 && lt->wd_period_us > 0 && arm9_us(t_in, wd_ref) < lt->wd_period_us / 2)
            {
                /* the timer has done this call's work (wd_ref: when this "readout done" was due) */
                wd_owed--;
                lt->wd_skip++;
                hk_note(lt, t_in, arm9_us(t_in, wd_ref), 8);
            }
            else
            {
                wd_owed = 0;
                arm9_readout_done(0);
            }
            wd_in_hook = 0;
        }
        else
        {
            struct lossless_test * lt = lossless_test5_get();
            if (lt && lt->exp_ask == 4)
            {
                exp_end(lt);            /* version 10: the experiment's frame has ended */
            }
        }
    }
    r = arm9_prev(self, x, input, z, t);
    {
        /* version 12: every call of the state machine, for the ones before a late "readout done" (hk_note) */
        struct lossless_test_ev * e = &ev_ring[ev_pos];
        uint32_t us = (GET_DIGIC_TIMER() - t_in) & 0xFFFFF;
        e->t_in = t_in;
        e->us = us > 0xFFFF ? 0xFFFF : us;
        e->input = input;
        e->state = state_in;
        ev_pos = (ev_pos + 1) % EV_RING;
    }
    return r;
}

/* Puts arm9_spy and arm9_slurp in place. Called in Magic Lantern's vsync call: the task that runs the EVF state
   machine and calls edmac_raw_slurp is this one, so neither is in use while it is changed. */
static void arm9_install(struct lossless_test * lt)
{
    struct state_object * evf;
    uint32_t * f = (uint32_t *) &edmac_raw_slurp;
    uint32_t old;
    if (!cam_5d3_123)
    {
        lt->arm_state |= 4;
        lt->arm_why = 1;
        return;
    }
    evf = ARM9_EVF_STATE;
    if (!evf || ((uint32_t) evf & 3) || !evf->type || !streq(evf->type, "StateObject"))
    {
        lt->arm_state |= 4;
        lt->arm_why = 2;
        return;
    }
    if (!evf->StateTransition_maybe)
    {
        lt->arm_state |= 4;
        lt->arm_why = 3;
        return;
    }
    if (!arm9_patched && (f[0] != ARM9_SLURP_W0 || f[1] != ARM9_SLURP_W1))
    {
        lt->arm_state |= 4;
        lt->arm_why = f[0];
        return;
    }
    old = cli();
    if (!arm9_patched)
    {
        f[1] = (uint32_t) &arm9_slurp;
        f[0] = ARM9_JUMP;
        sync_caches();
        arm9_patched = 1;
    }
    if (!arm9_spied)
    {
        arm9_prev = (void *) evf->StateTransition_maybe;
        evf->StateTransition_maybe = (void *) arm9_spy;
        arm9_spied = 1;
    }
    sei(old);
    lt->arm_state = (lt->arm_state & ~4) | 3;
}

/* every vsync call of the recorder: put the two in place when the test module asks for the early start */
static void arm9_vsync(void)
{
    struct lossless_test * lt = lossless_test5_get();
    if (lt && lt->arm_early && !(lt->arm_state & 4) && !(arm9_patched && arm9_spied))
    {
        arm9_install(lt);
    }
}

/* The module is unloaded: both as they were. (No task can be at the second word of edmac_raw_slurp: the first
   one leads away from it; a task inside arm9_spy or arm9_slurp just goes on.) */
static void arm9_remove(void)
{
    uint32_t old = cli();
    if (arm9_patched)
    {
        uint32_t * f = (uint32_t *) &edmac_raw_slurp;
        f[0] = ARM9_SLURP_W0;
        f[1] = ARM9_SLURP_W1;
        sync_caches();
        arm9_patched = 0;
    }
    if (arm9_spied && (void *) ARM9_EVF_STATE->StateTransition_maybe == (void *) arm9_spy)
    {
        ARM9_EVF_STATE->StateTransition_maybe = (void *) arm9_prev;
        arm9_spied = 0;
    }
    sei(old);
}

/* the vsync call of a clip, for the entry with the same index as cap_trace_vsync's */
static void arm9_trace(struct lossless_test * lt, struct lossless_test_va * a, uint32_t now)
{
    int n = arm9_done_n;
    uint32_t done = arm9_done_us;
    int has_done = n != arm9_done_seen;
    arm9_done_seen = n;
    a->done = done;
    a->spy = arm9_spy_us;
    a->go = arm9_go_us;
    a->flags = (has_done ? 1 : 0) | (arm9_spy_set ? 2 : 0) | (arm9_go_set ? 12 : 0);
    if (has_done)
    {
        arm9_stat(lt->arm_vs, lt->arm_n, arm9_us(now, done));
        lt->arm_n++;
        if (arm9_spy_set)
        {
            arm9_stat(lt->arm_spy, lt->arm_spy_n, arm9_us(arm9_spy_us, done));
            lt->arm_spy_n++;
        }
        if (arm9_go_set)
        {
            arm9_stat(lt->arm_go, lt->arm_go_n, arm9_us(arm9_go_us, done));
            lt->arm_go_n++;
        }
    }
    /* a capture not started yet is started after this call (arm9_slurp), and noted in this entry */
    arm9_va = arm9_go_set ? 0 : a;
    arm9_va_done = done;
    arm9_va_has_done = has_done;
    arm9_spy_set = arm9_go_set = 0;
}

/* version 22: what the recorder's memory holds at the moment a frame of the saturated clip is dropped (it is
   as full as it gets then), for the question how much of the memory frames can use (lossless_test.h, occ_...) */
static NO_THREAD_SAFETY_ANALYSIS
void sat22_occupancy(struct lossless_test * lt)
{
    uint32_t used = 0, cap = 0, fr = 0, rest = 0;
    int frames = 0;
    /* version 24.3: the state of every entry, at the first four drops and at every 16th */
    char * snap = (lt->occ_snap_n < SAT243_SNAPS && (lt->occ_n < 4 || (lt->occ_n & 15) == 0))
        ? lt->occ_snap[lt->occ_snap_n] : 0;
    int snap_len = 0;
    uint32_t old = cli();
    for (int i = 0; i < total_slot_count; i++)
    {
        int st = slots[i].status;
        if (snap && i < SAT243_SLOTS)
        {
            snap[i] = st == SLOT_FREE ? 'f' : st == SLOT_RESERVED ? (slots[i].size ? 'r' : '.')
                    : st == SLOT_CAPTURING ? 'c' : st == SLOT_WRITING ? 'w' : st == SLOT_LOCKED ? 'l'
                    : slots[i].is_meta ? 'm' : 'u';
            snap_len = i + 1;
        }
        if (st == SLOT_FREE)
        {
            fr += slots[i].size;
        }
        else if (st == SLOT_RESERVED)
        {
            rest += slots[i].size;
        }
        else if (st == SLOT_CAPTURING)
        {
            cap += slots[i].size;
        }
        else
        {
            used += slots[i].size;
            frames++;
        }
    }
    sei(old);
    if (snap)
    {
        snap[snap_len] = 0;
        lt->occ_snap_n++;
    }
    used >>= 10;
    if (!lt->occ_n || used < lt->occ_used_min)
    {
        lt->occ_used_min = used;
    }
    if (used > lt->occ_used_max)
    {
        lt->occ_used_max = used;
    }
    lt->occ_frames += frames;
    lt->occ_used_kb += used;
    lt->occ_cap_kb += cap >> 10;
    lt->occ_free_kb += fr >> 10;
    lt->occ_rest_kb += rest >> 10;
    lt->occ_n++;
}

/* version 21: the "saturated clip" of the test module (lossless_test.h, sat_...). Called by the compressing task
   after every frame: while fewer than sat_keep frame memories are free, the oldest frame that waits for a card
   leaves the queue unwritten, and its memory is free again. So the memory never runs full although the cards
   take less than the frames bring, and both cards always find a frame waiting. The queue's head belongs to the
   writing tasks, which change it under queue_sem (two cards): so does this. */
static NO_THREAD_SAFETY_ANALYSIS
void sat21_drop(void)
{
    struct lossless_test * lt = lossless_test5_get();
    if (!lt || !lt->sat_on || !card_spanning || raw_recording_state != RAW_RECORDING)
    {
        return;
    }
    int keep = lt->sat_keep > 0 ? lt->sat_keep : 2;
    for (int n = 0; n < 4 && count_free_slots() < keep; n++)
    {
        int slot_index = -1;
        take_semaphore(queue_sem, 0);
        if (writing_queue_head != writing_queue_tail)
        {
            int s = writing_queue[writing_queue_head];
            if (slots[s].status == SLOT_FULL && !slots[s].is_meta)
            {
                slot_index = s;
                INC_MOD(writing_queue_head, COUNT(writing_queue));
            }
        }
        give_semaphore(queue_sem);
        if (slot_index < 0)
        {
            break;                      /* nothing waits that could go */
        }
        sat22_occupancy(lt);            /* version 22: before the frame goes */
        free_slot(slot_index);
        lt->sat_dropped++;
    }
}

/* version 24 (lossless_test.h, sat_pair; lean_view.h): the frame a writing task takes. Called with queue_sem held;
   w_head .. w_tail: the waiting frames, the oldest first. When the other task is in a write call and the oldest
   waiting frame lies in a 32 MB block of memory that call reads from, the first of the next waiting frames that
   does not comes to the front of the queue (those before it keep their order). Only frames that are ready. */
static NO_THREAD_SAFETY_ANALYSIS
void pair24_pick(struct lossless_test * lt, int thread, int w_head, int w_tail)
{
    int other = (thread & 1) ^ 1;
    uint32_t other_lo = lt->wr_lo[other], other_hi = lt->wr_hi[other];
    uint32_t lo[PAIR24_LOOK], hi[PAIR24_LOOK];
    uint32_t om, fm = 0, m0;
    int n = 0, k;
    if (lt->sat_pair == 2 && lt->fill_addr)
    {
        /* version 24.4: the blocks the compressing task is filling (the frame memory it writes to now, as far
           as a frame goes) */
        uint32_t fa = lt->fill_addr;
        fm = pair24_blocks(fa, fa + (uint32_t) (spread_est > 0 ? spread_est : max_frame_size));
    }
    if (!other_hi && !fm)
    {
        return;                         /* the other task is not in a write call */
    }
    for (int i = w_head; i != w_tail && n < PAIR24_LOOK; INC_MOD(i, COUNT(writing_queue)))
    {
        int s = writing_queue[i];
        if (slots[s].status != SLOT_FULL || slots[s].is_meta)
        {
            break;                      /* nothing is taken past a frame that is not ready, or past a block that is no frame */
        }
        lo[n] = (uint32_t) slots[s].ptr;
        hi[n] = lo[n] + (uint32_t) (slots[s].size - slots[s].pad_size);
        n++;
    }
    if (!n)
    {
        return;
    }
    om = other_hi ? pair24_blocks(other_lo, other_hi) : 0;
    m0 = pair24_blocks(lo[0], hi[0]);
    if (other_hi)
    {
        lt->pair_picks++;
        lt->pair_ready[n > 4 ? 3 : n - 1]++;    /* version 24.3: how many were ready */
        if (m0 & om)
        {
            lt->pair_clash++;
        }
    }
    if (!(m0 & om) && (m0 & fm))
    {
        lt->pair_fill++;                /* version 24.4 */
    }
    if (!(m0 & (om | fm)))
    {
        return;                         /* the oldest one lies elsewhere */
    }
    if (!lt->sat_pair)
    {
        return;                         /* counted only */
    }
    k = pair24_choose2(lo, hi, n, om, fm);
    if (k > 0)
    {
        pair24_to_front(writing_queue, COUNT(writing_queue), w_head, k);
        if (m0 & om)
        {
            lt->pair_moved++;
        }
        else
        {
            lt->pair_fill_moved++;
        }
    }
}

/* version 9: a write to a card has returned (the recording tasks) */
static void wr9_note(int thread, uint32_t t0, int ms, int bytes, int frames, int free_slots)
{
    struct lossless_test * lt = lossless_test5_get();
    if (lt)
    {
        uint32_t old = cli();
        int i = lt->wr_n++;
        sei(old);
        struct lossless_test_wr * w = &lt->wr[(uint32_t) i % LOSSLESS_TEST_TRACE];
        w->t0 = t0;
        w->ms = ms;
        w->bytes = bytes;
        w->info = (thread & 1) | ((frames & 0xFF) << 8) | ((free_slots & 0xFF) << 16);
    }
}

static void cap_trace_vsync(uint32_t arm, int frame, void * got)
{
    struct lossless_test * lt = lossless_test5_get();
    if (lt)
    {
        struct lossless_test_vs * v = &lt->vs[(uint32_t) lt->vs_n % LOSSLESS_TEST_TRACE];
        v->t = GET_DIGIC_TIMER();
        arm9_trace(lt, &lt->va[(uint32_t) lt->vs_n % LOSSLESS_TEST_TRACE], v->t);
        if (arm9_end_set)
        {
            /* the capture of the next frame is already started: the channel as "readout done" found it */
            v->ptr = arm9_end_ptr;
            v->state = 0;
            arm9_end_set = 0;
        }
        else
        {
            v->ptr = edmac_get_pointer(raw_write_chan);
            v->state = edmac_get_state(raw_write_chan);
        }
        v->arm = arm;
        v->frame = frame;
        v->got = (uint32_t) CACHEABLE(got);
        cap_sig(&v->sig[0], got, 64);
        cap_sig(&v->sig[2], got, raw_info.height / 2);
        cap_sig(&v->sig[4], got, raw_info.height - 4);
        lt->vs_n++;
    }
}

static struct lossless_test_cp * cap_trace_comp(int clip_frame, int buf, uint32_t t0)
{
    struct lossless_test * lt = lossless_test5_get();
    struct lossless_test_cp * c;
    if (!lt || !clip_frame)
    {
        return 0;
    }
    c = &lt->cp[(uint32_t) lt->cp_n % LOSSLESS_TEST_TRACE];
    c->t0 = t0;
    c->ptr0 = edmac_get_pointer(raw_write_chan);
    c->t1 = c->ptr1 = 0;
    c->size = 0;
    c->buf = buf;
    c->frame = clip_frame;
    c->done = 0;
    cap_sig(c->sig, fullsize_buffers[buf & 1], raw_info.height / 2);
    lt->cp_n++;
    return c;
}

/* version 7: a frame of a clip that is not taken, for the test module (lossless_test.h) */
static void clip_err_note(int code, int clip_frame, int buf, int bytes, uint32_t us)
{
    struct lossless_test * lt = lossless_test5_get();
    if (lt && clip_frame)
    {
        lt->clip_err_code = code;
        lt->clip_err_frame = clip_frame;
        lt->clip_err_buf = buf;
        lt->clip_err_bytes = bytes;
        lt->clip_err_us = us;
        lt->clip_err_count++;
    }
}

/* ---- version 24.2: the encoder's "lean re-arm": the trial ----
   For the test module (lossless_test.h, REARM_...; the encoder's side is in silent/lossless.c). While the recorder
   is idle, before one of its own test compressions, one frozen raw frame is compressed four times: frame 0 by
   lossless_compress_raw_rectangle (Canon's whole sequence, the reference), frames 1 to 3 as a group with the engine
   resources locked once and the variant's set-up and stop. Every output memory gets a mark every REARM_MARK_BYTES
   before it is used, so that bytes the encoder did not write cannot pass for the reference's; sizes and check sums
   over every output byte are compared after the group (the sums take a few hundred ms: the resources are not held
   for them). Nothing of it is recorded; a clip's frames never come here. */
extern int lossless_rearm_begin(void);
extern int lossless_rearm_frame(struct memSuite * dst_suite, void * src, int src_width, int src_x, int src_y,
                                int width, int height, int variant, int place, struct lossless_rearm_frame * rf);
extern void lossless_rearm_end(void);
extern void lossless_rearm_settle(void);
/* version 24.3: the lean re-arm for the frames of a clip (silent/lossless.c) */
extern int lossless_rearm_clip_begin(void);
extern void lossless_rearm_clip_end(void);
extern int lossless_rearm_clip_frame(struct memSuite * dst_suite, void * src, int src_width, int src_x, int src_y,
                                     int width, int height, struct lossless_rearm_frame * rf);
static int rc243_off = 0;               /* the group could not begin or a frame failed: Canon's sequence for the
                                           rest of this clip */

#define REARM_MARK          0xA5C30000u
#define REARM_MARK_BYTES    1024            /* from one mark to the next */
#define REARM_SUM_BYTES     (128 * 1024)    /* summed between two sleeps (the compressing task has the EVF task's priority) */
#define REARM_COPY_BYTES    (1024 * 1024)   /* copied between two sleeps */

static void * rearm_frozen = 0;             /* the full-size buffer that holds the frozen raw frame, ... */
static int rearm_frozen_bytes = 0;          /* ... and the frame's size */

static void rearm_mark(void * mem, int bytes)
{
    uint32_t * p = UNCACHEABLE(mem);
    int step = REARM_MARK_BYTES / 4;
    for (int i = 0; i < bytes / 4; i += step)
    {
        p[i] = REARM_MARK | ((uint32_t) (i / step) & 0xFFFF);
    }
}

/* two sums over `bytes` bytes (the second depends on the order of the words), read through the uncached address:
   what the encoder's channel wrote, not what the processor's cache may hold of that memory */
static void rearm_sum(void * mem, int bytes, uint32_t * sum)
{
    const uint32_t * p = UNCACHEABLE(mem);
    uint32_t a = 0, b = 0;
    int words = bytes / 4, i = 0;
    while (i < words)
    {
        int end = MIN(words, i + REARM_SUM_BYTES / 4);
        for (; i < end; i++)
        {
            a += p[i];
            b += a;
        }
        if (i < words)
        {
            msleep(10);
        }
    }
    if (bytes & 3)
    {
        a += p[words] & (0xFFFFFFFFu >> (8 * (4 - (bytes & 3))));
        b += a;
    }
    sum[0] = a;
    sum[1] = b;
}

/* called by the compressing task with the message of a test compression while idle (slot 0 is "capturing") */
NO_THREAD_SAFETY_ANALYSIS
static void rearm_trial(struct lossless_test * lt)
{
    struct lossless_rearm * r = &lt->rearm;
    struct memSuite * suite[REARM_FRAMES - 1] = { 0, 0, 0 };
    void * out[REARM_FRAMES - 1] = { 0, 0, 0 };
    int variant = lt->rearm_ask;
    int enc_x = (skip_x + 7) & ~7, enc_y = skip_y & ~1;
    int room = max_frame_size - VIDF_HDR_SIZE;
    int found = 0, size0 = 0, lock, timed_out = 0;
    uint32_t t;

    memset(r, 0, sizeof(*r));
    r->variant = variant;
    r->x = enc_x;
    r->y = enc_y;
    r->w = res_x;
    r->h = res_y;
    r->in_addr = (uint32_t) (uintptr_t) rearm_frozen;
    r->result = REARM_REFUSED;
    if (variant < 1 || variant > REARM_VARIANTS)
    {
        r->why = 1;
        goto done;
    }
    if (!rearm_frozen || rearm_frozen != fullsize_buffers[0] || fullsize_buffers[0] == fullsize_buffers[1]
        || rearm_frozen_bytes != raw_info.width * raw_info.height * 14 / 8)
    {
        r->why = 2;                     /* no frozen raw frame (or the buffers were made anew since) */
        goto done;
    }
    /* three frame memories: the one of this test compression and the next two whole free ones */
    for (int k = 0; k < total_slot_count && found < REARM_FRAMES - 1; k++)
    {
        if (slots[k].ptr && slots[k].size >= max_frame_size
            && slots[k].status == (found ? SLOT_FREE : SLOT_CAPTURING))
        {
            out[found++] = (void *) ((char *) slots[k].ptr + VIDF_HDR_SIZE);
        }
        else if (!found)
        {
            break;                      /* the first one has to be slot 0 */
        }
    }
    if (found < REARM_FRAMES - 1 || room < 65536)
    {
        r->why = 3;
        goto done;
    }
    for (int k = 0; k < REARM_FRAMES - 1; k++)
    {
        suite[k] = CreateMemorySuite(out[k], max_frame_size, 0);
        if (!suite[k])
        {
            r->why = 4;
            goto done;
        }
        rearm_mark(out[k], room);
    }

    /* frame 0: Canon's whole sequence, by the recorder's own routine and timed by its own record */
    lt->probe = 0;
    lt->count = 0;
    lt->probe = 1;
    size0 = lossless_compress_raw_rectangle(suite[0], rearm_frozen, raw_info.width, enc_x, enc_y, res_x, res_y);
    lt->probe = 0;
    if (lt->count == 1)
    {
        const struct lossless_test_frame * tf = &lt->f[0];
        r->f[0].t_call      = tf->t_call;
        r->f[0].t_prepared  = tf->t_prepared;
        r->f[0].t_start     = tf->t_start;
        r->f[0].t_started   = tf->t_started;
        r->f[0].t_cbr       = tf->t_cbr;
        r->f[0].t_woken     = tf->t_woken;
        r->f[0].t_stopped   = tf->t_stopped;
        r->f[0].t_end       = tf->t_end;
        r->f[0].err         = tf->err;
    }
    r->f[0].size = size0;
    r->frames = 1;
    if (size0 <= 0 || size0 > room)
    {
        r->result = REARM_REF_BAD;
        goto done;
    }
    rearm_sum(out[0], size0, r->f[0].sum);
    r->f[0].first = *(uint32_t *) UNCACHEABLE(out[0]);
    rearm_mark(out[0], room);           /* the group's last frame goes here */

    /* frames 1 to 3: the resources locked once, the variant's set-up and stop; into memories 1, 2 and 0 */
    t = GET_DIGIC_TIMER();
    lock = lossless_rearm_begin();
    r->lock_us = (GET_DIGIC_TIMER() - t) & 0xFFFFF;
    if (lock)
    {
        r->result = REARM_LOCK;
        r->why = lock;
        goto done;
    }
    for (int k = 1; k < REARM_FRAMES && !timed_out; k++)
    {
        lossless_rearm_frame(suite[k % (REARM_FRAMES - 1)], rearm_frozen, raw_info.width, enc_x, enc_y, res_x, res_y,
                             variant, k - 1, &r->f[k]);
        r->frames = k + 1;
        timed_out = r->f[k].err != 0;
    }
    t = GET_DIGIC_TIMER();
    lossless_rearm_end();
    r->unlock_us = (GET_DIGIC_TIMER() - t) & 0xFFFFF;
    if (timed_out)
    {
        lossless_rearm_settle();
    }

    /* the group's bytes against the reference's */
    r->result = REARM_OK;
    for (int k = 1; k < r->frames; k++)
    {
        struct lossless_rearm_frame * f = &r->f[k];
        void * o = out[k % (REARM_FRAMES - 1)];
        if (f->size > 0 && f->size <= room)
        {
            rearm_sum(o, f->size, f->sum);
        }
        f->first = *(uint32_t *) UNCACHEABLE(o);
        if (f->err)
        {
            r->result = REARM_WAIT;
        }
        else if (r->result == REARM_OK
                 && (f->size != size0 || f->sum[0] != r->f[0].sum[0] || f->sum[1] != r->f[0].sum[1]))
        {
            r->result = REARM_DIFF;
        }
    }

done:
    for (int k = 0; k < REARM_FRAMES - 1; k++)
    {
        if (suite[k])
        {
            DeleteMemorySuite(suite[k]);
        }
    }
    lt->rearm_ask = 0;
    lt->rearm_done++;
}

/* ---- version 25: one compression of the frozen raw frame while idle (lossless_test.h, V25_...) ----
   For the test module's tests A1-A3 (handover/BUILD_ORDER_v25.md). Called by the compressing task with the message of a
   test compression while idle, like rearm_trial. The frozen raw frame (mlv_lite_rearm_input) is compressed once into the
   free whole frame memory the test module names, with the table and scan word it has set; the output stays there for
   the test module to decode (nothing uses free frame memories while the recorder is idle). V25_SHORT gives the encoder
   only the first `room` bytes of that memory and fills the rest with a pattern before: afterwards the pattern words the
   encoder changed are counted (does it write past the end of its memory?). Everything stays within that frame memory.
   Nothing of it is recorded; a clip's frames never come here. */
extern uint32_t edmac_write_chan;

static void v25_fill(uint32_t * p, int words)
{
    for (int i = 0; i < words; i++)
    {
        p[i] = V25_PAT | ((uint32_t) i & 0xFFFF);
        if ((i & 0x3FFFF) == 0x3FFFF)
        {
            msleep(10);                 /* every MB: the compressing task has the EVF task's priority */
        }
    }
}

static void v25_look(const uint32_t * p, int words, struct lossless_v25 * v, uint32_t at)
{
    for (int i = 0; i < words; i++)
    {
        if (p[i] != (V25_PAT | ((uint32_t) i & 0xFFFF)))
        {
            if (!v->pat_changed)
            {
                v->pat_first = at + 4 * (uint32_t) i;
            }
            v->pat_last = at + 4 * (uint32_t) i;
            v->pat_changed++;
        }
        if ((i & 0x3FFFF) == 0x3FFFF)
        {
            msleep(10);
        }
    }
}

NO_THREAD_SAFETY_ANALYSIS
static void v25_trial(struct lossless_test * lt)
{
    struct lossless_v25 * v = &lt->v25;
    int op = lt->v25_ask, want = v->mem, room = v->room;
    int mem_bytes = max_frame_size - VIDF_HDR_SIZE;
    int n = 0, errs = lt->err_count;
    char * out = 0;
    struct memSuite * suite = 0;
    uint32_t t;

    memset(v, 0, sizeof(*v));
    v->op = op;
    v->mem = want;
    v->room = room;
    v->x = (uint32_t) ((skip_x + 7) & ~7);
    v->y = (uint32_t) (skip_y & ~1);
    v->w = (uint32_t) res_x;
    v->h = (uint32_t) res_y;
    v->in_addr = (uint32_t) (uintptr_t) rearm_frozen;
    v->pred_word = lt->pred_word;
    v->table = (uint32_t) (uintptr_t) lt->table;
    if (op != V25_COMPRESS && op != V25_SHORT)
    {
        v->why = 4;
        goto done;
    }
    if (!rearm_frozen || rearm_frozen != fullsize_buffers[0] || fullsize_buffers[0] == fullsize_buffers[1]
        || rearm_frozen_bytes != raw_info.width * raw_info.height * 14 / 8)
    {
        v->why = 1;                     /* no frozen raw frame (or the buffers were made anew since) */
        goto done;
    }
    for (int k = 0; k < total_slot_count; k++)
    {
        if (slots[k].ptr && slots[k].size >= max_frame_size && slots[k].status == SLOT_FREE)
        {
            if (n == want)
            {
                out = (char *) slots[k].ptr + VIDF_HDR_SIZE;
                break;
            }
            n++;
        }
    }
    if (!out)
    {
        v->why = 2;
        goto done;
    }
    if (op == V25_SHORT)
    {
        if (room < 65536 || room > mem_bytes - 65536 || (room & 4095))
        {
            v->why = 4;
            goto done;
        }
        v->pat_words = (uint32_t) ((mem_bytes - room) / 4);
        v25_fill((uint32_t *) UNCACHEABLE(out + room), (int) v->pat_words);
    }
    else
    {
        room = mem_bytes & ~4095;
    }
    suite = CreateMemorySuite(out, room, 0);
    if (!suite)
    {
        v->why = 3;
        goto done;
    }
    t = GET_DIGIC_TIMER();
    v->size = lossless_compress_raw_rectangle(suite, rearm_frozen, raw_info.width, (int) v->x, (int) v->y, res_x, res_y);
    v->us = (GET_DIGIC_TIMER() - t) & 0xFFFFF;
    v->wr_addr = edmac_get_pointer(edmac_write_chan);
    v->err = lt->err_count != errs ? lt->err_code : 0;
    if (v->size == -2)
    {
        /* the wait for the encoder ran out: a "complete" call that comes late must not be taken for the next one's */
        lossless_rearm_settle();
    }
    v->out = (uint32_t) (uintptr_t) out;
    v->mem_bytes = (uint32_t) mem_bytes;
    v->first = *(volatile uint32_t *) UNCACHEABLE(out);
    if (v->size > 1 && v->size <= mem_bytes)
    {
        const volatile uint8_t * e = (const volatile uint8_t *) UNCACHEABLE(out + v->size - 2);
        v->end2 = ((uint32_t) e[0] << 8) | e[1];
    }
    if (v->size > 0)
    {
        rearm_sum(out, MIN(v->size, room), v->sum);
    }
    if (op == V25_SHORT)
    {
        v25_look((const uint32_t *) UNCACHEABLE(out + room), (int) v->pat_words, v, (uint32_t) room);
    }

done:
    if (suite)
    {
        DeleteMemorySuite(suite);
    }
    lt->v25_ask = 0;
    lt->v25_done++;
}
/* ---- version 25: end of the trial ---- */

/* for the test module. op 1: the camera's raw frame of this moment is copied into the recorder's own full-size
   buffer, where it stays (nothing writes that buffer while the recorder is idle): the trials' input. Any op:
   sum[0..1] = the check sums of that copy, info[0] = its bytes, info[1] = its address. Returns 1 when there is a
   frozen frame. Only while the recorder is idle; holds settings_sem, so the buffers stay where they are. */
NO_THREAD_SAFETY_ANALYSIS
int mlv_lite_rearm_input(int op, uint32_t * sum, uint32_t * info)
{
    int ok = 0, bytes;
    if (!sum || !info || !compress_mq || !RAW_IS_IDLE || take_semaphore(settings_sem, 5000))
    {
        return 0;
    }
    bytes = raw_info.width * raw_info.height * 14 / 8;
    if (RAW_IS_IDLE && fullsize_buffers[0] && fullsize_buffers[1] && fullsize_buffers[0] != fullsize_buffers[1]
        && bytes > 0 && bytes <= configured_fullres_buf_size)
    {
        if (op == 1)
        {
            char * dst = UNCACHEABLE(fullsize_buffers[0]);
            const char * src = UNCACHEABLE(fullsize_buffers[1]);
            for (int at = 0; at < bytes; at += REARM_COPY_BYTES)
            {
                memcpy(dst + at, src + at, MIN(REARM_COPY_BYTES, bytes - at));
                msleep(10);
            }
            rearm_frozen = fullsize_buffers[0];
            rearm_frozen_bytes = bytes;
        }
        if (rearm_frozen == fullsize_buffers[0] && rearm_frozen_bytes == bytes)
        {
            rearm_sum(rearm_frozen, bytes, sum);
            info[0] = (uint32_t) bytes;
            info[1] = (uint32_t) (uintptr_t) rearm_frozen;
            ok = 1;
        }
    }
    give_semaphore(settings_sem);
    return ok;
}
/* ---- version 24.2: end of the trial ---- */

/* version 23: the size of the last frame the encoder made in this clip (lossless_test.h, sat_stale) */
static int sat23_size = 0;

static void compress_task()
{
    /* version 12: the task may be made anew with another priority (comp_prio_apply); the queue stays */
    if (!compress_mq)
    {
        compress_mq = msg_queue_create("compress_mq", 10);
    }
    ASSERT(compress_mq);
    comp_task_alive = 1;

    /* fixme: setting size 0x41a100, 0x41a200 or nearby value results in lockup, why?! */
    /* fixme: will overflow if the input data is not a valid image */

    /* run forever */
    while (1)
    {
        uint32_t msg;
        struct lossless_test * lt12 = lossless_test5_get();
        if (lt12)
        {
            lt12->c_stage = 0;          /* version 12: waiting for a frame */
            lt12->c_stage_us = GET_DIGIC_TIMER();
        }
        msg_queue_receive(compress_mq, (struct event**)&msg, 0);
        if (lt12)
        {
            lt12->c_stage = 1;          /* setting up, until the encoder runs (lossless.c: 2, then 3) */
            lt12->c_stage_us = GET_DIGIC_TIMER();
        }

        if (msg == (uint32_t) COMP_MSG_QUIT)
        {
            /* version 12: this task ends; comp_prio_apply makes the next one */
            comp_task_alive = 0;
            return;
        }

        if (msg == (uint32_t) INT_MAX)
        {
            /* start recording */
            sat23_size = 0;             /* version 23 */
            rc243_off = 0;              /* version 24.3 */
            {
                /* version 24: no write call runs yet, no frame memory is being filled */
                struct lossless_test * lt24 = lossless_test5_get();
                if (lt24)
                {
                    lt24->wr_hi[0] = lt24->wr_hi[1] = 0;
                    lt24->fill_addr = 0;
                }
            }

            if (OUTPUT_COMPRESSION == 0)
            {
                /* get exclusive access to our edmac channels */
                edmac_memcpy_res_lock();
                printf("EDMAC copy resources locked.\n");
            }

            edmac_start_spy();

            continue;
        }

        if (msg == (uint32_t) INT_MIN)
        {
            /* stop_recording */
            lossless_rearm_clip_end();  /* version 24.3: nothing, unless the last frames held the engine resources */

            if (OUTPUT_COMPRESSION == 0)
            {
                /* exclusive edmac access no longer needed */
                edmac_memcpy_res_unlock();
                printf("EDMAC copy resources unlocked.\n");
            }

            edmac_stop_spy();

            continue;
        }

        int slot_index = msg & 0xFFFF;
        int fullsize_index = (msg >> 16) & 1;
        /* a frame of a clip: its number in the clip, and whether the next frame has already come */
        int clip_frame = (msg & COMP_MSG_CLIP) ? ++comp_taken : 0;
        int overrun = clip_frame && comp_posted > clip_frame;

        /* we must receive a slot marked as "capturing in progress" */
        ASSERT(slots[slot_index].status == SLOT_CAPTURING);
        ASSERT(slots[slot_index].ptr);

        void* out_ptr = slots[slot_index].ptr + VIDF_HDR_SIZE;
        void* fullSizeBuffer = fullsize_buffers[fullsize_index];
        {
            /* version 24: where the encoder writes now, for the test module's readings */
            struct lossless_test * lt24 = lossless_test5_get();
            if (lt24)
            {
                lt24->fill_addr = (uint32_t) slots[slot_index].ptr;
            }
        }

        edmac_start_clock = GET_DIGIC_TIMER();

        if (OUTPUT_COMPRESSION)
        {
            /* raw rows (UHD test, version 5; see rows_task): the last raw_rows rows of this frame are copied as
             * they are to the front of the slot, and the encoder puts the rows above them after those (and a gap
             * of ROWS_GAP bytes: the rows begin up to 3 bytes into their place) */
            /* version 10: rows the capture has written to the front of this slot (or, in a control clip, nobody):
               whole rows of the raw frame, nothing to copy */
            int cap_rows = clip_frame ? (caprows_n[slot_index] & 0x7FFF) : 0;
            int raw_rows = cap_rows ? cap_rows : clip_frame ? rows_wanted() : 0;
            int raw_bytes = cap_rows ? caprows_area(cap_rows) : raw_rows * (res_x * 14 / 8);
            int raw_gap = (raw_rows && !cap_rows) ? ROWS_GAP : 0;
            void * jpg_ptr = out_ptr + raw_bytes + raw_gap;

            /* PackMem appears to require stricter memory alignment */
            ASSERT(((uint32_t)jpg_ptr & 0x3F) == 0);
            ASSERT((max_frame_size & 0xFFF) == 0);
            ASSERT((raw_bytes & 0xFFF) == 0);
            struct memSuite * outSuite = CreateMemorySuite(jpg_ptr, max_frame_size - raw_bytes - (raw_rows ? ROWS_LESS : 0), 0);
            ASSERT(outSuite);

            {
                /* version 24.2 (lossless_test.h, rearm_ask): the test module's trial of the encoder's "lean
                   re-arm", before a test compression while idle. Never with a frame of a clip. */
                struct lossless_test * lt242 = lossless_test5_get();
                if (lt242 && lt242->rearm_ask && !clip_frame && RAW_IS_IDLE)
                {
                    rearm_trial(lt242);
                }
                /* version 25 (lossless_test.h, v25_ask): one compression of the frozen frame for the test module */
                if (lt242 && lt242->v25_ask && !clip_frame && RAW_IS_IDLE)
                {
                    v25_trial(lt242);
                }
            }

            uint32_t comp_t0 = GET_DIGIC_TIMER();
            struct lossless_test_cp * cap = cap_trace_comp(clip_frame, fullsize_index, comp_t0);
            if (raw_rows && !cap_rows)
            {
                rows_start(out_ptr, fullSizeBuffer, raw_rows);
            }
            /* version 23: a part of the test module's "saturated clip" with the encoder idle (lossless_test.h,
               sat_stale): the frame keeps the size of the last one the encoder made in this clip and, after its
               raw rows, whatever that memory held. The cards get the same amount of data; the encoder, its
               set-up and its memory traffic are gone. Only for frames whose rows the capture has written. */
            struct lossless_test * lt23 = lossless_test5_get();
            int stale = lt23 && lt23->sat_on && lt23->sat_stale && clip_frame && cap_rows && sat23_size > 0
                && raw_recording_state == RAW_RECORDING;
            int compressed_size;
            if (stale)
            {
                compressed_size = sat23_size;
                lt23->stale_n++;
            }
            else
            {
                /* version 24.1 (lossless_test.h, probe_w / probe_h): a test compression while idle takes another
                   rectangle of the raw frame, for the encoder's time by width and height. Never a frame of a clip:
                   those are compressed as before. */
                int enc_x = (skip_x + 7) & ~7, enc_w = res_x, enc_h = res_y - raw_rows;
                if (lt23 && !clip_frame && RAW_IS_IDLE)
                {
                    int pw = (int) lt23->probe_w, ph = (int) lt23->probe_h;
                    if (pw >= 640 && pw <= raw_info.width && (pw & 7) == 0)
                    {
                        enc_w = pw;
                        if (enc_x + enc_w > raw_info.width)
                        {
                            enc_x = 0;          /* whole lines of the raw frame */
                        }
                    }
                    if (ph >= 240 && ph <= enc_h && (ph & 1) == 0)
                    {
                        enc_h = ph;
                    }
                    lt23->probe_done_w = (uint32_t) enc_w;
                    lt23->probe_done_h = (uint32_t) enc_h;
                }
                /* version 24.3 (lossless_test.h, rearm_clip): a clip's frame with the lean re-arm */
                int rc243 = lt23 && clip_frame && lt23->rearm_clip == REARM_V_NONE && !rc243_off;
                if (rc243 && lossless_rearm_clip_begin() != 0)
                {
                    lt23->rc_fail++;
                    rc243_off = 1;
                    rc243 = 0;
                }
                if (rc243)
                {
                    struct lossless_rearm_frame rf;
                    memset(&rf, 0, sizeof(rf));
                    compressed_size = lossless_rearm_clip_frame(
                        outSuite, fullSizeBuffer,
                        raw_info.width, enc_x, skip_y & ~1,
                        enc_w, enc_h, &rf
                    );
                    lt23->rc_n++;
                    lt23->rc_out_us += ((rf.t_end - rf.t_call) & 0xFFFFF) - ((rf.t_cbr - rf.t_started) & 0xFFFFF);
                    if (compressed_size == -3 && v25_mem_on && !rf.err)
                    {
                        /* version 25.2: a frame that did not fit its smaller memory (see below); the encoder completed
                           as always, so the group goes on */
                    }
                    else if (compressed_size <= 0)
                    {
                        /* the clip ends as with any frame the compressor failed on */
                        lt23->rc_fail++;
                        rc243_off = 1;
                        lossless_rearm_clip_end();
                    }
                }
                else
                {
                    lossless_rearm_clip_end();          /* nothing, unless the frames before held the resources */
                    compressed_size = lossless_compress_raw_rectangle(
                        outSuite, fullSizeBuffer,
                        raw_info.width, enc_x, skip_y & ~1,
                        enc_w, enc_h
                    );
                }
                if (compressed_size > 0 && clip_frame && cap_rows)
                {
                    sat23_size = compressed_size;
                }
            }
            if (cap_rows)
            {
                if (!stale)
                {
                    caprows_note(comp_t0);      /* the encoder's figures stay the encoder's */
                }
            }
            else if (raw_rows && !rows_finish(comp_t0, raw_rows))
            {
                /* the copy was not made (rows_task has been told to leave it): no complete frame; the clip ends
                   as with any frame the compressor failed on */
                if (compressed_size >= 0)
                {
                    compressed_size = -4;
                }
            }
            /* what the frame takes in the file: the raw rows (and the gap), then the compressed ones */
            int payload_size = compressed_size > 0 ? compressed_size + raw_bytes + raw_gap : compressed_size;
            /* 20-bit counter: the difference is right for anything shorter than 1.05 s.
               With raw rows: until both the encoder and the copy were done. */
            uint32_t comp_us = (GET_DIGIC_TIMER() - comp_t0) & 0xFFFFF;
            if (cap)
            {
                cap->t1 = GET_DIGIC_TIMER();
                cap->ptr1 = edmac_get_pointer(raw_write_chan);
                cap->size = payload_size;
                cap->done = 1;
            }
            if (!stale)
            {
                comp_timing_add(comp_us, payload_size);     /* version 23: the encoder's figures stay the encoder's */
            }
            if (compressed_size <= 0)
            {
                clip_err_note(compressed_size, clip_frame, fullsize_index, 0, comp_us);
            }
            if (clip_frame)
            {
                /* done in time? (see comp_overrun) */
                uint32_t old_int = cli();
                int later = comp_posted - clip_frame;
                uint32_t since = (GET_DIGIC_TIMER() - comp_post_us) & 0xFFFFF;
                sei(old_int);
                if (lt23)
                {
                    /* version 24.4 (lossless_test.h, rows_hi): how long after the next frame came this
                       compression ended. Behind by more than lag_limit: the coming captures are given rows_hi
                       raw rows (less work for the encoder), until a compression ends before the next frame. */
                    uint32_t lag244 = later > 0 ? since + (uint32_t) (later - 1) * (uint32_t) comp_period_us : 0;
                    lt23->lag_us = lag244;
                    if (later > 0)
                    {
                        lt23->lag_n++;
                    }
                    if (lag244 > lt23->lag_max)
                    {
                        lt23->lag_max = lag244;
                    }
                    if (lt23->rows_hi && lag244 > lt23->lag_limit)
                    {
                        lag244_on = 1;
                    }
                    else if (later <= 0)
                    {
                        lag244_on = 0;
                    }
                }
                if (later > 1 || (later == 1 && comp_period_us && since * 10 > (uint32_t) comp_period_us * 9))
                {
                    overrun = 1;
                }
                if (overrun)
                {
                    comp_overrun++;
                    if (lt23)
                    {
                        lt23->over_n++;         /* version 24.3: for the test's phases */
                    }
                }
            }

            int compression_failed = 0;

            /* only report compression errors while recording
             * some of them appear during video mode switches
             * unlikely to cause actual trouble - silence them for now */
            if (compressed_size < 0)
            {
                compression_failed = 1;
                if (lt23 && v25_mem_on && clip_frame && compressed_size == -3)
                {
                    /* version 25.2: with the test's smaller frame memories, -3 (no JPEG at the start of the output) is a
                       frame that did not fit: the encoder wrote its output round and round within the memory it was
                       given (camera, 2026-12-06, test A3: 7,795,590 bytes into 2 MB, the channel stopped at 1,504,134 =
                       7,795,590 - 3 x 2 MB, nothing written past it). Not saved; the clip goes on with the table with
                       the length limits. */
                    if (!lt23->too_big_n)
                    {
                        lt23->too_big_first = (uint32_t) clip_frame;
                    }
                    lt23->too_big_n++;
                    if (lt23->table_safe && lt23->table && lt23->table != lt23->table_safe)
                    {
                        lt23->table = lt23->table_safe;
                    }
                    clip_err_note(-7, clip_frame, fullsize_index, 0, comp_us);
                }
                else if (!RAW_IS_IDLE)
                {
                    printf("Compression error %d at frame %d\n", compressed_size, frame_count-1);
                    buffer_full = 1;
                }
            }

            DeleteMemorySuite(outSuite);

            if (lt23 && clip_frame && compressed_size > 0 && !stale)
            {
                /* version 25 (lossless_test.h): a frame of a clip. Its JPEG part against the memory it was given, the
                   JPEG's end mark (FF D9 right before the size the encoder gives; on 2026-12-06 every recorded frame
                   had it there), and the guard: from the next frame on the table with the length limits */
                int room25 = max_frame_size - raw_bytes - (raw_rows ? ROWS_LESS : 0);
                int fits25 = payload_size <= max_frame_size - VIDF_HDR_SIZE - 4 && compressed_size <= room25;
                int eoi25 = 1, drop25 = 0;
                lt23->jpg_room = (uint32_t) room25;
                if ((uint32_t) compressed_size > lt23->jpg_max)
                {
                    lt23->jpg_max = (uint32_t) compressed_size;
                }
                if (fits25 && (lt23->table_safe || lt23->pred_word || v25_mem_on))
                {
                    const volatile uint8_t * e25 = (const volatile uint8_t *) UNCACHEABLE((uint8_t *) jpg_ptr + compressed_size - 2);
                    eoi25 = e25[0] == 0xFF && e25[1] == 0xD9;
                    if (!eoi25)
                    {
                        if (!lt23->eoi_bad_n)
                        {
                            lt23->eoi_first = (uint32_t) clip_frame;
                        }
                        lt23->eoi_bad_n++;
                    }
                }
                if (v25_mem_on && (!fits25 || !eoi25))
                {
                    /* with the smaller frame memories: not saved, the clip goes on */
                    if (!fits25)
                    {
                        if (!lt23->too_big_n)
                        {
                            lt23->too_big_first = (uint32_t) clip_frame;
                        }
                        lt23->too_big_n++;
                    }
                    drop25 = 1;
                }
                if (lt23->guard_bytes && (uint32_t) compressed_size > lt23->guard_bytes)
                {
                    if (!lt23->guard_n)
                    {
                        lt23->guard_first = (uint32_t) clip_frame;
                    }
                    lt23->guard_n++;
                }
                if (lt23->table_safe && lt23->table && lt23->table != lt23->table_safe
                    && (drop25 || (lt23->guard_bytes && (uint32_t) compressed_size > lt23->guard_bytes)))
                {
                    lt23->table = lt23->table_safe;
                }
                if (drop25)
                {
                    clip_err_note(fits25 ? -8 : -7, clip_frame, fullsize_index, payload_size, comp_us);
                    compression_failed = 1;
                }
            }

            if (!compression_failed)
            {
                if (payload_size >= frame_size_uncompressed)
                {
                    printf("\nCompressed size higher than uncompressed - corrupted frame?\n");
                    printf("Please reboot, then decrease vertical resolution in crop_rec menu.\n\n");
                    clip_err_note(-5, clip_frame, fullsize_index, payload_size, comp_us);
                    buffer_full = 1;
                    compression_failed = 1;
                }
                else if (payload_size > max_frame_size - VIDF_HDR_SIZE - 4)
                {
                    printf("Compressed size too high - too much detail or noise?\n");
                    printf("Consider using uncompressed 10/12-bit.\n");
                    clip_err_note(-6, clip_frame, fullsize_index, payload_size, comp_us);
                    buffer_full = 1;
                    compression_failed = 1;
                }
            }

            if (compression_failed)
            {
                free_slot(slot_index);
                continue;
            }

            if (1)
            {
                /* resize frame slots on the fly, to compressed size */
                if (!RAW_IS_IDLE)
                {
                    int file_size = payload_size;
                    {
                        /* version 24 (lossless_test.h, sat_pad): in the saturated clip a frame takes at least sat_pad
                           bytes in the file, so that the cards are given more than they take whatever the scene;
                           after the encoder's data comes whatever the memory held. The encoder's figures (above)
                           are of what it made. */
                        struct lossless_test * lt24 = lossless_test5_get();
                        if (lt24 && lt24->sat_on && lt24->sat_pad && clip_frame && raw_recording_state == RAW_RECORDING
                            && file_size > 0 && (uint32_t) file_size < lt24->sat_pad)
                        {
                            file_size = (int) lt24->sat_pad;
                            lt24->pad_n++;
                        }
                    }
                    shrink_slot(slot_index, MIN(file_size, max_frame_size - VIDF_HDR_SIZE - 4));
                    if (file_size != payload_size)
                    {
                        /* version 24.5: a frame made longer ends with whatever the memory held. When the frame
                           before it in this memory had the same length, that is the mark frame_add_checks put
                           there at this capture's start, and frame_check_saved called the whole frame "not
                           complete": a message and a beep for nearly every frame of the card test (camera
                           2026-12-06 13:47: 743 of 780 frames in the files). Those 4 bytes are filling only. */
                        struct lossless_test * lt245 = lossless_test5_get();
                        uint32_t end245 = ((uint32_t) MIN(file_size, max_frame_size - VIDF_HDR_SIZE - 4) + 3) & ~3;
                        volatile uint32_t * last245 = (volatile uint32_t *) (slots[slot_index].ptr + VIDF_HDR_SIZE + end245 - 4);
                        if (*last245 == FRAME_SENTINEL)
                        {
                            *last245 = 0;
                            if (lt245)
                            {
                                lt245->pad_mark_n++;
                            }
                        }
                    }
                    if (raw_rows)
                    {
                        /* in the file (rows_copy.h): the header says where the compressed data begin, and a tag in the
                           32 unused bytes after it says how many raw rows there are and where the first one begins */
                        uint32_t * tag = (uint32_t *) (slots[slot_index].ptr + sizeof(mlv_vidf_hdr_t));
                        ((mlv_vidf_hdr_t*)slots[slot_index].ptr)->frameSpace = VIDF_HDR_SIZE - sizeof(mlv_vidf_hdr_t) + raw_bytes + raw_gap;
                        if (cap_rows)
                        {
                            /* rows_copy.h: whole rows of the raw frame; where the first one begins, and the first
                               recorded pixel of a row */
                            tag[0] = (caprows_n[slot_index] & 0x8000) ? CAPROWS_NONE : CAPROWS_MAGIC;
                            tag[1] = cap_rows;
                            tag[2] = raw_info.pitch;
                            tag[3] = ((caprows_at[slot_index] - (uint32_t) CACHEABLE(slots[slot_index].ptr) - VIDF_HDR_SIZE) & 0xFF)
                                   | ((uint32_t) ((skip_x + 7) & ~7) << 16);
                            tag[4] = caprows_short[slot_index];     /* version 12: 1 = its capture was not at its end */
                        }
                        else
                        {
                            tag[0] = ROWS_MAGIC;
                            tag[1] = raw_rows;
                            tag[2] = res_x * 14 / 8;
                            tag[3] = rows_shift;
                        }
                    }
                }
                
                /* our old EDMAC check assumes frame sizes known in advance - not the case here */
                frame_fake_edmac_check(slot_index);
            }

            if (payload_size > 0)
            {
                measured_compression_ratio = (payload_size/128) * 100 / (frame_size_uncompressed/128);
            }
        }
        else
        {
            edmac_active = 1;
            edmac_copy_rectangle_cbr_start(
                (void*)out_ptr, fullSizeBuffer,
                raw_info.pitch,
                (skip_x+7)/8*BPP, skip_y/2*2,
                res_x*BPP/8, 0, 0, res_x*BPP/8, res_y,
                &edmac_cbr_r, &edmac_cbr_w, NULL
            );
        }
        
        /* mark it as completed */
        slots[slot_index].status = SLOT_FULL;
        sat21_drop();                   /* version 21: a "saturated clip" drops what the cards do not take */
    }
}

/* version 12: the compressing task at the priority the test module asks for (lossless_test.comp_prio). The task
   that runs is told to end, and one with the other priority is made in its place (same queue, same function).
   Called before a clip's writing tasks are made: nothing is being compressed then.
   Why: at the EVF task's priority (0x0F) the task was woken 2.0-3.4 ms after the encoder was done in every frame
   of the clip with the divider 12 (camera, 2026-12-04: it waited for the EVF task's work after "readout done"),
   and its own work kept "readout done" from the EVF task. */
static void comp_prio_apply(void)
{
    struct lossless_test * lt = lossless_test5_get();
    int want = lt ? lt->comp_prio : 0;
    if (!lt)
    {
        return;
    }
    if (want >= 0x0C && want <= 0x12 && want != comp_task_prio && comp_task_alive && compress_mq)
    {
        msg_queue_post(compress_mq, COMP_MSG_QUIT);
        for (int i = 0; i < 100 && comp_task_alive; i++)
        {
            msleep(10);
        }
        if (!comp_task_alive)
        {
            task_create("compress_task", want, 0x1000, compress_task, (void *) 0);
            for (int i = 0; i < 100 && !comp_task_alive; i++)
            {
                msleep(10);
            }
            if (comp_task_alive)
            {
                comp_task_prio = want;
            }
            else
            {
                /* not made: one with the old priority again */
                task_create("compress_task", comp_task_prio, 0x1000, compress_task, (void *) 0);
                for (int i = 0; i < 100 && !comp_task_alive; i++)
                {
                    msleep(10);
                }
            }
        }
    }
    lt->comp_prio_now = comp_task_alive ? comp_task_prio : -1;
}

static REQUIRES(LiveViewTask) FAST
void process_frame(int next_fullsize_buffer_pos)
{
    /* version 10: the slot the capture of this frame was given (split_rotate), and the rows it wrote there */
    int cap_slot = split_done;
    int cap_rows = (cap_slot >= 0 && split_done_at) ? split_done_rows : 0;
    uint32_t cap_at = split_done_at;
    int cap_short = split_done_short;
    split_done = -1;
    split_done_short = 0;

    /* skip the first frame(s) */
    if (frame_count <= 0)
    {
        frame_count++;
        split_give_back(cap_slot);
        return;
    }

    /* some modules may do some specific stuff right when we started recording */
    if (frame_count == 1)
    {
        mlv_rec_call_cbr(MLV_REC_EVENT_STARTED, NULL);
    }

    /* other modules can ask for some frames to skip, e.g. for syncing audio */
    if (skip_frames > 0)
    {
        skip_frames--;
        split_give_back(cap_slot);
        return;
    }
    
    if (edmac_active)
    {
        /* EDMAC too slow */
        NotifyBox(2000, "EDMAC timeout.");
        buffer_full = 1;
        split_give_back(cap_slot);
        return;
    }
    
    pre_record_vsync_step();
    
    /* where to save the next frame? version 10: in the slot its capture was given, if it was given one */
    if (cap_slot >= 0)
    {
        capture_slot = cap_slot;
    }
    else
    {
        capture_slot = choose_next_capture_slot(capture_slot);
        cap_rows = caprows_wanted(2);   /* a control clip: the place of the rows is kept, nobody writes them */
        cap_at = 0;
        if (cap_rows)
        {
            cap_rows |= 0x8000;
        }
    }

    if (capture_slot < 0 && raw_recording_state == RAW_PRE_RECORDING)
    {
        /* pre-recording? we can just discard frames as needed */
        do
        {
            pre_record_discard_frame();
            capture_slot = choose_next_capture_slot();
            skipped_frames++;
        }
        while (capture_slot < 0);
        bmp_printf(FONT_MED, 50, 50, "Skipped %d frames", skipped_frames);
    }

    if (capture_slot >= 0)
    {
        /* okay */
        slots[capture_slot].frame_number = frame_count;
        slots[capture_slot].pad_size = 0;
        slots[capture_slot].status = SLOT_CAPTURING;
        frame_add_checks(capture_slot);
        {
            /* version 24.3: captures by frame memory */
            struct lossless_test * lt243 = lossless_test5_get();
            if (lt243 && capture_slot < SAT243_SLOTS)
            {
                lt243->slot_caps[capture_slot]++;
            }
        }
        caprows_n[capture_slot] = cap_rows;
        caprows_short[capture_slot] = (cap_slot >= 0 && cap_short) ? 1 : 0;
        caprows_at[capture_slot] = cap_at ? cap_at : (uint32_t) CACHEABLE(slots[capture_slot].ptr) + VIDF_HDR_SIZE;
        caprows_count(cap_rows);

        if (raw_recording_state == RAW_PRE_RECORDING)
        {
            /* pre-recording before trigger? don't queue frames for writing */
            /* (do nothing here) */
        }
        else
        {
            /* send it for saving, even if it isn't done yet */
            /* (the recording thread will wait until it's done) */
            writing_queue[writing_queue_tail] = capture_slot;
            INC_MOD(writing_queue_tail, COUNT(writing_queue));
        }
    }
    else
    {
        /* card too slow */
        buffer_full = 1;
        return;
    }

    /* set VIDF metadata for this frame */
    vidf_hdr.frameNumber = slots[capture_slot].frame_number - 1;
    mlv_set_timestamp((mlv_hdr_t*)&vidf_hdr, mlv_start_timestamp);
    vidf_hdr.cropPosX = (skip_x + 7) & ~7;
    vidf_hdr.cropPosY = skip_y & ~1;
    vidf_hdr.panPosX = skip_x;
    vidf_hdr.panPosY = skip_y;
    *(mlv_vidf_hdr_t*)(slots[capture_slot].ptr) = vidf_hdr;

    //~ printf("saving frame %d: slot %d ptr %x\n", frame_count, capture_slot, ptr);

    /* copy current frame to our buffer and crop it to its final size */
    /* for some reason, compression cannot be started from vsync */
    /* let's delegate it to another task */
    ASSERT(compress_mq);
    comp_post_us = GET_DIGIC_TIMER();
    comp_posted++;
    /* advance to next frame (version 12: before the message - a compressing task above this one runs at once) */
    frame_count++;
    msg_queue_post(compress_mq, capture_slot | (next_fullsize_buffer_pos << 16) | COMP_MSG_CLIP);

    return;
}

static REQUIRES(LiveViewTask)
unsigned int FAST raw_rec_vsync_cbr(unsigned int unused)
{
    if (!raw_video_enabled) return 0;
    if (!compress_mq) return 0;
    if (!is_movie_mode()) return 0;

    arm9_vsync();                       /* version 9: the early capture start, when the test module asks for it */

    hack_liveview_vsync();
 
    /* panning window is updated when recording, but also when not recording */
    panning_update();

    if (!RAW_IS_RECORDING)
    {
        split_idle();                   /* version 10 */
        return 0;
    }
    /* version 8: where the capture armed at the vsync before stands, what the frame that has just ended holds
       (it is in the other buffer: the one process_frame hands to the compressor), and what is armed now */
    cap_trace_vsync(buffer_full ? 0 : (uint32_t) CACHEABLE(fullsize_buffers[fullsize_buffer_pos % 2]), frame_count,
                    fullsize_buffers[(fullsize_buffer_pos + 1) % 2]);
    if (!raw_lv_settings_still_valid()) { raw_recording_state = RAW_FINISHING; return 0; }
    if (buffer_full) return 0;
    
    /* double-buffering */
    raw_lv_redirect_edmac(fullsize_buffers[fullsize_buffer_pos % 2]);

    /* advance to next buffer for the upcoming capture */
    int next_fullsize_buffer_pos = (fullsize_buffer_pos + 1) % 2;

    /* version 10: the capture of the coming frame was not started at "readout done": it is started after this call */
    if (!split_rot)
    {
        split_rotate();
    }
    split_rot = 0;

    process_frame(next_fullsize_buffer_pos);

    fullsize_buffer_pos = next_fullsize_buffer_pos;

    return 0;
}

static REQUIRES(LiveViewTask)
unsigned int FAST raw_rec_vsync_setparam_cbr(unsigned int unused)
{
    if (use_h264_proxy() && (RAW_IS_PREPARING || RAW_IS_FINISHING))
    {
        /* blacken the H.264 frames that won't end up in the RAW clip */
        /* H.264 might contain a few more frames; important? */
        /* note: the new setting applies to next LiveView frame
         * so the first RAW frame would also end up black;
         * to skip it, we initialize frame_count with -1 */
        set_frame_shutter_timer(0);
        return CBR_RET_STOP;
    }

    return CBR_RET_CONTINUE;
}

static const char* get_cf_dcim_dir()
{
    static char dcim_dir[FIO_MAX_PATH_LENGTH];
    struct card_info * card = get_shooting_card();
    if ((is_dir("A:/") && !pref_card) || card_spanning || h264_proxy_menu) card = get_card(CARD_A);
    if (is_dir("A:/") && !card_spanning && !h264_proxy_menu && (pref_card == 1) && cam_dualcard) card = get_card(CARD_A);
    if (is_dir("B:/") && !card_spanning && !h264_proxy_menu && (pref_card == 2) && cam_dualcard) card = get_card(CARD_B);
    snprintf(dcim_dir, sizeof(dcim_dir), "%s:/DCIM/%03d%s", card->drive_letter, card->folder_number, get_dcim_dir_suffix());
    return dcim_dir;
}


static char* get_next_raw_movie_file_name()
{
    static char filename[100];

    struct tm now;
    LoadCalendarFromRTC(&now);

    for (int number = 0 ; number < 100; number++)
    {
        if (use_h264_proxy())
        {
            /**
             * Try to match Canon movie file names
             * Use the file number from the H.264 card; increment if there are duplicates
             */
            snprintf(filename, sizeof(filename), "%s/%s%04d.MLV", get_cf_dcim_dir(), get_file_prefix(), MOD(get_shooting_card()->file_number + number, 10000));
        }
        else
        {
            /**
             * Get unique file names from the current date/time
             * last field gets incremented if there's another video with the same name
             */
            snprintf(filename, sizeof(filename), "%s/M%02d-%02d%02d.MLV", get_cf_dcim_dir(), now.tm_mday, now.tm_hour, COERCE(now.tm_min + number, 0, 99));
        }
        
        /* already existing file? */
        uint32_t size;
        if( FIO_GetFileSize( filename, &size ) != 0 ) break;
        if (size == 0) break;
    }

    return filename;
}

/* Returns output to filename_out, which should have length MAX_PATH */
static void get_next_chunk_file_name(char* base_name, int chunk, char * filename_out, int thread)
{
    /* change file extension, according to chunk number: RAW, R00, R01 and so on */
    snprintf(filename_out, MAX_PATH, "%s", base_name);
    int len = strlen(filename_out);
    snprintf(filename_out + len - 2, 3, "%02d", chunk-1);

    /* Set drive letters for card spanning */
    if (card_spanning)
    {
        switch (thread)
        {
            case 0:
                filename_out[0] = 'A';
                break;
            case 1:
                filename_out[0] = 'B';
                break;
        }
    }
}

/* this tells the audio backend that we are going to record sound */
static ml_cbr_action h264_proxy_snd_rec_cbr (const char *event, void *data)
{
    uint32_t *status = (uint32_t*)data;
    
    if (use_h264_proxy() && sound_recording_enabled_canon())
    {
        *status = 1;
        return ML_CBR_STOP;
    }
    
    return ML_CBR_CONTINUE;
}

static REQUIRES(RawRecTask)
void init_mlv_chunk_headers(struct raw_info * raw_info)
{
    mlv_start_timestamp = mlv_set_timestamp(NULL, 0);

    uint64_t file_guid = mlv_generate_guid();

    for (int thread = 0; thread < MAX_WRITER_THREADS; ++thread)
    {
        memset(&file_hdr[thread], 0, sizeof(mlv_file_hdr_t));
        mlv_init_fileheader(&file_hdr[thread]);
        file_hdr[thread].fileGuid = file_guid;
        file_hdr[thread].fileNum = 0;
        file_hdr[thread].fileCount = 0; //autodetect
        file_hdr[thread].fileFlags = 4;
        file_hdr[thread].videoClass = MLV_VIDEO_CLASS_RAW |
            (OUTPUT_COMPRESSION ? MLV_VIDEO_CLASS_FLAG_LJ92 : 0);
        file_hdr[thread].audioClass = 0;
        file_hdr[thread].videoFrameCount = 0; //autodetect
        file_hdr[thread].audioFrameCount = 0;
        file_hdr[thread].sourceFpsNom = sensor_fps_x1000();
        file_hdr[thread].sourceFpsDenom = 1000;
    }
    memset(&rawi_hdr, 0, sizeof(mlv_rawi_hdr_t));
    mlv_set_type((mlv_hdr_t *)&rawi_hdr, "RAWI");
    mlv_set_timestamp((mlv_hdr_t *)&rawi_hdr, mlv_start_timestamp);
    rawi_hdr.blockSize = sizeof(mlv_rawi_hdr_t);
    rawi_hdr.xRes = res_x;
    rawi_hdr.yRes = res_y;
    rawi_hdr.raw_info = *raw_info;

    memset(&rawc_hdr, 0, sizeof(mlv_rawc_hdr_t));
    mlv_set_type((mlv_hdr_t *)&rawc_hdr, "RAWC");
    mlv_set_timestamp((mlv_hdr_t *)&rawc_hdr, mlv_start_timestamp);
    rawc_hdr.blockSize = sizeof(mlv_rawc_hdr_t);

    /* copy all fields from raw_capture_info */
    rawc_hdr.sensor_res_x = raw_capture_info.sensor_res_x;
    rawc_hdr.sensor_res_y = raw_capture_info.sensor_res_y;
    rawc_hdr.sensor_crop  = raw_capture_info.sensor_crop;
    rawc_hdr.reserved     = raw_capture_info.reserved;
    rawc_hdr.binning_x    = raw_capture_info.binning_x;
    rawc_hdr.skipping_x   = raw_capture_info.skipping_x;
    rawc_hdr.binning_y    = raw_capture_info.binning_y;
    rawc_hdr.skipping_y   = raw_capture_info.skipping_y;
    rawc_hdr.offset_x     = raw_capture_info.offset_x;
    rawc_hdr.offset_y     = raw_capture_info.offset_y;

    /* overwrite bpp relevant information */
    rawi_hdr.raw_info.bits_per_pixel = BPP;
    rawi_hdr.raw_info.pitch = rawi_hdr.raw_info.width * BPP / 8;

    /* scale black and white levels, minimizing the roundoff error */
    int black14 = rawi_hdr.raw_info.black_level;
    int white14 = rawi_hdr.raw_info.white_level;
    int bpp_scaling = (1 << (14 - BPP));
    rawi_hdr.raw_info.black_level = (black14 + bpp_scaling/2) / bpp_scaling;
    rawi_hdr.raw_info.white_level = (white14 + bpp_scaling/2) / bpp_scaling;

/* round trip analog gain bits reduction. Only EOSM for now. Setting registry flag. Hopefully not affection output. Connected with raw_lv_settings_still_valid() in raw.c */
if (cam_5d3_113 || cam_5d3_123)
{
/* 8bit */
    if (OUTPUT_8BIT && crop_preset_index) rawi_hdr.raw_info.white_level = 2250;
/* 9bit */
    if (OUTPUT_9BIT && crop_preset_index) rawi_hdr.raw_info.white_level = 2550;
/* 10bit */
    if (OUTPUT_10BIT && crop_preset_index) rawi_hdr.raw_info.white_level = (lens_info.raw_iso == ISO_100) ? 2840 : 2890;
/* 12bit */
    if (OUTPUT_12BIT && crop_preset_index) rawi_hdr.raw_info.white_level = 6000;
/* 14bit */
    if (!bitdepth && crop_preset_index) rawi_hdr.raw_info.white_level = 16200;

/* Set corrected iso when selected max iso preset in crop_rec.c */
    if (lens_info.raw_iso == 0x0) 
    {
    if (isoauto == 0x1) lens_info.iso = 400;
    if (isoauto == 0x2) lens_info.iso = 800;
    if (isoauto == 0x3) lens_info.iso = 1600;
    }
}
    mlv_fill_idnt(&idnt_hdr, mlv_start_timestamp);
    mlv_fill_expo(&expo_hdr, mlv_start_timestamp);
    mlv_fill_lens(&lens_hdr, mlv_start_timestamp);
    mlv_fill_rtci(&rtci_hdr, mlv_start_timestamp);
    mlv_fill_wbal(&wbal_hdr, mlv_start_timestamp);

    /* init MLV header for each frame (VIDF) */
    memset(&vidf_hdr, 0, sizeof(mlv_vidf_hdr_t));
    mlv_set_type((mlv_hdr_t*)&vidf_hdr, "VIDF");
    vidf_hdr.blockSize  = max_frame_size;
    vidf_hdr.frameSpace = VIDF_HDR_SIZE - sizeof(mlv_vidf_hdr_t);
}

static REQUIRES(RawRecTask)
int write_mlv_chunk_headers(FILE* f, int chunk, int thread)
{
    /* looks a bit cleaner not to have several return points */
    int fail = 0;
    
    /* all chunks contain the MLVI header */
    fail |= !mlv_write_hdr(f, (mlv_hdr_t *)&file_hdr[thread]);
    
    /* only the first chunk contains this information if nothing changes */
    if(chunk == 0)
    {
        fail |= !mlv_write_hdr(f, (mlv_hdr_t *)&rawi_hdr);
        fail |= !mlv_write_hdr(f, (mlv_hdr_t *)&rawc_hdr);
        fail |= !mlv_write_hdr(f, (mlv_hdr_t *)&idnt_hdr);
        fail |= !mlv_write_hdr(f, (mlv_hdr_t *)&expo_hdr);
        fail |= !mlv_write_hdr(f, (mlv_hdr_t *)&lens_hdr);
        fail |= !mlv_write_hdr(f, (mlv_hdr_t *)&rtci_hdr);
        fail |= !mlv_write_hdr(f, (mlv_hdr_t *)&wbal_hdr);
        fail |= mlv_write_vers_blocks(f, mlv_start_timestamp);
    }
    
    /* write all queued blocks, if any */
    uint32_t msg_count = 0;
    msg_queue_count(mlv_block_queue, &msg_count);
    
    for(uint32_t msg = 0; msg < msg_count; msg++)
    {
        mlv_hdr_t *block = NULL;

        /* there is a block in the queue, try to get that block */
        if(!msg_queue_receive(mlv_block_queue, &block, 0))
        {
            fail |= !mlv_write_hdr(f, block);
            free(block);
        }
    }
    
    /* any of the above writes failed, exit */
    if(fail)
    {
        return 0;
    }
    
    int hdr_size = FIO_SeekSkipFile(f, 0, SEEK_CUR);
    
    /* insert a null block so the header size is multiple of 512 bytes */
    mlv_hdr_t nul_hdr;
    mlv_set_type(&nul_hdr, "NULL");
    int padded_size = (hdr_size + sizeof(nul_hdr) + 511) & ~511;
    nul_hdr.blockSize = padded_size - hdr_size;
    if (FIO_WriteFile(f, &nul_hdr, nul_hdr.blockSize) != (int)nul_hdr.blockSize) return 0;
    
    return padded_size;
}

static GUARDED_BY(RawRecTask) int file_size_limit[MAX_WRITER_THREADS] = {0};  /* have we run into the 4GB limit? version 28.1: per card */
static volatile int mlv_chunk = 0;                             /* highest reserved MLV chunk index */

static int reserve_mlv_chunk()
{
    uint32_t old_int = cli();
    int chunk = ++mlv_chunk;
    sei(old_int);
    return chunk;
}

/* update the frame count and close the chunk */
static REQUIRES(RawRecTask)
void finish_chunk(FILE* f, int thread)
{
    file_hdr[thread].videoFrameCount = chunk_frame_count[thread];
    
    /* call the CBRs which may update fields */
    mlv_rec_call_cbr(MLV_REC_EVENT_BLOCK, (mlv_hdr_t *)&file_hdr[thread]);
    
    FIO_SeekSkipFile(f, 0, SEEK_SET);
    FIO_WriteFile(f, &file_hdr[thread], file_hdr[thread].blockSize);
    FIO_CloseFile(f);
    chunk_frame_count[thread] = 0;
}

/* a failed write may leave part of a block at the end of the file;
 * cover it with a NULL block, so the file still ends at a block boundary */
static REQUIRES(RawRecTask)
void cover_incomplete_block(FILE* f, int thread)
{
    /* 5D2 does not write anything if the call failed, but 5D3 writes exactly 4294967295 at the 4GB limit */
    int64_t pos = FIO_SeekSkipFile(f, 0, SEEK_CUR);
    if (pos > written_chunk[thread] + 1)
    {
        printf("Covering incomplete block.\n");
        FIO_SeekSkipFile(f, written_chunk[thread], SEEK_SET);
        mlv_hdr_t nul_hdr;
        mlv_set_type(&nul_hdr, "NULL");
        nul_hdr.blockSize = MAX(sizeof(nul_hdr), pos - written_chunk[thread]);
        nul_hdr.timestamp = 0;
        FIO_WriteFile(f, &nul_hdr, sizeof(nul_hdr));
    }
}

/* version 25.4: the next file of a clip on the SD card. Canon's SD driver refuses every read after one has failed (a
   flag in its state, sd_device[1] + 0x50: handover/EXPERIMENTS.md E29; the test module clears it before a clip and a log
   write since version 24.6). Camera, 2026-12-06 18:03 (version 25.3): the SD card's file change at 4 GB failed - the
   next file was not made, the clip ended at 63.9 s - and after the clip the test module found that flag up. So before
   the SD card's next file is made the flag is cleared (one RAM word of Canon's driver, only when the driver's state is
   where it is on the 5D3 1.2.3), and a file that was not made is tried once more. Counted for the test module
   (lossless_test.h, sd_unlatch_n, sd_create_retry_n). */
#define SD254_DEVICE        0x39960         /* sd_device (5D3 1.2.3): its second word points to the driver's state */
#define SD254_READ_BLK      0xFF6BC848      /* the state's first word: sdReadBlk */
#define SD285_RETRIES       8               /* version 28.5: SD groups written once more in a clip at most */
static int sd254_unlatch(void)
{
    uint32_t dev;
    if (!cam_5d3_123)
    {
        return 0;
    }
    dev = MEM(SD254_DEVICE + 4);
    if (dev <= 0x1000 || dev >= 0x2000000 || (dev & 3) || MEM(dev) != SD254_READ_BLK)
    {
        return 0;
    }
    if (MEM(dev + 0x50))
    {
        MEM(dev + 0x50) = 0;
        return 1;
    }
    return 0;
}

/* the next file of a clip with its headers (written_chunk[thread] set), or 0 when it could not be made; which of the two
   failed on the camera is NOT KNOWN (no file was left on the SD card), so the SD card tries both twice, 100 ms apart */
static FILE * next254(char * name, int next_chunk, int thread)
{
    struct lossless_test * lt = lossless_test5_get();
    int tries = (thread & 1) ? 2 : 1;
    for (int i = 0; i < tries; i++)
    {
        if (i)
        {
            msleep(100);
        }
        if ((thread & 1) && sd254_unlatch() && lt)
        {
            lt->sd_unlatch_n++;
        }
        FILE * g = FIO_CreateFile(name);
        if (!g)
        {
            continue;
        }
        file_hdr[thread].fileNum = next_chunk;
        written_chunk[thread] = write_mlv_chunk_headers(g, next_chunk, thread);
        if (written_chunk[thread])
        {
            if (i && lt)
            {
                lt->sd_create_retry_n++;
            }
            return g;
        }
        FIO_CloseFile(g);
        FIO_RemoveFile(name);
    }
    return 0;
}

/* version 24.6: what a file change at the 4 GB limit takes (lossless_test.h, chunk246_n ...): from split246_begin to
   split246_mid the header is written and the full file closed, from there to split246_end the next file is made
   and its headers written. Times over 0.9 s come from the millisecond clock. */
static uint32_t split246_m0[MAX_WRITER_THREADS], split246_t0[MAX_WRITER_THREADS];
static int split246_open[MAX_WRITER_THREADS];

static uint32_t split246_since(int thread)
{
    uint32_t ms = (uint32_t) get_ms_clock() - split246_m0[thread];
    uint32_t us = (GET_DIGIC_TIMER() - split246_t0[thread]) & 0xFFFFF;
    return ms > 900 ? ms * 1000 : us;
}

static void split246_begin(int thread)
{
    split246_m0[thread] = (uint32_t) get_ms_clock();
    split246_t0[thread] = GET_DIGIC_TIMER();
    split246_open[thread] = 1;
}

static void split246_mid(int thread)
{
    struct lossless_test * lt = lossless_test5_get();
    uint32_t us = split246_since(thread);
    if (lt && thread >= 0 && thread < 2 && split246_open[thread] && us > lt->chunk246_fin_us[thread])
    {
        lt->chunk246_fin_us[thread] = us;
    }
    split246_m0[thread] = (uint32_t) get_ms_clock();
    split246_t0[thread] = GET_DIGIC_TIMER();
}

static void split246_end(int thread)
{
    struct lossless_test * lt = lossless_test5_get();
    uint32_t us = split246_since(thread);
    if (!split246_open[thread])
    {
        return;
    }
    split246_open[thread] = 0;
    if (lt && thread >= 0 && thread < 2)
    {
        if (us > lt->chunk246_new_us[thread])
        {
            lt->chunk246_new_us[thread] = us;
        }
        lt->chunk246_n[thread]++;
        lt->chunk246_frame[thread] = (uint32_t) frame_count;
    }
}

/* This saves a group of frames, also taking care of file splitting if required.
   Parameter num_frames is meant for counting the VIDF blocks for updating MLVI header.
   On failure after closing the current chunk, *pf is set to 0 (the old handle is no longer valid).
 */
static REQUIRES(RawRecTask)
int write_frames_to_card(FILE** pf, void* ptr, int group_size, int num_frames, int thread)
{
    FILE* f = *pf;

    /* version 25.4 (lossless_test.h, sd_early): the SD card's task changes its file that many bytes before the limit,
       so that the two cards' file changes (0.6-0.7 s each) do not fall on the same moment (camera, 2026-12-06 18:03:
       both at frame 1530, 2 of 22 frame memories were left) */
    int64_t limit254 = 0xFFFFFFFFLL;
    {
        struct lossless_test * lt254 = lossless_test5_get();
        if (lt254 && (thread & 1) && lt254->sd_early < 0x40000000u)
        {
            limit254 -= (int64_t) lt254->sd_early;
        }
    }

    /* if we know there's a 4GB file size limit and we're about to exceed it, go ahead and make a new chunk */
    if (file_size_limit[thread] && written_chunk[thread] + group_size > limit254)
    {
        split246_begin(thread);
        finish_chunk(f, thread);
        split246_mid(thread);
        *pf = f = 0;
        int next_chunk = reserve_mlv_chunk();
        get_next_chunk_file_name(raw_movie_filename, next_chunk, chunk_filename[thread], thread);
        printf("About to reach 4GB limit.\n");
        printf("Creating new chunk: %s\n", chunk_filename[thread]);
        FILE* g = next254(chunk_filename[thread], next_chunk, thread);     /* version 25.4 */
        if (!g) return 0;
        
        written_total[thread] += written_chunk[thread];
        
        if (written_chunk[thread])
        {
            printf("Success!\n");
            *pf = f = g;
            split246_end(thread);
        }
        else
        {
            printf("New chunk didn't work. Card full?\n");
            FIO_CloseFile(g);
            FIO_RemoveFile(chunk_filename[thread]);
            return 0;
        }
    }
    
    int r;
    struct lossless_test * lt25 = lossless_test5_get();
    if (lt25 && lt25->split_write && lt25->sat_on && group_size >= 2 * 1024 * 1024)
    {
        /* version 25 (lossless_test.h, split_write): the same bytes in two write calls (test B3, H61: what one
           more call per frame costs the cards); the file is the same */
        int half = (group_size / 2) & ~511;
        r = FIO_WriteFile(f, ptr, half);
        if (r == half)
        {
            int r2 = FIO_WriteFile(f, (char *) ptr + half, group_size - half);
            r = r2 == group_size - half ? group_size : r2 > 0 ? half + r2 : half;
        }
        lt25->split_calls[thread & 1]++;
    }
    else
    {
        r = FIO_WriteFile(f, ptr, group_size);
    }

    if (r != group_size && (thread & 1) && written_chunk[thread] + group_size < 0xFFFFFFFF)
    {
        /* version 28.5 (E130): camera 2026-12-08 19:41 (28.4, T3): the SD card's write failed 44 s into the clip, about 1.4 GB
           into its file (not at 4 GB), and the clip ended; the test module's log writes to the SD card go through at the
           second try once Canon's read latch is cleared (E29, version 24.6). So: the latch cleared, the file set back to where
           this group began, the group written once more - at most SD285_RETRIES times a clip. Counted for the test module. */
        struct lossless_test * lt285 = lossless_test5_get();
        int latched = sd254_unlatch();
        if (lt285)
        {
            if (!lt285->sd_wr_fail_n)
            {
                lt285->sd_wr_first_ret = r;
            }
            lt285->sd_wr_fail_n++;
            lt285->sd_wr_latch_n += latched ? 1 : 0;
        }
        if (lt285 && lt285->sd_wr_retry_n < SD285_RETRIES)
        {
            lt285->sd_wr_retry_n++;
            msleep(20);
            if (FIO_SeekSkipFile(f, written_chunk[thread], SEEK_SET) == written_chunk[thread])
            {
                r = FIO_WriteFile(f, ptr, group_size);
                if (r == group_size)
                {
                    lt285->sd_wr_retry_ok++;
                }
            }
        }
    }

    if (r != group_size) /* 4GB limit or card full? */
    {
        printf("Write error.\n");
        
        /* failed, but not at 4GB limit, card must be full */
        if (written_chunk[thread] + group_size < 0xFFFFFFFF)
        {
            printf("Failed before 4GB limit. Card full?\n");

            if (card_spanning)
            {
                /* only this card failed; keep the queue, so the remaining frames
                 * (and this group) can still be saved on the other card.
                 * Hide the partial block, so these frames won't appear twice. */
                cover_incomplete_block(f, thread);
                return 0;
            }

            /* don't try and write the remaining frames, the card is full */
            writing_queue_head = writing_queue_tail;
            return 0;
        }
        
        file_size_limit[thread] = 1;
        {
            /* version 28.1: a card that wrote a file over 4 GB in the test module's T0 failed here all the same */
            struct lossless_test * lt281 = lossless_test5_get();
            if (lt281 && thread >= 0 && thread < 2 && (lt281->chunk_big & (1u << thread)))
            {
                lt281->big_fail_n[thread]++;
            }
        }
        
        /* We need to write a null block to cover to the end of the file if anything was written */
        /* otherwise the file could end in the middle of a block */
        cover_incomplete_block(f, thread);

        split246_begin(thread);
        finish_chunk(f, thread);
        split246_mid(thread);
        *pf = f = 0;
        /* try to create a new chunk */
        int next_chunk = reserve_mlv_chunk();
        get_next_chunk_file_name(raw_movie_filename, next_chunk, chunk_filename[thread], thread);
        printf("Creating new chunk: %s\n", chunk_filename[thread]);
        FILE* g = next254(chunk_filename[thread], next_chunk, thread);     /* version 25.4 */
        if (!g) return 0;
        
        written_total[thread] += written_chunk[thread];
        
        int r2 = written_chunk[thread] ? FIO_WriteFile(g, ptr, group_size) : 0;
        if (r2 == group_size) /* new chunk worked, continue with it */
        {
            printf("Success!\n");
            *pf = f = g;
            split246_end(thread);
            written_total[thread] += group_size;
            written_chunk[thread] += group_size;
            chunk_frame_count[thread] += num_frames;
        }
        else /* new chunk didn't work, card full */
        {
            printf("New chunk didn't work. Card full?\n");
            FIO_CloseFile(g);
            FIO_RemoveFile(chunk_filename[thread]);
            return 0;
        }
    }
    else
    {
        /* all fine */
        written_total[thread] += group_size;
        written_chunk[thread] += group_size;
        chunk_frame_count[thread] += num_frames;
    }
    
    return 1;
}

/* same as above; also remembers that this card failed */
static REQUIRES(RawRecTask)
int write_frames(FILE** pf, void* ptr, int group_size, int num_frames, int thread)
{
    if (!*pf)
    {
        /* file handle lost after a failed chunk switch */
        writer_failed[thread] = 1;
        return 0;
    }

    if (!write_frames_to_card(pf, ptr, group_size, num_frames, thread))
    {
        writer_failed[thread] = 1;
        return 0;
    }

    return 1;
}

/* card spanning: frame slots from a failed write, to be saved by the other writer */
static NO_THREAD_SAFETY_ANALYSIS
void retry_add_slot(int slot_index)
{
    uint32_t old_int = cli();
    if (retry_count < COUNT(retry_slots))
    {
        /* data is still in memory; mark it as ready to be written again */
        slots[slot_index].status = SLOT_FULL;
        retry_slots[retry_count] = slot_index;
        retry_count++;
    }
    sei(old_int);
}

/* card spanning: wait until the other writer sets flag[other] (or exits),
 * as long as it keeps making progress; give up after ~10 seconds without any written bytes */
static NO_THREAD_SAFETY_ANALYSIS
int wait_for_writer(int other, volatile int * flag)
{
    int64_t last_written = written_total[other];
    int idle = 0;

    while (!flag[other] && !writer_task_done[other])
    {
        if (idle++ >= 1000)
        {
            printf("Writer %d: no progress for 10 seconds.\n", other);
            return 0;
        }

        msleep(10);

        if (written_total[other] != last_written)
        {
            last_written = written_total[other];
            idle = 0;
        }
    }

    return 1;
}

/* save one frame slot after recording has stopped; returns 0 on write error */
static REQUIRES(RawRecTask)
int flush_one_slot(FILE** pf, int slot_index, int thread, int * last_processed_frame)
{
    if (slots[slot_index].status != SLOT_FULL)
    {
        /* compression failed (the slot was already given back) or did not finish in time:
         * there is no complete frame here, so do not write the slot to the file */
        printf("Slot %d: frame %d not saved (status %d).\n", slot_index, slots[slot_index].frame_number, slots[slot_index].status);
        bmp_printf( FONT_MED, 30, 110,
            "Slot %d: frame %d not saved ", slot_index, slots[slot_index].frame_number
        );
        alarm245(2, slots[slot_index].frame_number);
        if (!slots[slot_index].is_meta)
        {
            /* keep the frame order check below quiet for the next frame */
            (*last_processed_frame)++;
        }
        return 1;
    }

    /* video frame consistency checks only for VIDF */
    if(!slots[slot_index].is_meta)
    {
        int chk245 = frame_check_saved(slot_index);
        if (chk245 != 1)
        {
            bmp_printf( FONT_MED, 30, 110,
                "Data corruption at slot %d, frame %d ", slot_index, slots[slot_index].frame_number
            );
            alarm245(chk245 == 0 ? 1 : 0, slots[slot_index].frame_number);
        }

        if (slots[slot_index].frame_number != *last_processed_frame + 1 && !card_spanning) /* Why does the order matter!?? */
        {
            bmp_printf( FONT_MED, 30, 110,
                "Frame order error: slot %d, frame %d, expected %d ", slot_index, slots[slot_index].frame_number, *last_processed_frame + 1
            );
            beep();
        }
        (*last_processed_frame)++;

        /* if it's a VIDF, then it should be smaller than the max frame size when compression is enabled */
        if (OUTPUT_COMPRESSION)
        {
            ASSERT(slots[slot_index].size - slots[slot_index].pad_size < max_frame_size);
        }
    }

    slots[slot_index].status = SLOT_WRITING;

    if (indicator_display == INDICATOR_RAW_BUFFER) show_buffer_status();
    /* the unused tail of the slot (pad_size) stays in memory only */
    if (!write_frames(pf, slots[slot_index].ptr, slots[slot_index].size - slots[slot_index].pad_size, slots[slot_index].is_meta ? 0 : 1, thread))
    {
        /* leave it where it is (queue head or retry list), the other card may still save it */
        slots[slot_index].status = SLOT_FULL;
        NotifyBox(5000, (thread == 0) ? "Card Full" : "SD Card Full");
        beep();
        return 0;
    }

    free_slot(slot_index);
    return 1;
}

/* write remaining frames after recording has stopped
 * card spanning: CF does this first; SD only saves what CF could not */
static REQUIRES(RawRecTask)
void flush_queued_frames(FILE** pf, int thread, int * last_processed_frame)
{
    /* frames from a failed write on the other card come first */
    while (retry_done < retry_count)
    {
        bmp_printf( FONT_MED, 30, 110,
            "Saving frames from failed card... %d left  ", retry_count - retry_done
        );

        if (!flush_one_slot(pf, retry_slots[retry_done], thread, last_processed_frame))
        {
            return;
        }
        retry_done++;
    }

    /* H.264: we will be recording black frames during this time,
    * so there shouldn't be any starving issues - at least in theory */
    for (; writing_queue_head != writing_queue_tail; INC_MOD(writing_queue_head, COUNT(writing_queue)))
    {
        bmp_printf( FONT_MED, 30, 110,
            "Flushing buffers... %d frames left  ", MOD(writing_queue_tail - writing_queue_head, COUNT(writing_queue))
        );

        if (!flush_one_slot(pf, writing_queue[writing_queue_head], thread, last_processed_frame))
        {
            return;
        }
    }
}

extern thunk ErrCardForLVApp_handler;

/* note: called from raw_video_rec_task */
/* vsync does not run at this time, so we can take its role momentarily */
static REQUIRES(LiveViewTask)
void init_vsync_vars()
{
    frame_count = use_h264_proxy() ? -1 : 0;    /* see setparam_cbr */
    capture_slot = -1;
    split_idle();
    split_clip = 0;
    fullsize_buffer_pos = 0;
    edmac_active = 0;
    skipped_frames = 0;
}

static REQUIRES(RawRecTask) EXCLUDES(settings_sem)
void raw_video_rec_task(uint32_t thread)
{
    //~ console_show();
    /* locals */
    FILE* f = 0;
    int last_block_size = 0; /* for detecting early stops */
    int liveview_hacked = 0;
    int last_write_timestamp = 0;    /* last FIO_WriteFile call */        
    int last_processed_frame = 0;
    static int fps;

    written_total[thread] = 0; /* in bytes */
    chunk_filename[thread][0] = '\0';
    writing_time[thread] = 0;
    idle_time[thread] = 0;
    measured_write_speed_thread[thread] = 0;

    if (thread == 0)
    {
        /* We are main thread, so set things up... */

        /* make sure preview or raw updates are not running */
        /* (they won't start in RAW_PREPARING, but we might catch them running) */
        take_semaphore(settings_sem, 0);
        raw_recording_state = RAW_PREPARING;
        give_semaphore(settings_sem);
        start_refusal = MLV_LITE_START_OK;

        mlv_rec_call_cbr(MLV_REC_EVENT_PREPARING, NULL);

        /* globals - updated by vsync hook */
        NO_THREAD_SAFETY_CALL(init_vsync_vars)();

        /* globals - updated by RawRecTask or shared */
        for (int t = 0; t < MAX_WRITER_THREADS; ++t) {
            chunk_frame_count[t] = 0;
        }
        mlv_chunk = 0;
        {
            /* version 24.6 (camera 2026-12-06 14:33: the CF card's writing task was in one call for 785 ms when the
               clip's file reached 4 GB by a write that failed, and the memory filled): change the file before
               the limit from the first clip on, as the recorder does after its first failed write */
            struct lossless_test * lt246 = lossless_test5_get();
            if (lt246 && lt246->chunk_pre)
            {
                /* version 28.1: not for a card that wrote and read back a file over 4 GB (T0 of the test module) */
                for (int t281 = 0; t281 < MAX_WRITER_THREADS; t281++)
                {
                    file_size_limit[t281] = (t281 < 2 && (lt246->chunk_big & (1u << t281))) ? 0 : 1;
                }
            }
        }
        buffer_full = 0;

        if (lv_dispsize == 10)
        {
            /* assume x10 is for focusing */
            /* todo: detect x5 preset in crop_rec? */
            set_lv_zoom(1);
        }

        /* note: rec_trigger is implemented via pre_recording */
        pre_record_triggered = !pre_record && !rec_trigger;
        pre_record_first_frame = 0;

        if (use_h264_proxy())
        {
            /* Canon's memory layout WILL change - free our buffers now */
            free_buffers();

            /* start H.264 recording */
            printf("Starting H.264...\n");
            ASSERT(!RECORDING_H264);
            movie_start();

            /* wait until our buffers are reallocated */
            while (shoot_mem_suite == 0 && srm_mem_suite == 0)
            {
                msleep(100);
            }
        }

        /* disable Canon's powersaving (30 min in LiveView) */
        powersave_prohibit();

        /* wait for two frames to be sure everything is refreshed */
        wait_lv_frames(2);
        
        /* detect raw parameters (geometry, black level etc) */
        /* UHD test, version 6: a start asked for with MLV_LITE_REC_KEEP_RAW keeps the description the recorder
         * has from its last look while idle (refresh_raw_settings, four times a second), when it has one: the
         * frame's place in memory and its size do not change with the sensor clock, and a new detection that
         * fails would end the clip here (camera, 2026-12-03: two starts with the fast clock, both refused). */
        int keep_raw = test_keep_raw;
        test_keep_raw = 0;
        test_kept_raw = 0;
        if (keep_raw && raw_info.buffer && raw_info.width > 0 && raw_info.height > 0 && res_x > 0 && res_y > 0
            && fullsize_buffers[1] == UNCACHEABLE(raw_info.buffer))
        {
            test_kept_raw = 1;
        }
        else
        {
            raw_set_dirty();
            if (!raw_update_params())
            {
                start_refusal = MLV_LITE_START_RAW;
                NotifyBox(5000, "Raw detect error");
                goto cleanup;
            }
        }

        take_semaphore(settings_sem, 0);
        update_resolution_params();
        int buffers_ok = setup_buffers();
        setup_bit_depth();
        give_semaphore(settings_sem);
        if (!buffers_ok)
        {
            /* no full-size buffer or fewer than two frame slots: a clip would end at its first frame */
            start_refusal = MLV_LITE_START_BUFFERS;
            NotifyBox(5000, "No memory for frames");
            goto cleanup;
        }

        /* create output file */
        raw_movie_filename = get_next_raw_movie_file_name();
        strcpy(chunk_filename[thread], raw_movie_filename);
        f = FIO_CreateFile(raw_movie_filename);
        if (!f)
        {
            start_refusal = MLV_LITE_START_FILE;
            NotifyBox(5000, "File create error");
            goto cleanup;
        }

        /* Need to start the recording of audio before the init of the mlv chunk */
        mlv_rec_call_cbr(MLV_REC_EVENT_STARTING, NULL);

        init_mlv_chunk_headers(&raw_info);
        written_total[thread] = written_chunk[thread] = write_mlv_chunk_headers(f, mlv_chunk, thread);
        if (!written_chunk[thread])
        {
            start_refusal = MLV_LITE_START_HEADERS;
            NotifyBox(5000, "Card Full");
            goto cleanup;
        }
        
        hack_liveview(0);
        liveview_hacked = 1;
        hack_liveview_more();

        /* try a sync beep (not very precise, but better than nothing) */
        if(sync_beep)
        {
            beep();
        }

        /* signal start of recording to the compression task */
        msg_queue_post(compress_mq, INT_MAX);
        
        /* fake recording status, to integrate with other ml stuff (e.g. hdr video */
        set_recording_custom(CUSTOM_RECORDING_RAW);
        
        fps = sensor_fps_x1000();

        /* this will enable the vsync CBR and the other task(s) */
        raw_recording_state = pre_record ? RAW_PRE_RECORDING : RAW_RECORDING;
    }
    else if (thread == 1)
    {
        /* The SD task may run before the main task enters RAW_PREPARING. */
        int startup_timeout = 500;
        while (raw_recording_state == RAW_IDLE && startup_timeout-- > 0)
        {
            msleep(10);
        }

        /* In this case we are the SD card thread, so wait for the main one to prepare everything */
        while (raw_recording_state == RAW_PREPARING)
        {
            msleep(10);
        }

        if (!RAW_IS_RECORDING || !raw_movie_filename || !raw_movie_filename[0])
        {
            goto cleanup;
        }

        int next_chunk = reserve_mlv_chunk();
        get_next_chunk_file_name(raw_movie_filename, next_chunk, chunk_filename[thread], thread);

        f = FIO_CreateFile(chunk_filename[thread]);
        if (!f)
        {
            NotifyBox(5000, "File create error");
            buffer_full = 1;
            goto cleanup;
        }

        file_hdr[thread].fileNum = next_chunk;
        written_total[thread] = written_chunk[thread] = write_mlv_chunk_headers(f, next_chunk, thread);
        if (!written_chunk[thread])
        {
            buffer_full = 1;
            goto cleanup;
        }
    }
    
    /* main recording loop */
    while (RAW_IS_RECORDING && lv)
    {
        if (buffer_full)
        {
            goto abort_and_check_early_stop;
        }
        
        if (use_h264_proxy())
        {
            if (get_shooting_card()->drive_letter[0] == raw_movie_filename[0])
            {
                /* both H.264 and RAW on the same card? */
                /* throttle the raw recording task to make sure H.264 is not starving */
                /* fixme: this is open loop */
                msleep(20);
            }

            /* fixme: not very portable */
            if (get_current_dialog_handler() == &ErrCardForLVApp_handler)
            {
                /* emergency stop - free all resources ASAP to prevent crash */
                /* the video will be incomplete */
                NotifyBox(5000, "Emergency Stop");
                raw_recording_state = RAW_FINISHING;
                wait_lv_frames(2);
                if (card_spanning) take_semaphore(queue_sem, 0);
                writing_queue_head = writing_queue_tail;
                if (card_spanning) give_semaphore(queue_sem);
                break;
            }
        }

        /* version 21: in a "saturated clip" the test module can tell either writing task to write nothing
           (lossless_test.h, sat_pause): the other card alone under the real load. What the cards do not take
           is dropped by the compressing task (sat21_drop) */
        struct lossless_test * sat_lt = lossless_test5_get();
        if (sat_lt && sat_lt->sat_on && (sat_lt->sat_pause & (1 << thread)))
        {
            msleep(5);
            continue;
        }
        if (sat_lt && sat_lt->pause_ms[thread & 1])
        {
            /* version 25 (lossless_test.h, pause_ms): this task sleeps once, in any clip (test B2: does the buffer
               hold while one card writes nothing?). The frames wait in the queue; the other task goes on. */
            uint32_t ms25 = sat_lt->pause_ms[thread & 1];
            sat_lt->pause_ms[thread & 1] = 0;
            msleep(MIN(ms25, 5000));
            sat_lt->pause_n[thread & 1]++;
        }

        /* Take semaphore for working with writing_queue_head */
        if (card_spanning) take_semaphore(queue_sem, 0);

        int w_tail = writing_queue_tail; /* this one can be modified outside the loop, so grab it here, just in case */
        int w_head = writing_queue_head; /* this one is modified only here, but use it just for the shorter name */

        /* writing queue empty? nothing to do */ 
        if (w_head == w_tail)
        {
            if (card_spanning) give_semaphore(queue_sem);
            msleep(10);
            continue;
        }

        int first_slot = writing_queue[w_head];

        /* check whether the first frame was filled by EDMAC (it may be sent in advance) */
        /* we need at least one valid frame */
        
        if (slots[first_slot].status != SLOT_FULL)
        {
            if (card_spanning) give_semaphore(queue_sem);
            msleep(20);
            continue;
        }

        if (card_spanning && sat_lt)
        {
            /* version 24: perhaps another waiting frame first (pair24_pick) */
            pair24_pick(sat_lt, thread, w_head, w_tail);
            first_slot = writing_queue[w_head];
        }

        /* group items from the queue in a contiguous block - as many as we can */
        int last_grouped = w_head;
        
        int group_size = 0;
        int meta_slots = 0;
        for (int i = w_head; i != w_tail; INC_MOD(i, COUNT(writing_queue)))
        {
            int slot_index = writing_queue[i];

            if (slots[slot_index].status != SLOT_FULL)
            {
                /* frame not yet ready - stop here */
                ASSERT(i != w_head);
                break;
            }

            /* consistency checks for VIDF slots */
            if (!slots[slot_index].is_meta)
            {
                ASSERT(((mlv_vidf_hdr_t*)slots[slot_index].ptr)->blockSize == (uint32_t) (slots[slot_index].size - slots[slot_index].pad_size));
                ASSERT(((mlv_vidf_hdr_t*)slots[slot_index].ptr)->frameNumber == (uint32_t) slots[slot_index].frame_number - 1);
                
                if (OUTPUT_COMPRESSION)
                {
                    ASSERT(slots[slot_index].size - slots[slot_index].pad_size < max_frame_size);
                }
            }
            else
            {
                /* count the number of slots being non-VIDF */
                meta_slots++;
            }

            /* TBH, I don't care if these are part of the same group or not,
             * as long as pointers are ordered correctly */
            if (slots[slot_index].ptr == slots[first_slot].ptr + group_size)
                last_grouped = i;
            else
                break;

            /* the unused tail of a slot (pad_size) is not written to card */
            group_size += slots[slot_index].size - slots[slot_index].pad_size;

            if (slots[slot_index].pad_size)
            {
                /* the next frame in memory starts after the unused tail,
                 * so it cannot be part of the same write */
                break;
            }
        }

        /* grouped frames from w_head to last_grouped (including both ends) */
        int num_frames = MOD(last_grouped - w_head + 1, COUNT(writing_queue));

        int free_slots = count_free_slots();
        
        /* if we are about to overflow, save a smaller number of frames, so they can be freed quicker */
        if (measured_write_speed_thread[thread] && fps > 0)
        {
            /* measured_write_speed unit: 0.01 MB/s */
            /* FPS unit: 0.001 Hz */
            /* overflow time unit: 0.1 seconds */
            int64_t overflow_time = MAX(free_slots, 1) * 1000LL * 10 / fps;
            /* better underestimate write speed a little */
            int avg_frame_size = group_size / num_frames;
            int64_t frame_limit = overflow_time * 1024 / 10 *
                ((int64_t) measured_write_speed_thread[thread] * 85 / 1000) *
                1024 / avg_frame_size / 10;
            if (frame_limit < num_frames)
            {
                const int min_write_size = 8 * 1024 * 1024;
                int min_frames = (min_write_size + avg_frame_size - 1) / avg_frame_size;
                frame_limit = MIN(num_frames, MAX(frame_limit, min_frames));
                //printf("will overflow in %d.%d seconds; writing %d/%d frames\n", overflow_time/10, overflow_time%10, frame_limit, num_frames);
                num_frames = MAX(1, (int) frame_limit);
            }
        }
        
        int after_last_grouped = MOD(w_head + num_frames, COUNT(writing_queue));

        /* remove these frames from the queue */
        writing_queue_head = after_last_grouped;

        if (sat_lt)
        {
            /* version 24: what this task's write call is about to read, for the other task's choice (the group
               may still get smaller below; its first byte stays) */
            sat_lt->wr_lo[thread & 1] = (uint32_t) slots[first_slot].ptr;
            sat_lt->wr_hi[thread & 1] = (uint32_t) slots[first_slot].ptr + (uint32_t) group_size;
        }

        /* We are done with writing_queue_head */
        if (card_spanning) give_semaphore(queue_sem);

        /* write queue empty? better search for a new larger buffer */
        if (after_last_grouped == writing_queue_tail)
        {
            force_new_buffer = 1;
        }

        void* ptr = slots[first_slot].ptr;

        /* mark these frames as "writing" */
        /* also recompute group_size, as the group might be smaller than initially selected */
        group_size = 0;
        meta_slots = 0;

        for (int i = w_head; i != after_last_grouped; INC_MOD(i, COUNT(writing_queue)))
        {
            int slot_index = writing_queue[i];

            if (OUTPUT_COMPRESSION && !slots[slot_index].is_meta)
            {
                ASSERT(slots[slot_index].size - slots[slot_index].pad_size < max_frame_size);
            }

            if (slots[slot_index].status != SLOT_FULL)
            {
                // sei(old_int);
                bmp_printf(FONT_LARGE, 30, 70, "Slot check error");
                alarm245(4, slots[slot_index].frame_number);
                // old_int = cli();
            }

            slots[slot_index].status = SLOT_WRITING;
            /* a slot with an unused tail (pad_size) can only be the last one in the group */
            group_size += slots[slot_index].size - slots[slot_index].pad_size;
            if (slots[slot_index].is_meta)
            {
                meta_slots++;
            }
        }

        int t0 = get_ms_clock();
        uint32_t wr9_t0 = GET_DIGIC_TIMER();
        if (!last_write_timestamp) last_write_timestamp = t0;
        idle_time[thread] += t0 - last_write_timestamp;

        /* save a group of frames and measure execution time */
        if (!write_frames(&f, ptr, group_size, num_frames - meta_slots, thread))
        {
            if (card_spanning)
            {
                /* the other card may still be fine: keep these frames in memory,
                 * they will be saved there while flushing (see flush_queued_frames) */
                for (int i = w_head; i != after_last_grouped; INC_MOD(i, COUNT(writing_queue)))
                {
                    retry_add_slot(writing_queue[i]);
                }
                printf("%s write error, saving buffered frames on %s.\n", thread ? "SD" : "CF", thread ? "CF" : "SD");
                NotifyBox(5000, "%s write error, saving buffer on %s", thread ? "SD" : "CF", thread ? "CF" : "SD");
            }
            goto abort;
        }
        
        last_write_timestamp = get_ms_clock();
        writing_time[thread] += last_write_timestamp - t0;
        wr9_note(thread, wr9_t0, last_write_timestamp - t0, group_size, num_frames, count_free_slots());
        if (sat_lt)
        {
            sat_lt->wr_hi[thread & 1] = 0;      /* version 24: this task's write call is over */
            /* version 21: totals; the test module reads them at the edges of its phases */
            uint32_t sat_int = cli();
            sat_lt->sat_blocks[thread & 1] += (uint32_t) group_size >> 9;
            sat_lt->sat_ms[thread & 1] += (uint32_t) (last_write_timestamp - t0);
            sat_lt->sat_calls[thread & 1]++;
            sat_lt->sat_last[thread & 1] = (uint32_t) last_write_timestamp;
            sei(sat_int);
        }

        /* for detecting early stops */
        last_block_size = MOD(after_last_grouped - w_head, COUNT(writing_queue));

        /* mark these frames as "free" so they can be reused */
        for (int i = w_head; i != after_last_grouped; INC_MOD(i, COUNT(writing_queue)))
        {
            if (i == writing_queue_tail)
            {
                bmp_printf( FONT_MED, 30, 110, 
                    "Queue overflow"
                );
                alarm245(3, 0);
            }
            
            int slot_index = writing_queue[i];

            if (!slots[slot_index].is_meta)
            {
                int chk245 = frame_check_saved(slot_index);
                if (chk245 != 1)
                {
                    bmp_printf( FONT_MED, 30, 110, 
                        "Data corruption at slot %d, frame %d ", slot_index, slots[slot_index].frame_number
                    );
                    alarm245(chk245 == 0 ? 1 : 0, slots[slot_index].frame_number);
                }
                
                if (slots[slot_index].frame_number != last_processed_frame + 1)
                {
                /* 1x3 binning eosm activates this too often. Let´s erase it for now */
                 /*   bmp_printf( FONT_MED, 30, 110, 
                        "Frame order error: slot %d, frame %d, expected %d ", slot_index, slots[slot_index].frame_number, last_processed_frame + 1
                    );
                    beep(); */
                }
                last_processed_frame++;
            }
            else
            {
                slots[slot_index].is_meta = 0;
            }

            free_slot(slot_index);
        }

        /* error handling */
        if (0)
        {
abort:
            last_block_size = 0; /* ignore early stop check */

abort_and_check_early_stop:

            if (!RECORDING_H264 && thread == 0)
            {
                /* faster writing speed that way */
                /* seems to help 100D from going black screen */
                call_lv_pause_hook();
                PauseLiveView();
                if (cam_100d) ResumeLiveView();
            }
            
            if (last_block_size > 3)
            {
                bmp_printf( FONT_MED, 30, 90,
                           "Early stop (%d). Should have recorded a few more frames.", last_block_size
                           );
                beep_times(last_block_size);
                if(movie_restart){
                    should_restart_recording = 1;
                }
            }
            else
            {
                bmp_printf( FONT_MED, 30, 90,
                           "Movie recording stopped automagically         "
                           );
                /* this is error beep, not audio sync beep */
                beep_times(2);
                if(movie_restart){
                    should_restart_recording = 1;
                }
            }
            break;
        }
    }

    /* make sure the user doesn't rush to turn off the camera or something */
    gui_uilock(UILOCK_EVERYTHING);
    
    /* done, this will stop the vsync CBR and the copying task */
    raw_recording_state = RAW_FINISHING;
    mlv_rec_call_cbr(MLV_REC_EVENT_STOPPING, NULL);

    /* wait until the other tasks calm down */
    wait_lv_frames(2);

    /* signal end of recording to the compression task */
    msg_queue_post(compress_mq, INT_MIN);
    
    set_recording_custom(CUSTOM_RECORDING_NOT_RECORDING);

    if (!RECORDING_H264 && thread == 0)
    {
        /* faster writing speed that way */
/* seems to help 100D from going black screen */
        call_lv_pause_hook();
        PauseLiveView();
    if (cam_100d) ResumeLiveView();

        /* PauseLiveView breaks UI locks - why? */
        gui_uilock(UILOCK_EVERYTHING);
    }
    
    /* write all queued blocks, if any */
    uint32_t msg_count = 0;
    msg_queue_count(mlv_block_queue, &msg_count);
    
    for(uint32_t msg = 0; msg < msg_count; msg++)
    {
        mlv_hdr_t *block = NULL;

        /* there is a block in the queue, try to get that block */
        if(!msg_queue_receive(mlv_block_queue, &block, 0))
        {
            /* when this block will get written, call the CBR */
            mlv_rec_call_cbr(MLV_REC_EVENT_BLOCK, block);
            
            /* use the write func to write the block */
            write_frames(&f, block, block->blockSize, 0, thread);
            
            /* free the block */
            free(block);
        }
    }

    /* write remaining frames */
    /* single card: main thread only */
    /* card spanning: CF writer first (unless CF failed), then SD writer saves whatever CF could not */
    int flush_now = (thread == 0);

    if (card_spanning)
    {
        /* both writers must be out of their main loop before deciding:
         * a write still in progress on the other card may fail and hand its frames over */
        writer_loop_done[thread] = 1;
        wait_for_writer(!thread, writer_loop_done);

        if (thread == 0)
        {
            flush_now = !writer_failed[0];
        }
        else
        {
            /* do not touch the queue while the CF writer may still be flushing it */
            int cf_finished = wait_for_writer(0, writer_flush_done);
            flush_now = cf_finished && !writer_failed[1] &&
                (retry_done < retry_count || writing_queue_head != writing_queue_tail);
        }
    }

    if (flush_now)
    {
        flush_queued_frames(&f, thread, &last_processed_frame);
    }

    writer_flush_done[thread] = 1;

    if (!written_total[thread])
    {
        bmp_printf( FONT_MED, 30, 110, 
            "Nothing saved, card full maybe."
        );
        beep_times(3);
        msleep(2000);
    }

cleanup:
    if (f) finish_chunk(f, thread);
    if (!written_total[thread])
    {
        if (chunk_filename[thread][0])
        {
            FIO_RemoveFile(chunk_filename[thread]);
        }
        if (thread == 0 && raw_movie_filename && chunk_filename[thread][0])
        {
            raw_movie_filename[0] = 0;
        }
    }

    writer_task_done[thread] = 1;

    if (thread == 0 && card_spanning)
    {
        if (raw_recording_state == RAW_PREPARING)
        {
            raw_recording_state = RAW_FINISHING;
        }

        /* the SD writer may still be flushing frames that CF could not save;
         * keep waiting as long as it makes progress */
        if (!wait_for_writer(1, writer_task_done))
        {
            printf("Card spanning writer shutdown timeout.\n");
        }
    }

    if (thread == 0) /* Only do this part of cleanup on main thread */
    {
        take_semaphore(settings_sem, 0);
        free_buffers();
        restore_bit_depth();
        give_semaphore(settings_sem);

        /* everything saved, we can unlock the buttons */
        gui_uilock(UILOCK_NONE);

        if (liveview_hacked)
        {
            hack_liveview(1);
            if (WillSuspendAeWbTask) WillSuspendAeWbTask = 0;
        }
        
        /* re-enable powersaving  */
        powersave_permit();

        if (use_h264_proxy() && RECORDING_H264 &&
            get_current_dialog_handler() != &ErrCardForLVApp_handler)
        {
            /* stop H.264 recording */
            printf("Stopping H.264...\n");
            movie_end();
            while (RECORDING_H264) msleep(100);
            printf("H.264 stopped.\n");
        }

        ResumeLiveView();
        redraw();

        if (late_compression_count || unshrunk_slot_count)
        {
            /* frames that kept their full slot in memory (see shrink_slot); nothing extra was written */
            printf("Late compression: %d frames; next slot in use: %d frames.\n", late_compression_count, unshrunk_slot_count);
        }

        if (late_compression_count && !split_clip)
        {
            /* frames compressed after the next frame had already started:
             * if this number is high, the compressor is close to its time limit */
            NotifyBox(5000, "Late compression: %d frames", late_compression_count);
        }

        raw_recording_state = RAW_IDLE;
        
        if(should_restart_recording){
            printf("Restart raw recording...\n");
            should_restart_recording = 0;
            raw_start_stop();
        }
        
        mlv_rec_call_cbr(MLV_REC_EVENT_STOPPED, NULL);
    }
}

static REQUIRES(GuiMainTask)
void raw_start_stop()
{
    if (!RAW_IS_IDLE)
    {
        printf("Stopping raw recording...\n");
        raw_recording_state = RAW_FINISHING;
        beep();
    }
    else
    {
        if (card_spanning && (!is_dir("A:/") || !is_dir("B:/")))
        {
            start_refusal = MLV_LITE_START_CARDS;
            test_keep_raw = 0;
            NotifyBox(5000, "Card spanning requires CF + SD");
            beep_times(2);
            return;
        }

        printf("Starting raw recording...\n");
        /* raw_rec_task will change state to RAW_PREPARING */
        gui_stop_menu();
        writer_task_done[0] = 0;
        writer_task_done[1] = card_spanning ? 0 : 1;
        writer_loop_done[0] = 0;
        writer_loop_done[1] = card_spanning ? 0 : 1;
        writer_flush_done[0] = 0;
        writer_flush_done[1] = 0;
        writer_failed[0] = writer_failed[1] = 0;
        retry_count = retry_done = 0;
        late_compression_count = 0;
        unshrunk_slot_count = 0;
        comp_frames = comp_sum_us = comp_max_us = comp_over_period = 0;
        comp_sum_kb = comp_sum_rem = comp_max_bytes = comp_errors = 0;
        comp_posted = comp_taken = comp_overrun = 0;
        lag244_on = 0;                  /* version 24.4 */
        comp_period_us = 1000000000 / MAX(sensor_fps_x1000(), 1);
        {
            /* version 12: what task_create returns is kept for the test module (with the cable in, the second task
               was never made: the camera's 104 tasks were all taken, 2026-12-04), and it may ask for other
               priorities. Before that: the compressing task at the priority asked for. */
            struct lossless_test * lt = lossless_test5_get();
            int p0 = (lt && lt->wr_prio[0] >= 0x10 && lt->wr_prio[0] <= 0x1F) ? lt->wr_prio[0] : 0x19;
            int p1 = (lt && lt->wr_prio[1] >= 0x10 && lt->wr_prio[1] <= 0x1F) ? lt->wr_prio[1] : 0x1a;
            uint32_t r0, r1 = 0xFFFFFFFF;
            comp_prio_apply();
            r0 = (uint32_t) task_create("raw_rec_task", p0, 0x1000, raw_video_rec_task, (void*)0);

            /* Create second thread for SD card with a bit less priority */
            if (card_spanning)
                r1 = (uint32_t) task_create("raw_rec_task", p1, 0x1000, raw_video_rec_task, (void*)1);
            if (lt)
            {
                lt->wr_task[0] = r0;
                lt->wr_task[1] = r1;
            }
        }
    }
}

/* recording status for other modules (e.g. usbctrl); only reads variables, cheap */
NO_THREAD_SAFETY_ANALYSIS
int mlv_lite_get_status(struct mlv_lite_status * s)
{
    if (!s || s->size != (int) sizeof(struct mlv_lite_status))
    {
        return 0;
    }

    s->raw_enabled = raw_video_enabled;
    s->state = raw_recording_state;
    s->frames = MAX(0, frame_count - 1 - pre_recorded_frames());
    s->fps_x1000 = sensor_fps_x1000();
    s->res_x = res_x;
    s->res_y = res_y;
    s->lossless = OUTPUT_COMPRESSION ? 1 : 0;
    s->bpp = OUTPUT_COMPRESSION ? BPP_D : BPP;
    if (OUTPUT_COMPRESSION && (cam_5d3_113 || cam_5d3_123) && crop_preset_index && bitdepth)
    {
        /* crop_rec "Bitdepth" (lower analog gain while recording);
         * same condition as the white levels in init_mlv_chunk_headers.
         * Lossless only: there the container is always 14-bit and this value is
         * what the data really uses; uncompressed formats report their container. */
        int analog_bpp = OUTPUT_8BIT ? 8 : OUTPUT_9BIT ? 9 : OUTPUT_10BIT ? 10 : OUTPUT_12BIT ? 12 : 14;
        s->bpp = MIN(s->bpp, analog_bpp);
    }
    s->compression_pct = OUTPUT_COMPRESSION ? measured_compression_ratio : 100;
    s->free_slots = count_free_slots();
    /* not valid_slot_count: that one grows while compressed frames are in the buffer,
     * so used = total - free would count frames instead of memory */
    s->total_slots = full_slot_count;
    s->queued_frames = MOD(writing_queue_tail - writing_queue_head, COUNT(writing_queue));
    s->spanning = card_spanning;
    s->buffer_full = buffer_full;
    s->late_compression = late_compression_count;
    s->frame_size = max_frame_size;

    for (int t = 0; t < MAX_WRITER_THREADS; t++)
    {
        int busy = writing_time[t] + idle_time[t];
        s->speed[t] = measured_write_speed_thread[t];
        s->idle_pct[t] = busy > 0 ? idle_time[t] * 100 / busy : 0;
        s->card_error[t] = writer_failed[t];
    }
    return 1;
}

/* compression time of the frames, for test modules; only reads variables */
NO_THREAD_SAFETY_ANALYSIS
int mlv_lite_get_timing(struct mlv_lite_timing * t)
{
    if (!t || t->size != (int) sizeof(struct mlv_lite_timing))
    {
        return 0;
    }
    t->last_us = comp_last_us;
    t->last_bytes = comp_last_bytes;
    t->frames = comp_frames;
    t->sum_us = comp_sum_us;
    t->max_us = comp_max_us;
    t->over_period = comp_over_period;
    t->period_us = comp_period_us;
    t->sum_kb = comp_sum_kb;
    t->max_bytes = comp_max_bytes;
    t->errors = comp_errors;
    t->late_compression = late_compression_count;
    t->unshrunk = unshrunk_slot_count;
    t->overrun = comp_overrun;
    return 1;
}

/* `hook` is called by the recording task right before it pauses LiveView at the end of a clip
 * (0: nothing is called) */
/* version 26: a module that records with the REC button itself (uhd32: one clip the way its test clip B1 is recorded).
   The hook is called when REC (or the LiveView key) is pressed in movie mode with RAW video on; when it returns 1 the
   key is taken and the recorder does nothing with it (the module starts and stops the clip with mlv_lite_test_rec). */
int mlv_lite_set_rec_key_hook(int (*hook)(void))
{
    rec_key_hook = hook;
    return 1;
}

int mlv_lite_set_lv_pause_hook(void (*hook)(void))
{
    lv_pause_hook = hook;
    return 1;
}

/* Start (1) or stop (0) a clip for a test module: what the record button does, without the detour
 * through a simulated button press. Returns 1 if the request was taken. */
NO_THREAD_SAFETY_ANALYSIS
int mlv_lite_test_rec(int start)
{
    if (!raw_video_enabled || !compress_mq || !lv || !is_movie_mode() || RECORDING_H264)
    {
        return 0;
    }
    if (start ? !RAW_IS_IDLE : !RAW_IS_RECORDING)
    {
        return 0;                       /* stop: only while recording or pre-recording */
    }
    test_keep_raw = start && (start & MLV_LITE_REC_KEEP_RAW);
    raw_start_stop();
    return 1;
}

/* The recorder's memory, for a test module (UHD test, version 6): report it; give all of it back to the
 * camera and keep it that way; take it again. Free and take do what raw_rec_polling_cbr does when the
 * video mode changes, in the caller's task. */
NO_THREAD_SAFETY_ANALYSIS
/* version 21: the test module checks with this that it and the recorder were built from the same
   lossless_test.h, before it writes to the fields added last */
int lossless_test21_size(void)
{
    return (int) sizeof(struct lossless_test);
}

int mlv_lite_test_mem(int op, struct mlv_lite_mem * m)
{
    if (!m || m->size != (int) sizeof(struct mlv_lite_mem) || !compress_mq)
    {
        return 0;
    }
    if (op == MLV_LITE_MEM_FREE || op == MLV_LITE_MEM_TAKE)
    {
        int done = 0;
        if (!RAW_IS_IDLE)
        {
            return 0;
        }
        gui_uilock(UILOCK_EVERYTHING);
        take_semaphore(settings_sem, 0);
        if (RAW_IS_IDLE)                /* raw_video_rec_task leaves "idle" only with this semaphore */
        {
            if (op == MLV_LITE_MEM_FREE)
            {
                test_mem_hold = 1;
                free_buffers();
            }
            else
            {
                test_mem_hold = 0;
                realloc_buffers();
            }
            done = 1;
        }
        give_semaphore(settings_sem);
        gui_uilock(UILOCK_NONE);
        if (!done)
        {
            return 0;
        }
    }
    m->shoot_bytes = shoot_mem_suite ? shoot_mem_suite->size : 0;
    m->srm_bytes = srm_mem_suite ? srm_mem_suite->size : 0;
    m->slots = valid_slot_count;
    m->full0 = (unsigned) fullsize_buffers[0];
    m->full1 = (unsigned) fullsize_buffers[1];
    m->slot0 = total_slot_count > 0 ? (unsigned) slots[0].ptr : 0;
    m->hold = test_mem_hold;
    m->idle_comps = idle_comp_count;
    m->start_refusal = start_refusal;
    m->kept_raw = test_kept_raw;
    return 1;
}

/* version 22, for the test module (lossless_test.h): the recorder's memory piece by piece - what it got from the
   camera and what it made of it. Reads only; while the recorder is idle. Returns 1 and fills the structure. */
NO_THREAD_SAFETY_ANALYSIS
int mlv_lite_test_map(struct mlv_lite_map * m)
{
    if (!m || m->size != (int) sizeof(struct mlv_lite_map) || !compress_mq || !RAW_IS_IDLE)
    {
        return 0;
    }
    if (take_semaphore(settings_sem, 3000))
    {
        return 0;                       /* the recorder is busy with its memory */
    }
    memset(m, 0, sizeof(*m));
    m->size = sizeof(*m);
    m->frame_bytes = max_frame_size;
    m->raw_copy_bytes = configured_fullres_buf_size;
    for (int k = 0; k < 2; k++)
    {
        struct memSuite * suite = k ? srm_mem_suite : shoot_mem_suite;
        struct memChunk * chunk = suite ? GetFirstChunkFromSuite(suite) : 0;
        int n = 0;
        while (chunk)
        {
            if (n < MLV_LITE_MAP_CHUNKS)
            {
                m->chunk_at[k][n] = (unsigned) GetMemoryAddressOfMemoryChunk(chunk);
                m->chunk_bytes[k][n] = (unsigned) GetSizeOfMemoryChunk(chunk);
            }
            n++;
            chunk = GetNextMemoryChunk(suite, chunk);
        }
        m->n_chunks[k] = n;
    }
    m->n_slots = total_slot_count;
    for (int i = 0; i < total_slot_count && i < MLV_LITE_MAP_SLOTS; i++)
    {
        m->slot_at[i] = (unsigned) slots[i].ptr;
        m->slot_bytes[i] = (unsigned) slots[i].size;
        m->slot_status[i] = (unsigned char) slots[i].status;
    }
    give_semaphore(settings_sem);
    return 1;
}

/* version 22, for the test module: the raw stream off and on again, as "RAW video" off and on in the menu does
   (raw_video_disable, raw_video_enable). Magic Lantern's raw backend asks for its own buffer (39 MB: the raw
   frame of the preset does not fit the camera's) when the stream is switched on or the frame gets bigger, and
   after one request that got nothing it does not ask again: it notes the size although it has no buffer
   (raw.c, raw_lv_realloc_buffer; camera, 2026-12-05 19:10). Off sets that size to 0, on asks again.
   Only while the recorder is idle and holds the stream; the caller has had the recorder's memory freed before
   (MLV_LITE_MEM_FREE), so that there is memory to get, and has given up his own request of the stream.
   Returns 0: not done; 1: done, but the stream stayed on (somebody else holds it too); 3: done, it was off. */
NO_THREAD_SAFETY_ANALYSIS
int mlv_lite_test_raw_cycle(void)
{
    int ret = 0;
    if (!compress_mq || !RAW_IS_IDLE || !raw_video_enabled || !lv || !is_movie_mode() || !raw_lv_requested)
    {
        return 0;
    }
    take_semaphore(settings_sem, 0);
    if (RAW_IS_IDLE && raw_lv_requested)
    {
        restore_bit_depth();
        raw_lv_release();
        msleep(100);
        ret = raw_lv_is_enabled() ? 1 : 3;
        raw_lv_request();
        msleep(50);
    }
    give_semaphore(settings_sem);
    return ret;
}

static MENU_SELECT_FUNC(raw_playback_start)
{
    if (RAW_IS_IDLE)
    {
        if (!raw_movie_filename[0])
        {
            bmp_printf(FONT_MED, 20, 50, "Please record a movie first.");
            return;
        }
        mlv_play_file(raw_movie_filename);
    }
}

static MENU_UPDATE_FUNC(raw_playback_update)
{
    if ((thunk)mlv_play_file == (thunk)ret_0)
        MENU_SET_WARNING(MENU_WARN_NOT_WORKING, "You need to load the mlv_play module.");
    
    if (raw_movie_filename[0])
        MENU_SET_VALUE(raw_movie_filename + 17);
    else
        MENU_SET_WARNING(MENU_WARN_NOT_WORKING, "Record a video clip first.");
}

static struct menu_entry raw_video_menu[] =
    {
        {
            .name = "RAW video",
            .priv = &raw_video_enabled,
            .max = 1,
            .update = raw_main_update,
            .submenu_width = 710,
            .depends_on = DEP_LIVEVIEW | DEP_MOVIE_MODE,
            .help = "Record RAW video (MLV format).",
            .help2 = "Press LiveView to start recording.",
            .children = (struct menu_entry[]){
                {
                    .name = "Resolution",
                    .priv = &resolution_index_x,
                    .max = COUNT(resolution_presets_x) - 1,
                    .select = resolution_change_fine_value,
                    .update = resolution_update,
                    .choices = RESOLUTION_CHOICES_X,
                },
                {
                    .name = "Aspect ratio",
                    .priv = &aspect_ratio_index,
                    .max = COUNT(aspect_ratio_presets_num) - 1,
                    .update = aspect_ratio_update,
                    .choices = aspect_ratio_choices,
                },
                {.name = "Data format",
                 .priv = &output_format,
                 .max = 5,
                 .update = output_format_update,
                 .choices = CHOICES(
                     "14-bit",
                     "12-bit",
                     "10-bit",
                     "14-bit lossless",
                     "12-bit lossless",
                     "11...8-bit lossless", ),
                 .help = "Choose the output format (bit depth, compression) for the raw stream:",
                 .help2 = "14-bit: native uncompressed format used in Canon firmware.\n"
                          "12-bit: uncompressed, 2 LSB trimmed (nearly lossless on current sensor).\n"
                          "10-bit: uncompressed, 4 LSB trimmed (small loss of detail in shadows).\n"
                          "14-bit compressed with Canon's Lossless JPEG. Recommended ISO < 100.\n"
                          "Signal divided by 4 before compression. Recommended ISO 100-1600.\n"
                          "Signal divided by 8/16/32/64 before compression, depending on ISO.\n"},
                {
                    .name = "Preview",
                    .priv = &preview_mode,
                    .max = 3,
                    .choices = CHOICES("Auto", "Real-time", "Framing", "Frozen LV"),
                    .help = "Raw video preview (long half-shutter press to override):",
                    .help2 = "Auto: ML chooses what's best for each video mode\n"
                             "Plain old LiveView (color and real-time). Framing is not always correct.\n"
                             "Slow (not real-time) and low-resolution, but has correct framing.\n"
                             "Freeze LiveView for more speed; uses 'Framing' preview if Global Draw ON.\n",
                    .depends_on = DEP_GLOBAL_DRAW,
                },
                {
                    .name = "Crop rec preview",
                    .priv = &prevmode,
                    .max = 1,
                    .choices = CHOICES("OFF", "auto mode"),
                    .help = "Auto mode OFF\n"
                            "Autoselects preview modes,framing GRAY_ULTRA_FAST.\n",
                },
                {
                    .name = "Framed preview",
                    .select = menu_open_submenu,
                    .icon_type = IT_ACTION,
                    .help = "Configure framed preview.",
                    .children = (struct menu_entry[]){
                        {.name = "Engine",
                         .priv = &framed_preview_engine,
                         .max = 1,
                         .update = framed_preview_engine_update,
                         .choices = CHOICES("legacy", "ultrafast"),
                         .help = "Use legacy or ultrafast (cached) framed preview."},
                        {
                            .name = "Comportment",
                            .select = menu_open_submenu,
                            .icon_type = IT_ACTION,
                            .help = "Setup ultrafast preview comportment.",
                            .children = (struct menu_entry[]){
                                {
                                    .name = "Idle",
                                    .select = menu_open_submenu,
                                    .icon_type = IT_ACTION,
                                    .help = "Setup idle preview comportment.",
                                    .children = (struct menu_entry[]){
                                        {.name = "Style",
                                         .priv = &framed_preview_idle_style,
                                         .max = 1,
                                         .update = framed_preview_idle_style_update,
                                         .choices = CHOICES("colored", "grayscaled"),
                                         .help = "Setup idle preview coloring style."},
                                        {.name = "Resolution",
                                         .priv = &framed_preview_idle_resolution,
                                         .max = 1,
                                         .update = framed_preview_idle_resolution_update,
                                         .choices = CHOICES("half", "quarter"),
                                         .help = "Setup idle horizontal resolution."},
                                        MENU_EOL},
                                },
                                {
                                    .name = "Recording",
                                    .select = menu_open_submenu,
                                    .icon_type = IT_ACTION,
                                    .help = "Setup recording preview comportment.",
                                    .children = (struct menu_entry[]){{.name = "Style", .priv = &framed_preview_recording_style, .max = 1, .update = framed_preview_recording_style_update, .choices = CHOICES("colored", "grayscaled"), .help = "Setup recording preview coloring style."}, {.name = "Resolution", .priv = &framed_preview_recording_resolution, .max = 1, .update = framed_preview_recording_resolution_update, .choices = CHOICES("half", "quarter"), .help = "Setup recording horizontal resolution."}, MENU_EOL},
                                },
                                MENU_EOL},
                        },
                        {.name = "Timing", .priv = &framed_preview_timing, .max = 2, .update = framed_preview_timing_update, .choices = CHOICES("legacy", "tempered", "agressive"), .help = "Choose display timing configuration."},
                        {.name = "Statistics", .priv = &framed_preview_statistics, .max = 1, .update = framed_preview_statistics_update, .choices = CHOICES("OFF", "ON"), .help = "Dump preview statistics in the console."},
                        MENU_EOL},
                },
                {
                    .name = "Card Spanning",
                    .priv = &card_spanning,
                    .max = 1,
                    .select = card_spanning_toggle,
                    .update = card_spanning_update,
                    .help = "Span video file over cards to use SD+CF write speed.",
                    .help2 = "May increase performance.",
                },
                {
                    .name = "Preferred card",
                    .priv = &pref_card,
                    .max = 2,
                    .choices = CHOICES("OFF", "CF", "SD"),
                    .help = "Select CF or SD card to record onto. Not working with Card spanning ON.",
                    .help2 = "Overrides the Pref Card settings menu.",
                },
                {
                    .name = "Kill global draw",
                    .priv = &kill_gd,
                    .max = 1,
                    .choices = CHOICES("OFF", "ON"),
                    .help = "Disable global draw while recording.",
                    .help2 = "May help with performance. Some previews depend on GD.",
                },
                {
                    .name = "Pre-record",
                    .priv = &pre_record,
                    .max = 10,
                    .update = pre_recording_update,
                    .help = "Pre-records a few seconds of video into memory, discarding old frames.",
                    .help2 = "Press REC twice: 1 - to start pre-recording, 2 - for normal recording.",
                },
                {
                    .name = "Rec trigger",
                    .priv = &rec_trigger,
                    .max = 3,
                    .choices = CHOICES("OFF", "Half-shutter: start/pause", "Half-shutter: hold", "Half-shutter: pre only"),
                    .help = "Use external trigger to start/pause recording within a video clip.",
                    .help2 = "Disabled (press REC as usual).\n"
                             "Press half-shutter to start/pause recording within the current clip.\n"
                             "Press and hold the shutter halfway to record (e.g. for short events).\n"
                             "Half-shutter to save only the pre-recorded frames (at least 1 frame).\n",
                },
                {
                    .name = "Movie Restart",
                    .priv = &movie_restart,
                    .max = 1,
                    .help = "Auto-restart movie recording, if it happens to stop.",
                    .depends_on = DEP_MOVIE_MODE,
                },
                {
                    .name = "Digital dolly",
                    .priv = &dolly_mode,
                    .max = 1,
                    .help = "Smooth panning of the recording window (software dolly).",
                    .help2 = "Use arrow keys (joystick) to move the window.",
                    .advanced = 1,
                },
                {
                    .name = "H.264 proxy",
                    .priv = &h264_proxy_menu,
                    .max = 1,
                    .update = h264_proxy_update,
                    .help = "Record a H.264 video at the same time.",
                    .help2 = "For best performance, record H.264 on SD and RAW on CF.",
                    .advanced = 1,
                },
                {
                    .name = "Card warm-up",
                    .priv = &warm_up,
                    .max = 7,
                    .choices = CHOICES("OFF", "16 MB", "32 MB", "64 MB", "128 MB", "256 MB", "512 MB", "1 GB"),
                    .help = "Write a large file on the card at camera startup.",
                    .help2 = "Some cards seem to get a bit faster after this.",
                    .advanced = 1,
                },
                {
                    .name = "Use SRM memory",
                    .priv = &use_srm_memory,
                    .max = 1,
                    .help = "Allocate memory from SRM job buffers (normally used for still capture).",
                    .help2 = "Side effect: will show BUSY on the screen and might affect other functions.",
                    .advanced = 1,
                },
                {
                    .name = "Small hacks",
                    .priv = &small_hacks,
                    .max = 2,
                    .choices = CHOICES("OFF", "af off", "af on"),
                    .help = "Slow down Canon GUI, disable auto exposure and af, white balance...",
                    .help2 = "Set af on to enable auto focus but loose som overhead.",
                    .advanced = 1,
                },
                {
                    .name = "More hacks",
                    .priv = &more_hacks,
                    .choices = CHOICES("OFF", "lvface", "lvface + aewb"),
                    .max = 2,
                    .help = "Disable lvface and aewb.",
                    .help2 = "aewb: locks wb and shutter! Disables shutter fine-tuning!",
                    .advanced = 1,
                },
                {
                    .name = "One more hack",
                    .priv = &one_more_hack,
                    .choices = CHOICES("OFF", "ON"),
                    .max = 1,
                    .help = "CartridgeCancel.",
                    .advanced = 1,
                },
                {
                    .name = "Show graph",
                    .priv = &show_graph,
                    .choices = CHOICES("OFF", "Buffers", "Buffer usage"),
                    .max = 2,
                    .help = "Displays a graph of the current buffer usage and expected frames.",
                    .advanced = 1,
                },
                {
                    .name = "Sync beep",
                    .priv = &sync_beep,
                    .max = 1,
                    .help = "Beeps on recording start for better sync.",
                    .advanced = 1,
                },
                {
                    .name = "Show EDMAC",
                    .priv = &show_edmac,
                    .max = 1,
                    .help = "Plots the EDMAC read/write pointers within the source raw buffer.",
                    .help2 = "If green (RD) is always above red (WR), it's safe to use single-buffering.",
                    .advanced = 1,
                },
                {
                    .name = "Playback",
                    .select = raw_playback_start,
                    .update = raw_playback_update,
                    .icon_type = IT_ACTION,
                    .help = "Play back the last raw video clip.",
                },
                MENU_ADVANCED_TOGGLE,
                MENU_EOL,
            },
        }};

static REQUIRES(GuiMainTask)
unsigned int raw_rec_keypress_cbr(unsigned int key)
{
    if (!raw_video_enabled)
        return 1;

    if (!is_movie_mode())
        return 1;

    /* version 26: a module's own clip with the REC button (mlv_lite_set_rec_key_hook) */
    if ((key == MODULE_KEY_LV || key == MODULE_KEY_REC) && !cam_50d && !cam_5d2)
    {
        int (* hook26)(void) = rec_key_hook;
        if (hook26 && hook26())
        {
            return 0;
        }
    }

    /* keys are only hooked in LiveView */
    if (!liveview_display_idle() && !RECORDING_RAW)
        return 1;

    /* if you somehow managed to start recording H.264, let it stop */
    if (RECORDING_H264 && !use_h264_proxy())
        return 1;
    
    /* block the zoom key while recording */
    if (!RAW_IS_IDLE && key == MODULE_KEY_PRESS_ZOOMIN)
        return 0;

    /* start/stop recording with the LiveView key */
    int rec_key_pressed = (key == MODULE_KEY_LV || key == MODULE_KEY_REC);
    
    /* ... or SET on 5D2/50D */
    if (cam_50d || cam_5d2) rec_key_pressed = (key == MODULE_KEY_PRESS_SET);
    
    if (rec_key_pressed)
    {
        printf("REC key pressed.\n");

        if (!compress_mq)
        {
            /* not initialized; block the event */
            return 0;
        }

        switch(raw_recording_state)
        {
            case RAW_IDLE:
            case RAW_RECORDING:
                raw_start_stop();
                break;
            
            case RAW_PRE_RECORDING:
            {
                if (rec_trigger) {
                    /* use the external trigger for pre-recording */
                    raw_start_stop();
                } else {
                    /* use REC key to trigger pre-recording */
                    pre_record_triggered = 1;
                }
                break;
            }
        }
        return 0;
    }

    /* half-shutter trigger keys */
    if (RAW_IS_RECORDING)
    {
        if (key == MODULE_KEY_PRESS_HALFSHUTTER)
        {
            switch (rec_trigger)
            {
                case REC_TRIGGER_HALFSHUTTER_START_STOP:
                {
                    pre_record_triggered = !pre_record_triggered;
                    break;
                }

                case REC_TRIGGER_HALFSHUTTER_HOLD:
                case REC_TRIGGER_HALFSHUTTER_PRE_ONLY:
                {
                    pre_record_triggered = 1;
                    break;
                }
            }
        }
        
        if (key == MODULE_KEY_UNPRESS_HALFSHUTTER)
        {
            switch (rec_trigger)
            {
                case REC_TRIGGER_HALFSHUTTER_HOLD:
                    pre_record_triggered = 0;
                    break;
            }
        }
    }
    
    /* panning (with arrow keys) */
    if (FRAMING_PANNING)
    {
        switch (key)
        {
            case MODULE_KEY_PRESS_LEFT:
                frame_offset_delta_x -= 8;
                return 0;
            case MODULE_KEY_PRESS_RIGHT:
                frame_offset_delta_x += 8;
                return 0;
            case MODULE_KEY_PRESS_UP:
                frame_offset_delta_y -= 2;
                return 0;
            case MODULE_KEY_PRESS_DOWN:
                frame_offset_delta_y += 2;
                return 0;
            case MODULE_KEY_PRESS_DOWN_LEFT:
                frame_offset_delta_y += 2;
                frame_offset_delta_x -= 8;
                return 0;
            case MODULE_KEY_PRESS_DOWN_RIGHT:
                frame_offset_delta_y += 2;
                frame_offset_delta_x += 8;
                return 0;
            case MODULE_KEY_PRESS_UP_LEFT:
                frame_offset_delta_y -= 2;
                frame_offset_delta_x -= 8;
                return 0;
            case MODULE_KEY_PRESS_UP_RIGHT:
                frame_offset_delta_y -= 2;
                frame_offset_delta_x += 8;
                return 0;
            case MODULE_KEY_JOY_CENTER:
                /* first click stop the motion, second click center the window */
                if (frame_offset_delta_x || frame_offset_delta_y)
                {
                    frame_offset_delta_y = 0;
                    frame_offset_delta_x = 0;
                }
                else
                {
                    frame_offset_y = 0;
                    frame_offset_x = 0;
                }
        }
    }
    
    return 1;
}

static REQUIRES(GuiMainTask)
unsigned int raw_rec_keypress_cbr_raw(unsigned int raw_event)
{    
    struct event * event = (struct event *) raw_event;

    if (use_h264_proxy())
    {
        if (RAW_IS_PREPARING || RAW_IS_FINISHING)
        {
            /* some of these events are for starting/stopping H.264 */
            /* fixme: which ones exactly? */
            printf("Pass event %d %s\n", event->param, IS_FAKE(event) ? "(fake)" : "");
            return 1;
        }
    }

    int key = module_translate_key(event->param, MODULE_KEY_PORTABLE);
    return raw_rec_keypress_cbr(key);
}

static int preview_dirty = 0;

static int raw_rec_should_preview(void)
{

    if (!raw_video_enabled) return 0;
    if (!is_movie_mode()) return 0;

    /* keep x10 mode unaltered, for focusing */
    if (lv_dispsize == 10) return 0;

    /* framing is incorrect in modes with high resolutions
     * (e.g. x5 zoom, crop_rec) */
    int raw_active_width = raw_info.active_area.x2 - raw_info.active_area.x1;
    int raw_active_height = raw_info.active_area.y2 - raw_info.active_area.y1;
    int framing_incorrect =
        raw_active_width > 2000 ||
        raw_active_height > (video_mode_fps <= 30 ? 1300 : 720);

    /* some modes have Canon preview totally broken */
    int preview_broken = (lv_dispsize == 1 && raw_active_width > 2000);
    
    /* automate framing or realtime preview while selecting a new preset */
    if (prevmode)
    {
        if ((raw_active_height > 1300 || raw_active_width > 2000) && RAW_IS_IDLE) preview_mode = 2;
        if (raw_active_height < 1300 && raw_active_width < 2000 && RAW_IS_IDLE) preview_mode = 1;
    }

    int prefer_framing_preview = 
        (res_x < max_res_x * 80/100) ? 1 :  /* prefer correct framing instead of large black bars */
        (res_x*9 < res_y*16)         ? 1 :  /* tall aspect ratio -> prevent image hiding under info bars*/
        (framing_incorrect)          ? 1 :  /* use correct framing in modes where Canon preview is incorrect */
                                       0 ;  /* otherwise, use plain LiveView */

    /* only override on long half-shutter press, when not autofocusing */
    /* todo: move these in core, with a proper API */
    static int long_halfshutter_press = 0;
    static int last_hs_unpress = 0;
    static int autofocusing = 0;

/* fix for stuck realtime preview when wanting framing 
    raw_set_preview_rect(skip_x, skip_y, res_x, res_y, 1);
    raw_force_aspect_ratio(0, 0); */

     if (!get_halfshutter_pressed() || rec_trigger == 3)
     {
        autofocusing = 0;
        long_halfshutter_press = 0;
        last_hs_unpress = get_ms_clock();

     }
     else
     {
        if (lv_focus_status == 3)
        {
            autofocusing = 1;
        }
        if (get_ms_clock() - last_hs_unpress > 300)
        {
             long_halfshutter_press = 1;
/* when using x10toggle mode in crop_rec.c will disable framing preview temporarily*/
            if (shamem_read(0xc0f11a88) == 0x1) long_halfshutter_press = 0;
        }
     }

    if (autofocusing)
    {
        /* disable our preview during autofocus */
        return 0;
    }

    if (PREVIEW_AUTO)
    {
        /* half-shutter overrides default choice */
        if (preview_broken) return 1;
        return prefer_framing_preview ^ long_halfshutter_press;
    }
    else if (PREVIEW_CANON)
    {
        return long_halfshutter_press;
    }
    else if (PREVIEW_ML && !get_halfshutter_pressed())
    {
        return !long_halfshutter_press;
    }
    else if (PREVIEW_HACKED)
    {
        if (preview_broken) return 1;
        return (RAW_IS_RECORDING || prefer_framing_preview)
            ^ long_halfshutter_press;
    }
    
    return 0;
}

/* ---- version 24: the lean live picture (lean_view.h) and loads in the picture's place (lossless_test.h, LOAD24_...) ---- */
static struct lean_state lean24;
extern struct bmp_ov_loc_size os;       /* propvalues.h */

/* the two card channels' address and byte count (the DMA block the test module reads since version 22: CF
   0xC0530000, SD 0xC0530020) and the microsecond counter: five registers read, nothing else */
static void load24_mark(uint32_t * m)
{
    m[0] = MEM(0xC0530000);
    m[1] = MEM(0xC0530004);
    m[2] = MEM(0xC0530020);
    m[3] = MEM(0xC0530024);
    m[4] = GET_DIGIC_TIMER();
}

/* the window from a to b counts when both cards stayed in one command through it: address up, bytes down */
static void load24_count(struct lossless_test * lt, int kind, int idx, const uint32_t * a, const uint32_t * b)
{
    uint32_t us = (b[4] - a[4]) & 0xFFFFF;
    if (us && b[0] > a[0] && b[1] < a[1] && b[2] > a[2] && b[3] < a[3])
    {
        lt->ld_n[kind][idx]++;
        lt->ld_us[kind][idx] += us;
        lt->ld_cf[kind][idx] += (a[1] - b[1]) >> 9;
        lt->ld_sd[kind][idx] += (a[3] - b[3]) >> 9;
    }
    else
    {
        lt->ld_bad[kind][idx]++;
    }
}

static volatile uint32_t load24_sink;

/* LOAD24_MS of one kind of work. raw: a raw frame buffer (only read); lv: the screen buffer the picture is drawn
   into (filled with grey by LOAD24_WRITE). Returns the steps of work done (version 24.1) */
static uint32_t load24_run(int kind, void * raw, void * lv)
{
    uint32_t t0 = GET_DIGIC_TIMER();
    uint32_t x = 12345, pos = 0, steps = 0;
    const volatile uint32_t * rc = (const volatile uint32_t *) CACHEABLE(raw);
    const volatile uint32_t * ru = (const volatile uint32_t *) UNCACHEABLE(raw);
    const volatile uint32_t * rom = (const volatile uint32_t *) LOAD24_ROM_AT;
    uint32_t * w = (uint32_t *) CACHEABLE(lv);
    uint32_t raw_words = (uint32_t) (raw_info.pitch * raw_info.height) / 4;
    uint32_t lv_words = (uint32_t) (vram_lv.pitch * vram_lv.height) / 4;
    int reads = raw && raw_words > 4096;
    while (((GET_DIGIC_TIMER() - t0) & 0xFFFFF) < LOAD24_MS * 1000)
    {
        if (kind == LOAD24_LOG)
        {
            /* raw.c, raw_to_ev: two floating-point logarithms a call, worked out by library code (no floating
               point in this processor) */
            for (int i = 0; i < 16; i++)
            {
                union { float f; uint32_t u; } r;
                r.f = raw_to_ev((int) (pos & 1023) * 4 + raw_info.black_level);
                x += r.u;
                pos++;
            }
            steps += 16;
        }
        else if (kind == LOAD24_MISS && reads)
        {
            for (int i = 0; i < 256; i++)
            {
                x += rc[pos];
                pos += 8;               /* 32 bytes on: the cache's next line */
                if (pos >= raw_words)
                {
                    pos = 0;
                }
            }
            steps += 256;
        }
        else if (kind == LOAD24_DIRECT && reads)
        {
            for (int i = 0; i < 256; i++)
            {
                x += ru[pos];
                pos += 8;
                if (pos >= raw_words)
                {
                    pos = 0;
                }
            }
            steps += 256;
        }
        else if (kind == LOAD24_WRITE && lv && lv_words > 4096)
        {
            for (int i = 0; i < 256; i++)
            {
                w[pos] = 0x60006000;    /* grey */
                pos++;
                if (pos >= lv_words)
                {
                    pos = 0;
                }
            }
            steps += 256;
        }
        else if (kind == LOAD24_ROM)
        {
            /* version 24.1: the camera's ROM (Canon's code), only read */
            for (int i = 0; i < 256; i++)
            {
                x += rom[pos];
                pos += 8;               /* 32 bytes on: the cache's next line */
                if (pos >= LOAD24_ROM_WORDS)
                {
                    pos = 0;
                }
            }
            steps += 256;
        }
        else
        {
            for (int i = 0; i < 1024; i++)
            {
                x = x * 1664525u + 1013904223u;
            }
            steps += 1024;
        }
    }
    load24_sink = x;
    return steps;
}

static REQUIRES(LiveVHiPrioTask) EXCLUDES(settings_sem)
unsigned int raw_rec_update_preview(unsigned int ctx)
{
    if (ctx == 0)
    {
        /* version 23: counted for the test's log (lossless_test.h, view_ask) */
        struct lossless_test * lt23 = lossless_test5_get();
        if (lt23) lt23->view_ask++;
    }
    if (!compress_mq) return 0;

    /* just say whether we can preview or not */
    if (ctx == 0)
    {
        int enabled = raw_rec_should_preview();
        {
            struct lossless_test * lt23 = lossless_test5_get();
            if (lt23 && enabled) lt23->view_yes++;
        }
        if (!enabled && preview_dirty)
        {
            /* cleanup the mess, if any */
            raw_set_dirty();
            preview_dirty = 0;
        }
        return enabled;
    }

    /* only consider speed when the recorder is actually busy */
    int queued_frames = MOD(writing_queue_tail - writing_queue_head, COUNT(writing_queue));
    int need_for_speed = (RAW_IS_RECORDING) && (
        (PREVIEW_HACKED && queued_frames > valid_slot_count / 8) ||
        (queued_frames > valid_slot_count / 4)
    );

    struct display_filter_buffers * buffers = (struct display_filter_buffers *) ctx;

    {
        /* version 21: the test module asks for no live picture in this part of a clip */
        struct lossless_test * sat_lt = lossless_test5_get();
        if (sat_lt && sat_lt->sat_noview && RAW_IS_RECORDING)
        {
            sat_lt->sat_skipped++;
            msleep(100);
            return 1;
        }
    }

    {
        /* version 24 (lossless_test.h, view_kind LOAD24_...): no picture, a load in its place, in this task (the
           one that draws the picture, priority 0x18): LOAD24_MS of one kind of work, then as long asleep; the two
           card channels' byte counts before and after each. Which kind of work slows the cards down? */
        struct lossless_test * lt24 = lossless_test5_get();
        if (lt24 && RAW_IS_RECORDING && lt24->view_kind >= LOAD24_FIRST && lt24->view_kind < LOAD24_END)
        {
            int kind = (int) lt24->view_kind;
            uint32_t a[5], b[5], c[5];
            lt24->view_busy = 1;
            load24_mark(a);
            lt24->ld_work[kind] += load24_run(kind, fullsize_buffers[0], buffers->dst_buf);
            load24_mark(b);
            lt24->view_busy = 0;
            msleep(LOAD24_MS);
            load24_mark(c);
            load24_count(lt24, kind, 0, a, b);
            load24_count(lt24, kind, 1, b, c);
            return 1;
        }
    }

    /* fixme: any call to raw_update_params() from another task
     * will reset the preview window (possibly during our preview)
     * resulting in some sort of flicker.
     * We'll take care of our own updates with settings_sem.
     * Raw overlays (histogram etc) seem to be well-behaved. */

    take_semaphore(settings_sem, 0);
    raw_set_preview_rect(skip_x, skip_y, res_x, res_y, 1);
    raw_force_aspect_ratio(0, 0);  

    /* when recording, preview both full-size buffers,
     * to make sure it's not recording every other frame */
    static int fi = 0; fi = !fi;
    uint64_t view_t0 = get_us_clock();          /* version 15 */

    /* version 24 (lossless_test.h, view_kind VIEW24_LEAN; lean_view.h): the lean picture while recording; where it
       does not take the geometry (it then writes nothing) the tree's picture is drawn as always */
    int lean_done = 0;
    {
        struct lossless_test * lt24 = lossless_test5_get();
        if (lt24 && lt24->view_kind == VIEW24_LEAN && RAW_IS_RECORDING && !PREVIEW_HACKED && buffers->dst_buf
            && raw_info.bits_per_pixel == 14 && fullsize_buffers[fi])
        {
            struct lean_geom g;
            g.lv_w = vram_lv.width;
            g.lv_h = vram_lv.height;
            g.lv_pitch = vram_lv.pitch;
            g.sx = lv2raw.sx;
            g.sy = lv2raw.sy;
            g.tx = lv2raw.tx;
            g.ty = lv2raw.ty;
            g.y1 = BM2LV_Y(os.y0);
            g.y2 = BM2LV_Y(os.y_max);
            g.rx = skip_x;
            g.ry = skip_y;
            g.rw = res_x;
            g.rh = res_y;
            g.raw_pitch = raw_info.pitch;
            g.raw_h = raw_info.height;
            g.black = raw_info.black_level;
            g.white = raw_info.white_level;
            lt24->view_busy = 1;
            lean_done = lean_draw(&lean24, &g, (const uint8_t *) UNCACHEABLE(fullsize_buffers[fi]),
                                  (uint8_t *) CACHEABLE(buffers->dst_buf)) > 0;
            lt24->view_busy = 0;
            lt24->lean_tab = lean24.tables;
            if (lean_done)
            {
                lt24->lean_n++;
            }
        }
    }

    if (lean_done)
    {
        /* drawn */
    }
    // legacy engine:
    else if (get_framed_preview_param(FRAMED_PREVIEW_PARAM__ENGINE) == FRAMED_PREVIEW_PARAM__ENGINE__LEGACY)
    {
        raw_preview_fast_ex2(
            RAW_IS_RECORDING ? fullsize_buffers[fi] : (void *)-1,
            PREVIEW_HACKED && RAW_IS_RECORDING ? (void *)-1 : buffers->dst_buf,
            -1,
            -1,
            need_for_speed ? RAW_PREVIEW_GRAY_ULTRA_FAST :
                           /*(shamem_read(0xC0F06804) == 0x93a011b || shamem_read(0xC0F06804) == 0x8d6011b || shamem_read(0xC0F06804) == 0x962011b || shamem_read(0xC0F06804) == 0x8f8011b) && */
                (RAW_IS_RECORDING && prevmode) ? RAW_PREVIEW_GRAY_ULTRA_FAST
                                               : /* 1x3 binning mode test */
                RAW_PREVIEW_COLOR_HALFRES,
            raw_recording_state == RAW_RECORDING);
    }
    // ultrafast engine:
    else
    {
        raw_preview_fast_ex2(
            RAW_IS_RECORDING ? fullsize_buffers[fi] : (void *)-1,
            PREVIEW_HACKED && RAW_IS_RECORDING ? (void *)-1 : buffers->dst_buf,
            -1,
            -1,
            RAW_PREVIEW_ADAPTIVE,
            raw_recording_state == RAW_RECORDING);
    }
    give_semaphore(settings_sem);
    {
        /* version 15: counted for the test's log; a longer pause when the test module asks for one */
        struct lossless_test * lt = lossless_test5_get();
        if (lt && RAW_IS_RECORDING)
        {
            uint32_t dt = (uint32_t) (get_us_clock() - view_t0);
            lt->view_n++;
            lt->view_us += dt;
            if (dt > lt->view_max) lt->view_max = dt;
            if (lt->view_gap > 0) msleep(lt->view_gap);
        }
    }

    // legacy timing method:
    const int framed_preview_timing = get_framed_preview_param(FRAMED_PREVIEW_PARAM__TIMING);
    if (framed_preview_timing == FRAMED_PREVIEW_PARAM__TIMING__LEGACY)
    {
        // be gentle with the CPU, save it for recording (especially if the buffer is almost full):
        msleep(need_for_speed ? ((queued_frames > valid_slot_count / 2) ? 416 : 200) : 20);
    }
    // new timing method (tempered or agressive):
    else
    {
        // when there's too much queued frame, we need to slow down to avoid record stopping
        // note: no need to sleep for nothing when not recording at all (allow realtime preview)
        if (need_for_speed)
        {
            const bool agressive = framed_preview_timing == FRAMED_PREVIEW_PARAM__TIMING__AGRESSIVE;
            msleep(queued_frames > (valid_slot_count >> 1) ? (agressive ? 200 : 416) : (agressive ? 100 : 200));
        }
    }

    preview_dirty = 1;
    return 1;
}

static struct lvinfo_item info_items[] = {
    /* Top bar */
    {
        .name = "Rec. Status",
        .which_bar = LV_TOP_BAR_ONLY,
        .update = recording_status,
        .preferred_position = 50,
        .priority = 10,
    }
};

static unsigned int raw_rec_init()
{
    cam_eos_m = is_camera("EOSM", "2.0.2");
    cam_5d2   = is_camera("5D2",  "2.1.2");
    cam_50d   = is_camera("50D",  "1.0.9");
    cam_550d  = is_camera("550D", "1.0.9");
    cam_6d    = is_camera("6D",   "1.1.6");
    cam_600d  = is_camera("600D", "1.0.2");
    cam_650d  = is_camera("650D", "1.0.4");
    cam_7d    = is_camera("7D",   "2.0.3");
    cam_700d  = is_camera("700D", "1.1.5");
    cam_60d   = is_camera("60D",  "1.1.1");
    cam_70d   = is_camera("70D",  "1.1.2");
    cam_100d  = is_camera("100D", "1.0.1");
    cam_500d  = is_camera("500D", "1.1.1");
    cam_1100d = is_camera("1100D", "1.0.5");

    cam_5d3_113 = is_camera("5D3",  "1.1.3");
    cam_5d3_123 = is_camera("5D3",  "1.2.3");
    cam_5d3 = (cam_5d3_113 || cam_5d3_123);

    /* Card presence is checked when changing the setting and before recording. */
    cam_dualcard = cam_5d3; /* Add any new models later */
    
    if (cam_5d2 || cam_50d)
    {
       raw_video_menu[0].help = "Record RAW video. Press SET to start.";
    }

    /* Hide card spanning on models other than 5D3 */
    for (struct menu_entry * e = raw_video_menu[0].children; !MENU_IS_EOL(e); e++)
    {
        if (!cam_dualcard && streq(e->name, "Card Spanning") )
        {
            e->shidden = 1;
            card_spanning = 0; /* Just to make sure */
        }

        if (!cam_dualcard && streq(e->name, "Preferred card") )
        {
            e->shidden = 1;
            pref_card = 0; /* Just to make sure */
        }

//no sense to show this menu if no cf card included
        if (is_dir("B:/") && !is_dir("A:/") && streq(e->name, "H.264 proxy") )
        {
            e->shidden = 1;
            h264_proxy_menu = 0; /* Just to make sure */
        }            
    }

    menu_add("Movie", raw_video_menu, COUNT(raw_video_menu));

    /* hack: force proper alignment in menu */
    raw_video_menu->children->parent_menu->split_pos = 15;

    lvinfo_add_items (info_items, COUNT(info_items));

    /* some cards may like this */
    if (warm_up)
    {
        NotifyBox(100000, "Card warming up...");
        char warmup_filename[100];
        snprintf(warmup_filename, sizeof(warmup_filename), "%s/warmup.raw", get_dcim_dir());
        FILE* f = FIO_CreateFile(warmup_filename);
        if (f)
        {
            FIO_WriteFile(f, (void*)0x40000000, 8*1024*1024 * (1 << warm_up));
            FIO_CloseFile(f);
            FIO_RemoveFile(warmup_filename);
        }
        NotifyBoxHide();
    }
    
    /* allocate queue that other modules will fill with blocks to write to the current file */
    mlv_block_queue = (struct msg_queue *) msg_queue_create("mlv_block_queue", 100);

    lossless_init();

    settings_sem = create_named_semaphore(0, 1);
    if (cam_dualcard) queue_sem = create_named_semaphore("queue_sem", 1);

    ASSERT(((uint32_t)task_create("compress_task", 0x0F, 0x1000, compress_task, (void *)0) & 1) == 0);

    if (cam_5d3_123)
    {
        /* the task that copies raw rows for the UHD test (it waits until compress_task has a copy for it) */
        rows_go_sem = create_named_semaphore("rows_go_sem", 0);
        rows_done_sem = create_named_semaphore("rows_done_sem", 0);
        /* version 12: the task itself is not made any more. The copy by the processor is a closed road (it halved
           the cards' speed), and the camera has 104 tasks at most: with the cable in, the second writing task did
           not fit. A clip that asks for such a copy ends on its first frame (rows_finish: code -4). */
        (void) rows_task;
    }

    // reinject previously saved preview default values:
    set_framed_preview_param(FRAMED_PREVIEW_PARAM__ENGINE, framed_preview_engine);
    set_framed_preview_param(FRAMED_PREVIEW_PARAM__IDLE_STYLE, framed_preview_idle_style);
    set_framed_preview_param(FRAMED_PREVIEW_PARAM__IDLE_RESOLUTION, framed_preview_idle_resolution);
    set_framed_preview_param(FRAMED_PREVIEW_PARAM__RECORDING_STYLE, framed_preview_recording_style);
    set_framed_preview_param(FRAMED_PREVIEW_PARAM__RECORDING_RESOLUTION, framed_preview_recording_resolution);
    set_framed_preview_param(FRAMED_PREVIEW_PARAM__TIMING, framed_preview_timing);
    set_framed_preview_param(FRAMED_PREVIEW_PARAM__STATISTICS, framed_preview_statistics);

    return 0;
}

static unsigned int raw_rec_deinit()
{
    arm9_remove();
    return 0;
}

MODULE_INFO_START()
    MODULE_INIT(raw_rec_init)
    MODULE_DEINIT(raw_rec_deinit)
MODULE_INFO_END()

MODULE_CBRS_START()
    MODULE_CBR(CBR_VSYNC, raw_rec_vsync_cbr, 0)
    MODULE_CBR(CBR_VSYNC_SETPARAM, raw_rec_vsync_setparam_cbr, 0)
    MODULE_CBR(CBR_KEYPRESS_RAW, raw_rec_keypress_cbr_raw, 0)
    MODULE_CBR(CBR_SHOOT_TASK, raw_rec_polling_cbr, 0)
    MODULE_CBR(CBR_DISPLAY_FILTER, raw_rec_update_preview, 0)
    MODULE_NAMED_CBR("snd_rec_enabled", h264_proxy_snd_rec_cbr)
MODULE_CBRS_END()

MODULE_CONFIGS_START()
    MODULE_CONFIG(kill_gd)
    MODULE_CONFIG(card_spanning)
    MODULE_CONFIG(pref_card)
    MODULE_CONFIG(raw_video_enabled)
    MODULE_CONFIG(resolution_index_x)
    MODULE_CONFIG(res_x_fine)    
    MODULE_CONFIG(aspect_ratio_index)
    MODULE_CONFIG(measured_write_speed)
    MODULE_CONFIG(pre_record)
    MODULE_CONFIG(rec_trigger)
    MODULE_CONFIG(dolly_mode)
    MODULE_CONFIG(movie_restart)
    MODULE_CONFIG(preview_mode)
    MODULE_CONFIG(prevmode)
    MODULE_CONFIG(framed_preview_engine)
    MODULE_CONFIG(framed_preview_idle_style)
    MODULE_CONFIG(framed_preview_idle_resolution)
    MODULE_CONFIG(framed_preview_recording_style)
    MODULE_CONFIG(framed_preview_recording_resolution)
    MODULE_CONFIG(framed_preview_timing)
    MODULE_CONFIG(framed_preview_statistics)
    MODULE_CONFIG(use_srm_memory)
    MODULE_CONFIG(small_hacks)
    MODULE_CONFIG(more_hacks)
    MODULE_CONFIG(one_more_hack)
    MODULE_CONFIG(warm_up)
    MODULE_CONFIG(sync_beep)
    MODULE_CONFIG(output_format)
    MODULE_CONFIG(h264_proxy_menu)
MODULE_CONFIGS_END()
