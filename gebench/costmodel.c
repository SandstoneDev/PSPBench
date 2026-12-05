/*
 * GE cost model: what each GE feature costs, measured.
 *
 * Hold DOWN at boot (cost model only) or press DOWN on a results screen.
 * Every row draws a carpet of 2 px cells (about TRI_TARGET_PASS triangles per pass)
 * with one feature changed, and is timed like the main table: a baked CALL list, timed
 * to sceGuSync (GE finished), best of 3 runs of ~6M triangles. The "cost" column is
 * derived from the difference to a baseline row:
 *   P*      per-draw overhead     us per draw, beyond the per-triangle cost of P240
 *   L*      lighting              extra ns per vertex vs L0 (normals, no light)
 *   S*, M*  skinning, morphing    extra ns per vertex vs plain s16 positions
 *   C*      state change per draw us per change vs C0
 *   Z*      Bezier patches        thousand patches per second
 * A triangle strip has about one vertex per triangle, so ns per vertex is computed
 * from the triangle rate.
 */
#include <pspdebug.h>
#include <pspgu.h>
#include "gebench.h"

CostRow g_cost[MAX_COST_ROWS];
int g_num_cost_rows = 0;

static int s_vertex_count = 1;   /* weights (skinning) or targets (morphing) per vertex */

/* The vertex writers below are shared with portgeom.c (its cost rows with vertices in RAM). */
void cost_set_vertex_count(int n) { s_vertex_count = n; }

static const ScePspFMatrix4 identity = { {1,0,0,0}, {0,1,0,0}, {0,0,1,0}, {0,0,0,1} };

/* ------------------------------------------------------------------ vertex writers */

void write_pos_s16(unsigned char *v, float px, float py, int col, int strip, int bottom)
{
	short *s = (short *)v;
	(void)col; (void)strip; (void)bottom;
	s[0] = screen_x_to_s16(px); s[1] = screen_y_to_s16(py); s[2] = 0;
}

/* u8 u,v + s16 x,y,z: 8 bytes */
static void write_uv8_pos(unsigned char *v, float px, float py, int col, int strip, int bottom)
{
	v[0] = (unsigned char)(col * 8);
	v[1] = (unsigned char)(strip * 8 + (bottom ? 8 : 0));
	write_pos_s16(v + 2, px, py, col, strip, bottom);
}

/* s8 normal (0,0,127) + 1 pad byte + s16 x,y,z: 10 bytes */
void write_normal8_pos(unsigned char *v, float px, float py, int col, int strip, int bottom)
{
	signed char *n = (signed char *)v;
	n[0] = 0; n[1] = 0; n[2] = 127; v[3] = 0;
	write_pos_s16(v + 4, px, py, col, strip, bottom);
}

/* The s16 position follows the u8 weights, aligned to 2 bytes. */
int skin_pos_offset(int weights) { return (weights + 1) & ~1; }

/* s_vertex_count u8 weights (the first = 1.0, the rest 0) + s16 x,y,z */
void write_skinned(unsigned char *v, float px, float py, int col, int strip, int bottom)
{
	int k;
	for (k = 0; k < s_vertex_count; ++k) v[k] = (k == 0) ? 128 : 0;   /* u8 weight: 128 = 1.0 */
	if (s_vertex_count & 1) v[s_vertex_count] = 0;
	write_pos_s16(v + skin_pos_offset(s_vertex_count), px, py, col, strip, bottom);
}

/* s_vertex_count copies of s16 x,y,z (one per morph target) */
void write_morphed(unsigned char *v, float px, float py, int col, int strip, int bottom)
{
	int k;
	for (k = 0; k < s_vertex_count; ++k) write_pos_s16(v + k * 6, px, py, col, strip, bottom);
}

/* ------------------------------------------------------------------ helpers */

/* What to put before every draw of a pass (the state-change rows). */
enum { BEFORE_NOTHING = 0, BEFORE_MATRIX, BEFORE_TEXTURE, BEFORE_CLUT_AND_TEXTURE };

static void bake_custom(int vtype, const unsigned char *verts, int stride, int strips, int verts_per_strip, int before)
{
	int s;
	sceGuStart(GU_CALL, g_pass_list);
	for (s = 0; s < strips; ++s) {
		if (before == BEFORE_MATRIX) sceGuSetMatrix(GU_MODEL, &identity);
		else if (before == BEFORE_TEXTURE) sceGuTexImage(0, 32, 32, 32, (void *)(VRAM_UNCACHED + SMALL_TEX_OFS));
		else if (before == BEFORE_CLUT_AND_TEXTURE) {
			sceGuClutLoad(256 / 8, (void *)(VRAM_UNCACHED + CLUT_OFS));
			sceGuTexImage(0, 32, 32, 32, (void *)(VRAM_UNCACHED + SMALL_TEX_OFS));
		}
		sceGuDrawArray(GU_TRIANGLE_STRIP, vtype, verts_per_strip, 0, verts + (unsigned)s * verts_per_strip * stride);
	}
	sceGuFinish();
}

/* Best-of-3 Mtri/s of the baked g_pass_list (the state must already be applied). */
static double cost_rate(int tris_per_pass)
{
	int passes = (TRI_TARGET_RUN / 2) / tris_per_pass, k;
	double best = 0;
	if (passes < 1) passes = 1;
	timed_run(1);
	for (k = 0; k < 3; ++k) {
		SceInt64 us = timed_run(passes);
		double rate = us > 0 ? (double)tris_per_pass * passes / (double)us : 0;
		if (rate > best) best = rate;
	}
	return best;
}

static void cost_add(const char *id, const char *desc, double mtris, double cost, const char *unit,
	int tris_per_pass, int draws_per_pass)
{
	CostRow *row;
	if (g_num_cost_rows >= MAX_COST_ROWS) return;
	row = &g_cost[g_num_cost_rows++];
	row->id = id;
	row->desc = desc;
	row->mtris = mtris;
	row->cost = cost;
	row->unit = unit;
	row->tris_per_pass = tris_per_pass;
	row->draws_per_pass = draws_per_pass;
}

/* A short GU_DIRECT list for state changes, waited for before returning. */
static void direct_begin(void) { sceGuStart(GU_DIRECT, g_setup_list); }
static void direct_end(void) { sceGuFinish(); sceGuSync(0, 0); }

static void lights_off(void)
{
	direct_begin();
	sceGuDisable(GU_LIGHT0); sceGuDisable(GU_LIGHT1); sceGuDisable(GU_LIGHT2); sceGuDisable(GU_LIGHT3);
	sceGuDisable(GU_LIGHTING);
	direct_end();
}

static unsigned char *mesh_vram(void)
{
	return (unsigned char *)(VRAM_UNCACHED + MESH_OFS);
}

/* ------------------------------------------------------------------ 1. per-draw overhead */

/* Culled s16 strips of 2 to 240 triangles each: no pixels, so only geometry and draw cost. */
static void measure_draw_overhead(void)
{
	static const struct { const char *id, *desc; int cols; } sizes[] = {
		{ "P2",   "draw 2 tris/draw",   1 },
		{ "P8",   "draw 8 tris/draw",   4 },
		{ "P32",  "draw 32 tris/draw",  16 },
		{ "P240", "draw 240 tris/draw", 120 },
	};
	const Test *tA = &g_tests[TEST_A];
	double rate[4];
	int tris[4], draws[4];
	int strips, vps, k;

	for (k = 0; k < 4 && !g_exit; ++k) {
		build_custom_carpet(mesh_vram(), 6, write_pos_s16, 2, sizes[k].cols, &strips, &vps);
		apply_state(tA, face_for(tA));
		bake_custom(g_formats[FMT_S16].vtype, mesh_vram(), 6, strips, vps, BEFORE_NOTHING);
		tris[k] = strips * (vps - 2);
		draws[k] = strips;
		rate[k] = cost_rate(tris[k]);
	}
	for (k = 0; k < 4; ++k) {
		/* us per draw beyond the per-triangle cost of the 240-triangle case */
		double t = tris[k] / rate[k];               /* us per pass */
		double t_tris = tris[k] / rate[3];          /* the same triangles at the long-strip rate */
		cost_add(sizes[k].id, sizes[k].desc, rate[k], (t - t_tris) / draws[k], "us/draw", tris[k], draws[k]);
	}
}

/* ------------------------------------------------------------------ 2. lighting */

/* Visible 2 px strips, s8 normal + s16 position (10 B), with 0 to 4 lights of each type. */
static void measure_lights(void)
{
	static const struct { const char *id, *desc; int count, type; } lights[] = {
		{ "L0",  "no light (normals)", 0, 0 },
		{ "L1d", "1 directional",      1, GU_DIRECTIONAL },
		{ "L2d", "2 directional",      2, GU_DIRECTIONAL },
		{ "L4d", "4 directional",      4, GU_DIRECTIONAL },
		{ "L1p", "1 point",            1, GU_POINTLIGHT },
		{ "L1s", "1 spot",             1, GU_SPOTLIGHT },
	};
	const Test *tB = &g_tests[TEST_B];
	const int vtype = GU_NORMAL_8BIT | GU_VERTEX_16BIT | GU_TRANSFORM_3D;
	double base = 0;
	int strips, vps, k;

	build_custom_carpet(mesh_vram(), 10, write_normal8_pos, 2, 120, &strips, &vps);
	for (k = 0; k < 6 && !g_exit; ++k) {
		int i;
		double rate;
		apply_state(tB, face_for(tB));
		if (lights[k].count) {
			ScePspFVector3 pos = { 0.0f, 0.0f, 1.0f }, dir = { 0.0f, 0.0f, -1.0f };
			direct_begin();
			sceGuEnable(GU_LIGHTING);
			sceGuAmbient(0xFF202020);
			for (i = 0; i < lights[k].count; ++i) {
				sceGuEnable(GU_LIGHT0 + i);
				sceGuLight(i, lights[k].type, GU_DIFFUSE, &pos);
				sceGuLightColor(i, GU_DIFFUSE, 0xFFFFFFFF);
				if (lights[k].type != GU_DIRECTIONAL) sceGuLightAtt(i, 1.0f, 0.0f, 0.0f);
				if (lights[k].type == GU_SPOTLIGHT) sceGuLightSpot(i, &dir, 1.0f, 0.5f);
			}
			direct_end();
		}
		bake_custom(vtype, mesh_vram(), 10, strips, vps, BEFORE_NOTHING);
		rate = cost_rate(strips * (vps - 2));
		if (k == 0) base = rate;
		cost_add(lights[k].id, lights[k].desc, rate, k ? (1000.0 / rate - 1000.0 / base) : 0.0, "ns/vtx",
			strips * (vps - 2), strips);
		lights_off();
	}
}

/* ------------------------------------------------------------------ 3. skinning */

/*
 * u8 weights + s16 position, identity bone matrices. Returns the baseline: the rate of
 * plain s16 positions, which the morphing rows use too.
 */
static double measure_skinning(void)
{
	static const struct { const char *id, *desc; int weights; } skins[] = {
		{ "S1", "skin 1 weight",  1 },
		{ "S2", "skin 2 weights", 2 },
		{ "S4", "skin 4 weights", 4 },
		{ "S8", "skin 8 weights", 8 },
	};
	const Test *tB = &g_tests[TEST_B];
	double base;
	int strips, vps, k;

	build_custom_carpet(mesh_vram(), 6, write_pos_s16, 2, 120, &strips, &vps);
	apply_state(tB, face_for(tB));
	bake_custom(g_formats[FMT_S16].vtype, mesh_vram(), 6, strips, vps, BEFORE_NOTHING);
	base = cost_rate(strips * (vps - 2));
	for (k = 0; k < 4 && !g_exit; ++k) {
		int n = skins[k].weights, i;
		int stride = (skin_pos_offset(n) + 6 + 1) & ~1;
		int vtype = GU_WEIGHTS(n) | GU_WEIGHT_8BIT | GU_VERTEX_16BIT | GU_TRANSFORM_3D;
		double rate;
		s_vertex_count = n;
		build_custom_carpet(mesh_vram(), stride, write_skinned, 2, 120, &strips, &vps);
		apply_state(tB, face_for(tB));
		direct_begin();
		for (i = 0; i < n; ++i) sceGuBoneMatrix(i, &identity);
		direct_end();
		bake_custom(vtype, mesh_vram(), stride, strips, vps, BEFORE_NOTHING);
		rate = cost_rate(strips * (vps - 2));
		cost_add(skins[k].id, skins[k].desc, rate, 1000.0 / rate - 1000.0 / base, "ns/vtx", strips * (vps - 2), strips);
	}
	return base;
}

/* ------------------------------------------------------------------ 4. morphing */

/*
 * n copies of the s16 position per vertex, equal morph weights. base = plain s16 rate.
 * Known quirk, kept so the results stay comparable with earlier logs: M8's carpet
 * (48 B x 242 vertices x 64 strips = 743,424 bytes) is larger than the 700,416 bytes
 * from MESH_OFS to VRAM_END, so its last 43,008 bytes are written past the end of VRAM.
 */
static void measure_morphing(double base)
{
	static const struct { const char *id, *desc; int targets; } morphs[] = {
		{ "M2", "morph 2 targets", 2 },
		{ "M4", "morph 4 targets", 4 },
		{ "M8", "morph 8 targets", 8 },
	};
	const Test *tB = &g_tests[TEST_B];
	int strips, vps, k;

	for (k = 0; k < 3 && !g_exit; ++k) {
		int n = morphs[k].targets, i;
		int stride = 6 * n;
		int vtype = GU_VERTICES(n) | GU_VERTEX_16BIT | GU_TRANSFORM_3D;
		double rate;
		s_vertex_count = n;
		build_custom_carpet(mesh_vram(), stride, write_morphed, 2, 120, &strips, &vps);
		apply_state(tB, face_for(tB));
		direct_begin();
		for (i = 0; i < n; ++i) sceGuMorphWeight(i, 1.0f / n);
		direct_end();
		bake_custom(vtype, mesh_vram(), stride, strips, vps, BEFORE_NOTHING);
		rate = cost_rate(strips * (vps - 2));
		cost_add(morphs[k].id, morphs[k].desc, rate, 1000.0 / rate - 1000.0 / base, "ns/vtx", strips * (vps - 2), strips);
	}
	direct_begin();
	sceGuMorphWeight(0, 1.0f);
	direct_end();
}

/* ------------------------------------------------------------------ 5. state changes */

/* A state change before every draw of 32-triangle textured strips (u8 uv + s16 position). */
static void measure_state_changes(void)
{
	static const struct { const char *id, *desc; int before; } changes[] = {
		{ "C0",    "32-tri draws, no change", BEFORE_NOTHING },
		{ "Cmtx",  "+ model matrix upload",   BEFORE_MATRIX },
		{ "Ctex",  "+ texture rebind",        BEFORE_TEXTURE },
		{ "Cclut", "+ CLUT load + rebind",    BEFORE_CLUT_AND_TEXTURE },
	};
	const Test *tC = &g_tests[TEST_C];
	double rate0 = 0;
	int strips, vps, k;

	build_custom_carpet(mesh_vram(), 8, write_uv8_pos, 2, 16, &strips, &vps);
	for (k = 0; k < 4 && !g_exit; ++k) {
		int tris, draws;
		double rate;
		apply_state(tC, face_for(tC));
		bake_custom(g_formats[FMT_UV8_S16].vtype, mesh_vram(), 8, strips, vps, changes[k].before);
		tris = strips * (vps - 2);
		draws = strips;
		rate = cost_rate(tris);
		if (k == 0) rate0 = rate;
		cost_add(changes[k].id, changes[k].desc, rate, k ? ((tris / rate - tris / rate0) / draws) : 0.0, "us/change",
			tris, draws);
	}
}

/* ------------------------------------------------------------------ 6. Bezier patches */

/*
 * Writes npatch 4x4 float control grids, each patch a `side` px square, tiled over the
 * screen from (8,8).
 */
static void write_patch_grid(float *control, int npatch, float side)
{
	int per_row = (int)((SCR_W - 16) / side);
	int p, a, b;
	for (p = 0; p < npatch; ++p) {
		float ox = 8.0f + (p % per_row) * side, oy = 8.0f + ((p / per_row) % (int)((SCR_H - 16) / side)) * side;
		for (b = 0; b < 4; ++b)
			for (a = 0; a < 4; ++a) {
				float *v = control + (p * 16 + b * 4 + a) * 3;
				v[0] = screen_x_to_float(ox + a * side / 3.0f);
				v[1] = screen_y_to_float(oy + b * side / 3.0f);
				v[2] = 0.0f;
			}
	}
}

/* The GE's Surface Engine: flat 4x4 Bezier patches tessellated 16x16 and 4x4, ~2 px cells. */
static void measure_bezier(void)
{
	static const struct { const char *id, *desc; int divide; } patches[] = {
		{ "Z16", "Bezier patch 16x16", 16 },
		{ "Z4",  "Bezier patch 4x4",   4 },
	};
	const Test *tB = &g_tests[TEST_B];
	float *control = (float *)mesh_vram();
	int k, p;

	for (k = 0; k < 2 && !g_exit; ++k) {
		const int divide = patches[k].divide;
		const int tris_per_patch = divide * divide * 2;
		const float side = (float)divide * 2.0f;          /* ~2 px cells */
		int npatch = TRI_TARGET_PASS / tris_per_patch;
		double rate;
		if (npatch < 1) npatch = 1;
		write_patch_grid(control, npatch, side);
		apply_state(tB, face_for(tB));
		direct_begin();
		sceGuDisable(GU_CULL_FACE);
		sceGuPatchDivide(divide, divide);
		sceGuPatchPrim(GU_TRIANGLE_STRIP);
		direct_end();
		sceGuStart(GU_CALL, g_pass_list);
		for (p = 0; p < npatch; ++p)
			sceGuDrawBezier(GU_VERTEX_32BITF | GU_TRANSFORM_3D, 4, 4, 0, control + p * 16 * 3);
		sceGuFinish();
		rate = cost_rate(npatch * tris_per_patch);
		cost_add(patches[k].id, patches[k].desc, rate, rate * 1e6 / tris_per_patch / 1000.0, "K patch/s",
			npatch * tris_per_patch, npatch);
	}
	direct_begin();
	sceGuPatchDivide(16, 16);
	direct_end();
}

/* ------------------------------------------------------------------ the suite */

void run_cost_model(void)
{
	double s16_rate;

	g_num_cost_rows = 0;
	pspDebugScreenClear();
	pspDebugScreenSetXY(0, 0);
	pspDebugScreenPrintf("GEBENCH build %d - GE COST MODEL\nrunning...\n", BUILD_NUM);
	set_clock(0);

	measure_draw_overhead();
	measure_lights();
	s16_rate = measure_skinning();
	measure_morphing(s16_rate);
	measure_state_changes();
	measure_bezier();
	set_clock(0);
}
