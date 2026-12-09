/* PC stand-in test of the test module's log writing (version 24.6): the real block of modules/uhd32/uhd32.c
   (out[], out_str, LOG, out_reads_back, out_flush; cut out by pc_test_log.py into log_block.inc) against two
   files in memory, the SD card's log and the CF card's spare file, with the faults seen or thought of:
   a write that returns an error, a write that returns its size but leaves zeros (camera 2026-12-06: the file's
   length grew, the data were not there), a file that does not open, the recorder busy. */
#include <stdio.h>
#include <string.h>
#include <stdint.h>

#define FILE            struct mlfile
#define VERSION         "24.6"
#define LOG_FILE        "UHD32.LOG"
#define OUT_SIZE        40960
#define O_RDONLY        0
#define O_RDWR          2
#define O_SYNC          0x1000

struct mlfile { char data[400000]; int len; int pos; int is_sd; };
static struct mlfile sd, cf;
static int sd_mode = 0;                 /* 0 good, 1 a write returns -1, 2 a write returns its size and leaves zeros, 3 does not open */
static int sd_bad_from = 0;             /* the fault begins with this write (counted from 1) */
static int sd_writes = 0, sd_opens = 0;
static int rec_state = 0;
/* version 24.6: the driver's read latch. sd_mode 4: the write counted sd_bad_from fails and leaves the latch up;
   every write fails while it is up; sd_unlatch() takes it down (uhd32.c has the real one before the block) */
static int latch = 0;
static int sd_cleared = 0, sd_cleared_log = 0;
static int sd_unlatch(void) { if (latch) { latch = 0; sd_cleared++; return 1; } return 0; }

struct mlv_lite_status { int size; int state; };
static int mlv_lite_get_status(struct mlv_lite_status * s) { s->state = rec_state; return 1; }

static struct mlfile * by_name(const char * name) { return strcmp(name, LOG_FILE) == 0 ? &sd : &cf; }
static int sd_bad(void) { return sd_mode && sd_writes + 1 >= sd_bad_from; }

static FILE * FIO_CreateFileOrAppend(const char * name)
{
    struct mlfile * f = by_name(name);
    if (f == &sd)
    {
        sd_opens++;
        if (sd_mode == 3 && sd_bad())
        {
            sd_writes++;                /* counted as the write it would have been */
            return 0;
        }
    }
    f->pos = f->len;
    return f;
}
static FILE * FIO_OpenFile(const char * name, int flags) { struct mlfile * f = by_name(name); (void) flags; f->pos = 0; return f; }
static void FIO_CloseFile(FILE * f) { (void) f; }
static int FIO_GetFileSize(const char * name, uint32_t * size) { *size = (uint32_t) by_name(name)->len; return 0; }
static int64_t FIO_SeekSkipFile(FILE * f, int64_t off, int whence) { (void) whence; f->pos = (int) off; return off; }
static int FIO_ReadFile(FILE * f, void * p, size_t n)
{
    if (f->pos + (int) n > f->len) return -1;
    memcpy(p, f->data + f->pos, n);
    f->pos += (int) n;
    return (int) n;
}
static int FIO_WriteFile(FILE * f, const void * p, size_t n)
{
    if (f == &sd)
    {
        int bad = sd_bad();
        sd_writes++;
        if (sd_mode == 4 && sd_writes == sd_bad_from) latch = 1;
        if (latch) return -1;
        if (bad && sd_mode == 1) return -1;
        if (bad && sd_mode == 2)
        {
            memset(f->data + f->pos, 0, n);     /* the length grows, the data are not there */
            f->pos += (int) n;
            if (f->pos > f->len) f->len = f->pos;
            return (int) n;
        }
    }
    memcpy(f->data + f->pos, p, n);
    f->pos += (int) n;
    if (f->pos > f->len) f->len = f->pos;
    return (int) n;
}

#include "log_block.inc"

static int ok_n = 0, bad_n = 0;
static void expect(int cond, const char * what)
{
    printf("   %s: %s\n", cond ? "ok" : "FAILED", what);
    if (cond) ok_n++; else bad_n++;
}

static char all[400000];
static int all_len;

static void reset(int mode, int from)
{
    memset(&sd, 0, sizeof(sd));
    memset(&cf, 0, sizeof(cf));
    sd.is_sd = 1;
    sd_mode = mode; sd_bad_from = from; sd_writes = 0; sd_opens = 0; rec_state = 0;
    out_pos = 0; out_lost = 0;
    out_writes = out_fail = out_fail_at = out_fail_ret = out_fail_len = out_cf = 0;
    latch = 0; sd_cleared = sd_cleared_log = 0; out_again = 0;
    all_len = 0;
}

/* five log writes of different sizes; everything logged is kept in all[] */
static void five(void)
{
    static const int lines[5] = { 3, 120, 1, 400, 37 };
    for (int w = 0; w < 5; w++)
    {
        for (int i = 0; i < lines[w]; i++)
        {
            char l[224];
            snprintf(l, sizeof(l), "write %d line %d: d 126968 4224bee0 26a9 3d 5d90fa80 308c 3d 16e0fd00 2 16ed5640\n", w + 1, i);
            LOG("%s", l);
            memcpy(all + all_len, l, strlen(l));
            all_len += (int) strlen(l);
        }
        out_flush();
    }
}

/* what the CF file holds after its head line */
static const char * cf_body(int * len)
{
    const char * p = cf.len ? strstr(cf.data + 1, "=====\n") : 0;
    if (!p) { *len = 0; return cf.data; }
    p += 6;
    *len = cf.len - (int) (p - cf.data);
    return p;
}

int main(void)
{
    int n;
    const char * b;

    printf("scenario good card\n");
    reset(0, 0); five();
    expect(sd.len == all_len && memcmp(sd.data, all, all_len) == 0, "the SD file holds everything logged");
    expect(cf.len == 0 && out_fail == 0 && out_cf == 0 && out_writes == 5, "no spare file, 5 writes, none failed");

    printf("scenario a write returns an error from the third on\n");
    reset(1, 3); five();
    b = cf_body(&n);
    expect(out_fail == 3 && out_fail_at == 3 && out_fail_ret == -1 && out_cf == 3, "3 writes failed, the first was write 3 and returned -1");
    expect(sd.len + n == all_len && memcmp(sd.data, all, sd.len) == 0 && memcmp(b, all + sd.len, n) == 0,
        "SD file + spare file = everything logged, in order");
    expect(strstr(cf.data, "===== uhd32 24.6: log writes the SD card did not keep; the first: write 3, returned -1 of ") != 0, "the spare file's head line");

    printf("scenario a write returns its size and leaves zeros from the third on (as on the camera)\n");
    reset(2, 3); five();
    b = cf_body(&n);
    {
        int good = 0;
        while (good < sd.len && sd.data[good]) good++;
        expect(out_fail == 3 && out_fail_at == 3 && out_fail_ret == out_fail_len && out_fail_len > 0 && out_cf == 3,
            "3 writes found by reading back; the first was write 3 and had returned its size");
        expect(sd.len == all_len && good + n == all_len && memcmp(sd.data, all, good) == 0 && memcmp(b, all + good, n) == 0,
            "the SD file's good part + spare file = everything logged");
    }

    printf("scenario the SD file does not open from the second write on\n");
    reset(3, 2); five();
    b = cf_body(&n);
    expect(out_fail == 4 && out_fail_at == 2 && out_fail_ret == -1 && out_cf == 4, "4 writes failed, the first was write 2");
    expect(sd.len + n == all_len && memcmp(b, all + sd.len, n) == 0, "SD file + spare file = everything logged");

    printf("scenario the recorder is busy\n");
    reset(0, 0);
    rec_state = 1;
    LOG("kept for later\n");
    out_flush();
    expect(sd.len == 0 && out_pos == 15 && out_writes == 0, "nothing written while the recorder is not idle, the text stays");
    rec_state = 0;
    out_flush();
    expect(sd.len == 15 && memcmp(sd.data, "kept for later\n", 15) == 0 && out_pos == 0 && out_fail == 0, "written once the recorder is idle");

    printf("scenario the driver's read latch comes up in the third write (version 24.6)\n");
    reset(4, 3); five();
    expect(out_fail == 0 && out_again == 1 && sd_cleared == 1 && sd_cleared_log == 1 && cf.len == 0,
        "the third write failed, the latch was cleared, the second try went through; no spare file");
    expect(sd.len == all_len && memcmp(sd.data, all, all_len) == 0, "the SD file holds everything logged");

    printf("scenario the latch is up before a write (version 24.6)\n");
    reset(0, 0);
    latch = 1;
    five();
    expect(out_fail == 0 && out_again == 0 && sd_cleared == 1 && sd_cleared_log == 1 && cf.len == 0
        && sd.len == all_len && memcmp(sd.data, all, all_len) == 0, "cleared before the first write; everything on the SD card");

    printf("scenario a write shorter than the bytes read back\n");
    reset(0, 0);
    LOG("abc\n");
    out_flush();
    LOG("%s", "0123456789abcdef0123\n");
    out_flush();
    expect(out_fail == 0 && sd.len == 25 && cf.len == 0, "4 bytes, then 21 bytes: both read back");

    printf("%d checks ok, %d FAILED\n", ok_n, bad_n);
    return bad_n ? 1 : 0;
}
