/* lean_view.h - version 24 of the UHD test (mlv_lite.c). Two things that are worked out without any camera call, so
 * that the very same source is compiled into the recorder and into the PC test (tools/pc_test_lean.c).
 *
 * 1. Which of the waiting frames a card's writing task takes (pair24_...).
 *    Camera, 2026-12-05 23:29 and 23:31 (version 23, readings of the two card DMA channels): whenever both
 *    channels read from the same 32 MB block of memory the pair was not once in its fast state (0 pct of 304 ms,
 *    three different blocks), against 64 pct of 824 ms when they read from different blocks: 144.6 against
 *    172.0 KiB/ms while both moved. So a task that finds the oldest waiting frame in a block the other task's
 *    running write call reads from takes the next waiting frame that is not in such a block.
 *
 * 2. The lean live picture (lean_...): one green sample for 4 x 2 screen pixels, grey: the picture of the tree's
 *    plain routine (raw.c, raw_preview_fast_work, "gray ultra fast"), sample for sample; the tone differs by at
 *    most 2 of 255 (the logarithm).
 *    What the camera draws today is the tree's other, "cached" engine (the user's settings: raw.framed-preview-engine
 *    = 1; grey, quarter resolution while recording; raw.c, draw_preview_ultrafast): a sample for 4 x 1 screen
 *    pixels, so about 72,700 a picture, each read through the cache from a different cache line (samples are about
 *    37 bytes apart, a line is 32: 2.3 MB fetched for 0.14 MB used), their places read from a table of 291 KB,
 *    one 64-bit store each. Camera, 2026-12-05: 53.5 ms a picture, 5.2 a second, the two cards at 54 + 54 KiB/ms
 *    meanwhile (94 + 94 without it), the pair 130 MiB/s against 145-147.
 *    The lean one:
 *      - half the samples (36,540 for the test's frame), each one 16-bit read through the uncached address the
 *        caller gives (nothing fetched that is not used, the data cache left alone);
 *      - their places from a table of 180 numbers (one line's), the tone table (1024 values) made once, with
 *        integer arithmetic (the plain routine makes it anew for every picture with 2048 calls of a floating-point
 *        logarithm, on a processor that has no floating point), no memory asked for;
 *      - the black bars around the picture are written with the first picture and every 16th.
 */
#ifndef _lean_view_h_
#define _lean_view_h_

#define PAIR24_LOOK     6               /* waiting frames a writing task looks at */
#define PAIR24_SHIFT    25              /* blocks of 32 MB */

/* the 32 MB blocks a stretch of memory lies in: one bit a block of the 512 MB (the cached and the uncached
   address of a byte give the same bit); lo = first byte, hi = the byte after the last */
static uint32_t pair24_blocks(uint32_t lo, uint32_t hi)
{
    uint32_t a, b, m = 0;
    if (hi <= lo)
    {
        return 0;
    }
    a = (lo & 0x1FFFFFFF) >> PAIR24_SHIFT;
    b = ((hi - 1) & 0x1FFFFFFF) >> PAIR24_SHIFT;
    if (b < a)
    {
        return 0xFFFF;                  /* across the end of the 512 MB: cannot be; counts as every block */
    }
    for (uint32_t i = a; i <= b; i++)
    {
        m |= 1u << i;
    }
    return m;
}

/* version 24.3: a free frame memory as the place of the next capture, by the 32 MB blocks it lies in (m) and those
   of the memories the two captures before it were given: 0 it shares none with them, 1 one with the capture two
   before only, 2 one with the capture before, 3 with both. The cards write frames in the order they were
   captured, one each, so two frames captured one after the other are read at the same time. */
static int spread24_score(uint32_t m, uint32_t before1, uint32_t before2)
{
    return ((m & before1) ? 2 : 0) + ((m & before2) ? 1 : 0);
}

/* n waiting frames, the oldest first (lo[i], hi[i]: the memory of each); the other task's running write call
   reads other_lo .. other_hi (other_hi = 0: it is not in one). Which one to take: 0 = the oldest, or the first
   of the first PAIR24_LOOK that shares no block with the other task's; 0 when every one of them shares one */
static int pair24_choose(const uint32_t * lo, const uint32_t * hi, int n, uint32_t other_lo, uint32_t other_hi)
{
    uint32_t om = pair24_blocks(other_lo, other_hi);
    if (!om)
    {
        return 0;
    }
    for (int i = 0; i < n && i < PAIR24_LOOK; i++)
    {
        if (!(pair24_blocks(lo[i], hi[i]) & om))
        {
            return i;
        }
    }
    return 0;
}

/* version 24.4: as pair24_choose, with the 32 MB blocks to stay out of given as two masks: om the blocks the
   other task's running write call reads (0: it is not in one), fm the blocks the compressing task is filling
   (0: none, or not asked for). The first of the n frames that lies in neither; if there is none, the first that
   lies outside om; else 0 (the oldest). With fm = 0 the answer is pair24_choose's. */
static int pair24_choose2(const uint32_t * lo, const uint32_t * hi, int n, uint32_t om, uint32_t fm)
{
    int second = -1;
    for (int i = 0; i < n && i < PAIR24_LOOK; i++)
    {
        uint32_t m = pair24_blocks(lo[i], hi[i]);
        if (m & om)
        {
            continue;
        }
        if (!(m & fm))
        {
            return i;
        }
        if (second < 0)
        {
            second = i;
        }
    }
    return second > 0 ? second : 0;
}

/* a queue kept in q[0 .. size - 1] as a ring: the entry k places after `head` comes to `head`, the k entries
   that were before it move one place back and keep their order */
static void pair24_to_front(int * q, int size, int head, int k)
{
    int at = (head + k) % size;
    int taken = q[at];
    while (at != head)
    {
        int before = at ? at - 1 : size - 1;
        q[at] = q[before];
        at = before;
    }
    q[head] = taken;
}

/* ---- the lean live picture ---- */

struct lean_geom
{
    int lv_w, lv_h, lv_pitch;           /* the screen buffer (YUV 4:2:2): pixels a line, lines, bytes a line */
    int sx, sy, tx, ty;                 /* screen to raw: raw = ((screen * s) >> 10) + t  (vram.h, lv2raw) */
    int y1, y2;                         /* screen lines to draw: y1 .. y2 - 1 */
    int rx, ry, rw, rh;                 /* the recorded part of the raw frame, raw pixels */
    int raw_pitch, raw_h;               /* bytes a raw row (14 bits a pixel: 8 pixels in 14 bytes), rows */
    int black, white;
};

#define LEAN_SAMPLES    192             /* the most samples a line (720 pixels: 180) */
#define LEAN_BARS       16              /* the black bars: with every picture number divisible by this */

struct lean_state
{
    int tone_ok;                        /* tone[] is made for tone_black / tone_white */
    int tone_black, tone_white, div;
    int geom_ok;                        /* xoff[] and the numbers below are made for `last` and `last_lv` */
    struct lean_geom last;
    const void * last_lv;
    int x1, x2, ns, w0;                 /* screen columns of the picture, samples a line, first 32-bit word of a line */
    uint32_t pictures;                  /* drawn since geom_ok */
    uint32_t tables;                    /* tone tables made (for the log) */
    uint8_t tone[1024];
    uint16_t xoff[LEAN_SAMPLES];        /* where in a raw row each sample's 8-pixel block begins, bytes */
};

/* log2(v) * 65536, rounded down a little (each of the 16 fraction bits is exact or one too low); v >= 1 */
static uint32_t lean_log2_q16(uint32_t v)
{
    uint32_t n = 0, y, r;
    if (v < 1)
    {
        v = 1;
    }
    if (v > 0x3FFFFFFF)
    {
        v = 0x3FFFFFFF;
    }
    while ((v >> n) > 1)
    {
        n++;
    }
    y = v << (30 - n);                  /* 1.0 <= y < 2.0, 30 fraction bits */
    r = n << 16;
    for (int b = 15; b >= 0; b--)
    {
        uint64_t q = (uint64_t) y * y;  /* 1.0 <= q < 4.0, 60 fraction bits */
        uint32_t hi = (uint32_t) (q >> 32), lo = (uint32_t) q;
        y = (hi << 2) | (lo >> 30);     /* q >> 30, without a 64-bit shift */
        if (y >= 0x80000000u)
        {
            r |= 1u << b;
            y >>= 1;
        }
    }
    return r;
}

/* the tree's table (raw.c, raw_preview_fast_work): for a value v above black, of white - black,
   g = (log2(v) - log2(white - black) + 10, kept in 0 .. 10) * 255 / 10, tone = g * g / 255; index = v >> div */
static void lean_tone_make(struct lean_state * st, int black, int white)
{
    int range = white - black, div = 0;
    uint32_t lmax;
    if (range < 1)
    {
        range = 1;
    }
    while ((range >> div) >= 1024)
    {
        div++;
    }
    lmax = lean_log2_q16((uint32_t) range);
    for (int i = 0; i < 1024; i++)
    {
        int v = i << div;
        int32_t e;
        uint32_t g;
        if (v < 1)
        {
            v = 1;
        }
        if (v > range)
        {
            v = range;
        }
        e = (int32_t) lean_log2_q16((uint32_t) v) - (int32_t) lmax + (10 << 16);
        if (e < 0)
        {
            e = 0;
        }
        if (e > (10 << 16))
        {
            e = 10 << 16;
        }
        g = ((uint32_t) e * 255u) / (10u << 16);
        st->tone[i] = (uint8_t) (g * g / 255u);
    }
    st->div = div;
    st->tone_black = black;
    st->tone_white = white;
    st->tone_ok = 1;
    st->tables++;
}

static int lean_same_geom(const struct lean_geom * a, const struct lean_geom * b)
{
    return a->lv_w == b->lv_w && a->lv_h == b->lv_h && a->lv_pitch == b->lv_pitch
        && a->sx == b->sx && a->sy == b->sy && a->tx == b->tx && a->ty == b->ty
        && a->y1 == b->y1 && a->y2 == b->y2
        && a->rx == b->rx && a->ry == b->ry && a->rw == b->rw && a->rh == b->rh
        && a->raw_pitch == b->raw_pitch && a->raw_h == b->raw_h;
}

static void lean_zero(uint32_t * p, int words)
{
    for (int i = 0; i < words; i++)
    {
        p[i] = 0;
    }
}

/* One picture. raw: the raw frame (an even address; the caller gives the uncached one); lv: the screen buffer
   (an address divisible by 4). Returns the samples drawn; 0: nothing was written (a geometry this does not take:
   the caller draws the tree's picture). Nothing is written outside lv[0 .. lv_pitch * lv_h - 1]. */
static int lean_draw(struct lean_state * st, const struct lean_geom * g, const uint8_t * raw, uint8_t * lv)
{
    int pitch = g->lv_pitch, words = pitch / 4;
    int bars, drawn = 0, range, div, black;
    if (g->sx <= 0 || g->sy <= 0 || g->lv_w <= 0 || g->lv_h <= 1 || pitch < g->lv_w * 2 || (pitch & 7)
        || g->raw_pitch < 16 || (g->raw_pitch & 1) || g->raw_h <= 0 || g->rw <= 0 || g->rh <= 0
        || ((uintptr_t) raw & 1) || ((uintptr_t) lv & 3) || g->white <= g->black)
    {
        return 0;
    }
    if (!st->geom_ok || st->last_lv != (const void *) lv || !lean_same_geom(&st->last, g))
    {
        /* the picture's columns as the tree works them out (vram.h, RAW2LV_X) */
        int x1 = (g->rx * 1024) / g->sx - (g->tx * 1024) / g->sx;
        int x2 = ((g->rx + g->rw) * 1024) / g->sx - (g->tx * 1024) / g->sx;
        int ns;
        st->geom_ok = 0;
        if (x1 < 0) x1 = 0;
        if (x1 > g->lv_w) x1 = g->lv_w;
        if (x2 < 0) x2 = 0;
        if (x2 > g->lv_w) x2 = g->lv_w;
        if (x2 <= x1)
        {
            return 0;
        }
        ns = (x2 - x1 + 3) / 4;
        /* a sample fills the 8 bytes (4 pixels) its column lies in: the last one must end inside the line */
        if (ns > LEAN_SAMPLES || (x1 / 4 + ns) * 8 > pitch)
        {
            return 0;
        }
        for (int i = 0; i < ns; i++)
        {
            int x = x1 + 4 * i;
            int xr = (((x * g->sx) >> 10) + g->tx) & ~1;
            int off;
            if (xr < 0)
            {
                xr = 0;
            }
            off = (xr / 8) * 14;
            if (off + 2 > g->raw_pitch)
            {
                off = ((g->raw_pitch - 2) / 14) * 14;
            }
            st->xoff[i] = (uint16_t) off;
        }
        st->x1 = x1;
        st->x2 = x2;
        st->ns = ns;
        st->w0 = (x1 / 4) * 2;
        st->last = *g;
        st->last_lv = (const void *) lv;
        st->pictures = 0;
        st->geom_ok = 1;
    }
    if (!st->tone_ok || st->tone_black != g->black || st->tone_white != g->white)
    {
        lean_tone_make(st, g->black, g->white);
    }
    bars = (st->pictures % LEAN_BARS) == 0;
    st->pictures++;
    range = g->white - g->black;
    div = st->div;
    black = g->black;

    for (int y = (g->y1 < 0 ? 0 : g->y1) & ~1; y < g->y2 && y + 1 < g->lv_h; y += 2)
    {
        uint32_t * l0 = (uint32_t *) (lv + y * pitch);
        uint32_t * l1 = (uint32_t *) (lv + (y + 1) * pitch);
        int yr = (((y * g->sy) >> 10) + g->ty) | 1;
        const uint8_t * row;
        if (yr <= g->ry || yr >= g->ry + g->rh || yr < 0 || yr >= g->raw_h)
        {
            if (bars)
            {
                lean_zero(l0, words);
                lean_zero(l1, words);
            }
            continue;
        }
        if (bars)
        {
            int end = st->w0 + 2 * st->ns;
            lean_zero(l0, st->w0);
            lean_zero(l1, st->w0);
            lean_zero(l0 + end, words - end);
            lean_zero(l1 + end, words - end);
        }
        row = raw + yr * g->raw_pitch;
        l0 += st->w0;
        l1 += st->w0;
        for (int i = 0; i < st->ns; i++)
        {
            int v = (int) (*(const uint16_t *) (row + st->xoff[i]) >> 2) - black;
            uint32_t w;
            if (v < 0)
            {
                v = 0;
            }
            if (v > range)
            {
                v = range;
            }
            w = (uint32_t) st->tone[v >> div] * 0x01000100u;
            l0[2 * i] = w;
            l0[2 * i + 1] = w;
            l1[2 * i] = w;
            l1[2 * i + 1] = w;
        }
        drawn += st->ns;
    }
    return drawn;
}

#endif
