/*
 * Coverage probe and front-face calibration.
 *
 * Why a coverage probe: a throughput number means nothing if the triangles were not
 * drawn (culled by the wrong winding, clipped away, a bad vertex format). After each
 * test the CPU reads the render target back and reports "cov", the % of the screen
 * that is not the clear colour. Test A must show 0.0 (everything culled); test B must
 * show about 23.5 (its 2 px triangles fill a 240x128 px rectangle). Every second pixel
 * of every second line is read: enough for a percentage, and 4x faster.
 *
 * Why calibrate the front face: whether the carpet's triangles count as CCW or CW
 * depends on the projection and viewport. calibrate_face() draws test B once with each
 * winding as the front face and keeps the one that draws pixels. If neither draws
 * anything (an emulator that does not write the frame back to VRAM), the probe is
 * "blind": coverage is then meaningless, and gestate.c turns culling off for the
 * visible tests so that they still draw.
 */
#include <pspgu.h>
#include <string.h>
#include "gebench.h"

int g_visible_face = GU_CCW;
int g_probe_blind = 0;
float g_cov_ccw = 0, g_cov_cw = 0;

/* % of screen pixels (every 2nd pixel of every 2nd line) that differ from the clear colour 0. */
float coverage(int fb_8888)
{
	int x, y, hit = 0, n = 0;
	if (fb_8888) {
		const unsigned int *fb = (const unsigned int *)(VRAM_UNCACHED + RENDER_FB_OFS);
		for (y = 0; y < SCR_H; y += 2)
			for (x = 0; x < SCR_W; x += 2, ++n)
				if (fb[y * BUF_W + x] & 0x00FFFFFFu) ++hit;   /* ignore alpha */
	} else {
		const unsigned short *fb = (const unsigned short *)(VRAM_UNCACHED + RENDER_FB_OFS);
		for (y = 0; y < SCR_H; y += 2)
			for (x = 0; x < SCR_W; x += 2, ++n)
				if (fb[y * BUF_W + x]) ++hit;
	}
	return 100.0f * (float)hit / (float)n;
}

/* Draws test B once with each winding as the front face and keeps the visible one. */
void calibrate_face(void)
{
	const Test *t = &g_tests[TEST_B];
	Result r;
	memset(&r, 0, sizeof(r));
	prepare_test(t, &r);
	apply_state(t, GU_CCW);
	timed_run(1);
	g_cov_ccw = coverage(0);
	apply_state(t, GU_CW);
	timed_run(1);
	g_cov_cw = coverage(0);
	g_probe_blind = (g_cov_ccw < 1.0f && g_cov_cw < 1.0f);
	g_visible_face = (g_cov_ccw >= g_cov_cw) ? GU_CCW : GU_CW;
}

/* The front face for test t: the visible winding, or the opposite one for test A / AR. */
int face_for(const Test *t)
{
	if (t->all_culled) return g_visible_face == GU_CCW ? GU_CW : GU_CCW;
	return g_visible_face;
}
