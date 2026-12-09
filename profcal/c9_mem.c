/*
 * c9_mem.c - C9: allocation counters by linker wrap, and what the memory queries cost.
 *
 * The Makefile links with --wrap=malloc,free,calloc,realloc,memalign, so every call to them from this
 * program's objects lands in __wrap_* below, which counts calls and bytes and forwards to __real_*.
 * newlib's own internal allocations (_malloc_r inside stdio, for example) do not pass through malloc()
 * and are not counted; mallinfo() sees them. The counters are plain globals: only the main thread
 * allocates here.
 *
 * Tests: a known pattern of 1000 allocations of known sizes, freed in reverse (counts and bytes must be
 * exact); a deliberate leak of 37 blocks of 1000 B (live count +37, mallinfo uordblks up by at least
 * 37000) that is freed afterwards; the cost of a wrapped malloc(64)+free pair against __real_; the cost
 * of mallinfo(), sceKernelMaxFreeMemSize() and sceKernelTotalFreeMemSize().
 */
#include <pspkernel.h>
#include <pspsysmem.h>
#include <malloc.h>
#include <stdlib.h>
#include <string.h>
#include "profcal.h"

C9Res g_c9;

static volatile uint32_t g_n_alloc, g_n_free, g_bytes, g_live;

void *__real_malloc(size_t n);
void __real_free(void *p);
void *__real_calloc(size_t n, size_t m);
void *__real_realloc(void *p, size_t n);
void *__real_memalign(size_t a, size_t n);
void *__wrap_malloc(size_t n);
void __wrap_free(void *p);
void *__wrap_calloc(size_t n, size_t m);
void *__wrap_realloc(void *p, size_t n);
void *__wrap_memalign(size_t a, size_t n);

void *__wrap_malloc(size_t n)
{
	void *p = __real_malloc(n);
	if (p) { g_n_alloc++; g_bytes += n; g_live++; }
	return p;
}

void __wrap_free(void *p)
{
	if (p) { g_n_free++; g_live--; }
	__real_free(p);
}

void *__wrap_calloc(size_t n, size_t m)
{
	void *p = __real_calloc(n, m);
	if (p) { g_n_alloc++; g_bytes += n * m; g_live++; }
	return p;
}

void *__wrap_realloc(void *p, size_t n)
{
	void *q = __real_realloc(p, n);
	if (q && !p) { g_n_alloc++; g_live++; }
	if (q) g_bytes += n;
	return q;
}

void *__wrap_memalign(size_t a, size_t n)
{
	void *p = __real_memalign(a, n);
	if (p) { g_n_alloc++; g_bytes += n; g_live++; }
	return p;
}

void c9_run(void)
{
	static void *blk[1000];
	memset(&g_c9, 0, sizeof g_c9);
	progress("C9: allocation counters...");

	/* a known pattern */
	uint32_t a0 = g_n_alloc, f0 = g_n_free, b0 = g_bytes, expect = 0;
	for (int i = 0; i < 1000; i++) {
		uint32_t sz = 16u + (uint32_t)(i * 37) % 4081u;
		expect += sz;
		blk[i] = malloc(sz);
	}
	for (int i = 999; i >= 0; i--) free(blk[i]);
	g_c9.pattern_allocs = 1000;
	g_c9.pattern_frees = 1000;
	g_c9.pattern_bytes_expected = expect;
	g_c9.counted_allocs = g_n_alloc - a0;
	g_c9.counted_frees = g_n_free - f0;
	g_c9.counted_bytes = g_bytes - b0;

	/* a deliberate leak, then cleaned up */
	struct mallinfo m0 = mallinfo();
	uint32_t live0 = g_live;
	for (int i = 0; i < 37; i++) blk[i] = malloc(1000);
	struct mallinfo m1 = mallinfo();
	g_c9.leak_blocks = 37;
	g_c9.leak_live_delta = g_live - live0;
	g_c9.leak_uord_delta = (int32_t)(m1.uordblks - m0.uordblks);
	for (int i = 0; i < 37; i++) free(blk[i]);

	/* cost of a wrapped pair against the real one: 10000 pairs, best of 5 */
	uint32_t bw = 0xFFFFFFFFu, br = 0xFFFFFFFFu;
	for (int r = 0; r < 5; r++) {
		uint32_t t0 = now_us();
		for (int i = 0; i < 10000; i++) { void *p = malloc(64); g_sink += (uint32_t)p; free(p); }
		uint32_t t = now_us() - t0;
		if (t < bw) bw = t;
		t0 = now_us();
		for (int i = 0; i < 10000; i++) { void *p = __real_malloc(64); g_sink += (uint32_t)p; __real_free(p); }
		t = now_us() - t0;
		if (t < br) br = t;
	}
	g_c9.wrap_pair_ns = bw * 1000.0 / 10000.0;
	g_c9.real_pair_ns = br * 1000.0 / 10000.0;

	/* cost of the queries: 100 each */
	uint32_t t0 = now_us();
	for (int i = 0; i < 100; i++) { struct mallinfo mi = mallinfo(); g_sink += mi.uordblks; }
	g_c9.mallinfo_us = (now_us() - t0) / 100.0;
	t0 = now_us();
	for (int i = 0; i < 100; i++) g_sink += sceKernelMaxFreeMemSize();
	g_c9.maxfree_us = (now_us() - t0) / 100.0;
	t0 = now_us();
	for (int i = 0; i < 100; i++) g_sink += sceKernelTotalFreeMemSize();
	g_c9.totalfree_us = (now_us() - t0) / 100.0;

	struct mallinfo me = mallinfo();
	g_c9.arena = me.arena;
	g_c9.uordblks = me.uordblks;
	g_c9.fordblks = me.fordblks;
	g_c9.maxfree = sceKernelMaxFreeMemSize();
	g_c9.totalfree = sceKernelTotalFreeMemSize();
	g_c9.have = 1;

	log_printf("--- C9 memory counters ---\n");
	log_printf("C9 pattern: %u allocs / %u frees / %u bytes expected; counted %u / %u / %u\n",
	           (unsigned)g_c9.pattern_allocs, (unsigned)g_c9.pattern_frees, (unsigned)g_c9.pattern_bytes_expected,
	           (unsigned)g_c9.counted_allocs, (unsigned)g_c9.counted_frees, (unsigned)g_c9.counted_bytes);
	log_printf("C9 leak of %u x 1000 B: live count +%u, mallinfo uordblks %+d B\n", (unsigned)g_c9.leak_blocks,
	           (unsigned)g_c9.leak_live_delta, (int)g_c9.leak_uord_delta);
	log_printf("C9 malloc(64)+free pair: wrapped %.1f ns, real %.1f ns, wrap cost %.1f ns\n", g_c9.wrap_pair_ns,
	           g_c9.real_pair_ns, g_c9.wrap_pair_ns - g_c9.real_pair_ns);
	log_printf("C9 cost per call: mallinfo %.2f us, sceKernelMaxFreeMemSize %.2f us, sceKernelTotalFreeMemSize "
	           "%.2f us\n", g_c9.mallinfo_us, g_c9.maxfree_us, g_c9.totalfree_us);
	log_printf("C9 at the end: mallinfo arena %u uordblks %u fordblks %u; kernel max free %u total free %u\n",
	           (unsigned)g_c9.arena, (unsigned)g_c9.uordblks, (unsigned)g_c9.fordblks, (unsigned)g_c9.maxfree,
	           (unsigned)g_c9.totalfree);
}
