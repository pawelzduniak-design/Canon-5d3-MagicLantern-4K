#ifndef _lj92_check_h_
#define _lj92_check_h_

/* lj92_dec.h (pc/row2conv) = modules/uhd32/lj92_check.h of version 26 + an output of the decoded lines (out).
 * lj92_check.h - version 25 of the UHD test (handover/BUILD_ORDER_v25.md, tests A1 and A2): a lossless JPEG (SOF3) as
 * the camera's encoder writes it, decoded and compared with the raw frame it was made from, sample by sample.
 * Plain C with nothing of the camera in it: tools/pc_test_dec.c runs this file as it stands on the PC, on frames the
 * camera recorded and on streams of every predictor made by tools/lj92_enc.py.
 *
 * The encoder's JPEG (mlv_lite.c, silent/lossless.c): FF D8, a DHT segment with two tables (one for each component),
 * SOF3 with precision 14, the width of half a line and two components of 1 x 1, SOS with both components, the predictor
 * and point transform 0, the scan, FF D9. A line of the JPEG is a line of the raw frame: its samples alternate between
 * the two components (the two colours of that line). Everything in the headers is read from them, nothing assumed:
 * what the encoder wrote is what is decoded (the predictor too).
 *
 * The raw frame: 14 bits a pixel, 8 pixels in 7 little-endian words of 16 bits (Magic Lantern's struct raw_pixblock;
 * docs/patches/2026-12-04-uhd32-v11/tools/mlv_frame.py, unpack14). The JPEG's first sample is the raw frame's pixel
 * (x0, y0), x0 a multiple of 8.
 */

#define LJ92_MAX_W      4096            /* samples a line (both components) at most */
#define LJ92_FAST       10              /* codes up to this length are found with one look-up */

/* why the headers were not taken (hdr_err) */
#define LJ92_E_SOI      1               /* no FF D8 at the start */
#define LJ92_E_MARKER   2               /* a marker expected and not there, or a segment that runs past the end */
#define LJ92_E_DHT      3               /* a table that is no Huffman table */
#define LJ92_E_SOF      4               /* no SOF3 before the scan, or not two components of 1 x 1, or a precision above 16 */
#define LJ92_E_SIZE     5               /* lines longer than LJ92_MAX_W, or none, or more than the raw frame holds */
#define LJ92_E_SOS      6               /* the scan does not name both components, a table not there, a predictor outside
                                           1-7, a point transform, or a restart interval */
/* why the scan ended before its last line (dec_err) */
#define LJ92_D_CODE     1               /* bits that are no code of the table */
#define LJ92_D_DATA     2               /* the data ran out before the last sample */

struct lj92_huff
{
    uint16_t fast[1 << LJ92_FAST];      /* (length << 8) | symbol for codes up to LJ92_FAST bits; 0: a longer one */
    int32_t maxcode[18];                /* the largest code of each length; -1: none of that length */
    int32_t mincode[17];
    int32_t valptr[17];                 /* where the symbols of a length begin in vals */
    uint8_t vals[256];
    int present;
};

struct lj92_check
{
    /* given */
    const uint8_t * jpg;                /* the JPEG (read one byte at a time) */
    int jpg_bytes;
    const uint8_t * raw;                /* the raw frame (read 4 bytes at a time, whole lines) */
    int raw_pitch, raw_w, raw_h;
    int x0, y0;
    int lines_max;                      /* decode no more lines than this; 0: all */
    void (*yield)(void);                /* called every 64 lines; 0: none */
    uint16_t * out;                     /* row2conv (PC only): every decoded line goes here, width samples a line;
                                           with it, raw may be 0 (nothing compared) */
    /* found */
    int width;                          /* samples a line, both components */
    int height, precision, comps, predictor, point, tables;
    int hdr_err, dec_err;
    int lines;                          /* lines decoded */
    uint32_t samples;                   /* samples compared with the raw frame */
    uint32_t mismatch;                  /* ... of them not equal */
    int bad_line, bad_col, bad_got, bad_want;       /* the first such sample */
    int scan_at;                        /* the scan's first byte */
    int end_marker;                     /* the marker found after the scan (0xFFD9: the JPEG's end); 0: none */
    int end_at;                         /* its first byte (the JPEG's size is end_at + 2 when it is FF D9) */
};

static struct lj92_huff lj92_tab[4];
static uint16_t lj92_prev[LJ92_MAX_W];
static uint16_t lj92_cur[LJ92_MAX_W];

/* one table of a DHT segment: 16 counts, then the symbols; returns the bytes it takes, 0 for no table */
static int lj92_table(struct lj92_huff * h, const uint8_t * p, int left)
{
    int n = 0, k = 0, l, i;
    int32_t code = 0;
    if (left < 16)
    {
        return 0;
    }
    for (l = 0; l < 16; l++)
    {
        n += p[l];
    }
    if (n > 256 || 16 + n > left)
    {
        return 0;
    }
    for (i = 0; i < (1 << LJ92_FAST); i++)
    {
        h->fast[i] = 0;
    }
    for (i = 0; i < n; i++)
    {
        h->vals[i] = p[16 + i];
    }
    for (l = 1; l <= 16; l++)
    {
        int cnt = p[l - 1];
        h->valptr[l] = k;
        h->mincode[l] = code;
        for (i = 0; i < cnt; i++)
        {
            if (code >= (1 << l))
            {
                return 0;               /* more codes than this length has */
            }
            if (l <= LJ92_FAST)
            {
                int first = code << (LJ92_FAST - l), last = (code + 1) << (LJ92_FAST - l), j;
                for (j = first; j < last; j++)
                {
                    h->fast[j] = (uint16_t) ((l << 8) | h->vals[k]);
                }
            }
            code++;
            k++;
        }
        h->maxcode[l] = cnt ? code - 1 : -1;
        code <<= 1;
    }
    h->maxcode[17] = 0x7FFFFFFF;
    h->present = 1;
    return 16 + n;
}

/* the bits of the scan, most significant first; FF 00 is FF; a marker ends the data (zeros after it) */
struct lj92_bits
{
    const uint8_t * p, * end;
    uint32_t acc;                       /* n bits at the top */
    int n;
    int past;                           /* bits given after the data had ended */
    int marker;                         /* the marker found (0xFFxx), 0: none yet */
    const uint8_t * marker_p;
};

static void lj92_fill(struct lj92_bits * b)
{
    while (b->n <= 24)
    {
        uint32_t byte = 0;
        if (!b->marker && b->p < b->end)
        {
            byte = *b->p++;
            if (byte == 0xFF)
            {
                if (b->p < b->end && *b->p == 0)
                {
                    b->p++;
                }
                else
                {
                    b->marker = 0xFF00 | (b->p < b->end ? *b->p : 0);
                    b->marker_p = b->p - 1;
                    byte = 0;
                    b->past += 8;
                }
            }
        }
        else
        {
            b->past += 8;
        }
        b->acc |= byte << (24 - b->n);
        b->n += 8;
    }
}

/* the difference of one sample; *err set to LJ92_D_CODE for bits that are no code */
static int lj92_diff(struct lj92_bits * b, const struct lj92_huff * h, int * err)
{
    int len, s;
    uint16_t e;
    lj92_fill(b);
    e = h->fast[b->acc >> (32 - LJ92_FAST)];
    if (e)
    {
        len = e >> 8;
        s = e & 0xFF;
    }
    else
    {
        int32_t code;
        len = LJ92_FAST + 1;
        code = (int32_t) (b->acc >> (32 - len));
        while (len <= 16 && code > h->maxcode[len])
        {
            len++;
            code = (int32_t) (b->acc >> (32 - len));
        }
        if (len > 16)
        {
            *err = LJ92_D_CODE;
            return 0;
        }
        s = h->vals[h->valptr[len] + code - h->mincode[len]];
    }
    b->acc <<= len;
    b->n -= len;
    if (s == 0)
    {
        return 0;
    }
    if (s >= 16)
    {
        return 32768;
    }
    lj92_fill(b);
    {
        int v = (int) (b->acc >> (32 - s));
        b->acc <<= s;
        b->n -= s;
        return v < (1 << (s - 1)) ? v - (1 << s) + 1 : v;
    }
}

/* the pixels x0 ... x0 + w - 1 of line y of the raw frame into out[]: whole blocks of 8 pixels, read as 16-bit words
   (a block begins on an even address: the pitch is even, x0 a multiple of 8); little-endian on both machines */
static void lj92_raw_line(const struct lj92_check * c, int y, uint16_t * out, int w)
{
    const uint16_t * src = (const uint16_t *) (c->raw + (uint32_t) y * (uint32_t) c->raw_pitch + (uint32_t) c->x0 / 8 * 14);
    int i;
    for (i = 0; i < w; i += 8)
    {
        const uint16_t * q = src + i / 8 * 7;
        uint32_t w0 = q[0], w1 = q[1], w2 = q[2], w3 = q[3], w4 = q[4], w5 = q[5], w6 = q[6];
        out[i]     = (uint16_t) (w0 >> 2);
        out[i + 1] = (uint16_t) (((w0 & 3) << 12) | (w1 >> 4));
        out[i + 2] = (uint16_t) (((w1 & 0xF) << 10) | (w2 >> 6));
        out[i + 3] = (uint16_t) (((w2 & 0x3F) << 8) | (w3 >> 8));
        out[i + 4] = (uint16_t) (((w3 & 0xFF) << 6) | (w4 >> 10));
        out[i + 5] = (uint16_t) (((w4 & 0x3FF) << 4) | (w5 >> 12));
        out[i + 6] = (uint16_t) (((w5 & 0xFFF) << 2) | (w6 >> 14));
        out[i + 7] = (uint16_t) (w6 & 0x3FFF);
    }
}

static uint16_t lj92_rawline[LJ92_MAX_W + 8];

/* returns 1 when the headers were taken (then lines, mismatch ... say the rest) */
static int lj92_check_run(struct lj92_check * c)
{
    const uint8_t * p = c->jpg, * end = c->jpg + c->jpg_bytes;
    int sel[2] = { -1, -1 }, ids[2] = { -1, -1 }, have_sof = 0, i;
    struct lj92_bits b;

    c->width = c->height = c->precision = c->comps = c->predictor = c->point = c->tables = 0;
    c->hdr_err = c->dec_err = c->lines = 0;
    c->samples = c->mismatch = 0;
    c->bad_line = c->bad_col = c->bad_got = c->bad_want = -1;
    c->scan_at = c->end_marker = c->end_at = 0;
    for (i = 0; i < 4; i++)
    {
        lj92_tab[i].present = 0;
    }
    if (c->jpg_bytes < 4 || p[0] != 0xFF || p[1] != 0xD8)
    {
        c->hdr_err = LJ92_E_SOI;
        return 0;
    }
    p += 2;
    for (;;)
    {
        int marker, len;
        if (end - p < 4 || p[0] != 0xFF)
        {
            c->hdr_err = LJ92_E_MARKER;
            return 0;
        }
        marker = p[1];
        len = (p[2] << 8) | p[3];
        if (len < 2 || end - p < 2 + len)
        {
            c->hdr_err = LJ92_E_MARKER;
            return 0;
        }
        if (marker == 0xC4)
        {
            const uint8_t * q = p + 4, * qe = p + 2 + len;
            while (q < qe)
            {
                int id = q[0] & 15, used;
                if ((q[0] >> 4) != 0 || id > 3)
                {
                    c->hdr_err = LJ92_E_DHT;
                    return 0;
                }
                used = lj92_table(&lj92_tab[id], q + 1, (int) (qe - q - 1));
                if (!used)
                {
                    c->hdr_err = LJ92_E_DHT;
                    return 0;
                }
                c->tables++;
                q += 1 + used;
            }
        }
        else if (marker == 0xC3)
        {
            if (len < 8)
            {
                c->hdr_err = LJ92_E_SOF;
                return 0;
            }
            c->precision = p[4];
            c->height = (p[5] << 8) | p[6];
            c->width = 2 * ((p[7] << 8) | p[8]);
            c->comps = p[9];
            if (c->comps != 2 || len < 8 + 3 * 2 || c->precision < 2 || c->precision > 16)
            {
                c->hdr_err = LJ92_E_SOF;
                return 0;
            }
            for (i = 0; i < 2; i++)
            {
                ids[i] = p[10 + 3 * i];
                if (p[11 + 3 * i] != 0x11)
                {
                    c->hdr_err = LJ92_E_SOF;
                    return 0;
                }
            }
            have_sof = 1;
        }
        else if (marker == 0xDD)
        {
            if (len >= 4 && ((p[4] << 8) | p[5]))
            {
                c->hdr_err = LJ92_E_SOS;            /* restart intervals are not expected */
                return 0;
            }
        }
        else if (marker == 0xDA)
        {
            int ns = p[4];
            if (!have_sof)
            {
                c->hdr_err = LJ92_E_SOF;
                return 0;
            }
            if (ns != 2 || len < 6 + 2 * ns)
            {
                c->hdr_err = LJ92_E_SOS;
                return 0;
            }
            for (i = 0; i < 2; i++)
            {
                int td = p[6 + 2 * i] >> 4;
                if (p[5 + 2 * i] != ids[i] || td > 3 || !lj92_tab[td].present)
                {
                    c->hdr_err = LJ92_E_SOS;
                    return 0;
                }
                sel[i] = td;
            }
            c->predictor = p[5 + 2 * ns];
            c->point = p[7 + 2 * ns] & 15;
            if (c->predictor < 1 || c->predictor > 7 || c->point)
            {
                c->hdr_err = LJ92_E_SOS;
                return 0;
            }
            p += 2 + len;
            break;
        }
        else if (marker == 0xD9 || (marker >= 0xC0 && marker <= 0xCF))
        {
            c->hdr_err = marker == 0xD9 ? LJ92_E_MARKER : LJ92_E_SOF;
            return 0;
        }
        p += 2 + len;
    }
    if (c->width < 2 || c->width > LJ92_MAX_W || c->height < 1 || c->x0 < 0 || (c->x0 & 7) || c->y0 < 0
        || c->x0 + c->width > c->raw_w || c->y0 + c->height > c->raw_h)
    {
        c->hdr_err = LJ92_E_SIZE;
        return 0;
    }

    c->scan_at = (int) (p - c->jpg);
    b.p = p;
    b.end = end;
    b.acc = 0;
    b.n = 0;
    b.past = 0;
    b.marker = 0;
    b.marker_p = 0;
    {
        const int w = c->width, pr = c->predictor;
        const int lines = c->lines_max > 0 && c->lines_max < c->height ? c->lines_max : c->height;
        const struct lj92_huff * h0 = &lj92_tab[sel[0]], * h1 = &lj92_tab[sel[1]];
        int y, x, err = 0;
        for (y = 0; y < lines && !err; y++)
        {
            for (x = 0; x < w && !err; x++)
            {
                int d = lj92_diff(&b, (x & 1) ? h1 : h0, &err), px;
                if (x < 2)
                {
                    /* the first sample of each component in a line: from above; in the first line, the middle */
                    px = y ? lj92_prev[x] : 1 << (c->precision - 1);
                }
                else if (y == 0 || pr == 1)
                {
                    px = lj92_cur[x - 2];
                }
                else
                {
                    int ra = lj92_cur[x - 2], rb = lj92_prev[x], rc = lj92_prev[x - 2];
                    switch (pr)
                    {
                        case 2: px = rb; break;
                        case 3: px = rc; break;
                        case 4: px = ra + rb - rc; break;
                        case 5: px = ra + ((rb - rc) >> 1); break;
                        case 6: px = rb + ((ra - rc) >> 1); break;
                        default: px = (ra + rb) >> 1; break;
                    }
                }
                lj92_cur[x] = (uint16_t) ((px + d) & 0xFFFF);
            }
            if (err)
            {
                break;
            }
            if (b.past > b.n)
            {
                /* the bits the last samples took were past the data */
                err = LJ92_D_DATA;
                break;
            }
            if (c->out)
            {
                memcpy(c->out + (size_t) y * w, lj92_cur, (size_t) w * 2);
            }
            if (c->raw)
            {
                lj92_raw_line(c, c->y0 + y, lj92_rawline, w);
            }
            for (x = 0; x < w; x++)
            {
                if (c->raw && lj92_cur[x] != lj92_rawline[x])
                {
                    if (!c->mismatch)
                    {
                        c->bad_line = y;
                        c->bad_col = x;
                        c->bad_got = lj92_cur[x];
                        c->bad_want = lj92_rawline[x];
                    }
                    c->mismatch++;
                }
                lj92_prev[x] = lj92_cur[x];
            }
            c->samples += (uint32_t) w;
            c->lines = y + 1;
            if (c->yield && (y & 63) == 63)
            {
                c->yield();
            }
        }
        c->dec_err = err;
    }
    /* the marker after the scan: where the reader met it, or the next FF xx (xx not 0) after the bytes it read */
    if (!c->dec_err && c->lines == c->height)
    {
        if (b.marker)
        {
            c->end_marker = b.marker;
            c->end_at = (int) (b.marker_p - c->jpg);
        }
        else
        {
            const uint8_t * q = b.p;
            while (q + 1 < end && !(q[0] == 0xFF && q[1] != 0 && q[1] != 0xFF))
            {
                q++;
            }
            if (q + 1 < end)
            {
                c->end_marker = 0xFF00 | q[1];
                c->end_at = (int) (q - c->jpg);
            }
        }
    }
    return 1;
}

#endif
