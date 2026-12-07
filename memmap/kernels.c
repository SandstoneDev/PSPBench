/*
 * kernels.c - the timed inner loops and the measurement helpers every section uses.
 *
 * Units: MB/s = 10^6 bytes per second (bytes per microsecond of the 1 MHz system timer), as in
 * MEMBENCH. Every cell is the best of RUNS runs.
 *
 *   m_read     word loads over the range (lw, 16 per 64-byte line, four independent sums).
 *              The D-cache is written back and invalidated before each run, so a cached view
 *              starts cold; with reps > 1 on a range <= 16 KB the later passes hit the L1.
 *   m_write    word stores (sw); through a cached view the time includes the writeback of the
 *              range (sceKernelDcacheWritebackRange), so the data is really in memory at the end.
 *   m_latency  a pointer chase: the range is cut into 64-byte lines (one D-cache line each), the
 *              lines are linked in ONE random cycle (Sattolo's shuffle, as MEMBENCH), every load
 *              depends on the one before. cold: the D-cache is written back and invalidated
 *              before each lap and the lap is timed alone, so every load of the cached view is a
 *              miss; hot: one untimed lap first (for ranges <= 16 KB every load then hits the L1).
 *   m_dma      sceDmacMemcpy, after a writeback + invalidate of the whole D-cache (the DMAC does
 *              not see the cache).
 *
 * NO_LIBCALL keeps gcc from turning a loop into a call to memcpy / memset.
 */
#include <pspkernel.h>
#include <pspdmac.h>
#include <psputils.h>
#include "memmap.h"

#define NO_LIBCALL __attribute__((noinline, optimize("no-tree-loop-distribute-patterns")))

uint32_t now_us(void) { return sceKernelGetSystemTimeLow(); }

uint32_t NO_LIBCALL k_read(const volatile uint32_t *p, uint32_t bytes)
{
	uint32_t s0 = 0, s1 = 0, s2 = 0, s3 = 0;
	for (; bytes >= 64; bytes -= 64, p += 16) {
		s0 += p[0] + p[4] + p[8] + p[12];
		s1 += p[1] + p[5] + p[9] + p[13];
		s2 += p[2] + p[6] + p[10] + p[14];
		s3 += p[3] + p[7] + p[11] + p[15];
	}
	return s0 + s1 + s2 + s3;
}

void NO_LIBCALL k_write(volatile uint32_t *p, uint32_t bytes, uint32_t v)
{
	for (; bytes >= 32; bytes -= 32, p += 8) {
		p[0] = v; p[1] = v; p[2] = v; p[3] = v;
		p[4] = v; p[5] = v; p[6] = v; p[7] = v;
	}
}

uint32_t NO_LIBCALL k_chase(uint32_t p, int loads)
{
	while (loads > 0) {
		p = *(volatile uint32_t *)p; p = *(volatile uint32_t *)p;
		p = *(volatile uint32_t *)p; p = *(volatile uint32_t *)p;
		p = *(volatile uint32_t *)p; p = *(volatile uint32_t *)p;
		p = *(volatile uint32_t *)p; p = *(volatile uint32_t *)p;
		loads -= 8;
	}
	return p;
}

static inline uint32_t pattern(uint32_t i, uint32_t seed)
{
	uint32_t x = i * 0x9E3779B1u + seed;
	x ^= x >> 15;
	x *= 0x85EBCA6Bu;
	x ^= x >> 13;
	return x;
}

/* one word of the pattern, for checks that compare word by word (dlgdiag.c) */
uint32_t k_pattern_word(uint32_t i, uint32_t seed) { return pattern(i, seed); }

void NO_LIBCALL k_pattern_fill(volatile uint32_t *p, uint32_t bytes, uint32_t seed)
{
	for (uint32_t i = 0; i < bytes / 4; i++) p[i] = pattern(i, seed);
}

uint32_t NO_LIBCALL k_pattern_check(const volatile uint32_t *p, uint32_t bytes, uint32_t seed)
{
	uint32_t bad = 0;
	for (uint32_t i = 0; i < bytes / 4; i++)
		if (p[i] != pattern(i, seed)) bad++;
	return bad;
}

/* ------------------------------------------------------------------ measurements */
static int is_cached_view(const void *p) { return ((uintptr_t)p & UNCACHED_BIT) == 0; }

double m_read(void *p, uint32_t bytes, int reps)
{
	uint32_t best = 0xFFFFFFFFu;
	for (int k = 0; k < RUNS; k++) {
		sceKernelDcacheWritebackInvalidateAll();
		uint32_t t0 = now_us();
		for (int r = 0; r < reps; r++) g_sink += k_read((const volatile uint32_t *)p, bytes);
		uint32_t t = now_us() - t0;
		if (t < best) best = t;
	}
	if (best == 0) best = 1;
	return (double)bytes * reps / (double)best;
}

double m_write(void *p, uint32_t bytes, int reps)
{
	uint32_t best = 0xFFFFFFFFu;
	int cached = is_cached_view(p);
	for (int k = 0; k < RUNS; k++) {
		sceKernelDcacheWritebackInvalidateAll();
		uint32_t t0 = now_us();
		for (int r = 0; r < reps; r++) k_write((volatile uint32_t *)p, bytes, 0x5A5A0000u + (uint32_t)r);
		if (cached) sceKernelDcacheWritebackRange(p, bytes);
		uint32_t t = now_us() - t0;
		if (t < best) best = t;
	}
	if (best == 0) best = 1;
	return (double)bytes * reps / (double)best;
}

/* next[i] = the line after line i; LAT_BYTES / 64 entries at most */
static uint32_t g_next[LAT_BYTES / 64];
static uint32_t g_rng = 0x12345678u;

static uint32_t rnd(void)
{
	g_rng ^= g_rng << 13;
	g_rng ^= g_rng >> 17;
	g_rng ^= g_rng << 5;
	return g_rng;
}

double m_latency(void *view, uint32_t bytes, int cold)
{
	uint32_t n = bytes / 64;
	if (n < 16) return 0.0;
	if (n > LAT_BYTES / 64) n = LAT_BYTES / 64;
	for (uint32_t i = 0; i < n; i++) g_next[i] = i;
	for (uint32_t i = n - 1; i > 0; i--) {         /* Sattolo: one single cycle through every line */
		uint32_t j = rnd() % i, t = g_next[i];
		g_next[i] = g_next[j];
		g_next[j] = t;
	}
	uint32_t base = (uint32_t)(uintptr_t)view;
	volatile uint32_t *w = (volatile uint32_t *)view;
	for (uint32_t i = 0; i < n; i++) w[i * 16] = base + g_next[i] * 64u;
	sceKernelDcacheWritebackInvalidateAll();

	int loads = (int)(n & ~7u);
	int laps = (int)(131072u / (uint32_t)loads);
	if (laps < 1) laps = 1;
	if (laps > 64) laps = 64;
	double best = 1e30;
	uint32_t p = base;
	for (int k = 0; k < RUNS; k++) {
		uint32_t total = 0;
		if (!cold) p = k_chase(p, loads);              /* one untimed lap loads the lines into the L1 */
		for (int l = 0; l < laps; l++) {
			if (cold) sceKernelDcacheWritebackInvalidateAll();   /* every lap starts cold */
			uint32_t t0 = now_us();
			p = k_chase(p, loads);
			total += now_us() - t0;
		}
		double ns = (double)total * 1000.0 / ((double)loads * laps);
		if (ns < best) best = ns;
	}
	g_sink += p;
	return best;
}

double m_dma(void *dst, void *src, uint32_t bytes, int *rc)
{
	uint32_t best = 0xFFFFFFFFu;
	int r = 0;
	for (int k = 0; k < RUNS; k++) {
		sceKernelDcacheWritebackInvalidateAll();
		uint32_t t0 = now_us();
		r = sceDmacMemcpy(dst, src, bytes);
		uint32_t t = now_us() - t0;
		if (r < 0) break;
		if (t < best) best = t;
	}
	if (rc) *rc = r;
	if (r < 0) return -1.0;
	if (best == 0) best = 1;
	return (double)bytes / (double)best;
}
