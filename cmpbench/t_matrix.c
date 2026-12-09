/*
 * t_matrix.c - T1: every codec x every data type.
 *
 * For each of the ten 256 KB data sets and each codec:
 *   compress once (timed; the data cache is flushed first), then decompress RUNS times, each time
 *   from a cold cache (writeback + invalidate all: data just read from the card, or decompressed long
 *   after it was loaded). The output is compared with the original after every run: a codec that is
 *   fast because it did not really decode shows up as BAD, not as a good time.
 * Codecs with same_data_as decode another codec's bytes (the LZ4HC bytes for l4own / l4spa / klz4,
 * the deflate-9 bytes for kdfl), so their ratio is that codec's ratio.
 *
 * Speeds are MB/s of OUTPUT (decompressed) bytes, 1 MB = 10^6 bytes, for compression of INPUT bytes.
 */
#include <pspkernel.h>
#include <stdlib.h>
#include <string.h>
#include "cmpbench.h"

static uint8_t *g_cbuf[C_COUNT];          /* compressed bytes of the current data set, per producer codec */
static uint8_t *g_dbuf;                    /* decompression target: DATA_BYTES, then CANARY_BYTES of canary */
int g_sys_calls = 0;                       /* kernel-mode decoder calls this run (logged) */

/* canary words right after the 256 KB output, set before and checked after every decompression call
   (owner's condition B for the kernel-mode decoders; applied to every codec) */
#define CANARY_BYTES 64u
#define CANARY_WORD 0xC0DEC0DEu
static void canary_set(void)
{
	uint32_t *w = (uint32_t *)(g_dbuf + DATA_BYTES);
	for (uint32_t i = 0; i < CANARY_BYTES / 4; i++) w[i] = CANARY_WORD ^ i;
}
static int canary_ok(void)
{
	const uint32_t *w = (const uint32_t *)(g_dbuf + DATA_BYTES);
	for (uint32_t i = 0; i < CANARY_BYTES / 4; i++)
		if (w[i] != (CANARY_WORD ^ i)) return 0;
	return 1;
}

static int producer(int c) { return g_codecs[c].same_data_as >= 0 ? g_codecs[c].same_data_as : c; }

static int sys_allowed(int c) { return !g_codecs[c].needs_sys || (g_sys_on && !g_is_emulator); }

static void run_cell(int c, int d)
{
	const Codec *k = &g_codecs[c];
	Cell *cell = &g_cell[c][d];
	const uint8_t *src = g_data[d].buf;
	unsigned stride = g_data[d].stride;
	uint32_t cap = codec_bound(DATA_BYTES);
	memset(cell, 0, sizeof *cell);
	if (!sys_allowed(c)) { cell->csize = -100; return; }

	if (k->compress) {
		dcache_flush_all();
		uint32_t t0 = now_us();
		int r = k->compress(src, DATA_BYTES, g_cbuf[c], cap, stride);
		cell->c_us = now_us() - t0;
		cell->csize = r > 0 ? r : (r ? r : -1);
		if (r <= 0) return;
	} else {
		cell->csize = g_cell[producer(c)][d].csize;
		if (cell->csize <= 0) return;
	}
	const uint8_t *cb = g_cbuf[producer(c)];
	uint32_t t[RUNS];
	int runs = 0;
	/* kernel-mode decoders (sys_on.txt): ONE call per data set (owner's condition B), not RUNS */
	int nruns = k->needs_sys ? 1 : RUNS;
	for (int i = 0; i < nruns && !g_exit_requested; i++) {
		memset(g_dbuf, 0xA5, 64);              /* a decoder that writes nothing cannot match the data */
		canary_set();
		dcache_flush_all();
		uint32_t t0 = now_us();
		int r = k->decompress(cb, (uint32_t)cell->csize, g_dbuf, DATA_BYTES, stride);
		t[i] = now_us() - t0;
		runs++;
		if (k->needs_sys) g_sys_calls++;
		if (!canary_ok()) {
			/* something wrote past the 256 KB output: record it, and no more kernel-mode calls this run */
			cell->bad++;
			log_printf("T1 CANARY BROKEN after %s %s (rc %d): output overran its buffer%s\n", k->id, g_data[d].id, r,
			           k->needs_sys ? "; sys decoders disabled for the rest of the run" : "");
			if (k->needs_sys) g_sys_on = 0;
			break;
		}
		if (r != (int)DATA_BYTES || memcmp(g_dbuf, src, DATA_BYTES)) {
			cell->bad++;
			log_printf("T1 BAD %s %s rc %d\n", k->id, g_data[d].id, r);
			break;
		}
	}
	uint32_t best = 0xFFFFFFFFu;
	for (int i = 0; i < runs; i++) if (t[i] < best) best = t[i];
	/* median of up to RUNS values */
	for (int i = 0; i < runs; i++)
		for (int j = i + 1; j < runs; j++)
			if (t[j] < t[i]) { uint32_t x = t[i]; t[i] = t[j]; t[j] = x; }
	cell->d_us = runs ? best : 0;
	cell->d_us_med = runs ? t[runs / 2] : 0;
}

void t_matrix(void)
{
	/* build 4: all in arena A (3008 KB): the output (256 KB + 64 B canary), then three compressed buffers - the
	   LZ4HC and deflate-9 copies that other rows decode again, and one shared by every other codec */
	uint32_t cb = codec_bound(DATA_BYTES);
	if (!g_arena[0] || DATA_BYTES + CANARY_BYTES + 3u * ((cb + 63u) & ~63u) > g_arena_bytes[0]) { log_printf("T1 NOT RUN: arena\n"); return; }
	g_dbuf = g_arena[0];
	for (int c = 0; c < C_COUNT; c++)
		if (g_codecs[c].compress) {
			uint32_t slot = c == C_LZ4HC ? 1u : c == C_ZL9 ? 2u : 0u;
			g_cbuf[c] = g_arena[0] + ((DATA_BYTES + CANARY_BYTES + 63u) & ~63u) + slot * ((cb + 63u) & ~63u);
		}
	if (!g_dbuf) return;
	log_printf("T1;codec;data;raw;csize;ratio_pct;c_us;c_MBps;d_us_best;d_us_med;d_MBps_best;bad\n");
	for (int d = 0; d < D_COUNT && !g_exit_requested; d++) {
		for (int c = 0; c < C_COUNT && !g_exit_requested; c++) {
			if (g_codecs[c].compress && !g_cbuf[c]) continue;
			status("T1 %s / %s (%d/%d)", g_data[d].id, g_codecs[c].id, d * C_COUNT + c + 1, D_COUNT * C_COUNT);
			run_cell(c, d);
			const Cell *x = &g_cell[c][d];
			log_printf("T1;%s;%s;%u;%d;%.1f;%u;%.2f;%u;%u;%.2f;%d\n", g_codecs[c].id, g_data[d].id, DATA_BYTES,
			           (int)x->csize, x->csize > 0 ? 100.0 * x->csize / DATA_BYTES : 0.0,
			           g_codecs[c].compress ? (unsigned)x->c_us : 0u, g_codecs[c].compress ? mbps(DATA_BYTES, x->c_us) : 0.0,
			           (unsigned)x->d_us, (unsigned)x->d_us_med, mbps(DATA_BYTES, x->d_us), x->bad);
		}
	}
	log_printf("T1 kernel-mode decoder calls: %d (sys_on %d; at most one per codec per data set)\n", g_sys_calls, g_sys_on);
	/* totals over the ten types: a "level pack" of everything */
	log_printf("T1SUM;codec;raw;csize;ratio_pct;c_MBps;d_MBps;bad_cells\n");
	for (int c = 0; c < C_COUNT; c++) {
		uint64_t cs = 0, cu = 0, du = 0;
		int bad = 0, ok = 1;
		for (int d = 0; d < D_COUNT; d++) {
			const Cell *x = &g_cell[c][d];
			if (x->csize <= 0 || !x->d_us) ok = 0;
			cs += x->csize > 0 ? (uint32_t)x->csize : 0;
			cu += x->c_us;
			du += x->d_us;
			bad += x->bad;
		}
		if (!ok) { log_printf("T1SUM;%s;-;-;-;-;-;%d\n", g_codecs[c].id, bad); continue; }
		log_printf("T1SUM;%s;%u;%u;%.1f;%.2f;%.2f;%d\n", g_codecs[c].id, D_COUNT * DATA_BYTES, (unsigned)cs,
		           100.0 * (double)cs / (D_COUNT * DATA_BYTES), g_codecs[c].compress ? (double)D_COUNT * DATA_BYTES / (double)cu : 0.0,
		           (double)D_COUNT * DATA_BYTES / (double)du, bad);
	}
	for (int c = 0; c < C_COUNT; c++) g_cbuf[c] = 0;
	g_dbuf = 0;
}
