#ifndef _rows_pick_h_
#define _rows_pick_h_

/* uhd32, version 5: how many rows of a frame are left to the processor ("raw rows") so that the encoder,
 * which gets the rest, is done within a frame period. Plain C, no camera in it: tools/rows_test.py
 * compiles this file for the PC and goes through it with every figure in reach.
 * Only 32-bit arithmetic (a module has no 64-bit division): the figures are kept below 2^31 by the limits
 * in rows_enc_row / rows_copy_row.
 *
 * What it works with:
 *   period      the frame period the clip will have, us
 *   enc_row     the encoder's time for one row, in 1/1000 us, from a measurement: a whole frame's
 *               compression divided by its rows
 *   copy_row    the copy's time for one row, in 1/1000 us, as it took on the camera: asked for ... done,
 *               so the waiting for the processor is in it
 * Both run at the same time, so a frame takes the longer of the two. The answer is the smallest number of
 * rows (of ROWS_MIN, ROWS_MIN + ROWS_STEP ... ROWS_MAX) with which that is ROWS_MARGIN below the frame
 * period - the smallest, because every raw row is three times the bytes of a compressed one. If none does,
 * the number with which a frame takes the shortest, and *fits = 0.
 * ROWS_STEP: the rows have to make a multiple of 4096 bytes (rows_copy.h), which 64 rows of 3840 pixels do. */
#define ROWS_STEP       64
#define ROWS_MIN        128
#define ROWS_MAX        320
#define ROWS_MARGIN     2000            /* us: what is not known is how much the copy slows the encoder down */
#define ROWS_ENC_SPREAD 700             /* us: the longest compression of a clip against the mean (the camera, 2026-12-02) */
#define ROWS_COPY_GUESS 84000           /* 1/1000 us a row before anything is measured: 6720 bytes at 80 MB/s */
#define ROWS_US_LIMIT   400000          /* a measured time above this is taken as this (0.4 s: far beyond any frame period) */

/* the frame time by the two figures, us: the longer of encoder and copy */
static int rows_frame_us(int rows, int res_y, int enc_row, int copy_row)
{
    int enc = (enc_row / 8 * (res_y - rows) + 62) / 125;        /* enc_row * rows / 1000 without leaving 32 bits */
    int copy = (copy_row / 8 * rows + 62) / 125;
    return enc > copy ? enc : copy;
}

static int rows_pick(int period, int res_y, int enc_row, int copy_row, int * fits)
{
    int best = 0, best_us = 0;
    for (int rows = ROWS_MIN; rows <= ROWS_MAX; rows += ROWS_STEP)
    {
        int us = rows_frame_us(rows, res_y, enc_row, copy_row);
        if (us <= period - ROWS_MARGIN)
        {
            *fits = 1;
            return rows;
        }
        if (!best || us < best_us)
        {
            best = rows;
            best_us = us;
        }
    }
    *fits = 0;
    return best;
}

/* enc_row from a compression of `rows_compressed` rows that took `us` on average */
static int rows_enc_row(int us, int rows_compressed)
{
    if (us > ROWS_US_LIMIT) us = ROWS_US_LIMIT;
    return (rows_compressed > 0 && us > 0) ? (us + ROWS_ENC_SPREAD) * 1000 / rows_compressed : 0;
}

/* copy_row from copies of `rows` rows that took `us` on average */
static int rows_copy_row(int us, int rows)
{
    if (us > ROWS_US_LIMIT) us = ROWS_US_LIMIT;
    return (rows > 0 && us > 0) ? us * 1000 / rows : 0;
}

#endif
