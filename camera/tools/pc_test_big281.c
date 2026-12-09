/* PC test of version 28.1 (E123): the recorder's 4 GB limit per card, on the REAL code of mlv_lite.c - write_frames_to_card
 * and the block at the start of a clip that sets the limit (chunk_pre / chunk_big) - cut out by tools/pc_test_big281.py and
 * run against two cards that behave as exFAT (a file grows past 4 GB) or FAT32 (the write that would pass 4 GB - 1 takes only
 * what is left: what the 5D3 does, mlv_lite.c "5D3 writes exactly 4294967295 at the 4GB limit"). A clip: frames of 6.5 MB,
 * the two cards in turns, until each has taken 9 GB. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#define LOSSLESS_TEST_PROVIDER
#include "lossless_test.h"

#define MAX_WRITER_THREADS 2
#define GUARDED_BY(x)
#define REQUIRES(x)
#define MAX_PATH 64
static struct lossless_test the_lt;
struct lossless_test * lossless_test5_get(void) { return &the_lt; }

/* the two cards: 0 exFAT, 1 FAT32 */
static int fs_of[2];
typedef struct { int card, chunk; int64_t size, pos; } simf_t;    /* version 28.5: pos (the file may be set back) */
static simf_t files[2][16];
static int n_chunks[2], fails_at_limit[2], covers[2], splits[2], removes = 0;
static int64_t biggest[2];
static int bytes_ok = 0;              /* every byte asked for lies in a file of its card */

static int64_t written_total[MAX_WRITER_THREADS], written_chunk[MAX_WRITER_THREADS];
static int chunk_frame_count[MAX_WRITER_THREADS];
static char raw_movie_filename[MAX_PATH] = "A:/DCIM/100EOS5D/M08-1200.MLV";
static char chunk_filename[MAX_WRITER_THREADS][MAX_PATH];
static int card_spanning = 1, writing_queue_head = 0, writing_queue_tail = 0, next_chunk_n = 0;

/* version 28.5 (E130): the SD driver's read latch - at the sim_glitch_at-th SD write of a group it comes up and every SD write
   takes only sim_glitch_ret bytes until sd254_unlatch clears it; sim_sticky: it comes up again at every later write */
static int sim_sd_writes = 0, sim_glitch_at = -1, sim_glitch_ret = 0, sim_sticky = 0, sim_latch = 0, sim_unlatches = 0, seeks = 0;
static int FIO_WriteFile(FILE * fp, void * ptr, int n)
{
    simf_t * f = (simf_t *) fp;
    (void) ptr;
    if (f->card == 1 && n > 4096)
    {
        sim_sd_writes++;
        if (sim_glitch_at >= 0 && (sim_sd_writes == sim_glitch_at || (sim_sticky && sim_sd_writes > sim_glitch_at)))
        {
            sim_latch = 1;
        }
        if (sim_latch)
        {
            f->pos += sim_glitch_ret > 0 ? sim_glitch_ret : 0;
            if (f->pos > f->size) f->size = f->pos;
            return sim_glitch_ret;
        }
    }
    if (fs_of[f->card] == 1 && f->pos + n > 0xFFFFFFFFLL)
    {
        int got = (int) (0xFFFFFFFFLL - f->pos);
        f->pos = 0xFFFFFFFFLL;
        if (f->pos > f->size) f->size = f->pos;
        fails_at_limit[f->card]++;
        return got;
    }
    f->pos += n;
    if (f->pos > f->size) f->size = f->pos;
    if (f->size > biggest[f->card]) biggest[f->card] = f->size;
    return n;
}
static int sd254_unlatch(void) { if (sim_latch) { sim_latch = 0; sim_unlatches++; return 1; } return 0; }
static void msleep(int ms) { (void) ms; }
static int64_t FIO_SeekSkipFile(FILE * fp, int64_t pos, int whence)
{
    simf_t * f = (simf_t *) fp;
    (void) whence;
    seeks++;
    f->pos = pos;
    return pos;
}
static void FIO_CloseFile(FILE * fp) { (void) fp; }
static int FIO_RemoveFile(const char * name) { (void) name; removes++; return 0; }
static void finish_chunk(FILE * f, int thread) { (void) f; (void) thread; }
static void cover_incomplete_block(FILE * f, int thread)
{
    simf_t * s = (simf_t *) f;
    (void) thread;
    covers[s->card]++;
}
static void split246_begin(int thread) { splits[thread]++; }
static void split246_mid(int thread) { (void) thread; }
static void split246_end(int thread) { (void) thread; }
static int reserve_mlv_chunk(void) { return ++next_chunk_n; }
static void get_next_chunk_file_name(char * base, int chunk, char * out, int thread)
{
    snprintf(out, MAX_PATH, "%c:%s.M%02d", thread ? 'B' : 'A', base + 2, chunk - 1);
}
/* the next file with its headers (written_chunk set to the headers' size) */
static FILE * next254(const char * name, int chunk, int thread)
{
    simf_t * f = &files[thread][n_chunks[thread]];
    (void) name;
    (void) chunk;
    f->card = thread;
    f->chunk = n_chunks[thread]++;
    f->size = f->pos = 512;
    written_chunk[thread] = 512;
    return (FILE *) f;
}

#define SD285_RETRIES 8                  /* version 28.5: as mlv_lite.c */
#include "big_cut.inc"                  /* file_size_limit, write_frames_to_card and clip_limits() of mlv_lite.c */

static int oks = 0, fails = 0;
static void expect(int ok, const char * what)
{
    printf("   %s %s\n", ok ? "ok  " : "FAILED", what);
    if (ok) oks++; else fails++;
}

/* a clip with these cards and settings: the result per card */
static void clip(int fs_cf, int fs_sd, int pre, int big, const char * what)
{
    static uint8_t frame[16];
    FILE * pf[2];
    int64_t asked[2] = { 0, 0 };
    char line[300];
    fs_of[0] = fs_cf;
    fs_of[1] = fs_sd;
    memset(files, 0, sizeof(files));
    memset(n_chunks, 0, sizeof(n_chunks));
    memset(fails_at_limit, 0, sizeof(fails_at_limit));
    memset(covers, 0, sizeof(covers));
    memset(splits, 0, sizeof(splits));
    memset(biggest, 0, sizeof(biggest));
    the_lt.chunk_pre = (uint32_t) pre;
    the_lt.chunk_big = (uint32_t) big;
    the_lt.big_fail_n[0] = the_lt.big_fail_n[1] = 0;
    the_lt.sd_wr_fail_n = the_lt.sd_wr_latch_n = the_lt.sd_wr_retry_ok = 0;   /* version 28.5 (sd_wr_retry_n: set by the case) */
    the_lt.sd_wr_first_ret = 0;
    sim_sd_writes = sim_latch = sim_unlatches = seeks = 0;
    for (int t = 0; t < 2; t++)
    {
        written_total[t] = written_chunk[t] = 0;
        file_size_limit[t] = 0;         /* a fresh power-on (the recorder keeps it from clip to clip) */
        pf[t] = next254("", 0, t);
        written_total[t] = 0;
    }
    clip_limits();
    for (int i = 0; asked[0] < 9LL * 1024 * 1024 * 1024 || asked[1] < 9LL * 1024 * 1024 * 1024; i++)
    {
        int t = i & 1, size = 6815744;
        if (!write_frames_to_card(&pf[t], frame, size, 1, t))
        {
            break;
        }
        asked[t] += size;
    }
    snprintf(line, sizeof(line), "%s: CF %d files (largest %.2f GB, writes cut at the limit %d, big_fail_n %d), SD %d files (largest "
        "%.2f GB, cut %d, big_fail_n %d)", what, n_chunks[0], biggest[0] / 1e9, fails_at_limit[0], (int) the_lt.big_fail_n[0],
        n_chunks[1], biggest[1] / 1e9, fails_at_limit[1], (int) the_lt.big_fail_n[1]);
    printf("   %s\n", line);
    bytes_ok = 1;
    for (int t = 0; t < 2; t++)
    {
        int64_t sum = 0;
        for (int c = 0; c < n_chunks[t]; c++)
        {
            sum += files[t][c].size - 512;
        }
        /* a write cut at the limit is written again whole into the next file; its cut part stays in the full file */
        if (sum < asked[t])
        {
            bytes_ok = 0;
            printf("   card %d: %lld bytes in files for %lld asked\n", t, (long long) sum, (long long) asked[t]);
        }
    }
}

int main(void)
{
    printf("big281: the 4 GB limit per card on the real code of mlv_lite.c (write_frames_to_card, the clip's start)\n");
    clip(1, 1, 1, 0, "A both FAT32, chunk_pre, no card big (version 28 as it was)");
    expect(bytes_ok, "A: every byte in a file");
    expect(n_chunks[0] >= 3 && n_chunks[1] >= 3 && fails_at_limit[0] == 0 && fails_at_limit[1] == 0 && biggest[0] < 0x100000000LL
        && biggest[1] < 0x100000000LL, "A: both change their file BEFORE 4 GB, no write cut at the limit");
    clip(0, 0, 1, 3, "B both exFAT, both big (T0 passed on both)");
    expect(bytes_ok, "B: every byte in a file");
    expect(n_chunks[0] == 1 && n_chunks[1] == 1 && biggest[0] > 9e9 && biggest[1] > 9e9 && splits[0] == 0 && splits[1] == 0,
        "B: one file of more than 9 GB on each card, no change of file");
    clip(0, 0, 1, 1, "C both exFAT, only CF big");
    expect(bytes_ok, "C: every byte in a file");
    expect(n_chunks[0] == 1 && biggest[0] > 9e9 && n_chunks[1] >= 3 && biggest[1] < 0x100000000LL,
        "C: CF one file past 4 GB, SD changes its file before 4 GB as before");
    clip(1, 0, 1, 1, "D CF said big but FAT32 all the same");
    expect(bytes_ok, "D: every byte in a file");
    expect(fails_at_limit[0] == 1 && the_lt.big_fail_n[0] == 1 && covers[0] == 1 && n_chunks[0] >= 3 && biggest[0] <= 0xFFFFFFFFLL,
        "D: CF's write at 4 GB - 1 cut once, counted (big_fail_n), covered, the file changed; after it CF changes before the limit");
    expect(n_chunks[1] >= 3 && biggest[1] < 0x100000000LL && fails_at_limit[1] == 0, "D: SD (bit 1 off) changes its file before 4 GB");
    clip(1, 1, 0, 0, "E no chunk_pre (upstream): FAT32 both");
    expect(bytes_ok, "E: every byte in a file");
    expect(fails_at_limit[0] == 1 && fails_at_limit[1] == 1 && the_lt.big_fail_n[0] == 0 && n_chunks[0] >= 3,
        "E: the first file change by a write cut at the limit (upstream's way), not counted as big_fail (bits off)");
    /* ---- version 28.5 (E130): an SD write that fails before 4 GB (camera 2026-12-08 19:41: 44 s into T3, the clip ended) */
    {
        int64_t want = 0;                   /* what the SD card is asked for in a clip of B's kind: 6815744-byte groups to 9 GB */
        while (want < 9LL * 1024 * 1024 * 1024) want += 6815744;
        sim_glitch_at = 300; sim_glitch_ret = 71; sim_sticky = 0; the_lt.sd_wr_retry_n = 0;
        clip(0, 0, 1, 3, "F both exFAT and big; the SD driver's latch up at the 300th SD write (it takes 71 bytes)");
        expect(bytes_ok && n_chunks[1] == 1 && files[1][0].size - 512 == want, "F: the group written once more where it began: one "
            "SD file, every byte once, nothing more");
        expect(the_lt.sd_wr_fail_n == 1 && the_lt.sd_wr_first_ret == 71 && the_lt.sd_wr_latch_n == 1 && the_lt.sd_wr_retry_n == 1
            && the_lt.sd_wr_retry_ok == 1 && sim_unlatches == 1 && seeks == 1 && covers[1] == 0, "F: counted - failed 1 (returned "
            "71), latch 1, again 1, through 1; no cover, the clip goes on");
    }
    sim_glitch_at = 300; sim_glitch_ret = -1; sim_sticky = 1; the_lt.sd_wr_retry_n = 0;
    clip(0, 0, 1, 3, "G the SD card fails from its 300th write on (the latch up at every write)");
    expect(the_lt.sd_wr_fail_n == 1 && the_lt.sd_wr_retry_n == 1 && the_lt.sd_wr_retry_ok == 0 && covers[1] == 1,
        "G: written once more, failed again: as before 28.5 (covered, the card's writer stops)");
    sim_glitch_at = 300; sim_glitch_ret = 71; sim_sticky = 0; the_lt.sd_wr_retry_n = 8;
    clip(0, 0, 1, 3, "H as F, but 8 groups already written again in this clip");
    expect(the_lt.sd_wr_fail_n == 1 && the_lt.sd_wr_retry_n == 8 && the_lt.sd_wr_retry_ok == 0 && seeks == 0 && covers[1] == 1,
        "H: no ninth time: as before 28.5");
    sim_glitch_at = 300; sim_glitch_ret = 71; sim_sticky = 0; the_lt.sd_wr_retry_n = 0;
    clip(1, 1, 1, 0, "I both FAT32 (files change before 4 GB), the latch up at the 300th SD write");
    expect(bytes_ok && the_lt.sd_wr_retry_ok == 1 && n_chunks[1] >= 3 && biggest[1] < 0x100000000LL,
        "I: written again, and the SD card still changes its files before 4 GB");
    sim_glitch_at = -1; sim_glitch_ret = 0; sim_sticky = 0; the_lt.sd_wr_retry_n = 0;
    printf("\n%d checks ok, %d FAILED\n", oks, fails);
    return fails ? 1 : 0;
}
