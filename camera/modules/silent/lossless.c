#include "dryos.h"
#include "module.h"
#include "lens.h"
#include "raw.h"
#include "edmac.h"

struct TwoInTwoOutLosslessPath_args
{ 
  uint32_t * ResLockKey;
  uint32_t   ResLockKeySize;
  uint32_t * engio_cmd_1_prepare;
  uint32_t * engio_cmd_2_prepare;
  uint32_t * engio_cmd_pre_jpcore;
  uint32_t * engio_cmd_post_jpcore;
  uint32_t * engio_cmd_stop;
  uint32_t * engio_cmd_6_prepare;
  uint32_t * engio_cmd_7_prepare;
  uint32_t * engio_cmd_8_HIV_PPR;
  uint16_t * PPR_table;
  uint32_t * goes_to_obinteg_C0F0E000_size_0x188;
  uint32_t * goes_to_C0F21000_size_0x7E0;
  uint32_t * LuckyEnable_goes_to_C0F20000_size_0x1000;
  uint16_t   LuckyEnable;
  uint16_t   xRes;
  uint16_t   yRes;
  uint16_t   off_0x3E;
  uint32_t   SamplePrecision;
  uint32_t   off_0x44;
  uint32_t   RD1_Channel;
  uint32_t   RD1_StartFlags;
  uint32_t   RD1_Flags;
  uint32_t   RD1_Connection;
  void *     RD1_Address;
  uint32_t   RD1_Offset;
  uint32_t   RD2_Channel;
  uint32_t   RD2_StartFlags;
  uint32_t   RD2_Flags;
  uint32_t   RD2_Connection;
  void *     RD2_Address;
  uint32_t   RD2_Offset;
  uint32_t   WR1_Channel;
  uint32_t   WR1_StartFlags;
  uint32_t   WR1_Flags;
  uint32_t   WR1_Connection;
  struct memSuite * WR1_MemSuite;
  uint32_t   off_0x8C;
  uint32_t   WR2_Channel;
  uint32_t   WR2_StartFlags;
  uint32_t   WR2_Flags;
  uint32_t   WR2_Connection;
  void *     WR2_Address;
  uint32_t   WR2_Offset;
};

static struct TwoInTwoOutLosslessPath_args TTL_Args;
static struct LockEntry * TTL_ResLock = 0;
static struct semaphore * lossless_sem = 0;
static int verbose = 0;

/* ---- for the test module uhd32 (see lossless_test.h) ---- */
#define LOSSLESS_TEST_PROVIDER
#include "lossless_test.h"

#define LTEST_US()      (MEM(0xC0242014) & 0xFFFFF)     /* microsecond counter, 20 bits; read only */
#define JP57_TABLE_1    0xC0E20400                      /* the encoder's two Huffman table banks, 12 words each: */
#define JP57_TABLE_2    0xC0E20440                      /* Canon's set-up writes both for every frame (ROM FF2922FC) */
#define JP57_SCAN       0xC0E20094                      /* version 25: the core's scan word; Canon's set-up writes 0x102
                                                           for a lossless frame (ROM FF293B00): bits 8-15 the predictor
                                                           (docs/firmware-re/2026-12-06-rezerwy/jp57_lossless_FF293B00.txt) */

static struct lossless_test ltest;
static volatile uint32_t ltest_cbr_us = 0;

struct lossless_test * lossless_test5_get(void)
{
    return &ltest;
}

static void LosslessCompleteCBR()
{
    ltest_cbr_us = LTEST_US();
    DryosDebugMsg(0, 0, "LosslessCompleteCBR\n");
    give_semaphore(lossless_sem);
}

/* pack two 16-bit values into a 32-bit one */
#define PACK32(lo,hi) (((uint32_t)(lo) & 0xFFFF) | ((uint32_t)(hi) << 16))

static void (*TTL_SetArgs)(int unused, void * TTL_Args, int PictureSize);
static void (*TTL_Prepare)(void * ResLock, void * TTL_Args);
static void (*TTL_RegisterCBR)(int id, void * cbr, void * cbr_arg);
static void (*TTL_SetFlags)(int PictureType);
static void (*TTL_Start)(void * TTL_Args);
static void (*TTL_Stop)(void * TTL_Args);
static void (*TTL_Finish)(void * ResLock, void * TTL_Args, uint32_t * output_size);

/* edmac-memcpy.c */
extern uint32_t edmac_write_chan;
extern uint32_t edmac_read_chan;

static void decompress_init();

int lossless_init()
{
    if (is_camera("5D3", "1.1.3"))
    {
        /* ProcessTwoInTwoOutLosslessPath, 5D3 1.1.3 */
        TTL_SetArgs     = (void *) 0xFF32330C;  /* fills TTL_Args struct; PictureSize(Mem1ToRaw) */
        TTL_Prepare     = (void *) 0xFF3D4680;  /* called right after ProcessTwoInTwoOutLosslessPath(R) Start; */
                                                /* calls [TTL] GetPathResources and sets up the encoder for RAW/SRAW/MRAW */
        TTL_RegisterCBR = (void *) 0xFF3D3774;  /* RegisterTwoInTwoOutLosslessPathCompleteCBR */
        TTL_SetFlags    = (void *) 0xFF32B418;  /* called next, with PictureType as arguments */
        TTL_Start       = (void *) 0xFF3D46F0;  /* called next; starts the EDmac transfers */
        TTL_Stop        = (void *) 0xFF3D4728;  /* called right after sssStopMem1ToRawPath */
        TTL_Finish      = (void *) 0xFF3D4760;  /* called next; calls UnlockEngineResources and returns output size from JpCoreCompleteCBR */
    }

    if (is_camera("5D3", "1.2.3"))
    {
        /* ProcessTwoInTwoOutLosslessPath, 5D3 1.2.3 */
        TTL_SetArgs     = (void *) 0xFF327DE8;  /* fills TTL_Args struct; PictureSize(Mem1ToRaw) */
        TTL_Prepare     = (void *) 0xFF3DD574;  /* called right after ProcessTwoInTwoOutLosslessPath(R) Start; */
                                                /* calls [TTL] GetPathResources and sets up the encoder for RAW/SRAW/MRAW */
        TTL_RegisterCBR = (void *) 0xFF3DC668;  /* RegisterTwoInTwoOutLosslessPathCompleteCBR */
        TTL_SetFlags    = (void *) 0xFF32FF2C;  /* called next, with PictureType as arguments */
        TTL_Start       = (void *) 0xFF3DD5E4;  /* called next; starts the EDmac transfers */
        TTL_Stop        = (void *) 0xFF3DD61C;  /* called right after sssStopMem1ToRawPath */
        TTL_Finish      = (void *) 0xFF3DD654;  /* called next; calls UnlockEngineResources and returns output size from JpCoreCompleteCBR */
    }

    if (is_camera("700D", "1.1.5"))
    {
        /* ProcessTwoInTwoOutJpegath, 700D 1.1.5 */
        TTL_SetArgs     = (void *) 0xFF35F510;  /* fills TTJ_Args struct; PictureSize(Mem1ToRaw) */
        TTL_Prepare     = (void *) 0xFF424BA4;  /* called right after ProcessTwoInTwoOutJpegath(R) Start(%d); */
                                                /* calls [TTJ] GetPathResources and sets up the encoder for RAW */
        TTL_RegisterCBR = (void *) 0xFF423B88;  /* RegisterTwoInTwoOutJpegPathCompleteCBR */
        TTL_SetFlags    = (void *) 0xFF36B2D8;  /* alternate StartTwoInTwoOutJpegPath http://www.magiclantern.fm/forum/index.php?topic=18443.msg188721#msg188721 */
        TTL_Start       = (void *) 0xFF424C4C;  /* called next; starts the EDmac transfers */
        TTL_Stop        = (void *) 0xFF423DD4;  /* called right after sssStopMem1ToRawPath */
        TTL_Finish      = (void *) 0xFF424CBC;  /* called next; calls UnlockEngineResources and returns output size from JpCoreCompleteCBR */
    }

    if (is_camera("650D", "1.0.4"))
    {
        /* ProcessTwoInTwoOutJpegath, 650D 1.0.4 */
        TTL_SetArgs     = (void *) 0xFF35C9C0;  /* fills TTJ_Args struct; PictureSize(Mem1ToRaw) */
        TTL_Prepare     = (void *) 0xFF4210BC;  /* called right after ProcessTwoInTwoOutJpegath(R) Start(%d); */
                                                /* calls [TTJ] GetPathResources and sets up the encoder for RAW */
        TTL_RegisterCBR = (void *) 0xFF4200A0;  /* RegisterTwoInTwoOutJpegPathCompleteCBR */
        TTL_SetFlags    = (void *) 0xFF368788;  /* alternate StartTwoInTwoOutJpegPath http://www.magiclantern.fm/forum/index.php?topic=18443.msg188721#msg188721 */
        TTL_Start       = (void *) 0xFF421164;  /* called next; starts the EDmac transfers */
        TTL_Stop        = (void *) 0xFF4202EC;  /* called right after sssStopMem1ToRawPath */
        TTL_Finish      = (void *) 0xFF4211D4;  /* called next; calls UnlockEngineResources and returns output size from JpCoreCompleteCBR */
    }

    if (is_camera("EOSM", "2.0.2"))
    {
        /* ProcessTwoInTwoOutJpegath, EOSM 2.0.2 */
        TTL_SetArgs     = (void *) 0xFF361498;  /* fills TTJ_Args struct; PictureSize(Mem1ToRaw) */
        TTL_Prepare     = (void *) 0xFF429210;  /* called right after ProcessTwoInTwoOutJpegath(R) Start(%d); */
                                                /* calls [TTJ] GetPathResources and sets up the encoder for RAW */
        TTL_RegisterCBR = (void *) 0xFF4281F4;  /* RegisterTwoInTwoOutJpegPathCompleteCBR */
        TTL_SetFlags    = (void *) 0xFF36D124;  /* called next, with PictureType as arguments */
        TTL_Start       = (void *) 0xFF4292B8;  /* called next; starts the EDmac transfers */
        TTL_Stop        = (void *) 0xFF428440;  /* called right after sssStopMem1ToRawPath */
        TTL_Finish      = (void *) 0xFF429328;  /* called next; calls UnlockEngineResources and returns output size from JpCoreCompleteCBR */
    }

    if (is_camera("100D", "1.0.1"))
    {
        /* ProcessTwoInTwoOutJpegath, 100D 1.0.1 */
        TTL_SetArgs     = (void *) 0xFF3647D0;  /* fills TTJ_Args struct; PictureSize(Mem1ToRaw) */
        TTL_Prepare     = (void *) 0xFF42Bf8C;  /* called right after ProcessTwoInTwoOutJpegath(R) Start(%d); */
                                                /* calls [TTJ] GetPathResources and sets up the encoder for RAW */
        TTL_RegisterCBR = (void *) 0xFF42AF70;  /* RegisterTwoInTwoOutJpegPathCompleteCBR */
        TTL_SetFlags    = (void *) 0xFF363148;  /* called next, with PictureType as arguments */ 
        TTL_Start       = (void *) 0xFF42c034;  /* called next; starts the EDmac transfers */
        TTL_Stop        = (void *) 0xFF42B1BC;  /* called right after sssStopMem1ToRawPath */
        TTL_Finish      = (void *) 0xFF42C0A4;  /* called next; calls UnlockEngineResources and returns output size from JpCoreCompleteCBR */
    }

    if (is_camera("6D", "1.1.6"))
    {
        /* ProcessTwoInTwoOutLosslessPath, 6D 1.1.6 */
        TTL_SetArgs     = (void *) 0xFF3491C8;  /* fills TTL_Args struct; PictureSize(Mem1ToRaw) */
        TTL_Prepare     = (void *) 0xFF4129BC;  /* called right after ProcessTwoInTwoOutLosslessPath(R) Start; */
                                                /* calls [TTL] GetPathResources and sets up the encoder for RAW/SRAW/MRAW */
        TTL_RegisterCBR = (void *) 0xFF411A44;  /* RegisterTwoInTwoOutLosslessPathCompleteCBR */
        TTL_SetFlags    = (void *) 0xFF359C78;  /* called next, with PictureType as arguments */
        TTL_Start       = (void *) 0xFF412A2C;  /* called next; starts the EDmac transfers */
        TTL_Stop        = (void *) 0xFF412A64;  /* called right after sssStopMem1ToRawPath */
        TTL_Finish      = (void *) 0xFF412A9C;  /* called next; calls UnlockEngineResources and returns output size from JpCoreCompleteCBR */
    }

    if (is_camera("70D", "1.1.2"))
    {
        /* ProcessTwoInTwoOutLosslessPath, 70D 1.1.2 */
        TTL_SetArgs     = (void *) 0xFF362174;  /* fills TTL_Args struct; PictureSize(Mem1ToRaw) */
        TTL_Prepare     = (void *) 0xFF438404;  /* called right after ProcessTwoInTwoOutLosslessPath(R) Start; */
                                                /* calls [TTL] GetPathResources and sets up the encoder for RAW/SRAW/MRAW */
        TTL_RegisterCBR = (void *) 0xFF43748C;  /* RegisterTwoInTwoOutLosslessPathCompleteCBR */
        TTL_SetFlags    = (void *) 0xFF372AE8;  /* called next, with PictureType as arguments */
        TTL_Start       = (void *) 0xFF438474;  /* called next; starts the EDmac transfers */
        TTL_Stop        = (void *) 0xFF4384AC;  /* called right after sssStopMem1ToRawPath */
        TTL_Finish      = (void *) 0xFF4384E4;  /* called next; calls UnlockEngineResources and returns output size from JpCoreCompleteCBR */
    }

    lossless_sem = create_named_semaphore(0, 0);
    
    if (is_camera("700D", "*") || is_camera("650D", "*") || is_camera("EOSM", "*") || is_camera("100D", "*"))
    {
        uint32_t resources[] = {
            0x00000 | edmac_channel_to_index(edmac_write_chan),
            0x10000 | edmac_channel_to_index(edmac_read_chan),
            0x20005,
            0x20016,
            0x30002,
            0x50034,
            0x5002d,
            0x50010,
            0x90001,
            0x90000,
            0xa0000,
            0x160000,
            0x260000,
            0x260001,
            0x260002,
            0x260003,
        };

        TTL_ResLock = CreateResLockEntry(resources, COUNT(resources));
    }
    else if (is_camera("5D3", "*") || is_camera("6D", "*"))
    {
        uint32_t resources[] = {
            0x00000 | edmac_channel_to_index(edmac_write_chan),
            0x10000 | edmac_channel_to_index(edmac_read_chan),
            0x30001,    /* Read connection 1 (uncompressed input) */
            0x2002d,    /* Write connection 45 (compressed output) */
          //0x20016,    /* Write connection 22 (for WR2 - not used) */
            0x50034,
            0x5002d,
            0x50010,
            0x90001,
            0x230000,
            0x160000,
            0x260000,
            0x260001,
            0x260002,
            0x260003,
        };
        
        TTL_ResLock = CreateResLockEntry(resources, COUNT(resources));
    }
    else if (is_camera("70D", "*"))
    {
        uint32_t resources[] = {
            0x00000 | edmac_channel_to_index(edmac_write_chan),
            0x10000 | edmac_channel_to_index(edmac_read_chan),
            0x30001,    /* Read connection 1 (uncompressed input) */
            0x2002d,    /* Write connection 45 (compressed output) */
          //0x20016,    /* Write connection 22 (for WR2 - not used) */
            0x50034,
          //0x5002d,    /* workaround, TTL_Prepare stucks otherwise if called in LV */
            0x50010,
            0x90001,
            0x230000,
            0x160000,
            0x260000,
            0x260001,
            0x260002,
            0x260003,
        };
        
        TTL_ResLock = CreateResLockEntry(resources, COUNT(resources));
    }
    
    /* optionally initialize the decompression routines */
    decompress_init();

    /* return 1 if everything looks alright */
    return TTL_Start && lossless_sem && TTL_ResLock;
}

static uint32_t start_time = 0;

/* returns output size if successful, negative on error */
int lossless_compress_raw_rectangle(
    struct memSuite * dst_suite, void * src,
    int src_width, int src_x, int src_y,
    int width, int height
)
{
    if (!TTL_ResLock || !lossless_sem || !TTL_Start)
    {
        /* not initialized */
        return -1;
    }

    /* the test module's request: this compression is timed stage by stage */
    struct lossless_test_frame * tf = (ltest.probe > 0 && ltest.count < LOSSLESS_TEST_FRAMES) ? &ltest.f[ltest.count] : 0;
    uint32_t lt_call = LTEST_US();
    int lt_table = 0;

    /* setup photo quality (valid values: 0=RAW, 1=MRAW, 2=SRAW, 14, 15) */
    TTL_SetArgs(0, &TTL_Args, 0);

    /* trick the encoder so it configures slice width = image width */
    /* we'll have two slices on top of each other; this will give
     * valid lossless DNG as well, if we prepend a header :)
     */
    TTL_Args.xRes = width;
    TTL_Args.yRes = height;

    /* Default EDMAC channels may be used in LiveView;
     * use the ones from edmac_memcpy instead */
    TTL_Args.RD1_Channel = edmac_read_chan;
    TTL_Args.WR1_Channel = edmac_write_chan;

    /* set starting point (top-left corner) */
    /* we need to skip a multiple of 8 pixels horizontally for raw_pixblock alignment
     * and an even number of pixels vertically, to preserve the Bayer pattern
     */
    uint32_t src_adjusted = ((uint32_t)src & 0x1FFFFFFF)
        + ((src_x/8*8) + (src_y/2*2) * src_width) * 14/8;

    /* set buffers */
    TTL_Args.WR1_MemSuite = dst_suite;
    TTL_Args.WR2_Address  = 0;
    TTL_Args.RD1_Address  = (void *) src_adjusted;

    /* to check whether the compression was successful */
    /* note: in dummy mode, dst_suite is NULL - don't check this case */
    void * WR1_Address = (TTL_Args.WR1_MemSuite)
        ? GetMemoryAddressOfMemoryChunk(GetFirstChunkFromSuite(TTL_Args.WR1_MemSuite))
        : 0;

    if (WR1_Address)
    {
        MEM(WR1_Address) = 0;
    }

    /* configure the processing modules */
    TTL_Prepare(TTL_ResLock, &TTL_Args);
    uint32_t lt_prepared = LTEST_US();

    {
        /* Canon's set-up has just written Canon's table to both banks (it does for every frame) */
        const uint32_t * tb = ltest.table;
        if (tb && is_camera("5D3", "1.2.3") && TTL_Args.SamplePrecision == 14)
        {
            for (int i = 0; i < 12; i++)
            {
                MEM(JP57_TABLE_1 + 4 * i) = tb[i];
                MEM(JP57_TABLE_2 + 4 * i) = tb[i];
            }
            ltest.table_frames++;
            lt_table = 1;
        }
    }
    {
        /* version 25 (lossless_test.h, pred_word): the scan word, after Canon's set-up has written its own */
        uint32_t pw = ltest.pred_word;
        if (pw && is_camera("5D3", "1.2.3") && TTL_Args.SamplePrecision == 14)
        {
            MEM(JP57_SCAN) = pw;
            ltest.pred_n++;
        }
    }

    if (is_camera("6D", "*") ||
        is_camera("650D", "*"))
    {
        /* not sure what exactly these do, but they seem to be required to get correct image
         * taken from register log diffs: http://www.magiclantern.fm/forum/index.php?topic=18443.msg197987#msg197987 */
        EngDrvOut(0xC0F37610, 0);       /* 0x11 on 650D, 0 on all other D5 (not sure if needed) */
        EngDrvOut(0xC0F37628, 0x71000); /* 72000 on 650D, 71000 on all other D5 */
        EngDrvOut(0xC0F3762C, 0x71000); /* 72000 on 650D, 71000 on all other D5 */
        EngDrvOut(0xC0F37630, 0x71000); /* 72000 on 650D, 71000 on all other D5 */
        EngDrvOut(0xC0F37634, 0x71000); /* 72000 on 6D and 650D, 71000 on all other D5 */
        EngDrvOut(0xC0F3763C, 0);       /* 0x1000000 on 6D and 650D, 0 on all other D5 */
        EngDrvOut(0xC0F37640, 0);       /* 0x2000000 on 6D and 650D, 0 on all other D5 */
        EngDrvOut(0xC0F37644, 0);       /* 0x4000000 on 6D and 650D, 0 on all other D5 */
        EngDrvOut(0xC0F37648, 0);       /* 0x8000000 on 6D and 650D, 0 on all other D5 */
    }

    if (is_camera("70D", "*"))
    {
        /* 70D is different */
        // EngDrvOut(0xC0F373F4, 0x00000000);  /* alternative fixing method; 0x7FFF7FFF on 70D */
        EngDrvOut(0xC0F373B4, 0);              /* 0x11 on 70D */
        EngDrvOut(0xC0F37300, PACK32(width    - 1,  height/2  - 1));  /* 0xE7B0ADF on 70D */
        EngDrvOut(0xC0F373E8, PACK32(width    - 1,  height/2  - 1));  /* 0xE7B0ADF on 70D */
    }
    else if (is_camera("DIGIC", "5"))
    {
        /* all other D5 models use this register instead */
        /* the hardware encoder (and other image processing modules that might be used)
         * expect slice width and slice height for these registers
         * Canon configuration: slice width = image width / 2, slice height = image height
         * our configuration:   slice width = image width, slice height = image height / 2 */
        EngDrvOut(0xC0F375B4, PACK32(width    - 1,  height/2  - 1));  /* 0xF6D0B8F on 5D3 */
    }

    if (is_camera("DIGIC", "5"))
    {
        /* required for full-res silent pictures? */
        /* this one doesn't seem to refer to slice size, but to total image size */
        /* sht_mirror shows 0xC0F13000 - 0xC0F13064 as RABBIT */
        EngDrvOut(0xC0F13068, PACK32(width    - 1,  height    - 1));  /* 0xF6D171F on 5D3 */
    }

    /* there are a few registers possibly related to RD2/WR2 - we don't use them */
    /* 5D3: [0xC0F375B4] <- 0xF6D0B8F, [0xC0F12020] <- 0x18A0127  =>  slice width / 10, slice height / 10 */
    /* 6D:  [0xC0F375B4] <- 0xE7B0ADF, [0xC0F12020] <- 0x13400E7  =>  slice width / 12, slice height / 12 */
    /* 70D: [0xC0F37300] <- 0xE7B0ADF, [0xC0F12020] <- 0x13400E7  =>  slice width / 12, slice height / 12 */
    /* 650D, 700D, 100D, EOSM, EOSM2:
     *      [0xC0F375B4] <- 0xDC70A4F, [0xC0F12020] <- 0x1B80149  =>  slice width / 8, slice height / 8 */
    if (0)
    {
        /* values for 5D3 - just for future reference */
        EngDrvOut(0xC0F12010,        width    - 1                 );  /* 0xB8F     */
        EngDrvOut(0xC0F12014, PACK32(width    - 1,  height/2  - 1));  /* 0xF6D0B8F */
        EngDrvOut(0xC0F1201C,        width/10 - 1                 );  /* 0x127     */
        EngDrvOut(0xC0F12020, PACK32(width/10 - 1,  height/20 - 1));  /* 0x18A0127 */
    }

    /* need to read the image data in 2 slices
     * default configuration is 2 vertical slices;
     * however, using 2 horizontal slices makes it easy
     * to just slap a DNG header, resulting in valid output.
     * 
     * => the input EDMAC will simply read the image as usual.
     */
    struct edmac_info RD1_info = {
        .xb     = width * 14/8,
        .yb     = height - 1,
        .off1b  = src_width * 14/8 - width * 14/8,
    };

    SetEDmac(TTL_Args.RD1_Channel, TTL_Args.RD1_Address, &RD1_info, TTL_Args.RD1_Flags);

    if (verbose >= 2)
    {
        const char * WR1_SizeFmt = format_memory_size(GetSizeOfMemoryChunk(GetFirstChunkFromSuite(dst_suite)));
        printf("[TTL] %dx%d %dbpp\n", TTL_Args.xRes, TTL_Args.yRes, TTL_Args.SamplePrecision);
        printf(" WR1: %x EDMAC#%d<%d> (%x %s)\n",  WR1_Address,  TTL_Args.WR1_Channel, TTL_Args.WR1_Connection, TTL_Args.WR1_MemSuite, WR1_SizeFmt);
        printf(" WR2: %x EDMAC#%d<%d>\n", TTL_Args.WR2_Address,  TTL_Args.WR2_Channel, TTL_Args.WR2_Connection);
        printf(" RD1: %x EDMAC#%d<%d>\n", TTL_Args.RD1_Address,  TTL_Args.RD1_Channel, TTL_Args.RD1_Connection);
        printf(" RD2: %x EDMAC#%d<%d>\n", TTL_Args.RD2_Address,  TTL_Args.RD1_Channel, TTL_Args.RD2_Connection);
    }

    /* register our CBR, to be called when finished */
    TTL_RegisterCBR(4, LosslessCompleteCBR, 0);
    
    /* this changes a few registers that appear to be bit fields */
    TTL_SetFlags(0x10000);

    /* time the operation */
    start_time = get_us_clock();

    /* this starts the EDmac channels */
    uint32_t lt_start = LTEST_US();
    TTL_Start(&TTL_Args);
    uint32_t lt_started = LTEST_US();

    /* wait until finished */
    int err;
    ltest.c_stage = 2;                  /* version 12: the encoder runs, this task waits */
    ltest.c_stage_us = LTEST_US();
    if (tf)
    {
        /* the same wait in up to three pieces, with a look at the two EDMAC channels in between */
        tf->s_n = 0;
        err = take_semaphore(lossless_sem, 10);
        for (int i = 0; i < 2 && err; i++)
        {
            uint32_t old = cli();
            tf->s_t[i]  = LTEST_US();
            tf->s_rd[i] = edmac_get_pointer(TTL_Args.RD1_Channel);
            tf->s_wr[i] = edmac_get_pointer(TTL_Args.WR1_Channel);
            sei(old);
            tf->s_n = i + 1;
            err = take_semaphore(lossless_sem, i ? 1000 : 20);
        }
    }
    else
    {
        err = take_semaphore(lossless_sem, 1000);
    }
    uint32_t lt_woken = LTEST_US();
    ltest.c_stage = 3;                  /* version 12: woken: stop, release, then the recorder's own work */
    ltest.c_stage_us = lt_woken;

    if (verbose >= 2)
    {
        uint32_t stop_time = get_us_clock();
        printf("[TTL] Elapsed time: %d us\n", (int)(stop_time - start_time));
    }

    /* stop processing; this will report output size */
    uint32_t output_size = 0;
    TTL_Stop(&TTL_Args);
    uint32_t lt_stopped = LTEST_US();
    TTL_Finish(TTL_ResLock, &TTL_Args, &output_size);
    /* version 24.3: the part of this call that was not the encoder's run, added up for the test module */
    ltest.std_n++;
    ltest.std_out_us += ((LTEST_US() - lt_call) & 0xFFFFF) - ((ltest_cbr_us - lt_started) & 0xFFFFF);

    /* which record this compression got (the recorder adds the figures of its raw rows to it) */
    ltest.last = tf ? (int) (tf - ltest.f) : -1;
    if (tf)
    {
        tf->rows = tf->r_go = tf->r_t0 = tf->r_t1 = tf->r_got = 0;
        tf->t_call      = lt_call;
        tf->t_prepared  = lt_prepared;
        tf->t_start     = lt_start;
        tf->t_started   = lt_started;
        tf->t_cbr       = ltest_cbr_us;
        tf->t_woken     = lt_woken;
        tf->t_stopped   = lt_stopped;
        tf->t_end       = LTEST_US();
        tf->rd_start    = (uint32_t) TTL_Args.RD1_Address;
        tf->wr_start    = (uint32_t) WR1_Address;
        tf->rd_line     = RD1_info.xb;
        tf->rd_skip     = RD1_info.off1b;
        tf->rd_lines    = RD1_info.yb + 1;
        tf->out_bytes   = output_size;
        tf->err         = err;
        tf->table       = lt_table;
        ltest.count++;
        ltest.probe--;
    }

    if (verbose >= 1)
    {
        /* compute input size (uncompressed) */
        uint32_t input_size = RD1_info.xb * (RD1_info.yb + 1);

        int ratio_x100 = output_size * 10000.0 / input_size;
        printf("[TTL] Output size : %s (%s%d.%02d%%)\n", format_memory_size(output_size), FMT_FIXEDPOINT2(ratio_x100));
    }

    if (err || (WR1_Address && MEM(WR1_Address) != 0xC4FFD8FF))
    {
        /* version 7: kept for the test module (lossless_test.h) */
        ltest.err_code = err ? -2 : -3;
        ltest.err_out  = output_size;
        ltest.err_word = WR1_Address ? MEM(WR1_Address) : 0;
        ltest.err_wr   = (uint32_t) WR1_Address;
        ltest.err_rd   = (uint32_t) TTL_Args.RD1_Address;
        ltest.err_count++;
    }

    if (err)
    {
        return -2;
    }

    /* do we have valid JPEG data in the output buffer? */
    if (WR1_Address && MEM(WR1_Address) != 0xC4FFD8FF)
    {
        return -3;
    }

    return output_size;
}

/* ---- version 24.2: the encoder's "lean re-arm", tried while idle (lossless_test.h, REARM_...) ----
 * What Canon's routines above do for one frame (5D3 1.2.3; listings in docs/firmware-re/2026-12-06-ttl-rearm):
 *   TTL_Prepare  FF3DD2B0 locks the engine resources, then FF3DCC5C sets the path up: the core's callbacks and
 *                interrupt (FF2926E8), its type, parameters and tables (FF2922D4, FF2922FC), the read and the
 *                write EDMAC channel, register list 1 (117 registers: four reset words, five that switch the
 *                modules on, 108 of configuration)
 *   TTL_Start    the channels, lists 2 and 3, the core
 *   TTL_Stop     register list 4 (the four reset words, five that switch the modules off), the channels taken
 *                down, the core's interrupt
 *   TTL_Finish   the output size from the path's state, then the resources unlocked
 * 0.9 ms of set-up and 0.7 ms of stop and release for every frame of a clip (camera, 2026-12-05). Here the
 * resources are locked once for a group of frames (lossless_rearm_begin / _end) and every frame runs Canon's own
 * set-up and stop with fewer or no register lists (lossless_rearm_frame; the variants are in lossless_test.h).
 * Canon's routines skip a list whose pointer is 0, so none of Canon's code is replaced; the registers written
 * are Canon's, with Canon's values, fewer of them. Only called by the recorder's trial while idle (mlv_lite.c,
 * rearm_trial); a clip's frames go through lossless_compress_raw_rectangle as before.
 */
#define TTL_STATE           0x315DC     /* the path's state (ROM FF3DC758); +0x34: the output size, stored by
                                           JpCoreCompleteCBR (FF3DCBD4) and read by TTL_Finish (FF3DD67C) */
#define TTL_LIST_END        0xFFFFFFFF  /* a register list ends with this in the address word (ROM FF290FA8) */
#define TTL_JPCORE_ERROR    0xFF3DCC18  /* the callbacks FF3DCC5C registers (JpCoreErrorCBR, JpCoreCompleteCBR, */
#define TTL_JPCORE_DONE     0xFF3DCBC8  /* Read1CompleteCBR, Write1Complete(POP)CBR) */
#define TTL_READ1_DONE      0xFF3DCB90
#define TTL_WRITE1_POP      0xFF3DCB10
#define JP57_RAW_TABLES     0x58558     /* what FF3DCC5C gives FF2922FC for a RAW frame (FF3DCE3C) */

static void (*TTL_InnerSetup)(void * TTL_Args) = (void *) 0xFF3DCC5C;
/* the steps of FF3DCC5C for a RAW frame, in its order (REARM_V_OWN) */
static void (*Jp57_SetCBRs)(void * error_cbr, int zero, void * complete_cbr, void * cbr_arg) = (void *) 0xFF2926E8;
static void (*Jp57_SetType)(int type) = (void *) 0xFF2922D4;
static void (*Jp57_SetParams)(int xres, int yres, void * tables) = (void *) 0xFF2922FC;
static void (*PackMem_RegisterPopCBR)(uint32_t channel, void * cbr, void * cbr_arg) = (void *) 0xFF5811F4;
static void (*PackMem_SetEDmac)(uint32_t channel, struct memSuite * suite, uint32_t flags) = (void *) 0xFF580E6C;
static void (*Canon_engio_write)(uint32_t * reg_list) = (void *) 0xFF290F98;

static uint32_t rearm_on[20];           /* Canon's first 9 register / value pairs of list 1, and the end */
static uint32_t rearm_reset[10];        /* ... its first 4, and the end */

/* the two short lists, made of Canon's list 1 as TTL_SetArgs gives it; 0: the lists are not the ones read in the
   ROM (then nothing is tried) */
static int rearm_lists(void)
{
    static const uint32_t reg[9] = { 0xC0F371F0, 0xC0F375A0, 0xC0F13060, 0xC0F12000,
                                     0xC0F03090, 0xC0F03600, 0xC0F03604, 0xC0F03608, 0xC0F0360C };
    static const uint32_t on[9]  = { 0x80000000, 0x80000000, 0x80000000, 0x80000000,
                                     0x00000001, 0x80100000, 0x80100002, 0x80100004, 0x80100006 };
    const uint32_t * b1, * b4;

    TTL_SetArgs(0, &TTL_Args, 0);
    b1 = TTL_Args.engio_cmd_1_prepare;
    b4 = TTL_Args.engio_cmd_stop;
    if (!b1 || !b4 || TTL_Args.SamplePrecision != 14)
    {
        return 0;
    }
    for (int i = 0; i < 9; i++)
    {
        if (b1[2 * i] != reg[i] || b1[2 * i + 1] != on[i]
            || b4[2 * i] != reg[i] || b4[2 * i + 1] != (i < 4 ? 0x80000000 : 0))
        {
            return 0;
        }
        rearm_on[2 * i] = reg[i];
        rearm_on[2 * i + 1] = on[i];
    }
    if (b4[18] != TTL_LIST_END)
    {
        return 0;
    }
    rearm_on[18] = rearm_on[19] = TTL_LIST_END;
    memcpy(rearm_reset, rearm_on, 8 * sizeof(uint32_t));
    rearm_reset[8] = rearm_reset[9] = TTL_LIST_END;
    return 1;
}

/* a plain RAW frame as TTL_SetArgs(0) describes it: only then are FF3DCC5C's steps the five called below */
static int rearm_plain(void)
{
    return TTL_Args.SamplePrecision == 14 && !TTL_Args.engio_cmd_2_prepare && !TTL_Args.engio_cmd_6_prepare
        && !TTL_Args.engio_cmd_7_prepare && !TTL_Args.engio_cmd_8_HIV_PPR && TTL_Args.LuckyEnable == 0xFFFF
        && !TTL_Args.goes_to_obinteg_C0F0E000_size_0x188 && !TTL_Args.goes_to_C0F21000_size_0x7E0
        && !TTL_Args.RD2_Address && !TTL_Args.WR2_Address && TTL_Args.RD1_Address && TTL_Args.WR1_MemSuite;
}

/* FF3DCC5C's steps for a plain RAW frame, each timed (Canon's three log messages are left out) */
static void rearm_own_setup(struct lossless_rearm_frame * rf)
{
    uint32_t t = LTEST_US(), n;

    Jp57_SetCBRs((void *) TTL_JPCORE_ERROR, 0, (void *) TTL_JPCORE_DONE, &TTL_Args);
    n = LTEST_US(); rf->step[0] = (n - t) & 0xFFFFF; t = n;

    Jp57_SetType(1);
    Jp57_SetParams(TTL_Args.xRes, TTL_Args.yRes, (void *) JP57_RAW_TABLES);
    n = LTEST_US(); rf->step[1] = (n - t) & 0xFFFFF; t = n;

    ConnectReadEDmac(TTL_Args.RD1_Channel, TTL_Args.RD1_Connection);
    RegisterEDmacCompleteCBR(TTL_Args.RD1_Channel, (void (*)(void *)) TTL_READ1_DONE, 0);
    SetEDmac(TTL_Args.RD1_Channel, (void *) ((uint32_t) TTL_Args.RD1_Address + TTL_Args.RD1_Offset), 0, TTL_Args.RD1_Flags);
    n = LTEST_US(); rf->step[2] = (n - t) & 0xFFFFF; t = n;

    ConnectWriteEDmac(TTL_Args.WR1_Channel, TTL_Args.WR1_Connection);
    PackMem_RegisterPopCBR(TTL_Args.WR1_Channel, (void *) TTL_WRITE1_POP, 0);
    PackMem_SetEDmac(TTL_Args.WR1_Channel, TTL_Args.WR1_MemSuite, TTL_Args.WR1_Flags);
    n = LTEST_US(); rf->step[3] = (n - t) & 0xFFFFF; t = n;

    if (TTL_Args.engio_cmd_1_prepare)
    {
        Canon_engio_write(TTL_Args.engio_cmd_1_prepare);
    }
    n = LTEST_US(); rf->step[4] = (n - t) & 0xFFFFF;
}

/* locks the engine resources for a group of frames; 0: done */
int lossless_rearm_begin(void)
{
    if (!TTL_ResLock || !lossless_sem || !TTL_Start || !is_camera("5D3", "1.2.3"))
    {
        return -1;
    }
    if (!rearm_lists())
    {
        return -2;
    }
    if (LockEngineResources(TTL_ResLock) & 1)
    {
        return -3;
    }
    return 0;
}

/* unlocks them: Canon's TTL_Finish (the size once more, UnLockEngineResources) */
void lossless_rearm_end(void)
{
    uint32_t size = 0;
    TTL_Finish(TTL_ResLock, &TTL_Args, &size);
}

/* after a frame whose wait ran out: a "complete" call that comes late must not be taken for the next frame's */
void lossless_rearm_settle(void)
{
    msleep(300);
    while (take_semaphore(lossless_sem, 10) == 0)
    {
    }
}

/* one frame of a group: `place` 0 the first, 1 in the middle, 2 the last. The first frame always gets Canon's
   set-up list and the last one Canon's stop list, so the path is as Canon leaves it before and after the group.
   Returns the output size (negative: the wait ran out) and fills rf (but its sums). */
int lossless_rearm_frame(struct memSuite * dst_suite, void * src, int src_width, int src_x, int src_y,
                         int width, int height, int variant, int place, struct lossless_rearm_frame * rf)
{
    uint32_t t_call = LTEST_US();
    uint32_t * canon_stop, * stop_list;
    uint32_t lists = 0;
    int err;

    /* the frame, described as lossless_compress_raw_rectangle describes it */
    TTL_SetArgs(0, &TTL_Args, 0);
    TTL_Args.xRes = width;
    TTL_Args.yRes = height;
    TTL_Args.RD1_Channel = edmac_read_chan;
    TTL_Args.WR1_Channel = edmac_write_chan;
    TTL_Args.WR1_MemSuite = dst_suite;
    TTL_Args.WR2_Address  = 0;
    TTL_Args.RD1_Address  = (void *) (((uint32_t) src & 0x1FFFFFFF) + ((src_x/8*8) + (src_y/2*2) * src_width) * 14/8);

    /* this frame's register lists */
    canon_stop = stop_list = TTL_Args.engio_cmd_stop;
    if (place > 0)
    {
        if (variant == REARM_V_ON)
        {
            TTL_Args.engio_cmd_1_prepare = rearm_on;
            lists = 1;
        }
        if (variant == REARM_V_RESET)
        {
            TTL_Args.engio_cmd_1_prepare = rearm_reset;
            lists = 2;
        }
        if (variant == REARM_V_NONE)
        {
            TTL_Args.engio_cmd_1_prepare = 0;
            lists = 3;
        }
    }
    if (place < 2 && (variant == REARM_V_RESET || variant == REARM_V_NONE))
    {
        stop_list = 0;
        lists |= 0x30;
    }

    /* the set-up: Canon's routine, or its steps one by one */
    if (variant == REARM_V_OWN && rearm_plain())
    {
        rearm_own_setup(rf);
        lists |= 0x100;
    }
    else
    {
        TTL_InnerSetup(&TTL_Args);
    }
    uint32_t t_prepared = LTEST_US();

    /* the rest as lossless_compress_raw_rectangle does it */
    {
        const uint32_t * tb = ltest.table;
        if (tb)
        {
            for (int i = 0; i < 12; i++)
            {
                MEM(JP57_TABLE_1 + 4 * i) = tb[i];
                MEM(JP57_TABLE_2 + 4 * i) = tb[i];
            }
        }
        /* version 25 (lossless_test.h, pred_word): the scan word, as lossless_compress_raw_rectangle writes it */
        if (ltest.pred_word)
        {
            MEM(JP57_SCAN) = ltest.pred_word;
            ltest.pred_n++;
        }
    }
    EngDrvOut(0xC0F375B4, PACK32(width    - 1,  height/2  - 1));
    EngDrvOut(0xC0F13068, PACK32(width    - 1,  height    - 1));
    struct edmac_info RD1_info = {
        .xb     = width * 14/8,
        .yb     = height - 1,
        .off1b  = src_width * 14/8 - width * 14/8,
    };
    SetEDmac(TTL_Args.RD1_Channel, TTL_Args.RD1_Address, &RD1_info, TTL_Args.RD1_Flags);
    TTL_RegisterCBR(4, LosslessCompleteCBR, 0);
    TTL_SetFlags(0x10000);

    uint32_t t_start = LTEST_US();
    TTL_Start(&TTL_Args);
    uint32_t t_started = LTEST_US();
    err = take_semaphore(lossless_sem, 1000);
    uint32_t t_woken = LTEST_US();

    /* the stop: Canon's routine with this frame's list (after a wait that ran out: with Canon's own list) */
    if (err && stop_list != canon_stop)
    {
        stop_list = canon_stop;
        lists &= ~0xF0u;
    }
    TTL_Args.engio_cmd_stop = stop_list;
    TTL_Stop(&TTL_Args);
    uint32_t t_stopped = LTEST_US();

    rf->size        = err ? -2 : (int32_t) MEM(TTL_STATE + 0x34);
    rf->err         = err;
    rf->lists       = lists;
    rf->t_call      = t_call;
    rf->t_prepared  = t_prepared;
    rf->t_start     = t_start;
    rf->t_started   = t_started;
    rf->t_cbr       = ltest_cbr_us;
    rf->t_woken     = t_woken;
    rf->t_stopped   = t_stopped;
    rf->t_end       = LTEST_US();
    return rf->size;
}

/* ---- version 24.3: the lean re-arm for the frames of a clip (lossless_test.h, rearm_clip) ----
 * The trial of version 24.2 on the camera (2026-12-06): every variant gave Canon's bytes; variant REARM_V_NONE
 * took 314-349 us a frame outside the encoder's run against 1051-1257 of Canon's sequence. Here the recorder's
 * compressing task uses it for the frames of a clip: the engine resources are locked with the first such frame
 * and stay locked; the first frame gets Canon's set-up list, the frames after it none; no frame gets the stop
 * list. When the group ends (the clip ends, a frame fails, or the test module switches back), Canon's stop
 * list is written once by Canon's list routine and the resources are unlocked: the path is then as Canon
 * leaves it. Only the compressing task calls these three. */
static int rearm_clip_open = 0;         /* the resources are locked for the clip's frames */
static int rearm_clip_first = 0;        /* the next frame is the group's first */
static int rearm_clip_late = 0;         /* a frame's wait ran out: a late "complete" call may still come */

/* 0: the resources are locked (now, or since an earlier frame) */
int lossless_rearm_clip_begin(void)
{
    int r;
    if (rearm_clip_open)
    {
        return 0;
    }
    r = lossless_rearm_begin();
    if (r)
    {
        return r;
    }
    rearm_clip_open = 1;
    rearm_clip_first = 1;
    rearm_clip_late = 0;
    return 0;
}

/* ends the group, if there is one */
void lossless_rearm_clip_end(void)
{
    if (!rearm_clip_open)
    {
        return;
    }
    if (rearm_clip_late)
    {
        lossless_rearm_settle();
    }
    if (!rearm_clip_first)
    {
        /* frames ran without the stop list: Canon's, once (the four reset words, the five that switch the
           modules off); TTL_SetArgs gives Canon's list pointers again */
        TTL_SetArgs(0, &TTL_Args, 0);
        if (TTL_Args.engio_cmd_stop)
        {
            Canon_engio_write(TTL_Args.engio_cmd_stop);
        }
    }
    lossless_rearm_end();
    rearm_clip_open = 0;
    rearm_clip_late = 0;
}

/* one frame of the group; returns what lossless_compress_raw_rectangle returns (the output size; -1 no group,
   -2 the wait ran out, -3 no JPEG at the start of the output) and fills rf */
int lossless_rearm_clip_frame(struct memSuite * dst_suite, void * src, int src_width, int src_x, int src_y,
                              int width, int height, struct lossless_rearm_frame * rf)
{
    void * WR1_Address = dst_suite ? GetMemoryAddressOfMemoryChunk(GetFirstChunkFromSuite(dst_suite)) : 0;
    int size;
    if (!rearm_clip_open)
    {
        return -1;
    }
    if (WR1_Address)
    {
        MEM(WR1_Address) = 0;
    }
    ltest.c_stage = 2;                  /* for the test module's readings: the encoder's turn (set-up included) */
    ltest.c_stage_us = LTEST_US();
    size = lossless_rearm_frame(dst_suite, src, src_width, src_x, src_y, width, height, REARM_V_NONE,
                                rearm_clip_first ? 0 : 1, rf);
    rearm_clip_first = 0;
    ltest.c_stage = 3;
    ltest.c_stage_us = LTEST_US();
    ltest.last = -1;
    if (rf->err || (WR1_Address && MEM(WR1_Address) != 0xC4FFD8FF))
    {
        ltest.err_code = rf->err ? -2 : -3;
        ltest.err_out  = (uint32_t) size;
        ltest.err_word = WR1_Address ? MEM(WR1_Address) : 0;
        ltest.err_wr   = (uint32_t) WR1_Address;
        ltest.err_rd   = (uint32_t) TTL_Args.RD1_Address;
        ltest.err_count++;
    }
    if (rf->err)
    {
        rearm_clip_late = 1;
        return -2;
    }
    if (WR1_Address && MEM(WR1_Address) != 0xC4FFD8FF)
    {
        return -3;
    }
    return size;
}
/* ---- version 24.3: end ---- */

int lossless_compress_raw(struct raw_info * raw_info, struct memSuite * output_memsuite)
{
    return lossless_compress_raw_rectangle(
        output_memsuite, raw_info->buffer,
        raw_info->width, 0, 0,
        raw_info->width, raw_info->height
    );
}


/* decompression stuff wizardry goes here */
struct DecodeLossless_args
{
    void *address;
    int depth_type;
    int is_not_16bpp;
    int x_2;
    int x_1;
    int x_mul;
    int y_2;
    int ysize_raw;
    int y_mul;
};

static void (*Setup_DecodeLosslessRawPath) (struct DecodeLossless_args *args, void (*read_cbr)(int *), void (*done_cbr)(int *), int *cbr_ctx, int *a5) = NULL;
static void (*Start_DecodeLosslessPath) (struct memSuite *a1) = NULL;
static void (*Cleanup_DecodeLosslessPath) (void) = NULL;
static struct semaphore *decompress_sem = NULL;

static void decompress_init()
{
    /* now check for the needed decompression functions */
    if (is_camera("5D3", "1.1.3"))
    {
        Setup_DecodeLosslessRawPath = (void *) 0xFF3CB010;
        Start_DecodeLosslessPath    = (void *) 0xFF3CB0D8;
        Cleanup_DecodeLosslessPath  = (void *) 0xFF3CB23C;
    }

    if (is_camera("5D3", "1.2.3"))
    {
        Setup_DecodeLosslessRawPath = (void *) 0xff3d3f04;
        Start_DecodeLosslessPath    = (void *) 0xff3d3fcc;
        Cleanup_DecodeLosslessPath  = (void *) 0xff3d4130;
    }
    
    if (is_camera("700D", "1.1.5"))
    {
        Setup_DecodeLosslessRawPath = (void *) 0xFF4294DC;
        Start_DecodeLosslessPath    = (void *) 0xFF4295A4;
        Cleanup_DecodeLosslessPath  = (void *) 0xFF429708;
    }

    if (is_camera("650D", "1.0.4"))
    {
        Setup_DecodeLosslessRawPath = (void *) 0xFF4259F4;
        Start_DecodeLosslessPath    = (void *) 0xFF425ABC;
        Cleanup_DecodeLosslessPath  = (void *) 0xFF425C20;
    }

    if (is_camera("EOSM", "2.0.2"))
    {
        Setup_DecodeLosslessRawPath = (void *) 0xFF42DBD0;
        Start_DecodeLosslessPath    = (void *) 0xFF42DC98;
        Cleanup_DecodeLosslessPath  = (void *) 0xFF42DDFC;
    }

    if (is_camera("100D", "1.0.1"))
    {
        Setup_DecodeLosslessRawPath = (void *) 0xFF42F4C8;
        Start_DecodeLosslessPath    = (void *) 0xFF42F590;
        Cleanup_DecodeLosslessPath  = (void *) 0xFF42F6F4;
    }

    if (is_camera("6D", "1.1.6"))
    {
        Setup_DecodeLosslessRawPath = (void *) 0xFF409218;
        Start_DecodeLosslessPath    = (void *) 0xFF4092E0;
        Cleanup_DecodeLosslessPath  = (void *) 0xFF409444;
    }

    if (is_camera("70D", "1.1.2"))
    {
        Setup_DecodeLosslessRawPath = (void *) 0xFF4309A4;
        Start_DecodeLosslessPath    = (void *) 0xFF430A6C;
        Cleanup_DecodeLosslessPath  = (void *) 0xFF430BD0;
    }

    /* all functions known? having the semaphore is an indicator we can decompress */
    if (Setup_DecodeLosslessRawPath && Start_DecodeLosslessPath && Cleanup_DecodeLosslessPath)
    {
        decompress_sem = create_named_semaphore("decompress_sem", 0);
    }
}

/* this one is called when decompression is done */
static void DecodeLossless_DoneCBR(int *done)
{
    give_semaphore(decompress_sem);
}

/* the read cbr is not used */
static void DecodeLossless_ReadCBR(int *done)
{
}

int lossless_decompress_raw(
    struct memSuite * src, void * dst,
    int width, int height,
    int output_bpp
)
{
    if (!decompress_sem)
    {
        return -1;
    }

    struct DecodeLossless_args decode_opts;

    decode_opts.address = dst;
    decode_opts.depth_type = 4;
    decode_opts.is_not_16bpp = (output_bpp == 16) ? 0 : 1;
    decode_opts.x_1 = width;
    decode_opts.x_2 = 0;
    decode_opts.x_mul = 0;
    decode_opts.ysize_raw = height;
    decode_opts.y_2 = 0;
    decode_opts.y_mul = 0;
    
    /* we dont use that one */
    int done = 0;
    Setup_DecodeLosslessRawPath(&decode_opts, DecodeLossless_ReadCBR, DecodeLossless_DoneCBR, &done, &done);
    Start_DecodeLosslessPath(src);
    
    /* wait for decompression to finish */
    take_semaphore(decompress_sem, 0);
    
    /* clean up */
    Cleanup_DecodeLosslessPath();

    return 0;
}
