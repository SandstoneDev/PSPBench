/*
 * CMPBENCH - how fast a PSP decompresses, and whether keeping data compressed in RAM pays.
 *
 * Reading order for newcomers:
 *   main.c      start-up (clock choice, gating files), the run, the results screen
 *   data.c      the test data: ten synthetic stand-ins for real asset types, generated on the PSP
 *   codecs.c    every codec behind one interface (compress, decompress, working memory, licence)
 *   own_lz.c    our own small codecs: RLE, byte LZSS, bit LZSS (heatshrink-style), delta filter
 *   lz4own.h    our own LZ4 block decoder (header only, so the Media Engine runs the very same code)
 *   t_matrix.c  T1: every codec x every data type (ratio, compress MB/s, decompress MB/s)
 *   t_access.c  T2: random access into a compressed pool, LRU cache, small records with a dictionary
 *   t_cache.c   T3: cache effects (blob size, cold vs hot, D-cache pollution); T4 working memory
 *   t_me.c      T5: decompression on the Media Engine in parallel with the CPU (only with me_on.txt)
 *   t_stick.c   T6: load from the Memory Stick: raw vs compressed, serial vs overlapped
 *   t_sys.c     T7: the firmware / ARK decompressors (only with sys_on.txt)
 *   me_boot.c   Media Engine start/stop (from MEBENCH, phase-1 writes only), me_work.c the ME side
 *   report.c    the RAM log (written once at the end) and the results pages
 *   ui.c        text screen + screenshots;  util.c  time, CRC, clock loop;  paths.c  guarded writes
 */
#ifndef CMPBENCH_H
#define CMPBENCH_H

#include <stdint.h>
#include <stddef.h>

#define BUILD_NUM 6

#ifndef RUNS
#define RUNS 3                        /* repeats of each decompression; the table shows the best */
#endif

#define KiB 1024u
#define MiB (1024u * 1024u)

/* ------------------------------------------------------------------ test data (data.c) */
enum {
	D_T8 = 0,    /* 4 textures 256x128 T8 swizzled + 256-colour CLUT (photo-like, cartoon, cutout)          */
	D_T4,        /* 8 textures 256x128 T4 swizzled + 16-colour CLUT                                         */
	D_C16,       /* 16-bit 5650 textures, swizzled                                                          */
	D_GEO16,     /* GE vertices: u16 uv, 5650 colour, s16 xyz (12 B), terrain strips + props                */
	D_GEOF,      /* GE vertices: f32 uv, 8888 colour, f32 xyz (24 B)                                        */
	D_ANIM,      /* animation keys: 48 bones x frames, s16 quaternion + s16 position + pad (16 B)          */
	D_PCM,       /* 16-bit stereo PCM, synthetic music (tones, chords, noise, envelopes)                    */
	D_ADPCM,     /* the same music as PSP ADPCM (VAG, 16-byte frames), encoded on the PSP                   */
	D_TEXT,      /* text and script lines                                                                   */
	D_LEVEL,     /* level data: 32-byte entity records + a u16 collision grid                               */
	D_COUNT
};
#define DATA_BYTES (256u * KiB)       /* every data type is exactly this big */

typedef struct DataSet {
	const char *id;          /* short name for the tables (<= 5 chars) */
	const char *desc;
	unsigned stride;         /* delta-filter stride in bytes (0 = no filter for this type) */
	uint8_t *buf;            /* DATA_BYTES, 64-byte aligned */
	uint32_t crc;
} DataSet;

extern DataSet g_data[D_COUNT];
int data_generate(void);     /* allocates and fills all ten; 0 = ok */

/* ------------------------------------------------------------------ codecs (codecs.c) */
enum {
	C_COPY = 0,  /* memcpy: the ceiling, ratio 100 %                                         */
	C_RLE,       /* own PackBits-style RLE                                                    */
	C_LZSS,      /* own byte-aligned LZSS (flag byte per 8 items, 12-bit offset, 4-bit len)   */
	C_LZSB,      /* own bit-packed LZSS, heatshrink-style (window 2 KB, 1-bit flags)          */
	C_LZ4,       /* liblz4 LZ4_compress_default + LZ4_decompress_safe                          */
	C_LZ4HC,     /* liblz4 LZ4_compress_HC level 9 + LZ4_decompress_safe                       */
	C_L4OWN,     /* the LZ4HC data, our own decoder (lz4own.h)                                 */
	C_L4SPA,     /* the LZ4HC data, the SPA v0.1 (our asset draft) in-place decoder              */
	C_DL4,       /* delta filter (per data type) + LZ4HC, own decoder + undelta               */
	C_ZS1,       /* zstd level 1, window 64 KB                                                 */
	C_ZS19,      /* zstd level 19, window 64 KB                                                */
	C_DZS,       /* delta + zstd 19                                                            */
	C_ZL1,       /* zlib deflate level 1, inflate                                             */
	C_ZL9,       /* zlib deflate level 9, inflate                                             */
	C_LZMA,      /* liblzma LZMA2 preset 6, dictionary 256 KB (the ratio ceiling)            */
	C_KDFL,      /* firmware sceKernelDeflateDecompress through ARK (raw deflate of ZL9 data)  */
	C_KLZ4,      /* ARK's LZ4_decompress_fast on the LZ4HC data                                */
	C_COUNT
};

typedef struct Codec {
	const char *id;          /* <= 5 chars */
	const char *desc;
	const char *licence;
	int same_data_as;        /* -1, or the codec whose compressed bytes this one decodes */
	int needs_sys;           /* 1: only with sys_on.txt (kernel-mode code of the firmware/ARK) */
	/* returns compressed size, or < 0 on error. dst has room for codec_bound(n). */
	int (*compress)(const uint8_t *src, uint32_t n, uint8_t *dst, uint32_t cap, unsigned stride);
	/* returns decompressed size, or < 0 on error. */
	int (*decompress)(const uint8_t *src, uint32_t n, uint8_t *dst, uint32_t cap, unsigned stride);
} Codec;

extern const Codec g_codecs[C_COUNT];
uint32_t codec_bound(uint32_t n);
int zstd_compress_w16(void *cctx, uint8_t *d, uint32_t cap, const uint8_t *s, uint32_t n, int level);
int codecs_init(void);                         /* contexts that live for the whole run */
uint32_t codec_work_bytes(int c, int which);   /* T4: 0 = decoder, 1 = encoder working memory (measured) */
extern int g_sys_on;                           /* sys_on.txt present */
extern int g_sys_resolved;                     /* bit 0 deflate, bit 1 lz4: ARK exports resolved */

/* own codecs (own_lz.c) */
int rle_compress(const uint8_t *s, uint32_t n, uint8_t *d, uint32_t cap);
int rle_decompress(const uint8_t *s, uint32_t n, uint8_t *d, uint32_t cap);
int lzss_compress(const uint8_t *s, uint32_t n, uint8_t *d, uint32_t cap);
int lzss_decompress(const uint8_t *s, uint32_t n, uint8_t *d, uint32_t cap);
int lzsb_compress(const uint8_t *s, uint32_t n, uint8_t *d, uint32_t cap);
int lzsb_decompress(const uint8_t *s, uint32_t n, uint8_t *d, uint32_t cap);
void delta_encode(uint8_t *buf, uint32_t n, unsigned stride);   /* u16 lanes, `stride` bytes apart */
void delta_decode(uint8_t *buf, uint32_t n, unsigned stride);
int spa_lz4_decode_ref(const uint8_t *src, uint32_t src_len, uint8_t *dst, uint32_t dst_len);

/* ------------------------------------------------------------------ results */
typedef struct Cell {
	int32_t csize;           /* compressed bytes, < 0 = error code, 0 = not run */
	uint32_t c_us;           /* compression time (one run) */
	uint32_t d_us;           /* best decompression time of RUNS */
	uint32_t d_us_med;
	int bad;                 /* decompressed bytes differ from the original */
} Cell;
extern Cell g_cell[C_COUNT][D_COUNT];

/* ------------------------------------------------------------------ shared state */
extern volatile int g_exit_requested;
extern int g_me_on;                  /* me_on.txt present (and not an emulator) */
extern int g_stick_on;               /* T6 allowed (always 1 unless no_stick.txt) */
extern int g_clock_mode;             /* 0 = 333/333/166, 1 = 222/222/111, 2 = 333/166/166, 3 = kept (R held) */
extern double g_mhz_start, g_mhz_end;
extern int g_is_emulator;
extern uint8_t *g_work_a, *g_work_b; /* 2 x (DATA_BYTES * 2) scratch buffers, 64-byte aligned */

/* ------------------------------------------------------------------ util.c */
uint32_t now_us(void);
uint32_t crc32_buf(const uint8_t *p, uint32_t n);
double mbps(uint32_t bytes, uint32_t us);    /* MB/s, 1 MB = 10^6 bytes */
double cpu_mhz_measure(void);
void dcache_flush_all(void);                 /* writeback + invalidate the whole D-cache: "cold" */
uint32_t rng_next(uint32_t *s);
void *xalloc(uint32_t n);                    /* 64-byte aligned; NULL logged */
extern uint8_t *g_arena[3];                  /* T2/T5/T6 big buffers (util.c): A 3008 KB, B and C 2560 KB */
extern const uint32_t g_arena_bytes[3];
int arena_alloc(void);
void arena_free(void);
void status(const char *fmt, ...);           /* one status line on the screen while running */

/* ------------------------------------------------------------------ report.c */
void log_printf(const char *fmt, ...);
int log_flush(const char *path);
#define MAX_PAGES 9
void page_begin(int page, const char *title);
void page_line(unsigned color, const char *fmt, ...);
int page_count(void);
const char *page_title(int page);
int page_lines(int page);
const char *page_text(int page, int line, unsigned *color);

/* ------------------------------------------------------------------ tests */
void t_matrix(void);
void t_access(void);
void t_cache(void);
void t_work_memory(void);
void t_me(void);
void t_stick(void);
void t_sys(void);
void build_pages(void);

/* ------------------------------------------------------------------ paths.c */
extern char g_launch_dir[192];
extern int g_paths_ok;
extern int g_path_refusals;
void paths_init(const char *argv0);
int file_exists(const char *name);           /* <launch>/<name> */
int guarded_open_write(const char *name, int trunc);   /* <launch>/data/<name>; returns fd */
int guarded_remove(const char *name);
int guarded_mkdir_data(void);
int guarded_open_shot(int index);
int guarded_open_log(void);
void data_path(char *out, int cap, const char *name);

/* ------------------------------------------------------------------ ui.c */
void ui_init(void);
void ui_draw_page(int page, const char *status_line);
int ui_screenshot(void);
#define COLOR_WHITE  0xFFFFFFFFu
#define COLOR_GREY   0xFF808080u
#define COLOR_LIGHT  0xFFC0C0C0u
#define COLOR_YELLOW 0xFF00FFFFu
#define COLOR_RED    0xFF4040FFu
#define COLOR_GREEN  0xFF60FF60u
#define COLOR_CYAN   0xFFFFFF60u

#endif
