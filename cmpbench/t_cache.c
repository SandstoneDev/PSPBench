/*
 * t_cache.c - T3: what the 16 KB data cache does to decompression; T4: working memory per codec.
 *
 * T3a block size sweep: LZ4HC (own decoder) and zstd 19 on the mixed pool, blocks of 1, 4, 16, 64, 256 KB.
 *     cold = the D-cache is flushed before every block (the block was not touched recently);
 *     hot  = the same block decoded again right away (input and output may still be cached).
 *     MB/s of output. Small blocks show the fixed cost per call (zstd: frame header, tables).
 * T3b does a decode leave its output in the cache for the consumer? A 16 KB block is decoded, then the
 *     consumer reads all of it once: time of that read after the decode vs after a flush (the raw case).
 * T3c pollution: a game keeps an 8 KB working set hot. Its read time is measured after nothing, after an
 *     LZ4 decode of 4 KB and of 64 KB (all lines evicted?), to give the hidden cost of a decode to the code
 *     that runs after it.
 * T4  working memory of each codec, decoder and encoder: measured from the library (sizeof the context,
 *     malloc delta) - not the data buffers, which every codec needs alike.
 */
#include <pspkernel.h>
#include <stdlib.h>
#include <stdio.h>
#include <string.h>
#include <lz4hc.h>
#define ZSTD_STATIC_LINKING_ONLY
#include <zstd.h>
#include "cmpbench.h"
#include "lz4own.h"

static uint32_t g_sink;

static uint32_t read_all(const uint8_t *p, uint32_t n)
{
	const uint32_t *w = (const uint32_t *)p;
	uint32_t s = 0;
	for (uint32_t i = 0; i < n / 4; i += 4) s += w[i] + w[i + 1] + w[i + 2] + w[i + 3];
	return s;
}

void t_cache(void)
{
	static const uint32_t bsz[5] = { 1 * KiB, 4 * KiB, 16 * KiB, 64 * KiB, 256 * KiB };
	uint8_t *src = g_data[D_GEO16].buf;                    /* a mid-ratio set: geometry */
	uint8_t *cb = (uint8_t *)xalloc(codec_bound(DATA_BYTES)), *db = (uint8_t *)xalloc(DATA_BYTES + 64);
	ZSTD_CCtx *zc = ZSTD_createCCtx();
	ZSTD_DCtx *zd = ZSTD_createDCtx();
	if (!cb || !db || !zc || !zd) return;

	log_printf("T3a;codec;block;blocks;csize;cold_us;cold_MBps;hot_us;hot_MBps;bad\n");
	page_begin(6, "T3 cache effects (geo16) + T4 working memory");
	page_line(COLOR_LIGHT, "codec   block  cold MB/s  hot MB/s  size%%");
	for (int codec = 0; codec < 2; codec++)
		for (int bi = 0; bi < 5 && !g_exit_requested; bi++) {
			uint32_t bs = bsz[bi], nb = DATA_BYTES / bs, csum = 0, cold = 0, hot = 0;
			int bad = 0;
			status("T3a %s %u KB blocks", codec ? "zstd19" : "lz4hc", (unsigned)(bs / KiB));
			for (uint32_t b = 0; b < nb; b++) {
				int cs;
				if (codec == 0) cs = LZ4_compress_HC((const char *)src + b * bs, (char *)cb, (int)bs, (int)codec_bound(bs), 9);
				else {
					size_t r = ZSTD_compressCCtx(zc, cb, codec_bound(bs), src + b * bs, bs, 19);
					cs = ZSTD_isError(r) ? -1 : (int)r;
				}
				if (cs <= 0) { bad++; continue; }
				csum += (uint32_t)cs;
				for (int pass = 0; pass < 2; pass++) {
					if (pass == 0) dcache_flush_all();
					uint32_t t0 = now_us();
					int r;
					if (codec == 0) r = lz4own_decode(cb, (uint32_t)cs, db, bs);
					else {
						size_t z = ZSTD_decompressDCtx(zd, db, bs, cb, (size_t)cs);
						r = ZSTD_isError(z) ? -1 : (int)z;
					}
					uint32_t t = now_us() - t0;
					if (pass == 0) cold += t; else hot += t;
					if (r != (int)bs || memcmp(db, src + b * bs, bs)) bad++;
				}
			}
			log_printf("T3a;%s;%u;%u;%u;%u;%.2f;%u;%.2f;%d\n", codec ? "zstd19" : "l4own", (unsigned)bs, (unsigned)nb,
			           (unsigned)csum, (unsigned)cold, mbps(DATA_BYTES, cold), (unsigned)hot, mbps(DATA_BYTES, hot), bad);
			page_line(bad ? COLOR_RED : COLOR_WHITE, "%-6s %5uK %10.1f %9.1f %6.1f", codec ? "zstd19" : "l4own", (unsigned)(bs / KiB),
			          mbps(DATA_BYTES, cold), mbps(DATA_BYTES, hot), 100.0 * csum / DATA_BYTES);
		}

	/* T3b: 16 KB block, consumer reads it after the decode vs after a flush */
	{
		uint32_t bs = 16 * KiB, best_after = 0xFFFFFFFFu, best_cold = 0xFFFFFFFFu;
		int cs = LZ4_compress_HC((const char *)src, (char *)cb, (int)bs, (int)codec_bound(bs), 9);
		for (int k = 0; k < 8 && cs > 0; k++) {
			dcache_flush_all();
			lz4own_decode(cb, (uint32_t)cs, db, bs);
			uint32_t t0 = now_us();
			g_sink += read_all(db, bs);
			uint32_t t = now_us() - t0;
			if (t < best_after) best_after = t;
			dcache_flush_all();
			t0 = now_us();
			g_sink += read_all(db, bs);
			t = now_us() - t0;
			if (t < best_cold) best_cold = t;
		}
		log_printf("T3b;read 16K after own LZ4 decode;%u us;after flush (cold);%u us\n", (unsigned)best_after, (unsigned)best_cold);
		page_line(COLOR_WHITE, "read 16K: after decode %u us, cold %u us", (unsigned)best_after, (unsigned)best_cold);
	}

	/* T3c: an 8 KB hot working set, read after nothing / after a 4 KB / after a 64 KB decode */
	{
		uint8_t *ws = (uint8_t *)xalloc(8 * KiB);
		uint32_t r4 = 4 * KiB, r64 = 64 * KiB;
		uint8_t *c4 = (uint8_t *)xalloc(codec_bound(r4)), *c64 = (uint8_t *)xalloc(codec_bound(r64));
		if (ws && c4 && c64) {
			memset(ws, 1, 8 * KiB);
			int s4 = LZ4_compress_HC((const char *)src, (char *)c4, (int)r4, (int)codec_bound(r4), 9);
			int s64 = LZ4_compress_HC((const char *)src, (char *)c64, (int)r64, (int)codec_bound(r64), 9);
			uint32_t best[3] = { 0xFFFFFFFFu, 0xFFFFFFFFu, 0xFFFFFFFFu };
			for (int k = 0; k < 16; k++)
				for (int v = 0; v < 3; v++) {
					g_sink += read_all(ws, 8 * KiB);              /* make it hot */
					g_sink += read_all(ws, 8 * KiB);
					if (v == 1) lz4own_decode(c4, (uint32_t)s4, db, r4);
					if (v == 2) lz4own_decode(c64, (uint32_t)s64, db, r64);
					uint32_t t0 = now_us();
					for (int rep = 0; rep < 4; rep++) g_sink += read_all(ws, 8 * KiB);
					uint32_t t = now_us() - t0;
					if (t < best[v]) best[v] = t;
				}
			log_printf("T3c;8K working set x4 reads;after nothing %u us;after 4K decode %u us;after 64K decode %u us\n",
			           (unsigned)best[0], (unsigned)best[1], (unsigned)best[2]);
			page_line(COLOR_WHITE, "8K set x4: %u us; after 4K dec %u; after 64K dec %u", (unsigned)best[0], (unsigned)best[1],
			          (unsigned)best[2]);
		}
		free(ws); free(c4); free(c64);
	}
	ZSTD_freeCCtx(zc);
	ZSTD_freeDCtx(zd);
	free(cb);
	free(db);
	log_printf("T3;sink %u\n", (unsigned)g_sink);
}

void t_work_memory(void)
{
	log_printf("T4;codec;decoder_bytes;encoder_bytes;licence\n");
	page_line(COLOR_LIGHT, "T4 working memory, KB: decoder / encoder");
	char acc[64] = "";
	for (int c = 0; c < C_COUNT; c++) {
		uint32_t dec = codec_work_bytes(c, 0), enc = codec_work_bytes(c, 1);
		log_printf("T4;%s;%u;%u;%s\n", g_codecs[c].id, (unsigned)dec, (unsigned)enc, g_codecs[c].licence);
		char one[32];
		snprintf(one, sizeof one, "%-5s %5.1f/%-6.1f ", g_codecs[c].id, dec / 1024.0, enc / 1024.0);
		strcat(acc, one);
		if ((c % 3) == 2 || c == C_COUNT - 1) { page_line(COLOR_WHITE, "%s", acc); acc[0] = 0; }
	}
}
