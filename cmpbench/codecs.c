/*
 * codecs.c - every codec behind one interface.
 *
 * Libraries (all from pspdev, except zstd, built by tools/build_zstd.sh from the zstd 1.5.7 release):
 *   liblz4 1.9.4 (BSD-2-Clause)   LZ4_compress_default / LZ4_compress_HC(level 9) / LZ4_decompress_safe
 *   zstd 1.5.7 (BSD-3-Clause)     level 1 and 19 with a 64 KB window (decoder memory stays small)
 *   zlib 1.3.1 (Zlib)             raw deflate (windowBits -15, no adler32), so the firmware's
 *                                 sceKernelDeflateDecompress can decode the very same bytes
 *   liblzma 5.x (0BSD / public domain)  raw LZMA2, preset 6, dictionary 256 KB: the ratio ceiling
 * The firmware/ARK rows (C_KDFL, C_KLZ4) call kernel-mode code through ARK's SystemCtrlForUser and run
 * only with sys_on.txt next to the EBOOT (README, "Safety").
 *
 * LZO is not here on purpose: miniLZO is GPL-2.0, which a MIT repository cannot ship. README explains.
 */
#include <pspkernel.h>
#include <malloc.h>
#include <string.h>
#include <lz4.h>
#include <lz4hc.h>
#include <zlib.h>
#include <lzma.h>
#define ZSTD_STATIC_LINKING_ONLY
#include <zstd.h>
#include "cmpbench.h"
#include "lz4own.h"

int g_sys_on = 0;
int g_sys_resolved = 0;
Cell g_cell[C_COUNT][D_COUNT];

uint32_t codec_bound(uint32_t n) { return n + n / 8 + 4096; }

/* ------------------------------------------------------------------ ARK exports (SystemCtrlForUser) */
int ark_sctrlDeflateDecompress(void *dest, void *src, int size);              /* ark_stubs.S */
int ark_LZ4_decompress_fast(const char *source, char *dest, int outputSize);

/* ------------------------------------------------------------------ copy */
static int copy_c(const uint8_t *s, uint32_t n, uint8_t *d, uint32_t cap, unsigned st)
{
	(void)st;
	if (n > cap) return -1;
	memcpy(d, s, n);
	return (int)n;
}

/* ------------------------------------------------------------------ own */
static int rle_c(const uint8_t *s, uint32_t n, uint8_t *d, uint32_t cap, unsigned st) { (void)st; return rle_compress(s, n, d, cap); }
static int rle_d(const uint8_t *s, uint32_t n, uint8_t *d, uint32_t cap, unsigned st) { (void)st; return rle_decompress(s, n, d, cap); }
static int lzss_c(const uint8_t *s, uint32_t n, uint8_t *d, uint32_t cap, unsigned st) { (void)st; return lzss_compress(s, n, d, cap); }
static int lzss_d(const uint8_t *s, uint32_t n, uint8_t *d, uint32_t cap, unsigned st) { (void)st; return lzss_decompress(s, n, d, cap); }
static int lzsb_c(const uint8_t *s, uint32_t n, uint8_t *d, uint32_t cap, unsigned st) { (void)st; return lzsb_compress(s, n, d, cap); }
static int lzsb_d(const uint8_t *s, uint32_t n, uint8_t *d, uint32_t cap, unsigned st) { (void)st; return lzsb_decompress(s, n, d, cap); }

/* ------------------------------------------------------------------ LZ4 */
static int lz4_c(const uint8_t *s, uint32_t n, uint8_t *d, uint32_t cap, unsigned st)
{
	(void)st;
	int r = LZ4_compress_default((const char *)s, (char *)d, (int)n, (int)cap);
	return r > 0 ? r : -1;
}
static int lz4hc_c(const uint8_t *s, uint32_t n, uint8_t *d, uint32_t cap, unsigned st)
{
	(void)st;
	int r = LZ4_compress_HC((const char *)s, (char *)d, (int)n, (int)cap, 9);
	return r > 0 ? r : -1;
}
static int lz4_d(const uint8_t *s, uint32_t n, uint8_t *d, uint32_t cap, unsigned st)
{
	(void)st;
	int r = LZ4_decompress_safe((const char *)s, (char *)d, (int)n, (int)cap);
	return r >= 0 ? r : -1;
}
static int l4own_d(const uint8_t *s, uint32_t n, uint8_t *d, uint32_t cap, unsigned st)
{
	(void)st;
	return lz4own_decode(s, n, d, cap);
}
static int l4spa_d(const uint8_t *s, uint32_t n, uint8_t *d, uint32_t cap, unsigned st)
{
	(void)st;
	/* the SPA decoder wants the exact output size; every test buffer holds DATA_BYTES or a known size */
	return spa_lz4_decode_ref(s, n, d, cap);
}

/* delta + LZ4HC: the filter runs on a scratch copy (the source data stays intact) */
static uint8_t *g_filter_buf;
static int dl4_c(const uint8_t *s, uint32_t n, uint8_t *d, uint32_t cap, unsigned st)
{
	memcpy(g_filter_buf, s, n);
	delta_encode(g_filter_buf, n, st);
	return lz4hc_c(g_filter_buf, n, d, cap, 0);
}
static int dl4_d(const uint8_t *s, uint32_t n, uint8_t *d, uint32_t cap, unsigned st)
{
	int r = lz4own_decode(s, n, d, cap);
	if (r > 0) delta_decode(d, (uint32_t)r, st);
	return r;
}

/* ------------------------------------------------------------------ zstd */
static ZSTD_DCtx *g_zd;

/* zstd at `level` with a 64 KB window (decoder state stays small); chain/hash tables capped at 2^17 */
int zstd_compress_w16(void *cctx, uint8_t *d, uint32_t cap, const uint8_t *s, uint32_t n, int level)
{
	ZSTD_CCtx *z = (ZSTD_CCtx *)cctx;
	ZSTD_compressionParameters p = ZSTD_getCParams(level, n, 0);
	ZSTD_CCtx_reset(z, ZSTD_reset_session_and_parameters);
	ZSTD_CCtx_setParameter(z, ZSTD_c_compressionLevel, level);
	ZSTD_CCtx_setParameter(z, ZSTD_c_windowLog, p.windowLog > 16 ? 16 : (int)p.windowLog);
	ZSTD_CCtx_setParameter(z, ZSTD_c_chainLog, p.chainLog > 17 ? 17 : (int)p.chainLog);
	ZSTD_CCtx_setParameter(z, ZSTD_c_hashLog, p.hashLog > 17 ? 17 : (int)p.hashLog);
	ZSTD_CCtx_setParameter(z, ZSTD_c_checksumFlag, 0);
	ZSTD_CCtx_setParameter(z, ZSTD_c_contentSizeFlag, 1);
	size_t r = ZSTD_compress2(z, d, cap, s, n);
	return ZSTD_isError(r) ? -1 : (int)r;
}
static int zstd_level(const uint8_t *s, uint32_t n, uint8_t *d, uint32_t cap, int level)
{
	/* a context per call: zstd grows its workspace lazily (1.8 MB at level 19), and a context kept for the whole run
	   would sit in the middle of the heap and split it (b2: T6 could not get 2.5 MB after T5) */
	ZSTD_CCtx *z = ZSTD_createCCtx();
	if (!z) return -1;
	int r = zstd_compress_w16(z, d, cap, s, n, level);
	ZSTD_freeCCtx(z);
	return r;
}
static int zs1_c(const uint8_t *s, uint32_t n, uint8_t *d, uint32_t cap, unsigned st) { (void)st; return zstd_level(s, n, d, cap, 1); }
static int zs19_c(const uint8_t *s, uint32_t n, uint8_t *d, uint32_t cap, unsigned st) { (void)st; return zstd_level(s, n, d, cap, 19); }
static int zs_d(const uint8_t *s, uint32_t n, uint8_t *d, uint32_t cap, unsigned st)
{
	(void)st;
	size_t r = ZSTD_decompressDCtx(g_zd, d, cap, s, n);
	return ZSTD_isError(r) ? -1 : (int)r;
}
static int dzs_c(const uint8_t *s, uint32_t n, uint8_t *d, uint32_t cap, unsigned st)
{
	memcpy(g_filter_buf, s, n);
	delta_encode(g_filter_buf, n, st);
	return zstd_level(g_filter_buf, n, d, cap, 19);
}
static int dzs_d(const uint8_t *s, uint32_t n, uint8_t *d, uint32_t cap, unsigned st)
{
	int r = zs_d(s, n, d, cap, 0);
	if (r > 0) delta_decode(d, (uint32_t)r, st);
	return r;
}

/* ------------------------------------------------------------------ zlib (raw deflate) */
static z_stream g_inf;
static int g_inf_ok;

static int zl_level(const uint8_t *s, uint32_t n, uint8_t *d, uint32_t cap, int level)
{
	z_stream z;
	memset(&z, 0, sizeof z);
	if (deflateInit2(&z, level, Z_DEFLATED, -15, 8, Z_DEFAULT_STRATEGY) != Z_OK) return -1;
	z.next_in = (Bytef *)s;
	z.avail_in = n;
	z.next_out = d;
	z.avail_out = cap;
	int r = deflate(&z, Z_FINISH);
	int out = (int)z.total_out;
	deflateEnd(&z);
	return r == Z_STREAM_END ? out : -1;
}
static int zl1_c(const uint8_t *s, uint32_t n, uint8_t *d, uint32_t cap, unsigned st) { (void)st; return zl_level(s, n, d, cap, 1); }
static int zl9_c(const uint8_t *s, uint32_t n, uint8_t *d, uint32_t cap, unsigned st) { (void)st; return zl_level(s, n, d, cap, 9); }
static int zl_d(const uint8_t *s, uint32_t n, uint8_t *d, uint32_t cap, unsigned st)
{
	(void)st;
	if (!g_inf_ok || inflateReset(&g_inf) != Z_OK) return -1;
	g_inf.next_in = (Bytef *)s;
	g_inf.avail_in = n;
	g_inf.next_out = d;
	g_inf.avail_out = cap;
	int r = inflate(&g_inf, Z_FINISH);
	return r == Z_STREAM_END ? (int)g_inf.total_out : -1;
}

/* ------------------------------------------------------------------ LZMA2 (raw) */
static lzma_options_lzma g_lzopt;
static lzma_filter g_lzf[2];

static void lzma_setup(void)
{
	lzma_lzma_preset(&g_lzopt, 6);
	g_lzopt.dict_size = 256u * 1024u;
	g_lzf[0].id = LZMA_FILTER_LZMA2;
	g_lzf[0].options = &g_lzopt;
	g_lzf[1].id = LZMA_VLI_UNKNOWN;
	g_lzf[1].options = NULL;
}
static int lzma_c(const uint8_t *s, uint32_t n, uint8_t *d, uint32_t cap, unsigned st)
{
	(void)st;
	size_t out = 0;
	return lzma_raw_buffer_encode(g_lzf, NULL, s, n, d, &out, cap) == LZMA_OK ? (int)out : -1;
}
static int lzma_d(const uint8_t *s, uint32_t n, uint8_t *d, uint32_t cap, unsigned st)
{
	(void)st;
	size_t in = 0, out = 0;
	return lzma_raw_buffer_decode(g_lzf, NULL, s, &in, n, d, &out, cap) == LZMA_OK ? (int)out : -1;
}

/* ------------------------------------------------------------------ firmware / ARK (sys_on.txt only) */
/* Owner's conditions (write table B): output = our heap buffer of 256 KB + 64 B of canary (t_matrix.c checks it
   after every call), input = only data we compressed ourselves on the PSP, the returned length checked against
   the expected one, one call per codec per data set (t_matrix.c). The input of kdfl is RAW deflate (zl9_c:
   deflateInit2 windowBits -15, no zlib or gzip header), which is what sceKernelDeflateDecompress expects. */
static int kdfl_d(const uint8_t *s, uint32_t n, uint8_t *d, uint32_t cap, unsigned st)
{
	(void)n; (void)st;
	if (!g_sys_on) return -100;
	if (cap != DATA_BYTES) return -101;                          /* only the T1 buffer, only 256 KB */
	int r = ark_sctrlDeflateDecompress(d, (void *)s, (int)cap);   /* sceKernelDeflateDecompress(dest, cap, src, 0) */
	if (r != (int)cap) log_printf("kdfl: returned %d, expected %u\n", r, (unsigned)cap);
	return r;                                                    /* bytes written; t_matrix compares with 256 KB */
}
static int klz4_d(const uint8_t *s, uint32_t n, uint8_t *d, uint32_t cap, unsigned st)
{
	(void)st;
	if (!g_sys_on) return -100;
	if (cap != DATA_BYTES) return -101;
	/* the "fast" variant trusts its input and writes exactly `cap` bytes; it returns the number of INPUT bytes
	   it read, which must be the whole compressed block */
	int r = ark_LZ4_decompress_fast((const char *)s, (char *)d, (int)cap);
	if (r != (int)n) {
		log_printf("klz4: read %d input bytes, expected %u\n", r, (unsigned)n);
		return r < 0 ? r : -102;
	}
	return (int)cap;
}

/* ------------------------------------------------------------------ the table */
const Codec g_codecs[C_COUNT] = {
	{ "copy",  "memcpy (baseline)",            "-",            -1,       0, copy_c,  copy_c },
	{ "rle",   "own RLE (PackBits)",           "MIT (ours)",   -1,       0, rle_c,   rle_d },
	{ "lzss",  "own LZSS, byte flags, 4K win", "MIT (ours)",   -1,       0, lzss_c,  lzss_d },
	{ "lzsb",  "own bit LZSS, heatshrink-ish", "MIT (ours)",   -1,       0, lzsb_c,  lzsb_d },
	{ "lz4",   "LZ4 fast + liblz4 decoder",    "BSD-2",        -1,       0, lz4_c,   lz4_d },
	{ "lz4hc", "LZ4HC 9 + liblz4 decoder",     "BSD-2",        -1,       0, lz4hc_c, lz4_d },
	{ "l4own", "LZ4HC 9 + own decoder",        "MIT (ours)",   C_LZ4HC,  0, NULL,    l4own_d },
	{ "l4spa", "LZ4HC 9 + SPA v0.1 decoder",   "MIT (SPA)",    C_LZ4HC,  0, NULL,    l4spa_d },
	{ "dl4",   "delta + LZ4HC 9, own decoder", "MIT (ours)",   -1,       0, dl4_c,   dl4_d },
	{ "zs1",   "zstd 1, window 64K",           "BSD-3",        -1,       0, zs1_c,   zs_d },
	{ "zs19",  "zstd 19, window 64K",          "BSD-3",        -1,       0, zs19_c,  zs_d },
	{ "dzs",   "delta + zstd 19",              "BSD-3",        -1,       0, dzs_c,   dzs_d },
	{ "zl1",   "deflate 1, zlib inflate",      "Zlib",         -1,       0, zl1_c,   zl_d },
	{ "zl9",   "deflate 9, zlib inflate",      "Zlib",         -1,       0, zl9_c,   zl_d },
	{ "lzma",  "LZMA2 6, dict 256K",           "0BSD",         -1,       0, lzma_c,  lzma_d },
	{ "kdfl",  "deflate 9, firmware inflate",  "(firmware)",   C_ZL9,    1, NULL,    kdfl_d },
	{ "klz4",  "LZ4HC 9, ARK LZ4 fast",        "(ARK, BSD-2)", C_LZ4HC,  1, NULL,    klz4_d },
};

int codecs_init(void)
{
	g_filter_buf = (uint8_t *)xalloc(DATA_BYTES);
	g_zd = ZSTD_createDCtx();
	memset(&g_inf, 0, sizeof g_inf);
	g_inf_ok = inflateInit2(&g_inf, -15) == Z_OK;
	lzma_setup();
	if (g_inf_ok) {
		/* make zlib allocate its 32 KB window now, at the bottom of the heap, not in the middle during T1 */
		static const uint8_t empty_stored[5] = { 1, 0, 0, 0xFF, 0xFF };
		uint8_t out[16];
		g_inf.next_in = (Bytef *)empty_stored; g_inf.avail_in = 5; g_inf.next_out = out; g_inf.avail_out = sizeof out;
		inflate(&g_inf, Z_FINISH);
	}
	return (g_filter_buf && g_zd && g_inf_ok) ? 0 : -1;
}

/* ------------------------------------------------------------------ T4: working memory, measured */
static uint32_t heap_used(void) { struct mallinfo mi = mallinfo(); return (uint32_t)mi.uordblks; }

uint32_t codec_work_bytes(int c, int which)
{
	uint32_t before = heap_used(), r = 0;
	switch (c) {
	case C_LZ4: case C_L4OWN: case C_L4SPA: case C_DL4: case C_KLZ4: case C_RLE: case C_COPY:
		if (which == 1 && c == C_LZ4) return (uint32_t)LZ4_sizeofState();
		return 0;                                   /* decoders: no state at all */
	case C_LZ4HC:
		return which ? (uint32_t)LZ4_sizeofStateHC() : 0;
	case C_LZSS: case C_LZSB:
		return which ? (uint32_t)((1u << 13) * 4u + DATA_BYTES * 4u) : 0;   /* hash heads + a chain entry per input byte */
	case C_ZS1: case C_ZS19: case C_DZS:
		if (which == 0) {
			ZSTD_DCtx *z = ZSTD_createDCtx();
			r = (uint32_t)ZSTD_sizeof_DCtx(z);
			ZSTD_freeDCtx(z);
		} else {
			ZSTD_compressionParameters p = ZSTD_getCParams(c == C_ZS1 ? 1 : 19, DATA_BYTES, 0);
			if (p.windowLog > 16) p.windowLog = 16;
			if (p.chainLog > 17) p.chainLog = 17;
			if (p.hashLog > 17) p.hashLog = 17;
			r = (uint32_t)ZSTD_estimateCCtxSize_usingCParams(p);
		}
		return r;
	case C_ZL1: case C_ZL9: case C_KDFL:
		if (which == 0) {
			z_stream z;
			memset(&z, 0, sizeof z);
			if (inflateInit2(&z, -15) != Z_OK) return 0;
			/* zlib allocates its 32 KB window on the first inflate() that needs it: run one */
			static const uint8_t empty_stored[5] = { 1, 0, 0, 0xFF, 0xFF };
			uint8_t out[16];
			z.next_in = (Bytef *)empty_stored; z.avail_in = 5; z.next_out = out; z.avail_out = sizeof out;
			inflate(&z, Z_FINISH);
			r = heap_used() - before;
			inflateEnd(&z);
		} else {
			z_stream z;
			memset(&z, 0, sizeof z);
			if (deflateInit2(&z, c == C_ZL1 ? 1 : 9, Z_DEFLATED, -15, 8, Z_DEFAULT_STRATEGY) != Z_OK) return 0;
			r = heap_used() - before;
			deflateEnd(&z);
		}
		return r;
	case C_LZMA:
		return (uint32_t)(which ? lzma_raw_encoder_memusage(g_lzf) : lzma_raw_decoder_memusage(g_lzf));
	}
	return 0;
}
