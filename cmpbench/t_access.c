/*
 * t_access.c - T2: using a compressed pool in RAM.
 *
 * The pool is all ten data sets back to back (2.5 MB, a "level pack"), cut into blocks of B bytes
 * (4, 16, 64 KB), each block compressed on its own (LZ4HC 9 / zstd 19, window 64 KB) with an offset
 * table. A game asks for 1 KB items; an item lives in one block.
 *
 * T2a  no cache: every fetch decodes the whole block into a scratch buffer and copies the 1 KB out.
 *      Uniform random items: the worst case, the cost of one miss.
 * T2b  a decompressed-block LRU cache of 256 KB in front of the pool, two access patterns:
 *      "walk": the next item is within +-8 items of the last one 90 % of the time, else a random jump;
 *      "hot":  80 % of fetches go to a hot 10 % of the items (spread over the pool), 20 % anywhere.
 *      Reported: hit rate, average us per fetch, and RAM (compressed pool + cache) against the raw pool.
 *      Baseline: the same fetches as memcpy from an uncompressed pool.
 * T2c  small records with a dictionary: records of 256 B / 1 KB / 4 KB from the text set and the level
 *      set, each compressed alone, without and with a 32 KB raw-content dictionary (the first 32 KB of the
 *      same set): LZ4HC (LZ4_decompress_safe_usingDict) and zstd 19 (prepared DDict). Ratio and us/record.
 */
#include <pspkernel.h>
#include <stdlib.h>
#include <string.h>
#include <lz4.h>
#include <lz4hc.h>
#define ZSTD_STATIC_LINKING_ONLY
#include <zstd.h>
#include "cmpbench.h"
#include "lz4own.h"

#define POOL_BYTES (D_COUNT * DATA_BYTES)
#define ITEM 1024u
#define NFETCH 2000
#define CACHE_BYTES (256u * KiB)

static uint8_t *g_raw;                    /* the uncompressed pool (baseline) */
static uint8_t *g_cpool;                  /* compressed blocks */
static uint32_t *g_coff;                  /* offset of block i; g_coff[n] = end */
static uint32_t g_nblk, g_bs;
static int g_codec;                       /* 0 = LZ4HC + own decoder, 1 = zstd 19 */
static ZSTD_CCtx *g_zc;
static ZSTD_DCtx *g_zd;

static int compress_block(const uint8_t *s, uint32_t n, uint8_t *d, uint32_t cap)
{
	if (g_codec == 0) return LZ4_compress_HC((const char *)s, (char *)d, (int)n, (int)cap, 9);
	return zstd_compress_w16(g_zc, d, cap, s, n, 19);
}

static int decode_block(uint32_t b, uint8_t *dst)
{
	const uint8_t *s = g_cpool + g_coff[b];
	uint32_t n = g_coff[b + 1] - g_coff[b];
	if (g_codec == 0) return lz4own_decode(s, n, dst, g_bs);
	size_t r = ZSTD_decompressDCtx(g_zd, dst, g_bs, s, n);
	return ZSTD_isError(r) ? -1 : (int)r;
}

static int build_pool(uint32_t bs, int codec)
{
	g_bs = bs;
	g_codec = codec;
	g_nblk = POOL_BYTES / bs;
	uint32_t o = 0, cap = POOL_BYTES + POOL_BYTES / 8 + g_nblk * 64;
	for (uint32_t b = 0; b < g_nblk; b++) {
		g_coff[b] = o;
		int r = compress_block(g_raw + b * bs, bs, g_cpool + o, cap - o);
		if (r <= 0) return -1;
		o += (uint32_t)r;
	}
	g_coff[g_nblk] = o;
	return 0;
}

/* ------------------------------------------------------------------ LRU cache of decompressed blocks */
static uint8_t *g_cache;
static int32_t g_slot_blk[CACHE_BYTES / (4 * KiB)];
static uint32_t g_slot_age[CACHE_BYTES / (4 * KiB)];
static int32_t *g_blk_slot;
static uint32_t g_nslot, g_clock, g_hits, g_miss;

static void cache_reset(void)
{
	g_nslot = CACHE_BYTES / g_bs;
	for (uint32_t i = 0; i < g_nslot; i++) { g_slot_blk[i] = -1; g_slot_age[i] = 0; }
	for (uint32_t b = 0; b < g_nblk; b++) g_blk_slot[b] = -1;
	g_clock = g_hits = g_miss = 0;
}

static const uint8_t *cache_get(uint32_t b)
{
	int32_t s = g_blk_slot[b];
	if (s >= 0) { g_hits++; g_slot_age[s] = ++g_clock; return g_cache + (uint32_t)s * g_bs; }
	g_miss++;
	uint32_t victim = 0;
	for (uint32_t i = 1; i < g_nslot; i++) if (g_slot_age[i] < g_slot_age[victim]) victim = i;
	if (g_slot_blk[victim] >= 0) g_blk_slot[g_slot_blk[victim]] = -1;
	uint8_t *dst = g_cache + victim * g_bs;
	decode_block(b, dst);
	g_slot_blk[victim] = (int32_t)b;
	g_blk_slot[b] = (int32_t)victim;
	g_slot_age[victim] = ++g_clock;
	return dst;
}

/* ------------------------------------------------------------------ access patterns */
static uint32_t g_items[NFETCH];
static void make_pattern(int kind, uint32_t seed)
{
	uint32_t s = seed, nitems = POOL_BYTES / ITEM, cur = 0;
	for (int i = 0; i < NFETCH; i++) {
		uint32_t r = rng_next(&s);
		if (kind == 0) cur = r % nitems;                                          /* uniform */
		else if (kind == 1) {                                                     /* walk */
			if (r % 10 == 0) cur = rng_next(&s) % nitems;
			else cur = (cur + nitems + (rng_next(&s) % 17) - 8) % nitems;
		} else {                                                                  /* hot: 10 % of items */
			uint32_t hot = nitems / 10;
			if (r % 5) cur = ((rng_next(&s) % hot) * 10 + 3) % nitems;
			else cur = rng_next(&s) % nitems;
		}
		g_items[i] = cur;
	}
}

static uint8_t g_item_out[ITEM] __attribute__((aligned(64)));
static uint32_t g_sink;

/* returns total us for NFETCH fetches; mode 0 = raw memcpy, 1 = decode per fetch, 2 = LRU */
static uint32_t run_fetches(int mode, uint8_t *scratch, int *bad)
{
	dcache_flush_all();
	if (mode == 2) cache_reset();
	uint32_t t0 = now_us();
	for (int i = 0; i < NFETCH; i++) {
		uint32_t it = g_items[i], off = it * ITEM, b = off / g_bs;
		const uint8_t *p;
		if (mode == 0) p = g_raw + off;
		else if (mode == 1) { decode_block(b, scratch); p = scratch + (off - b * g_bs); }
		else p = cache_get(b) + (off - b * g_bs);
		memcpy(g_item_out, p, ITEM);
		g_sink += g_item_out[it & (ITEM - 1)];
	}
	uint32_t t = now_us() - t0;
	/* verify the last item against the raw pool (outside the timed loop) */
	if (memcmp(g_item_out, g_raw + g_items[NFETCH - 1] * ITEM, ITEM)) (*bad)++;
	return t;
}

/* ------------------------------------------------------------------ T2c: small records + dictionary */
#define DICT_BYTES (32u * KiB)
static void t2c(void)
{
	static const uint32_t rsz[3] = { 256, 1024, 4096 };
	static const int sets[2] = { D_TEXT, D_LEVEL };
	uint8_t *cb = (uint8_t *)xalloc(8 * KiB), *db = (uint8_t *)xalloc(4 * KiB + 64);
	LZ4_streamHC_t *hc = LZ4_createStreamHC();
	if (!cb || !db || !hc) return;
	log_printf("T2c;set;record;codec;dict;records;raw;csize;ratio_pct;us_per_record;bad\n");
	page_begin(5, "T2c small records, alone vs 32 KB dictionary");
	page_line(COLOR_LIGHT, "set   record codec  dict  size%%  us/record");
	for (int si = 0; si < 2; si++) {
		const uint8_t *base = g_data[sets[si]].buf, *dict = base;
		ZSTD_CDict *cdict = ZSTD_createCDict(dict, DICT_BYTES, 19);
		ZSTD_DDict *ddict = ZSTD_createDDict(dict, DICT_BYTES);
		for (int ri = 0; ri < 3; ri++) {
			uint32_t R = rsz[ri], nrec = (DATA_BYTES - DICT_BYTES) / R;
			if (nrec > 128) nrec = 128;
			for (int codec = 0; codec < 2; codec++)
				for (int use_dict = 0; use_dict < 2; use_dict++) {
					uint32_t total = 0, us = 0;
					int bad = 0;
					status("T2c %s rec %u %s%s", g_data[sets[si]].id, (unsigned)R, codec ? "zstd" : "lz4hc", use_dict ? "+dict" : "");
					for (uint32_t i = 0; i < nrec; i++) {
						const uint8_t *rec = base + DICT_BYTES + i * R;
						int cs;
						if (codec == 0) {
							if (use_dict) {
								LZ4_resetStreamHC_fast(hc, 9);
								LZ4_loadDictHC(hc, (const char *)dict, DICT_BYTES);
								cs = LZ4_compress_HC_continue(hc, (const char *)rec, (char *)cb, (int)R, 8 * KiB);
							} else cs = LZ4_compress_HC((const char *)rec, (char *)cb, (int)R, 8 * KiB, 9);
						} else {
							size_t r = use_dict ? ZSTD_compress_usingCDict(g_zc, cb, 8 * KiB, rec, R, cdict)
							                    : ZSTD_compressCCtx(g_zc, cb, 8 * KiB, rec, R, 19);
							cs = ZSTD_isError(r) ? -1 : (int)r;
						}
						if (cs <= 0) { bad++; continue; }
						total += (uint32_t)cs;
						/* decode: the record is cold (just fetched from a big pool), the dictionary is not
						   flushed every time - a game keeps it in use */
						sceKernelDcacheWritebackInvalidateRange(cb, 8 * KiB);
						uint32_t t0 = now_us();
						int ds;
						if (codec == 0)
							ds = use_dict ? LZ4_decompress_safe_usingDict((const char *)cb, (char *)db, cs, (int)R, (const char *)dict, DICT_BYTES)
							              : LZ4_decompress_safe((const char *)cb, (char *)db, cs, (int)R);
						else {
							size_t r = use_dict ? ZSTD_decompress_usingDDict(g_zd, db, R, cb, (size_t)cs, ddict)
							                    : ZSTD_decompressDCtx(g_zd, db, R, cb, (size_t)cs);
							ds = ZSTD_isError(r) ? -1 : (int)r;
						}
						us += now_us() - t0;
						if (ds != (int)R || memcmp(db, rec, R)) bad++;
					}
					log_printf("T2c;%s;%u;%s;%s;%u;%u;%u;%.1f;%.2f;%d\n", g_data[sets[si]].id, (unsigned)R, codec ? "zstd19" : "lz4hc9",
					           use_dict ? "32K" : "none", (unsigned)nrec, (unsigned)(nrec * R), (unsigned)total,
					           100.0 * total / (nrec * R), (double)us / nrec, bad);
					page_line(bad ? COLOR_RED : COLOR_WHITE, "%-5s %6u %-6s %-5s %5.1f %9.2f", g_data[sets[si]].id, (unsigned)R,
					          codec ? "zstd" : "lz4hc", use_dict ? "32K" : "none", 100.0 * total / (nrec * R), (double)us / nrec);
				}
		}
		ZSTD_freeCDict(cdict);
		ZSTD_freeDDict(ddict);
	}
	LZ4_freeStreamHC(hc);
	free(cb);
	free(db);
}

void t_access(void)
{
	g_raw = g_arena[1];                                                    /* 2560 KB */
	g_cpool = g_arena[0];                                                  /* 3008 KB >= POOL + POOL/8 + 640*64 */
	g_coff = (uint32_t *)xalloc((POOL_BYTES / (4 * KiB) + 1) * 4);
	g_blk_slot = (int32_t *)xalloc((POOL_BYTES / (4 * KiB)) * 4);
	g_cache = (uint8_t *)xalloc(CACHE_BYTES);
	uint8_t *scratch = (uint8_t *)xalloc(64 * KiB + 64);
	g_zc = ZSTD_createCCtx();
	g_zd = ZSTD_createDCtx();
	if (!g_raw || !g_cpool || !g_coff || !g_blk_slot || !g_cache || !scratch || !g_zc || !g_zd) {
		log_printf("T2 NOT RUN: buffers missing\n");
		page_begin(4, "T2 compressed pool");
		page_line(COLOR_RED, "not run: out of memory (see log)");
		return;
	}
	for (int d = 0; d < D_COUNT; d++) memcpy(g_raw + d * DATA_BYTES, g_data[d].buf, DATA_BYTES);

	static const uint32_t bsz[3] = { 4 * KiB, 16 * KiB, 64 * KiB };
	static const char *pat[3] = { "uniform", "walk", "hot" };
	log_printf("T2;codec;block;pattern;mode;fetches;pool_bytes;ratio_pct;us_total;us_per_fetch;hit_pct;ram_bytes;bad\n");
	page_begin(4, "T2 1 KB items from a 2.5 MB compressed pool");
	page_line(COLOR_LIGHT, "codec  blk pattern mode      us/item  hit%%  RAM KB  pool%%");
	for (int codec = 0; codec < 2 && !g_exit_requested; codec++)
		for (int bi = 0; bi < 3 && !g_exit_requested; bi++) {
			status("T2 building pool: %s, %u KB blocks", codec ? "zstd19" : "lz4hc", (unsigned)(bsz[bi] / KiB));
			if (build_pool(bsz[bi], codec)) { log_printf("T2 pool build FAILED\n"); continue; }
			uint32_t pool = g_coff[g_nblk];
			for (int pk = 0; pk < 3; pk++) {
				make_pattern(pk, 0xC0FFEEu + (uint32_t)pk);
				for (int mode = 0; mode < 3; mode++) {
					if (mode == 1 && pk != 0) continue;           /* no-cache only for the uniform pattern */
					if (mode == 0 && (codec || bi)) continue;      /* the raw baseline once per pattern */
					int bad = 0;
					status("T2 %s %uK %s %s", codec ? "zstd" : "lz4", (unsigned)(bsz[bi] / KiB), pat[pk], mode == 0 ? "raw" : mode == 1 ? "nocache" : "lru");
					uint32_t us = run_fetches(mode, scratch, &bad);
					uint32_t ram = mode == 0 ? POOL_BYTES : pool + (mode == 2 ? CACHE_BYTES : g_bs);
					double hit = mode == 2 ? 100.0 * g_hits / (g_hits + g_miss) : 0.0;
					log_printf("T2;%s;%u;%s;%s;%d;%u;%.1f;%u;%.2f;%.1f;%u;%d\n", mode == 0 ? "raw" : codec ? "zstd19" : "lz4hc9",
					           (unsigned)(mode == 0 ? 0 : g_bs), pat[pk], mode == 0 ? "memcpy" : mode == 1 ? "decode_each" : "lru256K",
					           NFETCH, (unsigned)(mode == 0 ? POOL_BYTES : pool), mode == 0 ? 100.0 : 100.0 * pool / POOL_BYTES,
					           (unsigned)us, (double)us / NFETCH, hit, (unsigned)ram, bad);
					page_line(bad ? COLOR_RED : mode == 0 ? COLOR_CYAN : COLOR_WHITE, "%-6s %3u %-7s %-8s %8.2f %5.1f %7u %6.1f",
					          mode == 0 ? "raw" : codec ? "zstd19" : "lz4hc", (unsigned)(mode == 0 ? 0 : g_bs / KiB), pat[pk],
					          mode == 0 ? "memcpy" : mode == 1 ? "decode" : "lru256K", (double)us / NFETCH, hit, (unsigned)(ram / KiB),
					          mode == 0 ? 100.0 : 100.0 * pool / POOL_BYTES);
				}
			}
		}
	if (!g_exit_requested) t2c();
	ZSTD_freeCCtx(g_zc);
	ZSTD_freeDCtx(g_zd);
	free(scratch); free(g_cache); free(g_blk_slot); free(g_coff);
	g_raw = g_cpool = g_cache = 0;
}
