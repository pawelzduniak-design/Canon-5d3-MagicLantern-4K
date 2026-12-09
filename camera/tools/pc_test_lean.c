/* PC test of modules/mlv_lite/lean_view.h (version 24): the very header the recorder is built with.
 *
 *   - pair24_blocks / pair24_choose / pair24_to_front: which waiting frame a writing task takes;
 *   - lean_log2_q16 and the tone table against the tree's floating-point formula (raw.c, raw_to_ev and
 *     raw_preview_fast_work);
 *   - lean_draw against two references: a transcription of the tree's raw_preview_fast_work (floating-point
 *     tone table, 64-bit writes, bit-field read of a raw pixel) and a per-pixel definition of the picture;
 *     guard zones before and after the screen buffer; the black bars; a second picture; geometries it refuses.
 *
 * usage: pc_test_lean.exe      (exit 0: all checks ok)
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include <math.h>

#include "lean_view.h"

static int fails = 0, oks = 0;
static void expect(int ok, const char * what)
{
    if (ok)
    {
        oks++;
    }
    else
    {
        fails++;
        printf("   FAILED: %s\n", what);
    }
}

/* ---- the tree's code, transcribed (raw.h, vram.h, raw.c) ---- */
#pragma pack(push, 1)
struct raw_pixblock
{
    unsigned int b_hi: 2;
    unsigned int a: 14;
    unsigned int c_hi: 4;
    unsigned int b_lo: 12;
    unsigned int d_hi: 6;
    unsigned int c_lo: 10;
    unsigned int e_hi: 8;
    unsigned int d_lo: 8;
    unsigned int f_hi: 10;
    unsigned int e_lo: 6;
    unsigned int g_hi: 12;
    unsigned int f_lo: 4;
    unsigned int h: 14;
    unsigned int g_lo: 2;
};
#pragma pack(pop)

#define MINI(a, b) ((a) < (b) ? (a) : (b))
#define MAXI(a, b) ((a) > (b) ? (a) : (b))
#define COERCE(x, lo, hi) MAXI(MINI((x), (hi)), (lo))

static float tree_raw_to_ev(int raw, int black, int white)
{
    int raw_max = white - black;
    return -log2f((float) raw_max) + log2f((float) COERCE(raw - black, 1, raw_max));
}

static void tree_gamma(uint8_t * gamma, int black, int white, int * div_out)
{
    int div = 0;
    while (((white - black) >> div) >= 1024)
    {
        div++;
    }
    for (int i = 0; i < 1024; i++)
    {
        int g = (int) (COERCE(tree_raw_to_ev((i << div) + black, black, white) + 10, 0, 10) * 255 / 10);
        gamma[i] = (uint8_t) (g * g / 255);
    }
    *div_out = div;
}

/* raw_preview_fast_work, with the globals as arguments */
static void tree_draw(const struct lean_geom * g, const uint8_t * raw_buffer, uint8_t * lv_buffer)
{
    uint64_t * lv64 = (uint64_t *) lv_buffer;
    const struct raw_pixblock * raw = (const struct raw_pixblock *) raw_buffer;
    int black = g->black, white = g->white, div;
    uint8_t gamma[1024];
    int pitch = g->lv_pitch;
#define T_LV(x, y) (((x) << 1) + (y) * pitch)
#define T_LV2RAW_X(x) ((((x) * g->sx) >> 10) + g->tx)
#define T_LV2RAW_Y(y) ((((y) * g->sy) >> 10) + g->ty)
#define T_RAW2LV_X(x) (((x) * 1024) / g->sx - (g->tx * 1024) / g->sx)
    int x1 = COERCE(T_RAW2LV_X(g->rx), 0, g->lv_w);
    int x2 = COERCE(T_RAW2LV_X(g->rx + g->rw), 0, g->lv_w);
    tree_gamma(gamma, black, white, &div);
    if (x2 < x1)
    {
        return;
    }
    for (int y = g->y1; y < g->y2; y++)
    {
        int yr = T_LV2RAW_Y(y) | 1;
        const struct raw_pixblock * row;
        if (yr <= g->ry || yr >= g->ry + g->rh)
        {
            memset(&lv64[T_LV(0, y) / 8], 0, pitch);
            continue;
        }
        memset(&lv64[T_LV(0, y) / 8], 0, T_LV(x1, y) - T_LV(0, y) / 8 * 8);
        memset(&lv64[T_LV(x2, y) / 8], 0, T_LV(0, 1) - T_LV(x2, 0) / 8 * 8);
        row = (const struct raw_pixblock *) ((const uint8_t *) raw + yr * g->raw_pitch);
        if (y % 2)
        {
            continue;
        }
        for (int x = x1; x < x2; x += 4)
        {
            int xr = T_LV2RAW_X(x) & ~1;
            /* the tree: row + (xr / 8), a block being 14 bytes there; this compiler gives the structure 16 */
            const struct raw_pixblock * p = (const struct raw_pixblock *) ((const uint8_t *) row + (xr / 8) * 14);
            int c = p->a;
            uint64_t Y = gamma[COERCE(c - black, 0, white - black) >> div];
            int idx = T_LV(x, y) / 8;
            Y = (Y << 8) | (Y << 24) | (Y << 40) | (Y << 56);
            lv64[idx] = Y;
            lv64[idx + pitch / 8] = Y;
        }
    }
}

/* the picture defined pixel by pixel (nothing shared with lean_draw but the header's geometry structure):
   the grey value of screen pixel (px, py), or -1 where the picture leaves the screen buffer as it is not */
static int pixel_def(const struct lean_geom * g, const uint8_t * raw_buffer, const uint8_t * gamma, int div, int px, int py)
{
    int x1 = COERCE(T_RAW2LV_X(g->rx), 0, g->lv_w);
    int x2 = COERCE(T_RAW2LV_X(g->rx + g->rw), 0, g->lv_w);
    int ns = (x2 - x1 + 3) / 4;
    int y = py & ~1;
    int yr = T_LV2RAW_Y(y) | 1;
    int col = px / 4 - x1 / 4;
    int x, xr, c;
    const struct raw_pixblock * p;
    if (yr <= g->ry || yr >= g->ry + g->rh)
    {
        return 0;
    }
    if (col < 0 || col >= ns)
    {
        return 0;
    }
    x = x1 + 4 * col;
    xr = T_LV2RAW_X(x) & ~1;
    p = (const struct raw_pixblock *) (raw_buffer + yr * g->raw_pitch + (xr / 8) * 14);
    c = p->a;
    return gamma[COERCE(c - g->black, 0, g->white - g->black) >> div];
}

#define GUARD 4096
static uint8_t * lv_mem;
static int lv_bytes;
static uint8_t * lv_new(const struct lean_geom * g, int fill)
{
    lv_bytes = g->lv_pitch * g->lv_h;
    lv_mem = malloc(lv_bytes + 2 * GUARD);
    memset(lv_mem, 0xA5, lv_bytes + 2 * GUARD);
    memset(lv_mem + GUARD, fill, lv_bytes);
    return lv_mem + GUARD;
}
static int guards_ok(void)
{
    for (int i = 0; i < GUARD; i++)
    {
        if (lv_mem[i] != 0xA5 || lv_mem[GUARD + lv_bytes + i] != 0xA5)
        {
            return 0;
        }
    }
    return 1;
}

static uint32_t rnd_state = 12345;
static uint32_t rnd(void)
{
    rnd_state = rnd_state * 1664525u + 1013904223u;
    return rnd_state >> 8;
}

/* a raw frame: pixel `a` of every 8-pixel block gets a value between black - 50 and white + 50 (the rest random) */
static uint8_t * raw_new(const struct lean_geom * g, int seed)
{
    int bytes = g->raw_pitch * g->raw_h;
    uint8_t * raw = malloc(bytes + 64);
    rnd_state = (uint32_t) seed;
    for (int i = 0; i < bytes + 64; i++)
    {
        raw[i] = (uint8_t) rnd();
    }
    for (int y = 0; y < g->raw_h; y++)
    {
        for (int b = 0; b < g->raw_pitch / 14; b++)
        {
            struct raw_pixblock * p = (struct raw_pixblock *) (raw + y * g->raw_pitch + b * 14);
            int span = g->white - g->black + 100;
            int v = g->black - 50 + (int) (rnd() % (uint32_t) span);
            /* a ramp across the frame in half of the rows, so that every tone is met */
            if (y & 2)
            {
                v = g->black + (int) ((int64_t) (g->white - g->black) * b / (g->raw_pitch / 14));
            }
            p->a = (unsigned int) COERCE(v, 0, 16383);
        }
    }
    return raw;
}

/* lean_draw against the per-pixel definition; returns the largest tone difference, -1 on any other difference */
static int against_def(const struct lean_geom * g, const uint8_t * raw, const uint8_t * lv, int from_line, int to_line)
{
    uint8_t gamma[1024];
    int div, worst = 0;
    tree_gamma(gamma, g->black, g->white, &div);
    for (int py = from_line; py < to_line; py++)
    {
        for (int px = 0; px < g->lv_w; px++)
        {
            int want = pixel_def(g, raw, gamma, div, px, py);
            const uint8_t * p = lv + py * g->lv_pitch + px * 2;
            int d = (int) p[1] - want;
            if (p[0] != 0)
            {
                printf("      chroma %d at (%d, %d)\n", p[0], px, py);
                return -1;
            }
            if (d < 0)
            {
                d = -d;
            }
            if (d > worst)
            {
                worst = d;
            }
        }
    }
    return worst;
}

static void geom_case(const char * name, struct lean_geom g, int same_as_tree)
{
    static struct lean_state st;
    uint8_t * raw = raw_new(&g, 777);
    uint8_t * lv, * ref;
    int drawn, worst, y_from = (g.y1 < 0 ? 0 : g.y1) & ~1, y_to;
    char what[200];
    memset(&st, 0, sizeof(st));
    printf("geometry: %s\n", name);

    /* first picture into a buffer full of 0x77: the bars must come out black */
    lv = lv_new(&g, 0x77);
    drawn = lean_draw(&st, &g, raw, lv);
    /* pairs of lines from y_from on, a pair begun below y2 is drawn whole, none goes past the buffer */
    y_to = y_from;
    while (y_to < g.y2 && y_to + 1 < g.lv_h)
    {
        y_to += 2;
    }
    printf("   %d samples drawn, columns %d .. %d, %d a line, lines %d .. %d, tone table made %d time(s)\n",
           drawn, st.x1, st.x2, st.ns, y_from, y_to - 1, (int) st.tables);
    expect(drawn > 0, "the first picture is drawn");
    expect(guards_ok(), "first picture: nothing written outside the screen buffer");
    worst = against_def(&g, raw, lv, y_from, y_to);
    snprintf(what, sizeof(what), "first picture is the per-pixel definition, tone within 2 (largest difference %d)", worst);
    expect(worst >= 0 && worst <= 2, what);
    {
        /* lines the picture does not own keep what they had */
        int kept = 1;
        for (int py = 0; py < g.lv_h; py++)
        {
            if (py >= y_from && py < y_to)
            {
                continue;
            }
            for (int i = 0; i < g.lv_pitch; i++)
            {
                if (lv[py * g.lv_pitch + i] != 0x77)
                {
                    kept = 0;
                }
            }
        }
        expect(kept, "lines outside y1 .. y2 are left alone");
    }

    if (same_as_tree)
    {
        int diff = 0, big = 0, skipped = 0;
        ref = malloc(lv_bytes + 64);
        memset(ref, 0, lv_bytes + 64);
        tree_draw(&g, raw, ref);
        for (int py = y_from; py < y_to; py++)
        {
            int yr_own = (((py * g.sy) >> 10) + g.ty) | 1;
            /* two places where the tree's routine blanks what it has just drawn, and this one does not:
               an odd line whose own raw row is outside the frame (its pair's upper line is inside), and the
               last 8 bytes of an odd line when the picture's last column is not on a 4-pixel boundary */
            if ((py & 1) && (yr_own <= g.ry || yr_own >= g.ry + g.rh))
            {
                skipped += g.lv_pitch;
                continue;
            }
            for (int i = 0; i < g.lv_pitch; i++)
            {
                if ((py & 1) && (st.x2 & 3) && i >= ((2 * st.x2) / 8) * 8)
                {
                    skipped++;
                    continue;
                }
                int d = (int) lv[py * g.lv_pitch + i] - (int) ref[py * g.lv_pitch + i];
                if (d < 0)
                {
                    d = -d;
                }
                if (d)
                {
                    diff++;
                }
                if (d > big)
                {
                    big = d;
                }
            }
        }
        snprintf(what, sizeof(what), "first picture against the tree's routine on a black buffer: %d bytes differ, by at most %d (2 allowed); %d bytes the tree blanks not compared", diff, big, skipped);
        printf("   %s\n", what);
        expect(big <= 2, what);
        free(ref);
    }

    /* pictures 2 .. 16: the bars are not written (scribble on one and see it stay); the samples are */
    {
        uint8_t * raw2 = raw_new(&g, 4242);
        int bar_line = -1, bar_kept, w2;
        for (int py = y_from; py < y_to; py += 2)
        {
            int yr = (((py * g.sy) >> 10) + g.ty) | 1;
            if (yr <= g.ry || yr >= g.ry + g.rh)
            {
                bar_line = py;
                break;
            }
        }
        if (bar_line >= 0)
        {
            lv[bar_line * g.lv_pitch + 8] = 0x5A;
        }
        drawn = lean_draw(&st, &g, raw2, lv);
        expect(drawn > 0 && guards_ok(), "second picture: drawn, nothing outside the buffer");
        bar_kept = bar_line < 0 || lv[bar_line * g.lv_pitch + 8] == 0x5A;
        expect(bar_kept, "second picture leaves the bars alone");
        if (bar_line >= 0)
        {
            lv[bar_line * g.lv_pitch + 8] = 0;
        }
        w2 = against_def(&g, raw2, lv, y_from, y_to);
        snprintf(what, sizeof(what), "second picture (another frame) is the per-pixel definition (largest difference %d)", w2);
        expect(w2 >= 0 && w2 <= 2, what);
        expect(st.tables == 1, "the tone table was made once for both pictures");
        /* 14 more, then the 17th writes the bars again */
        if (bar_line >= 0)
        {
            for (int k = 0; k < 14; k++)
            {
                lean_draw(&st, &g, raw2, lv);
            }
            lv[bar_line * g.lv_pitch + 8] = 0x5A;
            lean_draw(&st, &g, raw2, lv);
            expect(lv[bar_line * g.lv_pitch + 8] == 0, "the 17th picture writes the bars again");
        }
        /* other levels: a new table */
        {
            struct lean_geom g2 = g;
            g2.black += 16;
            lean_draw(&st, &g2, raw2, lv);
            expect(st.tables == 2 && guards_ok(), "another black level: the table is made anew");
        }
        free(raw2);
    }
    free(lv_mem);
    free(raw);
}

int main(void)
{
    /* ---- frames and memory blocks ---- */
    printf("pair24:\n");
    expect(pair24_blocks(0x42000620, 0x42000620 + 6400000) == (1u << 1), "a frame at 0x42000620 lies in block 1 only");
    expect(pair24_blocks(0x02000620, 0x02000620 + 6400000) == (1u << 1), "... and so does its cached address");
    expect(pair24_blocks(0x5bbc4100, 0x5bbc4100 + 6400000) == ((1u << 13) | (1u << 14)), "a frame at 0x5bbc4100 lies in blocks 13 and 14");
    expect(pair24_blocks(0x5d800340, 0x5d800340 + 6400000) == (1u << 14), "a frame at 0x5d800340 lies in block 14");
    expect(pair24_blocks(0x5e3c4340, 0x5e3c4340 + 6400000) == (1u << 15), "a frame at 0x5e3c4340 lies in block 15");
    expect(pair24_blocks(0x1000, 0x1000) == 0 && pair24_blocks(0x2000, 0x1000) == 0, "an empty stretch lies nowhere");
    expect(pair24_blocks(0x5ff00000, 0x60100000) == 0xFFFF, "a stretch across the end of the memory counts as everywhere");
    /* version 24.3: the score of a free frame memory as the place of the next capture */
    {
        uint32_t f = 7300 * 1024;
        uint32_t b1 = pair24_blocks(0x42000080, 0x42000080 + f), b2 = pair24_blocks(0x5b000080, 0x5b000080 + f);
        expect(spread24_score(pair24_blocks(0x5e3c4080, 0x5e3c4080 + f), b1, b2) == 0, "24.3: a memory in block 15 after captures in blocks 1 and 13: score 0");
        expect(spread24_score(pair24_blocks(0x5bbc4080, 0x5bbc4080 + f), b1, b2) == 1, "24.3: one in blocks 13 + 14 shares a block with the capture two before: score 1");
        expect(spread24_score(pair24_blocks(0x42bc4080, 0x42bc4080 + f), b1, b2) == 2, "24.3: one in block 1 shares a block with the capture before: score 2");
        expect(spread24_score(pair24_blocks(0x437880c0, 0x437880c0 + f), b1, b1) == 3, "24.3: ... with both: score 3");
        expect(spread24_score(pair24_blocks(0x593c4080, 0x593c4080 + f), 0, 0) == 0, "24.3: the first capture of a clip: score 0");
        expect(spread24_score(pair24_blocks(0x193c4080, 0x193c4080 + f), pair24_blocks(0x593c4080, 0x593c4080 + f), 0) == 2,
            "24.3: the cached and the uncached address of a memory are the same block");
    }
    {
        /* the other task writes the frame at 0x5b000340 (block 13) */
        uint32_t lo[8] = { 0x5bbc4100, 0x5d800340, 0x42000620, 0x5e3c4340, 0x42bc4340, 0x5b008280, 0x5c788000, 0x42000000 };
        uint32_t hi[8];
        for (int i = 0; i < 8; i++)
        {
            hi[i] = lo[i] + 6400000;
        }
        expect(pair24_choose(lo, hi, 8, 0x5b000340, 0x5b000340 + 6400000) == 1, "the oldest shares block 13: the second (block 14) is taken");
        expect(pair24_choose(lo, hi, 8, 0x42000620, 0x42000620 + 6400000) == 0, "the oldest shares nothing with a write in block 1: it is taken");
        expect(pair24_choose(lo, hi, 8, 0, 0) == 0, "the other task is not writing: the oldest is taken");
        expect(pair24_choose(lo, hi, 1, 0x5b000340, 0x5b000340 + 6400000) == 0, "one frame waits: it is taken");
        expect(pair24_choose(lo, hi, 0, 0x5b000340, 0x5b000340 + 6400000) == 0, "none waits: 0");
        {
            /* version 24.4: pair24_choose2 (the other task's blocks and the blocks being filled as masks).
               The waiting frames lie in blocks 13+14, 14, 1, 15, 1, 13, 14, 1 */
            uint32_t b13 = pair24_blocks(0x5b000340, 0x5b000340 + 6400000), b1 = pair24_blocks(0x42000620, 0x42000620 + 6400000);
            uint32_t b14 = pair24_blocks(0x5d800340, 0x5d800340 + 6400000), b15 = pair24_blocks(0x5e3c4340, 0x5e3c4340 + 6400000);
            int same = 1;
            for (int n = 0; n <= 8; n++)
            {
                same &= pair24_choose2(lo, hi, n, b13, 0) == pair24_choose(lo, hi, n, 0x5b000340, 0x5b000340 + 6400000);
                same &= pair24_choose2(lo, hi, n, b1, 0) == pair24_choose(lo, hi, n, 0x42000620, 0x42000620 + 6400000);
                same &= pair24_choose2(lo, hi, n, 0, 0) == 0;
            }
            expect(same, "24.4: with no block being filled the answer is pair24_choose's, for 0 to 8 waiting frames");
            expect(pair24_choose2(lo, hi, 8, b13, b14) == 2, "24.4: the other writes from block 13, block 14 is being filled: the third (block 1) is taken");
            expect(pair24_choose2(lo, hi, 8, b13, b14 | b1) == 3, "24.4: ... blocks 14 and 1 being filled: the fourth (block 15)");
            expect(pair24_choose2(lo, hi, 8, b13, b14 | b1 | b15) == 1,
                "24.4: every frame outside the other's block lies in one being filled: the first outside the other's is taken");
            expect(pair24_choose2(lo, hi, 8, 0, b13) == 1, "24.4: the other task is not writing, the oldest lies in the block being filled: the second");
            expect(pair24_choose2(lo, hi, 8, 0, b1) == 0, "24.4: ... the oldest lies elsewhere: it is taken");
            expect(pair24_choose2(lo, hi, 1, 0, b13) == 0 && pair24_choose2(lo, hi, 1, b13, b14) == 0, "24.4: one frame waits: it is taken");
            expect(pair24_choose2(lo, hi, 3, b13 | b14 | b1, 0) == 0, "24.4: all three in the other's blocks: the oldest");
            expect(pair24_choose2(lo, hi, 8, b14, b13) == 2, "24.4: the oldest in the other's block and in the one being filled: the first in neither");
        }
        {
            uint32_t l2[8], h2[8];
            for (int i = 0; i < 8; i++)
            {
                l2[i] = 0x5b000340 + i * 0x1000;
                h2[i] = l2[i] + 0x800;
            }
            l2[7] = 0x42000000;
            h2[7] = 0x42000800;
            expect(pair24_choose(l2, h2, 8, 0x5b000340, 0x5b000340 + 6400000) == 0, "the first six all share the block: the oldest is taken (the eighth is not looked at)");
            l2[5] = 0x42000000;
            h2[5] = 0x42000800;
            expect(pair24_choose(l2, h2, 8, 0x5b000340, 0x5b000340 + 6400000) == 5, "the sixth is the first elsewhere: it is taken");
        }
    }
    {
        int q[7] = { 10, 11, 12, 13, 14, 15, 16 };
        int want1[7] = { 10, 11, 14, 12, 13, 15, 16 };
        pair24_to_front(q, 7, 2, 2);            /* head at 2: 12 13 14 -> 14 12 13 */
        expect(memcmp(q, want1, sizeof(q)) == 0, "to the front, inside the array");
        pair24_to_front(q, 7, 5, 4);
        /* ring order from 5: 15 16 10 11 14 12 13; the one 4 places after the head is 14 (index 2):
           14 15 16 10 11 12 13 -> array index 5: 14, 6: 15, 0: 16, 1: 10, 2: 11, 3: 12, 4: 13 */
        {
            int want3[7] = { 16, 10, 11, 12, 13, 14, 15 };
            expect(memcmp(q, want3, sizeof(q)) == 0, "to the front, across the end of the array");
        }
        pair24_to_front(q, 7, 3, 0);
        {
            int want4[7] = { 16, 10, 11, 12, 13, 14, 15 };
            expect(memcmp(q, want4, sizeof(q)) == 0, "the head itself: nothing moves");
        }
    }

    /* ---- the logarithm and the tone table ---- */
    printf("tone:\n");
    {
        double worst = 0;
        for (uint32_t v = 1; v < 70000; v += (v < 20000 ? 1 : 97))
        {
            double d = log2((double) v) * 65536.0 - (double) lean_log2_q16(v);
            if (d < 0)
            {
                d = -d;
            }
            if (d > worst)
            {
                worst = d;
            }
        }
        printf("   log2 * 65536: largest error %.2f\n", worst);
        expect(worst < 2.0, "the integer logarithm is within 2 / 65536");
    }
    {
        static const int lv[][2] = { { 2048, 15000 }, { 2047, 16383 }, { 511, 3800 }, { 512, 4095 }, { 127, 1000 }, { 0, 16383 }, { 64, 1023 }, { 1023, 2047 } };
        for (unsigned k = 0; k < sizeof(lv) / sizeof(lv[0]); k++)
        {
            static struct lean_state st;
            uint8_t ref[1024];
            int div, worst = 0, n = 0;
            char what[160];
            memset(&st, 0, sizeof(st));
            lean_tone_make(&st, lv[k][0], lv[k][1]);
            tree_gamma(ref, lv[k][0], lv[k][1], &div);
            for (int i = 0; i <= ((lv[k][1] - lv[k][0]) >> div); i++)
            {
                int d = (int) st.tone[i] - (int) ref[i];
                if (d < 0)
                {
                    d = -d;
                }
                if (d)
                {
                    n++;
                }
                if (d > worst)
                {
                    worst = d;
                }
            }
            snprintf(what, sizeof(what), "black %d white %d: shift %d (tree %d), %d of the table's values differ, by at most %d",
                     lv[k][0], lv[k][1], st.div, div, n, worst);
            printf("   %s\n", what);
            expect(st.div == div && worst <= 2, what);
        }
    }

    /* ---- pictures ---- */
    {
        struct lean_geom g;
        memset(&g, 0, sizeof(g));
        g.lv_w = 720; g.lv_h = 480; g.lv_pitch = 1440;
        g.raw_pitch = 7000; g.raw_h = 2220;
        g.black = 511; g.white = 3800;
        /* the test's frame: 3840 x 2160 at (80, 30) of 4000 x 2220; the tree's numbers for it (raw_set_preview_rect
           with the info bars, raw_force_aspect_ratio): sx = sy = 5474, tx = 75, ty = 30 - ((38 * 5474) >> 10) */
        g.rx = 80; g.ry = 30; g.rw = 3840; g.rh = 2160;
        g.sx = 5474; g.sy = 5474; g.tx = 75; g.ty = 30 - ((38 * 5474) >> 10);
        g.y1 = 0; g.y2 = 480;
        geom_case("UHD frame on the camera's screen (the test's)", g, 1);
        {
            struct lean_geom h = g;
            h.black = 2047; h.white = 15000;
            geom_case("the same with 14-bit levels", h, 1);
        }
        {
            struct lean_geom h = g;
            h.y1 = 37; h.y2 = 443;
            geom_case("lines 37 .. 442 only (odd first line)", h, 0);
        }
        {
            /* a narrow frame: bars left and right, columns not on a 4-pixel boundary */
            struct lean_geom h = g;
            h.rx = 560; h.rw = 2880; h.sx = 4608; h.sy = 4608;
            h.tx = 560 - ((41 * 4608) >> 10); h.ty = 30 - ((0 * 4608) >> 10);
            geom_case("4:3 frame, bars at the sides, first column 41", h, 0);
        }
        {
            struct lean_geom h = g;
            h.lv_h = 481; h.y2 = 481;
            geom_case("an odd number of screen lines", h, 0);
        }
        /* refused geometries: nothing written */
        {
            static struct lean_state st;
            uint8_t * raw = raw_new(&g, 1);
            uint8_t * lv = lv_new(&g, 0x33);
            struct lean_geom h;
            int touched = 0;
            memset(&st, 0, sizeof(st));
            h = g; h.sx = 0;
            expect(lean_draw(&st, &h, raw, lv) == 0, "sx = 0 is refused");
            h = g; h.lv_pitch = 1436;
            expect(lean_draw(&st, &h, raw, lv) == 0, "a pitch not divisible by 8 is refused");
            h = g; h.lv_w = 1920; h.lv_pitch = 3840; h.sx = 2048; h.tx = 80;
            expect(lean_draw(&st, &h, raw, lv) == 0, "more than 192 samples a line is refused");
            h = g; h.white = h.black;
            expect(lean_draw(&st, &h, raw, lv) == 0, "white = black is refused");
            expect(lean_draw(&st, &g, raw + 1, lv) == 0, "an odd raw address is refused");
            expect(lean_draw(&st, &g, raw, lv + 2) == 0, "a screen address not divisible by 4 is refused");
            h = g; h.rw = 0;
            expect(lean_draw(&st, &h, raw, lv) == 0, "an empty frame is refused");
            for (int i = 0; i < lv_bytes; i++)
            {
                if (lv[i] != 0x33)
                {
                    touched = 1;
                }
            }
            expect(!touched && guards_ok(), "a refused picture writes nothing");
            free(lv_mem);
            free(raw);
        }
    }

    printf("\n%d checks ok, %d FAILED\n", oks, fails);
    return fails ? 1 : 0;
}
