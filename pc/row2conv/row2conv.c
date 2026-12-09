/* row2conv - the UHD test's clips (5D3, Magic Lantern with uhd32 / mlv_lite of this project) -> an ordinary lossless MLV.
 *
 * A frame of these clips is not an ordinary lossless MLV frame: its JPEG (Canon's encoder, predictor 1, 2 components of
 * 1920) holds only the top 2096 of the 3840 x 2160 rows; the last 64 rows were written by the capture channel straight
 * into the frame memory, 14-bit packed, as whole rows of the raw frame, and lie in the VIDF block's frame space behind a
 * "ROW2" tag (rows_copy.h, version 10 and later; layout as docs/patches/2026-12-04-uhd32-v11/tools/mlv_frame.py reads it).
 * MLV App and other tools cannot read that. This program puts each frame together (JPEG rows + raw rows), encodes the
 * whole 3840 x 2160 frame anew as one lossless JPEG in the layout of Canon's encoder (the layout of every lossless MLV
 * of Magic Lantern: SOF3, 14 bit, lines of 1920 x 2 components, predictor 1, a Huffman table per component, codes of
 * 16 bits at most), decodes it again and compares every pixel, and writes one .MLV with all frames in frame-number order.
 * The header blocks (RAWI, RAWC, IDNT, EXPO, LENS, RTCI, WBAL, VERS, DISO) are copied from the first part unchanged.
 * (Magic Lantern's lj92.c could not be used: its decoder takes one Huffman table, its encoder one component - with one
 * component the left neighbour has another colour and the frame did not fit its output buffer.)
 *
 * usage: row2conv [options] <out.MLV> <part> [<part> ...]      (parts in any order: .MLV, .M00, .M01, ...)
 *   --fps-23976   write 24000/1001 frames a second into the file header (the camera records 23.974; the user, 2026-12-06:
 *                 23.976 in the editing program is enough - this does it in the file)
 *   --colfix <table.cfx>   correct the 8-column stripes of the fast sensor clock (E103-E105) with the table that
 *                 pc/colfix/colfix.py fit wrote, before the frame is encoded (the check compares the corrected frame);
 *                 ordinary frames (no raw rows) are decoded, corrected and encoded anew too; an INFO block "colfix 1: ..."
 *                 goes into the header (a clip that holds one is not corrected a second time)
 *   --every <N>   only every N-th frame (frame-number order; the sample colfix.py fits on)
 *   --range <A:B> only the frames A..B-1 of the frame-number order
 *   --measure <out.bin> --edges ... [--colfix <table.cfx> --measure-corrected]   the sums of colfix.accumulate of every
 *                 selected frame (E113); with --measure-corrected of the frame corrected by the table (colfix.py fit:
 *                 its check pass in C, 2026-12-08), header word 40 = 1
 *   --colfix <table.cfx> --apply-raw <in.u16> <out.u16>   correct one 3840 x 2160 frame of raw uint16 (PC test)
 * Without --colfix, --every and --range the output is the one of E100, byte for byte.
 * Only reads the parts. Exit 0 when every frame was converted and checked.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include "lj92_dec.h"                   /* the project's decoder (modules/uhd32/lj92_check.h + an output of the lines) */

/* ---- the encoder: Canon's layout (lj92_dec.h, lines 9-14), predictor 1 ---- */
static int clz32(uint32_t x)
{
    int n = 0;
    if (!x) return 32;
    while (!(x & 0x80000000u)) { x <<= 1; n++; }
    return n;
}

static int ssss_slow(int d)
{
    return d ? 32 - clz32((uint32_t) (d < 0 ? -d : d)) : 0;
}

/* 2026-12-08: the size of a difference from a table (|d| < 32768: every difference of 14-bit samples) - clz32 above
   went bit by bit, about 28 steps a sample, twice a frame: more than half of the encoder's time */
static uint8_t ssss_tab[32768];

static void ssss_init(void)
{
    for (int a = 0; a < 32768; a++) ssss_tab[a] = (uint8_t) ssss_slow(a);
}

static int ssss_of(int d)
{
    int a = d < 0 ? -d : d;
    return a < 32768 ? ssss_tab[a] : ssss_slow(d);
}

/* a Huffman table of 16-bit codes at most from counts of the symbols 0..16 (JPEG Annex K.2, K.3, as libjpeg's
   jpeg_gen_optimal_table); bits[1..16], vals[], code / size per symbol */
struct htab { int bits[17]; int vals[17]; int nvals; uint16_t code[17]; uint8_t size[17]; };

static void make_table(const long long * hist, struct htab * t)
{
    long long freq[18];
    int codesize[18], others[18], bits32[40], i, j, k;
    for (i = 0; i < 17; i++) { freq[i] = hist[i]; codesize[i] = 0; others[i] = -1; }
    freq[17] = 1; codesize[17] = 0; others[17] = -1;        /* the reserved symbol: no code of all ones */
    for (;;)
    {
        int c1 = -1, c2 = -1;
        long long v = 0;
        for (i = 0; i < 18; i++) if (freq[i] && (c1 < 0 || freq[i] <= v)) { v = freq[i]; c1 = i; }
        v = 0;
        for (i = 0; i < 18; i++) if (freq[i] && i != c1 && (c2 < 0 || freq[i] <= v)) { v = freq[i]; c2 = i; }
        if (c2 < 0) break;
        freq[c1] += freq[c2];
        freq[c2] = 0;
        codesize[c1]++;
        while (others[c1] >= 0) { c1 = others[c1]; codesize[c1]++; }
        others[c1] = c2;
        codesize[c2]++;
        while (others[c2] >= 0) { c2 = others[c2]; codesize[c2]++; }
    }
    memset(bits32, 0, sizeof(bits32));
    for (i = 0; i < 18; i++) if (codesize[i]) bits32[codesize[i] < 39 ? codesize[i] : 39]++;
    for (i = 39; i > 16; i--)
    {
        while (bits32[i] > 0)
        {
            j = i - 2;
            while (bits32[j] == 0) j--;
            bits32[i] -= 2; bits32[i - 1]++; bits32[j + 1] += 2; bits32[j]--;
        }
    }
    i = 16;
    while (bits32[i] == 0) i--;
    bits32[i]--;                        /* the reserved symbol's code goes */
    memset(t, 0, sizeof(*t));
    for (i = 1; i <= 16; i++) t->bits[i] = bits32[i];
    k = 0;
    for (i = 1; i < 40; i++) for (j = 0; j < 17; j++) if (codesize[j] == i) t->vals[k++] = j;
    t->nvals = k;
    /* the codes (Annex C): in the order of vals, lengths from bits */
    {
        int code = 0, n = 0;
        for (int len = 1; len <= 16; len++)
        {
            for (int c = 0; c < t->bits[len]; c++, n++)
            {
                t->code[t->vals[n]] = (uint16_t) code++;
                t->size[t->vals[n]] = (uint8_t) len;
            }
            code <<= 1;
        }
    }
}

struct bw { uint8_t * p; size_t n, cap; uint64_t acc; int bits; int over; };

static void put_bits(struct bw * b, uint32_t v, int n)
{
    b->acc = (b->acc << n) | (v & ((1u << n) - 1));
    b->bits += n;
    while (b->bits >= 8)
    {
        uint8_t c = (uint8_t) (b->acc >> (b->bits - 8));
        b->bits -= 8;
        if (b->n + 2 > b->cap) { b->over = 1; return; }
        b->p[b->n++] = c;
        if (c == 0xFF) b->p[b->n++] = 0;
    }
}

static void put_byte(struct bw * b, int c)
{
    if (b->n + 1 > b->cap) { b->over = 1; return; }
    b->p[b->n++] = (uint8_t) c;
}

/* the frame (width x height, both even) as Canon's encoder lays it out; returns the bytes, 0 when out was too small */
static size_t encode2(const uint16_t * img, int width, int height, int precision, uint8_t * out, size_t cap)
{
    long long hist[2][17];
    struct htab t[2];
    struct bw b = { out, 0, cap, 0, 0, 0 };
    memset(hist, 0, sizeof(hist));
    for (int y = 0; y < height; y++)
    {
        const uint16_t * row = img + (size_t) y * width, * up = row - width;
        for (int x = 0; x < width; x++)
        {
            int px = x >= 2 ? row[x - 2] : y ? up[x] : 1 << (precision - 1);
            hist[x & 1][ssss_of((int) row[x] - px)]++;
        }
    }
    make_table(hist[0], &t[0]);
    make_table(hist[1], &t[1]);
    put_byte(&b, 0xFF); put_byte(&b, 0xD8);
    {
        /* one DHT segment with both tables (Tc 0, Th 0 and 1) */
        int len = 2 + 2 * 17 + t[0].nvals + t[1].nvals;
        put_byte(&b, 0xFF); put_byte(&b, 0xC4); put_byte(&b, len >> 8); put_byte(&b, len & 0xFF);
        for (int k = 0; k < 2; k++)
        {
            put_byte(&b, k);
            for (int i = 1; i <= 16; i++) put_byte(&b, t[k].bits[i]);
            for (int i = 0; i < t[k].nvals; i++) put_byte(&b, t[k].vals[i]);
        }
    }
    /* SOF3: precision, lines, samples a line (one component), 2 components of 1 x 1 */
    put_byte(&b, 0xFF); put_byte(&b, 0xC3); put_byte(&b, 0); put_byte(&b, 14);
    put_byte(&b, precision); put_byte(&b, height >> 8); put_byte(&b, height & 0xFF);
    put_byte(&b, (width / 2) >> 8); put_byte(&b, (width / 2) & 0xFF); put_byte(&b, 2);
    put_byte(&b, 1); put_byte(&b, 0x11); put_byte(&b, 0);
    put_byte(&b, 2); put_byte(&b, 0x11); put_byte(&b, 0);
    /* SOS: both components, tables 0 and 1, predictor 1, point transform 0 */
    put_byte(&b, 0xFF); put_byte(&b, 0xDA); put_byte(&b, 0); put_byte(&b, 10); put_byte(&b, 2);
    put_byte(&b, 1); put_byte(&b, 0x00); put_byte(&b, 2); put_byte(&b, 0x10);
    put_byte(&b, 1); put_byte(&b, 0); put_byte(&b, 0);
    for (int y = 0; y < height && !b.over; y++)
    {
        const uint16_t * row = img + (size_t) y * width, * up = row - width;
        for (int x = 0; x < width; x++)
        {
            int px = x >= 2 ? row[x - 2] : y ? up[x] : 1 << (precision - 1);
            int d = (int) row[x] - px, s = ssss_of(d);
            const struct htab * h = &t[x & 1];
            if (s && s < 16)
                put_bits(&b, ((uint32_t) h->code[s] << s) | ((uint32_t) (d < 0 ? d - 1 : d) & ((1u << s) - 1)), h->size[s] + s);
            else
            {
                put_bits(&b, h->code[s], h->size[s]);
                if (s) put_bits(&b, (uint32_t) (d < 0 ? d - 1 : d), s);
            }
        }
    }
    if (b.bits) put_bits(&b, 0x7F, 8 - b.bits);       /* the last byte filled with ones */
    put_byte(&b, 0xFF); put_byte(&b, 0xD9);
    return b.over ? 0 : b.n;
}

#ifdef _MSC_VER
#define fseek64 _fseeki64
#define ftell64 _ftelli64
#else
#define fseek64 fseeko
#define ftell64 ftello
#endif

#define ROW2_MAGIC 0x32574F52u      /* "ROW2": whole rows of the raw frame written by the capture */
#define ROW0_MAGIC 0x30574F52u      /* "ROW0": the same layout, nobody wrote the rows (a control clip) */

struct vidf { int part; int64_t pos; uint32_t size; uint32_t num; };

static int cmp_vidf(const void * a, const void * b)
{
    const struct vidf * x = a, * y = b;
    return x->num < y->num ? -1 : x->num > y->num ? 1 : 0;
}

static uint32_t rd32(const uint8_t * p) { return p[0] | (p[1] << 8) | (p[2] << 16) | ((uint32_t) p[3] << 24); }
static uint16_t rd16(const uint8_t * p) { return (uint16_t) (p[0] | (p[1] << 8)); }
static void wr32(uint8_t * p, uint32_t v) { p[0] = (uint8_t) v; p[1] = (uint8_t) (v >> 8); p[2] = (uint8_t) (v >> 16); p[3] = (uint8_t) (v >> 24); }

/* 14-bit pixels as the camera packs them (struct raw_pixblock: 8 pixels in 7 little-endian 16-bit words) */
static void unpack14(const uint8_t * src, int pixels, uint16_t * out)
{
    for (int b = 0; b + 8 <= pixels; b += 8, src += 14)
    {
        uint32_t w[7];
        for (int i = 0; i < 7; i++) w[i] = rd16(src + 2 * i);
        out[b + 0] = (uint16_t) (w[0] >> 2);
        out[b + 1] = (uint16_t) (((w[0] & 3) << 12) | (w[1] >> 4));
        out[b + 2] = (uint16_t) (((w[1] & 0xF) << 10) | (w[2] >> 6));
        out[b + 3] = (uint16_t) (((w[2] & 0x3F) << 8) | (w[3] >> 8));
        out[b + 4] = (uint16_t) (((w[3] & 0xFF) << 6) | (w[4] >> 10));
        out[b + 5] = (uint16_t) (((w[4] & 0x3FF) << 4) | (w[5] >> 12));
        out[b + 6] = (uint16_t) (((w[5] & 0xFFF) << 2) | (w[6] >> 14));
        out[b + 7] = (uint16_t) (w[6] & 0x3FFF);
    }
}

/* ---- the correction of the 8-column stripes (E103-E105): the table pc/colfix/colfix.py writes (.cfx) ----
   per (column phase x mod 8, segment of the width) the correction in 1/16 of a raw unit for every raw value - LA for a
   pixel of that value (its true level solved), LB at that local mean level -, per column two segments and a weight in
   1/256. The level: the mean of the pixel's colour in its window of the row (16 samples, 32 columns) where the pixel lies
   within 5 % + 8 of it (a smooth window: LB), else the pixel's own value (LA); a pixel at or above the saturation value
   is not corrected (LA is zero there). value' = value - the weighted correction
   rounded; integers only, so that colfix.py apply_lut gives the same bytes (pc/colfix/test_colfix.py checks it) */
#define CFX_LUT 16384
#define CFX_W 3840
#define CFX_WIN 16
struct cfx
{
    int nx, black, sat_raw, iso;
    char name[97];
    uint16_t s0[CFX_W], s1[CFX_W], w0[CFX_W];
    int16_t * lut;                                  /* LA [8][nx][CFX_LUT], then LB */
    const int16_t * ta[CFX_W], * tb[CFX_W];         /* per column: LA of its two segments */
    const int16_t * ua[CFX_W], * ub[CFX_W];         /* per column: LB of its two segments */
};

static int cfx_load(const char * path, struct cfx * c)
{
    uint8_t h[128], * cols;
    FILE * f = fopen(path, "rb");
    if (!f) { fprintf(stderr, "cannot open %s\n", path); return 0; }
    if (fread(h, 1, 128, f) != 128 || memcmp(h, "CFX1", 4) || rd32(h + 4) != 1 || rd32(h + 8) != CFX_W
        || rd32(h + 24) != CFX_LUT || rd32(h + 12) < 1 || rd32(h + 12) > 64)
    {
        fprintf(stderr, "%s: not a correction table of version 1 for %d columns\n", path, CFX_W);
        fclose(f);
        return 0;
    }
    c->nx = (int) rd32(h + 12);
    c->black = (int) rd32(h + 16);
    c->sat_raw = (int) rd32(h + 20);
    c->iso = (int) rd32(h + 28);                    /* ISO of the clip the table was made from (0: not said) */
    memcpy(c->name, h + 32, 96);
    c->name[96] = 0;
    size_t nlut = (size_t) 8 * c->nx * CFX_LUT;
    cols = malloc(6 * CFX_W);
    c->lut = malloc(2 * nlut * 2);
    if (fread(cols, 1, 6 * CFX_W, f) != 6 * CFX_W || fread(c->lut, 2, 2 * nlut, f) != 2 * nlut || fgetc(f) != EOF)
    {
        fprintf(stderr, "%s: not the size of a table of %d segments\n", path, c->nx);
        fclose(f);
        return 0;
    }
    fclose(f);
    for (int x = 0; x < CFX_W; x++)
    {
        c->s0[x] = rd16(cols + 2 * x);
        c->s1[x] = rd16(cols + 2 * CFX_W + 2 * x);
        c->w0[x] = rd16(cols + 4 * CFX_W + 2 * x);
        if (c->s0[x] >= c->nx || c->s1[x] >= c->nx || c->w0[x] > 256)
        {
            fprintf(stderr, "%s: column %d: segments %d %d, weight %d\n", path, x, c->s0[x], c->s1[x], c->w0[x]);
            return 0;
        }
        c->ta[x] = c->lut + ((size_t) (x & 7) * c->nx + c->s0[x]) * CFX_LUT;
        c->tb[x] = c->lut + ((size_t) (x & 7) * c->nx + c->s1[x]) * CFX_LUT;
        c->ua[x] = c->ta[x] + nlut;
        c->ub[x] = c->tb[x] + nlut;
    }
    free(cols);
    return 1;
}

static void cfx_apply(const struct cfx * c, uint16_t * img, int width, int height, long long * changed, int * maxd)
{
    static int32_t cs[CFX_W / 2 + 1];
    const int n = width / 2;
    for (int y = 0; y < height; y++)
    {
        uint16_t * row = img + (size_t) y * width;
        for (int par = 0; par < 2; par++)
        {
            /* the colour's samples of this row (columns par, par + 2, ...): sums for the windows, before any change */
            cs[0] = 0;
            for (int i = 0; i < n; i++) cs[i + 1] = cs[i] + row[par + 2 * i];
            for (int i = 0; i < n; i++)
            {
                int x = par + 2 * i, v = row[x];
                int lo = i - CFX_WIN / 2 < 0 ? 0 : i - CFX_WIN / 2 > n - CFX_WIN ? n - CFX_WIN : i - CFX_WIN / 2;
                int s = cs[lo + CFX_WIN] - cs[lo], dv = CFX_WIN * v - s, idx;
                const int16_t * ta, * tb;
                if (dv < 0) dv = -dv;
                if (v < c->sat_raw && 100LL * dv <= 5LL * (s - CFX_WIN * c->black) + 100 * 8 * CFX_WIN)
                {
                    idx = (s + CFX_WIN / 2) / CFX_WIN;  /* a smooth window: its mean (a clipped pixel: LA, nothing) */
                    ta = c->ua[x];
                    tb = c->ub[x];
                }
                else
                {
                    idx = v;                        /* an edge: the pixel's own value */
                    ta = c->ta[x];
                    tb = c->tb[x];
                }
                if (idx > CFX_LUT - 1) idx = CFX_LUT - 1;
                int w0 = c->w0[x];
                int e = w0 * ta[idx] + (256 - w0) * tb[idx];
                int nv = v - (((e + 2048 + (1024 << 12)) >> 12) - 1024);
                if (nv < 0) nv = 0;
                if (nv > CFX_LUT - 1) nv = CFX_LUT - 1;
                if (nv != v)
                {
                    int d = nv > v ? nv - v : v - nv;
                    (*changed)++;
                    if (d > *maxd) *maxd = d;
                    row[x] = (uint16_t) nv;
                }
            }
        }
    }
}

/* ---- E113: the column part and the strength per frame ----
   The column table (.ccx, pc/colfix/colcols.py ref): what colfix's 8 phases x 12 segments leave, per column of the frame
   (E112: a fixed pattern of single columns, about 0.2 pct of the level), as values in 1/32 of a raw unit at the levels
   0, STEP, 2 STEP, ... above black, linear between them. The gain file (pc/colfix/colgain.py): "s <q10>" the clip's strength
   of the column part against the table's, then "<frame number> <q10>" the strength of the frame's pattern against the
   clip's profile (the analog chain drifts and switches state, E112). The correction of a pixel, in 1/4096 of a raw unit:
     e8 = as cfx_apply (the table of the clip), ec = the column table at the same level,
     e = e8 + floor((ec * s + 512) / 1024),  e' = floor((e * g + 512) / 1024),  value' = value - floor((e' + 2048) / 4096)
   (with no column table and g = 1024 this is cfx_apply's arithmetic exactly); integers only, colcols.apply2 the same. */
#define CCX_STEP 128
struct ccx
{
    int nk, black, sat_raw, iso;
    char name[97];
    int16_t * v;                                    /* [CFX_W][nk] */
};

static int ccx_load(const char * path, struct ccx * c)
{
    uint8_t h[128];
    FILE * f = fopen(path, "rb");
    if (!f) { fprintf(stderr, "cannot open %s\n", path); return 0; }
    if (fread(h, 1, 128, f) != 128 || memcmp(h, "CCX1", 4) || rd32(h + 4) != 1 || rd32(h + 8) != CFX_W
        || rd32(h + 12) != CCX_STEP || rd32(h + 16) < 2 || rd32(h + 16) > 16384 / CCX_STEP + 2)
    {
        fprintf(stderr, "%s: not a column table of version 1 for %d columns, step %d\n", path, CFX_W, CCX_STEP);
        fclose(f);
        return 0;
    }
    c->nk = (int) rd32(h + 16);
    c->black = (int) rd32(h + 20);
    c->sat_raw = (int) rd32(h + 24);
    c->iso = (int) rd32(h + 28);
    memcpy(c->name, h + 32, 96);
    c->name[96] = 0;
    size_t n = (size_t) CFX_W * c->nk;
    c->v = malloc(n * 2);
    if (fread(c->v, 2, n, f) != n || fgetc(f) != EOF)
    {
        fprintf(stderr, "%s: not the size of a column table of %d levels\n", path, c->nk);
        fclose(f);
        return 0;
    }
    fclose(f);
    return 1;
}

/* floor(a / 2^k) for any sign, as numpy's >> on int64 */
static long long fdiv2(long long a, int k)
{
    return a >= 0 ? a >> k : -((-a + (1LL << k) - 1) >> k);
}

static void cfx_apply2(const struct cfx * c, const struct ccx * cc, int s_q10, int g_q10, uint16_t * img, int width,
                       int height, long long * changed, int * maxd)
{
    static int32_t cs[CFX_W / 2 + 1];
    const int n = width / 2;
    for (int y = 0; y < height; y++)
    {
        uint16_t * row = img + (size_t) y * width;
        for (int par = 0; par < 2; par++)
        {
            cs[0] = 0;
            for (int i = 0; i < n; i++) cs[i + 1] = cs[i] + row[par + 2 * i];
            for (int i = 0; i < n; i++)
            {
                int x = par + 2 * i, v = row[x];
                int lo = i - CFX_WIN / 2 < 0 ? 0 : i - CFX_WIN / 2 > n - CFX_WIN ? n - CFX_WIN : i - CFX_WIN / 2;
                int s = cs[lo + CFX_WIN] - cs[lo], dv = CFX_WIN * v - s, idx, smooth;
                const int16_t * ta, * tb;
                if (dv < 0) dv = -dv;
                smooth = v < c->sat_raw && 100LL * dv <= 5LL * (s - CFX_WIN * c->black) + 100 * 8 * CFX_WIN;
                if (smooth)
                {
                    idx = (s + CFX_WIN / 2) / CFX_WIN;
                    ta = c->ua[x];
                    tb = c->ub[x];
                }
                else
                {
                    idx = v;
                    ta = c->ta[x];
                    tb = c->tb[x];
                }
                if (idx > CFX_LUT - 1) idx = CFX_LUT - 1;
                int w0 = c->w0[x];
                long long e = (long long) w0 * ta[idx] + (long long) (256 - w0) * tb[idx];
                if (cc && v < c->sat_raw && idx < c->sat_raw)
                {
                    int L = idx - c->black;
                    if (L < 0) L = 0;
                    int k = L / CCX_STEP, f = L % CCX_STEP;
                    const int16_t * cv = cc->v + (size_t) x * cc->nk;
                    long long ec = k >= cc->nk - 1 ? (long long) cv[cc->nk - 1] * CCX_STEP
                                                   : (long long) cv[k] * (CCX_STEP - f) + (long long) cv[k + 1] * f;
                    e += fdiv2(ec * s_q10 + 512, 10);
                }
                e = fdiv2(e * g_q10 + 512, 10);
                int nv = v - (int) fdiv2(e + 2048, 12);
                if (nv < 0) nv = 0;
                if (nv > CFX_LUT - 1) nv = CFX_LUT - 1;
                if (nv != v)
                {
                    int d = nv > v ? nv - v : v - nv;
                    (*changed)++;
                    if (d > *maxd) *maxd = d;
                    row[x] = (uint16_t) nv;
                }
            }
        }
    }
}

/* the gain file: "s <q10>", "<frame number> <q10>", '#' comments */
struct gains { int s_q10, n, cap; uint32_t * num; int * g; };

static int gains_load(const char * path, struct gains * gs)
{
    char line[256];
    FILE * f = fopen(path, "r");
    if (!f) { fprintf(stderr, "cannot open %s\n", path); return 0; }
    gs->s_q10 = 1024;
    while (fgets(line, sizeof(line), f))
    {
        unsigned num;
        int q;
        if (line[0] == '#' || line[0] == '\n' || line[0] == '\r') continue;
        if (line[0] == 's' && sscanf(line + 1, "%d", &q) == 1) { gs->s_q10 = q; continue; }
        if (sscanf(line, "%u %d", &num, &q) != 2 || q < 256 || q > 4096)
        {
            fprintf(stderr, "%s: not a gain line: %s", path, line);
            fclose(f);
            return 0;
        }
        if (gs->n == gs->cap) { gs->cap = gs->cap ? gs->cap * 2 : 4096; gs->num = realloc(gs->num, gs->cap * 4); gs->g = realloc(gs->g, gs->cap * sizeof(int)); }
        gs->num[gs->n] = num;
        gs->g[gs->n] = q;
        gs->n++;
    }
    fclose(f);
    if (gs->s_q10 < 0 || gs->s_q10 > 4096) { fprintf(stderr, "%s: column strength %d (q10) out of 0..4096\n", path, gs->s_q10); return 0; }
    return 1;
}

static int gain_of(const struct gains * gs, uint32_t num)
{
    for (int i = 0; i < gs->n; i++)
        if (gs->num[i] == num) return gs->g[i];
    return -1;
}

/* ---- E113: --measure: per frame the sums of colfix.accumulate (the 8 phases, 12 segments, level bins; frame as recorded),
   and over all frames the column sums of colcols.col_sums (32-column window) of the frame corrected by the --colfix table:
   the statistics pc/colfix/colgain.py makes the strength per frame and the column strength from. Doubles, summed in the
   order numpy sums them (so that the PC test can compare with colfix.accumulate exactly). */
#define M_NX 12
#define M_MAXB 64
static double m_edges[M_MAXB + 1];
static int m_nb = 0;

static int m_bin(double b)
{
    /* numpy: searchsorted(edges, b) - 1 (the first edge >= b), clipped; b lies inside (edges[0], edges[nb]) */
    int k = 1;
    while (k < m_nb && m_edges[k] < b) k++;
    return k - 1;
}

static void m_accumulate(const uint16_t * img, int black, double * S /* [8][nb][nx][3] */)
{
    static double cs[CFX_W / 2 + 1];
    static double part[8 * M_MAXB * M_NX * 3];
    const int n = CFX_W / 2, h = CFX_WIN / 2, nb = m_nb;
    const size_t ns = (size_t) 8 * nb * M_NX * 3;
    for (int par = 0; par < 2; par++)
    {
        memset(part, 0, ns * sizeof(double));
        for (int y = 0; y < 2160; y++)
        {
            const uint16_t * row = img + (size_t) y * CFX_W;
            cs[0] = 0;
            for (int i = 0; i < n; i++) cs[i + 1] = cs[i] + ((double) row[par + 2 * i] - black);
            for (int i = h; i < n - h; i++)
            {
                double b = (cs[i + h] - cs[i - h]) / (2 * h), p = (double) row[par + 2 * i] - black, d = p - b;
                if (!(b > m_edges[0] && b < m_edges[nb] && (d < 0 ? -d : d) < 0.05 * b + 8)) continue;
                int xcol = par + 2 * i, ph = xcol % 8, sg = xcol * M_NX / CFX_W, bi = m_bin(b);
                double * c = part + (((size_t) ph * nb + bi) * M_NX + sg) * 3;
                c[0] += 1;
                c[1] += b;
                c[2] += d;
            }
        }
        for (size_t k = 0; k < ns; k++) S[k] += part[k];
    }
}

static void m_colsums(const uint16_t * img, int black, double * SC /* [nb][W][3] */)
{
    static double cs[CFX_W / 2 + 1];
    const int n = CFX_W / 2, nb = m_nb;
    for (int par = 0; par < 2; par++)
    {
        for (int y = 0; y < 2160; y++)
        {
            const uint16_t * row = img + (size_t) y * CFX_W;
            cs[0] = 0;
            for (int i = 0; i < n; i++) cs[i + 1] = cs[i] + ((double) row[par + 2 * i] - black);
            for (int i = 0; i < n; i++)
            {
                int lo = i - CFX_WIN / 2 < 0 ? 0 : i - CFX_WIN / 2 > n - CFX_WIN ? n - CFX_WIN : i - CFX_WIN / 2;
                double b = (cs[lo + CFX_WIN] - cs[lo]) / CFX_WIN, p = (double) row[par + 2 * i] - black, d = p - b;
                if (!(b > m_edges[0] && b < m_edges[nb] && (d < 0 ? -d : d) < 0.05 * b + 8)) continue;
                int x = par + 2 * i, bi = m_bin(b);
                double * c = SC + ((size_t) bi * CFX_W + x) * 3;
                c[0] += 1;
                c[1] += b;
                c[2] += d;
            }
        }
    }
}

static int verbose = 0;
static struct cfx cfx;
static struct ccx ccx;
static struct gains gains;

int main(int argc, char ** argv)
{
    verbose = getenv("R2C_DEBUG") != NULL;
    int fps23976 = 0, a = 1, every = 1, r0 = 0, r1 = -1, cfx_on = 0, cols_on = 0, gains_on = 0;
    int apply_g = 1024, apply_s = 1024;
    const char * cfx_path = NULL, * raw_in = NULL, * raw_out = NULL, * ccx_path = NULL, * gain_path = NULL;
    const char * measure_path = NULL, * edges_arg = NULL;
    int measure_cor = 0;
    ssss_init();
    while (a < argc && !strncmp(argv[a], "--", 2))
    {
        if (!strcmp(argv[a], "--fps-23976")) { fps23976 = 1; a++; }
        else if (!strcmp(argv[a], "--colfix") && a + 1 < argc) { cfx_path = argv[a + 1]; a += 2; }
        else if (!strcmp(argv[a], "--colfix-cols") && a + 1 < argc) { ccx_path = argv[a + 1]; a += 2; }
        else if (!strcmp(argv[a], "--colfix-gain") && a + 1 < argc) { gain_path = argv[a + 1]; a += 2; }
        else if (!strcmp(argv[a], "--measure") && a + 1 < argc) { measure_path = argv[a + 1]; a += 2; }
        else if (!strcmp(argv[a], "--measure-corrected")) { measure_cor = 1; a++; }
        else if (!strcmp(argv[a], "--edges") && a + 1 < argc) { edges_arg = argv[a + 1]; a += 2; }
        else if (!strcmp(argv[a], "--apply-g") && a + 1 < argc) { apply_g = atoi(argv[a + 1]); a += 2; }
        else if (!strcmp(argv[a], "--apply-s") && a + 1 < argc) { apply_s = atoi(argv[a + 1]); a += 2; }
        else if (!strcmp(argv[a], "--every") && a + 1 < argc) { every = atoi(argv[a + 1]); a += 2; }
        else if (!strcmp(argv[a], "--range") && a + 1 < argc)
        {
            if (sscanf(argv[a + 1], "%d:%d", &r0, &r1) != 2 || r0 < 0 || r1 < r0) every = 0;
            a += 2;
        }
        else if (!strcmp(argv[a], "--apply-raw") && a + 2 < argc) { raw_in = argv[a + 1]; raw_out = argv[a + 2]; a += 3; }
        else { fprintf(stderr, "unknown option %s\n", argv[a]); return 2; }
    }
    if (every < 1 || (raw_in && !cfx_path) || ((ccx_path || gain_path) && !cfx_path) || (measure_path && !edges_arg)
        || (measure_cor && (!measure_path || !cfx_path))
        || (!raw_in && !measure_path && argc - a < 2) || (measure_path && argc - a < 1))
    {
        fprintf(stderr, "usage: row2conv [--fps-23976] [--colfix <table.cfx> [--colfix-cols <cols.ccx>] [--colfix-gain <gain.txt>]]\n"
                        "                [--every N] [--range A:B] <out.MLV> <part> [<part> ...]\n"
                        "       row2conv --colfix <table.cfx> [--colfix-cols <cols.ccx> --apply-s Q10] [--apply-g Q10] --apply-raw <in.u16> <out.u16>\n"
                        "       row2conv --measure <out.bin> --edges e0,e1,... [--colfix <table.cfx>] [--every N] [--range A:B] <part> ...\n");
        return 2;
    }
    if (cfx_path)
    {
        if (!cfx_load(cfx_path, &cfx)) return 1;
        cfx_on = 1;
    }
    if (ccx_path)
    {
        if (!ccx_load(ccx_path, &ccx)) return 1;
        if (ccx.black - cfx.black > 2 || cfx.black - ccx.black > 2)
        {
            fprintf(stderr, "the column table is for black %d, the table for black %d: not used together\n", ccx.black, cfx.black);
            return 1;
        }
        cols_on = 1;
    }
    if (gain_path)
    {
        if (!gains_load(gain_path, &gains)) return 1;
        gains_on = 1;
    }
    if (edges_arg)
    {
        const char * s = edges_arg;
        m_nb = -1;
        while (*s && m_nb < M_MAXB)
        {
            m_edges[++m_nb] = atof(s);
            while (*s && *s != ',') s++;
            if (*s == ',') s++;
        }
        if (m_nb < 1) { fprintf(stderr, "--edges: at least two values\n"); return 2; }
        for (int k = 1; k <= m_nb; k++)
            if (m_edges[k] <= m_edges[k - 1]) { fprintf(stderr, "--edges: not rising\n"); return 2; }
    }
    if (raw_in)
    {
        size_t n = (size_t) CFX_W * 2160;
        long long ch = 0;
        int md = 0;
        uint16_t * buf = malloc(n * 2);
        FILE * f = fopen(raw_in, "rb");
        if (!f || fread(buf, 2, n, f) != n) { fprintf(stderr, "cannot read %u pixels from %s\n", (unsigned) n, raw_in); return 1; }
        fclose(f);
        if (cols_on || apply_g != 1024)
            cfx_apply2(&cfx, cols_on ? &ccx : NULL, apply_s, apply_g, buf, CFX_W, 2160, &ch, &md);
        else
            cfx_apply(&cfx, buf, CFX_W, 2160, &ch, &md);
        f = fopen(raw_out, "wb");
        if (!f || fwrite(buf, 2, n, f) != n) { fprintf(stderr, "cannot write %s\n", raw_out); return 1; }
        fclose(f);
        printf("%s: %lld pixels changed, largest change %d\n", raw_out, ch, md);
        return 0;
    }
    const char * outname = measure_path ? NULL : argv[a++];
    int nparts = argc - a;
    char ** parts = argv + a;
    FILE ** fp = calloc(nparts, sizeof(FILE *));
    struct vidf * v = NULL;
    int nv = 0, cap = 0, first_part = -1;
    uint8_t * heads = NULL;                 /* the first part's blocks other than VIDF and NULL, in their order */
    size_t heads_len = 0;
    int width = 0, height = 0;

    for (int p = 0; p < nparts; p++)
    {
        uint8_t h[16];
        int64_t pos = 0;
        fp[p] = fopen(parts[p], "rb");
        if (!fp[p]) { fprintf(stderr, "cannot open %s\n", parts[p]); return 1; }
        /* the part with fileNum 0 holds the header blocks */
        if (fread(h, 1, 16, fp[p]) == 16 && !memcmp(h, "MLVI", 4))
        {
            uint8_t m[52];
            fseek64(fp[p], 0, SEEK_SET);
            if (fread(m, 1, 52, fp[p]) == 52 && rd16(m + 24) == 0) first_part = p;
        }
        for (;;)
        {
            fseek64(fp[p], pos, SEEK_SET);
            if (fread(h, 1, 16, fp[p]) != 16) break;
            uint32_t size = rd32(h + 4);
            if (size < 16) { fprintf(stderr, "%s: bad block at %lld\n", parts[p], (long long) pos); return 1; }
            if (!memcmp(h, "VIDF", 4))
            {
                uint8_t n[4];
                if (fread(n, 1, 4, fp[p]) != 4) break;
                if (nv == cap) { cap = cap ? cap * 2 : 4096; v = realloc(v, cap * sizeof(*v)); }
                v[nv].part = p; v[nv].pos = pos; v[nv].size = size; v[nv].num = rd32(n); nv++;
            }
            pos += size;
        }
    }
    if (first_part < 0) { fprintf(stderr, "no part with fileNum 0 (the .MLV)\n"); return 1; }
    /* the header blocks of the first part */
    {
        FILE * f = fp[first_part];
        int64_t pos = 0;
        uint8_t h[16];
        for (;;)
        {
            fseek64(f, pos, SEEK_SET);
            if (fread(h, 1, 16, f) != 16) break;
            uint32_t size = rd32(h + 4);
            if (memcmp(h, "VIDF", 4) && memcmp(h, "NULL", 4))
            {
                heads = realloc(heads, heads_len + size);
                fseek64(f, pos, SEEK_SET);
                if (fread(heads + heads_len, 1, size, f) != size) { fprintf(stderr, "short read\n"); return 1; }
                if (!memcmp(h, "RAWI", 4))
                {
                    width = rd16(heads + heads_len + 16);
                    height = rd16(heads + heads_len + 18);
                }
                heads_len += size;
            }
            pos += size;
        }
    }
    if (width != 3840 || height != 2160) { fprintf(stderr, "RAWI says %dx%d; this program is for 3840x2160\n", width, height); return 1; }
    qsort(v, nv, sizeof(*v), cmp_vidf);
    for (int i = 1; i < nv; i++)
    {
        if (v[i].num == v[i - 1].num) { fprintf(stderr, "frame %u twice\n", v[i].num); return 1; }
    }
    /* --range, --every: the frames to write (frame-number order) */
    int total = nv, nsel = 0;
    if (r1 < 0 || r1 > nv) r1 = nv;
    for (int i = r0; i < r1; i++)
        if ((i - r0) % every == 0) v[nsel++] = v[i];
    nv = nsel;
    /* a clip corrected already (an INFO block of this program in the header) is not corrected a second time; a table
       made from a clip of another black level or ISO is not used on this one */
    int clip_black = -1, clip_iso = 0, corrected = 0;
    for (size_t o = 0; o + 16 <= heads_len; )
    {
        uint32_t bs = rd32(heads + o + 4);
        if (bs < 16 || o + bs > heads_len) break;
        if (!memcmp(heads + o, "INFO", 4) && bs >= 22 && !memcmp(heads + o + 16, "colfix", 6) && !corrected)
        {
            corrected = 1;
            if (cfx_on)
            {
                fprintf(stderr, "the clip is corrected already (%.*s): no second correction\n", (int) (bs - 16), heads + o + 16);
                return 1;
            }
        }
        if (!memcmp(heads + o, "RAWI", 4) && bs >= 52 && clip_black < 0) clip_black = (int) rd32(heads + o + 48);
        if (!memcmp(heads + o, "EXPO", 4) && bs >= 24 && !clip_iso) clip_iso = (int) rd32(heads + o + 20);
        o += bs;
    }
    if (cfx_on)
    {
        int black = clip_black, iso = clip_iso;
        if ((black >= 0 && (black - cfx.black > 2 || cfx.black - black > 2)) || (cfx.iso && iso && cfx.iso != iso))
        {
            fprintf(stderr, "the table was made for black %d, ISO %d; this clip has black %d, ISO %d: not used "
                    "(fit a profile of this clip: pc/colfix/colfix.py fit)\n", cfx.black, cfx.iso, black, iso);
            return 1;
        }
    }
    if (measure_path)
    {
        /* E113: the statistics only - every selected frame decoded (JPEG + raw rows), nothing written but the sums */
        if (clip_black < 0) { fprintf(stderr, "no black level in RAWI\n"); return 1; }
        FILE * mo = fopen(measure_path, "wb");
        if (!mo) { fprintf(stderr, "cannot write %s\n", measure_path); return 1; }
        uint8_t mh[64];
        memset(mh, 0, sizeof(mh));
        memcpy(mh, "R2CM", 4);
        wr32(mh + 4, 1);
        wr32(mh + 8, (uint32_t) m_nb);
        wr32(mh + 12, M_NX);
        wr32(mh + 16, (uint32_t) clip_black);
        wr32(mh + 20, 0);                   /* frames: written at the end */
        wr32(mh + 24, (uint32_t) cfx_on);   /* column sums of the corrected frames at the end */
        wr32(mh + 28, CFX_W);
        wr32(mh + 32, (uint32_t) clip_iso);
        wr32(mh + 36, (uint32_t) corrected);
        wr32(mh + 40, (uint32_t) measure_cor);     /* the sums are of the corrected frames */
        fwrite(mh, 1, 64, mo);
        fwrite(m_edges, sizeof(double), (size_t) m_nb + 1, mo);
        size_t ns = (size_t) 8 * m_nb * M_NX * 3, nsc = (size_t) m_nb * CFX_W * 3;
        double * S = malloc(ns * sizeof(double)), * SC = cfx_on ? calloc(nsc, sizeof(double)) : NULL;
        uint16_t * img = malloc((size_t) width * height * 2), * cor = cfx_on ? malloc((size_t) width * height * 2) : NULL;
        uint16_t * rowbuf = malloc(8192 * 2);
        uint8_t * blk = NULL;
        size_t blk_cap = 0;
        int done = 0, bad = 0;
        long long ch = 0;
        int md = 0;
        for (int i = 0; i < nv; i++)
        {
            FILE * f = fp[v[i].part];
            if (v[i].size > blk_cap) { blk_cap = v[i].size; blk = realloc(blk, blk_cap); }
            fseek64(f, v[i].pos, SEEK_SET);
            if (fread(blk, 1, v[i].size, f) != v[i].size) { fprintf(stderr, "frame %u: short read\n", v[i].num); bad++; break; }
            uint32_t space = rd32(blk + 28);
            uint32_t magic = rd32(blk + 32), rows = rd32(blk + 36), row_bytes = rd32(blk + 40), firstw = rd32(blk + 44);
            int is_row2 = (magic == ROW2_MAGIC || magic == ROW0_MAGIC) && (firstw & 0xFF) <= 63
                && space == 32 + ((rows * row_bytes + 64 + 4095) & ~4095u);
            if (!is_row2) rows = 0;
            struct lj92_check ck;
            memset(&ck, 0, sizeof(ck));
            ck.jpg = blk + 32 + space;
            ck.jpg_bytes = (int) (v[i].size - 32 - space);
            ck.raw_w = ck.raw_h = 4096;
            ck.out = img;
            if (!lj92_check_run(&ck) || ck.dec_err || ck.lines != ck.height || ck.width != width || ck.height + (int) rows != height)
            {
                fprintf(stderr, "frame %u: JPEG not decoded\n", v[i].num);
                bad++;
                continue;
            }
            if (is_row2)
            {
                int x0 = (int) (firstw >> 16), raw_w = (int) (row_bytes * 8 / 14);
                const uint8_t * src = blk + 64 + (firstw & 0xFF);
                if (x0 + width > raw_w || raw_w > 8192) { fprintf(stderr, "frame %u: raw rows of %d pixels\n", v[i].num, raw_w); bad++; continue; }
                for (uint32_t r = 0; r < rows; r++)
                {
                    unpack14(src + (size_t) r * row_bytes, raw_w, rowbuf);
                    memcpy(img + (size_t) (ck.height + r) * width, rowbuf + x0, (size_t) width * 2);
                }
            }
            if (cfx_on)
            {
                memcpy(cor, img, (size_t) width * height * 2);
                cfx_apply(&cfx, cor, width, height, &ch, &md);
                m_colsums(cor, clip_black, SC);
            }
            memset(S, 0, ns * sizeof(double));
            m_accumulate(measure_cor ? cor : img, clip_black, S);
            uint32_t rec[2] = { v[i].num, 0 };
            fwrite(rec, 4, 2, mo);
            fwrite(S, sizeof(double), ns, mo);
            done++;
            if (done % 100 == 0) fprintf(stderr, "%d of %d frames measured\n", done, nv);
        }
        if (cfx_on) fwrite(SC, sizeof(double), nsc, mo);
        fseek64(mo, 20, SEEK_SET);
        uint8_t nb4[4];
        wr32(nb4, (uint32_t) done);
        fwrite(nb4, 1, 4, mo);
        fclose(mo);
        printf("%s: %d frames measured (%d level bins, %d segments)%s, %d NOT decoded\n", measure_path, done, m_nb, M_NX,
               cfx_on ? "; column sums of the frames corrected by the table" : "", bad);
        return bad ? 1 : 0;
    }

    if (verbose) { fprintf(stderr, "%d frames, first part %d, %dx%d\n", nv, first_part, width, height); fflush(stderr); }
    FILE * out = fopen(outname, "wb");
    if (!out) { fprintf(stderr, "cannot write %s\n", outname); return 1; }
    /* MLVI: one file, its frame count, optionally 24000/1001 */
    {
        uint8_t * m = heads;                /* MLVI is the first block of the first part */
        if (memcmp(m, "MLVI", 4)) { fprintf(stderr, "the first block is not MLVI\n"); return 1; }
        m[24] = 0; m[25] = 0;               /* fileNum */
        m[26] = 1; m[27] = 0;               /* fileCount */
        wr32(m + 36, (uint32_t) nv);        /* videoFrameCount */
        if (fps23976) { wr32(m + 44, 24000); wr32(m + 48, 1001); }
    }
    fwrite(heads, 1, heads_len, out);
    if (cfx_on)
    {
        /* INFO "colfix 1: <table>": MLV readers show it, row2conv and colfix.py refuse to correct such a clip again */
        uint8_t ib[144];
        char s[128];
        snprintf(s, sizeof(s), "colfix 1: %s", cfx.name);
        size_t sl = strlen(s) + 1, bs = (16 + sl + 3) & ~(size_t) 3;
        memset(ib, 0, sizeof(ib));
        memcpy(ib, "INFO", 4);
        wr32(ib + 4, (uint32_t) bs);
        memcpy(ib + 16, s, sl);
        fwrite(ib, 1, bs, out);
        if (cols_on || gains_on)
        {
            /* E113: what else corrected the frames (a second INFO "colfix ...": the same refusal) */
            snprintf(s, sizeof(s), "colfix cols: %.60s s %.3f; strength per frame: %s", cols_on ? ccx.name : "none",
                     (gains_on ? gains.s_q10 : 1024) / 1024.0, gains_on ? "yes" : "no");
            sl = strlen(s) + 1;
            bs = (16 + sl + 3) & ~(size_t) 3;
            memset(ib, 0, sizeof(ib));
            memcpy(ib, "INFO", 4);
            wr32(ib + 4, (uint32_t) bs);
            memcpy(ib + 16, s, sl);
            fwrite(ib, 1, bs, out);
        }
    }

    uint16_t * img = malloc((size_t) width * height * 2);
    uint16_t * back = malloc((size_t) width * height * 2);
    uint16_t * rowbuf = malloc(8192 * 2);
    size_t enc_cap = (size_t) width * height * 2 + 65536;
    uint8_t * enc = malloc(enc_cap);
    uint8_t * blk = NULL;
    size_t blk_cap = 0;
    int converted = 0, copied = 0, bad = 0, cfx_maxd = 0, no_gain = 0, g_min = 1 << 30, g_max = 0;
    long long in_bytes = 0, out_bytes = 0, cfx_changed = 0;
    for (int i = 0; i < nv; i++)
    {
        FILE * f = fp[v[i].part];
        if (v[i].size > blk_cap) { blk_cap = v[i].size; blk = realloc(blk, blk_cap); }
        fseek64(f, v[i].pos, SEEK_SET);
        if (fread(blk, 1, v[i].size, f) != v[i].size) { fprintf(stderr, "frame %u: short read\n", v[i].num); bad++; break; }
        if (verbose) { fprintf(stderr, "frame %u read\n", v[i].num); fflush(stderr); }
        uint32_t space = rd32(blk + 28);
        uint32_t magic = rd32(blk + 32), rows = rd32(blk + 36), row_bytes = rd32(blk + 40), firstw = rd32(blk + 44);
        int is_row2 = (magic == ROW2_MAGIC || magic == ROW0_MAGIC) && (firstw & 0xFF) <= 63
            && space == 32 + ((rows * row_bytes + 64 + 4095) & ~4095u);
        if (!is_row2 && !cfx_on)
        {
            fwrite(blk, 1, v[i].size, out);  /* an ordinary frame: as it is */
            copied++;
            continue;
        }
        if (!is_row2) rows = 0;             /* an ordinary frame to correct: its JPEG holds every row */
        uint8_t * jpg = blk + 32 + space;
        int jlen = (int) (v[i].size - 32 - space);
        int h;
        {
            /* Canon's JPEG (two Huffman tables, one for each component): the project's own decoder (lj92_dec.h; lj92.c of
               Magic Lantern takes one table only) */
            struct lj92_check ck;
            memset(&ck, 0, sizeof(ck));
            ck.jpg = jpg;
            ck.jpg_bytes = jlen;
            ck.raw_w = ck.raw_h = 4096;
            ck.out = img;
            if (!lj92_check_run(&ck) || ck.dec_err || ck.lines != ck.height || ck.width != width || ck.height + (int) rows != height)
            {
                fprintf(stderr, "frame %u: JPEG not decoded (header error %d, data error %d, %d of %d lines, %d samples a line, "
                        "%u raw rows)\n", v[i].num, ck.hdr_err, ck.dec_err, ck.lines, ck.height, ck.width, rows);
                bad++;
                continue;
            }
            h = ck.height;
            if (verbose) { fprintf(stderr, "decoded %d lines\n", h); fflush(stderr); }
        }
        /* the raw rows under it: whole rows of the raw frame, the recorded pixels from x0 */
        if (is_row2)
        {
            int x0 = (int) (firstw >> 16), raw_w = (int) (row_bytes * 8 / 14);
            const uint8_t * src = blk + 64 + (firstw & 0xFF);
            if (x0 + width > raw_w || raw_w > 8192) { fprintf(stderr, "frame %u: raw rows of %d pixels, x0 %d\n", v[i].num, raw_w, x0); bad++; continue; }
            for (uint32_t r = 0; r < rows; r++)
            {
                unpack14(src + (size_t) r * row_bytes, raw_w, rowbuf);
                memcpy(img + (size_t) (h + r) * width, rowbuf + x0, (size_t) width * 2);
            }
        }
        if (cfx_on && (cols_on || gains_on))
        {
            int g = gains_on ? gain_of(&gains, v[i].num) : 1024;
            if (g < 0) { g = 1024; no_gain++; }
            if (g < g_min) g_min = g;
            if (g > g_max) g_max = g;
            cfx_apply2(&cfx, cols_on ? &ccx : NULL, gains_on ? gains.s_q10 : 1024, g, img, width, height, &cfx_changed, &cfx_maxd);
        }
        else if (cfx_on) cfx_apply(&cfx, img, width, height, &cfx_changed, &cfx_maxd);
        /* the whole frame as one lossless JPEG, checked by decoding it again */
        if (verbose) { fprintf(stderr, "rows done\n"); fflush(stderr); }
        size_t elen = encode2(img, width, height, 14, enc, enc_cap);
        if (!elen)
        {
            fprintf(stderr, "frame %u: not encoded (more than %u bytes)\n", v[i].num, (unsigned) enc_cap);
            bad++;
            continue;
        }
        if (verbose) { fprintf(stderr, "encoded %u bytes\n", (unsigned) elen); fflush(stderr); }
        {
            /* the new JPEG decoded again (lj92_dec.h) and compared with the frame, every pixel */
            struct lj92_check ck;
            memset(&ck, 0, sizeof(ck));
            ck.jpg = enc;
            ck.jpg_bytes = (int) elen;
            ck.raw_w = ck.raw_h = 4096;
            ck.out = back;
            if (!lj92_check_run(&ck) || ck.dec_err || ck.lines != height || ck.width != width || ck.end_marker != 0xFFD9
                || memcmp(back, img, (size_t) width * height * 2))
            {
                fprintf(stderr, "frame %u: the new JPEG does not give the frame back\n", v[i].num);
                bad++;
                continue;
            }
        }
        {
            uint8_t hd[32];
            uint32_t pad = (uint32_t) ((4 - (elen & 3)) & 3), zero = 0;
            memcpy(hd, blk, 32);
            wr32(hd + 4, (uint32_t) (32 + elen + pad));  /* blockSize */
            wr32(hd + 28, 0);               /* frameSpace */
            fwrite(hd, 1, 32, out);
            fwrite(enc, 1, elen, out);
            fwrite(&zero, 1, pad, out);
            out_bytes += 32 + elen + pad;
        }
        in_bytes += v[i].size;
        converted++;
        if (converted % 100 == 0)
        {
            fprintf(stderr, "%d of %d frames\n", converted, nv);
        }
    }
    fclose(out);
    if (nv != total)
    {
        printf("frames %d..%d of %d, every %d: %d frames\n", r0, r1 - 1, total, every, nv);
    }
    printf("%s: %d frames: %d converted and checked pixel for pixel, %d copied as they were, %d NOT converted; "
           "%.1f MB in, %.1f MB out%s\n", outname, nv, converted, copied, bad, in_bytes / 1e6, out_bytes / 1e6,
           fps23976 ? "; 24000/1001 fps in the header" : "");
    if (cfx_on)
    {
        printf("colfix '%s': %lld pixels changed (%.1f %% of %d frames), largest change %d raw units\n", cfx.name,
               cfx_changed, converted ? 100.0 * (double) cfx_changed / ((double) width * height * converted) : 0.0,
               converted, cfx_maxd);
        if (cols_on || gains_on)
            printf("colfix E113: column table %s (strength %.3f), strength per frame %.3f..%.3f%s\n", cols_on ? ccx.name : "none",
                   (gains_on ? gains.s_q10 : 1024) / 1024.0, g_min / 1024.0, g_max / 1024.0,
                   no_gain ? " - SOME FRAMES WITHOUT A STRENGTH (1.0 taken)" : "");
        if (no_gain) printf("frames without a line in the gain file: %d\n", no_gain);
    }
    return bad ? 1 : 0;
}
