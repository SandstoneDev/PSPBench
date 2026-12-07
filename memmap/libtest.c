/*
 * libtest.c - S5: the pspmem library (lib/pspmem.c).
 *
 * S5 sets the library up the way a port would (scratchpad only if S3 reached its end, VRAM above
 * this program's own 0x110000 bytes), allocates from every kind, writes a pattern, reads it back
 * through the uncached alias, frees, and checks that every arena is whole again. The library then
 * stays initialised through the results pages: it holds the volatile block, and the hardware tests
 * there (systest.c: sleep, system dialogs) run against it. Same section and log lines as build 1.
 */
#include <pspkernel.h>
#include <psputils.h>
#include <malloc.h>
#include <stdio.h>
#include <string.h>
#include "memmap.h"
#include "lib/pspmem.h"

S5Res g_s5;
static const char *const kind_name[4] = { "HEAP", "VOLATILE", "SCRATCH", "VRAM" };

/* write a pattern through the cached pointer, write it back, read it through the uncached alias */
static uint32_t verify_block(void *p, uint32_t bytes, uint32_t seed)
{
	bytes &= ~63u;
	k_pattern_fill((volatile uint32_t *)p, bytes, seed);
	sceKernelDcacheWritebackInvalidateRange(p, bytes);
	return k_pattern_check((const volatile uint32_t *)UNCACHED(p), bytes, seed);
}

static void exercise(int k)
{
	void *a = NULL, *b = NULL;
	uint32_t sa, sb;
	if (k == PSPMEM_HEAP) {
		sa = 1u * MB;
		sb = 256u * KB;
	} else {
		uint32_t l = pspmem_largest((pspmem_kind)k);
		if (l < 4096u) { g_s5.alloc_fail[k] = 1; log_printf("S5 %s: nothing to allocate\n", kind_name[k]); return; }
		sa = (l / 2u) & ~4095u;                   /* half, 4 KB aligned below */
		sb = 0;
	}
	uint32_t free0 = pspmem_free_bytes((pspmem_kind)k);
	a = pspmem_alloc((pspmem_kind)k, sa, k == PSPMEM_HEAP ? 64 : 4096);
	if (k != PSPMEM_HEAP) sb = pspmem_largest((pspmem_kind)k);   /* the rest, in one block */
	if (sb) b = pspmem_alloc((pspmem_kind)k, sb, 64);
	if (!a || (sb && !b)) g_s5.alloc_fail[k] = 1;
	int in = 1;
	if (k == PSPMEM_VOLATILE) in = pspmem_volatile_enter() == 0;
	if (in) {
		if (a) g_s5.bad[k] += verify_block(a, sa, 0xA110C000u + (uint32_t)k);
		if (b) g_s5.bad[k] += verify_block(b, sb, 0xB110C000u + (uint32_t)k);
		if (k == PSPMEM_VOLATILE) pspmem_volatile_leave();
	} else {
		g_s5.alloc_fail[k] = 1;
	}
	g_s5.got[k] = (a ? sa : 0) + (b ? sb : 0);
	int aligned = !a || ((uintptr_t)a & (k == PSPMEM_HEAP ? 63u : 4095u)) == 0;
	pspmem_free(b);
	pspmem_free(a);
	uint32_t free1 = pspmem_free_bytes((pspmem_kind)k);
	log_printf("S5 %-8s a=%08X (%u B) b=%08X (%u B) bad words %u, aligned %s, free %u -> %u%s\n", kind_name[k],
	           (unsigned)(uintptr_t)a, (unsigned)sa, (unsigned)(uintptr_t)b, (unsigned)sb, (unsigned)g_s5.bad[k],
	           aligned ? "yes" : "NO", (unsigned)free0, (unsigned)free1,
	           (k != PSPMEM_HEAP && free1 != free0) ? "  ARENA NOT WHOLE" : "");
	if (!aligned) g_s5.bad[k]++;
	if (k != PSPMEM_HEAP && free1 != free0) g_s5.bad[k]++;
}

void s5_run(void)
{
	progress("S5: the pspmem library...");
	memset(&g_s5, 0, sizeof g_s5);
	pspmem_config cfg;
	memset(&cfg, 0, sizeof cfg);
	cfg.vram_reserved = VRAM_RESERVED;
	if (g_s3.reached) cfg.flags |= PSPMEM_USE_SCRATCH;
	g_s5.init_rc = pspmem_init(&cfg);
	log_printf("--- S5 library pspmem ---\n");
	log_printf("pspmem_init rc %d (flags 0x%X: scratchpad %s), volatile %s\n", g_s5.init_rc, (unsigned)cfg.flags,
	           (cfg.flags & PSPMEM_USE_SCRATCH) ? "on" : "off", pspmem_volatile_held() ? "held" : "NOT held");
	for (int k = 0; k < 4; k++) exercise(k);
	/* a small odd-sized, strongly aligned allocation in every arena kind */
	for (int k = 1; k < 4; k++) {
		void *p = pspmem_alloc((pspmem_kind)k, 1000, 4096);
		log_printf("S5 %-8s alloc(1000, align 4096) = %08X%s\n", kind_name[k], (unsigned)(uintptr_t)p,
		           p && ((uintptr_t)p & 4095u) ? "  NOT ALIGNED" : "");
		if (p && ((uintptr_t)p & 4095u)) g_s5.bad[k]++;
		pspmem_free(p);
	}
	pspmem_report(g_s5.report, sizeof g_s5.report);
	log_printf("%s", g_s5.report);
}
