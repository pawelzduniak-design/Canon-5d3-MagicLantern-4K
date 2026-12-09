#ifndef _rows_copy_h_
#define _rows_copy_h_

#ifndef ROWS_COPY_ATTR
#define ROWS_COPY_ATTR
#endif

/* "Raw rows" of the UHD test, version 5 (mlv_lite.c): rows of the raw frame copied as they are.
 * Plain C, no camera in it: the same file is compiled for the PC by tools/rows_test.py and compared there
 * with a copy made byte by byte.
 *
 * In the file, a frame with raw rows is (offsets from the start of its VIDF block):
 *     0   the VIDF header (32 bytes); its frameSpace says where the lossless JPEG begins: at 32 + frameSpace
 *    32   ROWS_TAG_WORDS words: ROWS_MAGIC, the number of raw rows, the bytes of a row, and how many
 *         bytes after offset 64 the first raw row begins (0 to 3)
 *    64 + that   the raw rows, one after the other, 14 bit packed as in the camera's raw frame
 *    32 + frameSpace   the lossless JPEG of the rows above them (it is that many rows less high than the
 *         frame of the RAWI block)
 * tools/mlv_frame.py puts the two parts together. */
#define ROWS_MAGIC      0x574F5252      /* "RROW" */
#define ROWS_TAG_WORDS  4
#define ROWS_GAP        64              /* bytes between the place of the raw rows and the encoder's output: the rows begin
                                           up to 3 bytes in, and the encoder's memory has to start on a multiple of 64 */
#define ROWS_LESS       4096            /* ... and the encoder's memory is this much smaller for it (a multiple of 4096) */

/* Version 10: rows written to their place in the frame by the capture itself (nothing copied). Then they are
 * WHOLE rows of the raw frame (all its pixels, not only the recorded ones), and the tag is:
 *    32   CAPROWS_MAGIC, the number of raw rows, the bytes of a row (of the raw frame), and a word with
 *         bits 0-7: how many bytes after offset 64 the first raw row begins (0 to 63),
 *         bits 16-31: the pixel of a row that is the first recorded one
 * The lossless JPEG begins at 32 + frameSpace as before (frameSpace - 32 is a multiple of 4096 here).
 * CAPROWS_NONE: the same layout, but nobody wrote the rows (a control clip: they hold no picture). */
#define CAPROWS_MAGIC   0x32574F52      /* "ROW2" */
#define CAPROWS_NONE    0x30574F52      /* "ROW0" */

/* rows_copy: `bytes` bytes from `src` to `dst`, where dst - src is a multiple of 4 (the recorder begins the
 * raw rows up to 3 bytes into their place for that: a row of the raw frame taken from a multiple of 8
 * pixels starts on an even byte, often not on a multiple of 4). All but a few bytes at both ends then go
 * as whole aligned words. Nothing outside the two ranges is read or written. */
static void ROWS_COPY_ATTR rows_copy(uint8_t * dst, const uint8_t * src, int bytes)
{
    while (bytes > 0 && ((uint32_t) (uintptr_t) src & 3))
    {
        *dst++ = *src++;
        bytes--;
    }
    {
        uint32_t * d = (uint32_t *) dst;
        const uint32_t * s = (const uint32_t *) src;
        int words = bytes >> 2;
        while (words >= 8)
        {
            d[0] = s[0]; d[1] = s[1]; d[2] = s[2]; d[3] = s[3];
            d[4] = s[4]; d[5] = s[5]; d[6] = s[6]; d[7] = s[7];
            d += 8; s += 8; words -= 8;
        }
        while (words-- > 0)
        {
            *d++ = *s++;
        }
        dst = (uint8_t *) d;
        src = (const uint8_t *) s;
    }
    for (bytes &= 3; bytes > 0; bytes--)
    {
        *dst++ = *src++;
    }
}

/* Can `rows` rows at the bottom of a frame of res_x x res_y be raw rows? The encoder's memory has to start
 * on a multiple of 64 bytes and its size has to stay a multiple of 4096 (mlv_lite.c, compress_task), so
 * the rows have to make a multiple of 4096 bytes; a row has to be whole words (then every row has the
 * alignment of the first, given a raw frame whose rows are whole words apart: the recorder looks at that);
 * the Bayer pattern needs an even number of rows; and the encoder has to be left with at least half of
 * the frame. */
static int rows_fit(int rows, int res_x, int res_y, int bits_per_pixel)
{
    int row_bytes = res_x * 14 / 8;
    return rows > 0 && bits_per_pixel == 14 && (res_x & 7) == 0 && (row_bytes & 3) == 0 && (rows & 1) == 0
        && rows * 2 <= res_y && ((rows * row_bytes) & 0xFFF) == 0;
}

#endif
