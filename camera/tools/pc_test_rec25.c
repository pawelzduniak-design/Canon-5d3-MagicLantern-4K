/* PC test of the recorder's decisions that depend on the test's settings (version 25.2): the REAL code of mlv_lite.c,
 * cut out by tools/pc_test_rec25.py (the .inc files), compiled here with stand-ins for the camera.
 *
 * What it checks, for every frame memory the run of version 25 may ask for (the recorder's own 12,337,152 bytes,
 * 8,998,912 and 7,499,776) - the things that went wrong on the camera only, or could:
 *   1. the frame memory size (update_resolution_params, the part that makes it) and how many whole frame memories the
 *      recorder cuts from its memory on the camera's map of 2026-12-06 (alloc_fullsize_buffer, add_mem_suite,
 *      allocate_frame_slots, as setup_buffers calls them): 10 / 15 / 22;
 *   2. that a capture is split (caprows_wanted: the last 64 raw rows, 128 while the compressing task is behind) - on the
 *      camera, 2026-12-06 17:02, version 25.1 refused every split capture with 7,499,776 bytes;
 *   3. what the compressing task does with a frame after its compression (the error branch and version 25's block): a
 *      normal frame, one over the guard, one that wrapped round its memory (-3), one with no end mark, a wait that ran
 *      out (-2), the recorder's own memories, a test compression while idle.
 * The memory map is the camera's (rec_map.inc, written by the .py from the log). Prints "ok" / "FAILED" per check. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include <stdarg.h>

/* ---- the camera's world, as far as the cut-out code needs it */
#define REQUIRES(x)
#define GUARDED_BY(x)
#define NO_THREAD_SAFETY_ANALYSIS
#define FAST
#ifndef MIN
#define MIN(a, b) ((a) < (b) ? (a) : (b))
#define MAX(a, b) ((a) > (b) ? (a) : (b))
#endif
#define COUNT(x) ((int) (sizeof(x) / sizeof((x)[0])))
#define UNCACHEABLE(x) (x)
#define CACHEABLE(x) (x)
#define VIDF_HDR_SIZE 64
#define MAX_WRITER_THREADS 2
#define OUTPUT_COMPRESSION 1
#define BPP 14
#define RAW_IDLE      0
#define RAW_PREPARING 1
#define RAW_RECORDING 2
#define RAW_IS_IDLE      (raw_recording_state == RAW_IDLE)
#include "rec_defs.inc"                  /* ROWS_LESS, as rows_copy.h has it */

static int asserts = 0;
#define ASSERT(x) do { if (!(x)) { asserts++; } } while (0)
static int quiet_printf(const char * fmt, ...) { (void) fmt; return 0; }
#define printf quiet_printf
static const char * format_memory_size(int x) { static char b[32]; sprintf(b, "%d", x); return b; }

#define LOSSLESS_TEST_PROVIDER
#include "lossless_test.h"
static struct lossless_test the_lt;
struct lossless_test * lossless_test5_get(void) { return &the_lt; }

struct memChunk { intptr_t addr; int size; };
struct memSuite { int n; struct memChunk ch[32]; int size; };
static struct memChunk * GetFirstChunkFromSuite(struct memSuite * s) { return s->n ? &s->ch[0] : 0; }
static struct memChunk * GetNextMemoryChunk(struct memSuite * s, struct memChunk * c) { int i = (int) (c - s->ch) + 1; return i < s->n ? &s->ch[i] : 0; }
static int GetSizeOfMemoryChunk(struct memChunk * c) { return c->size; }
static void * GetMemoryAddressOfMemoryChunk(struct memChunk * c) { return (void *) c->addr; }

struct raw_info_pc { int width, height, pitch, bits_per_pixel; void * buffer; struct { int x1, y1, x2, y2; } active_area; };
static struct raw_info_pc raw_info;

/* the recorder's globals the cut-out code uses */
#include "rec_slot.inc"                  /* struct frame_slot, as in mlv_lite.c */
static struct frame_slot slots[1023];
static int total_slot_count = 0, valid_slot_count = 0, reserved_slots_per_frame = 1;
static void * fullsize_buffers[2];
static int frame_size_uncompressed = 0, max_frame_size = 0;
static volatile int v25_mem_on = 0;
static int res_x = 3840, res_y = 2160, skip_y = 60, cam_5d3_123 = 1, cam_eos_m = 0, cam_100d = 0;
static volatile int raw_recording_state = RAW_IDLE;
static volatile int lag244_on = 0;
static struct memSuite * shoot_mem_suite = 0, * srm_mem_suite = 0;
static volatile int buffer_full = 0;
static int frame_count = 100;
static int clip_err_n = 0, clip_err_last = 0;
static void clip_err_note(int code, int clip_frame, int buf, int bytes, uint32_t us)
{
    (void) clip_frame; (void) buf; (void) bytes; (void) us;
    clip_err_n++;
    clip_err_last = code;
}

/* ---- the real code */
static void frame_size(void)
{
#include "rec_frame_size.inc"
}
#include "rec_funcs.inc"

/* ---- version 25.4: the clip files' change at the 4 GB limit (write_frames_to_card and what it calls), with Canon's file
   system and SD driver as a model: a file is not made while the driver's read latch is up (camera, 2026-12-06 18:03) */
#define MAX_PATH 64
typedef struct pc_file PCFILE;
#define FILE PCFILE
static int file_size_limit[2] = { 1, 1 };       /* version 28.1: per card (both changing before 4 GB, as before) */
static int64_t written_chunk[2], written_total[2];
static int chunk_frame_count[2];
static char chunk_filename[2][MAX_PATH];
static struct { int fileNum; } file_hdr[2];
static char raw_movie_filename[MAX_PATH] = "A:/M06-1802.MLV";
static int card_spanning = 1, writing_queue_head = 0, writing_queue_tail = 0;
static int pc_ms = 0, pc_chunk = 0, pc_creates = 0, pc_fail_next_create = 0, pc_writes = 0;
static uint32_t pc_dev_ptr = 0x100000, pc_state[0x20], pc_dummy;
static volatile uint32_t * pc_mem(uint32_t a)
{
    if (a == 0x39960 + 4) return &pc_dev_ptr;
    if (a >= 0x100000 && a < 0x100000 + sizeof(pc_state)) return &pc_state[(a - 0x100000) / 4];
    return &pc_dummy;
}
#define MEM(x) (*pc_mem((uint32_t) (x)))
static int get_ms_clock(void) { return pc_ms; }
#define GET_DIGIC_TIMER() ((uint32_t) pc_ms * 1000)
static void finish_chunk(FILE * f, int thread) { (void) f; (void) thread; pc_ms += 400; }
static int reserve_mlv_chunk(void) { return ++pc_chunk; }
static void get_next_chunk_file_name(char * base, int chunk, char * out, int thread) { sprintf(out, "%c:/M%02d", thread ? 'B' : 'A', chunk); (void) base; }
static int pc_fail_next_headers = 0;
static int write_mlv_chunk_headers(FILE * g, int chunk, int thread)
{
    (void) g; (void) chunk; (void) thread;
    if (pc_fail_next_headers) { pc_fail_next_headers = 0; return 0; }
    return 4096;
}
static void msleep(int ms) { pc_ms += ms; }
static void cover_incomplete_block(FILE * f, int thread) { (void) f; (void) thread; }
static FILE * FIO_CreateFile(const char * name)
{
    pc_creates++;
    pc_ms += 200;
    if (name[0] == 'B' && pc_state[0x50 / 4]) return 0;        /* the SD card: no file while the read latch is up */
    if (pc_fail_next_create) { pc_fail_next_create = 0; return 0; }
    return (FILE *) (intptr_t) (0x7000 + pc_creates);
}
static int FIO_WriteFile(FILE * f, const void * p, int n) { (void) f; (void) p; pc_writes++; return n; }
static void FIO_CloseFile(FILE * f) { (void) f; }
static void FIO_RemoveFile(const char * name) { (void) name; }
#include "rec_file.inc"                  /* split246_..., sd254_... (when there), write_frames_to_card */
#undef FILE

/* one frame after its compression, as the compressing task decides (its error branch and version 25's block) */
static uint8_t jpg_mem[16 * 1024 * 1024];
static int after_frame(int compressed_size, int clip_frame, int cap_rows, int stale)
{
    struct lossless_test * lt23 = lossless_test5_get();
    int raw_rows = cap_rows;
    int raw_bytes = cap_rows ? caprows_area(cap_rows) : 0;
    int raw_gap = 0;
    void * jpg_ptr = jpg_mem;
    int payload_size = compressed_size > 0 ? compressed_size + raw_bytes + raw_gap : compressed_size;
    uint32_t comp_us = 41000;
    int fullsize_index = 0;
    int compression_failed = 0;
    (void) raw_rows;
#include "rec_err_branch.inc"
#include "rec_v25_block.inc"
    return compression_failed;
}
#undef printf

/* ---- the checks */
static int fails = 0, oks = 0;
static void expect(int ok, const char * what, ...)
{
    va_list ap;
    va_start(ap, what);
    fputs(ok ? "   ok " : "   FAILED ", stdout);
    vprintf(what, ap);
    fputs("\n", stdout);
    va_end(ap);
    if (ok) oks++; else fails++;
}

#define MEM_22  7499776
#define MEM_15  8998912
#define MEM_OWN 12337152

/* the camera's memory map (shooting memory, SRM), from the log */
static struct memSuite shoot_map, srm_map;
#include "rec_map.inc"                   /* static void map_fill(int extra) */

/* as setup_buffers: the full-size buffer, then the slots, then the reserved entries per frame */
static int set_up(uint32_t frame_mem, int extra)
{
    int full, per_frame;
    the_lt.frame_mem = frame_mem;
    frame_size();
    map_fill(extra);
    shoot_mem_suite = &shoot_map;
    srm_mem_suite = &srm_map;
    {
        int fullres_buf_size = raw_info.width * (raw_info.height + 2) * BPP / 8;
        fullsize_buffers[0] = alloc_fullsize_buffer(shoot_mem_suite, fullres_buf_size);
        if (!fullsize_buffers[0])
        {
            fullsize_buffers[0] = alloc_fullsize_buffer(srm_mem_suite, fullres_buf_size);
        }
        full = allocate_frame_slots(fullres_buf_size, 1);
        per_frame = MIN(COUNT(slots) / (full ? full : 1) - 1, 3);
        if (per_frame > 1 && allocate_frame_slots(fullres_buf_size, per_frame) != full)
        {
            allocate_frame_slots(fullres_buf_size, 1);
        }
    }
    return valid_slot_count;
}

int main(void)
{
    static const uint32_t mems[3] = { 0, MEM_15, MEM_22 };
    static const int want_slots[3] = { 10, 15, 22 };
    static const uint32_t table_u[12] = { 1 }, table_l[12] = { 2 };

    raw_info.width = 4000;
    raw_info.height = 2220;
    raw_info.pitch = 7000;
    raw_info.bits_per_pixel = 14;
    raw_info.active_area.x1 = 146;
    raw_info.active_area.y1 = 60;
    raw_info.active_area.x2 = 4000;
    raw_info.active_area.y2 = 2220;

    printf("1. frame memories on the camera's map of 2026-12-06 (the real code of mlv_lite.c)\n");
    for (int k = 0; k < 3; k++)
    {
        int lo = set_up(mems[k], 0), mfs = max_frame_size, on = v25_mem_on;
        int hi = set_up(mems[k], 1023);
        expect(mfs == (mems[k] ? (int) mems[k] : MEM_OWN) && on == (mems[k] != 0),
            "frame memory asked %u: the recorder takes %d bytes, test size in use %d", mems[k], mfs, on);
        expect(lo == want_slots[k] && hi == want_slots[k], "... %d whole frame memories (%d with the upper piece sizes), %d wanted",
            lo, hi, want_slots[k]);
        expect(asserts == 0, "... none of the recorder's own checks (ASSERT) failed (%d)", asserts);
    }

    printf("2. split captures (caprows_wanted) while a clip is recorded, 64 raw rows, 128 while behind\n");
    raw_recording_state = RAW_RECORDING;
    the_lt.rows_mode = 1;
    the_lt.raw_rows = 64;
    the_lt.rows_hi = 128;
    for (int k = 0; k < 3; k++)
    {
        int r64, r128;
        set_up(mems[k], 0);
        lag244_on = 0;
        r64 = caprows_wanted(1);
        lag244_on = 1;
        r128 = caprows_wanted(1);
        lag244_on = 0;
        expect(r64 == 64 && r128 == 128, "frame memory %d bytes: a capture is split with %d rows (64 wanted), with %d while "
            "behind (128 wanted)", max_frame_size, r64, r128);
    }

    printf("3. a clip's frame after its compression (frame memories of 7,499,776 bytes, 64 raw rows, table U, guard 92 %%)\n");
    set_up(MEM_22, 0);
    {
        int room = max_frame_size - caprows_area(64) - ROWS_LESS;
        struct { const char * what; int size; int eoi; int clip; int mem_on; int failed, full, too_big, eoi_bad, guard, safe; } sc[] =
        {
            { "a frame of 5.5 MB with its end mark", 5500000, 1, 1, 1, 0, 0, 0, 0, 0, 0 },
            { "a frame over the guard that still fits", 0, 1, 1, 1, 0, 0, 0, 0, 1, 1 },
            { "-3: the output wrapped round its memory", -3, 0, 1, 1, 1, 0, 1, 0, 0, 1 },
            { "a frame of 5.5 MB without its end mark", 5500000, 0, 1, 1, 1, 0, 0, 1, 0, 1 },
            { "-2: the wait for the encoder ran out", -2, 0, 1, 1, 1, 1, 0, 0, 0, 0 },
            { "-3 with the recorder's own memories", -3, 0, 1, 0, 1, 1, 0, 0, 0, 0 },
            { "-3 in a test compression while idle", -3, 0, 0, 1, 1, 0, 0, 0, 0, 0 },
        };
        for (int i = 0; i < COUNT(sc); i++)
        {
            int size = sc[i].size ? sc[i].size : room - 100000, failed;
            memset(jpg_mem, 0, sizeof(jpg_mem));
            if (size > 2 && size <= (int) sizeof(jpg_mem))
            {
                jpg_mem[size - 2] = sc[i].eoi ? 0xFF : 0;
                jpg_mem[size - 1] = sc[i].eoi ? 0xD9 : 0;
            }
            the_lt.table = table_u;
            the_lt.table_safe = table_l;
            the_lt.guard_bytes = (uint32_t) room / 100 * 92;
            the_lt.too_big_n = the_lt.eoi_bad_n = the_lt.guard_n = 0;
            buffer_full = 0;
            v25_mem_on = sc[i].mem_on;
            raw_recording_state = sc[i].clip ? RAW_RECORDING : RAW_IDLE;
            failed = after_frame(size, sc[i].clip ? 500 : 0, sc[i].clip ? 64 : 0, 0);
            expect(failed == sc[i].failed && buffer_full == sc[i].full && (int) the_lt.too_big_n == sc[i].too_big
                && (int) the_lt.eoi_bad_n == sc[i].eoi_bad && (int) (the_lt.guard_n > 0) == sc[i].guard
                && (the_lt.table == table_l) == sc[i].safe,
                "%s: not saved %d (%d), clip ends %d (%d), did not fit %d, no end mark %d, over the guard %d, limited table from now %d",
                sc[i].what, failed, sc[i].failed, buffer_full, sc[i].full, (int) the_lt.too_big_n, (int) the_lt.eoi_bad_n,
                (int) the_lt.guard_n, the_lt.table == table_l);
        }
    }
    printf("4. the clip files' change at the 4 GB limit (write_frames_to_card), the file system and the SD driver as a model\n");
    {
        PCFILE * f;
        int r;
        pc_state[0] = 0xFF6BC848;       /* the SD driver's state as on the 5D3 1.2.3 */
        the_lt.sd_early = 512u * 1024 * 1024;
        /* (a) the CF card at 4,290,000,000 bytes: the next frame of 5.6 MB passes 4 GB: a new file first */
        f = (PCFILE *) (intptr_t) 0x6000;
        written_chunk[0] = 4290000000LL;
        memset((void *) the_lt.chunk246_n, 0, sizeof(the_lt.chunk246_n));
        r = write_frames_to_card(&f, jpg_mem, 5600000, 1, 0);
        expect(r == 1 && the_lt.chunk246_n[0] == 1 && written_chunk[0] == 4096 + 5600000,
            "CF at 4.29 GB: the file is changed before the write, the frame goes to the next file (%d, changes %d)", r,
            (int) the_lt.chunk246_n[0]);
        /* (b) at 3.76 GB: the CF card goes on in its file, the SD card (512 MiB earlier) changes */
        f = (PCFILE *) (intptr_t) 0x6000;
        written_chunk[0] = 3760000000LL;
        r = write_frames_to_card(&f, jpg_mem, 5600000, 1, 0);
        expect(r == 1 && written_chunk[0] == 3760000000LL + 5600000, "CF at 3.76 GB: no change yet (%d)", r);
        f = (PCFILE *) (intptr_t) 0x6000;
        written_chunk[1] = 3760000000LL;
        memset((void *) the_lt.chunk246_n, 0, sizeof(the_lt.chunk246_n));
        r = write_frames_to_card(&f, jpg_mem, 5600000, 1, 1);
        expect(r == 1 && the_lt.chunk246_n[1] == 1, "SD at 3.76 GB: its file is changed now, 512 MiB before the CF card's (%d, %d)",
            r, (int) the_lt.chunk246_n[1]);
        /* (c) the SD card's next file while the driver's read latch is up (camera, 2026-12-06 18:03) */
        f = (PCFILE *) (intptr_t) 0x6000;
        written_chunk[1] = 4290000000LL;
        pc_state[0x50 / 4] = 1;
        the_lt.sd_unlatch_n = 0;
        r = write_frames_to_card(&f, jpg_mem, 5600000, 1, 1);
        expect(r == 1 && pc_state[0x50 / 4] == 0 && the_lt.sd_unlatch_n >= 1,
            "SD with the read latch up: the latch is cleared, the next file made, the clip goes on (%d, cleared %d)", r,
            (int) the_lt.sd_unlatch_n);
        /* (d) the SD card's next file not made at the first try (latch down) */
        f = (PCFILE *) (intptr_t) 0x6000;
        written_chunk[1] = 4290000000LL;
        pc_state[0x50 / 4] = 0;
        pc_fail_next_create = 1;
        the_lt.sd_create_retry_n = 0;
        r = write_frames_to_card(&f, jpg_mem, 5600000, 1, 1);
        expect(r == 1 && the_lt.sd_create_retry_n == 1, "SD: a file not made at the first try is made at the second (%d, %d)", r,
            (int) the_lt.sd_create_retry_n);
        /* (e) the SD card's next file made, but its headers not written at the first try */
        f = (PCFILE *) (intptr_t) 0x6000;
        written_chunk[1] = 4290000000LL;
        pc_fail_next_headers = 1;
        the_lt.sd_create_retry_n = 0;
        r = write_frames_to_card(&f, jpg_mem, 5600000, 1, 1);
        expect(r == 1 && the_lt.sd_create_retry_n == 1 && written_chunk[1] == 4096 + 5600000,
            "SD: headers not written at the first try: the file is made again (%d, %d)", r, (int) the_lt.sd_create_retry_n);
        /* (f) without the test's setting (sd_early 0) the SD card changes at the limit, as before version 25.4 */
        f = (PCFILE *) (intptr_t) 0x6000;
        the_lt.sd_early = 0;
        written_chunk[1] = 3760000000LL;
        memset((void *) the_lt.chunk246_n, 0, sizeof(the_lt.chunk246_n));
        r = write_frames_to_card(&f, jpg_mem, 5600000, 1, 1);
        expect(r == 1 && the_lt.chunk246_n[1] == 0 && written_chunk[1] == 3760000000LL + 5600000,
            "sd_early 0: the SD card at 3.76 GB goes on in its file (%d, changes %d)", r, (int) the_lt.chunk246_n[1]);
    }

    printf("\n%d checks ok, %d FAILED\n", oks, fails);
    return fails ? 1 : 0;
}
