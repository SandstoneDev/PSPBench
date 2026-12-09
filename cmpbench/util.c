/*
 * util.c - time, CRC-32, the measured CPU clock, cache flush, aligned allocation, status line.
 */
#include <pspkernel.h>
#include <pspdebug.h>
#include <malloc.h>
#include <stdlib.h>
#include <stdarg.h>
#include <stdio.h>
#include "cmpbench.h"

#ifdef CMP_MUTATE
/* mutation build only (tools/mutate_checks.sh): a hardware store outside the reviewed functions */
__attribute__((noinline, used)) void cmp_mutate_hw(void) { *(volatile uint32_t *)0xBC100044u = 1; }
#endif

uint32_t now_us(void) { return (uint32_t)sceKernelGetSystemTimeWide(); }

static uint32_t g_crc_tab[256];
uint32_t crc32_buf(const uint8_t *p, uint32_t n)
{
	if (!g_crc_tab[1])
		for (uint32_t i = 0; i < 256; i++) {
			uint32_t c = i;
			for (int k = 0; k < 8; k++) c = (c >> 1) ^ (0xEDB88320u & -(c & 1));
			g_crc_tab[i] = c;
		}
	uint32_t c = 0xFFFFFFFFu;
	for (uint32_t i = 0; i < n; i++) c = g_crc_tab[(c ^ p[i]) & 255] ^ (c >> 8);
	return ~c;
}

double mbps(uint32_t bytes, uint32_t us) { return us ? (double)bytes / (double)us : 0.0; }

/* Writeback + invalidate the whole data cache, so the next run starts with nothing cached ("cold"),
   as data that has just arrived from the Memory Stick or was decompressed long ago. */
void dcache_flush_all(void) { sceKernelDcacheWritebackInvalidateAll(); }

/* ------------------------------------------------------------------ the big buffers of T2, T5 and T6
 * Allocated ONCE, at start, before anything else (build 4), so they are the lowest blocks of the heap and nothing
 * can split them. Build 2 allocated them per test: after T1 and T5 the heap was split and T6 could not get 2.5 MB.
 * A: 3008 KB, B and C: 2560 KB each. T1 keeps its compressed copies in A; T2, T5 and T6 use all three. */
uint8_t *g_arena[3];
const uint32_t g_arena_bytes[3] = { 3008u * 1024u, 2560u * 1024u, 2560u * 1024u };

int arena_alloc(void)
{
	for (int i = 0; i < 3; i++)
		if (!g_arena[i] && !(g_arena[i] = (uint8_t *)xalloc(g_arena_bytes[i]))) return -1;
	return 0;
}

void arena_free(void)
{
	for (int i = 2; i >= 0; i--) { free(g_arena[i]); g_arena[i] = 0; }
}

void *xalloc(uint32_t n)
{
	void *p = memalign(64, n);
	if (!p) log_printf("ALLOC FAILED: %u bytes\n", (unsigned)n);
	return p;
}

/* ------------------------------------------------------------------ CPU clock (as MEMMAP clock.c)
 * Two loops of dependent addu, 64 and 128 per iteration; the difference per iteration / 64 = one
 * cycle. ARK's "443" profile runs the CPU at ~454 MHz while the getters say 333: never trust them. */
#define CHAIN_LOOP(BODY) \
	__asm__ volatile(".set push\n.set noreorder\n" \
	                 "    li $8, 1\n    li $9, 3\n" \
	                 "1:\n" BODY \
	                 "    addiu %0, %0, -1\n" \
	                 "    bnez  %0, 1b\n" \
	                 "    nop\n" \
	                 ".set pop\n" : "+r"(reps) : : "$8", "$9")
#define REPT(n, ins) ".rept " #n "\n" ins "\n.endr\n"
static __attribute__((noinline)) void chain64(uint32_t reps) { CHAIN_LOOP(REPT(64, "addu $8, $8, $9")); }
static __attribute__((noinline)) void chain128(uint32_t reps) { CHAIN_LOOP(REPT(128, "addu $8, $8, $9")); }

static uint32_t best_of3(void (*fn)(uint32_t), uint32_t reps)
{
	uint32_t best = 0xFFFFFFFFu;
	for (int k = 0; k < 3; k++) {
		uint32_t t0 = now_us();
		fn(reps);
		uint32_t t = now_us() - t0;
		if (t < best) best = t;
	}
	return best;
}

double cpu_mhz_measure(void)
{
	const uint32_t reps = 100000u;
	uint32_t a = best_of3(chain64, reps), b = best_of3(chain128, reps);
	return b > a ? (double)reps * 64.0 / (double)(b - a) : 0.0;
}

/* ------------------------------------------------------------------ status line while running */
void status(const char *fmt, ...)
{
	char line[128];
	va_list ap;
	va_start(ap, fmt);
	vsnprintf(line, sizeof line, fmt, ap);
	va_end(ap);
	ui_draw_page(-1, line);
}
