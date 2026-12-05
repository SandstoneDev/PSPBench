/*
 * copytest.c - sections 1 and 2: copy and memset methods x routes x sizes.
 *
 * One "cell" = one method on one route at one size.
 *
 * Cold walk: a timed run moves at least RUN_BYTES in ops of `size` bytes,
 * walking through a span of at least 1 MB. The span is bigger than the 16 KB
 * D-cache, so every op starts cold, as a real bulk copy would. The D-cache is
 * written back and emptied before each run (not timed). Any cache maintenance
 * a method needs to be CORRECT is part of the method and is timed.
 *
 * Every cell is verified before it is timed: the destination is filled with a
 * poison pattern, one untimed run is made, and the destination is compared
 * with what it should hold. A method that is fast but wrong shows up as BAD.
 */
#include "bench.h"
#include <pspgu.h>
#include <pspdmac.h>
#include <psputils.h>
#include <string.h>

/* MEMBENCH_MUTATE breaks one method on purpose to prove the verifier works
 * (README, "Verifier self-test"). Never set in a real build. */

const unsigned test_sizes[NSIZES] = { 1 * KB, 4 * KB, 16 * KB, 64 * KB, 256 * KB, 1 * MB, 4 * MB };
const char *const size_name[NSIZES] = { "1K", "4K", "16K", "64K", "256K", "1M", "4M" };

const char *const method_name[NMETH] = {
	"libc", "libcv", "kern", "kernv", "cde", "vfpu", "vfpwb", "swunc", "dmac", "ge32", "ge16", "gefil" };
const char *const method_desc[NMETH] = {
	"newlib memcpy/memset; VRAM via uncached 0x44 pointer",
	"newlib memcpy/memset; VRAM via cached 0x04 pointer + inval src / wbinv dst",
	"sceKernelMemcpy/Memset; VRAM via uncached pointer",
	"sceKernelMemcpy/Memset; VRAM via cached pointer + inval src / wbinv dst",
	"word loop + CACHE 0x18 Create-Dirty-Exclusive per dst line (cached dst)",
	"VFPU lv.q/sv.q, cached dst",
	"VFPU lv.q + CACHE 0x19 + sv.q,wb to uncached dst + vflush (VFPU write buffer)",
	"CPU lw (cached src) / sw to uncached dst alias; dst range invalidated first",
	"sceDmacMemcpy; wb src range, invalidate dst range",
	"GE block transfer sceGuCopyImage 32-bit px, 2 KB rows; wb src, inval dst",
	"GE block transfer sceGuCopyImage 16-bit px, 2 KB rows; wb src, inval dst",
	"GE sprite fill into 8888 buffer (stencil REPLACE writes the alpha byte)",
};

const Route routes[NROUTES] = {
	{ "RR",   "COPY RAM->RAM",          K_COPY, MEM_RAM,  MEM_RAM,  0, 0 },
	{ "RV",   "COPY RAM->VRAM",         K_COPY, MEM_RAM,  MEM_VRAM, 0, 0 },
	{ "VR",   "COPY VRAM->RAM",         K_COPY, MEM_VRAM, MEM_RAM,  0, 0 },
	{ "VV",   "COPY VRAM->VRAM",        K_COPY, MEM_VRAM, MEM_VRAM, 0, 0 },
	{ "uRR",  "COPY uncachedRAM->RAM",  K_COPY, MEM_RAM,  MEM_RAM,  1, 0 },
	{ "hot",  "COPY RAM->RAM, L1-hot",  K_COPY, MEM_RAM,  MEM_RAM,  0, 1 },
	{ "setR", "SET RAM",                K_SET,  -1,       MEM_RAM,  0, 0 },
	{ "setV", "SET VRAM",               K_SET,  -1,       MEM_VRAM, 0, 0 },
};

CellResult copy_results[NROUTES][NMETH][NSIZES];

/* ------------------------------------------------------------------ which cells exist */

int method_applies(const Route *r, int m)
{
	int touches_vram = (r->src_mem == MEM_VRAM || r->dst_mem == MEM_VRAM);
	if (r->kind == K_COPY) {
		switch (m) {
		case M_LIBCV: case M_KERNV: return touches_vram;   /* differ from libc/kern only for VRAM */
		case M_DMAC: case M_GE32: case M_GE16: return !r->src_uncached; /* no CPU read to make uncached */
		case M_GEFIL: return 0;
		default: return 1;
		}
	}
	switch (m) {
	case M_LIBCV: case M_KERNV: case M_GEFIL: return r->dst_mem == MEM_VRAM;
	case M_DMAC: case M_GE32: case M_GE16: return 0;   /* copy-only methods */
	default: return 1;
	}
}

/* Where a cell reads and writes. VRAM routes use the 1 MB VRAM test area
 * (VRAM->VRAM: two halves of 512 KB). Returns 0 if the size does not fit. */
typedef struct { unsigned char *src, *dst; unsigned span; } CellArea;

static int cell_area(const Route *r, unsigned size, CellArea *a)
{
	unsigned capacity = RAM_BUF_SIZE;
	if (r->hot) {
		if (size > 4 * KB) return 0;       /* src + dst must fit in the 16 KB D-cache */
		a->src = ram_a; a->dst = ram_b; a->span = size;
		return 1;
	}
	if (r->src_mem == MEM_VRAM && r->dst_mem == MEM_VRAM) {
		a->src = vtest; a->dst = vtest + VTEST_SIZE / 2; capacity = VTEST_SIZE / 2;
	} else {
		a->src = (r->src_mem == MEM_VRAM) ? vtest : ram_a;
		a->dst = (r->dst_mem == MEM_VRAM) ? vtest : ram_b;
		if (r->src_mem == MEM_VRAM || r->dst_mem == MEM_VRAM) capacity = VTEST_SIZE;
	}
	if (size > capacity) return 0;
	a->span = size > RUN_BYTES ? size : RUN_BYTES;
	if (a->span > capacity) a->span = capacity;
	return 1;
}

/* ------------------------------------------------------------------ one op */

static void cache_writeback(const void *p, unsigned n)  { sceKernelDcacheWritebackRange(p, n); }
static void cache_invalidate(const void *p, unsigned n) { sceKernelDcacheInvalidateRange(p, n); }
static void cache_wb_inval(const void *p, unsigned n)   { sceKernelDcacheWritebackInvalidateRange(p, n); }

/*
 * Two ways to reach VRAM from the CPU:
 *  - uncached pointer (0x44...): simple, always coherent, but every read stalls;
 *  - cached pointer (0x04...): fast reads/writes, but the CPU must invalidate
 *    the cache before reading data someone else wrote, and write the cache
 *    back after writing data someone else will read. That cost is timed.
 * RAM is always used through the cached pointer, except on the uRR route.
 */
static int copy_op(const Route *r, int m, unsigned char *d, unsigned char *s, unsigned n)
{
	int src_vram = (r->src_mem == MEM_VRAM), dst_vram = (r->dst_mem == MEM_VRAM);
	unsigned char *s_unc = (r->src_uncached || src_vram) ? (unsigned char *)UNCACHED(s) : s;
	unsigned char *d_unc = dst_vram ? (unsigned char *)UNCACHED(d) : d;
	unsigned char *s_cpu = r->src_uncached ? (unsigned char *)UNCACHED(s) : s;  /* "cached" methods */
	int inval_src = src_vram && !r->src_uncached;
	void *ret;

	switch (m) {
	case M_LIBC:
		memcpy(d_unc, s_unc, n);
		return 0;
	case M_KERN:
		return sceKernelMemcpy(d_unc, s_unc, n) == (void *)d_unc ? 0 : -1;
	case M_SWUNC:
		cache_invalidate(d, n);             /* drop stale cached copies of dst */
#ifdef MEMBENCH_MUTATE
		n -= 32;                             /* self-test: every swunc copy cell must turn BAD */
#endif
		copy_to_uncached((volatile unsigned *)UNCACHED(d), (const unsigned *)s_unc, n);
		return 0;
	case M_DMAC:                             /* the DMAC does not see the D-cache */
		cache_writeback(s, n);
		cache_invalidate(d, n);
		return sceDmacMemcpy(d, s, n) < 0 ? -1 : 0;
	case M_GE32:
	case M_GE16:                             /* nor does the GE */
		cache_writeback(s, n);
		cache_invalidate(d, n);
		return gpu_copy(d, s, n, m == M_GE32 ? GU_PSM_8888 : GU_PSM_5650);
	}

	/* The remaining methods use the cached view of VRAM. */
	if (inval_src) cache_invalidate(s, n);
	switch (m) {
	case M_LIBCV: memcpy(d, s_cpu, n); ret = d; break;
	case M_KERNV: ret = sceKernelMemcpy(d, s_cpu, n); break;
	case M_CDE:   copy_cde(d, s_cpu, n); ret = d; break;
	case M_VFPU:  vfpu_copy(d, s_cpu, n); ret = d; break;
	case M_VFPWB: vfpu_copy_wb(d, s_cpu, n); return 0;   /* writes memory directly */
	default: return -1;
	}
	if (dst_vram) cache_wb_inval(d, n);
	return ret == (void *)d ? 0 : -1;
}

static int set_op(const Route *r, int m, unsigned char *d, unsigned v, unsigned n)
{
	int dst_vram = (r->dst_mem == MEM_VRAM);
	unsigned char *d_unc = dst_vram ? (unsigned char *)UNCACHED(d) : d;
	int byte = (int)(v & 0xFF);
	void *ret;

	switch (m) {
	case M_LIBC:  memset(d_unc, byte, n); return 0;
	case M_KERN:  return sceKernelMemset(d_unc, byte, n) == (void *)d_unc ? 0 : -1;
	case M_SWUNC: cache_invalidate(d, n); set_to_uncached((volatile unsigned *)UNCACHED(d), v, n); return 0;
	case M_VFPWB: vfpu_set_wb(d, v, n); return 0;
	case M_GEFIL: return gpu_fill((unsigned)d - VRAM_CACHED, v, n);
	case M_LIBCV: memset(d, byte, n); ret = d; break;
	case M_KERNV: ret = sceKernelMemset(d, byte, n); break;
	case M_CDE:   set_cde(d, v, n); ret = d; break;
	case M_VFPU:  vfpu_set(d, v, n); ret = d; break;
	default: return -1;
	}
	if (dst_vram) cache_wb_inval(d, n);
	return ret == (void *)d ? 0 : -1;
}

/* One run: ops of `size` bytes walking the span (or repeating, for "hot").
 * Returns -1 if any op failed; *moved = bytes moved. */
static int run_once(const Route *r, int m, const CellArea *a, unsigned size, unsigned v, unsigned *moved)
{
	unsigned ops = size >= RUN_BYTES ? 1 : RUN_BYTES / size;
	unsigned k, off = 0;
	for (k = 0; k < ops; ++k) {
		int rc = (r->kind == K_COPY) ? copy_op(r, m, a->dst + off, a->src + off, size)
		                             : set_op(r, m, a->dst + off, v, size);
		if (rc < 0) return -1;
		if (!r->hot) {
			off += size;
			if (off >= a->span) off = 0;
		}
	}
	*moved = ops * size;
	return 0;
}

/* ------------------------------------------------------------------ verification */

static unsigned pattern(unsigned word_index, unsigned seed) { return (word_index * 2654435761u) ^ seed; }

/* Fills the whole possible source area of a route with the pattern. */
static void fill_source(const Route *r, unsigned seed)
{
	unsigned i, n;
	unsigned *p;
	if (r->kind != K_COPY) return;
	if (r->src_mem == MEM_RAM) {
		p = (unsigned *)ram_a;
		n = RAM_BUF_SIZE / 4;
	} else {
		p = (unsigned *)UNCACHED(vtest);
		n = (r->dst_mem == MEM_VRAM ? VTEST_SIZE / 2 : VTEST_SIZE) / 4;
	}
	for (i = 0; i < n; ++i) p[i] = pattern(i, seed);
	sceKernelDcacheWritebackInvalidateAll();
}

/* Poisons the destination. For RAM the poison is written through the cache
 * and only written back, so the last 16 KB stay valid in the D-cache: a
 * method that forgets to invalidate reads them back and turns BAD. */
static void poison(int dst_mem, unsigned char *d, unsigned span)
{
	if (dst_mem == MEM_RAM) {
		memset(d, 0xA5, span);
		cache_writeback(d, span);
	} else {
		memset(UNCACHED(d), 0xA5, span);
	}
}

/*
 * Compares the destination with what it should hold. RAM is read through
 * the cached view (as the program would), VRAM through the uncached view
 * (as the GE or display would). gefil is read back with a GE transfer: on
 * PPSSPP only that makes GE output visible in memory (see gpu_load_coverage).
 */
static unsigned verify(const Route *r, int m, const CellArea *a, unsigned seed, unsigned v, CellResult *c)
{
	const unsigned *p = (const unsigned *)(r->dst_mem == MEM_VRAM ? UNCACHED(a->dst) : (void *)a->dst);
	unsigned i, n = a->span / 4, bad = 0;

	if (m == M_GEFIL) {                       /* ram_b is free on the setV route */
		memset(ram_b, 0x5A, a->span);
		cache_wb_inval(ram_b, a->span);
		if (gpu_copy(ram_b, a->dst, a->span, GU_PSM_8888) < 0) { c->bad_idx = 0xFFFFFFFFu; return n; }
		p = (const unsigned *)ram_b;
	}
	for (i = 0; i < n; ++i) {
		unsigned expect = (r->kind == K_COPY) ? pattern(i, seed) : v;
		if (p[i] != expect) {
			if (!bad) { c->bad_idx = i; c->bad_got = p[i]; c->bad_expect = expect; }
			++bad;
		}
	}
	return bad;
}

/* ------------------------------------------------------------------ cells */

static void run_cell(int ri, int m, int si, unsigned seed)
{
	const Route *r = &routes[ri];
	CellResult *c = &copy_results[ri][m][si];
	unsigned size = test_sizes[si], moved = 0, v;
	CellArea a;
	int k;

	if (!method_applies(r, m) || !cell_area(r, size, &a)) { c->status = ST_NA; return; }

	/* memset value: different per cell, so a stale earlier result cannot pass */
	v = 0x41u + (unsigned)((m * 13 + si * 5) % 0xB0);
	v |= v << 8;
	v |= v << 16;

	report_status(ri / 2, "running %s %s %s", r->id, method_name[m], size_name[si]);

	poison(r->dst_mem, a.dst, a.span);
	if (run_once(r, m, &a, size, v, &moved) < 0) { c->status = ST_ERR; return; }
	c->bad_words = verify(r, m, &a, seed, v, c);

	for (k = 0; k < RUNS && !g_exit; ++k) {
		SceInt64 t0, t1;
		sceKernelDcacheWritebackInvalidateAll();
		if (r->hot) run_once(r, m, &a, size, v, &moved);   /* bring the buffers into L1 */
		t0 = now_us();
		if (run_once(r, m, &a, size, v, &moved) < 0) { c->status = ST_ERR; return; }
		t1 = now_us();
		c->mbs[k] = t1 > t0 ? (float)moved / (float)(t1 - t0) : 0.0f;   /* bytes/us = 10^6 B/s */
	}
	sceKernelDcacheWritebackInvalidateAll();
	c->status = c->bad_words ? ST_BAD : ST_OK;
}

void run_copy_tests(void)
{
	int ri, m, si;
	for (ri = 0; ri < NROUTES && !g_exit; ++ri) {
		unsigned seed = 0x9E3779B9u * (unsigned)(ri + 1);
		fill_source(&routes[ri], seed);
		for (m = 0; m < NMETH && !g_exit; ++m)
			for (si = 0; si < NSIZES && !g_exit; ++si)
				run_cell(ri, m, si, seed);
	}
}

/* Fastest verified method for a route and size, or -1. */
int best_method(int ri, int si)
{
	int m, best = -1;
	float best_mbs = 0.0f;
	for (m = 0; m < NMETH; ++m) {
		const CellResult *c = &copy_results[ri][m][si];
		if (c->status == ST_OK && max_f(c->mbs, RUNS) > best_mbs) {
			best_mbs = max_f(c->mbs, RUNS);
			best = m;
		}
	}
	return best;
}
