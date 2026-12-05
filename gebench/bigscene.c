/*
 * Big scenes: fill rate with large textures, and a GTA-like frame.
 *
 * Why: the main table draws 2 px untextured triangles, or a 32x32 texture that fits the
 * GE's 8 KB texture cache. That measures geometry. An open-world game draws large
 * textured triangles with textures far bigger than the cache. This suite measures:
 *  - fill rate and triangle rate when textures are much bigger than the cache;
 *  - what mipmaps, swizzling, texel format, minification, texture switching, bilinear
 *    filtering, blending, depth and fog cost;
 *  - what a GTA-like frame costs.
 *
 * Method (as in the main table): each test bakes one pass into a CALL list, then times K
 * passes up to sceGuSync. K comes from a short calibration run, so that every timed run
 * lasts about TARGET_RUN_US. Best and median of RUNS runs. After the runs the coverage
 * probe reads the frame back, to prove that the pixels were drawn.
 *
 * Layer tests draw a fixed 448x256 px rectangle (AREA_*) as full layers, so K passes of one
 * layer = overdraw K. 448x256 divides evenly by every cell size used (8, 16, 32, 64 px).
 *   Mpix/s = covered pixels x layers / time. The covered pixels come from the probe, so a
 *            test that drew less than it should gets a lower number, never a flattering one.
 *   Mtri/s = triangles / time.
 * The GTA-like frame reports ms per frame and frames/s. Its Mpix/s counts the pixels of
 * every visible triangle (overdraw included): overlapping layers of one frame cannot be
 * told apart in the frame read back.
 *
 * Memory: textures and vertices live in main RAM unless the test says VRAM. RAM buffers
 * are 64-byte aligned and written back from the CPU data cache before the GE reads them.
 * VRAM tests copy their textures into a pool from MESH_OFS to VRAM_END. Every pool
 * allocation is checked against VRAM_END: a test that does not fit is skipped and marked,
 * never written past the end (the cost model's M8 row shows what happens otherwise).
 * Culling stays on, as in the main table, with the front face found by calibrate_face().
 */
#include <pspkernel.h>
#include <pspdebug.h>
#include <pspgu.h>
#include <malloc.h>
#include <stdio.h>
#include <string.h>
#include "gebench.h"

/* ------------------------------------------------------------------ constants */

#define TARGET_RUN_US      250000   /* each timed run ~250 ms: above the 200 ms floor, suite < 1 min */
#define CALIBRATION_PASSES 4
#define MAX_PASSES         4096     /* each pass is 2 words in g_timed_list (16384 words) */
#define SHOW_FRAMES        15       /* show each test's picture for 0.25 s */

#define LIST_WORDS   65536          /* the big CALL list, 256 KB; the GTA-like frame needs ~10K words */
#define RAM_MESH_BYTES (VRAM_END - MESH_OFS)   /* size of g_ram_mesh, allocated in main.c */

#define POOL_START   MESH_OFS       /* VRAM texture pool: free while this suite runs */
#define POOL_END     VRAM_END

#define UV_VTYPE     (GU_TEXTURE_32BITF | GU_VERTEX_16BIT | GU_TRANSFORM_3D)
#define FOG_COLOUR   0xFF707070
#define BLEND_HALF   0x808080       /* fixed 50% blend factors: the cost of blending, whatever the alpha */

#define SET_TEXTURES 64             /* the texture set of the switching tests and the GTA-like frame */
#define SET_SIZE     128
#define SET_LEVELS   4              /* 128, 64, 32, 16 */
#define SWITCH_LAYERS 16            /* 16 layers x 28 draws = 448 = 7 x 64: the 64-texture cycle repeats exactly */

/*
 * The GTA-like frame: a busy street view of a PSP open-world game.
 *  - 480x272, ~30k triangles submitted, overdraw ~2.5, ~950 draws, 40 textures in view.
 *  - 30k triangles at overdraw 2.5 leave only ~11 px per submitted triangle on average,
 *    so most triangles must be small. As in a real scene, a large share are back faces of
 *    closed meshes (culled before any pixel), and most PIXELS come from large triangles:
 *    the ground and nearby buildings. The bands are in s_gta_bands below.
 */
#define GTA_BACK_FACE_TRIS    12000 /* ~40% of the submitted triangles: back faces of closed meshes */
#define GTA_TEXTURES          40    /* distinct 128x128 textures in view: street, walls, cars, signs */
#define GTA_DRAWS_PER_TEXTURE 4     /* one "object" = 4 draws sharing a texture: ~240 binds per frame */
#define GTA_BLEND_EVERY       7     /* every 7th draw (not the ground) is blended: ~14% (glass, foliage, signs) */
#define GTA_UV_SCALE          4     /* u8 UVs reach only 2.0; a texture scale of 4 lets one draw span 8 repeats */
#define GTA_TEXELS_PER_UV     (SET_SIZE * GTA_UV_SCALE / 128)   /* texels per step of a u8 UV: 4 */

/* The VRAM map must hold together: checked when compiling. */
_Static_assert(RENDER_FB_OFS + BUF_W * SCR_H * 4 <= TEXT_FB_OFS, "8888 render target overlaps the text screen");
_Static_assert(TEXT_FB_OFS + BUF_W * SCR_H * 4 <= DEPTH_OFS, "text screen overlaps the depth buffer");
_Static_assert(DEPTH_OFS + BUF_W * SCR_H * 2 <= SMALL_TEX_OFS, "depth buffer overlaps the small texture");
_Static_assert(SMALL_TEX_OFS + 32 * 32 <= CLUT_OFS, "small texture overlaps the CLUT");
_Static_assert(CLUT_OFS + 256 * 4 <= POOL_START, "CLUT overlaps the texture pool");
_Static_assert(BIG_TEX_OFS + 256 * 256 <= VRAM_END, "big texture runs past the end of VRAM");

/* ------------------------------------------------------------------ test textures */

enum { BT_NONE, BT_T8_32, BT_T4, BT_T8, BT_5650, BT_8888, BT_DXT1, BT_T8_LINEAR, BT_8888_LINEAR, BT_SET, NUM_BT };

typedef struct {
	const char *label;      /* for the screen and the log */
	int psm, size, swizzled, levels;
	unsigned char *ram;     /* all levels one after another, 64-byte aligned; NULL = not made */
	unsigned bytes;         /* all levels */
} BigTexture;

static BigTexture s_tex[NUM_BT] = {
	[BT_NONE]        = { "none" },
	[BT_T8_32]       = { "T8 32 swz",     GU_PSM_T8,   32,  1, 1 },
	[BT_T4]          = { "T4 256 swz",    GU_PSM_T4,   256, 1, 1 },
	[BT_T8]          = { "T8 256 swz",    GU_PSM_T8,   256, 1, 5 },   /* 256..16: the mip chain of the M rows */
	[BT_5650]        = { "5650 256 swz",  GU_PSM_5650, 256, 1, 1 },
	[BT_8888]        = { "8888 256 swz",  GU_PSM_8888, 256, 1, 1 },
	[BT_DXT1]        = { "DXT1 256",      GU_PSM_DXT1, 256, 0, 1 },   /* DXT cannot be swizzled and has no CLUT */
	[BT_T8_LINEAR]   = { "T8 256 lin",    GU_PSM_T8,   256, 0, 1 },
	[BT_8888_LINEAR] = { "8888 256 lin",  GU_PSM_8888, 256, 0, 1 },
	[BT_SET]         = { "T8 128 swz",    GU_PSM_T8,   SET_SIZE, 1, SET_LEVELS },   /* one of SET_TEXTURES */
};
static const unsigned char *s_set[SET_TEXTURES];   /* the set: s_tex[BT_SET].ram + i * s_tex[BT_SET].bytes */

/* Byte offset of mip level `level` inside a texture's block. */
static unsigned level_offset(const BigTexture *tex, int level)
{
	unsigned ofs = 0;
	int l;
	for (l = 0; l < level; ++l) ofs += texture_bytes(tex->psm, tex->size >> l, tex->size >> l);
	return ofs;
}

static void fill_all_levels(unsigned char *dst, const BigTexture *tex, int seed)
{
	int l;
	for (l = 0; l < tex->levels; ++l)
		fill_texture(dst + level_offset(tex, l), tex->psm, tex->size >> l, tex->size >> l, tex->swizzled, seed + l);
}

/* Makes every texture once per boot (~2.3 MB of main RAM). A failed allocation leaves ram = NULL. */
static void make_textures(void)
{
	int i, t;
	for (t = BT_NONE + 1; t < NUM_BT; ++t) {
		BigTexture *tex = &s_tex[t];
		int copies = t == BT_SET ? SET_TEXTURES : 1;
		if (tex->ram) continue;
		tex->bytes = level_offset(tex, tex->levels);
		tex->ram = (unsigned char *)memalign(64, tex->bytes * copies);
		if (!tex->ram) continue;
		for (i = 0; i < copies; ++i)
			fill_all_levels(tex->ram + i * tex->bytes, tex, t * 7 + i);
		sceKernelDcacheWritebackInvalidateRange(tex->ram, tex->bytes * copies);
	}
	for (i = 0; i < SET_TEXTURES; ++i)
		s_set[i] = s_tex[BT_SET].ram ? s_tex[BT_SET].ram + i * s_tex[BT_SET].bytes : NULL;
}

/* ------------------------------------------------------------------ VRAM texture pool */

unsigned g_big_vram_peak = 0;
int g_big_vram_overflow = 0;
static unsigned s_pool_used = 0;

/*
 * Copies `bytes` from RAM into the pool, 64-byte aligned. Returns the VRAM address, or
 * NULL if it would not fit before VRAM_END (nothing is written then).
 */
const unsigned char *big_pool_copy(const unsigned char *src, unsigned bytes)
{
	unsigned ofs = (POOL_START + s_pool_used + 63) & ~63u;
	unsigned char *dst = (unsigned char *)(VRAM_UNCACHED + ofs);
	if (ofs + bytes > POOL_END) return NULL;
	memcpy(dst, src, bytes);
	s_pool_used = ofs + bytes - POOL_START;
	if (s_pool_used > g_big_vram_peak) g_big_vram_peak = s_pool_used;
	return dst;
}

/* Empties the pool: each test places its own VRAM textures. */
void big_pool_reset(void)
{
	s_pool_used = 0;
}

/* ------------------------------------------------------------------ the tests */

#define LAYERS(tex, cell_px)  .kind = BIG_LAYERS, .texture = (tex), .cell = (cell_px), .span = 1
#define MINIFY(n, near, mip)  .kind = BIG_LAYERS, .texture = BT_T8, .cell = 16, .span = (n), .nearest = (near), .mipmaps = (mip)
#define SWITCH(n)             .kind = BIG_SWITCH, .texture = BT_SET, .cell = 16, .span = 1, .switch_textures = (n)
#define FRAME(mip)            .kind = BIG_FRAME, .texture = BT_SET, .span = 1, .mipmaps = (mip), .depth = 1, .fog = 1

const BigTest g_big_tests[] = {
	/* 1. Texture format: 128 px triangles, 1:1, bilinear, swizzled, texture in RAM */
	{ "Fnone",  "no texture (flat colour)",                LAYERS(BT_NONE, 16) },
	{ "FT8s",   "T8 32x32, 1 KB: fits the texture cache",  LAYERS(BT_T8_32, 16) },
	{ "FT4",    "T4 256x256, 32 KB",                       LAYERS(BT_T4, 16) },
	{ "FT8",    "T8 256x256, 64 KB",                       LAYERS(BT_T8, 16) },
	{ "F5650",  "5650 256x256, 128 KB",                    LAYERS(BT_5650, 16) },
	{ "F8888",  "8888 256x256, 256 KB",                    LAYERS(BT_8888, 16) },
	{ "FDXT1",  "DXT1 256x256, 32 KB, not swizzled",       LAYERS(BT_DXT1, 16) },
	{ "FT8V",   "T8 256x256, 64 KB, in VRAM",              LAYERS(BT_T8, 16), .in_vram = 1 },
	{ "F8888V", "8888 256x256, 256 KB, in VRAM",           LAYERS(BT_8888, 16), .in_vram = 1 },
	/* 2. Swizzle: the same textures stored linearly (compare with FT8 and F8888) */
	{ "WT8L",   "T8 256x256 linear (FT8 is swizzled)",     LAYERS(BT_T8_LINEAR, 16) },
	{ "W8888L", "8888 256x256 linear (F8888 is swizzled)", LAYERS(BT_8888_LINEAR, 16) },
	/* 3. Minification: T8 256x256 in RAM, 128 px triangles, 1/2/4/8 texels per pixel */
	{ "M1n",    "1 texel/px, nearest, no mips",            MINIFY(1, 1, 0) },
	{ "M1b",    "1 texel/px, bilinear, no mips",           MINIFY(1, 0, 0) },
	{ "M1nm",   "1 texel/px, nearest, mipmapped",          MINIFY(1, 1, 1) },
	{ "M1bm",   "1 texel/px, bilinear, mipmapped",         MINIFY(1, 0, 1) },
	{ "M2n",    "2 texels/px, nearest, no mips",           MINIFY(2, 1, 0) },
	{ "M2b",    "2 texels/px, bilinear, no mips",          MINIFY(2, 0, 0) },
	{ "M2nm",   "2 texels/px, nearest, mipmapped",         MINIFY(2, 1, 1) },
	{ "M2bm",   "2 texels/px, bilinear, mipmapped",        MINIFY(2, 0, 1) },
	{ "M4n",    "4 texels/px, nearest, no mips",           MINIFY(4, 1, 0) },
	{ "M4b",    "4 texels/px, bilinear, no mips",          MINIFY(4, 0, 0) },
	{ "M4nm",   "4 texels/px, nearest, mipmapped",         MINIFY(4, 1, 1) },
	{ "M4bm",   "4 texels/px, bilinear, mipmapped",        MINIFY(4, 0, 1) },
	{ "M8n",    "8 texels/px, nearest, no mips",           MINIFY(8, 1, 0) },
	{ "M8b",    "8 texels/px, bilinear, no mips",          MINIFY(8, 0, 0) },
	{ "M8nm",   "8 texels/px, nearest, mipmapped",         MINIFY(8, 1, 1) },
	{ "M8bm",   "8 texels/px, bilinear, mipmapped",        MINIFY(8, 0, 1) },
	/* 4. Triangle size: T8 256x256 in RAM 1:1 bilinear, then the same with no texture */
	{ "S32",    "32 px triangles, T8 256",                 LAYERS(BT_T8, 8) },
	{ "S128",   "128 px triangles, T8 256",                LAYERS(BT_T8, 16) },
	{ "S512",   "512 px triangles, T8 256",                LAYERS(BT_T8, 32) },
	{ "S2048",  "2048 px triangles, T8 256",               LAYERS(BT_T8, 64) },
	{ "S32f",   "32 px triangles, no texture",             LAYERS(BT_NONE, 8) },
	{ "S128f",  "128 px triangles, no texture",            LAYERS(BT_NONE, 16) },
	{ "S512f",  "512 px triangles, no texture",            LAYERS(BT_NONE, 32) },
	{ "S2048f", "2048 px triangles, no texture",           LAYERS(BT_NONE, 64) },
	/* 5. Texture switching: T8 128x128 swizzled in RAM, 32 triangles per draw */
	{ "X1",     "one texture, bound once",                 SWITCH(0) },
	{ "X1r",    "one texture, rebound before every draw",  SWITCH(1) },
	{ "X8",     "8 textures in turn, one per draw",        SWITCH(8) },
	{ "X64",    "64 textures in turn, one per draw",       SWITCH(64) },
	/* 6. State costs on FT8 (T8 256x256 in RAM, 1:1, bilinear, 128 px triangles) */
	{ "Cblend", "FT8 + 50% blending",                      LAYERS(BT_T8, 16), .blend = 1 },
	{ "Cdepth", "FT8 + depth test and write",              LAYERS(BT_T8, 16), .depth = 1 },
	{ "Cfog",   "FT8 + fog",                               LAYERS(BT_T8, 16), .fog = 1 },
	{ "C8888",  "FT8 on an 8888 render target",            LAYERS(BT_T8, 16), .fb_8888 = 1 },
	/* 7. The GTA-like frame (see s_gta_bands) */
	{ "GTA",      "GTA-like frame, textures in RAM",            FRAME(1) },
	{ "GTAvram",  "GTA-like frame, textures in VRAM if they fit", FRAME(1), .in_vram = 1 },
	{ "GTAnomip", "GTA-like frame, no mipmaps",                 FRAME(0) },
};
const int g_num_big_tests = (int)(sizeof(g_big_tests) / sizeof(g_big_tests[0]));

BigResult g_big_results[sizeof(g_big_tests) / sizeof(g_big_tests[0])];

const char *big_texture_label(const BigTest *t)
{
	return s_tex[t->texture].label;
}

const char *big_texture_place(const BigTest *t)
{
	if (t->texture == BT_NONE) return "-";
	if (t->kind == BIG_FRAME && t->in_vram) return "VRAM+RAM";
	return t->in_vram ? "VRAM" : "RAM";
}

double big_best(const double *v)
{
	double best = 0;
	int i;
	for (i = 0; i < RUNS; ++i)
		if (v[i] > best) best = v[i];
	return best;
}

double big_median(const double *v)
{
	double s[RUNS], swap;
	int i, j;
	memcpy(s, v, sizeof(s));
	for (i = 1; i < RUNS; ++i)
		for (j = i; j > 0 && s[j - 1] > s[j]; --j) { swap = s[j]; s[j] = s[j - 1]; s[j - 1] = swap; }
	return s[RUNS / 2];
}

/* ------------------------------------------------------------------ the CALL list */

static unsigned int __attribute__((aligned(16))) s_list[LIST_WORDS];
unsigned g_big_list_peak = 0;

/* Ends the list. Returns 0 if it came close to the end of s_list (it never should). */
static int finish_list(void)
{
	int used = sceGuCheckList();   /* bytes written since sceGuStart */
	sceGuFinish();
	if ((unsigned)used > g_big_list_peak) g_big_list_peak = (unsigned)used;
	return used + 1024 <= (int)sizeof(s_list);
}

/* ------------------------------------------------------------------ render state */

static void bind_levels(const unsigned char *tex, const BigTexture *info, int levels)
{
	int l;
	for (l = 0; l < levels; ++l) {
		int size = info->size >> l;
		sceGuTexImage(l, size, size, size, tex + level_offset(info, l));
	}
}

static void set_texture_state(const BigTest *t, const unsigned char *tex)
{
	const BigTexture *info = &s_tex[t->texture];
	int levels = t->mipmaps ? info->levels : 1;
	sceGuEnable(GU_TEXTURE_2D);
	sceGuTexMode(info->psm, levels - 1, 0, info->swizzled);
	if (info->psm == GU_PSM_T4 || info->psm == GU_PSM_T8) {
		sceGuClutMode(GU_PSM_8888, 0, 0xFF, 0);
		sceGuClutLoad(256 / 8, (void *)(VRAM_UNCACHED + CLUT_OFS));
	}
	if (tex) bind_levels(tex, info, levels);
	sceGuTexLevelMode(GU_TEXTURE_AUTO, 0.0f);
	sceGuTexFunc(GU_TFX_MODULATE, GU_TCC_RGB);
	if (t->nearest)
		sceGuTexFilter(t->mipmaps ? GU_NEAREST_MIPMAP_NEAREST : GU_NEAREST, GU_NEAREST);
	else
		sceGuTexFilter(t->mipmaps ? GU_LINEAR_MIPMAP_NEAREST : GU_LINEAR, GU_LINEAR);
	sceGuTexWrap(GU_REPEAT, GU_REPEAT);
	sceGuTexScale(t->kind == BIG_FRAME ? (float)GTA_UV_SCALE : 1.0f, t->kind == BIG_FRAME ? (float)GTA_UV_SCALE : 1.0f);
	sceGuTexOffset(0.0f, 0.0f);
}

/*
 * Everything apply_state() does for an untextured test: targets, viewport, culling with the
 * calibrated front face, depth, identity matrices, clear. Shared with texformats.c.
 */
void big_base_state(int fb_8888, int depth)
{
	Test base;
	memset(&base, 0, sizeof(base));
	base.fb_8888 = fb_8888;
	base.depth = depth;
	apply_state(&base, g_visible_face);
}

/*
 * big_base_state(), then this suite's texture, blending and fog. `tex` is the texture bound for the whole
 * pass, or NULL when the list binds its own.
 */
static void apply_big_state(const void *test, const unsigned char *tex)
{
	const BigTest *t = (const BigTest *)test;
	big_base_state(t->fb_8888, t->depth);

	sceGuStart(GU_DIRECT, g_setup_list);
	sceGuColor(0xFFFFFFFF);   /* white: MODULATE shows the texels unchanged */
	if (t->texture != BT_NONE) set_texture_state(t, tex);
	sceGuBlendFunc(GU_ADD, GU_FIX, GU_FIX, BLEND_HALF, BLEND_HALF);
	if (t->blend) sceGuEnable(GU_BLEND);
	if (t->fog) {
		sceGuEnable(GU_FOG);
		sceGuFog(-1.0f, 1.0f, FOG_COLOUR);
	}
	sceGuFinish();
	sceGuSync(0, 0);
}

/* Undoes what apply_state() does not reset, so the other suites start from their usual state. */
static void reset_big_state(void)
{
	sceGuStart(GU_DIRECT, g_setup_list);
	sceGuDisable(GU_FOG);
	sceGuDisable(GU_BLEND);
	sceGuTexLevelMode(GU_TEXTURE_AUTO, 0.0f);
	sceGuTexScale(1.0f, 1.0f);
	sceGuFinish();
	sceGuSync(0, 0);
}

/* ------------------------------------------------------------------ layer and switching passes */

/*
 * Builds the 448x256 grid in g_ram_mesh (horizontal strips, or vertical strips for the
 * X layout) with float UVs at `span` texels per pixel of a tex_size-texel texture, and bakes
 * `layers` copies of it into the CALL list. before_draw (may be NULL) adds commands before
 * every draw: a texture bind, a palette change, ... Shared with texformats.c.
 */
const char *big_bake_grid(int cell, int span, int tex_size, int vertical, int layers,
	BigDrawHook before_draw, const void *ctx, BigResult *r)
{
	int rows = BIG_AREA_H / cell, cols = BIG_AREA_W / cell;
	unsigned need = (unsigned)(vertical ? cols * 2 * (rows + 1) : rows * 2 * (cols + 1)) * UV_VERTEX_BYTES;
	unsigned bytes;
	int strips, vps, layer, s, draw = 0;

	if (need > RAM_MESH_BYTES) return "mesh too big";
	bytes = build_uv_grid(g_ram_mesh, BIG_AREA_X, BIG_AREA_Y, BIG_AREA_W, BIG_AREA_H, cell, (float)span, tex_size,
		vertical, &strips, &vps);
	sceKernelDcacheWritebackInvalidateRange(g_ram_mesh, bytes);
	sceGuStart(GU_CALL, s_list);
	for (layer = 0; layer < layers; ++layer)
		for (s = 0; s < strips; ++s, ++draw) {
			if (before_draw) before_draw(draw, ctx);
			sceGuDrawArray(GU_TRIANGLE_STRIP, UV_VTYPE, vps, 0, g_ram_mesh + (unsigned)s * vps * UV_VERTEX_BYTES);
		}
	if (!finish_list()) return "list full";
	r->layers_per_pass = layers;
	r->draws_per_pass = draw;
	r->tris_per_pass = draw * (vps - 2);
	return NULL;
}

/* One layer of the rectangle, horizontal strips. */
static const char *bake_layers(const BigTest *t, BigResult *r)
{
	int tex_size = t->texture == BT_NONE ? 256 : s_tex[t->texture].size;
	return big_bake_grid(t->cell, t->span, tex_size, 0, 1, NULL, NULL, r);
}

static void bind_next_set_texture(int draw, const void *ctx)
{
	const BigTest *t = (const BigTest *)ctx;
	sceGuTexImage(0, SET_SIZE, SET_SIZE, SET_SIZE, s_set[draw % t->switch_textures]);
}

/*
 * SWITCH_LAYERS layers of vertical strips: 28 strips of 16 cells (32 triangles) per layer,
 * one draw each. Before every draw the list binds the next texture of the set, unless
 * switch_textures = 0 (one texture, bound once by apply_big_state).
 */
static const char *bake_switch(const BigTest *t, BigResult *r)
{
	return big_bake_grid(t->cell, 1, SET_SIZE, 1, SWITCH_LAYERS,
		t->switch_textures > 0 ? bind_next_set_texture : NULL, t, r);
}

/* ------------------------------------------------------------------ the GTA-like frame */

typedef struct {
	int cell_w, cell_h;         /* px; triangles are cell_w * cell_h / 2 px */
	int cells_per_draw;         /* one draw = one horizontal strip of this many cells */
	float overdraw;             /* screen areas of pixels drawn by this band */
	int texels_per_px;          /* texture density: distant surfaces are minified */
	short z;                    /* s16 position z: larger = nearer the camera */
	int can_blend;              /* may hold some of the blended draws */
	int back_facing;            /* wound the other way: culled before any pixel */
} GtaBand;

static const GtaBand s_gta_bands[] = {
	/* cell    cells overdraw texels  z       blend back */
	{ 60, 68,  8,    1.00f,   1,     -26000, 0,    0 },   /* ground: road and pavement, 8x4 cells of 2040 px cover the screen once */
	{ 16, 16,  16,   0.50f,   1,      20000, 1,    0 },   /* near: walls, cars, people; 128 px triangles at about 1:1 */
	{  8,  8,  16,   0.50f,   2,      10000, 1,    0 },   /* mid: buildings across the street; 32 px, 2:1 */
	{  4,  4,  16,   0.35f,   4,          0, 1,    0 },   /* far: the next block; 8 px, 4:1 */
	{  2,  2,  16,   0.15f,   8,     -10000, 1,    0 },   /* distant: skyline and low-detail models; 2 px, 8:1 */
	{  8,  8,  16,   0.00f,   2,      10000, 0,    1 },   /* back faces of the closed meshes above */
};
#define GTA_NUM_BANDS ((int)(sizeof(s_gta_bands) / sizeof(s_gta_bands[0])))
#define GTA_MAX_DRAWS 1024

typedef struct {
	const unsigned char *verts;
	int count;
	int texture;
	int blended;
} GtaDraw;

static GtaDraw s_gta_draws[GTA_MAX_DRAWS];
int g_big_gta_vram_textures = 0;

static int band_draws(const GtaBand *b)
{
	if (b->back_facing) return GTA_BACK_FACE_TRIS / (2 * b->cells_per_draw);
	return (int)(b->overdraw * SCR_W * SCR_H / (float)(b->cell_w * b->cell_h * b->cells_per_draw) + 0.5f);
}

/* Where draw j of a band goes: rows of the screen in turn, spread across x. */
static void band_position(const GtaBand *b, int j, int *x, int *y)
{
	int strip_w = b->cell_w * b->cells_per_draw;
	*y = (j % (SCR_H / b->cell_h)) * b->cell_h;
	*x = strip_w >= SCR_W ? 0 : (j * 53) % (SCR_W - strip_w + 1);
}

/* SPP 10B vertex: u8 u,v + 5551 colour (white, opaque) + s16 x,y,z. */
static unsigned char *write_spp_vertex(unsigned char *p, float x, float y, short z, int u, int v)
{
	short *pos = (short *)(p + 4);
	p[0] = (unsigned char)u;
	p[1] = (unsigned char)v;
	*(unsigned short *)(p + 2) = 0xFFFF;
	pos[0] = screen_x_to_s16(x);
	pos[1] = screen_y_to_s16(y);
	pos[2] = z;
	return p + 10;
}

/* One draw of a band at (x,y). Back-facing strips list the bottom vertex first: reversed winding. */
static unsigned char *write_band_strip(unsigned char *p, const GtaBand *b, int x, int y)
{
	int u_step = b->cell_w * b->texels_per_px / GTA_TEXELS_PER_UV;
	int v_bottom = b->cell_h * b->texels_per_px / GTA_TEXELS_PER_UV;
	float top = (float)y, bottom = (float)(y + b->cell_h);
	int i;
	for (i = 0; i <= b->cells_per_draw; ++i) {
		float px = (float)(x + i * b->cell_w);
		if (b->back_facing) {
			p = write_spp_vertex(p, px, bottom, b->z, i * u_step, v_bottom);
			p = write_spp_vertex(p, px, top, b->z, i * u_step, 0);
		} else {
			p = write_spp_vertex(p, px, top, b->z, i * u_step, 0);
			p = write_spp_vertex(p, px, bottom, b->z, i * u_step, v_bottom);
		}
	}
	return p;
}

/* The textures of the frame: in RAM, or as many as fit in the VRAM pool, the rest in RAM. */
static void place_gta_textures(const BigTest *t, const unsigned char **out)
{
	int i, in_vram = 0, vram_full = !t->in_vram;
	for (i = 0; i < GTA_TEXTURES; ++i) {
		const unsigned char *v = vram_full ? NULL : big_pool_copy(s_set[i], s_tex[BT_SET].bytes);
		out[i] = v ? v : s_set[i];
		if (v) ++in_vram;
		else vram_full = 1;
	}
	if (t->in_vram) g_big_gta_vram_textures = in_vram;
}

/*
 * Builds the frame's vertices and bakes it: opaque draws in band order (ground first),
 * then the blended draws with depth writes off, as an engine draws transparent things
 * last. A texture is bound when it changes: one "object" = GTA_DRAWS_PER_TEXTURE draws.
 */
static const char *bake_gta_frame(const BigTest *t, const unsigned char *const *textures, BigResult *r)
{
	const int levels = t->mipmaps ? SET_LEVELS : 1;
	unsigned char *p = g_ram_mesh;
	unsigned need = 0;
	int b, j, n = 0, visible = 0, total = 0, tris = 0, pass, i, bound = -1;
	double px = 0;

	for (b = 0; b < GTA_NUM_BANDS; ++b) {
		total += band_draws(&s_gta_bands[b]);
		need += (unsigned)band_draws(&s_gta_bands[b]) * 2 * (s_gta_bands[b].cells_per_draw + 1) * 10;
	}
	if (total > GTA_MAX_DRAWS || need > RAM_MESH_BYTES) return "frame too big";

	for (b = 0; b < GTA_NUM_BANDS; ++b) {
		const GtaBand *band = &s_gta_bands[b];
		for (j = 0; j < band_draws(band); ++j, ++n) {
			GtaDraw *d = &s_gta_draws[n];
			int x, y;
			band_position(band, j, &x, &y);
			d->verts = p;
			d->count = 2 * (band->cells_per_draw + 1);
			d->texture = (n / GTA_DRAWS_PER_TEXTURE) % GTA_TEXTURES;
			d->blended = band->can_blend && (visible++ % GTA_BLEND_EVERY == GTA_BLEND_EVERY / 2);
			p = write_band_strip(p, band, x, y);
			tris += 2 * band->cells_per_draw;
			if (!band->back_facing) px += (double)band->cells_per_draw * band->cell_w * band->cell_h;
		}
	}
	sceKernelDcacheWritebackInvalidateRange(g_ram_mesh, (unsigned)(p - g_ram_mesh));

	sceGuStart(GU_CALL, s_list);
	for (pass = 0; pass < 2; ++pass) {
		if (pass == 1) {
			sceGuEnable(GU_BLEND);
			sceGuDepthMask(GU_TRUE);    /* GU_TRUE = depth writes OFF */
		}
		for (i = 0; i < n; ++i) {
			const GtaDraw *d = &s_gta_draws[i];
			if (d->blended != pass) continue;
			if (d->texture != bound) {
				bind_levels(textures[d->texture], &s_tex[BT_SET], levels);
				bound = d->texture;
			}
			sceGuDrawArray(GU_TRIANGLE_STRIP, g_formats[FMT_SPP10].vtype, d->count, 0, d->verts);
		}
	}
	sceGuDepthMask(GU_FALSE);
	sceGuDisable(GU_BLEND);
	if (!finish_list()) return "list full";
	r->layers_per_pass = 1;
	r->draws_per_pass = n;
	r->tris_per_pass = tris;
	r->px_per_pass = px;
	return NULL;
}

/* ------------------------------------------------------------------ running a test */

/*
 * Puts the test's textures in place and bakes its pass. *pass_texture = the texture to
 * bind for the whole pass (NULL when the list binds its own). Returns why the test cannot
 * run, or NULL.
 */
static const char *prepare_big_test(const BigTest *t, BigResult *r, const unsigned char **pass_texture)
{
	static const unsigned char *gta_textures[GTA_TEXTURES];
	const BigTexture *info = &s_tex[t->texture];

	*pass_texture = NULL;
	big_pool_reset();
	if (t->texture != BT_NONE && !info->ram) return "no RAM for the texture";
	if (t->kind == BIG_SWITCH) {
		*pass_texture = s_set[0];
		return bake_switch(t, r);
	}
	if (t->kind == BIG_FRAME) {
		place_gta_textures(t, gta_textures);
		return bake_gta_frame(t, gta_textures, r);
	}
	if (t->texture != BT_NONE) {
		*pass_texture = t->in_vram ? big_pool_copy(info->ram, info->bytes) : info->ram;
		if (!*pass_texture) {
			g_big_vram_overflow = 1;
			return "no VRAM";
		}
	}
	return bake_layers(t, r);
}

/* Passes per timed run, from the time of one pass, so that a run lasts ~TARGET_RUN_US. */
static int passes_for(SceInt64 pass_us)
{
	SceInt64 n = pass_us > 0 ? (TARGET_RUN_US + pass_us - 1) / pass_us : MAX_PASSES;
	if (n > MAX_PASSES) n = MAX_PASSES;
	if (n < 1) n = 1;
	return (int)n;
}

/*
 * The measurement, shared with texformats.c. The pass is already baked. apply() sets the
 * render state and clears the target; it runs before the warm-up and before every run.
 * Then: one warm-up pass, a CALIBRATION_PASSES-pass run to choose the passes per run, RUNS
 * timed runs, the coverage probe, and the picture on screen for SHOW_FRAMES frames.
 * count_covered = 1: pixels per pass = covered pixels x layers; 0: the caller already set
 * px_per_pass (the GTA-like frame counts its triangles' pixels).
 */
void big_measure(BigResult *r, BigStateFn apply, const void *test, const unsigned char *tex, int fb_8888,
	int count_covered)
{
	big_measure_ex(r, apply, test, tex, fb_8888, count_covered, SHOW_FRAMES);
}

/* big_measure() with the picture shown for show_frames frames (portgeom.c shows it shorter). */
void big_measure_ex(BigResult *r, BigStateFn apply, const void *test, const unsigned char *tex, int fb_8888,
	int count_covered, int show_frames)
{
	SceInt64 us[RUNS];
	int k;

	apply(test, tex);
	timed_run_list(s_list, 1);   /* warm-up */
	r->passes = passes_for(timed_run_list(s_list, CALIBRATION_PASSES) / CALIBRATION_PASSES);
	for (k = 0; k < RUNS; ++k) {
		apply(test, tex);
		us[k] = timed_run_list(s_list, r->passes);
	}

	r->coverage = coverage(fb_8888);
	if (count_covered)
		r->px_per_pass = r->coverage / 100.0 * SCR_W * SCR_H * r->layers_per_pass;
	for (k = 0; k < RUNS; ++k) {
		r->ms[k] = (double)us[k] / 1000.0;
		r->mtris[k] = us[k] > 0 ? (double)r->tris_per_pass * r->passes / (double)us[k] : 0.0;
		r->mpix[k] = us[k] > 0 ? r->px_per_pass * r->passes / (double)us[k] : 0.0;
	}
	show_render_target(fb_8888, show_frames);
}

/* Bake your own pass into the shared CALL list (portgeom.c): begin, sceGu* commands, end. */
void big_list_begin(void)
{
	sceGuStart(GU_CALL, s_list);
}

/* Ends the list started by big_list_begin(). Returns "list full" if it came close to the end. */
const char *big_list_end(void)
{
	return finish_list() ? NULL : "list full";
}

/* Runs the shared CALL list `passes` times; returns microseconds until the GE has finished. */
SceInt64 big_run_list(int passes)
{
	return timed_run_list(s_list, passes);
}

static void run_big_test(int i)
{
	const BigTest *t = &g_big_tests[i];
	BigResult *r = &g_big_results[i];
	const unsigned char *tex;
	char status[64];

	snprintf(status, sizeof(status), "running %s (%d/%d)...", t->id, i + 1, g_num_big_tests);
	print_big_scenes(i, status);
	memset(r, 0, sizeof(*r));
	r->coverage_expected = t->kind == BIG_FRAME ? 100.0f : BIG_AREA_COVERAGE;
	r->skip_reason = prepare_big_test(t, r, &tex);
	if (r->skip_reason) return;
	big_measure(r, apply_big_state, t, tex, t->fb_8888, t->kind != BIG_FRAME);
}

/* Runs the whole suite. The caller prints and logs the results. */
void run_big_scenes(void)
{
	int i;
	memset(g_big_results, 0, sizeof(g_big_results));
	g_big_vram_peak = 0;
	g_big_vram_overflow = 0;
	g_big_gta_vram_textures = 0;
	g_big_list_peak = 0;
	pspDebugScreenClear();
	set_clock(0);
	print_big_scenes(0, "making textures...");
	make_textures();
	calibrate_face();
	for (i = 0; i < g_num_big_tests && !g_exit; ++i)
		run_big_test(i);
	reset_big_state();
	make_big_texture();   /* the pool overwrote the main table's 256x256 texture in VRAM */
	set_clock(0);
}
