/*
 * work_ge.c - the GE (Graphics Engine) workload and its correctness check.
 *
 * One GE frame = the FILL pass, and every GE_CRC_EVERY-th frame also the CRC pass:
 *   FILL: GE_FILL_SPRITES full-screen sprites (480x272), textured (64x64 8888, bilinear, repeat)
 *         and alpha-blended, into an 8888 target in VRAM that is never displayed. About 2 Mpixels
 *         of read-modify-write per frame: a fill-heavy load that keeps the GE busy.
 *   CRC:  a fixed scene into a 256x256 8888 target: one opaque clear sprite, then GE_CRC_TRIS
 *         textured, Gouraud-coloured, alpha-blended triangles whose vertices are generated once
 *         (fixed seed). Same inputs, same GE state -> the same pixels every time. After
 *         sceGuSync (the GE is idle) the CPU reads the target through the UNCACHED VRAM alias and
 *         takes a CRC-32. The first CRC frame of the run is the reference; every later CRC frame
 *         that differs counts as one GE error.
 * All vertex data is built once, written back from the D-cache, and only read by the GE after.
 * Display lists are written through the cached view and sent with sceGuStart(GU_DIRECT), as in
 * GEBENCH / MEMBENCH (correct on hardware).
 *
 * The GE thread (priority above the main thread) drives the GE while ge_start() is in effect:
 * it builds a frame, sleeps in sceGuSync until the GE finishes, checks the CRC when there is one,
 * and starts the next frame. The main thread meanwhile sleeps (P2) or runs the CPU and memory
 * workloads (P3). Only this thread calls libgu once it runs; ge_crc_once() is used before it.
 *
 * VRAM: the text screen (displayed) is drawn by the CPU only; the GE never draws there.
 */
#include <pspkernel.h>
#include <pspgu.h>
#include <pspge.h>
#include <pspdisplay.h>
#include <string.h>
#include "powerbench.h"

#define VTYPE_TEX (GU_TEXTURE_16BIT | GU_COLOR_8888 | GU_VERTEX_16BIT | GU_TRANSFORM_2D)
#define VTYPE_COL (GU_COLOR_8888 | GU_VERTEX_16BIT | GU_TRANSFORM_2D)

typedef struct { uint16_t u, v; uint32_t color; int16_t x, y, z, pad; } TexVertex;   /* 16 bytes */
typedef struct { uint32_t color; int16_t x, y, z, pad; } ColVertex;                   /* 12 bytes */

static unsigned int __attribute__((aligned(64))) g_list[32768];
static TexVertex g_fill_v[2 * GE_FILL_SPRITES] __attribute__((aligned(64)));
static TexVertex g_crc_v[3 * GE_CRC_TRIS] __attribute__((aligned(64)));
static ColVertex g_clear_v[2] __attribute__((aligned(64)));
static uint32_t g_crc_table[256];

volatile uint32_t g_ge_frames, g_ge_yields;
static volatile int g_ge_run, g_idle = 1, g_quit, g_phase;
static SceUID g_sem = -1, g_thread = -1;

/* ------------------------------------------------------------------ data */
static uint32_t lcg(uint32_t *s) { *s = *s * 1664525u + 1013904223u; return *s >> 8; }

static void build_data(void)
{
	/* texture: 64x64 8888, a smooth pattern with alpha between 0x60 and 0xDF, written uncached */
	volatile uint32_t *tex = (volatile uint32_t *)(VRAM_UNCACHED + TEX_OFS);
	for (int y = 0; y < 64; y++)
		for (int x = 0; x < 64; x++) {
			uint32_t r = (x * 4) & 0xFF, g = (y * 4) & 0xFF, b = ((x ^ y) * 4) & 0xFF, a = 0x60 + ((x + y) & 0x7F);
			tex[y * 64 + x] = (a << 24) | (b << 16) | (g << 8) | r;
		}
	/* fill sprites: full screen, the texture offset and the tint differ per sprite */
	for (int k = 0; k < GE_FILL_SPRITES; k++) {
		TexVertex *v = &g_fill_v[2 * k];
		uint32_t tint = 0x80000000u | ((0x40u + 8u * k) << 16) | ((0xF0u - 8u * k) << 8) | 0xA0u;
		v[0].u = (uint16_t)(k * 5); v[0].v = (uint16_t)(k * 3);
		v[0].color = tint; v[0].x = 0; v[0].y = 0; v[0].z = 0; v[0].pad = 0;
		v[1].u = (uint16_t)(k * 5 + SCR_W); v[1].v = (uint16_t)(k * 3 + SCR_H);
		v[1].color = tint; v[1].x = SCR_W; v[1].y = SCR_H; v[1].z = 0; v[1].pad = 0;
	}
	/* CRC scene: random triangles inside the 256x256 target (no vertex outside it) */
	uint32_t s = 0x13579BDFu;
	for (int t = 0; t < GE_CRC_TRIS; t++) {
		int cx = lcg(&s) & 255, cy = lcg(&s) & 255, size = 8 + (lcg(&s) % 88);
		for (int i = 0; i < 3; i++) {
			TexVertex *v = &g_crc_v[3 * t + i];
			int x = cx + (int)(lcg(&s) % (2 * size + 1)) - size, y = cy + (int)(lcg(&s) % (2 * size + 1)) - size;
			v->x = (int16_t)(x < 0 ? 0 : x > 255 ? 255 : x);
			v->y = (int16_t)(y < 0 ? 0 : y > 255 ? 255 : y);
			v->z = 0;
			v->pad = 0;
			v->u = (uint16_t)(lcg(&s) & 127);
			v->v = (uint16_t)(lcg(&s) & 127);
			v->color = ((0x40u + (lcg(&s) & 0x7Fu)) << 24) | (lcg(&s) & 0xFFFFFFu);
		}
	}
	g_clear_v[0].color = g_clear_v[1].color = 0xFF302010u;
	g_clear_v[0].x = 0; g_clear_v[0].y = 0; g_clear_v[0].z = 0; g_clear_v[0].pad = 0;
	g_clear_v[1].x = CRC_W; g_clear_v[1].y = CRC_H; g_clear_v[1].z = 0; g_clear_v[1].pad = 0;
	sceKernelDcacheWritebackRange(g_fill_v, sizeof g_fill_v);
	sceKernelDcacheWritebackRange(g_crc_v, sizeof g_crc_v);
	sceKernelDcacheWritebackRange(g_clear_v, sizeof g_clear_v);
	for (uint32_t i = 0; i < 256; i++) {
		uint32_t c = i;
		for (int k = 0; k < 8; k++) c = (c & 1) ? 0xEDB88320u ^ (c >> 1) : c >> 1;
		g_crc_table[i] = c;
	}
}

/* ------------------------------------------------------------------ frames */
static void set_region(int w, int h)
{
	sceGuSendCommandi(0x15, 0);                          /* REGION1: top-left */
	sceGuSendCommandi(0x16, ((h - 1) << 10) | (w - 1));  /* REGION2: bottom-right */
}

static void build_frame(int with_crc)
{
	sceGuStart(GU_DIRECT, g_list);
	sceGuDrawBufferList(GU_PSM_8888, (void *)FILL_FB_OFS, BUF_W);
	set_region(SCR_W, SCR_H);
	sceGuScissor(0, 0, SCR_W, SCR_H);
	sceGuEnable(GU_TEXTURE_2D);
	sceGuEnable(GU_BLEND);
	sceGuDrawArray(GU_SPRITES, VTYPE_TEX, 2 * GE_FILL_SPRITES, 0, g_fill_v);
	if (with_crc) {
		sceGuDrawBufferList(GU_PSM_8888, (void *)CRC_FB_OFS, CRC_W);
		set_region(CRC_W, CRC_H);
		sceGuScissor(0, 0, CRC_W, CRC_H);
		sceGuDisable(GU_TEXTURE_2D);
		sceGuDisable(GU_BLEND);
		sceGuDrawArray(GU_SPRITES, VTYPE_COL, 2, 0, g_clear_v);
		sceGuEnable(GU_TEXTURE_2D);
		sceGuEnable(GU_BLEND);
		sceGuDrawArray(GU_TRIANGLES, VTYPE_TEX, 3 * GE_CRC_TRIS, 0, g_crc_v);
	}
	sceGuFinish();
}

/* CRC-32 of the 256x256 CRC target, read through the uncached VRAM alias. Call with the GE idle. */
static uint32_t crc_target(void)
{
	const volatile uint32_t *p = (const volatile uint32_t *)(VRAM_UNCACHED + CRC_FB_OFS);
	uint32_t c = 0xFFFFFFFFu;
	for (int i = 0; i < CRC_W * CRC_H; i++) {
		uint32_t w = p[i];
		c = g_crc_table[(c ^ w) & 0xFF] ^ (c >> 8);
		c = g_crc_table[(c ^ (w >> 8)) & 0xFF] ^ (c >> 8);
		c = g_crc_table[(c ^ (w >> 16)) & 0xFF] ^ (c >> 8);
		c = g_crc_table[(c ^ (w >> 24)) & 0xFF] ^ (c >> 8);
	}
	return ~c;
}

uint32_t ge_crc_once(void)
{
	build_frame(1);
	sceGuSync(0, 0);
	return crc_target();
}

/* ------------------------------------------------------------------ the GE thread */
static int ge_thread(SceSize args, void *argp)
{
	(void)args; (void)argp;
	for (;;) {
		sceKernelWaitSema(g_sem, 1, NULL);
		if (g_quit) break;
		uint32_t n = 0;
		while (g_ge_run && !g_exit) {
			int crc = (n % GE_CRC_EVERY) == 0;
			uint32_t t0 = now_us();
			build_frame(crc);
			sceGuSync(0, 0);                              /* sleeps until the GE is done */
			if (crc) check_result(CK_GE, g_phase, crc_target());
			n++;
			g_ge_frames++;
			/* A real frame keeps the GE busy for several ms, during which this thread sleeps and
			 * the main thread runs. A frame done in under 2 ms means an emulator that executes the
			 * list at once: without this pause this thread (higher priority) would starve the main
			 * thread. On the console it does not trigger (the log reports the count). */
			if (now_us() - t0 < 2000u) { g_ge_yields++; sceKernelDelayThread(1000); }
		}
		g_idle = 1;
	}
	g_idle = 1;
	return 0;
}

void ge_start(int phase)
{
	if (g_thread < 0) return;
	g_phase = phase;
	g_idle = 0;
	g_ge_run = 1;
	sceKernelSignalSema(g_sem, 1);
}

void ge_stop(void)
{
	g_ge_run = 0;
	while (!g_idle) sceKernelDelayThread(1000);
}

void ge_quit(void)
{
	ge_stop();
	if (g_thread >= 0) {
		g_quit = 1;
		sceKernelSignalSema(g_sem, 1);
		sceKernelWaitThreadEnd(g_thread, NULL);
		g_thread = -1;
	}
}

int ge_init(void)
{
	build_data();
	sceGuInit();
	sceGuStart(GU_DIRECT, g_list);
	sceGuDrawBuffer(GU_PSM_8888, (void *)FILL_FB_OFS, BUF_W);
	sceGuDepthBuffer((void *)DEPTH_OFS, BUF_W);
	sceGuOffset(2048 - SCR_W / 2, 2048 - SCR_H / 2);
	sceGuViewport(2048, 2048, SCR_W, SCR_H);
	sceGuDepthRange(65535, 0);
	set_region(SCR_W, SCR_H);
	sceGuScissor(0, 0, SCR_W, SCR_H);
	sceGuEnable(GU_SCISSOR_TEST);
	sceGuDisable(GU_DEPTH_TEST);
	sceGuDepthMask(GU_TRUE);                               /* no depth writes */
	sceGuDisable(GU_CULL_FACE);
	sceGuDisable(GU_DITHER);
	sceGuDisable(GU_FOG);
	sceGuDisable(GU_LIGHTING);
	sceGuDisable(GU_ALPHA_TEST);
	sceGuDisable(GU_STENCIL_TEST);
	sceGuDisable(GU_COLOR_LOGIC_OP);
	sceGuPixelMask(0);
	sceGuShadeModel(GU_SMOOTH);
	sceGuBlendFunc(GU_ADD, GU_SRC_ALPHA, GU_ONE_MINUS_SRC_ALPHA, 0, 0);
	sceGuTexMode(GU_PSM_8888, 0, 0, 0);
	sceGuTexImage(0, 64, 64, 64, (void *)(VRAM_GE + TEX_OFS));
	sceGuTexFunc(GU_TFX_MODULATE, GU_TCC_RGBA);
	sceGuTexFilter(GU_LINEAR, GU_LINEAR);
	sceGuTexWrap(GU_REPEAT, GU_REPEAT);
	sceGuTexFlush();
	sceGuFinish();
	sceGuSync(0, 0);
	/* the display keeps showing the CPU's text screen */
	sceDisplaySetFrameBuf((void *)(VRAM_UNCACHED + TEXT_FB_OFS), BUF_W, PSP_DISPLAY_PIXEL_FORMAT_8888,
	                      PSP_DISPLAY_SETBUF_NEXTFRAME);
	g_sem = sceKernelCreateSema("pb_ge", 0, 0, 1, NULL);
	if (g_sem < 0) return 0;
	g_thread = sceKernelCreateThread("pb_ge", ge_thread, 0x18, 0x4000, 0, NULL);
	if (g_thread < 0) return 0;
	if (sceKernelStartThread(g_thread, 0, NULL) < 0) { g_thread = -1; return 0; }
	return 1;
}
