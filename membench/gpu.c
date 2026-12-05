/*
 * gpu.c - everything that talks to the GE (Graphics Engine).
 *
 *  - gpu_copy:  GE block transfer (sceGuCopyImage) as a memcpy method.
 *  - gpu_fill:  a flat sprite as a memset method for VRAM.
 *  - the GE "loads" for the contention test: strip carpets as in GEBENCH,
 *    baked once into CALL lists, then called many times from one list.
 *
 * The CPU writes display lists through the cached view, but the GE reads
 * memory. Lists sent with sceGuStart(GU_DIRECT) ran correctly on hardware
 * without an explicit writeback (GEBENCH, MEMBENCH builds 1-2). The CALL lists
 * baked here are only ever referenced, never sent, so we write them back
 * ourselves rather than rely on that.
 */
#include "bench.h"
#include <pspgu.h>
#include <pspgum.h>
#include <pspge.h>
#include <string.h>

static unsigned int __attribute__((aligned(64))) small_list[8192];   /* copies, fills, state   */
static unsigned int __attribute__((aligned(64))) load_list[16384];   /* calls the pass N times */
static unsigned int __attribute__((aligned(64))) pass_list[NLOADS][4096];

GeLoadInfo ge_loads[NLOADS] = {
	{ "geoR", "2px tris, s16 verts in RAM",   2,  0, 0, 0, 0, 0, 1, 0, 0.0f },
	{ "geoV", "2px tris, s16 verts in VRAM",  2,  1, 0, 0, 0, 0, 1, 0, 0.0f },
	{ "fill", "128px tris (fill), verts RAM", 16, 0, 0, 0, 0, 0, 1, 0, 0.0f },
};

/* Counts FINISH signals. Runs in interrupt context: it only increments. */
volatile unsigned ge_finish_count = 0;
static void on_ge_finish(int arg) { (void)arg; ++ge_finish_count; }

void gpu_init(void)
{
	sceGuInit();
	sceGuSetCallback(GU_CALLBACK_FINISH, on_ge_finish);
	sceGuStart(GU_DIRECT, small_list);
	sceGuDrawBuffer(GU_PSM_5650, (void *)GE_FB_OFS, BUF_W);
	sceGuDispBuffer(SCR_W, SCR_H, (void *)TEXT_FB_OFS, BUF_W);
	sceGuDepthBuffer((void *)VTEST_OFS, BUF_W);   /* depth writes stay off everywhere */
	sceGuFinish();
	sceGuSync(0, 0);
}

/* ------------------------------------------------------------------ block transfer + fill */

/*
 * Copies n bytes as rows of 2 KB "pixels". The bytes are copied unchanged
 * whatever the pixel size; psm only chooses 16- or 32-bit transfer units.
 * At most 1024 rows per transfer, and the GE hangs if buffer width plus x
 * exceeds 1024 (Sony Hardware-Restriction manual, p15), so: x = 0, width <= 1024.
 */
int gpu_copy(void *dst, const void *src, unsigned n, int psm)
{
	unsigned bytes_per_px = (psm == GU_PSM_8888) ? 4 : 2;
	unsigned row_bytes = n < 2048 ? n : 2048;
	unsigned width = row_bytes / bytes_per_px, rows = n / row_bytes;
	const unsigned char *s = (const unsigned char *)src;
	unsigned char *d = (unsigned char *)dst;

	sceGuStart(GU_DIRECT, small_list);
	while (rows) {
		unsigned h = rows > 1024 ? 1024 : rows;
		sceGuCopyImage(psm, 0, 0, (int)width, (int)h, (int)width, (void *)s, 0, 0, (int)width, d);
		s += h * row_bytes;
		d += h * row_bytes;
		rows -= h;
	}
	sceGuFinish();
	return sceGuSync(0, 0) < 0 ? -1 : 0;
}

static void set_draw_region(int w, int h)
{
	sceGuSendCommandi(0x15, 0);                          /* REGION1: top-left     */
	sceGuSendCommandi(0x16, ((h - 1) << 10) | (w - 1));  /* REGION2: bottom-right */
}

typedef struct { unsigned color; short x, y, z, pad; } SpriteVertex;

/*
 * Fills n bytes of VRAM at offset vram_ofs with `value`, drawing one sprite
 * into an 8888 buffer 256 pixels (1 KB) wide. In an 8888 buffer the top byte
 * of each pixel is the STENCIL value, not the colour alpha, so the stencil op
 * REPLACE writes value >> 24 there.
 */
int gpu_fill(unsigned vram_ofs, unsigned value, unsigned n)
{
	const int width = 256;
	int rows = (int)(n / 1024);
	SpriteVertex *v;

	sceGuStart(GU_DIRECT, small_list);
	sceGuDrawBufferList(GU_PSM_8888, (void *)vram_ofs, width);
	set_draw_region(width, rows);
	sceGuScissor(0, 0, width, rows);
	sceGuEnable(GU_SCISSOR_TEST);
	sceGuDisable(GU_DEPTH_TEST);
	sceGuDepthMask(GU_TRUE);
	sceGuDisable(GU_TEXTURE_2D);
	sceGuDisable(GU_BLEND);
	sceGuDisable(GU_ALPHA_TEST);
	sceGuDisable(GU_CULL_FACE);
	sceGuDisable(GU_DITHER);
	sceGuDisable(GU_FOG);
	sceGuDisable(GU_LIGHTING);
	sceGuPixelMask(0);
	sceGuStencilFunc(GU_ALWAYS, (int)(value >> 24), 0xFF);
	sceGuStencilOp(GU_REPLACE, GU_REPLACE, GU_REPLACE);
	sceGuEnable(GU_STENCIL_TEST);

	v = (SpriteVertex *)sceGuGetMemory(2 * sizeof(SpriteVertex));
	memset(v, 0, 2 * sizeof(SpriteVertex));
	v[0].color = value;
	v[1].color = value;
	v[1].x = (short)width;
	v[1].y = (short)rows;
	sceGuDrawArray(GU_SPRITES, GU_COLOR_8888 | GU_VERTEX_16BIT | GU_TRANSFORM_2D, 2, 0, v);
	sceGuDisable(GU_STENCIL_TEST);
	sceGuFinish();
	return sceGuSync(0, 0) < 0 ? -1 : 0;
}

/* ------------------------------------------------------------------ GE loads */

/* State for the loads: draw into the 5650 target, no depth, texture or
 * culling, identity orthographic projection; clears the target to 0. */
void gpu_load_state(void)
{
	sceGuStart(GU_DIRECT, small_list);
	sceGuDrawBuffer(GU_PSM_5650, (void *)GE_FB_OFS, BUF_W);
	sceGuDepthBuffer((void *)VTEST_OFS, BUF_W);
	set_draw_region(SCR_W, SCR_H);
	sceGuOffset(2048 - SCR_W / 2, 2048 - SCR_H / 2);
	sceGuViewport(2048, 2048, SCR_W, SCR_H);
	sceGuDepthRange(0, 65535);
	sceGuScissor(0, 0, SCR_W, SCR_H);
	sceGuEnable(GU_SCISSOR_TEST);
	sceGuEnable(GU_CLIP_PLANES);
	sceGuDisable(GU_BLEND);
	sceGuDisable(GU_ALPHA_TEST);
	sceGuDisable(GU_DITHER);
	sceGuDisable(GU_FOG);
	sceGuDisable(GU_CULL_FACE);
	sceGuDisable(GU_DEPTH_TEST);
	sceGuDisable(GU_STENCIL_TEST);
	sceGuDisable(GU_TEXTURE_2D);
	sceGuDisable(GU_LIGHTING);
	sceGuDepthMask(GU_TRUE);
	sceGuPixelMask(0);
	sceGuShadeModel(GU_SMOOTH);
	sceGuColor(0xFF20C0FF);
	sceGumMatrixMode(GU_PROJECTION);
	sceGumLoadIdentity();
	sceGumOrtho(-1.0f, 1.0f, -1.0f, 1.0f, -1.0f, 1.0f);
	sceGumMatrixMode(GU_VIEW);
	sceGumLoadIdentity();
	sceGumMatrixMode(GU_MODEL);
	sceGumLoadIdentity();
	sceGumUpdateMatrix();
	sceGuClearColor(0);
	sceGuClear(GU_COLOR_BUFFER_BIT);
	sceGuFinish();
	sceGuSync(0, 0);
}

/* Screen pixel -> s16 vertex coordinate. With GU_TRANSFORM_3D the GE reads
 * s16 positions as value / 32768, i.e. -1..1, which the identity projection
 * maps onto the screen. */
static short px_to_s16(float px, float half, int flip)
{
	float n = flip ? 1.0f - px / half : px / half - 1.0f;
	int v = (int)(n * 32768.0f);
	if (v > 32767) v = 32767;
	if (v < -32768) v = -32768;
	return (short)v;
}

/*
 * The GEBENCH carpet: rows of triangle strips, `cell` pixels per triangle
 * pair, ~15360 triangles per pass, s16 positions only (6 bytes per vertex).
 * Rows wrap around the screen, so big cells overdraw. Returns bytes written.
 */
#define TRIS_PER_PASS 15360
static unsigned build_carpet(unsigned char *dst, int cell, int *strips_out, int *vps_out)
{
	const int x0 = 8, y0 = 8;
	int cols = (SCR_W - 2 * x0) / cell;
	int strips, rows_on_screen, r, i;
	short *p = (short *)dst;

	if (cols > 120) cols = 120;
	strips = (TRIS_PER_PASS + 2 * cols - 1) / (2 * cols);
	rows_on_screen = (SCR_H - 2 * y0) / cell;
	for (r = 0; r < strips; ++r) {
		float top = (float)(y0 + (r % rows_on_screen) * cell), bottom = top + (float)cell;
		for (i = 0; i <= cols; ++i) {
			float x = (float)(x0 + i * cell);
			p[0] = px_to_s16(x, SCR_W * 0.5f, 0); p[1] = px_to_s16(top, SCR_H * 0.5f, 1);    p[2] = 0;
			p[3] = px_to_s16(x, SCR_W * 0.5f, 0); p[4] = px_to_s16(bottom, SCR_H * 0.5f, 1); p[5] = 0;
			p += 6;
		}
	}
	*strips_out = strips;
	*vps_out = 2 * (cols + 1);
	return (unsigned)((unsigned char *)p - dst);
}

/* Builds the three load meshes and bakes one pass of each into a CALL list. */
void gpu_build_loads(void)
{
	int l, s;
	for (l = 0; l < NLOADS; ++l) {
		GeLoadInfo *g = &ge_loads[l];
		unsigned char *dst;
		if (g->in_vram) dst = (unsigned char *)(VRAM_UNCACHED + GE_MESH_OFS);
		else dst = (l == L_FILL) ? mesh_fill : mesh_geo;

		g->bytes = build_carpet(dst, g->cell_px, &g->strips, &g->verts_per_strip);
		if (!g->in_vram) sceKernelDcacheWritebackInvalidateRange(dst, g->bytes);
		g->verts = dst;
		g->tris_per_pass = g->strips * (g->verts_per_strip - 2);
		g->passes = 1;

		sceGuStart(GU_CALL, pass_list[l]);
		for (s = 0; s < g->strips; ++s)
			sceGuDrawArray(GU_TRIANGLE_STRIP, GU_VERTEX_16BIT | GU_TRANSFORM_3D, g->verts_per_strip, 0,
				dst + (unsigned)s * g->verts_per_strip * 6);
		sceGuFinish();
		sceKernelDcacheWritebackRange(pass_list[l], sizeof(pass_list[l]));
	}
}

/* Starts `passes` passes of a load and returns at once; the GE runs alone. */
void gpu_kick_load(int load, int passes)
{
	int k;
	sceGuStart(GU_DIRECT, load_list);
	for (k = 0; k < passes; ++k)
		sceGuCallList(pass_list[load]);
	sceGuFinish();
}

/*
 * % of the load's render target that is not the clear colour (every 2nd
 * pixel). The target is read back with a GE transfer into ram_b rather than
 * by the CPU: PPSSPP's hardware renderers keep GE output on the host GPU, and
 * only a GE transfer makes them write it back, so the probe also works there.
 */
float gpu_load_coverage(void)
{
	const unsigned n = BUF_W * SCR_H * 2;
	const unsigned short *fb = (const unsigned short *)ram_b;
	int x, y, hit = 0, total = 0;

	memset(ram_b, 0, n);
	sceKernelDcacheWritebackInvalidateRange(ram_b, n);
	if (gpu_copy(ram_b, (void *)(VRAM_CACHED + GE_FB_OFS), n, GU_PSM_5650) < 0) return -1.0f;
	for (y = 0; y < SCR_H; y += 2)
		for (x = 0; x < SCR_W; x += 2, ++total)
			if (fb[y * BUF_W + x]) ++hit;
	return 100.0f * (float)hit / (float)total;
}
