/*
 * scratch.c - S3: the 16 KB scratchpad at 0x00010000.
 *
 * What is known:
 *   - Address and size: uOFW include/common/memory.h (SCE_SCRATCHPAD_ADDR 0x00010000, 16 KiB, with
 *     the KU0 cached view 0x00010000 and the KU1 uncached view 0x40010000; KU0/KU1 are the
 *     segments user mode may use).
 *   - The memory-protection registers cover DDR only (0x08000000 up, 256 KB granules), not the
 *     scratchpad (PSPTEK, MEMPROT0..11).
 *   - Firmware use: init clears it when a game starts (uOFW init/init.c ClearFreeBlock); the power
 *     service copies it out before a suspend and back after the resume (power/powerSwitch.c), so
 *     its contents survive sleep. No other firmware user was found in uOFW.
 * Whether a USER-mode load or store to it faults on a real PSP is exactly what this section
 * finds out. It runs LAST of the raw tests, and the log is written to the card before every
 * step, so if a step faults the card still has S1, S2, S4 and the name of the step.
 * The original 16 KB are saved first and written back at the end.
 */
#include <pspkernel.h>
#include <psputils.h>
#include <string.h>
#include "memmap.h"

S3Res g_s3;
static uint32_t g_save[SCRATCH_SIZE / 4];

#define SCR_C ((volatile uint32_t *)SCRATCH_ADDR)
#define SCR_U ((volatile uint32_t *)(SCRATCH_ADDR | UNCACHED_BIT))

static void step(const char *what)
{
	log_printf("S3 step: %s\n", what);
	log_flush();                     /* on the card BEFORE the step runs */
	progress("S3: %s", what);
}

void s3_run(void *heap_buf)
{
	Speed *s = &g_speed[K_SCR];
	memset(&g_s3, 0, sizeof g_s3);
	log_printf("--- S3 scratchpad 0x%08X, %u bytes ---\n", (unsigned)SCRATCH_ADDR, (unsigned)SCRATCH_SIZE);

	step("read one word through the cached view 0x00010000");
	g_s3.first_word = SCR_C[0];
	log_printf("read ok: word 0 = 0x%08X\n", (unsigned)g_s3.first_word);

	step("read one word through the uncached view 0x40010000");
	uint32_t u0 = SCR_U[0];
	log_printf("read ok: word 0 = 0x%08X\n", (unsigned)u0);

	step("save the 16 KB (uncached reads)");
	for (uint32_t i = 0; i < SCRATCH_SIZE / 4; i++) {
		g_save[i] = SCR_U[i];
		if (g_save[i]) g_s3.nonzero_words++;
	}
	log_printf("saved; %u of %u words are not zero\n", (unsigned)g_s3.nonzero_words, (unsigned)(SCRATCH_SIZE / 4));

	step("write one word through the uncached view and read it back");
	SCR_U[0] = ~g_save[0];
	uint32_t back = SCR_U[0];
	SCR_U[0] = g_save[0];
	log_printf("write ok: wrote 0x%08X, read 0x%08X -> %s\n", (unsigned)~g_save[0], (unsigned)back,
	           back == ~g_save[0] ? "same" : "DIFFERENT");

	step("write through the cached view, read through the uncached view");
	sceKernelDcacheWritebackInvalidateAll();
	SCR_C[1] = 0x13579BDFu;
	uint32_t seen = SCR_U[1];
	g_s3.cached_alias_coherent = seen == 0x13579BDFu;
	sceKernelDcacheWritebackInvalidateAll();
	uint32_t after = SCR_U[1];
	log_printf("uncached view right after the cached store: 0x%08X (%s); after a writeback: 0x%08X\n", (unsigned)seen,
	           g_s3.cached_alias_coherent ? "visible at once: no write-back caching" : "not yet: the D-cache held it",
	           (unsigned)after);

	step("pattern test, cached and uncached views");
	k_pattern_fill(SCR_C, SCRATCH_SIZE, 0x5C7A7C11u);
	sceKernelDcacheWritebackInvalidateAll();
	g_s3.bad_words = k_pattern_check(SCR_U, SCRATCH_SIZE, 0x5C7A7C11u);
	g_s3.bad_words += k_pattern_check(SCR_C, SCRATCH_SIZE, 0x5C7A7C11u);
	k_pattern_fill(SCR_U, SCRATCH_SIZE, 0x0BADF00Du);
	sceKernelDcacheWritebackInvalidateAll();
	g_s3.bad_words += k_pattern_check(SCR_C, SCRATCH_SIZE, 0x0BADF00Du);
	log_printf("pattern: %u bad words (3 passes)\n", (unsigned)g_s3.bad_words);

	step("speed: read / write / latency, cached and uncached views");
	s->rd_c = m_read((void *)SCRATCH_ADDR, SCRATCH_SIZE, 64);
	s->rd_u = m_read(UNCACHED(SCRATCH_ADDR), SCRATCH_SIZE, 64);
	s->wr_c = m_write((void *)SCRATCH_ADDR, SCRATCH_SIZE, 64);
	s->wr_u = m_write(UNCACHED(SCRATCH_ADDR), SCRATCH_SIZE, 64);
	s->lat_c = m_latency((void *)SCRATCH_ADDR, SCRATCH_SIZE, 1);
	s->lat_u = m_latency(UNCACHED(SCRATCH_ADDR), SCRATCH_SIZE, 1);
	log_printf("scratch (x64 passes of 16 KB): read cached %.1f uncached %.1f MB/s; write cached %.1f uncached %.1f "
	           "MB/s; latency cold-cached %.1f uncached %.1f ns\n", s->rd_c, s->rd_u, s->wr_c, s->wr_u, s->lat_c, s->lat_u);

	step("DMA: sceDmacMemcpy heap -> scratchpad and back, 16 KB");
	s->dma_in = m_dma((void *)SCRATCH_ADDR, heap_buf, SCRATCH_SIZE, &s->dma_in_rc);
	s->dma_out = m_dma(heap_buf, (void *)SCRATCH_ADDR, SCRATCH_SIZE, &s->dma_out_rc);
	s->have = 1;
	log_printf("DMA heap->scratch %.1f MB/s (rc 0x%08X), scratch->heap %.1f MB/s (rc 0x%08X)\n", s->dma_in,
	           (unsigned)s->dma_in_rc, s->dma_out, (unsigned)s->dma_out_rc);

	step("restore the original 16 KB");
	sceKernelDcacheWritebackInvalidateAll();   /* no dirty scratchpad line may land on top of the restore */
	for (uint32_t i = 0; i < SCRATCH_SIZE / 4; i++) SCR_U[i] = g_save[i];
	sceKernelDcacheWritebackInvalidateAll();
	g_s3.restored = 1;
	g_s3.reached = 1;
	log_printf("S3 done: the scratchpad is usable from user mode\n");
}
