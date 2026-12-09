/* PC stand-in for the "saturated clip" of version 24.
 *
 * The code under test is the REAL block of uhd32.c (cut out by pc_test_sat.py between its two marker lines and
 * included here as sat_block.inc) with the real lossless_test.h and mlv_lite_status.h.
 * Everything around it is a model: the clock, the timer, the registers, and the recorder - frames arriving every
 * 41722 us into 10 frame memories, the rules the patches put into mlv_lite.c (after every compressed frame the
 * oldest waiting frames are dropped while fewer than sat_keep memories are free; a paused writing task writes
 * nothing; with sat_stale a frame is ready one period sooner and is counted in stale_n), cards with one speed
 * alone and another in the pair. The MiB/s of the model are inputs, not measurements.
 * Version 24, the model's part: a frame takes at least sat_pad bytes; with sat_pair a writing task that finds the
 * oldest waiting frame in the 32 MB block the other task writes from takes the next one, and the pair is PAIR_PM
 * faster (an input: the camera's answer is what the clip is for); the lean picture takes 15 ms and costs the cards
 * LEAN_PM, the tree's 52 ms and TREE_PM; a load (view_kind 2..7) runs 20 ms, sleeps 20 ms and fills ld_...;
 * fill_addr and view_busy are set as the recorder sets them.
 *
 * usage: pc_test_sat.exe <scenario>      (see main)
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdarg.h>
#include <stdint.h>

#define WEAK_FUNC(x)
#include "lossless_test.h"
#include "mlv_lite_status.h"

/* ---- what uhd32.c has around the block ---- */
#define US_MASK         0xFFFFF
#define LOG_FILE        "UHD32.LOG"
#define TICK_US         100
typedef void (*timerCbr_t)(int, void *);
struct clip
{
    int sat, sat_dropped;
    int pair, lean;                     /* version 24 */
    int rearm, rows_hi;                 /* version 24.4 */
    int ran, ok, frames, target, buffer_full;   /* what sat_screen reads of the run's first clip */
};

static uint64_t now_us = 0;             /* the model's time */
static uint32_t spin_us = 0;            /* ... and what the loop of close readings has used of the next tick */
static int spins = 0;
static int big_ok = 0;                  /* version 28.1 (T0): no card writes past 4 GB here */
static void model_tick(void);
static int get_ms_clock(void) { return (int) (now_us / 1000); }
static uint32_t timer_reg(void) { return (uint32_t) ((now_us + spin_us) & US_MASK); }
#define GET_DIGIC_TIMER() timer_reg()
static uint32_t usd(uint32_t later, uint32_t earlier) { return (later - earlier) & US_MASK; }
static int cli_depth = 0, cli_bad = 0;  /* interrupts off / on again: must come in pairs */
static uint32_t cli(void) { if (cli_depth++) cli_bad++; return 0x1234; }
static void sei(uint32_t old) { if (--cli_depth || old != 0x1234) cli_bad++; }
static uint32_t reg_read(uint32_t addr);
#define MEM(a) reg_read(a)
/* version 24: uhd32.c declares these two before the block (edmac-memcpy.c, edmac.c) */
static uint32_t raw_write_chan = 4;
static int bad_chan = 0;
static uint32_t edmac_get_pointer(uint32_t channel);
/* the loop of close readings: 25 us a turn on the model's clock */
static void sat_spin(void)
{
    spins++;
    spin_us += 25;
    if (spin_us >= TICK_US)
    {
        spin_us = 0;
        now_us += TICK_US;
        model_tick();
    }
}
#define SAT_SPIN() sat_spin()

static char logbuf[1 << 22];
static int loglen = 0, long_lines = 0;
static void log_fmt(const char * fmt, ...)
{
    char l[2048];
    va_list ap;
    int n;
    va_start(ap, fmt);
    n = vsnprintf(l, sizeof(l), fmt, ap);
    va_end(ap);
    if (n > 223)
    {
        long_lines++;                   /* the camera's LOG keeps 223 characters of one call */
        l[223] = 0;
        n = 223;
    }
    if (loglen + n < (int) sizeof(logbuf) - 1)
    {
        memcpy(logbuf + loglen, l, n);
        loglen += n;
        logbuf[loglen] = 0;
    }
}
#define LOG(...) log_fmt(__VA_ARGS__)

static char box[512];
static int box_n = 0, box_bad = 0;
static void NotifyBox(int ms, const char * fmt, ...)
{
    va_list ap;
    int n, col = 0;
    va_start(ap, fmt);
    n = vsnprintf(box, sizeof(box), fmt, ap);
    va_end(ap);
    box_n++;
    if (n > 98) box_bad++;
    for (const char * p = box; *p; p++)
    {
        col = (*p == '\n') ? 0 : col + 1;
        if (col > 38) { box_bad++; break; }
    }
    (void) ms;
}

static int flushes = 0;
static void out_flush(void) { flushes++; }

static timerCbr_t timer_cbr = 0;
static uint64_t timer_at = 0;
static int timer_sets = 0;
int SetHPTimerAfterNow(int delay_us, timerCbr_t cbr, timerCbr_t over, void * priv)
{
    timer_cbr = cbr; timer_at = now_us + delay_us; timer_sets++;
    (void) over; (void) priv;
    return 0;
}
int SetHPTimerNextTick(int last_expiry, int offset, timerCbr_t cbr, timerCbr_t over, void * priv)
{
    timer_cbr = cbr; timer_at = (uint64_t) (uint32_t) last_expiry + offset;
    (void) over; (void) priv;
    return 0;
}

static struct lossless_test lt_mem;
static int lt_size_wrong = 0;
struct lossless_test * lossless_test5_get(void) { return &lt_mem; }
int lossless_test21_size(void) { return (int) sizeof(struct lossless_test) - (lt_size_wrong ? 44 : 0); }
int mlv_lite_get_status(struct mlv_lite_status * s) { (void) s; return 0; }

#include "sat_block.inc"

/* uhd32.c's own function (cut out by pc_test_sat.py) */
#include "log_speed.inc"

/* ---- the model of the recorder and the cards ---- */
#define SLOTS           10
#define PERIOD_US       41722
enum { S_FREE, S_BUSY, S_FULL, S_WRITING };
static int slot[SLOTS];
static uint64_t slot_ready[SLOTS];
static int queue[64], q_head = 0, q_tail = 0;
static int frames = 0, memory_full = 0;
static uint32_t frame_bytes = 7424000;
/* MiB/s x 100: alone and in the pair; and what the live picture / the idle encoder do to them, per mille */
static int speed_alone[2] = { 11150, 8720 }, speed_pair[2] = { 7300, 7200 };
static int picture_pm = 950, stale_pm = 1040;
#define TREE_PM         950             /* per mille of the cards' speed with the tree's picture */
#define LEAN_PM         985             /* ... with the lean one */
#define LOAD_PM         970             /* ... with loads in the picture's place */
#define PAIR_PM         1050            /* ... with frames picked by memory block */
static uint64_t busy_until = 0;         /* the picture's task draws the lean picture or runs a load until then */
static int spread_ms = 0, rearm_ms = 0, rearm_bad = 0, rows128_ms = 0, rows64_ms = 0, rows_bad = 0;  /* version 24.3 */
static int pair2_ms = 0, gap_ms = 0, gap_bad = 0, hi_bad = 0;      /* version 24.4 */
static int gap600_ms = 0, split_ms = 0, split_bad = 0;              /* version 25 */
static int kinds_seen = 0;              /* bit k: view_kind k was set while a load was due */
static uint64_t stall_from[2], stall_to[2];     /* a card that takes nothing for a while */
static int bad_reads = 0;

struct writer
{
    int writing, slot_i, t0_ms;
    uint32_t bytes;                     /* version 24: of this frame */
    double left;
    uint64_t wake;
    uint32_t addr;
};
static struct writer wr[2];
static uint64_t next_frame = 0, next_view = 0;

static uint32_t slot_bytes[SLOTS];      /* version 24: what the frame in a memory takes in the file */

static int count_free(void)
{
    int n = 0;
    for (int i = 0; i < SLOTS; i++) n += slot[i] == S_FREE;
    return n;
}

/* the registers the block may read: the five channels' address, bytes, control and flags; the capture address */
static uint32_t reg_read(uint32_t addr)
{
    if (addr >= 0xC0530000 && addr < 0xC05300A0)
    {
        int ch = (int) ((addr - 0xC0530000) / 0x20), off = (int) (addr & 0x1F);
        int t = ch == 0 ? 0 : ch == 1 ? 1 : -1;     /* the CF's channel first, the SD's second */
        switch (off)
        {
            case 0x00: return t < 0 ? 0 : wr[t].addr;
            case 0x04: return t < 0 ? 0 : wr[t].writing ? (uint32_t) wr[t].left : 0;
            case 0x10: return t < 0 ? 0x20 : (t ? 0x38 : 0x3C) | (wr[t].writing ? 1 : 0);
            case 0x14: return 0;
        }
    }
    bad_reads++;                        /* a register the block has no business reading */
    return 0xDEAD0000;
}

static uint32_t edmac_get_pointer(uint32_t channel)
{
    if (channel != raw_write_chan)
    {
        bad_chan++;
        return 0xFFFFFFFF;
    }
    return 0x56000064 + (uint32_t) ((now_us + spin_us) % PERIOD_US) * 372;
}

/* the model's memory: frame memory s begins at 0x42000080 + s * 16 MB, so two memories share a 32 MB block */
static uint32_t slot_addr(int s) { return 0x42000080 + (uint32_t) s * 0x1000000; }
static int same_block(int a, int b) { return (slot_addr(a) >> 25) == (slot_addr(b) >> 25); }

static void writer_run(int t)
{
    struct writer * w = &wr[t];
    struct lossless_test * lt = &lt_mem;
    if (w->writing || now_us < w->wake) return;
    /* the rule of the patch (mlv_lite.c, raw_video_rec_task) */
    if (lt->sat_on && (lt->sat_pause & (1 << t))) { w->wake = now_us + 10000; return; }
    if (q_head == q_tail) { w->wake = now_us + 10000; return; }
    {
        int s = queue[q_head];
        if (slot[s] != S_FULL) { w->wake = now_us + 20000; return; }
        /* the rule of version 24 (mlv_lite.c, pair24_pick), in the model's terms: one frame further */
        if (wr[!t].writing)
        {
            lt->pair_picks++;
            if (same_block(s, wr[!t].slot_i))
            {
                int nx = (q_head + 1) % 64;
                lt->pair_clash++;
                if (lt->sat_pair && nx != q_tail && slot[queue[nx]] == S_FULL && !same_block(queue[nx], wr[!t].slot_i))
                {
                    queue[q_head] = queue[nx];
                    queue[nx] = s;
                    s = queue[q_head];
                    lt->pair_moved++;
                }
            }
        }
        q_head = (q_head + 1) % 64;
        slot[s] = S_WRITING;
        w->writing = 1;
        w->slot_i = s;
        w->bytes = slot_bytes[s];
        w->left = w->bytes;
        w->t0_ms = get_ms_clock();
        w->addr = slot_addr(s);
        lt->wr_lo[t] = w->addr;
        lt->wr_hi[t] = w->addr + w->bytes;
    }
}

static void writer_tick(int t)
{
    struct writer * w = &wr[t];
    struct lossless_test * lt = &lt_mem;
    if (!w->writing) return;
    if (!(now_us >= stall_from[t] && now_us < stall_to[t]))
    {
        int v = wr[!t].writing ? speed_pair[t] : speed_alone[t];
        double moved;
        if (!lt->sat_noview) v = v * picture_pm / 1000;
        if (lt->sat_stale) v = v * stale_pm / 1000;
        if (lt->sat_pair) v = v * PAIR_PM / 1000;
        moved = (double) v / 100.0 * 1048576.0 * TICK_US / 1e6;
        w->left -= moved;
        w->addr += (uint32_t) moved;
    }
    if (w->left <= 0)
    {
        w->writing = 0;
        slot[w->slot_i] = S_FREE;
        lt->wr_hi[t] = 0;
        lt->sat_blocks[t] += w->bytes >> 9;
        lt->sat_ms[t] += (uint32_t) (get_ms_clock() - w->t0_ms);
        lt->sat_calls[t]++;
        lt->sat_last[t] = (uint32_t) get_ms_clock();
        w->wake = now_us;
    }
}

static void model_tick(void)
{
    struct lossless_test * lt = &lt_mem;
    if (now_us >= next_frame && !memory_full)
    {
        int s = -1;
        next_frame += PERIOD_US;
        for (int i = 0; i < SLOTS; i++) if (slot[i] == S_FREE) { s = i; break; }
        if (s < 0)
        {
            memory_full = 1;
        }
        else
        {
            int stale = lt->sat_on && lt->sat_stale;
            slot[s] = S_BUSY;
            lt->fill_addr = slot_addr(s);       /* version 24 (mlv_lite.c, the compressing task) */
            /* version 24 (mlv_lite.c, sat_pad): a frame takes at least sat_pad bytes in the file */
            slot_bytes[s] = frame_bytes;
            if (lt->sat_on && lt->sat_pad && frame_bytes < lt->sat_pad)
            {
                slot_bytes[s] = lt->sat_pad;
                lt->pad_n++;
            }
            /* captured, then compressed; with the encoder idle (the rule of the patch): captured only */
            slot_ready[s] = now_us + (stale ? 1 : 2) * PERIOD_US;
            if (stale) lt->stale_n++;
            queue[q_tail] = s;
            q_tail = (q_tail + 1) % 64;
            frames++;
        }
    }
    lt->c_stage = (lt->sat_on && lt->sat_stale) ? 0 : 2;
    for (int i = 0; i < SLOTS; i++)
    {
        if (slot[i] == S_BUSY && now_us >= slot_ready[i])
        {
            slot[i] = S_FULL;
            /* the rule of the patch (mlv_lite.c, sat21_drop): after every compressed frame */
            if (lt->sat_on)
            {
                int keep = lt->sat_keep > 0 ? lt->sat_keep : 2;
                for (int n = 0; n < 4 && count_free() < keep; n++)
                {
                    if (q_head == q_tail || slot[queue[q_head]] != S_FULL) break;
                    {
                        /* version 22 (mlv_lite.c, sat22_occupancy), in the model's terms: a frame 7300 KiB, a memory 12048 */
                        uint32_t used = 0;
                        int fr = 0;
                        for (int j = 0; j < SLOTS; j++)
                        {
                            if (slot[j] != S_FREE) { used += 7300; fr++; }
                        }
                        if (!lt->occ_n || used < lt->occ_used_min) lt->occ_used_min = used;
                        if (used > lt->occ_used_max) lt->occ_used_max = used;
                        lt->occ_frames += fr;
                        lt->occ_used_kb += used;
                        lt->occ_cap_kb += 12048;
                        lt->occ_free_kb += 12048 * count_free();
                        lt->occ_rest_kb += 4748 * fr;
                        lt->occ_n++;
                    }
                    slot[queue[q_head]] = S_FREE;
                    q_head = (q_head + 1) % 64;
                    lt->sat_dropped++;
                }
            }
        }
    }
    if (now_us >= next_view)
    {
        lt->view_ask++;                 /* version 23: the display filter asks, the recorder says yes */
        lt->view_yes++;
        if (lt->sat_noview)
        {
            lt->sat_skipped++;
            next_view = now_us + 100000;
        }
        else if (lt->view_kind >= LOAD24_FIRST && lt->view_kind < LOAD24_END)
        {
            /* version 24 (mlv_lite.c, raw_rec_update_preview): a load of 20 ms, then 20 ms asleep; the model's
               cards: 60 KiB/ms each under the load, 80 in the sleep, one window in eight not counted */
            int k = (int) lt->view_kind;
            static int nth = 0;
            kinds_seen |= 1 << k;
            lt->ld_work[k] += 5000;         /* version 24.1: the model's 250 steps a ms */
            for (int j = 0; j < 2; j++)
            {
                if ((nth++ & 7) == 7)
                {
                    lt->ld_bad[k][j]++;
                    continue;
                }
                lt->ld_n[k][j]++;
                lt->ld_us[k][j] += 20000;
                lt->ld_cf[k][j] += (j ? 80 : 60) * 20 * 2;
                lt->ld_sd[k][j] += (j ? 80 : 60) * 20 * 2;
            }
            busy_until = now_us + 20000;
            picture_pm = LOAD_PM;
            next_view = now_us + 40000;
        }
        else
        {
            int lean = lt->view_kind == VIEW24_LEAN;
            lt->view_n++;
            lt->view_us += lean ? 15000 : 52000;
            if (lean)
            {
                lt->lean_n++;
                lt->lean_tab = 1;
                busy_until = now_us + 15000;
            }
            picture_pm = lean ? LEAN_PM : TREE_PM;
            next_view = now_us + (lean ? 15000 : 52000) + 200000 + (uint64_t) lt->view_gap * 1000;
        }
    }
    lt->view_busy = now_us < busy_until;
    for (int t = 0; t < 2; t++) writer_tick(t);
    for (int t = 0; t < 2; t++) writer_run(t);
    if (timer_cbr && now_us >= timer_at)
    {
        timerCbr_t f = timer_cbr;
        uint64_t at = timer_at;
        timer_cbr = 0;
        f((int) at, 0);
    }
}

/* ---- a run ---- */
static int fails = 0;
static void expect(int ok, const char * what, ...)
{
    char l[256];
    va_list ap;
    va_start(ap, what);
    vsnprintf(l, sizeof(l), what, ap);
    va_end(ap);
    printf("   %s: %s\n", ok ? "ok" : "FAILED", l);
    if (!ok) fails++;
}

static int within(int v, int want, int pct)
{
    int d = v - want;
    if (d < 0) d = -d;
    return d * 100 <= want * pct;
}

int main(int argc, char ** argv)
{
    const char * sc = argc > 1 ? argv[1] : "standard";
    struct clip c, first;
    struct lossless_test * lt = &lt_mem;
    struct mlv_lite_status st;
    int end_ms = SAT_SECONDS * 1000, t_rec, bad_pause = 0, max_gap = 0, noview_ms = 0, stale_ms = 0, sentinel = 0x5A5A5A5A;
    int pause_seen[4] = { 0, 0, 0, 0 };
    int pair_ms = 0, lean_ms = 0, load_ms = 0, pad_bad = 0;

    memset(&c, 0, sizeof(c));
    memset(lt, 0, sizeof(*lt));
    lt->raw_rows = ROWS244;             /* version 24.4: the clip's raw rows, set by the test module before the clip */
    memset(&first, 0, sizeof(first));
    first.ran = 1;                      /* the run's first clip: recorded whole and ok */
    first.ok = 1;
    first.frames = first.target = 1439;
    memset(&st, 0, sizeof(st));
    c.sat = 1;
    c.pair = 2;                         /* as uhd32.c sets the saturated clip up (version 24.4) */
    c.lean = 1;
    c.rearm = 1;
    c.rows_hi = ROWS244_HI;
    now_us = 5000000;                   /* the camera has been on for a while */
    if (!strcmp(sc, "dark"))     { frame_bytes = 5248000; }         /* 120 MiB/s made: less than the pair takes */
    if (!strcmp(sc, "fast"))     { speed_pair[0] = speed_pair[1] = 9800; }  /* a pair that takes more than 171 MiB/s */
    if (!strcmp(sc, "cfstall"))  { frame_bytes = 7680000; }         /* frames larger than sat_pad: none made longer */
    if (!strcmp(sc, "early"))    { end_ms = 35000; }                /* the clip ends in phase 6 */
    if (!strcmp(sc, "mismatch"))
    {
        lt_size_wrong = 1;
        lt->sat_on = lt->sat_keep = lt->sat_pause = lt->sat_noview = sentinel;
        lt->sat_stale = (uint32_t) sentinel;
        lt->sat_pair = lt->view_kind = lt->sat_pad = lt->pair_picks = lt->lean_n = (uint32_t) sentinel;
    }
    if (!strcmp(sc, "cfstall"))  { stall_from[0] = now_us + 11000000; stall_to[0] = stall_from[0] + 400000; }
    if (!strcmp(sc, "bothstall")){ stall_from[0] = stall_from[1] = now_us + 11000000; stall_to[0] = stall_to[1] = stall_from[0] + 120000; }
    printf("scenario %s: frames of %u bytes every %d us (%.1f MiB/s), cards alone %d / %d, in the pair %d / %d (x 0.01 MiB/s)\n", sc,
        frame_bytes, PERIOD_US, frame_bytes / 1048576.0 * 1e6 / PERIOD_US, speed_alone[0], speed_alone[1], speed_pair[0], speed_pair[1]);

    /* before the clip (arm_begin) */
    lt->view_gap = GAP244_MS;           /* c->gap */
    sat_begin(&c, lt);
    next_frame = now_us;
    next_view = now_us + 100000;
    t_rec = get_ms_clock();

    /* the watch loop of run_clip: every 20 ms */
    for (uint64_t next_watch = now_us + 20000; ; now_us += TICK_US)
    {
        model_tick();
        if (now_us < next_watch) continue;
        next_watch += 20000;
        {
            int el = get_ms_clock() - t_rec;
            st.state = 2;
            st.frames = frames;
            st.free_slots = count_free();
            st.total_slots = SLOTS;
            st.buffer_full = memory_full;
            if (!lt_size_wrong)
            {
                if ((unsigned) lt->sat_pause < 4) pause_seen[lt->sat_pause]++; else bad_pause++;
                if (lt->view_gap > max_gap) max_gap = lt->view_gap;
                if (lt->sat_noview) noview_ms += 20;
                if (lt->sat_stale) stale_ms += 20;
                if (lt->sat_pair) pair_ms += 20;
                if (lt->sat_pair == 2) pair2_ms += 20;      /* version 24.4 */
                if (lt->view_gap == GAP244_MS) gap_ms += 20;
                else if (lt->view_gap == GAP25_MS) gap600_ms += 20;   /* version 25 */
                else if (lt->view_gap) gap_bad++;
                if (lt->split_write == 1) split_ms += 20;             /* version 25 */
                else if (lt->split_write) split_bad++;
                if (lt->rows_hi != ROWS244_HI || lt->lag_limit != LAG244_US) hi_bad++;
                if (lt->sat_spread) spread_ms += 20;        /* version 24.3 */
                if (lt->rearm_clip == REARM_V_NONE) rearm_ms += 20;
                else if (lt->rearm_clip) rearm_bad++;
                if (lt->raw_rows == 128) rows128_ms += 20;
                else if (lt->raw_rows == 64) rows64_ms += 20;
                else if (lt->raw_rows != SAT243_ROWS) rows_bad++;
                if (lt->view_kind == VIEW24_LEAN) lean_ms += 20;
                if (lt->view_kind >= LOAD24_FIRST) load_ms += 20;
                if (lt->sat_pad != SAT_PAD_KIB * 1024) pad_bad++;
            }
            if (memory_full || el >= end_ms) break;
            sat_step(el, &st);
        }
    }
    sat_finish(&c, &st);
    for (int i = 0; i < 2000; i++, now_us += TICK_US) model_tick();     /* the recorder stops, LiveView comes back */
    sat_off();
    sat_log(&c);
    sat_sum();
    sat_screen("measuring clip, 123 frames dropped\non purpose", &first);

    printf("%s", logbuf);
    printf("screen at the end: \"%s\"\n", box);
    printf("model: %d frames, memory full %d, dropped %d, encoder idle for %d, timers set %d, loop turns %d, log flushed %d times, log %d bytes\n",
        frames, memory_full, (int) lt->sat_dropped, (int) lt->stale_n, timer_sets, spins, flushes, loglen);

    /* ---- what has to hold ---- */
    expect(long_lines == 0, "no LOG call longer than 223 characters (%d)", long_lines);
    expect(cli_depth == 0 && cli_bad == 0, "interrupts switched off and on again in pairs");
    expect(bad_reads == 0 && bad_chan == 0, "no register read but the channels' address, bytes, control and flags (%d others); "
        "the capture address asked of channel raw_write_chan only (%d others)", bad_reads, bad_chan);
    if (!strcmp(sc, "mismatch"))
    {
        expect(lt->sat_on == sentinel && lt->sat_keep == sentinel && lt->sat_pause == sentinel && lt->sat_noview == sentinel
            && lt->sat_stale == (uint32_t) sentinel && lt->sat_pair == (uint32_t) sentinel && lt->view_kind == (uint32_t) sentinel
            && lt->sat_pad == (uint32_t) sentinel && lt->pair_picks == (uint32_t) sentinel && lt->lean_n == (uint32_t) sentinel,
            "a recorder of another build: none of its new fields written");
        expect(timer_sets == 0 && spins == 0, "... no timer, no loop of readings");
        printf("%s\n", fails ? "SCENARIO FAILED" : "scenario ok");
        return fails ? 1 : 0;
    }
    expect(box_bad == 0 && box_n == 1, "screen message within 98 characters and 38 a line (%d shown, %d bad)", box_n, box_bad);
    expect(lt->sat_on == 0 && lt->sat_pause == 0 && lt->sat_noview == 0 && lt->sat_stale == 0 && lt->view_gap == 0
        && lt->sat_pair == 0 && lt->view_kind == VIEW24_TREE && lt->sat_pad == 0 && lt->sat_spread == 0 && lt->rearm_clip == 0
        && lt->rows_hi == 0,
        "recorder as always at the end (frames as they come, the tree's picture, frames as made)");
    expect(pad_bad == 0, "every frame of the clip asked to take %d KiB (%d polls otherwise)", SAT_PAD_KIB, pad_bad);
    expect(bad_pause == 0 && pause_seen[3] >= 10 && pause_seen[3] <= 17, "both cards held for the first 300 ms only (%d polls)", pause_seen[3]);
    expect(sat_burst == -1 && timer_cbr == 0, "no timer left running");
    expect(max_gap == GAP25_MS && gap_bad == 0, "a pause of %d or %d ms after a picture where asked for, no other (%d polls)",
        GAP244_MS, GAP25_MS, gap_bad);
    expect(lt->split_write == 0 && split_bad == 0, "version 25: two write calls a frame switched off at the end, no other value (%d polls)",
        split_bad);
    expect(hi_bad == 0, "%d raw rows while the compressing task is more than %d us behind: asked for the whole clip (%d polls otherwise)",
        ROWS244_HI, LAG244_US, hi_bad);
    if (!strcmp(sc, "standard") || !strcmp(sc, "cfstall") || !strcmp(sc, "bothstall") || !strcmp(sc, "dark") || !strcmp(sc, "fast"))
    {
        int fast = !strcmp(sc, "fast");
        expect(!memory_full, "the memory never ran full");
        expect(!lt->sat_dropped || (lt->occ_n == lt->sat_dropped && strstr(logbuf, "memory when a frame was dropped") != 0),
            "version 22: the memory looked at with every drop (%d), and the log says so", (int) lt->occ_n);
        expect(sat_done == SAT_PHASES, "all %d phases counted (%d)", SAT_PHASES, sat_done);
        expect(within(noview_ms, 18000, 2), "no picture asked for 18 s: phases 3, 4 and 7 (%d ms)", noview_ms);
        expect(stale_ms == 0 && lt->stale_n == 0, "the encoder idle in no phase (%d ms, %d frames)", stale_ms, (int) lt->stale_n);
        expect(within(gap_ms, 15000, 2), "the pause of 300 ms after a picture for 15 s: before the first phase, phases 1 and 5 (%d ms)", gap_ms);
        expect(within(gap600_ms, 12000, 2), "version 25: the pause of 600 ms for 12 s: phases 2 and 6 (%d ms)", gap600_ms);
        expect(within(split_ms, 12000, 2), "version 25: each frame in two write calls for 12 s: phases 4 and 7 (%d ms)", split_ms);
        expect(within(pair2_ms, 45000, 2), "the block being filled left for 45 s: before the first phase and all 7 phases (%d ms)", pair2_ms);
        expect(pause_seen[1] == 0 && pause_seen[2] == 0, "no phase with one card alone (%d and %d polls)", pause_seen[2], pause_seen[1]);
        /* version 24.3: picked by block in the queue all the clip long (3 s before the first phase, 42 s, 1 s after) */
        expect(within(pair_ms, 46000, 2), "frames picked by memory block for 46 s (%d ms)", pair_ms);
        /* a capture's memory by block: all but phase 3 */
        expect(spread_ms == 0, "a capture's memory chosen by block in no phase (%d ms)", spread_ms);
        expect(within(rearm_ms, 45000, 2) && rearm_bad == 0, "lean re-arm asked for 45 s: before the first phase and all 7 phases (%d ms; %d polls with another value)",
            rearm_ms, rearm_bad);
        expect(rows128_ms == 0 && within(rows64_ms, 45000, 2) && rows_bad == 0,
            "128 raw rows never (%d ms), 64 for 45 s (%d ms), %d otherwise (%d polls with another number)", rows128_ms, rows64_ms,
            SAT243_ROWS, rows_bad);
        expect(strstr(logbuf, "captures by frame memory, same order:") != 0 && strstr(logbuf, "frames ready when one was taken") != 0
            && strstr(logbuf, "encoder: lean re-arm") != 0, "version 24.3's lines are in the log");
        expect(strstr(logbuf, "compressions that ended after the next frame came:") != 0
            && strstr(logbuf, "the oldest waiting frame lay in the block being filled") != 0, "version 24.4's lines are in the log");
        expect(within(lean_ms, 28000, 3), "the lean picture asked for 28 s: before the first phase, phases 1, 2, 5, 6, after phase 7 (%d ms)", lean_ms);
        expect(load_ms == 0 && kinds_seen == 0 && strstr(logbuf, "loads in the picture's task") == 0,
            "no load in any phase (%d ms, mask %x), no load lines in the log", load_ms, kinds_seen);
        for (int b = 0; b < SAT_SLOW; b++)
        {
            expect(sat_taken[b] == SAT_SAMPLES && sat_burst_ph[b] == b, "readings %d: %d a millisecond apart in phase %d", b + 1, sat_taken[b],
                sat_burst_ph[b] + 1);
        }
        for (int f = 0; f < SAT_FAST; f++)
        {
            int b = SAT_SLOW + f;
            const struct sat_sample * a = sat_at(b);
            int span = sat_taken[b] > 1 ? (int) usd(a[sat_taken[b] - 1].t & US_MASK, a[0].t & US_MASK) : 0;
            expect(sat_taken[b] == SAT_FAST_N && sat_burst_ph[b] == f && span >= 40000 && span <= 60000,
                "readings %d: %d close ones in phase %d over %d us", b + 1, sat_taken[b], sat_burst_ph[b] + 1, span);
        }
        {
            /* both channels are followed; the capture address and the memory being filled are there; the picture's
               task is seen at work in the burst of a load phase and never in a phase without a picture */
            const struct sat_sample * a = sat_at(0), * l = sat_at(4), * n = sat_at(2);
            int busy = 0, idle_busy = 0, cap_ok = 1, fill_ok = 1;
            for (int i = 0; i < SAT_SAMPLES; i++)
            {
                busy += (int) (l[i].fill >> 31);
                idle_busy += (int) (n[i].fill >> 31);
                cap_ok &= (a[i].cap & 0x1FFFFFFF) >= 0x16000064 && (a[i].cap & 0x1FFFFFFF) < 0x16000064 + PERIOD_US * 372;
                fill_ok &= (a[i].fill & 0x1FFFFFFF) >= 0x02000080 && (a[i].fill & 0x1FFFFFFF) < 0x02000080 + SLOTS * 0x1000000;
            }
            expect(a[0].sd_addr != a[SAT_SAMPLES - 1].sd_addr && a[0].cf_addr != a[SAT_SAMPLES - 1].cf_addr,
                "the readings follow both channels");
            expect(cap_ok, "... have the capture address (from edmac_get_pointer)");
            expect(fill_ok, "... and the frame memory being filled");
            expect(busy < 100 && idle_busy == 0, "... and the picture's task at work: %d of 300 in a phase with the picture, %d without a picture",
                busy, idle_busy);
        }
        for (int i = 0; i < SAT_PHASES && !strcmp(sc, "standard"); i++)
        {
            const struct sat_res * r = &sat_res[i];
            const struct sat_def * d = &sat_def[i];
            int cf = sat_card(r, 0), sd = sat_card(r, 1);
            /* the model's speed in the phase, per mille: picture or load, encoder idle, picked by block */
            int pm = (d->noview ? 1000 : d->kind == 2 ? LOAD_PM : d->kind == 1 ? LEAN_PM : TREE_PM);
            int cf_want, sd_want;
            pm = pm * (d->stale ? stale_pm : 1000) / 1000 * (d->pair ? PAIR_PM : 1000) / 1000;
            cf_want = speed_pair[0] * pm / 1000;
            sd_want = speed_pair[1] * pm / 1000;
            expect(r->done == 1 && within(r->ms, SAT_PHASE_MS - SAT_SETTLE_MS, 2), "phase %d: counted %d ms", i + 1, r->ms);
            expect(within(cf, cf_want, 2) && within(sd, sd_want, 2), "phase %d: CF %d (model %d), SD %d (model %d)", i + 1, cf, cf_want, sd, sd_want);
            expect(r->dropped > 0 && r->min_free >= 1, "phase %d: saturated (%d dropped), fewest free %d", i + 1, (int) r->dropped, r->min_free);
            expect(d->stale ? within((int) r->stale, 120, 5) : r->stale == 0, "phase %d: %d frames with the encoder idle", i + 1, (int) r->stale);
            expect(r->picks > 0 && r->clash > 0 && (d->pair ? r->moved > 0 : r->moved == 0),
                "phase %d: %d frames taken while the other card wrote, %d in its block, %d others taken for them", i + 1, (int) r->picks,
                (int) r->clash, (int) r->moved);
            expect(r->pad > 0 && within((int) r->pad, 120, 5), "phase %d: %d frames made longer", i + 1, (int) r->pad);
            expect(d->noview || d->kind == 2 ? r->views == 0 : (r->views > 0 && (d->kind == 1 ? (int) r->lean == r->views : r->lean == 0)),
                "phase %d: %d pictures, %d of them lean", i + 1, r->views, (int) r->lean);
        }
        if (!strcmp(sc, "standard"))
        {
            expect(strstr(logbuf, "the picture every 600 ms against every 300 ms (2 - 1)") != 0
                && strstr(logbuf, "the same again (6 - 5)") != 0
                && strstr(logbuf, "what the picture every 300 ms costs (3 - 1)") != 0
                && strstr(logbuf, "what one more write call per frame costs (3 - 4)") != 0
                && strstr(logbuf, "the same against the second such phase (3 - 7)") != 0
                && strstr(logbuf, "repeat: phase 1 against phase 5 (1 - 5)") != 0
                && strstr(logbuf, "frames written in two calls: CF ") != 0,
                "the six comparisons of version 25 are in the log, and the frames written in two calls");
            expect(strstr(logbuf, "NOT SATURATED") == 0 && strstr(logbuf, "says little") == 0, "no phase is marked NOT SATURATED");
            {
                int at = loglen;
                log_speed("x", -233);
                log_speed(" y", -5);
                log_speed(" z", 1234);
                expect(!strcmp(logbuf + at, "x-2.33 y-0.05 z12.34"), "uhd32.c's log_speed prints a negative figure as one (%s)", logbuf + at);
            }
            expect(strstr(box, "12 bit 60 s: OK, 1439 fr") != 0 && strstr(box, "pair: pic ") != 0 && strstr(box, ", none ") != 0
                && strstr(box, "128 rows ") != 0 && strstr(box, ", old ") != 0,
                "the screen shows the first clip and the six figures");
            expect(strstr(logbuf, "live picture: Magic Lantern asked the recorder") != 0 && sat_ask > 0 && sat_ask == sat_yes
                && sat_res[0].ask > 0 && sat_res[0].views > 0, "the picture's counters are in the log (asked %d, yes %d, drawn %d)",
                (int) sat_ask, (int) sat_yes, sat_views);
            expect(strstr(logbuf, "columns of version 24") != 0 && strstr(logbuf, "<memory being filled>[v]") != 0,
                "the readings' head names the new column");
        }
        if (!strcmp(sc, "dark"))
        {
            expect(strstr(logbuf, "NOT SATURATED") == 0, "a scene that makes less than the cards take: still no phase NOT SATURATED");
            expect(lt->pad_n > 1000 && sat_res[0].dropped > 0 && sat_res[6].dropped > 0, "... because %d frames were made longer", (int) lt->pad_n);
        }
        if (!strcmp(sc, "cfstall"))
        {
            expect(lt->pad_n == 0, "frames larger than %d KiB are left as made (%d made longer)", SAT_PAD_KIB, (int) lt->pad_n);
        }
        if (fast)
        {
            expect(strstr(logbuf, "NOT SATURATED") != 0, "a pair that takes more than the %d KiB frames give is marked NOT SATURATED", SAT_PAD_KIB);
            expect(strstr(box, "pair: pic ") != 0, "... and the screen shows the figures all the same");
        }
    }
    if (!strcmp(sc, "early"))
    {
        expect(sat_done == 5 && sat_res[5].done == 2 && !sat_res[6].done, "5 phases whole, phase 6 cut short, phase 7 not reached");
        expect(strstr(logbuf, "not both phases counted to their end") != 0, "... the comparisons with phase 7 say so");
        expect(strstr(logbuf, "the picture every 600 ms against every 300 ms (2 - 1): ") != 0
            && strstr(logbuf, " MiB/s: ") != 0, "... and those of the phases that are there are made");
        expect(strstr(box, "5 of 7 phases") != 0, "the screen says how many phases there are");
        expect(strstr(logbuf, "dma 7: not taken") != 0, "the burst of the phase not reached is said to be missing");
    }
    printf("%s\n", fails ? "SCENARIO FAILED" : "scenario ok");
    return fails ? 1 : 0;
}
