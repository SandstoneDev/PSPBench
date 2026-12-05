/*
 * Render state, baking a pass into a display list, and the timed run.
 *
 * How a test is timed, and why:
 *  - Baked list. All draw commands of one pass (every strip once) are recorded ONCE
 *    into a GU_CALL list (g_pass_list) before timing starts, so the time measures the
 *    GE drawing and not the CPU writing draw commands.
 *  - Timed section. A small GU_DIRECT list calls the baked pass N times (while the
 *    clock runs, the CPU only writes those N CALL commands). The time runs
 *    from just before sceGuStart to the return of sceGuSync, which returns only when
 *    the GE has finished all the work. There is no vblank wait inside, and the CPU
 *    does not touch VRAM meanwhile.
 *  - State and clear are done before timing, in their own list (apply_state), and the
 *    program waits for the GE to finish them, so they are not counted.
 */
#include <pspgu.h>
#include <pspgum.h>
#include "gebench.h"

unsigned int __attribute__((aligned(16))) g_setup_list[16384];
unsigned int __attribute__((aligned(16))) g_timed_list[16384];
unsigned int __attribute__((aligned(16))) g_pass_list[32768];

/* Render target, depth buffer, viewport and the state every test shares. */
static void set_target_and_fixed_state(const Test *t)
{
	sceGuDrawBuffer(t->fb_8888 ? GU_PSM_8888 : GU_PSM_5650, (void *)RENDER_FB_OFS, BUF_W);
	sceGuDepthBuffer((void *)DEPTH_OFS, BUF_W);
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
	sceGuShadeModel(GU_SMOOTH);
}

/*
 * Back-face culling is on. front_face comes from face_for() (probe.c): the visible
 * tests get the winding their triangles really have, test A gets the opposite one.
 * Only when the coverage probe is blind is culling turned off for the visible tests,
 * because the visible winding is then unknown.
 */
static void set_culling(const Test *t, int front_face)
{
	if (g_probe_blind && !t->all_culled) sceGuDisable(GU_CULL_FACE);
	else sceGuEnable(GU_CULL_FACE);
	sceGuFrontFace(front_face);
}

static void set_depth(const Test *t)
{
	if (t->depth) {
		sceGuEnable(GU_DEPTH_TEST);
		sceGuDepthFunc(GU_LEQUAL);
		sceGuDepthMask(GU_FALSE);   /* GU_FALSE = depth writes ON */
	} else {
		sceGuDisable(GU_DEPTH_TEST);
		sceGuDepthMask(GU_TRUE);
	}
}

static void set_texture(const Test *t)
{
	if (t->texture == TEX_NONE) {
		sceGuDisable(GU_TEXTURE_2D);
		return;
	}
	sceGuEnable(GU_TEXTURE_2D);
	sceGuTexMode(GU_PSM_T8, 0, 0, 1);   /* 1 = swizzled */
	sceGuClutMode(GU_PSM_8888, 0, 0xFF, 0);
	sceGuClutLoad(256 / 8, (void *)(VRAM_UNCACHED + CLUT_OFS));
	if (t->texture == TEX_SMALL_VRAM)
		sceGuTexImage(0, 32, 32, 32, (void *)(VRAM_UNCACHED + SMALL_TEX_OFS));
	else if (t->texture == TEX_BIG_VRAM)
		sceGuTexImage(0, 256, 256, 256, (void *)(VRAM_UNCACHED + BIG_TEX_OFS));
	else
		sceGuTexImage(0, 256, 256, 256, g_ram_big_texture);
	sceGuTexFunc(GU_TFX_MODULATE, GU_TCC_RGB);
	sceGuTexFilter(GU_NEAREST, GU_NEAREST);
	sceGuTexWrap(GU_REPEAT, GU_REPEAT);
	sceGuTexScale(1.0f, 1.0f);
	sceGuTexOffset(0.0f, 0.0f);
}

static void set_lighting(const Test *t)
{
	if (t->light) {
		ScePspFVector3 dir = { 0.0f, 0.0f, 1.0f };
		sceGuEnable(GU_LIGHTING);
		sceGuEnable(GU_LIGHT0);
		sceGuLight(0, GU_DIRECTIONAL, GU_AMBIENT_AND_DIFFUSE, &dir);
		sceGuLightColor(0, GU_DIFFUSE, 0xFFFFFFFF);
		sceGuAmbient(0xFF404040);
		sceGuColorMaterial(GU_AMBIENT | GU_DIFFUSE);
	} else {
		sceGuDisable(GU_LIGHTING);
	}
}

/* Identity view and model; ortho [-1,1] projection, so vertex positions are screen NDC. */
static void set_identity_matrices(void)
{
	sceGumMatrixMode(GU_PROJECTION);
	sceGumLoadIdentity();
	sceGumOrtho(-1.0f, 1.0f, -1.0f, 1.0f, -1.0f, 1.0f);
	sceGumMatrixMode(GU_VIEW);
	sceGumLoadIdentity();
	sceGumMatrixMode(GU_MODEL);
	sceGumLoadIdentity();
	sceGumUpdateMatrix();
}

/* Applies all render state of test t, clears the target, and waits for the GE. */
void apply_state(const Test *t, int front_face)
{
	sceGuStart(GU_DIRECT, g_setup_list);
	set_target_and_fixed_state(t);
	set_culling(t, front_face);
	set_depth(t);
	set_texture(t);
	set_lighting(t);
	sceGuColor(0xFF20C0FF);
	set_identity_matrices();
	sceGuClearColor(0);
	sceGuClearDepth(65535);
	sceGuClear(GU_COLOR_BUFFER_BIT | GU_DEPTH_BUFFER_BIT);
	sceGuFinish();
	sceGuSync(0, 0);
}

/* Records one pass (every strip once) into g_pass_list. indices = NULL for plain strips. */
void bake_pass(int format, const unsigned char *verts, const unsigned short *indices, int strips, int verts_per_strip)
{
	int s;
	int stride = g_formats[format].stride;
	int vtype = g_formats[format].vtype | (indices ? GU_INDEX_16BIT : 0);
	sceGuStart(GU_CALL, g_pass_list);
	for (s = 0; s < strips; ++s)
		sceGuDrawArray(GU_TRIANGLE_STRIP, vtype, verts_per_strip, indices,
			verts + (unsigned int)s * verts_per_strip * stride);
	sceGuFinish();
}

/* Runs the baked pass `passes` times. Returns microseconds until the GE has finished. */
SceInt64 timed_run(int passes)
{
	int k;
	SceInt64 t0 = sceKernelGetSystemTimeWide();
	sceGuStart(GU_DIRECT, g_timed_list);
	for (k = 0; k < passes; ++k)
		sceGuCallList(g_pass_list);
	sceGuFinish();
	sceGuSync(0, 0);
	return sceKernelGetSystemTimeWide() - t0;
}

/* The same timed run for any baked CALL list (the big-scene suite bakes into its own, larger list). */
SceInt64 timed_run_list(const void *list, int passes)
{
	int k;
	SceInt64 t0 = sceKernelGetSystemTimeWide();
	sceGuStart(GU_DIRECT, g_timed_list);
	for (k = 0; k < passes; ++k)
		sceGuCallList(list);
	sceGuFinish();
	sceGuSync(0, 0);
	return sceKernelGetSystemTimeWide() - t0;
}
