/* PC test of the test module's picture logic (version 25.2): the REAL code of uhd32.c - preview_apply, the menu's
 * update function of "UHD32 preview fix" and pic_task (the step after power-on) - cut out by tools/pc_test_mod25.py and
 * run against a model of the camera: a clock that msleep moves on, the ML menu open or closed, a run in progress,
 * LiveView set up anew. On the camera (2026-12-06): version 25 put the fix back on with every drawing of the Debug menu;
 * version 25.1 set LiveView up anew 5 times. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include <stdarg.h>
#include "mod_defs.inc"                  /* PREVIEW_OFF ... and, for a version that has it, preview_applied; 27.6: the
                                            start screen's default, R_SIZE, the capture trial's variables */
#ifndef PIC_HOLD_DEFAULT
#define PIC_HOLD_DEFAULT 0
#endif
#define CONFIG_INT(name, var, def) int var = def
#include "mod_final_decl.inc"            /* version 28 (E119): the final test run's settings and state, R_GP ... GP_FRAMES */

#define MENU_UPDATE_FUNC(f) void f(void * priv, void * info)
#define R_OK            0
#define R_STATE         1
static const char * const refuse_text[] = { "ready", "not in LiveView / menu open" };
#define VERSION         "test"
struct tm { int tm_hour, tm_min, tm_sec, tm_year, tm_mon, tm_mday; };

/* ---- the model of the camera */
static int now_ms = 0;
static int menu_from = -1, menu_to = -1;            /* the ML menu is open in [from, to) */
static int run_from = -1, run_to = -1;              /* a run of the test is in progress in [from, to) */
static int refreshes = 0, boxes = 0, logs = 0, redraws = 0;
static char last_log[512];
volatile int ml_shutdown_requested = 0;
static int pic_on = 1, preview_fix = 1, locked = 0, rearm_running = 0;
static volatile int running = 0, pic_busy = 0, pic_state = 0;
static int crop_rec_uhd32_preview = 1, rd_mean = 0;
static volatile int idle_globaldraw_disable = 0;   /* version 26.1: Magic Lantern draws nothing while it is set */
static int striped_ms = 0;              /* ms in which Magic Lantern drew its picture from the displaced frame */
/* version 27: stand-ins for the code of version 27 */
static int rec_btn = 1, btn_where_pc = 1, rd_crop = 2, pic_hold_on = PIC_HOLD_DEFAULT, zoom_lock = 1, lv = 1, crop_state_pc = 2;
/* version 27.6 (E118): the zoom (a LiveView trip shows Canon's x1 picture on the screen), the movie mode, the calibration,
   the raw frame's description - here, before the real code that uses them */
static int lv_dispsize = 5;
static int is_movie_mode(void) { return 1; }
static volatile int cal_running = 0;                     /* version 27.1 */
static struct { int width, height, white_level, black_level; } raw_info = { 4000, 2220, 16200, 2047 };
static int sim_raw_missing = 0;         /* version 27.2 (E108): right after power-on the preset's raw frame is not there */
static int trip_end_ms = -1;            /* the end of the last zoom trip (LiveView back at x5) */
static int sim_end_ms = -1;             /* version 27.6: pic_task runs until the camera is switched off: then */
static const char * btn_why_pc = "";
static int rec_btn_on(void) { return rec_btn; }
static int btn_where(const char ** why) { *why = btn_why_pc; return btn_where_pc; }
static int get_ms_clock(void) { return now_ms; }
static int crop_rec_uhd32_state(void) { return crop_state_pc; }
#define cli() 0
#define sei(x) ((void) (x))
#ifndef COUNT
#define COUNT(x) ((int) (sizeof(x) / sizeof((x)[0])))
#endif

static void world(void);
static void msleep(int ms)
{
    for (int i = 0; i < ms; i += 10)
    {
        now_ms += 10;
        world();
    }
}
static int menu_open(void) { return menu_from >= 0 && now_ms >= menu_from && now_ms < menu_to; }
/* version 27.6: the screen (Magic Lantern's bitmap layer) - one value for "the black page or not" */
#define COLOR_WHITE     1
#define COLOR_BLACK     2
#define FONT_LARGE      0x100
#define FONT_MED        0x200
#define FONT(f, fg, bg) ((f) | ((fg) << 16) | ((bg) << 24))
int ml_started = 1;
static int bmp_px = 0, bmp_fills = 0, bmp_texts = 0, clears = 0, drawn_over_menu = 0;
static void bmp_fill(int color, int x, int y, int w, int h)
{
    (void) x; (void) y; (void) w; (void) h;
    bmp_fills++;
    drawn_over_menu += menu_open();
    bmp_px = color;
}
static int bmp_printf(int font, int x, int y, const char * fmt, ...)
{
    (void) font; (void) x; (void) y; (void) fmt;
    bmp_texts++;
    drawn_over_menu += menu_open();
    return 0;
}
static void clrscr(void) { clears++; bmp_px = 0; }
static int bmp_getpixel(int x, int y) { (void) x; (void) y; return bmp_px; }
/* version 27.6: the capture trial (cap_probe of uhd32.c: about 2.5 s with three passes) */
static int cap_probes = 0, sim_cap_exact = 1;
static void cap_probe(int quiet)
{
    (void) quiet;
    cap_probes++;
    msleep(2500);
    cap_ok = sim_cap_exact;
}
static int raw_back(const char * when);
static int gui_menu_shown(void);       /* version 27.6: the start screen asks for it (defined below) */
/* version 27.5 (E114): 1 = Canon's LiveView buffers in turn, as on the camera 2026-12-07 (the journal's lines: 117440512,
   118157312, 118874112, 190081024); 2 = no source */
static int sim_filt = 0;
static uint32_t sim_filt_dst = 0xa24398;
static void display_filter_get_buffers(uint32_t ** s, uint32_t ** d)
{
    static const uint32_t turn[4] = { 0x7000000, 0x70af000, 0x715e000, 0xb546800 };
    static int k = 0;
    if (sim_filt)
    {
        *s = sim_filt == 1 ? (uint32_t *) (size_t) turn[k++ & 3] : 0;
        *d = (uint32_t *) (size_t) sim_filt_dst;
        return;
    }
    *s = now_ms >= 4000 ? (uint32_t *) 0x715e000 : 0;
    *d = (uint32_t *) 0xa24398;
}
/* version 27.4 (E114): as uhd32.c ready_now - not ready with LiveView off */
static int ready_now(void) { return (menu_open() || running || !lv) ? R_STATE : R_OK; }
static int raw_there(void) { return !sim_raw_missing; }
/* "LiveView set up anew": zoom x1 and back (Canon's x1 picture on the screen for 0.7 s), and LiveView's start sets the hold
   back. Version 27.6 (E114, camera 2026-12-07): afterwards Magic Lantern describes Canon's x1 frame (2080x1318) - the way
   back to the preset's raw frame is still to be made (27.1: the first REC made it, 4.7 s) */
static int lv_refresh(void)
{
    if (menu_open()) return 0;
    refreshes++;
    idle_globaldraw_disable = 0;
    lv_dispsize = 1;
    msleep(700);
    lv_dispsize = 5;
    trip_end_ms = now_ms;
    msleep(800);
    sim_raw_missing = 1;
    raw_info.width = 2080;
    raw_info.height = 1318;
    return 1;
}
static int wait_ready(int limit_ms, int may_stop)
{
    (void) may_stop;
    for (int t = 0; t < limit_ms; t += 20)
    {
        msleep(20);
        if (t >= 1700 && ready_now() == R_OK)
        {
            rd_mean = 55616;
            return R_OK;
        }
    }
    return ready_now();
}
static int frames_coming(int limit_ms) { return wait_ready(limit_ms, 0) == R_OK; }
static void LoadCalendarFromRTC(struct tm * t) { t->tm_hour = 17; t->tm_min = now_ms / 60000; t->tm_sec = now_ms / 1000 % 60; }
static void out_flush(void) {}
static char last_box[512];
static int box_max = 0;                 /* version 27.1: the longest message (98 characters at most on the screen) */
static void NotifyBox(int ms, const char * fmt, ...)
{
    va_list ap;
    (void) ms;
    va_start(ap, fmt);
    vsnprintf(last_box, sizeof(last_box), fmt, ap);
    va_end(ap);
    if ((int) strlen(last_box) > box_max) box_max = (int) strlen(last_box);
    boxes++;
}
static char all_log[65536];             /* version 27.1: every line since the last clear */
#define LOG(...) do { snprintf(last_log, sizeof(last_log), __VA_ARGS__); logs++; \
    if (strlen(all_log) + strlen(last_log) < sizeof(all_log)) strcat(all_log, last_log); } while (0)
#include "mod_ev.inc"                    /* version 27: the journal, cut out of uhd32.c (A3) */
#ifndef HAVE_EV
static int ev_n = 0;
static void ev_add(int type, int a, int b) { (void) type; (void) a; (void) b; ev_n++; }
#endif

/* ---- the real code */
#include "mod_code.inc"                  /* preview_apply, preview_update, pic_task */
#ifndef HAVE_COVER
static volatile int cover_on = 0;       /* versions before 27.6: no start screen */
#endif
static int cover_prev = 0, release_ms = -1, jump_seen_ms = 0, sim_x1_at = -1;

/* ---- the end conditions of a clip's watch (run_clip), cut out of uhd32.c (mod_watch.inc); camera, 2026-12-06 17:44,
   version 25.2: the old rule "a frame over 3/4 of the frame memory ends the clip" ended every clip after 24 frames with
   the frame memories of 7,499,776 bytes */
#define LOSSLESS_TEST_PROVIDER
#include "lossless_test.h"
static struct lossless_test the_lt;
struct lossless_test * lossless_test5_get(void) { return &the_lt; }
static int v25_on = 0;
static volatile int btn_mode = 0, btn_stop = 0;  /* version 26: the REC button's clip */
static int efic_temp = 160;                     /* version 26: the camera temperature, raw (160: 31 C) */
static int ended(void) { return 0; }
#include "mod_watch_defs.inc"            /* E_..., GATE_TEST, FAST_LIMIT_MS */
struct st_pc { int state, buffer_full, frames, frame_size; };
struct tm_pc { int overrun, last_bytes; };
struct clip_pc { int sat, table, target; };
static int watch_end(int v25, int frames, int last_bytes, int frame_size, int too_big)
{
    struct st_pc st = { 2, 0, 0, 0 };
    struct tm_pc tm = { 0, 0 };
    struct clip_pc cc = { 0, 1, 1798 }, * c = &cc;
    int e, switched = 1, now = 2000, fast_since = 0, el = 2000, limit_ms = 200000, idle = 0, stall_ms = 150;
    uint32_t gate = GATE_TEST;
    st.frames = frames;
    st.frame_size = frame_size;
    tm.last_bytes = last_bytes;
    v25_on = v25;
    the_lt.too_big_n = (uint32_t) too_big;
#include "mod_watch.inc"
    return e;
}

/* ---- version 25.4: after a clip that was not ok, does the run of version 25 go on to the next one? (uhd32_task; camera,
   2026-12-06 18:03, version 25.3: the clip B1 ended at 63.9 s on the SD card's file change, the camera was as it should
   be, and the run ended there - the clips B2 and B3 were not recorded) */
struct clip
{
    int ok, ran, lv_back, picture_lost, card_error[2], wb;
    int sig_base, sig_after;                        /* version 27 (A1) */
    uint32_t gate_after, div_after, en_after;
};
#include "mod_run_end.inc"                /* sound(), sound25() where there, run_ends() */
static int after_clip(int v25, int card_cf, int card_sd, int lv_back, uint32_t gate)
{
    struct clip cc = { 0, 1, 0, 0, { 0, 0 }, 1, 0, 0, 0 };
    cc.lv_back = lv_back;
    cc.card_error[0] = card_cf;
    cc.card_error[1] = card_sd;
    cc.gate_after = gate;
    v25_on = v25;
    return run_ends(&cc);
}

/* ---- version 26: what the REC button does (uhd32_rec_key, cut out where the version has it) */
static int btn_presses = 0, stop_request = 0, btn_ready_pc = 1, tasks_made = 0;
static int btn_t0 = 0, btn_t1 = 0, btn_rec_ms = -1;     /* version 27 */
static char task_last[32];
static int btn_ready(void) { return btn_ready_pc; }
static void uhd32_task(void * arg) { (void) arg; }
static void task_create(const char * name, int prio, int stack, void (*f)(void *), void * arg)
{
    (void) prio; (void) stack; (void) f; (void) arg;
    snprintf(task_last, sizeof(task_last), "%s", name);
    tasks_made++;
}
#include "mod_btn.inc"
/* ---- version 27 (A1): the picture-lost rule, cut out of run_clip */
static int cap_dead_pc = 0;
static int cap_trace_dead(void) { return cap_dead_pc; }
#include "mod_lost.inc"
/* ---- version 27 (C3): the key callback */
#define MODULE_KEY_PRESS_ZOOMIN 21
static int gui_menu_shown(void) { return menu_open(); }
#include "mod_keys.inc"
/* ---- version 27.4 (E114): the REAL btn_where (where the REC key goes), cut out under another name: the tests above
   keep their stand-in */
#include "mod_where.inc"
/* ---- version 27.5 (E114): the journal task's look at the display filter's buffers (the lines of ev_task between
   display_filter_get_buffers and the RAM words), as a function of its own */
#include "mod_evfilt.inc"

/* ---- version 26: test B2's records and the verdict's line (camera, 2026-12-06 18:25: the TEST B2 line showed zeros,
   because the next clip set the records anew) */
struct mlv_lite_status { int free_slots, queued_frames; };
static int sat_ok(void) { return 1; }
#include "mod_b2.inc"

/* ---- version 27.1 (E106): the calibration clip (expo_text, cal_verdict, cal_task, cal_select, cut out of uhd32.c where the
   version has them), against a model of the lens (Canon takes shutter codes in 1/3 steps, at 24p not slower than 1/30 = 96;
   the aperture not wider than the lens) and of the scene (a gradient: the middle band half, the bottom a tenth of the top;
   the raw values stop at 3600). A clip started for it is modelled in world(): "recording" sim_start_ms after the start,
   ended 1.5 s after the stop, or by itself after sim_fail_ms without recording. */
#include <math.h>
static int sim_clip = 0, sim_start_ms = 7000, sim_fail_ms = -1, sim_recorded = 0, sim_stop_at = 0, sim_clips = 0, sim_stuck = 0;
struct lens_pc { int raw_shutter, raw_aperture, raw_aperture_min, raw_iso, iso; };
static struct lens_pc lens_info = { 112, 32, 24, 72, 100 };
static int lens_stuck = 0, shutter_sets = 0, aperture_sets = 0, raw_req = 0, raw_ok_pc = 1, scene_top = 400;
int kill_canon_gui_mode = 1;
static int lv_disp_mode = 0;
static int liveview_display_idle(void) { return 1; }
static void gui_stop_menu(void) {}
static const char * lens_format_shutter(int s) { static char b[16]; snprintf(b, sizeof(b), "S%d", s); return b; }
static const char * lens_format_aperture(int a) { static char b[16]; snprintf(b, sizeof(b), "A%d", a); return b; }
static int lens_set_rawshutter(int s)
{
    int r = s % 8;
    shutter_sets++;
    if (lens_stuck || s < 96 || s > 152 || (r != 0 && r != 3 && r != 4 && r != 5))
    {
        return 0;
    }
    lens_info.raw_shutter = s;
    return 1;
}
static int lens_set_rawaperture(int a)
{
    aperture_sets++;
    if (lens_stuck || !lens_info.raw_aperture_min || a < lens_info.raw_aperture_min)
    {
        return 0;
    }
    lens_info.raw_aperture = a;
    return 1;
}
static void raw_lv_request(void) { raw_req++; }
static void raw_lv_release(void) { raw_req--; }
static int raw_update_params(void) { return 1; }
int get_current_shutter_reciprocal_x1000() { return 30000; }
/* version 27.3 (E110): the calibration measures the frame BEFORE the clip: 14 bit at full gain, white 16200, black 2047
   (14153 above black; a recorded clip has 3514, E105). scene_top is given in the units of a clip (as in 27.1's cases), the
   model returns the frame before the clip (x 14153 / 3514), its band means stop at 14330 (camera 2026-12-07 20:25). */
#define SIM_IDLE (14153.0 / 3514.0)
static const int (*sim_table)[4] = 0;   /* camera rows: shutter code, top, middle, bottom (the measured bands) */
static int sim_rows = 0;
static int scene_band(int part)
{
    double ev, v;
    if (sim_table)
    {
        for (int i = 0; i < sim_rows; i++)
        {
            if (sim_table[i][0] == lens_info.raw_shutter)
            {
                return sim_table[i][1 + part];
            }
        }
        return 0;
    }
    ev = (112 - lens_info.raw_shutter + (lens_info.raw_aperture_min ? 32 - lens_info.raw_aperture : 0)
          + (lens_info.raw_iso > 0 ? lens_info.raw_iso - 72 : 0)) / 8.0;     /* version 28.6: and the ISO */
    v = scene_top * SIM_IDLE * pow(2.0, ev) * (part == 0 ? 1.0 : part == 1 ? 0.5 : 0.1);
    return v > 14330 ? 14330 : (int) v;
}
static int raw_band(int part)
{
    if (!raw_ok_pc || sim_raw_missing)
    {
        return -1;                      /* raw_band reads only the preset's 4000x2220 frame */
    }
    return scene_band(part);
}
/* version 27.2 (E108, camera 2026-12-07 19:52): the raw frame right after power-on is Canon's 2080x1318 until the REC
   button's way back (raw_back: zoom x1 and back); on that trip the calibration measures Canon's own x1 frame */
static volatile int x1_spot_want = 0, x1_spot = -1;
static int raw_backs = 0, sim_back_fails = 0, settings_logs = 0;
static int sim_back_fail_from = -1;     /* version 27.6: from this time on every way back fails */
static int last_back_ms = -1;           /* version 27.6: when the last way back began */
static int raw_back(const char * when)
{
    (void) when;
    raw_backs++;
    last_back_ms = now_ms;
    if (x1_spot_want)
    {
        x1_spot = scene_band(1);        /* Canon's own x1, same settings */
    }
    /* version 27.6: the trip itself, as uhd32.c's raw_x1_trip (refreshes++, zoom x1 and back: 27.1 took 1.3 s on the
       camera), LiveView's start setting the hold back; then the raw frame described anew and the recorder's memory
       (27.1: 2.4 s more) */
    refreshes++;
    idle_globaldraw_disable = 0;
    lv_dispsize = 1;
    msleep(700);
    lv_dispsize = 5;
    trip_end_ms = now_ms;
    msleep(3000);
    if (!sim_back_fails && !(sim_back_fail_from >= 0 && now_ms >= sim_back_fail_from))
    {
        sim_raw_missing = 0;
        raw_info.width = 4000;
        raw_info.height = 2220;
    }
    return !sim_raw_missing;
}
static int raw_spot(void) { return (!raw_ok_pc || sim_raw_missing) ? -1 : scene_band(1); }
static void log_settings(void) { settings_logs++; LOG("settings: (stand-in)\n"); }
#define MENU_SELECT_FUNC(f) void f(void * priv, int delta)
/* version 28.6: the calibration sets the ISO too (before its code, not only with the final run) */
static int iso_sets = 0;
static int lens_set_rawiso(int iso) { lens_info.raw_iso = iso; iso_sets++; return 1; }
#include "mod_cal.inc"                   /* empty for a version without the calibration clip */

/* version 28 (E119): the final test run, cut out of uhd32.c (final_clip, final_stop, final_res, final_task, final_select,
   status_update); its clips are the model's clips of the REC key (world) */
#ifdef HAVE_FINAL
static int boxes_hidden = 0, menu_values = 0;
static void NotifyBoxHide(void) { boxes_hidden++; }
static struct { int refuse; } clips[1];
static volatile int st_where = 1;
static const char * volatile st_why = "";
#define MENU_SET_VALUE(...) (menu_values++)
#define MENU_SET_WARNING(...) (menu_values++)
#define MENU_WARN_INFO 1
#define MENU_WARN_ADVICE 2
#endif
static int sim_nth = 0, sim_last_t0 = -1, sim_fail_nth = -1, sim_fail_code = 0, sim_this_fails = 0, sim_press_rec = 0;
static int sim_press_between = 0, sim_lock_after = -1, sim_rec_this = 0;
#ifdef HAVE_V281
/* ---- version 28.1 (E123): what T0, T5 and T6 need of the camera, as stand-ins; the files and the clock registers ---- */
#define US_MASK         0xFFFFF
#define PREV_SIZE_REG   0xC0F38024
#define SETTLE_MS       180
#define CARD_A          0
#define CARD_B          1
#ifndef O_RDONLY
#define O_RDONLY        0
#endif
#ifndef O_SYNC
#define O_SYNC          010000
#endif
#define SIM_CHUNK       (7u << 20)
#define SIM_MAGIC       0x55483332u
#define SIM_TOKEN       0x10000000u     /* the address of the free frame memory, as the recorder's map gives it */
static uint32_t usd(uint32_t later, uint32_t earlier) { return (later - earlier) & US_MASK; }

/* the clock block: T6's eight registers; any other address counts as a fault */
static const uint32_t reg_addr[8] = { 0xC04000A8, 0xC0400070, 0xC0400054, 0xC0400400, 0xC0400408, 0xC04000A4, 0xC04000E4, 0xC04000E0 };
static const uint32_t reg_camera[8] = { 3, 2, 1, 4, 3, 0x707, 0x060E0C17, 0x060E0C17 };
static uint32_t reg_val[8], reg_junk;
static int reg_faults = 0;
static uint32_t * reg_ptr(uint32_t a)
{
    for (int i = 0; i < 8; i++)
    {
        if (reg_addr[i] == a) return &reg_val[i];
    }
    reg_faults++;
    return &reg_junk;
}
#define MEM(a) (*reg_ptr(a))

/* T6's time: the microsecond counter moves with the busy loop; frames and the recorder's test compressions come with it */
static uint32_t fake_us = 0, fake_ms_frac = 0;
static int sim_vs_period = 55616, sim_enc_us = 42414;
static uint32_t sim_vs_next = 0, sim_enc_at = 0;
static int sim_enc_armed = 0;
static int sim_slow_reg = -1, sim_slow_pm = 0;     /* the register whose test value slows the encoder by pm per mille */
static int sim_dead_reg = -1;                      /* the register whose test value stops the test compressions */
static int sim_stuck_reg = -1, stuck_now = 0;      /* the register after which they never come again */
static int sim_comp_none = 0, sim_t6_ready = 1, probe_arms = 0;
static int reg_changed(int i) { return reg_val[i] != reg_camera[i]; }
/* version 28.4: the divider 0xC0400400 (register 3 here): value + 1, 5 on the camera; 0 = never set: as on the camera */
static uint32_t sim_div(void) { return reg_val[3] ? reg_val[3] + 1 : 5; }
static void t6_world(uint32_t step)
{
    fake_us += step;
    fake_ms_frac += step;
    while (fake_ms_frac >= 1000)
    {
        fake_ms_frac -= 1000;
        now_ms++;
    }
    if (vs_meas && fake_us >= sim_vs_next)
    {
        uint32_t t = fake_us & US_MASK;
        if (!vs_n) vs_t0 = t;
        vs_t1 = t;
        vs_n++;
        sim_vs_next = fake_us + (uint32_t) sim_vs_period * sim_div() / 5;     /* version 28.4: E127, x1.200 at 5 */
    }
    else if (!vs_meas)
    {
        sim_vs_next = fake_us;
    }
    if (sim_enc_armed && fake_us >= sim_enc_at)
    {
        int dead = sim_comp_none || stuck_now || (sim_dead_reg >= 0 && reg_changed(sim_dead_reg));
        int e = sim_enc_us;
        if (sim_slow_reg >= 0 && reg_changed(sim_slow_reg)) e += e * sim_slow_pm / 1000;
        if (sim_stuck_reg >= 0 && reg_changed(sim_stuck_reg)) stuck_now = 1;
        sim_enc_armed = 0;
        if (!dead && !stuck_now)
        {
            the_lt.f[0].t_start = (fake_us - (uint32_t) e) & US_MASK;
            the_lt.f[0].t_cbr = fake_us & US_MASK;
            the_lt.count = 1;
        }
    }
}
static void clk_spin(int n) { (void) n; t6_world(2); }
static uint32_t clk_us(void) { return fake_us & US_MASK; }
static void enc_probe_arm(int frames) { the_lt.probe = 0; the_lt.count = 0; the_lt.probe = frames; sim_enc_armed = 1;
    sim_enc_at = fake_us + 1500000; probe_arms++; }
static void enc_probe_stop(void) { the_lt.probe = 0; sim_enc_armed = 0; }
static int t6_ready(void) { return sim_t6_ready; }

/* ---- version 28.4 (H84): the raw capture's channel. Frames of sim_vs_period x div / 5; lines of sim_line_ns (x div / 5 when
   sim_line_clock: the divider is the sensor's clock); the channel stands sim_line_stand us at lines 596 and 1624 (E25); every
   sim_line_gap_every-th reading comes sim_line_gap us late; sim_line_buf2: every other frame in another buffer */
#define HAVE_V284 1
static int sim_line_ns = 23100, sim_line_clock = 1, sim_line_stand = 0, sim_line_gap = 0, sim_line_gap_every = 0;
static int sim_line_dead = 0, sim_lclk = 1, sim_line_buf2 = 0, line_reads = 0;
static uint32_t t6l_ptr(void)
{
    uint32_t div = sim_div(), per = (uint32_t) sim_vs_period * div / 5;
    uint32_t lns = sim_line_clock ? (uint32_t) sim_line_ns * div / 5 : (uint32_t) sim_line_ns;
    uint32_t fr, t, line, st = (uint32_t) sim_line_stand * 1000, l1 = 596 * lns, l2 = 1624 * lns;
    if (sim_line_dead)
    {
        return 0x10000000;
    }
    fr = fake_us / per;
    t = (fake_us % per) * 1000;         /* ns into the frame */
    if (t >= l1 + st)
    {
        t = t < l2 + st ? t - st : t < l2 + 2 * st ? l2 : t - 2 * st;
    }
    else if (t >= l1)
    {
        t = l1;
    }
    line = t / lns;
    if (line > 2220)
    {
        line = 2220;
    }
    return 0x10000000 + (sim_line_buf2 && (fr & 1) ? 0x01000000 : 0) + line * 7000;
}
static int t6l_lclk(void) { return sim_lclk; }
/* version 28.5: the timer's readings - one every T6L_TICK_US of the world, every sim_line_gap_every-th sim_line_gap late */
#define HAVE_V285 1
static void t6l_collect(void)
{
    for (int n = 0; n < 20000 && !t6s.done; n++)
    {
        line_reads++;
        t6_world(sim_line_gap_every && line_reads % sim_line_gap_every == 0 ? (uint32_t) sim_line_gap : T6L_TICK_US);
        if (sim_lclk)
        {
            t6l_sample(t6l_ptr(), clk_us());
        }
    }
    t6s.done = 1;
}
static void sim_line_reset(void)
{
    sim_line_ns = 23100; sim_line_clock = 1; sim_line_stand = sim_line_gap = sim_line_gap_every = 0;
    sim_line_dead = sim_line_buf2 = 0; sim_lclk = 1; line_reads = 0;
}

/* T5's camera parts */
struct t5r { int bad, n, luma, dev; };
static int sim_t5_ready = 1, sim_t5_fast = 0, sim_t5_bad2 = 0, sim_t5_bad2f = 0, sim_t5_apply = 1;
static int t5_fast = 0, t5_fast_ons = 0, t5_restores = 0, t5_lv_backs = 0, t5_scans = 0;
static int t5_ready(void) { return sim_t5_ready; }
static uint32_t shamem_read(uint32_t a)
{
    if (a == PREV_SIZE_REG && sim_t5_apply)
    {
        return crop_rec_uhd32_preview == 2 ? 0x08AB03E7 : crop_rec_uhd32_preview == 1 ? 0x056303E7 : 0x05250207;
    }
    return 0x05250207;
}
static void t5_scan(const char * when, struct t5r * r)
{
    t5_scans++;
    r->n = 50;
    r->bad = crop_rec_uhd32_preview == 1 ? 50 : t5_fast ? sim_t5_bad2f : sim_t5_bad2;
    r->luma = 100;
    r->dev = 20;
    LOG("%s: (stand-in) %d of %d\n", when, r->bad, r->n);
}
static int t5_fast_on(void) { t5_fast_ons++; if (sim_t5_fast == R_OK) t5_fast = 1; return sim_t5_fast; }
static int restore_all(void) { int did = t5_fast; t5_fast = 0; t5_restores++; return did; }
static int t5_lv_back(int m0) { crop_rec_uhd32_preview = m0; t5_lv_backs++; return 1; }
static void log_preview(const char * when) { (void) when; }

/* T0's files: per card the file system's behaviour: 0 exFAT (files over 4 GB), 1 FAT32 (a write stops at 4 GB - 1),
   2 the position wraps at 4 GB (the file's start written over), 3 a seek past 4 GB fails */
typedef struct simf { int used, open, card, chunks, hdr0_bad; int64_t pos, size; } simf_t;
static simf_t sim_files[2];
static int sim_fs[2] = { 0, 0 }, sim_free_mb[2] = { 60000, 100000 }, sim_no_slot = 0;
static int files_made = 0, files_removed = 0, files_open = 0;
static uint8_t * sim_slot_mem = 0;
static struct mlv_lite_map rec_map;
static simf_t * simf_of(const char * path) { return &sim_files[path[0] == 'B']; }
static void * sim_uncached(uintptr_t a) { return a == SIM_TOKEN ? (void *) sim_slot_mem : 0; }
#define UNCACHEABLE(x) sim_uncached((uintptr_t) (x))
static int mlv_lite_test_map(struct mlv_lite_map * m)
{
    if (!sim_slot_mem) sim_slot_mem = (uint8_t *) malloc(7499776);
    m->n_slots = 3;
    m->slot_at[0] = 0x20000000u;
    m->slot_bytes[0] = 7499776;
    m->slot_status[0] = 0;              /* the first: the recorder's test frames - not to be taken */
    m->slot_at[1] = SIM_TOKEN;
    m->slot_bytes[1] = 7499776;
    m->slot_status[1] = sim_no_slot ? 4 : 0;
    m->slot_at[2] = 0x30000000u;
    m->slot_bytes[2] = 4000000;         /* too small */
    m->slot_status[2] = 0;
    return 1;
}
static int card_free_mb(int card) { return sim_free_mb[card]; }
static FILE * FIO_CreateFile(const char * path)
{
    simf_t * f = simf_of(path);
    memset(f, 0, sizeof(*f));
    f->used = f->open = 1;
    f->card = path[0] == 'B';
    files_made++;
    files_open++;
    return (FILE *) f;
}
static int FIO_WriteFile(FILE * fp, const void * buf, size_t n)
{
    simf_t * f = (simf_t *) fp;
    (void) buf;
    if (sim_fs[f->card] == 1 && f->pos + (int64_t) n > 0xFFFFFFFFLL)
    {
        int got = (int) (0xFFFFFFFFLL - f->pos);
        f->pos = f->size = 0xFFFFFFFFLL;
        return got;
    }
    if (sim_fs[f->card] == 2 && f->pos + (int64_t) n > 0x100000000LL)
    {
        f->hdr0_bad = 1;
    }
    f->pos += (int64_t) n;
    if (f->pos > f->size) f->size = f->pos;
    f->chunks++;
    return (int) n;
}
static int FIO_CloseFile(FILE * fp) { simf_t * f = (simf_t *) fp; if (f->open) { f->open = 0; files_open--; } return 0; }
static FILE * FIO_OpenFile(const char * path, int mode)
{
    simf_t * f = simf_of(path);
    (void) mode;
    if (!f->used) return 0;
    f->open = 1;
    f->pos = 0;
    files_open++;
    return (FILE *) f;
}
static int64_t FIO_SeekSkipFile(FILE * fp, int64_t at, int whence)
{
    simf_t * f = (simf_t *) fp;
    (void) whence;
    if ((sim_fs[f->card] == 3 && at >= 0x100000000LL) || at > f->size) return -1;
    f->pos = at;
    return at;
}
static int FIO_ReadFile(FILE * fp, void * buf, size_t n)
{
    simf_t * f = (simf_t *) fp;
    uint32_t * w = (uint32_t *) buf;
    int64_t k = f->pos / SIM_CHUNK;
    if (f->pos + (int64_t) n > f->size) return 0;
    memset(buf, 0x5A, n);
    if (f->pos % SIM_CHUNK == 0 && k < f->chunks && !(k == 0 && f->hdr0_bad) && !(sim_fs[f->card] == 2 && f->pos >= 0x100000000LL))
    {
        w[0] = SIM_MAGIC;
        w[1] = (uint32_t) k;
        w[2] = ~(uint32_t) k;
    }
    f->pos += (int64_t) n;
    return (int) n;
}
static int sim_rm_fail = 0, sim_latch = 0, unlatches = 0;     /* version 28.2: a removal that fails; the SD latch */
static int FIO_RemoveFile(const char * path) { simf_t * f = simf_of(path); if (f->open) return -1; if (sim_rm_fail) { sim_rm_fail--; return -1; } f->used = 0; files_removed++; return 0; }
static int sd_unlatch(void) { int l = sim_latch; unlatches++; sim_latch = 0; return l; }

static int sim_t0 = 0, sim_t5 = 0, sim_t6 = 0, sim_task_stuck = 0;
static void v281_reset(void)
{
    for (int i = 0; i < 8; i++) reg_val[i] = reg_camera[i];
    reg_faults = 0;
    sim_line_reset();                   /* version 28.4 */
    sim_slow_reg = sim_dead_reg = sim_stuck_reg = -1;
    sim_slow_pm = 0;
    stuck_now = sim_comp_none = 0;
    sim_t6_ready = sim_t5_ready = sim_t5_apply = 1;
    sim_t5_fast = R_OK;
    sim_t5_bad2 = sim_t5_bad2f = 0;
    t5_fast = t5_fast_ons = t5_restores = t5_lv_backs = t5_scans = 0;
    sim_fs[0] = sim_fs[1] = 0;
    sim_free_mb[0] = 60000;
    sim_free_mb[1] = 100000;
    sim_no_slot = 0;
    files_made = files_removed = files_open = 0;
    memset(sim_files, 0, sizeof(sim_files));
    probe_arms = 0;
    the_lt.count = 0;
}
#endif
#ifdef HAVE_V281
/* ---- version 28.1, T7: Canon's focus numbers, the lens and the user at the focus ring, as stand-ins ---- */
static int sim_t7 = 0, sim_t7_ready = 1, sim_t7_data = 1, sim_t7_rec_data = 1, sim_t7_follow = 1, sim_t7_turn = 1;
static int sim_t7_afon = 1, sim_t7_af_works = 1;
static int lv_af_mode = 1;              /* Canon's LiveView AF method: 0 quick, 1 live */
static int t7_focus = 0;                /* the lens: 0 sharp ... 100 blurred */
static int t7_mf_now = 1, t7_a_at = -1, t7_b_at = -1, t7_af_at = -1, t7_af_until = -1;
static int t7_quick(void) { return lv_af_mode == 0; }
static int t7_af_busy(void) { return t7_af_until >= 0 && now_ms < t7_af_until; }
static int t7_mf(void) { return t7_mf_now; }
static int t7_dist(void) { return 50 + t7_focus * 3; }
static int t7_ready(void) { return sim_t7_ready; }
static int t7_canon(uint32_t * n) { *n = fd_n; return (int) ((fd_v[2] + fd_v[3]) & 0x7FFFFFFF); }
static int t7_sharp(int * level) { *level = 2000; return 500 + 20000 / (1 + t7_focus / 5); }
static void t7_reset(void)
{
    sim_t7_ready = sim_t7_data = sim_t7_rec_data = sim_t7_follow = sim_t7_turn = sim_t7_afon = sim_t7_af_works = 1;
    lv_af_mode = 1;
    t7_focus = 0;
    t7_mf_now = 1;
    t7_a_at = t7_b_at = t7_af_at = t7_af_until = -1;
    fd_n = 0;
    fd_v[2] = fd_v[3] = 0;
    fd_clip_n = fd_clip_ms = 0;
}
/* every 10 ms: Canon's numbers come 25 times a second (in a clip only with sim_t7_rec_data); the user does what the screen says */
static void t7_world(void)
{
    int in_clip = running && btn_mode && btn_rec_ms >= 0;
    if ((in_clip ? sim_t7_rec_data : sim_t7_data) && now_ms % 40 == 0)
    {
        fd_n++;
        if (in_clip && !btn_stop)
        {
            fd_rec_n++;                 /* version 28.3: as the property handler counts while a clip records */
        }
        fd_v[2] = (uint32_t) (sim_t7_follow ? 1000 + 30000 / (1 + t7_focus / 5) : 5000 + (now_ms / 40) % 7);
        fd_v[3] = 7;
    }
    if (strstr(last_box, "turn the focus ring") && sim_t7_turn)
    {
        int ph;
        if (t7_a_at < 0) t7_a_at = now_ms;
        ph = (now_ms - t7_a_at) % 10000;
        t7_focus = ph < 5000 ? ph / 50 : (10000 - ph) / 50;
    }
    if (strstr(last_box, "leave it BLURRED") && sim_t7_turn)
    {
        t7_focus = 100;
    }
    if (strstr(last_box, "AF-ON ONCE"))
    {
        if (t7_b_at < 0) t7_b_at = now_ms;
        if (now_ms - t7_b_at >= 2000) t7_mf_now = 0;                    /* the lens switch to AF */
        if (sim_t7_afon && t7_af_at < 0 && now_ms - t7_b_at >= 3000)
        {
            t7_af_at = now_ms;                                           /* AF-ON */
            if (sim_t7_af_works) t7_af_until = now_ms + 1200;
        }
        if (t7_af_until >= 0 && now_ms >= t7_af_until) t7_focus = 0;     /* Canon's AF has found focus */
    }
}
#endif
#ifdef HAVE_V281
#define HAVE_V282 1
/* ---- version 28.2: the status task as stand-ins; a menu opened during a run (sim_menu_after, sim_menu_len) ---- */
static int st_starts = 0, sim_menu_after = -1, sim_menu_len = 0;
static void st_start(void) { st_on = 1; st_starts++; }
static void st_stop(void) { st_on = 0; }
/* ---- version 28.3: a clip of a run runs in the run's own task: the stand-in waits while the world records it (10 min at most) */
#define HAVE_V283 1
static int clip_inline = 0;
static void final_clip_task(void)
{
    int t_end = now_ms + 600000;
    clip_inline++;
    while (running && now_ms < t_end)
    {
        msleep(10);
    }
}
#endif
#include "mod_final.inc"                 /* empty for a version without the final test run */

/* what a run does to the fix (uhd32_task of version 25.2: off at its start, left off, pic_state at its end) */
static void world(void)
{
#ifdef HAVE_V281
    t7_world();
#endif
    if (sim_clip && running && btn_mode && btn_t0 != sim_last_t0)
    {
        sim_last_t0 = btn_t0;           /* version 28: a new clip of the REC key; the n-th of a case may be refused */
        sim_nth++;
        sim_this_fails = (sim_nth == sim_fail_nth);
        sim_rec_this = 0;
    }
    if (sim_clip && running && btn_mode)
    {
        if (btn_rec_ms < 0 && sim_start_ms >= 0 && now_ms - btn_t0 >= sim_start_ms && !sim_this_fails)
        {
            btn_rec_ms = now_ms - btn_t0;
        }
#ifdef HAVE_V283
        if (btn_auto_ms > 0 && btn_rec_ms >= 0 && !btn_stop && now_ms - btn_t0 - btn_rec_ms >= btn_auto_ms)
        {
            btn_t1 = now_ms;
            btn_stop = 1;               /* version 28.3: as run_tick does on the camera */
        }
#endif
        if (btn_rec_ms >= 0 && !btn_stop)
        {
            sim_recorded += 10;
            sim_rec_this += 10;
        }
        if (btn_stop && !sim_stop_at)
        {
            sim_stop_at = now_ms;
        }
        if (((btn_stop && now_ms - sim_stop_at >= 1500) || (sim_fail_ms >= 0 && btn_rec_ms < 0 && now_ms - btn_t0 >= sim_fail_ms)
            || (sim_this_fails && now_ms - btn_t0 >= 3000))
#ifdef HAVE_V281
            && !sim_task_stuck
#endif
            )
        {
#ifdef HAVE_FINAL
            /* what uhd32_task's btn_summary leaves for the run; a refused clip leaves no summary */
            btn_res_whole = btn_rec_ms >= 0 ? 1 : -1;
            btn_res_frames = sim_rec_this * 24 / 1000;
            btn_res_target = btn_res_frames;
            btn_res_rate = btn_rec_ms >= 0 ? 14000 : 0;
            btn_res_refuse = btn_rec_ms >= 0 ? 0 : -1;
            btn_res_temp = 45;
            clips[0].refuse = sim_this_fails ? sim_fail_code : 0;
            if (sim_lock_after >= 0 && sim_nth == sim_lock_after)
            {
                locked = 1;             /* the clip lost the picture: nothing more until the camera is restarted */
            }
#endif
            running = 0;
            btn_mode = 0;
            btn_stop = 0;
            sim_stop_at = 0;
            sim_clips++;
            lens_stuck = sim_stuck;
        }
    }
#if defined(HAVE_FINAL) && defined(HAVE_REC_KEY)
    if (final_running && running && btn_rec_ms >= 0 && sim_press_rec)
    {
        sim_press_rec = 0;
        uhd32_rec_key();                /* version 28.2: REC while a run's clip records: nothing happens */
    }
    if (final_running && !running && sim_press_between)
    {
        sim_press_between = 0;
        uhd32_rec_key();                /* REC between the run's clips: the run's, no clip of its own */
    }
#endif
    if (now_ms == 3000)
    {
        idle_globaldraw_disable = 0;    /* LiveView starts after power-on: Magic Lantern sets the switch back */
    }
    if (now_ms >= 3000 && crop_rec_uhd32_preview && !idle_globaldraw_disable && !running && !menu_open() && !cover_on)
    {
        striped_ms += 10;               /* its picture made from the frame the fix displaces: stripes */
    }
    /* version 27.6 (E118): what the user saw - a zoom trip on the screen (Canon's x1 picture), when the start screen came
       down (Magic Lantern draws again), LiveView restarted later with Canon's x1 frame described, the camera off */
    if (now_ms >= 3000 && lv_dispsize != 5 && !cover_on && !menu_open())
    {
        jump_seen_ms += 10;
    }
    if (cover_prev && !cover_on)
    {
        release_ms = now_ms;
    }
    cover_prev = cover_on;
    if (sim_x1_at >= 0 && now_ms == sim_x1_at)
    {
        sim_raw_missing = 1;
        raw_info.width = 2080;
        raw_info.height = 1318;
    }
    if (sim_end_ms >= 0 && now_ms >= sim_end_ms)
    {
        ml_shutdown_requested = 1;
    }
    if (run_from >= 0 && now_ms == run_from)
    {
        running = 1;
        crop_rec_uhd32_preview = 0;
    }
    if (run_to >= 0 && now_ms == run_to)
    {
        running = 0;
        if (!crop_rec_uhd32_preview && pic_on)
        {
            pic_state = 1;
        }
    }
    if (menu_open() && now_ms % 100 == 0)
    {
        preview_update(0, 0);           /* the menu is drawn about 10 times a second */
        redraws++;
    }
}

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

static void reset(int menu_a, int menu_b, int run_a, int run_b, int fix)
{
    now_ms = 0;
    menu_from = menu_a;
    menu_to = menu_b;
    run_from = run_a;
    run_to = run_b;
    refreshes = boxes = logs = redraws = 0;
    striped_ms = 0;
    idle_globaldraw_disable = 0;
    running = pic_busy = pic_state = 0;
    preview_fix = fix;
    pic_on = 1;
    locked = 0;
    preview_apply();                    /* as uhd32_init: the saved setting */
    last_log[0] = 0;
    all_log[0] = 0;
    /* version 27.6 */
    ml_shutdown_requested = 0;
    sim_end_ms = 30000;                 /* 27.6's pic_task runs until the camera is switched off */
    sim_x1_at = -1;
    sim_raw_missing = 0;
    sim_back_fails = 0;
    sim_back_fail_from = -1;
    raw_info.width = 4000;
    raw_info.height = 2220;
    lv_dispsize = 5;
    raw_backs = 0;
    cap_probes = 0;
    cap_ok = cap_probed = cap_ok_saved = 0;
    sim_cap_exact = 1;
    cover_on = 0;
    cover_prev = 0;
    release_ms = trip_end_ms = -1;
    jump_seen_ms = 0;
    bmp_fills = bmp_texts = clears = drawn_over_menu = 0;
}

static void after(int ms)
{
    int end = now_ms + ms;
    while (now_ms < end)
    {
        now_ms += 10;
        world();
    }
}

#ifdef HAVE_CAL
/* version 27.1: one selection of "UHD32: calibration clip" (cal_select, then its task) in the model */
static int box_max_all = 0;
static void cal_run(int top, int sh0, int av0, int avmin, int where, int start_ms, int fail_ms)
{
    now_ms = 100000;
    ml_shutdown_requested = 0;          /* version 27.6: a case before may have switched the camera off */
    sim_end_ms = -1;
    sim_x1_at = -1;
    menu_from = menu_to = run_from = run_to = -1;
    running = 0; btn_mode = 0; btn_stop = 0; rearm_running = 0; pic_busy = 0; locked = 0; cal_running = 0;
    lens_info.raw_shutter = sh0; lens_info.raw_aperture = av0; lens_info.raw_aperture_min = avmin;
    lens_info.raw_iso = 72; lens_info.iso = 100;
    lens_stuck = 0; shutter_sets = aperture_sets = 0; raw_req = 0; scene_top = top;
    btn_where_pc = where;
    btn_why_pc = where == 2 ? "wait: power-on step" : "";
    sim_clip = 1; sim_start_ms = start_ms; sim_fail_ms = fail_ms; sim_recorded = 0; sim_stop_at = 0; sim_clips = 0;
    all_log[0] = 0; last_box[0] = 0; box_max = 0;
    tasks_made = 0; task_last[0] = 0;
    raw_backs = 0; settings_logs = 0; x1_spot = -1; x1_spot_want = 0;
    raw_info.width = sim_raw_missing ? 2080 : 4000;
    raw_info.height = sim_raw_missing ? 1318 : 2220;
    cal_select(0, 0);
    if (tasks_made == 1 && !strcmp(task_last, "uhd32_cal"))
    {
        cal_task(0);
    }
    if (box_max > box_max_all) box_max_all = box_max;
    sim_clip = 0;
    sim_stuck = 0;
    raw_ok_pc = 1;
    sim_raw_missing = 0;
    sim_back_fails = 0;
}
static int cal_clean(void) { return raw_req == 0 && cal_running == 0 && running == 0; }
#endif

#if defined(HAVE_FINAL) && defined(HAVE_CAL)
/* version 28 (E119): one selection of "Final test run" in the model: the user's exposure 1/125 (code 112), f/2.8 (32), ISO
   200 (raw 80); a gradient that gives the calibration 91 pct (as the cal case of 400); REC at T4 when `press` */
static void final_run_pc(int cal, int speed, int lng, int bright, int press, int fail_nth, int fail_code, int lock_after,
                         int between)
{
    now_ms = 200000;
    ml_shutdown_requested = 0;
    sim_end_ms = -1;
    sim_x1_at = -1;
    menu_from = menu_to = run_from = run_to = -1;
    if (sim_menu_after >= 0)
    {
        menu_from = now_ms + sim_menu_after;    /* version 28.2: the user opens the menu during the run */
        menu_to = menu_from + sim_menu_len;
    }
    running = 0; btn_mode = 0; btn_stop = 0; rearm_running = 0; pic_busy = 0; locked = 0; cal_running = 0; final_running = 0;
    lens_info.raw_shutter = 112; lens_info.raw_aperture = 32; lens_info.raw_aperture_min = 24;
    lens_info.raw_iso = 80; lens_info.iso = 200;
    lens_stuck = 0; shutter_sets = aperture_sets = 0; raw_req = 0; scene_top = 400;
    btn_where_pc = 1;
    btn_why_pc = "";
    sim_clip = 1; sim_start_ms = 2500; sim_fail_ms = -1; sim_recorded = 0; sim_stop_at = 0; sim_clips = 0;
    sim_nth = 0; sim_last_t0 = -1; sim_fail_nth = fail_nth; sim_fail_code = fail_code; sim_press_rec = press;
    sim_lock_after = lock_after; sim_press_between = between;
    all_log[0] = 0; last_box[0] = 0; box_max = 0;
    tasks_made = 0; task_last[0] = 0;
    raw_backs = 0; settings_logs = 0; x1_spot = -1; x1_spot_want = 0; iso_sets = 0; boxes_hidden = 0;
    raw_info.width = 4000; raw_info.height = 2220; sim_raw_missing = 0;
    t_cal_on = cal; t_speed_on = speed; t_long_on = lng; t_bright_on = bright;
#ifdef HAVE_V281
    t_big_on = sim_t0; t_prev_on = sim_t5; t_clk_on = sim_t6; t_focus_on = sim_t7;
#endif
    /* version 28.2: the two runs as the menu starts them (final_start: final_running, the task) */
    if (cal || speed || lng)
    {
        final_select(0, 0);             /* "Gradient tests" */
        if (final_running && !strcmp(task_last, "uhd32_final"))
        {
            final_task((void *) (intptr_t) FINAL_GRADIENT);
        }
    }
    if (bright || t_big_on || t_prev_on || t_clk_on || t_focus_on)
    {
        final_select_scene(0, 0);       /* "Scene tests" */
        if (final_running && !strcmp(task_last, "uhd32_final"))
        {
            final_task((void *) (intptr_t) FINAL_SCENE);
        }
    }
    if (box_max > box_max_all) box_max_all = box_max;
    sim_clip = 0;
    sim_press_rec = sim_press_between = 0;
    sim_fail_nth = sim_lock_after = -1;
    locked = 0;
}
static int final_expo_back(void)
{
    return lens_info.raw_shutter == 112 && lens_info.raw_aperture == 32 && lens_info.raw_iso == 80;
}
#endif

int main(void)
{
    printf("1. power-on, nothing else: one step\n");
    reset(-1, -1, -1, -1, 1);
    pic_task(0);
    expect(pic_state == 1 && refreshes == 1 && crop_rec_uhd32_preview == 0, "the fix off, LiveView set up anew once (%d), "
        "state %d, fix %d", refreshes, pic_state, crop_rec_uhd32_preview);
    expect(boxes == 1 && strstr(all_log, "picture after power-on") != 0, "one screen message (%d), a log line (%s)", boxes, last_log);
    /* version 27.6 (E118): what the user saw on the camera with the default settings (2026-12-08: "the picture jumps,
       stripes appear, some rectangles"; log of 2026-12-07 20:25: Magic Lantern's picture from the displaced frame for 7 s,
       two zoom trips in 1.1 s; E114: the step leaves Canon's x1 frame described, the first REC made the way back) */
    expect(striped_ms <= 200, "27.6: default settings: Magic Lantern's picture from the displaced frame on the screen for %d ms "
        "(the user: stripes, rectangles)", striped_ms);
    expect(jump_seen_ms == 0, "27.6: no zoom trip on the screen (%d ms of Canon's x1 picture seen)", jump_seen_ms);
    expect(!sim_raw_missing && raw_info.width == 4000, "27.6: after the step the raw frame of the preset is described (%dx%d; "
        "E114: Canon's x1 frame, the first REC made the way back)", raw_info.width, raw_info.height);
    expect(cap_probes == 1 && cap_probed == 1, "27.6: the capture trial of this power-on made during the step (%d, kept %d): "
        "the first REC does not make it", cap_probes, cap_probed);
    expect(!cover_on && !idle_globaldraw_disable && release_ms >= 0 && release_ms <= 12000, "27.6: the start screen down "
        "%d ms after power-on, Magic Lantern draws again (hold %d)", release_ms, idle_globaldraw_disable);
    expect(release_ms >= 0 && trip_end_ms >= 0 && release_ms - trip_end_ms >= 1000, "27.6 (H67): Magic Lantern draws again "
        "%d ms after LiveView's last change (at least 1000)", release_ms - trip_end_ms);
    pic_hold_on = 1;
    reset(-1, -1, -1, -1, 1);
    pic_task(0);
    expect(striped_ms <= 200 && !idle_globaldraw_disable, "the hold ON (26.1): Magic Lantern's picture from the displaced frame "
        "on the screen for %d ms before the step, drawing again after it (%d)", striped_ms, idle_globaldraw_disable);
    pic_hold_on = 0;
    reset(-1, -1, -1, -1, 1);
    pic_task(0);
    expect(striped_ms > 1000 && cover_on == 0 && bmp_fills == 0, "the start screen / hold OFF: Magic Lantern draws as in 25.x "
        "(%d ms of its picture before the step), no black page (%d)", striped_ms, bmp_fills);
    pic_hold_on = PIC_HOLD_DEFAULT;

    printf("1b. version 27.6: LiveView restarts 20 s after power-on and leaves Canon's x1 frame described (E114)\n");
    reset(-1, -1, -1, -1, 1);
    sim_x1_at = 20000;
    sim_end_ms = 40000;
    pic_task(0);
    expect(raw_backs == 2 && !sim_raw_missing, "the way back made again under the start screen (ways back %d), the raw "
        "frame there at the end (%dx%d)", raw_backs, raw_info.width, raw_info.height);
    expect(jump_seen_ms == 0 && !cover_on && !idle_globaldraw_disable, "no zoom trip seen (%d ms), the start screen down "
        "and Magic Lantern drawing at the end (hold %d)", jump_seen_ms, idle_globaldraw_disable);

    printf("1c. version 27.6: after the restart the way back keeps failing: at most two tries, the screen not left black\n");
    reset(-1, -1, -1, -1, 1);
    sim_x1_at = 20000;
    sim_back_fail_from = 20000;         /* the step at power-on works, the ways back after the restart do not */
    sim_end_ms = 60000;
    pic_task(0);
    expect(raw_backs == 3, "ways back %d (the step, then at most 2 until the raw frame is there again)", raw_backs);
    expect(!cover_on && !idle_globaldraw_disable, "the start screen down at the end (%d), Magic Lantern drawing (hold %d)",
        cover_on, idle_globaldraw_disable);

    printf("1d. version 27.6: the ML menu open while the raw frame goes missing: no way back and no black page over the menu\n");
    printf("    until the menu is closed (menu 15 s to 50 s, Canon's x1 frame described from 20 s)\n");
    reset(15000, 50000, -1, -1, 1);
    sim_x1_at = 20000;
    sim_end_ms = 60000;
    pic_task(0);
    expect(raw_backs == 2 && last_back_ms >= 50000 && !sim_raw_missing, "ways back %d: the second one at %d ms, after the menu "
        "(raw frame %dx%d at the end)", raw_backs, last_back_ms, raw_info.width, raw_info.height);
    expect(drawn_over_menu == 0, "the black page drawn over the menu %d times", drawn_over_menu);

    printf("2. the user opens the menu right after the step began, and draws it for 20 s\n");
    reset(9000, 29000, -1, -1, 1);
    pic_task(0);
    after(25000);
    expect(refreshes <= 1, "LiveView set up anew at most once (%d)", refreshes);
    expect(crop_rec_uhd32_preview == 0, "the fix stays off while the menu is drawn %d times (fix %d)", redraws, crop_rec_uhd32_preview);

    printf("3. a run is selected before the step (from 3 s to 60 s): the run takes the fix off itself\n");
    reset(2000, 3000, 3000, 60000, 1);
    sim_end_ms = 70000;
    pic_task(0);
    expect(refreshes == 0 && pic_state == 1 && crop_rec_uhd32_preview == 0, "no step of its own (%d), state %d after the run, fix %d",
        refreshes, pic_state, crop_rec_uhd32_preview);
    expect(!cover_on && !idle_globaldraw_disable, "no start screen left over the run or after it (%d, hold %d)", cover_on,
        idle_globaldraw_disable);

    printf("4. after the step the user changes the menu entry: OFF, then ON again\n");
    reset(-1, -1, -1, -1, 1);
    pic_task(0);
    preview_fix = 0;
    preview_update(0, 0);
    expect(crop_rec_uhd32_preview == 0, "OFF: crop_rec is told 0 (%d)", crop_rec_uhd32_preview);
    preview_fix = 1;
    preview_update(0, 0);
    expect(crop_rec_uhd32_preview == 1, "ON again: crop_rec is told 1 (%d)", crop_rec_uhd32_preview);

    printf("5. the setting is OFF: no step\n");
    reset(-1, -1, -1, -1, 0);
    pic_task(0);
    expect(pic_state == 2 && refreshes == 0, "state %d (2: not wanted), LiveView set up anew %d times", pic_state, refreshes);

    printf("6. a clip's watch: does it end the clip? (frames of 5.8 MB, as on the camera with table U)\n");
    {
        int e1 = watch_end(1, 24, 5835776, 7499776, 0);
        int e2 = watch_end(1, 500, 5835776, 7499776, 3);
        int e3 = watch_end(1, 500, 5835776, 7499776, 49);
        int e4 = watch_end(0, 24, 5835776, 12337152, 0);
        int e5 = watch_end(0, 24, 9500000, 12337152, 0);
        int e6 = watch_end(1, 1798, 5835776, 7499776, 0);
        expect(e1 == 0, "test's frame memories of 7,499,776 bytes, frame 24 of 5.8 MB: the clip goes on (end code %d)", e1);
        expect(e2 == 0, "... 3 frames that did not fit (dropped by the recorder): the clip goes on (%d)", e2);
        expect(e3 == E_BIG, "... 49 such frames: the clip ends as \"frame too big\" (%d, %d wanted)", e3, E_BIG);
        expect(e4 == 0, "the recorder's own memories (12,337,152), 5.8 MB: the clip goes on (%d)", e4);
        expect(e5 == E_BIG, "the recorder's own memories, 9.5 MB (over 3/4): the clip ends as before (%d)", e5);
        expect(e6 == E_DONE, "all 1798 frames: done (%d, %d wanted)", e6, E_DONE);
#ifdef B1_SECONDS
        /* the fast clock may hold at most FAST_LIMIT_MS (the watch ends the clip there): the longest clip of the run plus
           about 15 s before the recorder starts (the switch, 24 frame periods, the recorder's start) */
        expect(B1_SECONDS * 1000 + 15000 < FAST_LIMIT_MS && SAT_SECONDS * 1000 + 15000 < FAST_LIMIT_MS,
            "the clip of %d s and the card test of %d s end before the fast clock's limit of %d ms", B1_SECONDS, SAT_SECONDS,
            FAST_LIMIT_MS);
#endif
    }

    printf("7. after a clip that was not ok: does the run go on? (camera, 2026-12-06 18:03: SD card error at 63.9 s)\n");
    {
        int r1 = after_clip(1, 0, 1, 1, GATE_NORMAL);
        int r2 = after_clip(1, 0, 0, 1, GATE_NORMAL);
        int r3 = after_clip(1, 0, 1, 0, GATE_NORMAL);
        int r4 = after_clip(1, 0, 0, 1, GATE_TEST);
        expect(!r1, "run of version 25, card error on the SD, the camera as it should be: the run goes on (ends %d)", r1);
        expect(!r2, "... no card error: goes on (%d)", r2);
        expect(r3, "... LiveView not back: the run ends (%d)", r3);
        expect(r4, "... the sensor timing left on the fast clock: the run ends (%d)", r4);
    }

#ifdef TEMP_STOP_C
    printf("8. version 26: the watch ends a clip on REC pressed again and at the temperature limit; the limits\n");
    {
        int e1, e2, e3;
        btn_mode = 1;
        btn_stop = 1;
        e1 = watch_end(1, 500, 5835776, 7499776, 0);
        btn_stop = 0;
        e2 = watch_end(1, 500, 5835776, 7499776, 0);
        efic_temp = 210;                /* 210 * 60 / 100 - 65 = 61 C */
        e3 = watch_end(1, 500, 5835776, 7499776, 0);
        efic_temp = 160;
        btn_mode = 0;
        expect(e1 == E_BUTTON, "REC pressed again: the clip ends (%d, %d wanted)", e1, E_BUTTON);
        expect(e2 == 0, "REC not pressed, 31 C: the clip goes on (%d)", e2);
        expect(e3 == E_HOT, "61 C: the clip ends as too warm (%d, %d wanted)", e3, E_HOT);
        expect(TEMP_C(208) == 59 && TEMP_C(209) == 60, "the temperature's conversion: raw 208 = %d C, 209 = %d C", TEMP_C(208),
            TEMP_C(209));
        expect(BTN_SECONDS * 1000 + 15000 < FAST_LIMIT_MS && FAST_LIMIT_MS <= 180000,
            "the REC button's clip of %d s ends before the fast clock's limit of %d ms (at most 3 min, the user's)", BTN_SECONDS,
            FAST_LIMIT_MS);
    }
#endif
#ifdef HAVE_REC_KEY
    printf("9. version 26: the REC button\n");
    {
        int r;
        running = 0; btn_mode = 0; btn_stop = 0; locked = 0; pic_busy = 0; rearm_running = 0; rec_btn = 1; btn_ready_pc = 1;
        btn_where_pc = 1;
        tasks_made = 0;
        r = uhd32_rec_key();
        expect(r == 1 && tasks_made == 1 && running && btn_mode, "idle, UHD preset: the module takes REC and starts its clip (%d, tasks %d)",
            r, tasks_made);
        r = uhd32_rec_key();
        expect(r == 1 && btn_stop && tasks_made == 1, "REC again during the clip: stop asked, no second task (%d, %d)", r, tasks_made);
        running = 0; btn_mode = 0; btn_stop = 0;
        btn_ready_pc = 0;
        btn_where_pc = 0;
        r = uhd32_rec_key();
        expect(r == 0 && !running, "another preset: the recorder's own REC (%d)", r);
        btn_ready_pc = 1;
        btn_where_pc = 1;
        rec_btn = 0;
        r = uhd32_rec_key();
        expect(r == 0, "the entry OFF: the recorder's own REC (%d)", r);
        rec_btn = 1;
        running = 1;
        r = uhd32_rec_key();
        expect(r == 0 && !btn_stop, "a test run going on: the recorder's own REC, as before (%d)", r);
        running = 0;
        {
            /* version 27 (A4): the UHD preset but no clip now (locked, power-on step, not ready): the key is taken, a message
               says why; 26.1 gave it to the recorder (a normal clip at the slow clock) or to Canon */
            int b0 = boxes;
            btn_where_pc = 2;
            btn_why_pc = "locked: switch the camera\noff and on";
            tasks_made = 0;
            r = uhd32_rec_key();
            expect(r == 1 && tasks_made == 0 && !running && boxes == b0 + 1,
                "version 27: UHD preset, no clip now: the key taken, no clip, a message (%d, tasks %d, messages %d)", r,
                tasks_made, boxes - b0);
            btn_where_pc = 1;
            btn_why_pc = "";
        }
    }
#endif
    printf("11. version 27 (A1): after a clip, is the picture lost? (camera, 2026-12-06 19:49: a moving scene, 'PICTURE LOST')\n");
    {
        struct clip cc;
        int r1, r2, r3;
        memset(&cc, 0, sizeof(cc));
        cc.ran = 1; cc.sig_base = 10403; cc.sig_after = 1250;
        btn_mode = 1; cap_dead_pc = 0;
        r1 = lost_rule(&cc, 1);
        btn_mode = 0;
        r2 = lost_rule(&cc, 1);
        btn_mode = 1; cap_dead_pc = 1;
        r3 = lost_rule(&cc, 1);
        btn_mode = 0; cap_dead_pc = 0;
        expect(!r1, "REC button, brightness 10403 before and 1250 after, capture alive: NOT lost (%d)", r1);
        expect(r2, "test run, the same figures (still scene): lost, as before (%d)", r2);
        expect(r3, "REC button, capture standing: lost (%d)", r3);
    }
#ifdef HAVE_EV
    printf("12. version 27 (A3): the journal\n");
    {
        int l0;
        ev_log();
        ev_add(2, 21, 5);
        ev_add(3, 2, 2);
        l0 = logs;
        ev_log();
        expect(logs == l0 + 2 && strstr(last_log, "REC key") != 0, "two events, two lines in the log, in order (%d; %s)", logs - l0,
            last_log);
        for (int i = 0; i < EV_N + 5; i++) ev_add(2, i, 0);
        l0 = logs;
        ev_log();
        expect(logs == l0 + EV_N + 1 && strstr(last_log, "5 events did not fit") != 0,
            "%d events while the log is not written: %d kept, the rest counted (%s)", EV_N + 5, logs - l0 - 1, last_log);
    }
#endif
#ifdef HAVE_KEYS
    printf("13. version 27 (C3): the zoom key in the UHD preset\n");
    {
        int r1, r2, r3, r4, r5;
        menu_from = menu_to = -1;
        lv_dispsize = 5; crop_state_pc = 2; zoom_lock = 1; rec_btn = 1;
        r1 = (int) uhd32_keypress_cbr(MODULE_KEY_PRESS_ZOOMIN);
        r2 = (int) uhd32_keypress_cbr(27);
        crop_state_pc = 0;
        r3 = (int) uhd32_keypress_cbr(MODULE_KEY_PRESS_ZOOMIN);
        crop_state_pc = 2; zoom_lock = 0;
        r4 = (int) uhd32_keypress_cbr(MODULE_KEY_PRESS_ZOOMIN);
        zoom_lock = 1; lv_dispsize = 1;
        r5 = (int) uhd32_keypress_cbr(MODULE_KEY_PRESS_ZOOMIN);
        lv_dispsize = 5;
        expect(r1 == 0, "UHD preset at x5, zoom lock ON: the zoom key does nothing (%d)", r1);
        expect(r2 == 1, "another key: passed on (%d)", r2);
        expect(r3 == 1, "another preset: the zoom key works (%d)", r3);
        expect(r4 == 1, "zoom lock OFF: the zoom key works (%d)", r4);
        expect(r5 == 1, "UHD preset at x1: the zoom key works (to x5) (%d)", r5);
    }
#endif
#ifdef HAVE_CAL
    printf("14. version 27.1 (E106): the calibration clip (lens f/2.8 = code 32, widest code 24; shutter 1/125 = code 112)\n");
    {
        char t[40];
        int r;
        lens_info.raw_shutter = 112; lens_info.raw_aperture = 32; lens_info.raw_iso = 72; lens_info.iso = 100;
        expo_text(t, sizeof(t));
        expect(!strcmp(t, "S112 A32 ISO 100"), "the exposure as text: '%s'", t);
        lens_info.raw_iso = 0;
        expo_text(t, sizeof(t));
        expect(strstr(t, "ISO auto") != 0, "auto ISO: '%s'", t);
        {
            /* the box after a change of the exposure: only after the user's own key or dial step (Canon's auto exposure changes
               the values by itself in P / Av / Tv / movie auto) */
            int w1, w2, w3, w4, w5, w6;
            now_ms = 200000; menu_from = menu_to = -1; running = 0; cal_running = 0; lv = 1;
            ev_add(2, 0, 5);            /* key 0: the main dial (camera 2026-12-07, E108: 1-3 of them before every shutter change) */
            w1 = expo_box_wanted(0);
            now_ms += 2500;             /* the next check starts without a recent key */
            ev_add(2, 7, 5);            /* a dial step (MODULE_KEY_WHEEL_LEFT) */
            w2 = expo_box_wanted(0);
            w3 = expo_box_wanted(1);
            running = 1;
            w4 = expo_box_wanted(0);
            running = 0;
            now_ms += 2500;
            w5 = expo_box_wanted(0);
            ev_add(2, 8, 5);
            menu_from = 0; menu_to = 1000000;
            w6 = expo_box_wanted(0);
            menu_from = menu_to = -1;
            ev_log();
            expect(w1 && w2 && !w3 && !w4 && !w5 && !w6,
                "exposure box: after the main dial = key 0 (%d), after a dial step (%d), not the first reading (%d), not in a clip (%d), "
                "not 2.5 s later (%d), not with the menu open (%d)", w1, w2, w3, w4, w5, w6);
        }

        cal_run(400, 112, 32, 24, 1, 7000, -1);         /* x 8 with 1/30 and the widest aperture: 3200 = 91 pct */
        expect(sim_clips == 1 && tasks_made == 2 && !strcmp(task_last, "uhd32_btn"), "enough light: one clip (clips %d, tasks %d, %s)",
            sim_clips, tasks_made, task_last);
        expect(sim_recorded >= 9900 && sim_recorded <= 10100, "the clip ends after 10 s of recording (%d ms)", sim_recorded);
        expect(lens_info.raw_shutter == 112 && lens_info.raw_aperture == 32 && cal_clean(),
            "shutter and aperture back (%d, %d), raw stream released, nothing running", lens_info.raw_shutter, lens_info.raw_aperture);
        expect(strstr(all_log, ": ok\n") && strstr(all_log, "clip made; the user's exposure back") && strstr(last_box, "back"),
            "log and message: ok, clip made, exposure back ('%.60s')", last_box);

        cal_run(85, 112, 32, 24, 1, 7000, -1);          /* the first try of 2026-12-07 with the widest aperture and 1/30: 680 */
        expect(sim_clips == 1 && strstr(all_log, "too dark - ISO 100 -> 400 (code 72 -> 88), 2 EV") && strstr(all_log, "calibration before the test"),
            "28.6: 19 pct of white at ISO 100 - ISO 400 (2 EV, at most 85 pct), recorded; the brightness logged before (clips %d)",
            sim_clips);
        expect(lens_info.raw_shutter == 112 && lens_info.raw_aperture == 32 && lens_info.raw_iso == 72 && cal_clean()
            && strstr(last_box, "Exposure back"), "too dark: shutter, aperture and ISO back (%d, %d, %d; '%.50s')", lens_info.raw_shutter,
            lens_info.raw_aperture, lens_info.raw_iso, last_box);

        cal_run(9, 112, 32, 24, 1, 7000, -1);           /* the camera, 2026-12-08 19:37: 2 pct of white at 1/30, f/1.4, ISO 100 */
        expect(sim_clips == 1 && strstr(all_log, "ISO 100 -> 3200 (code 72 -> 112), 5 EV") && lens_info.raw_iso == 72 && cal_clean(),
            "28.6: the camera's 2 pct - ISO 3200 (ISO 1600 would give 32 pct, below 40), recorded, ISO back (%d)", lens_info.raw_iso);
        cal_run(2, 112, 32, 24, 1, 7000, -1);           /* 0.5 pct: even ISO 3200 too dark */
        expect(sim_clips == 0 && strstr(last_box, "TOO DARK at\nISO 3200") && lens_info.raw_iso == 72 && cal_clean(),
            "28.6: 0.5 pct - TOO DARK even at ISO 3200, no clip, ISO back ('%s', %d)", last_box, lens_info.raw_iso);

        cal_run(250, 112, 32, 24, 1, 7000, -1);         /* 2000 = 57 pct */
        expect(sim_clips == 1 && strstr(all_log, "a bit dark (recorded)") && lens_info.raw_shutter == 112 && cal_clean(),
            "a bit dark: recorded anyway, exposure back (clips %d)", sim_clips);

        cal_run(2000, 112, 32, 24, 1, 7000, -1);        /* the middle band white: shorter shutter */
        expect(sim_clips == 1 && strstr(all_log, "too bright") && lens_info.raw_shutter == 112 && lens_info.raw_aperture == 32
            && cal_clean(), "too bright at first: shutter shortened, then the clip, exposure back (clips %d, shutter %d)", sim_clips,
            lens_info.raw_shutter);

        cal_run(400, 112, 32, 24, 0, 7000, -1);         /* not the UHD preset */
        expect(sim_clips == 0 && shutter_sets == 0 && aperture_sets == 0 && strstr(last_box, "no clip now") && cal_clean(),
            "not the UHD preset: nothing changed, no clip ('%.40s')", last_box);
        cal_run(400, 112, 32, 24, 2, 7000, -1);
        expect(sim_clips == 0 && shutter_sets == 0 && strstr(last_box, "power-on step"), "power-on step going on: says why ('%s')",
            last_box);

        cal_run(400, 112, 0, 0, 1, 7000, -1);           /* a lens without contacts: x 4 by the shutter only: 1600 */
        expect(aperture_sets == 0 && sim_clips == 1 && lens_info.raw_shutter == 112 && cal_clean(),
            "manual lens: aperture not touched, clip, shutter back (aperture calls %d)", aperture_sets);

        cal_run(800, 96, 32, 24, 1, 7000, -1);          /* the user had 1/30 already */
        expect(lens_info.raw_shutter == 96 && sim_clips == 1 && cal_clean(), "shutter already 1/30: left so (%d)",
            lens_info.raw_shutter);

        sim_stuck = 1;
        cal_run(400, 112, 32, 24, 1, 7000, -1);         /* Canon takes no exposure change after the clip */
        expect(strstr(all_log, "NOT BACK") && strstr(last_box, "set back by") && strstr(last_box, "S112 A32"),
            "exposure not back: the log says so, the message gives the old values ('%s')", last_box);
        lens_stuck = 0;

        cal_run(400, 112, 32, 24, 1, -1, 20000);        /* the clip never records */
        expect(sim_clips == 1 && sim_recorded == 0 && lens_info.raw_shutter == 112 && cal_clean() && now_ms < 100000 + 60000,
            "the clip never records: the task does not hang, exposure back (%d s)", (now_ms - 100000) / 1000);

        raw_ok_pc = 0;
        cal_run(400, 112, 32, 24, 1, 7000, -1);
        expect(sim_clips == 0 && strstr(last_box, "not\nreadable") && lens_info.raw_shutter == 112 && cal_clean(),
            "raw frame not readable: no clip, exposure back ('%s')", last_box);

        /* version 27.2 (E108, camera 2026-12-07 19:52): right after power-on the raw frame is Canon's 2080x1318; version 27.1
           measured nothing ("raw frame not readable"), the REC button takes the way back (zoom x1 and back) */
        sim_raw_missing = 1;
        cal_run(400, 112, 32, 24, 1, 7000, -1);
        expect(raw_backs == 1 && sim_clips == 1 && strstr(all_log, ": ok\n") && lens_info.raw_shutter == 112 && cal_clean(),
            "raw frame missing after power-on: the way back once, then measured and recorded (way back %d, clips %d)",
            raw_backs, sim_clips);
        expect(strstr(all_log, "Canon's own x1 6444, the 4K preset 6444") && strstr(all_log, "4K / x1 = 1000/1000")
            && settings_logs >= 1, "the x1 / 4K comparison and the settings in the log (settings %d)", settings_logs);
        sim_raw_missing = 1;
        sim_back_fails = 1;
        cal_run(400, 112, 32, 24, 1, 7000, -1);
        expect(raw_backs == 1 && sim_clips == 0 && strstr(last_box, "not\nreadable") && strstr(all_log, "raw frame 2080x1318")
            && lens_info.raw_shutter == 112 && lens_info.raw_aperture == 32 && cal_clean(),
            "the way back fails: no clip, the frame size in the log, exposure back ('%.40s')", last_box);
        cal_run(400, 112, 32, 24, 1, 7000, -1);
        expect(raw_backs == 0 && sim_clips == 1 && strstr(all_log, "x1 not measured"),
            "raw frame there: no zoom change, the log says the comparison was not made (way back %d)", raw_backs);

        /* version 27.3 (E110, camera 2026-12-07 20:25 / 20:26, Sigma 35 mm at f/1.4 = widest code 16, the user's 1/400 = 125):
           the bands the camera measured before the clip. 27.2 compared them with a clip's white (3514): at ISO 400 "too bright"
           down to 1/250 and no clip, at ISO 200 a clip at 1/250 with 20 pct of white (M07-2026). With the frame's own white
           (14153): ISO 400 -> 1/60, ISO 200 -> 1/30, the bright end at 80 pct or more. */
        {
            static const int iso400[][4] = { { 96, 14334, 14270, 7663 }, { 104, 13958, 13037, 3964 }, { 112, 11114, 8914, 1962 },
                { 120, 6047, 4435, 965 } };
            static const int iso200[][4] = { { 96, 13874, 12818, 3692 }, { 104, 11065, 8807, 1921 }, { 112, 5981, 4384, 950 },
                { 120, 2958, 2161, 469 } };
            sim_table = iso400; sim_rows = 4;
            cal_run(0, 125, 16, 16, 1, 7000, -1);
            expect(sim_clips == 1 && strstr(all_log, "too bright") && strstr(all_log, "S104 A16") && strstr(all_log, ": ok\n")
                && lens_info.raw_shutter == 125 && lens_info.raw_aperture == 16 && cal_clean(),
                "camera ISO 400: 1/30 too bright, 1/60 ok (98 pct), one clip, the user's 1/400 back (clips %d, shutter %d)",
                sim_clips, lens_info.raw_shutter);
            sim_table = iso200; sim_rows = 4;
            cal_run(0, 125, 16, 16, 1, 7000, -1);
            expect(sim_clips == 1 && !strstr(all_log, "too bright") && strstr(all_log, "bright end 98 pct of white (14153")
                && lens_info.raw_shutter == 125 && cal_clean(),
                "camera ISO 200: 1/30 ok (98 pct of the frame's white), one clip, no shorter shutter (clips %d)", sim_clips);
            expect(strstr(last_box, "back") != 0, "camera ISO 200: the message after the clip ('%.50s')", last_box);
            sim_table = 0; sim_rows = 0;
        }

        /* while it measures, REC does nothing; while anything runs, the entry does nothing */
        cal_running = 1; running = 0; tasks_made = 0;
        r = uhd32_rec_key();
        expect(r == 1 && tasks_made == 0, "REC while the calibration measures: taken, nothing started (%d, tasks %d)", r, tasks_made);
        cal_running = 0; running = 1; tasks_made = 0;
        cal_select(0, 0);
        expect(tasks_made == 0 && strstr(last_box, "busy"), "the entry during a clip: busy, nothing started ('%s')", last_box);
        running = 0;
        expect(box_max_all <= 98, "the longest message has %d characters (98 at most)", box_max_all);
    }
#endif
#ifdef HAVE_WHERE
    printf("15. version 27.4 (E114): where the REC key goes (camera 2026-12-07: with the cable in, Canon switched LiveView off;\n"
           "    START / STOP would switch it on again, but 27.3 took the key: no clip now, camera state)\n");
    {
        const char * why = "";
        int w_off, w_on, w_lock, w_menu, w_other;
        now_ms = 300000; menu_from = menu_to = -1; running = 0; locked = 0; pic_busy = 0; rearm_running = 0; rd_crop = 2;
        lv = 0;
        w_off = btn_where_real(&why);
        lv = 1;
        w_on = btn_where_real(&why);
        locked = 1;
        w_lock = btn_where_real(&why);
        locked = 0;
        menu_from = 0; menu_to = 1000000;
        w_menu = btn_where_real(&why);
        menu_from = menu_to = -1;
        rd_crop = 0;
        w_other = btn_where_real(&why);
        rd_crop = 2;
        expect(w_off == 0, "LiveView off in the UHD preset: the key is not taken, Canon gets it (%d)", w_off);
        expect(w_on == 1 && w_lock == 2 && w_menu == 0 && w_other == 0,
            "LiveView on: a clip can start (%d); locked: taken with the reason (%d); menu open (%d) and another preset (%d): not taken",
            w_on, w_lock, w_menu, w_other);
    }
#endif
#ifdef HAVE_EVFILT
    printf("16. version 27.5 (E114): the journal and the display filter's buffers (camera 2026-12-07: the journal's last 948\n"
           "    lines were all 'display filter buffers', one for every look of the task; 27.2 run: 30 events did not fit)\n");
    {
        int kept, lost, more;
        ev_log();                               /* the journal empty */
        sim_filt = 1;
        sim_filt_dst = 0x1d2f8090;
        for (int i = 0; i < 600; i++)           /* a minute of looks while LiveView runs */
        {
            ev_filter_look();
        }
        kept = (int) (ev_head - ev_tail);
        lost = (int) ev_lost;
        expect(kept <= 1 && lost == 0,
            "600 looks, Canon's LiveView buffers in turn, one destination: %d journal entries, %d that did not fit", kept, lost);
        ev_log();
        sim_filt_dst = 0xc7e980;                /* Magic Lantern's buffer allocated anew */
        ev_filter_look();
        sim_filt = 2;                           /* no source */
        ev_filter_look();
        ev_filter_look();
        sim_filt = 1;                           /* the source back */
        ev_filter_look();
        ev_filter_look();
        more = (int) (ev_head - ev_tail);
        expect(more == 3, "a new destination, the source gone, the source back: 3 entries (%d)", more);
        ev_log();
        sim_filt = 0;
    }
#endif
    printf("10. test B2's verdict line after the clips that follow B2\n");
    {
        struct mlv_lite_status st = { 18, 1 };
        pause25_begin(1);
        for (int el = 0; el <= 20000; el += 20)
        {
            st.free_slots = (el >= 5000 && el < 5900) ? 18 - (el - 5000) / 100 : (el >= 12000 && el < 13500) ? 17 - (el - 12000) / 140 :
                el < 12000 ? 18 : 17;
            pause25_step(el, &st);
        }
        pause25_log(2);
        pause25_begin(0);               /* the next clip (B3) */
        b2_verdict_line();
        expect(strstr(last_log, "fewest 10") && strstr(last_log, "fewest 7"),
            "the line keeps B2's figures: %.110s", last_log);
    }

#if defined(HAVE_FINAL) && defined(HAVE_CAL)
    printf("17. version 28 (E119): the final test run - the user, 2026-12-08: as much as possible in one run, tests switched\n"
           "    on one by one (T1 calibration K, T2 REC speed with GPClk1 waits 10 / 4 / 2, T3 long clip, T4 bright scene)\n");
    final_run_pc(1, 1, 1, 1, 1, -1, 0, -1, 0);
    expect(sim_clips == 6 && tasks_made == 2 && clip_inline >= 6, "all four tests (two runs), REC pressed during the first clip: 6 "
        "clips (K, 3 x REC speed, 160 s, bright) - %d clips; 28.3: %d tasks (only the runs' own), clips in the run's task %d",
        sim_clips, tasks_made, clip_inline);
    expect(final_expo_back() && iso_sets == 2, "the user's exposure back (shutter %d, aperture %d, ISO %d; ISO set %d times: 100 "
        "and back)", lens_info.raw_shutter, lens_info.raw_aperture, lens_info.raw_iso, iso_sets);
    expect(strstr(all_log, "TEST T1 calibration clip K: clip made") && strstr(all_log, "wait 2: ok")
        && strstr(all_log, "TEST T3 long clip: ok") && strstr(all_log, "TEST T4 bright scene: ok"),
        "the verdict lines: T1 clip made, T2 wait 2 ok, T3 ok, T4 ok");
    expect(!final_running && !running && !cal_running && raw_req == 0 && !st_on && st_starts == 2, "nothing left running (run %d, "
        "clip %d, calibration %d, raw stream asked %d), the status box off (%d), shown by both runs (%d)", final_running, running,
        cal_running, raw_req, st_on, st_starts);
    expect(sim_recorded >= (10 + 3 * 5 + BTN_SECONDS + 60) * 1000, "recorded %d ms in all (10 + 15 + %d + 60 s asked)",
        sim_recorded, BTN_SECONDS);
    final_run_pc(1, 1, 1, 1, 0, -1, 0, -1, 0);
    expect(sim_clips == 6 && strstr(all_log, "TEST T4 bright scene: ok") && final_expo_back(), "28.2: no REC at all - T4 records "
        "the scene by itself (%d clips), exposure back", sim_clips);
    final_run_pc(0, 1, 0, 0, 0, 2, R_GP, -1, 0);
    expect(sim_clips == 2 && strstr(all_log, "wait 2: not run"), "T2 only, the wait of 4 frame periods does not switch (R_GP): "
        "the wait of 2 is not tried (%d clips)", sim_clips);
    final_run_pc(1, 1, 1, 1, 1, -1, 0, 1, 0);
    expect(sim_clips == 1 && strstr(all_log, "STOPPED") && final_expo_back(), "the camera locked after the first clip: no more "
        "clips (%d), STOPPED, exposure back", sim_clips);
    final_run_pc(0, 0, 0, 0, 0, -1, 0, -1, 0);
    expect(sim_clips == 0 && iso_sets == 0 && tasks_made == 0, "all tests off: no run, no clip (%d), ISO untouched (%d)", sim_clips,
        iso_sets);
    final_run_pc(1, 1, 1, 1, 1, -1, 0, -1, 1);
    expect(sim_clips == 6 && tasks_made == 2, "REC pressed between the run's clips: no clip of its own (%d clips, %d tasks)",
        sim_clips, tasks_made);
    expect(box_max_all <= 98, "screen messages at most 98 characters (%d)", box_max_all);
#endif


#if defined(HAVE_FINAL) && defined(HAVE_CAL) && defined(HAVE_V281)
    printf("18. version 28.1 (E123): T0 files over 4 GB - the real code of big_card on files that behave as exFAT, FAT32, a\n"
           "    position that wraps at 4 GB, a seek past 4 GB that fails; no room; no free frame memory\n");
    expect(BIG_CHUNK == SIM_CHUNK && BIG_MAGIC == SIM_MAGIC, "the model's chunk and mark are the code's (%u, %x)", BIG_CHUNK, BIG_MAGIC);
    {
        static const char * fs_name[4] = { "exFAT", "FAT32", "wrap at 4 GB", "seek past 4 GB fails" };
        static const int want[4] = { 1, 0, 0, 0 };
        for (int fs = 0; fs < 4; fs++)
        {
            int r0, r1;
            v281_reset();
            lv = 1; ml_shutdown_requested = 0;
            sim_fs[0] = fs;
            r0 = big_card(0);
            r1 = big_card(1);
            expect(r0 == want[fs] && r1 == 1 && files_made == 2 && files_removed == 2 && files_open == 0,
                "CF %s: %d (want %d), SD exFAT: %d; files made %d, removed %d, still open %d", fs_name[fs], r0, want[fs], r1,
                files_made, files_removed, files_open);
            if (fs == 1)
            {
                expect(sim_files[0].chunks == 585 && strstr(all_log, "chunk 585: the write call took"), "FAT32: the 586th write call "
                    "takes what is left to 4 GB - 1 and the test stops there (%d whole chunks)", sim_files[0].chunks);
            }
            if (fs == 0)
            {
                expect(sim_files[1].size == (int64_t) 615 * SIM_CHUNK && strstr(all_log, "FILES OVER 4 GB OK"),
                    "exFAT: 615 chunks = %lld bytes, read back ok", (long long) sim_files[1].size);
            }
        }
        v281_reset();
        sim_fs[1] = 1;                  /* version 28.2: SD as FAT32, its write fails at 4 GB; the latch up, the removal fails once */
        sim_latch = 1;
        sim_rm_fail = 1;
        unlatches = 0;
        expect(big_card(1) == 0 && files_removed == 1 && unlatches == 2 && strstr(all_log, "SD latch 1")
            && !strstr(all_log, "could not be removed"), "28.2: a failed SD write logs the latch (%d unlatch calls) and its file "
            "is removed at the second try (%d removed)", unlatches, files_removed);
        sim_rm_fail = 0;
        v281_reset();
        sim_free_mb[0] = 4000;
        expect(big_card(0) == -1 && files_made == 0 && strstr(last_log, "too little room"), "4 GB free on CF: not run, no file (%d)",
            files_made);
        v281_reset();
        sim_no_slot = 1;
        expect(big_card(1) == -1 && files_made == 0 && strstr(last_log, "no free frame memory"), "no free frame memory: not run, "
            "no file (%d); the first frame memory and one too small are not taken", files_made);
        v281_reset();
        sim_t0 = 1; sim_t5 = 0; sim_t6 = 0;
        sim_fs[0] = 1;
        final_run_pc(0, 0, 0, 0, 0, -1, 0, -1, 0);
        expect(big_ok == 2 && strstr(all_log, "TEST T0 files over 4 GB: CF NOT ok, SD ok"), "a run with T0 only, CF FAT32: big_ok %d "
            "(SD only), the verdict line", big_ok);
        v281_reset();
        final_run_pc(0, 0, 0, 0, 0, -1, 0, -1, 0);
        expect(big_ok == 3 && strstr(all_log, "without the change at 4 GB on CF yes, SD yes"), "both exFAT: big_ok %d", big_ok);
        sim_t0 = 0;
    }

    printf("19. version 28.4 (H84): T6 - the real code of t6_run and t6_lines; only 0xC0400400 is written (E127), the raw\n"
           "    capture's line time from a stand-in channel whose lines and frames follow the divider\n");
    {
        char found[100];
        int r;
        v281_reset();
        lv = 1; ml_shutdown_requested = 0;
        r = t6_run(found, sizeof(found));
        expect(r == 0 && !found[0] && reg_faults == 0 && !memcmp(reg_val, reg_camera, sizeof(reg_val)) && probe_arms == 2 + 2,
            "the encoder unchanged: 0 (%d), none found ('%s'), only the registers known touched (faults %d), all as found, test "
            "compressions 2 + 2 (%d)", r, found, reg_faults, probe_arms);
        expect(strstr(all_log, "T6 as found: encoder 42414 / 42414 us") != 0 && !strstr(all_log, "0xc04000a8 = 3")
            && strstr(all_log, "0xc0400400 = 4 -> 5"), "the encoder's time as found: 42414 us; 0xC0400400 written, 0xC04000A8 not");
        expect(t6l_ns[0] >= 23000 && t6l_ns[0] <= 23200 && t6l_ns[1] >= 27600 && t6l_ns[1] <= 27840 && t6l_ns[2] >= 23000
            && t6l_ns[2] <= 23200 && t6l_res == 1, "lines of the sensor's clock: 23100 -> 27720 ns, back (%d, %d, %d ns): 'the line "
            "takes longer' (%d)", t6l_ns[0], t6l_ns[1], t6l_ns[2], t6l_res);
        expect(t6l_frame[0] >= 55500 && t6l_frame[0] <= 55700 && t6l_frame[1] >= 66600 && t6l_frame[1] <= 66850,
            "the frame period 55616 -> 66739 us (%d, %d)", t6l_frame[0], t6l_frame[1]);
        v281_reset();
        sim_line_clock = 0;
        r = t6_run(found, sizeof(found));
        expect(r == 0 && t6l_res == 2 && t6l_ns[1] >= 23000 && t6l_ns[1] <= 23200, "only the frame longer, the line as found: 'only "
            "the frame' (%d; %d ns)", t6l_res, t6l_ns[1]);
        v281_reset();
        sim_line_stand = 1500;
        r = t6_run(found, sizeof(found));
        expect(t6l_res == 1 && t6l_ns[0] >= 23000 && t6l_ns[0] <= 23200 && strstr(all_log, "; span 2"),
            "the channel stands 1.5 ms at lines 596 and 1624: the median as without (%d ns), the span longer, the verdict the same "
            "(%d)", t6l_ns[0], t6l_res);
        v281_reset();
        all_log[0] = 0;
        sim_line_gap = 3000; sim_line_gap_every = 20;
        r = t6_run(found, sizeof(found));
        expect(t6l_res == 1 && t6l_ns[1] >= 27600 && t6l_ns[1] <= 27840 && strstr(all_log, "points not timed ")
            && !strstr(all_log, "points not timed 0,"), "a reading 3 ms late every 4 ms (20 ticks): the points passed in the waits not timed, "
            "the line time as without (%d ns, %d)", t6l_ns[1], t6l_res);
        v281_reset();
        all_log[0] = 0;
        sim_line_gap = 25000; sim_line_gap_every = 150;
        r = t6_run(found, sizeof(found));
        expect(!memcmp(reg_val, reg_camera, sizeof(reg_val)) && strstr(all_log, "frames not used ")
            && (t6l_res == -1 || (t6l_ns[0] >= 23000 && t6l_ns[0] <= 23200)), "waits of 25 ms: those frames not used, the line time "
            "right or not measured (%d ns, %d), the register back", t6l_ns[0], t6l_res);
        v281_reset();
        all_log[0] = 0;
        sim_line_gap = 130000; sim_line_gap_every = 2;
        r = t6_run(found, sizeof(found));
        expect(t6l_res == -1 && t6l_ns[0] == -1 && strstr(all_log, "frames not used ") && !memcmp(reg_val, reg_camera, sizeof(reg_val)),
            "28.4 on the camera: readings 115-136 ms apart - not measured (%d), never a wrong line time; the register back", t6l_res);
        v281_reset();
        sim_line_buf2 = 1;
        r = t6_run(found, sizeof(found));
        expect(t6l_res == 1 && t6l_ns[0] >= 23000 && t6l_ns[0] <= 23200, "every other frame in another buffer: measured (%d ns, %d)",
            t6l_ns[0], t6l_res);
        v281_reset();
        sim_line_dead = 1;
        r = t6_run(found, sizeof(found));
        expect(r == 0 && t6l_res == -1 && t6l_ns[0] == -1 && !memcmp(reg_val, reg_camera, sizeof(reg_val)),
            "the channel does not move: the line time not measured (%d), the register back", t6l_res);
        v281_reset();
        sim_lclk = 0;
        r = t6_run(found, sizeof(found));
        expect(t6l_res == -1 && t6l_ns[0] == -1, "the channels' clock off: not read (%d)", t6l_res);
        v281_reset();
        raw_info.width = 2080;
        r = t6_run(found, sizeof(found));
        expect(t6l_res == -1 && strstr(all_log, "line time not measured (raw frame 2080x"), "not the preset's raw frame: the line time "
            "not measured (%d)", t6l_res);
        raw_info.width = 4000;
        v281_reset();
        sim_slow_reg = 3; sim_slow_pm = 80;
        r = t6_run(found, sizeof(found));
        expect(r == 1 && (!strcmp(found, "400 +80") || !strcmp(found, "400 +79")) && !memcmp(reg_val, reg_camera, sizeof(reg_val)),
            "0xC0400400 = 5 slows the encoder by 8 pct: found ('%s'), all as found", found);
        v281_reset();
        sim_dead_reg = 3;
        r = t6_run(found, sizeof(found));
        expect(r == 1 && strstr(found, "400 no compression") && !memcmp(reg_val, reg_camera, sizeof(reg_val)) && probe_arms == 4,
            "0xC0400400 = 5 stops the test compressions: noted ('%s'), back (arms %d)", found, probe_arms);
        v281_reset();
        sim_stuck_reg = 3;
        r = t6_run(found, sizeof(found));
        expect(r == -2 && strstr(all_log, "STOPPED after 0xc0400400") && !memcmp(reg_val, reg_camera, sizeof(reg_val))
            && probe_arms == 4, "0xC0400400: the compressions do not come back: STOPPED, the register back (arms %d)", probe_arms);
        v281_reset();
        reg_val[3] = 9;
        r = t6_run(found, sizeof(found));
        expect(r == 0 && reg_val[3] == 9 && strstr(all_log, "0xc0400400 reads 9, not 4: left alone") && t6l_res == -1,
            "0xC0400400 reads another value: left alone (%x), the verdict 'not measured' (%d)", reg_val[3], t6l_res);
        v281_reset();
        sim_comp_none = 1;
        r = t6_run(found, sizeof(found));
        expect(r == -1 && !memcmp(reg_val, reg_camera, sizeof(reg_val)), "no test compression as found: not run, nothing written (%d)", r);
        v281_reset();
        sim_t6_ready = 0;
        r = t6_run(found, sizeof(found));
        expect(r == -1 && probe_arms == 0, "LiveView not as needed: not run, nothing measured (%d)", probe_arms);
    }

    printf("20. version 28.1 (E123): T5 Canon's picture with the preview fix in mode 2 - the real code of t5_run\n");
    {
        struct t5r r[3];
        int res;
        v281_reset();
        crop_rec_uhd32_preview = 0;
        res = t5_run(r);
        expect(res == 1 && r[0].bad == 50 && r[1].bad == 0 && r[2].bad == 0 && t5_fast_ons == 1 && t5_restores == 1 && !t5_fast
            && t5_lv_backs == 1 && crop_rec_uhd32_preview == 0, "mode 2 whole, also at /12: 1; the control (mode 1) out of place; the "
            "clock put back (%d), LiveView anew (%d), the values as before (%d)", t5_restores, t5_lv_backs, crop_rec_uhd32_preview);
        v281_reset();
        crop_rec_uhd32_preview = 0;
        sim_t5_bad2f = 12;
        res = t5_run(r);
        expect(res == 0 && t5_restores == 1 && crop_rec_uhd32_preview == 0, "mode 2 out of place at /12: 0, all back");
        v281_reset();
        crop_rec_uhd32_preview = 1;
        sim_t5_fast = R_GP;
        res = t5_run(r);
        expect(res == -1 && t5_restores == 0 && t5_scans == 2 && crop_rec_uhd32_preview == 1, "the fast clock does not switch: -1, no "
            "scan at /12 (%d scans), the values as before (mode 1)", t5_scans);
        v281_reset();
        crop_rec_uhd32_preview = 0;
        sim_t5_apply = 0;
        res = t5_run(r);
        expect(res == -1 && t5_scans == 0 && t5_lv_backs == 1 && crop_rec_uhd32_preview == 0, "crop_rec does not write the values: "
            "-1, no scan, the state back (%d)", t5_lv_backs);
        v281_reset();
        sim_t5_ready = 0;
        crop_rec_uhd32_preview = 0;
        res = t5_run(r);
        expect(res == -1 && t5_scans == 0 && t5_lv_backs == 0 && t5_fast_ons == 0, "not ready: -1, nothing touched");
        v281_reset();
        sim_t5 = 1; sim_t6 = 1;
        crop_rec_uhd32_preview = 0;
        final_run_pc(0, 0, 0, 0, 0, -1, 0, -1, 0);
        expect(strstr(all_log, "TEST T5 Canon's picture with fix 2: ok") && strstr(all_log, "TEST T6 clock registers: none")
            && strstr(all_log, "TEST T6 line time at 0xC0400400 = 5 (H84): the line takes longer")
            && box_max <= 98, "a run with T5 and T6: their verdict lines (screen %d characters)", box_max);
        sim_t5 = sim_t6 = 0;
    }

    printf("21. version 28.1 (E123): a clip's task that does not end - the run starts no second one beside it\n");
    {
        v281_reset();
        sim_task_stuck = 1;
        final_run_pc(0, 1, 0, 0, 0, -1, 0, -1, 0);
        expect(tasks_made == 1 && final_busy && strstr(all_log, "the clip did not end") && strstr(all_log, "STOPPED"),
            "T2's first clip never ends: one clip task only (%d tasks: the run's + 1), the run stopped", tasks_made);
        sim_task_stuck = 0;
        running = 0; btn_mode = 0;
        final_busy = 0;
        running = 1;
        expect(final_clip(5) == 0 && final_busy && tasks_made == 1, "final_clip while a clip task runs: none started (%d tasks)",
            tasks_made);
        running = 0;
        final_busy = 0;
    }
    printf("22. version 28.2: T7 Canon's focus data, read only - the real code of t7_run with Canon's numbers as stand-ins\n");
    {
        struct t7r r;
        int res;
        t7_reset();
        lv = 1; ml_shutdown_requested = 0; locked = 0; final_busy = 0;
        all_log[0] = 0;
        res = t7_run(&r);
        expect(res == 1 && r.ev >= 240 && r.ms >= T7_MS && r.cmax > 0, "numbers at rest: 1 (%d in %d ms, values up to %d)", r.ev, r.ms,
            r.cmax);
        t7_reset();
        sim_t7_data = 0;
        all_log[0] = 0;
        res = t7_run(&r);
        expect(res == 0 && r.ev == 0 && r.cmax == 0, "no numbers at rest: 0 (%d)", r.ev);
        t7_reset();
        sim_t7_ready = 0;
        all_log[0] = 0;
        res = t7_run(&r);
        expect(res == -1 && strstr(all_log, "T7: not run"), "not ready: -1, nothing measured");
        t7_reset();
        v281_reset();
        sim_t7 = 1;
        final_run_pc(0, 0, 0, 1, 0, -1, 0, -1, 0);
        expect(strstr(all_log, "TEST T7 Canon focus data: ok") && fd_clip_n > 0 && fd_clip_ms >= 55000 && strstr(last_box, "T7 ok")
            && box_max <= 98, "a scene run with T4 and T7: the verdict line, Canon's numbers while T4 recorded (%d in %d ms), the "
            "screen '%s' (%d characters)", fd_clip_n, fd_clip_ms, last_box, box_max);
        t7_reset();
        v281_reset();
        sim_t7 = 1;
        sim_t7_rec_data = 0;
        final_run_pc(0, 0, 0, 1, 0, -1, 0, -1, 0);
        expect(fd_clip_n == 0 && fd_clip_ms >= 55000 && strstr(all_log, "while the clips recorded 0 in"), "no numbers while the clip "
            "records: 0 in %d ms, said in the verdict", fd_clip_ms);
        sim_t7 = 0;
    }

    printf("23. version 28.2 (E125): the runs need nothing of the user - the status box, an open menu holds a run\n");
    {
        char buf[100];
        int n, t_run;
        st_begin("UHD32 gradient tests", 3);
        st_set(3, 175, "T3: long clip, 160 s");
        n = st_box(buf, sizeof(buf));
        expect(n <= 97 && strstr(buf, "UHD32 gradient tests 3/3\nT3: long clip, 160 s\nHands off. About 2:55 left.") != 0,
            "the status box: '%s' (%d characters)", buf, n);
        st_set(1, 0, "T0: SD card, 4305 of 4305 MB written, and words that go past the box");
        n = st_box(buf, sizeof(buf));
        expect(n <= 97 && strstr(buf, "Hands off.") != 0, "a long step text is cut, no time given: %d characters", n);
        st_hold = 1;
        n = st_box(buf, sizeof(buf));
        st_hold = 0;
        expect(n <= 97 && strstr(buf, "the test waits") != 0, "held by a menu: '%s'", buf);
        st_stop();
        t7_reset();
        v281_reset();
        sim_t7 = 1;
        sim_menu_after = 5000;          /* the menu opened 5 s into the run, open for 20 s (during T7) */
        sim_menu_len = 20000;
        final_run_pc(0, 0, 0, 0, 0, -1, 0, -1, 0);
        t_run = now_ms - 200000;
        expect(!strstr(all_log, "STOPPED") && strstr(all_log, "TEST T7 Canon focus data: ok") && t_run >= 25000, "a menu open "
            "for 20 s during the scene run: held, then on (%d ms in all), not STOPPED", t_run);
        sim_menu_after = 3000;
        sim_menu_len = 400000;          /* open longer than FINAL_HOLD_MS */
        final_run_pc(0, 0, 0, 0, 0, -1, 0, -1, 0);
        expect(strstr(all_log, "STOPPED") != 0 && !final_running && !st_on, "a menu open for 400 s: the run held 300 s, then STOPPED; "
            "nothing left running");
        sim_menu_after = -1;
        sim_t7 = 0;
        menu_from = menu_to = -1;
    }
    expect(box_max_all <= 98, "screen messages at most 98 characters (%d)", box_max_all);
#endif
    printf("\n%d checks ok, %d FAILED\n", oks, fails);
    return fails ? 1 : 0;
}
