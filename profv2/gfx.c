/*
 * gfx.c - the frame's GE work, the waits and the IO read. Not instrumented.
 *
 * The GE draws into FB0 (5650, off screen); the display keeps showing the 8888 text screen at FB1.
 * A sprite is a flat full-screen rectangle (GU_SPRITES, no texture, no depth): the GE fills it at about
 * 548 Mpix/s at 333 MHz (GEBENCH), 0.24 ms per sprite.
 */
#include <pspkernel.h>
#include <pspdisplay.h>
#include <pspgu.h>
#include <pspiofilemgr.h>
#include <stdio.h>
#include <string.h>
#include "profv2.h"

static unsigned int __attribute__((aligned(64))) g_list[64 * 1024];
static uint8_t g_io_buf[128 * 1024] __attribute__((aligned(64)));

typedef struct { uint16_t color; int16_t x, y, z; } V;

void __attribute__((noinline)) spin_cycles(uint32_t n)
{
	uint32_t reps = n / 11u + 1u;
	__asm__ volatile(".set push\n.set noreorder\n"
	                 "    li $8, 1\n    li $9, 3\n"
	                 "1:\n"
	                 ".rept 8\n    addu $8, $8, $9\n.endr\n"
	                 "    addiu %0, %0, -1\n"
	                 "    bnez  %0, 1b\n"
	                 "    nop\n"
	                 ".set pop\n" : "+r"(reps) : : "$8", "$9");
}

uint32_t now_us(void) { return sceKernelGetSystemTimeLow(); }

/* spin_cycles(n) runs n / 11 + 1 iterations; build 1 learned that one iteration takes ~13 cycles, not 11.
 * So the loads are sized by time: cycles-argument per microsecond, from the fastest of 5 timed 20 ms spins. */
static double g_arg_per_us = 330.0;

double spin_calibrate(void)
{
	const uint32_t arg = 6600000u;     /* ~20 ms */
	uint32_t best = 0xFFFFFFFFu;
	for (int k = 0; k < 5; k++) {
		uint32_t t0 = now_us();
		spin_cycles(arg);
		uint32_t t = now_us() - t0;
		if (t < best) best = t;
	}
	if (best) g_arg_per_us = (double)arg / best;
	return g_arg_per_us;
}

void __attribute__((noinline)) spin_us(uint32_t us) { spin_cycles((uint32_t)(us * g_arg_per_us)); }

void gfx_init(void)
{
	sceGuInit();
	sceGuStart(GU_DIRECT, g_list);
	sceGuDrawBuffer(GU_PSM_5650, (void *)FB0_OFS, BUF_W);
	sceGuDispBuffer(SCR_W, SCR_H, (void *)FB1_OFS, BUF_W);
	sceGuOffset(2048 - SCR_W / 2, 2048 - SCR_H / 2);
	sceGuViewport(2048, 2048, SCR_W, SCR_H);
	sceGuScissor(0, 0, SCR_W, SCR_H);
	sceGuEnable(GU_SCISSOR_TEST);
	sceGuDisable(GU_DEPTH_TEST);
	sceGuDisable(GU_TEXTURE_2D);
	sceGuShadeModel(GU_FLAT);
	sceGuFinish();
	sceGuSync(0, 0);
	sceDisplayWaitVblankStart();
	sceGuDisplay(GU_TRUE);
}

void gfx_build(uint32_t sprites) { gfx_build_ex(sprites, 0); }

/* build 8: scissor1 = 1 cuts the drawing area to one pixel (GEDIAG's fill test): the GE still reads every vertex
   and command, but fills almost no pixel */
void gfx_build_ex(uint32_t sprites, int scissor1)
{
	sceGuStart(GU_DIRECT, g_list);
	sceGuDrawBufferList(GU_PSM_5650, (void *)FB0_OFS, BUF_W);
	if (scissor1) sceGuScissor(0, 0, 1, 1);
	for (uint32_t i = 0; i < sprites; i++) {
		V *v = (V *)sceGuGetMemory(2 * sizeof(V));
		uint16_t c = (uint16_t)(0x1000u * (i & 15) + i);
		v[0].color = c; v[0].x = 0; v[0].y = 0; v[0].z = 0;
		v[1].color = c; v[1].x = SCR_W; v[1].y = SCR_H; v[1].z = 0;
		sceGuDrawArray(GU_SPRITES, GU_COLOR_5650 | GU_VERTEX_16BIT | GU_TRANSFORM_2D, 2, 0, v);
	}
	if (scissor1) sceGuScissor(0, 0, SCR_W, SCR_H);
	sceGuFinish();
}

void gfx_ge_wait(void) { sceGuSync(0, 0); }

/* the text screen stays displayed: re-assert it rather than swapping the GE buffer in */
void gfx_vblank_wait(void) { sceDisplayWaitVblankStart(); }

void gfx_swap(void)
{
	sceDisplaySetFrameBuf((void *)(VRAM_UNCACHED + FB1_OFS), BUF_W, PSP_DISPLAY_PIXEL_FORMAT_8888,
	                      PSP_DISPLAY_SETBUF_NEXTFRAME);
}

int gfx_io_read(void)
{
	char path[300];
	snprintf(path, sizeof path, "%sEBOOT.PBP", g_dir);
	SceUID fd = sceIoOpen(path, PSP_O_RDONLY, 0);
	if (fd < 0) return fd;
	int n = sceIoRead(fd, g_io_buf, sizeof g_io_buf);
	sceIoClose(fd);
	return n;
}
