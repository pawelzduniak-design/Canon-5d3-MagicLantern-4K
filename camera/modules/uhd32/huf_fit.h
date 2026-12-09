#ifndef _huf_fit_h_
#define _huf_fit_h_

/* A Huffman table for the camera's lossless encoder, made for a histogram. Plain C with nothing of the camera
 * in it: tools/huf_test.c runs this file as it stands on the PC (tools/huf_test.py checks the results).
 *
 * The encoder writes a pixel as the category of its difference to the neighbour of the same colour (how many
 * bits the difference has: 0 to 14) in a Huffman code, and that many bits after it. Canon's table (ROM
 * 0xFFEA9BEC) has its shortest code, 2 bits, for differences of 6 bits: 14-bit data with its noise.
 *
 * The table made here is the cheapest one for the histogram that keeps to this:
 *   - no code shorter than 2 bits or longer than 10, and the code of all ones not used (as in Canon's table);
 *   - no category with a longer code than huf_limit[] says. With these limits a difference of up to 8 bits
 *     costs at most 11 bits with its code - as it does with Canon's table - and a difference of more bits costs
 *     no more than with Canon's table. A frame in which no difference has more than 8 bits therefore takes at
 *     most 11 bits a pixel whatever the picture is, also when the picture is no longer the one the table was
 *     made for. The recorder's memory for a frame holds 85 % of 14 bits a pixel = 11.9 bits a pixel.
 */
#define HUF_SYMS        15
#define HUF_MINLEN      2
#define HUF_MAXLEN      10
#define HUF_UNITS       (1 << HUF_MAXLEN)       /* the code space, counted in codes of the longest length */

/* code lengths of Canon's table for the categories 0 to 14 */
static const unsigned char huf_canon[HUF_SYMS] = { 5, 6, 5, 4, 3, 3, 2, 3, 3, 4, 5, 8, 7, 9, 10 };
/* the longest code a category may get: 11 bits less the category up to 8 bits, Canon's length above */
static const unsigned char huf_limit[HUF_SYMS] = { 10, 10, 9, 8, 7, 6, 5, 4, 3, 4, 5, 8, 7, 9, 10 };
/* version 25: the "table U" (handover/BUILD_ORDER_v25.md, H54): every category may get any length of 2 to 10 bits.
   On frames the camera recorded it takes 88.9-93.7 % of what the table with the limits takes (PC,
   docs/firmware-re/2026-12-06-rezerwy/table_variants.txt); the guarantee of 11 bits a pixel is gone (its dearest pixel
   takes up to 22 bits), so the recorder watches the frames' size (lossless_test.h, guard_bytes, table_safe). */
static const unsigned char huf_free[HUF_SYMS] = { 10, 10, 10, 10, 10, 10, 10, 10, 10, 10, 10, 10, 10, 10, 10 };

static unsigned huf_cost[2][HUF_UNITS];                 /* cheapest so far, with at most that much code space */
static unsigned char huf_pick[HUF_SYMS][HUF_UNITS];     /* the length a category gets there */

/* the category of a difference */
static int huf_cat(int d)
{
    unsigned m = d < 0 ? (unsigned) -d : (unsigned) d;
    int c = 0;
    while (m)
    {
        c++;
        m >>= 1;
    }
    return c;
}

/* bits the differences of the histogram take with these code lengths: the codes and the bits after them */
static unsigned huf_bits(const unsigned * hist, const unsigned char * len)
{
    unsigned bits = 0;
    int i;
    for (i = 0; i < HUF_SYMS; i++)
    {
        bits += hist[i] * (unsigned) (len[i] + i);
    }
    return bits;
}

/* hist[15]: how many differences of each category (all together fewer than 2^24).
 * Gives len[15], the code lengths, and bank[48], the table as the encoder takes it: 16 bytes, how many codes
 * of each length 1 to 16; then the categories, shortest code first; the rest 0.
 * Returns 1; or 0 with nothing to be used.
 * How: for one category after the other, the cheapest way to give it and those before it their codes within
 * b units of the code space, for every b (a code of l bits takes 2^(10-l) units; 1024 units less one are to be
 * had, so that the code of all ones stays free). */
static int huf_build_lim(const unsigned * hist, unsigned char * len, unsigned char * bank, const unsigned char * lim);

static int huf_build(const unsigned * hist, unsigned char * len, unsigned char * bank)
{
    return huf_build_lim(hist, len, bank, huf_limit);
}

/* version 25: the same with the longest code of every category from lim[] (huf_limit or huf_free) */
static int huf_build_lim(const unsigned * hist, unsigned char * len, unsigned char * bank, const unsigned char * lim)
{
    unsigned * prev = huf_cost[0], * next = huf_cost[1], * swap;
    unsigned total = 0, used = 0;
    int i, b, l, pos = 16;

    for (i = 0; i < HUF_SYMS; i++)
    {
        if (hist[i] > 0x00FFFFFF)
        {
            return 0;
        }
        total += hist[i];
        if (total > 0x00FFFFFF)
        {
            return 0;                   /* the sums below would not fit */
        }
    }
    for (b = 0; b < HUF_UNITS; b++)
    {
        prev[b] = 0;
    }
    for (i = 0; i < HUF_SYMS; i++)
    {
        for (b = 0; b < HUF_UNITS; b++)
        {
            unsigned best = 0xFFFFFFFF;
            unsigned char pick = 0;
            /* from the longest code allowed to the shortest; of two that cost the same, the shorter is kept */
            for (l = lim[i]; l >= HUF_MINLEN; l--)
            {
                int u = HUF_UNITS >> l;
                if (u > b)
                {
                    break;              /* shorter codes take more still */
                }
                if (prev[b - u] != 0xFFFFFFFF)
                {
                    unsigned c = prev[b - u] + hist[i] * (unsigned) l;
                    if (c <= best)
                    {
                        best = c;
                        pick = (unsigned char) l;
                    }
                }
            }
            next[b] = best;
            huf_pick[i][b] = pick;
        }
        swap = prev;
        prev = next;
        next = swap;
    }
    if (prev[HUF_UNITS - 1] == 0xFFFFFFFF)
    {
        return 0;
    }
    b = HUF_UNITS - 1;
    for (i = HUF_SYMS - 1; i >= 0; i--)
    {
        l = huf_pick[i][b];
        if (l < HUF_MINLEN || l > lim[i] || (HUF_UNITS >> l) > b)
        {
            return 0;
        }
        len[i] = (unsigned char) l;
        b -= HUF_UNITS >> l;
    }

    for (i = 0; i < 48; i++)
    {
        bank[i] = 0;
    }
    for (i = 0; i < HUF_SYMS; i++)
    {
        bank[len[i] - 1]++;
        used += HUF_UNITS >> len[i];
    }
    for (l = 1; l <= 16; l++)
    {
        for (i = 0; i < HUF_SYMS; i++)
        {
            if (len[i] == l)
            {
                bank[pos++] = (unsigned char) i;
            }
        }
    }
    if (pos != 16 + HUF_SYMS || used > HUF_UNITS - 1)
    {
        return 0;
    }
    return 1;
}

#endif
