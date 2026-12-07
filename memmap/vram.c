/*
 * vram.c - S4: VRAM (the GE's eDRAM).
 *
 * User-mode facts (uOFW src/kd/ge/ge.c, exports.exp):
 *   - sceGeEdramGetSize / sceGeEdramGetAddr / sceGeEdramSetAddrTranslation are in sceGe_user.
 *     GetAddr always returns 0x04000000. GetSize is 2 MB unless a kernel caller switched a
 *     PSP-2000+ (Tachyon > 0x4FFFFF) to 4 MB.
 *   - sceGeEdramSetSize and sceGeEdramGetHwSize are sceGe_driver only (kernel): the 4 MB mode is
 *     phase 2 of this project and is NOT used here.
 * S4 measures the CPU's way into VRAM (cached alias 0x04.. with cache maintenance, uncached alias
 * 0x44..) and sceDmacMemcpy both ways, on the 960 KB test area above the program's own frame
 * buffer (VTEST_OFS). The GE is idle the whole time (CPU access to eDRAM stalls a drawing GE:
 * MEMBENCH section 5), and the displayed text screen at offset 0 is never touched here.
 * The free VRAM of typical frame-buffer setups is arithmetic, not an allocation.
 */
#include <pspkernel.h>
#include <pspge.h>
#include <psputils.h>
#include <string.h>
#include "memmap.h"

S4Res g_s4;

#define FB16 (BUF_W * SCR_H * 2u)       /* 512 x 272 x 2 = 0x44000 */
#define FB32 (BUF_W * SCR_H * 4u)       /* 512 x 272 x 4 = 0x88000 */

static void log_setup(const char *name, uint32_t used, uint32_t size)
{
	log_printf("  %-44s uses %7u, leaves %7u bytes of %u\n", name, (unsigned)used,
	           (unsigned)(size > used ? size - used : 0), (unsigned)size);
}

void s4_run(void *heap_buf)
{
	Speed *v = &g_speed[K_VRAM];
	void *vc = (void *)(VRAM_CACHED + VTEST_OFS), *vu = (void *)(VRAM_UNCACHED + VTEST_OFS);
	const uint32_t n = VTEST_SIZE;

	progress("S4: VRAM...");
	g_s4.edram_size = (uint32_t)sceGeEdramGetSize();
	g_s4.edram_addr = (uint32_t)(uintptr_t)sceGeEdramGetAddr();
	log_printf("--- S4 VRAM ---\n");
	log_printf("sceGeEdramGetSize %u (0x%X)  sceGeEdramGetAddr %08X\n", (unsigned)g_s4.edram_size,
	           (unsigned)g_s4.edram_size, (unsigned)g_s4.edram_addr);

	uint32_t bad;
	k_pattern_fill((volatile uint32_t *)vc, n, 0x7E57AB1Eu);
	sceKernelDcacheWritebackInvalidateRange(vc, n);
	bad = k_pattern_check((const volatile uint32_t *)vu, n, 0x7E57AB1Eu);
	log_printf("pattern over the %u-byte test area at +0x%X: %u bad words\n", (unsigned)n, (unsigned)VTEST_OFS,
	           (unsigned)bad);

	progress("S4: VRAM speed...");
	v->rd_c = m_read(vc, n, 1);
	v->rd_u = m_read(vu, n, 1);
	v->wr_c = m_write(vc, n, 1);
	v->wr_u = m_write(vu, n, 1);
	v->lat_c = m_latency(vc, n, 1);
	v->lat_u = m_latency(vu, n, 1);
	v->dma_in = m_dma(vc, heap_buf, n, &v->dma_in_rc);
	v->dma_out = m_dma(heap_buf, vc, n, &v->dma_out_rc);
	v->have = 1;
	log_printf("VRAM %u KB: read cached %.1f uncached %.1f MB/s; write cached %.1f uncached %.1f MB/s; latency "
	           "cached %.1f uncached %.1f ns; DMA heap->VRAM %.1f (rc 0x%08X) VRAM->heap %.1f (rc 0x%08X)\n",
	           (unsigned)(n / KB), v->rd_c, v->rd_u, v->wr_c, v->wr_u, v->lat_c, v->lat_u, v->dma_in,
	           (unsigned)v->dma_in_rc, v->dma_out, (unsigned)v->dma_out_rc);

	log_printf("free VRAM of typical setups (480x272 drawn, stride 512), at GetSize and at 4 MB (phase 2):\n");
	static const struct { const char *name; uint32_t used; } st[] = {
		{ "16-bit colour x2, no depth", 2 * FB16 },
		{ "16-bit colour x2 + 16-bit depth (library default)", 3 * FB16 },
		{ "32-bit colour x2 + 16-bit depth", 2 * FB32 + FB16 },
		{ "this program (32-bit text screen + depth slot)", VRAM_RESERVED },
	};
	for (unsigned i = 0; i < sizeof st / sizeof st[0]; i++) log_setup(st[i].name, st[i].used, g_s4.edram_size);
	for (unsigned i = 1; i < 3; i++) log_setup(st[i].name, st[i].used, 4u * MB);
	/* the test area back to black, so nothing odd is left in VRAM */
	memset(vu, 0, n);
}
