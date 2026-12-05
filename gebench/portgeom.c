/*
 * Port geometry: what people porting games need to know about drawing models, UI and
 * particles, and what the CPU pays to build a frame.
 *
 * Why: in a port the CPU is usually the limit (a GTA-like frame costs only 3.7 ms of GE
 * time), and the questions are practical:
 *  - is non-indexed drawing faster? The only data point so far is main-table test G: u16
 *    indexed strips ran at 7.9 against 15.7 M triangles/s for plain strips (I rows);
 *  - is switching textures without a TFLUSH a real trick, or does it draw stale texels?
 *    (FL rows read the frame back and compare it with a reference);
 *  - sprites, 2-triangle strips or triangle lists for 2D, UI and particles? (P, Q, L rows);
 *  - what alpha test costs for foliage and cut-outs (A rows);
 *  - how many microseconds the CPU spends per sceGu call when building a list (U rows);
 *  - does the b6 cost model change with vertices in RAM (R rows);
 *  - what happens to triangles past the 4096 guard band or across the near plane (G, N rows);
 *  - stencil and untextured fog (Y rows).
 *
 * GE rows reuse the big-scene machinery (bigscene.c): the shared CALL list, adaptive
 * passes per run, best and median of 3, the coverage probe and the VRAM pool. The picture
 * of each row is shown for SHOW_FRAMES only, to keep ~100 rows within ~90 s.
 * The U rows time the CPU alone: they build a list with sceGuStart/sceGuFinish and never
 * send it to the GE.
 */
#include <pspkernel.h>
#include <pspdebug.h>
#include <pspgu.h>
#include <pspgum.h>
#include <malloc.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "gebench.h"

#define SHOW_FRAMES      5          /* each row's picture for 1/12 s */
#define RAM_MESH_BYTES   (VRAM_END - MESH_OFS)   /* size of g_ram_mesh */
#define UV_VTYPE         (GU_TEXTURE_32BITF | GU_VERTEX_16BIT | GU_TRANSFORM_3D)
#define BLEND_HALF       0x808080
#define FOG_COLOUR       0xFF707070
#define CPU_RUNS         RUNS

/* Raw GE commands, as in texformats.c. */
#define GE_CMD_TBP0      0xA0
#define GE_CMD_TBW0      0xA8
#define GE_CMD_TSIZE0    0xB8
#define GE_CMD_TFLUSH    0xCB

enum { IX_STRIP, IX_LIST, IX_LIST16, IX_LIST8, IX_STRIP16 };      /* index rows */
enum { FL_SAME, FL_SIZE, FL_REUSE, FL_TIMED };                    /* flush rows */
enum { SP_SPRITES, SP_STRIP, SP_LIST };                           /* sprite rows */
enum {                                                            /* CPU rows */
	CPU_DRAW, CPU_MATRIX, CPU_MATRIX_UPLOAD, CPU_TEXIMAGE, CPU_TEXMODE, CPU_CLUTLOAD,
	CPU_ENABLE, CPU_COLOR, CPU_CALL, CPU_OBJECT, CPU_OBJECT_PACKET
};
enum { COST_PLAIN, COST_LIGHT, COST_SKIN, COST_MORPH };           /* cost rows */
enum { GD_SCREEN, GD_FAR, GD_SMALL, GD_NEAR, GD_NEAR_IN };        /* guard-band rows */

/* ------------------------------------------------------------------ the tests */

#define IX(v, fmt, size, vram)  .group = PG_INDEX, .kind = (v), .format = (fmt), .cell = (size), .in_vram = (vram)
#define SPRITE(k, size, thr)    .group = PG_SPRITE, .kind = (k), .cell = (size), .through = (thr)
#define CPU(k)                  .group = PG_CPU, .kind = (k)

const PortTest g_port_tests[] = {
	/* 1. Indices: one row of quads per draw; S strip, L list, I u16-indexed list, B u8-indexed list,
	 *    J u16-indexed strip; 6 = s16 position (6 B), D = SPP (10 B, T8 32x32 texture);
	 *    2 = 2 px triangles (120 x 64 quads), 32 = 32 px triangles (56 x 32 quads); R = RAM, V = VRAM */
	{ "S6-2R",  "strips, 6 B, 2 px, RAM",          "strip",        IX(IX_STRIP,   FMT_S16,   2, 0) },
	{ "L6-2R",  "triangle list, 6 B, 2 px, RAM",   "list",         IX(IX_LIST,    FMT_S16,   2, 0) },
	{ "I6-2R",  "u16 indexed list, 6 B, 2 px, RAM","list idx16",   IX(IX_LIST16,  FMT_S16,   2, 0) },
	{ "B6-2R",  "u8 indexed list, 6 B, 2 px, RAM", "list idx8",    IX(IX_LIST8,   FMT_S16,   2, 0) },
	{ "J6-2R",  "u16 indexed strips, 6 B, 2 px",   "strip idx16",  IX(IX_STRIP16, FMT_S16,   2, 0) },
	{ "S6-2V",  "strips, 6 B, 2 px, VRAM",         "strip",        IX(IX_STRIP,   FMT_S16,   2, 1) },
	{ "L6-2V",  "triangle list, 6 B, 2 px, VRAM",  "list",         IX(IX_LIST,    FMT_S16,   2, 1) },
	{ "I6-2V",  "u16 indexed list, 6 B, 2 px, VRAM","list idx16",  IX(IX_LIST16,  FMT_S16,   2, 1) },
	{ "B6-2V",  "u8 indexed list, 6 B, 2 px, VRAM","list idx8",    IX(IX_LIST8,   FMT_S16,   2, 1) },
	{ "J6-2V",  "u16 indexed strips, 6 B, 2 px, V","strip idx16",  IX(IX_STRIP16, FMT_S16,   2, 1) },
	{ "SD-2R",  "strips, SPP 10 B, 2 px, RAM",     "strip",        IX(IX_STRIP,   FMT_SPP10, 2, 0) },
	{ "LD-2R",  "triangle list, SPP, 2 px, RAM",   "list",         IX(IX_LIST,    FMT_SPP10, 2, 0) },
	{ "ID-2R",  "u16 indexed list, SPP, 2 px, RAM","list idx16",   IX(IX_LIST16,  FMT_SPP10, 2, 0) },
	{ "BD-2R",  "u8 indexed list, SPP, 2 px, RAM", "list idx8",    IX(IX_LIST8,   FMT_SPP10, 2, 0) },
	{ "JD-2R",  "u16 indexed strips, SPP, 2 px",   "strip idx16",  IX(IX_STRIP16, FMT_SPP10, 2, 0) },
	{ "SD-2V",  "strips, SPP, 2 px, VRAM",         "strip",        IX(IX_STRIP,   FMT_SPP10, 2, 1) },
	{ "LD-2V",  "triangle list, SPP, 2 px, VRAM",  "list",         IX(IX_LIST,    FMT_SPP10, 2, 1) },
	{ "ID-2V",  "u16 indexed list, SPP, 2 px, V",  "list idx16",   IX(IX_LIST16,  FMT_SPP10, 2, 1) },
	{ "BD-2V",  "u8 indexed list, SPP, 2 px, V",   "list idx8",    IX(IX_LIST8,   FMT_SPP10, 2, 1) },
	{ "JD-2V",  "u16 indexed strips, SPP, 2 px, V","strip idx16",  IX(IX_STRIP16, FMT_SPP10, 2, 1) },
	{ "S6-32R", "strips, 6 B, 32 px, RAM",         "strip",        IX(IX_STRIP,   FMT_S16,   8, 0) },
	{ "L6-32R", "triangle list, 6 B, 32 px, RAM",  "list",         IX(IX_LIST,    FMT_S16,   8, 0) },
	{ "I6-32R", "u16 indexed list, 6 B, 32 px",    "list idx16",   IX(IX_LIST16,  FMT_S16,   8, 0) },
	{ "B6-32R", "u8 indexed list, 6 B, 32 px",     "list idx8",    IX(IX_LIST8,   FMT_S16,   8, 0) },
	{ "J6-32R", "u16 indexed strips, 6 B, 32 px",  "strip idx16",  IX(IX_STRIP16, FMT_S16,   8, 0) },
	{ "S6-32V", "strips, 6 B, 32 px, VRAM",        "strip",        IX(IX_STRIP,   FMT_S16,   8, 1) },
	{ "L6-32V", "triangle list, 6 B, 32 px, VRAM", "list",         IX(IX_LIST,    FMT_S16,   8, 1) },
	{ "I6-32V", "u16 indexed list, 6 B, 32 px, V", "list idx16",   IX(IX_LIST16,  FMT_S16,   8, 1) },
	{ "B6-32V", "u8 indexed list, 6 B, 32 px, V",  "list idx8",    IX(IX_LIST8,   FMT_S16,   8, 1) },
	{ "J6-32V", "u16 indexed strips, 6 B, 32 px V","strip idx16",  IX(IX_STRIP16, FMT_S16,   8, 1) },
	{ "SD-32R", "strips, SPP, 32 px, RAM",         "strip",        IX(IX_STRIP,   FMT_SPP10, 8, 0) },
	{ "LD-32R", "triangle list, SPP, 32 px, RAM",  "list",         IX(IX_LIST,    FMT_SPP10, 8, 0) },
	{ "ID-32R", "u16 indexed list, SPP, 32 px",    "list idx16",   IX(IX_LIST16,  FMT_SPP10, 8, 0) },
	{ "BD-32R", "u8 indexed list, SPP, 32 px",     "list idx8",    IX(IX_LIST8,   FMT_SPP10, 8, 0) },
	{ "JD-32R", "u16 indexed strips, SPP, 32 px",  "strip idx16",  IX(IX_STRIP16, FMT_SPP10, 8, 0) },
	{ "SD-32V", "strips, SPP, 32 px, VRAM",        "strip",        IX(IX_STRIP,   FMT_SPP10, 8, 1) },
	{ "LD-32V", "triangle list, SPP, 32 px, VRAM", "list",         IX(IX_LIST,    FMT_SPP10, 8, 1) },
	{ "ID-32V", "u16 indexed list, SPP, 32 px, V", "list idx16",   IX(IX_LIST16,  FMT_SPP10, 8, 1) },
	{ "BD-32V", "u8 indexed list, SPP, 32 px, V",  "list idx8",    IX(IX_LIST8,   FMT_SPP10, 8, 1) },
	{ "JD-32V", "u16 indexed strips, SPP, 32 px V","strip idx16",  IX(IX_STRIP16, FMT_SPP10, 8, 1) },
	/* 2. Texture switch without TFLUSH: is the picture right? (T8 64x64 textures in RAM) */
	{ "FLsame", "switch to B, same size, no TFLUSH",    "TBP/TBW, no flush",       .group = PG_FLUSH, .kind = FL_SAME },
	{ "FLsize", "switch to B 32x32, no TFLUSH",         "TBP/TBW/TSIZE, no flush", .group = PG_FLUSH, .kind = FL_SIZE },
	{ "FLreus", "new data at the cached address",       "same TBP, no flush",      .group = PG_FLUSH, .kind = FL_REUSE },
	{ "FTfl",   "8 textures 64x64 in turn, TFLUSH",     "raw bind + TFLUSH",       .group = PG_FLUSH, .kind = FL_TIMED, .flush = 1 },
	{ "FTnof",  "8 textures 64x64 in turn, no TFLUSH",  "raw bind, no flush",      .group = PG_FLUSH, .kind = FL_TIMED, .may_be_stale = 1 },
	/* 3. Sprites for 2D/UI/particles: T8 32x32 per rect, blended; t = through mode, d = 3D;
	 *    P GU_SPRITES (2 vertices per rect), Q one 2-triangle strip per rect, L triangle list */
	{ "Pt8",    "GU_SPRITES 8x8, through",              "sprites 2D",   SPRITE(SP_SPRITES, 8, 1) },
	{ "Qt8",    "strip per rect 8x8, through",          "strips 2D",    SPRITE(SP_STRIP, 8, 1) },
	{ "Lt8",    "triangle list 8x8, through",           "list 2D",      SPRITE(SP_LIST, 8, 1) },
	{ "Pt16",   "GU_SPRITES 16x16, through",            "sprites 2D",   SPRITE(SP_SPRITES, 16, 1) },
	{ "Qt16",   "strip per rect 16x16, through",        "strips 2D",    SPRITE(SP_STRIP, 16, 1) },
	{ "Lt16",   "triangle list 16x16, through",         "list 2D",      SPRITE(SP_LIST, 16, 1) },
	{ "Pt64",   "GU_SPRITES 64x64, through",            "sprites 2D",   SPRITE(SP_SPRITES, 64, 1) },
	{ "Qt64",   "strip per rect 64x64, through",        "strips 2D",    SPRITE(SP_STRIP, 64, 1) },
	{ "Lt64",   "triangle list 64x64, through",         "list 2D",      SPRITE(SP_LIST, 64, 1) },
	{ "Pd8",    "GU_SPRITES 8x8, 3D transform",         "sprites 3D",   SPRITE(SP_SPRITES, 8, 0) },
	{ "Qd8",    "strip per rect 8x8, 3D",               "strips 3D",    SPRITE(SP_STRIP, 8, 0) },
	{ "Ld8",    "triangle list 8x8, 3D",                "list 3D",      SPRITE(SP_LIST, 8, 0) },
	{ "Pd16",   "GU_SPRITES 16x16, 3D transform",       "sprites 3D",   SPRITE(SP_SPRITES, 16, 0) },
	{ "Qd16",   "strip per rect 16x16, 3D",             "strips 3D",    SPRITE(SP_STRIP, 16, 0) },
	{ "Ld16",   "triangle list 16x16, 3D",              "list 3D",      SPRITE(SP_LIST, 16, 0) },
	{ "Pd64",   "GU_SPRITES 64x64, 3D transform",       "sprites 3D",   SPRITE(SP_SPRITES, 64, 0) },
	{ "Qd64",   "strip per rect 64x64, 3D",             "strips 3D",    SPRITE(SP_STRIP, 64, 0) },
	{ "Ld64",   "triangle list 64x64, 3D",              "list 3D",      SPRITE(SP_LIST, 64, 0) },
	/* 4. Alpha test: T8 256x256, half the texels transparent (FT8 layout) */
	{ "A0",     "no alpha test, no blending",           "opaque",              .group = PG_ALPHA },
	{ "AT",     "alpha test",                           "alpha test",          .group = PG_ALPHA, .alpha_test = 1 },
	{ "AB",     "alpha blending",                       "blend",               .group = PG_ALPHA, .blend = 1 },
	{ "ATB",    "alpha test + blending",                "alpha test + blend",  .group = PG_ALPHA, .alpha_test = 1, .blend = 1 },
	{ "ATZ",    "alpha test + depth test and write",    "alpha test + depth",  .group = PG_ALPHA, .alpha_test = 1, .depth = 1 },
	/* 5. CPU cost of building a list (never sent to the GE): microseconds per call */
	{ "Udraw",  "sceGuDrawArray",                       "CPU",          CPU(CPU_DRAW) },
	{ "Umat",   "gum mode+identity+translate+rotate",   "CPU",          CPU(CPU_MATRIX) },
	{ "Umatu",  "the same + sceGumUpdateMatrix",        "CPU",          CPU(CPU_MATRIX_UPLOAD) },
	{ "Utex",   "sceGuTexImage",                        "CPU",          CPU(CPU_TEXIMAGE) },
	{ "Utmode", "sceGuTexMode",                         "CPU",          CPU(CPU_TEXMODE) },
	{ "Uclut",  "sceGuClutLoad",                        "CPU",          CPU(CPU_CLUTLOAD) },
	{ "Uenab",  "sceGuEnable / sceGuDisable",           "CPU",          CPU(CPU_ENABLE) },
	{ "Ucolor", "sceGuColor",                           "CPU",          CPU(CPU_COLOR) },
	{ "Ucall",  "sceGuCallList of a 32-draw packet",    "CPU",          CPU(CPU_CALL) },
	{ "Uobj",   "object: matrix + bind + draw (libgu)", "CPU",          CPU(CPU_OBJECT) },
	{ "Uobjp",  "object: CALL of a prebuilt packet",    "CPU",          CPU(CPU_OBJECT_PACKET) },
	/* 6. Cost-model rows with vertices in RAM (b6 had them in VRAM); 2 px strips */
	{ "RL0",    "s8 normal + s16 pos, no light, RAM",   "RAM",          .group = PG_COST, .kind = COST_LIGHT },
	{ "RL1d",   "1 directional light, RAM",             "RAM",          .group = PG_COST, .kind = COST_LIGHT, .light_count = 1, .light_type = GU_DIRECTIONAL },
	{ "RL1p",   "1 point light, RAM",                   "RAM",          .group = PG_COST, .kind = COST_LIGHT, .light_count = 1, .light_type = GU_POINTLIGHT },
	{ "RS0",    "plain s16 position, RAM",              "RAM",          .group = PG_COST, .kind = COST_PLAIN },
	{ "RS1",    "skin 1 weight, RAM",                   "RAM",          .group = PG_COST, .kind = COST_SKIN, .weights = 1 },
	{ "RS2",    "skin 2 weights, RAM",                  "RAM",          .group = PG_COST, .kind = COST_SKIN, .weights = 2 },
	{ "RS4",    "skin 4 weights, RAM",                  "RAM",          .group = PG_COST, .kind = COST_SKIN, .weights = 4 },
	{ "RM2",    "morph 2 targets, RAM",                 "RAM",          .group = PG_COST, .kind = COST_MORPH, .morphs = 2 },
	{ "RM4",    "morph 4 targets, RAM",                 "RAM",          .group = PG_COST, .kind = COST_MORPH, .morphs = 4 },
	/* 7. Huge triangles and the near plane (float positions, no texture) */
	{ "GB0",    "full-screen quad, inside the guard band","2 triangles",  .group = PG_GUARD, .kind = GD_SCREEN },
	{ "GBfar",  "quad 20x the screen, past 4096",       "2 triangles",  .group = PG_GUARD, .kind = GD_FAR },
	{ "GBsm",   "the screen as 128 px triangles",       "1020 triangles", .group = PG_GUARD, .kind = GD_SMALL },
	{ "NP",     "full-screen quad crossing the near plane","2 triangles", .group = PG_GUARD, .kind = GD_NEAR },
	{ "NPin",   "the same quad, all in front",          "2 triangles",  .group = PG_GUARD, .kind = GD_NEAR_IN },
	/* 8. Stencil and untextured fog: one untextured layer of 128 px triangles */
	{ "Y0",     "no texture, 5650",                     "flat",         .group = PG_FILL },
	{ "Yfog",   "no texture + fog",                     "fog",          .group = PG_FILL, .fog = 1 },
	{ "Y8888",  "no texture, 8888",                     "flat 8888",    .group = PG_FILL, .fb_8888 = 1 },
	{ "Ystenc", "no texture, 8888, stencil test+write", "stencil",      .group = PG_FILL, .fb_8888 = 1, .stencil = 1 },
};
const int g_num_port_tests = (int)(sizeof(g_port_tests) / sizeof(g_port_tests[0]));

PortResult g_port_results[sizeof(g_port_tests) / sizeof(g_port_tests[0])];

const char *port_texture_label(const PortTest *t)
{
	switch (t->group) {
	case PG_INDEX:  return t->format == FMT_SPP10 ? "T8 32 swz" : "none";
	case PG_FLUSH:  return "T8 64 swz";
	case PG_SPRITE: return "T8 32 swz";
	case PG_ALPHA:  return "T8 256 swz alpha";
	default:        return "none";
	}
}

const char *port_texture_place(const PortTest *t)
{
	if (strcmp(port_texture_label(t), "none") == 0) return "-";
	return (t->group == PG_INDEX || t->group == PG_SPRITE) ? "VRAM" : "RAM";
}

/* ------------------------------------------------------------------ textures */

#define FLUSH_SIZE      64
#define FLUSH_TEXTURES  8

static unsigned char *s_flush_tex[FLUSH_TEXTURES];  /* T8 64x64 swizzled, 4 KB each: fit the texture cache */
static unsigned char *s_flush_small;                /* T8 32x32: "B" of the size-change test */
static unsigned char *s_alpha_tex;                  /* T8 256x256: 4x4 blocks alternate opaque / transparent */
static unsigned int *s_alpha_clut;                  /* even entries alpha 0, odd entries opaque; none black */

static void fill_flush_textures(void)
{
	int i;
	for (i = 0; i < FLUSH_TEXTURES; ++i)
		if (s_flush_tex[i]) fill_texture(s_flush_tex[i], GU_PSM_T8, FLUSH_SIZE, FLUSH_SIZE, 1, 101 + i * 17);
	if (s_flush_small) fill_texture(s_flush_small, GU_PSM_T8, 32, 32, 1, 7);
	for (i = 0; i < FLUSH_TEXTURES; ++i)
		if (s_flush_tex[i]) sceKernelDcacheWritebackInvalidateRange(s_flush_tex[i], FLUSH_SIZE * FLUSH_SIZE);
	if (s_flush_small) sceKernelDcacheWritebackInvalidateRange(s_flush_small, 32 * 32);
}

/* Swizzled T8: byte (x, y) of a texture `width` bytes wide, as in textures.c. */
static unsigned swizzled_t8(int x, int y, int width)
{
	return (unsigned)((x / 16) + (y / 8) * (width / 16)) * 128 + (x % 16) + (y % 8) * 16;
}

static void make_alpha_texture(void)
{
	int x, y, i;
	for (y = 0; y < 256; ++y)
		for (x = 0; x < 256; ++x) {
			int opaque = ((x >> 2) ^ (y >> 2)) & 1;
			s_alpha_tex[swizzled_t8(x, y, 256)] = (unsigned char)((((x + y) & 0x7F) << 1) | opaque);
		}
	for (i = 0; i < 256; ++i)
		s_alpha_clut[i] = ((i & 1) ? 0xFF000000u : 0u) | ((0x80u + (i & 0x3F)) << 16) | ((unsigned)(i * 3 & 0xFF) << 8) | 0x40u;
	sceKernelDcacheWritebackInvalidateRange(s_alpha_tex, 256 * 256);
	sceKernelDcacheWritebackInvalidateRange(s_alpha_clut, 256 * 4);
}

/* Once per boot: ~100 KB. */
static void make_textures(void)
{
	int i;
	for (i = 0; i < FLUSH_TEXTURES; ++i)
		if (!s_flush_tex[i]) s_flush_tex[i] = (unsigned char *)memalign(64, FLUSH_SIZE * FLUSH_SIZE);
	if (!s_flush_small) s_flush_small = (unsigned char *)memalign(64, 32 * 32);
	if (!s_alpha_tex) s_alpha_tex = (unsigned char *)memalign(64, 256 * 256);
	if (!s_alpha_clut) s_alpha_clut = (unsigned int *)memalign(64, 256 * 4);
	fill_flush_textures();
	if (s_alpha_tex && s_alpha_clut) make_alpha_texture();
}

/* ------------------------------------------------------------------ render state */

/* A T8 texture with a 256-entry 8888 CLUT. tex = NULL: the list binds its own. */
static void texture_state(int size, const void *tex, const void *clut, int bilinear, int rgba)
{
	sceGuEnable(GU_TEXTURE_2D);
	sceGuTexMode(GU_PSM_T8, 0, 0, 1);
	sceGuClutMode(GU_PSM_8888, 0, 0xFF, 0);
	sceGuClutLoad(256 / 8, clut);
	if (tex) sceGuTexImage(0, size, size, size, tex);
	sceGuTexFunc(GU_TFX_MODULATE, rgba ? GU_TCC_RGBA : GU_TCC_RGB);
	sceGuTexFilter(bilinear ? GU_LINEAR : GU_NEAREST, bilinear ? GU_LINEAR : GU_NEAREST);
	sceGuTexWrap(GU_REPEAT, GU_REPEAT);
	sceGuTexScale(1.0f, 1.0f);
	sceGuTexOffset(0.0f, 0.0f);
}

static void set_lights(const PortTest *t)
{
	ScePspFVector3 pos = { 0.0f, 0.0f, 1.0f }, dir = { 0.0f, 0.0f, -1.0f };
	int i;
	if (!t->light_count) return;
	sceGuEnable(GU_LIGHTING);
	sceGuAmbient(0xFF202020);
	for (i = 0; i < t->light_count; ++i) {   /* as costmodel.c */
		sceGuEnable(GU_LIGHT0 + i);
		sceGuLight(i, t->light_type, GU_DIFFUSE, &pos);
		sceGuLightColor(i, GU_DIFFUSE, 0xFFFFFFFF);
		if (t->light_type != GU_DIRECTIONAL) sceGuLightAtt(i, 1.0f, 0.0f, 0.0f);
		if (t->light_type == GU_SPOTLIGHT) sceGuLightSpot(i, &dir, 1.0f, 0.5f);
	}
}

static void set_cost_state(const PortTest *t)
{
	static const ScePspFMatrix4 identity = { {1,0,0,0}, {0,1,0,0}, {0,0,1,0}, {0,0,0,1} };
	int i;
	set_lights(t);
	for (i = 0; i < t->weights; ++i) sceGuBoneMatrix(i, &identity);
	for (i = 0; i < t->morphs; ++i) sceGuMorphWeight(i, 1.0f / t->morphs);
}

/*
 * big_base_state() (targets, viewport, culling with the calibrated face, depth, identity
 * matrices, clear), then what the row's group needs. `tex` = the texture bound for the pass.
 */
static void apply_port_state(const void *test, const unsigned char *tex)
{
	const PortTest *t = (const PortTest *)test;
	const void *vram_clut = (void *)(VRAM_UNCACHED + CLUT_OFS);
	const void *vram_small_tex = (void *)(VRAM_UNCACHED + SMALL_TEX_OFS);

	big_base_state(t->fb_8888, t->depth);
	sceGuStart(GU_DIRECT, g_setup_list);
	sceGuDisable(GU_STENCIL_TEST);
	if (t->group != PG_INDEX || t->format == FMT_SPP10) sceGuColor(0xFFFFFFFF);
	switch (t->group) {
	case PG_INDEX:   /* as main-table tests B (6 B, untextured) and D (SPP, 32x32 T8 in VRAM, nearest) */
		if (t->format == FMT_SPP10) texture_state(32, vram_small_tex, vram_clut, 0, 0);
		break;
	case PG_FLUSH:
		texture_state(FLUSH_SIZE, tex, vram_clut, 1, 0);
		break;
	case PG_SPRITE:
		sceGuDisable(GU_CULL_FACE);
		texture_state(32, vram_small_tex, vram_clut, 1, 0);
		sceGuBlendFunc(GU_ADD, GU_FIX, GU_FIX, BLEND_HALF, BLEND_HALF);
		sceGuEnable(GU_BLEND);
		break;
	case PG_ALPHA:
		texture_state(256, s_alpha_tex, s_alpha_clut, 1, 1);
		if (t->alpha_test) {
			sceGuEnable(GU_ALPHA_TEST);
			sceGuAlphaFunc(GU_GREATER, 0x7F, 0xFF);
		}
		if (t->blend) {
			sceGuBlendFunc(GU_ADD, GU_SRC_ALPHA, GU_ONE_MINUS_SRC_ALPHA, 0, 0);
			sceGuEnable(GU_BLEND);
		}
		break;
	case PG_COST:
		set_cost_state(t);
		break;
	case PG_GUARD:
		sceGuDisable(GU_CULL_FACE);
		break;
	case PG_FILL:
		if (t->fog) {
			sceGuEnable(GU_FOG);
			sceGuFog(-1.0f, 1.0f, FOG_COLOUR);
		}
		if (t->stencil) {
			sceGuEnable(GU_STENCIL_TEST);
			sceGuStencilFunc(GU_ALWAYS, 1, 0xFF);
			sceGuStencilOp(GU_KEEP, GU_KEEP, GU_REPLACE);
		}
		break;
	}
	sceGuFinish();
	sceGuSync(0, 0);
}

/* Leaves the state the other suites expect. */
static void reset_port_state(void)
{
	sceGuStart(GU_DIRECT, g_setup_list);
	sceGuDisable(GU_STENCIL_TEST);
	sceGuDisable(GU_ALPHA_TEST);
	sceGuDisable(GU_BLEND);
	sceGuDisable(GU_FOG);
	sceGuDisable(GU_LIGHTING);
	sceGuMorphWeight(0, 1.0f);
	sceGuTexMode(GU_PSM_T8, 0, 0, 1);
	sceGuTexFunc(GU_TFX_MODULATE, GU_TCC_RGB);
	sceGuEnable(GU_CULL_FACE);
	sceGuFinish();
	sceGuSync(0, 0);
}

/* ------------------------------------------------------------------ 1. indices */

/*
 * One draw per row of `cols` quads (2 triangles each). The strip order of a row is top 0,
 * bottom 0, top 1, bottom 1, ...; a triangle list uses the same triangles with the same
 * winding: (2i, 2i+1, 2i+2) and (2i+2, 2i+1, 2i+3). Every indexed row has its own index array.
 */
static const char *bake_index_test(const PortTest *t, PortResult *pr)
{
	static const unsigned char quad[6] = { 0, 1, 2, 2, 1, 3 };
	const int cols = t->cell == 2 ? 120 : 56, rows = t->cell == 2 ? 64 : 32;
	const int stride = g_formats[t->format].stride;
	const int strip_verts = 2 * (cols + 1);
	const int verts_per_row = t->kind == IX_LIST ? 6 * cols : strip_verts;
	const int idx_per_row = (t->kind == IX_LIST16 || t->kind == IX_LIST8) ? 6 * cols :
		t->kind == IX_STRIP16 ? strip_verts : 0;
	const int idx_size = t->kind == IX_LIST8 ? 1 : 2;
	const unsigned vbytes = ((unsigned)(rows * verts_per_row * stride) + 15) & ~15u;
	const unsigned total = vbytes + (unsigned)(rows * idx_per_row * idx_size);
	const int vtype = g_formats[t->format].vtype |
		(idx_per_row ? (idx_size == 1 ? GU_INDEX_8BIT : GU_INDEX_16BIT) : 0);
	const int prim = (t->kind == IX_STRIP || t->kind == IX_STRIP16) ? GU_TRIANGLE_STRIP : GU_TRIANGLES;
	const unsigned char *base = g_ram_mesh;
	unsigned char *p = g_ram_mesh;
	int row, i, n;

	if (total > RAM_MESH_BYTES) return "mesh too big";
	for (row = 0; row < rows; ++row)
		for (n = 0; n < verts_per_row; ++n, p += stride) {
			int j = t->kind == IX_LIST ? 2 * (n / 6) + quad[n % 6] : n;   /* position in strip order */
			float x = (float)(BIG_AREA_X + (j / 2) * t->cell);
			float y = (float)(BIG_AREA_Y + row * t->cell + (j & 1) * t->cell);
			write_format_vertex(p, t->format, x, y, j / 2, row, j & 1);
		}
	for (row = 0; row < rows; ++row)
		for (i = 0; i < idx_per_row; ++i) {
			int value = t->kind == IX_STRIP16 ? i : 2 * (i / 6) + quad[i % 6];
			unsigned char *q = g_ram_mesh + vbytes + (unsigned)(row * idx_per_row + i) * idx_size;
			if (idx_size == 1) *q = (unsigned char)value;
			else *(unsigned short *)q = (unsigned short)value;
		}
	sceKernelDcacheWritebackInvalidateRange(g_ram_mesh, total);
	if (t->in_vram) {
		base = big_pool_copy(g_ram_mesh, total);
		if (!base) {
			g_big_vram_overflow = 1;
			return "no VRAM";
		}
	}

	big_list_begin();
	for (row = 0; row < rows; ++row)
		sceGuDrawArray(prim, vtype, idx_per_row ? idx_per_row : verts_per_row,
			idx_per_row ? base + vbytes + (unsigned)(row * idx_per_row * idx_size) : NULL,
			base + (unsigned)(row * verts_per_row * stride));
	pr->r.layers_per_pass = 1;
	pr->r.draws_per_pass = rows;
	pr->r.tris_per_pass = rows * cols * 2;
	pr->verts_per_pass = rows * (idx_per_row ? idx_per_row : verts_per_row);
	pr->unique_verts_per_pass = rows * verts_per_row;
	pr->r.coverage_expected = 100.0f * (cols * t->cell) * (rows * t->cell) / (SCR_W * SCR_H);
	return big_list_end();
}

/* ------------------------------------------------------------------ 2. texture switch without TFLUSH */

static void raw_bind(const unsigned char *tex, int size, int set_size, int flush)
{
	unsigned addr = (unsigned)tex;
	int log2 = size == 64 ? 6 : 5;
	sceGuSendCommandi(GE_CMD_TBP0, (int)(addr & 0xFFFFFF));
	sceGuSendCommandi(GE_CMD_TBW0, (int)(((addr >> 8) & 0x0F0000) | (unsigned)size));
	if (set_size) sceGuSendCommandi(GE_CMD_TSIZE0, (log2 << 8) | log2);
	if (flush) sceGuSendCommandi(GE_CMD_TFLUSH, 0);
}

static int s_flush_strips, s_flush_vps;

static void draw_flush_layer(void)
{
	int s;
	for (s = 0; s < s_flush_strips; ++s)
		sceGuDrawArray(GU_TRIANGLE_STRIP, UV_VTYPE, s_flush_vps, 0, g_ram_mesh + (unsigned)s * s_flush_vps * UV_VERTEX_BYTES);
}

/* Copies the visible 480x272 of the 5650 render target, or compares it with `ref`. */
static void copy_frame(unsigned short *dst)
{
	const unsigned short *fb = (const unsigned short *)(VRAM_UNCACHED + RENDER_FB_OFS);
	int y;
	for (y = 0; y < SCR_H; ++y) memcpy(dst + y * SCR_W, fb + y * BUF_W, SCR_W * 2);
}

static int count_differences(const unsigned short *a, const unsigned short *b)
{
	int i, n = 0;
	for (i = 0; i < SCR_W * SCR_H; ++i)
		if (a[i] != b[i]) ++n;
	return n;
}

/*
 * One flush case: list 1 binds texture A with sceGuTexImage (which flushes) and draws the
 * layer, so A is in the texture cache; list 2 switches to B (with or without TFLUSH) and
 * draws the same layer over it. For FL_REUSE the CPU writes B's data at A's address between
 * the two lists, and list 2 rebinds that same address. Fresh texture data every time.
 */
static void draw_flush_case(const PortTest *t, int flush, unsigned short *frame_a)
{
	const unsigned char *a = s_flush_tex[0], *b = s_flush_tex[1];
	fill_flush_textures();
	apply_port_state(t, NULL);
	big_list_begin();
	sceGuTexImage(0, FLUSH_SIZE, FLUSH_SIZE, FLUSH_SIZE, a);
	draw_flush_layer();
	big_list_end();
	big_run_list(1);
	if (frame_a) copy_frame(frame_a);
	if (t->kind == FL_REUSE) {
		memcpy(s_flush_tex[0], b, FLUSH_SIZE * FLUSH_SIZE);
		sceKernelDcacheWritebackInvalidateRange(s_flush_tex[0], FLUSH_SIZE * FLUSH_SIZE);
		b = a;
	}
	big_list_begin();
	if (t->kind == FL_SIZE) raw_bind(s_flush_small, 32, 1, flush);
	else raw_bind(b, FLUSH_SIZE, 0, flush);
	draw_flush_layer();
	big_list_end();
	big_run_list(1);
}

/* Draws the case with TFLUSH (the reference) and without, and counts the pixels that differ. */
static const char *run_flush_check(const PortTest *t, PortResult *pr)
{
	unsigned short *frame_a = (unsigned short *)malloc(SCR_W * SCR_H * 2);
	unsigned short *reference = (unsigned short *)malloc(SCR_W * SCR_H * 2);
	unsigned short *test = (unsigned short *)malloc(SCR_W * SCR_H * 2);
	unsigned bytes;
	const char *reason = NULL;

	if (!frame_a || !reference || !test || !s_flush_tex[0] || !s_flush_tex[1] || !s_flush_small) {
		reason = "no RAM";
	} else {
		bytes = build_uv_grid(g_ram_mesh, BIG_AREA_X, BIG_AREA_Y, BIG_AREA_W, BIG_AREA_H, 16, 1.0f, FLUSH_SIZE, 0,
			&s_flush_strips, &s_flush_vps);
		sceKernelDcacheWritebackInvalidateRange(g_ram_mesh, bytes);
		draw_flush_case(t, 1, frame_a);
		copy_frame(reference);
		draw_flush_case(t, 0, NULL);
		copy_frame(test);
		pr->r.coverage = coverage(0);
		pr->r.coverage_expected = BIG_AREA_COVERAGE;
		pr->ab_diff_px = count_differences(frame_a, reference);
		pr->mismatch_px = count_differences(test, reference);
		pr->verdict = pr->ab_diff_px == 0 ? "inconclusive" : pr->mismatch_px == 0 ? "correct" : "stale";
		pr->derived = pr->mismatch_px;
		pr->derived_unit = "px differ";
		show_render_target(0, SHOW_FRAMES);
	}
	free(frame_a);
	free(reference);
	free(test);
	return reason;
}

/* The timed flush rows: X layout of the big scenes, a different 64x64 texture every draw. */
static void bind_next_flush_texture(int draw, const void *ctx)
{
	const PortTest *t = (const PortTest *)ctx;
	raw_bind(s_flush_tex[draw % FLUSH_TEXTURES], FLUSH_SIZE, 0, t->flush);
}

/* ------------------------------------------------------------------ 3. sprites */

/* u16 u,v + s16 x,y,z: 10 bytes. Through mode: pixels and texels; 3D: NDC and 32768 = 1.0. */
static unsigned char *write_sprite_vertex(unsigned char *p, int through, int x, int y, int full_u, int full_v)
{
	unsigned short *uv = (unsigned short *)p;
	short *pos = (short *)(p + 4);
	uv[0] = (unsigned short)(full_u ? (through ? 32 : 32768) : 0);
	uv[1] = (unsigned short)(full_v ? (through ? 32 : 32768) : 0);
	pos[0] = (short)(through ? x : screen_x_to_s16((float)x));
	pos[1] = (short)(through ? y : screen_y_to_s16((float)y));
	pos[2] = 0;
	return p + 10;
}

/*
 * Rects of cell x cell px tiling the 448x256 rectangle; each shows the whole 32x32 texture.
 * Sprites and the triangle list are one draw per layer; strips are one draw per rect.
 */
static const char *bake_sprite_test(const PortTest *t, PortResult *pr)
{
	const int s = t->cell, nx = BIG_AREA_W / s, ny = BIG_AREA_H / s, rects = nx * ny;
	const int per_rect = t->kind == SP_SPRITES ? 2 : t->kind == SP_STRIP ? 4 : 6;
	const int vtype = GU_TEXTURE_16BIT | GU_VERTEX_16BIT | (t->through ? GU_TRANSFORM_2D : GU_TRANSFORM_3D);
	unsigned char *p = g_ram_mesh;
	int i;

	if ((unsigned)(rects * per_rect * 10) > RAM_MESH_BYTES) return "mesh too big";
	for (i = 0; i < rects; ++i) {
		int x0 = BIG_AREA_X + (i % nx) * s, y0 = BIG_AREA_Y + (i / nx) * s, x1 = x0 + s, y1 = y0 + s;
		if (t->kind == SP_SPRITES) {
			p = write_sprite_vertex(p, t->through, x0, y0, 0, 0);
			p = write_sprite_vertex(p, t->through, x1, y1, 1, 1);
		} else {
			p = write_sprite_vertex(p, t->through, x0, y0, 0, 0);
			p = write_sprite_vertex(p, t->through, x0, y1, 0, 1);
			p = write_sprite_vertex(p, t->through, x1, y0, 1, 0);
			if (t->kind == SP_LIST) {
				p = write_sprite_vertex(p, t->through, x1, y0, 1, 0);
				p = write_sprite_vertex(p, t->through, x0, y1, 0, 1);
			}
			p = write_sprite_vertex(p, t->through, x1, y1, 1, 1);
		}
	}
	sceKernelDcacheWritebackInvalidateRange(g_ram_mesh, (unsigned)(p - g_ram_mesh));

	big_list_begin();
	if (t->kind == SP_STRIP) {
		for (i = 0; i < rects; ++i)
			sceGuDrawArray(GU_TRIANGLE_STRIP, vtype, 4, 0, g_ram_mesh + (unsigned)i * 4 * 10);
	} else {
		sceGuDrawArray(t->kind == SP_SPRITES ? GU_SPRITES : GU_TRIANGLES, vtype, rects * per_rect, 0, g_ram_mesh);
	}
	pr->r.layers_per_pass = 1;
	pr->r.draws_per_pass = t->kind == SP_STRIP ? rects : 1;
	pr->r.tris_per_pass = rects * 2;
	pr->rects_per_pass = rects;
	pr->verts_per_pass = rects * per_rect;
	pr->unique_verts_per_pass = rects * per_rect;
	return big_list_end();
}

/* ------------------------------------------------------------------ 5. CPU cost per call */

static unsigned int __attribute__((aligned(16))) s_draw_packet[512];          /* 32 draws + RET */
static unsigned int __attribute__((aligned(16))) s_object_packets[8][64];      /* matrix + bind + draw + RET */

static void make_packets(void)
{
	static const ScePspFMatrix4 identity = { {1,0,0,0}, {0,1,0,0}, {0,0,1,0}, {0,0,0,1} };
	int i;
	sceGuStart(GU_CALL, s_draw_packet);
	for (i = 0; i < 32; ++i)
		sceGuDrawArray(GU_TRIANGLE_STRIP, g_formats[FMT_S16].vtype, 34, 0, g_ram_mesh + i * 34 * 6);
	sceGuFinish();
	for (i = 0; i < 8; ++i) {
		sceGuStart(GU_CALL, s_object_packets[i]);
		sceGuSetMatrix(GU_MODEL, &identity);
		sceGuTexImage(0, FLUSH_SIZE, FLUSH_SIZE, FLUSH_SIZE, s_flush_tex[i]);
		sceGuDrawArray(GU_TRIANGLE_STRIP, g_formats[FMT_S16].vtype, 34, 0, g_ram_mesh);
		sceGuFinish();
	}
}

static int cpu_call_count(int kind)
{
	return (kind == CPU_MATRIX || kind == CPU_MATRIX_UPLOAD || kind == CPU_OBJECT) ? 512 : 4096;
}

static void emit_object_matrix(int i, int upload)
{
	ScePspFVector3 move = { (float)(i & 7) * 0.01f, 0.0f, 0.0f }, turn = { 0.0f, (float)i * 0.001f, 0.0f };
	sceGumMatrixMode(GU_MODEL);
	sceGumLoadIdentity();
	sceGumTranslate(&move);
	sceGumRotateXYZ(&turn);
	if (upload) sceGumUpdateMatrix();
}

/* Builds `n` calls into the shared list, never sent to the GE. Returns microseconds. */
static SceInt64 time_cpu_calls(int kind, int n)
{
	const void *verts = g_ram_mesh;
	const void *clut = (void *)(VRAM_UNCACHED + CLUT_OFS);
	SceInt64 t0, t1;
	int i;

	big_list_begin();
	t0 = sceKernelGetSystemTimeWide();
	switch (kind) {
	case CPU_DRAW:
		for (i = 0; i < n; ++i) sceGuDrawArray(GU_TRIANGLE_STRIP, g_formats[FMT_S16].vtype, 34, 0, verts);
		break;
	case CPU_MATRIX:
	case CPU_MATRIX_UPLOAD:
		for (i = 0; i < n; ++i) emit_object_matrix(i, kind == CPU_MATRIX_UPLOAD);
		break;
	case CPU_TEXIMAGE:
		for (i = 0; i < n; ++i) sceGuTexImage(0, FLUSH_SIZE, FLUSH_SIZE, FLUSH_SIZE, s_flush_tex[i & 7]);
		break;
	case CPU_TEXMODE:
		for (i = 0; i < n; ++i) sceGuTexMode(GU_PSM_T8, 0, 0, 1);
		break;
	case CPU_CLUTLOAD:
		for (i = 0; i < n; ++i) sceGuClutLoad(256 / 8, clut);
		break;
	case CPU_ENABLE:   /* n calls: n/2 enables and n/2 disables */
		for (i = 0; i < n / 2; ++i) {
			sceGuEnable(GU_FOG);
			sceGuDisable(GU_FOG);
		}
		break;
	case CPU_COLOR:
		for (i = 0; i < n; ++i) sceGuColor(0xFF000000u | (unsigned)i);
		break;
	case CPU_CALL:
		for (i = 0; i < n; ++i) sceGuCallList(s_draw_packet);
		break;
	case CPU_OBJECT:
		for (i = 0; i < n; ++i) {
			emit_object_matrix(i, 1);
			sceGuTexImage(0, FLUSH_SIZE, FLUSH_SIZE, FLUSH_SIZE, s_flush_tex[i & 7]);
			sceGuDrawArray(GU_TRIANGLE_STRIP, g_formats[FMT_S16].vtype, 34, 0, verts);
		}
		break;
	default:   /* CPU_OBJECT_PACKET */
		for (i = 0; i < n; ++i) sceGuCallList(s_object_packets[i & 7]);
		break;
	}
	t1 = sceKernelGetSystemTimeWide();
	big_list_end();
	return t1 - t0;
}

static const char *run_cpu_test(const PortTest *t, PortResult *pr)
{
	int k;
	pr->calls = cpu_call_count(t->kind);
	for (k = 0; k < CPU_RUNS; ++k)
		pr->cpu_us[k] = (double)time_cpu_calls(t->kind, pr->calls) / pr->calls;
	pr->derived = pr->cpu_us[0];
	for (k = 1; k < CPU_RUNS; ++k)
		if (pr->cpu_us[k] < pr->derived) pr->derived = pr->cpu_us[k];
	pr->derived_unit = "us/call";
	return NULL;
}

/* ------------------------------------------------------------------ 6. cost rows in RAM */

static const char *bake_cost_test(const PortTest *t, PortResult *pr)
{
	int stride, vtype, strips, vps, s;
	VertexWriter writer;
	unsigned bytes;

	switch (t->kind) {
	case COST_LIGHT:
		stride = 10;
		writer = write_normal8_pos;
		vtype = GU_NORMAL_8BIT | GU_VERTEX_16BIT | GU_TRANSFORM_3D;
		break;
	case COST_SKIN:
		stride = (skin_pos_offset(t->weights) + 6 + 1) & ~1;
		writer = write_skinned;
		vtype = GU_WEIGHTS(t->weights) | GU_WEIGHT_8BIT | GU_VERTEX_16BIT | GU_TRANSFORM_3D;
		cost_set_vertex_count(t->weights);
		break;
	case COST_MORPH:
		stride = 6 * t->morphs;
		writer = write_morphed;
		vtype = GU_VERTICES(t->morphs) | GU_VERTEX_16BIT | GU_TRANSFORM_3D;
		cost_set_vertex_count(t->morphs);
		break;
	default:
		stride = 6;
		writer = write_pos_s16;
		vtype = g_formats[FMT_S16].vtype;
		break;
	}
	bytes = build_custom_carpet(g_ram_mesh, stride, writer, 2, 120, &strips, &vps);   /* as costmodel.c */
	sceKernelDcacheWritebackInvalidateRange(g_ram_mesh, bytes);
	big_list_begin();
	for (s = 0; s < strips; ++s)
		sceGuDrawArray(GU_TRIANGLE_STRIP, vtype, vps, 0, g_ram_mesh + (unsigned)s * vps * stride);
	pr->r.layers_per_pass = 1;
	pr->r.draws_per_pass = strips;
	pr->r.tris_per_pass = strips * (vps - 2);
	pr->r.coverage_expected = 100.0f * 240 * 128 / (SCR_W * SCR_H);
	return big_list_end();
}

/* ------------------------------------------------------------------ 7. guard band and near plane */

/* float x,y,z: 12 bytes, positions in NDC (x right, y up), z: larger = nearer (z_ndc = -z). */
static unsigned char *write_float_vertex(unsigned char *p, float x, float y, float z)
{
	float *f = (float *)p;
	f[0] = x;
	f[1] = y;
	f[2] = z;
	return p + 12;
}

static const char *bake_guard_test(const PortTest *t, PortResult *pr)
{
	const int vtype = GU_VERTEX_32BITF | GU_TRANSFORM_3D;
	unsigned char *p = g_ram_mesh;
	int strips = 1, vps = 4, row, i;

	if (t->kind == GD_SMALL) {   /* 30 x 17 cells of 16 px: the whole screen */
		strips = SCR_H / 16;
		vps = 2 * (SCR_W / 16 + 1);
		for (row = 0; row < strips; ++row)
			for (i = 0; i <= SCR_W / 16; ++i) {
				float x = screen_x_to_float((float)(i * 16));
				p = write_float_vertex(p, x, screen_y_to_float((float)(row * 16)), 0.0f);
				p = write_float_vertex(p, x, screen_y_to_float((float)(row * 16 + 16)), 0.0f);
			}
	} else {
		float e = t->kind == GD_FAR ? 20.0f : 1.0f;                     /* 20 x the screen: corners near 6800 */
		float z_left = t->kind == GD_NEAR ? 3.0f : t->kind == GD_NEAR_IN ? 0.9f : 0.0f;   /* 3: behind the near plane */
		float z_right = (t->kind == GD_NEAR || t->kind == GD_NEAR_IN) ? -0.5f : 0.0f;
		p = write_float_vertex(p, -e, e, z_left);
		p = write_float_vertex(p, -e, -e, z_left);
		p = write_float_vertex(p, e, e, z_right);
		p = write_float_vertex(p, e, -e, z_right);
	}
	sceKernelDcacheWritebackInvalidateRange(g_ram_mesh, (unsigned)(p - g_ram_mesh));
	big_list_begin();
	for (row = 0; row < strips; ++row)
		sceGuDrawArray(GU_TRIANGLE_STRIP, vtype, vps, 0, g_ram_mesh + (unsigned)(row * vps * 12));
	pr->r.layers_per_pass = 1;
	pr->r.draws_per_pass = strips;
	pr->r.tris_per_pass = strips * (vps - 2);
	/* If the GE clips at the near plane, the part with z_ndc >= -1 is drawn: 2 / 3.5 of the width. */
	pr->r.coverage_expected = t->kind == GD_NEAR ? 100.0f * 2.0f / 3.5f : 100.0f;
	return big_list_end();
}

/* ------------------------------------------------------------------ running the suite */

static double s_light_base, s_plain_base;   /* Mtri/s of RL0 and RS0, for the cost rows */

static const char *prepare_and_measure(const PortTest *t, PortResult *pr)
{
	const char *reason = NULL;
	BigResult *r = &pr->r;
	int count_covered = 1;

	big_pool_reset();
	r->coverage_expected = BIG_AREA_COVERAGE;
	switch (t->group) {
	case PG_CPU:
		return run_cpu_test(t, pr);
	case PG_FLUSH:
		if (t->kind != FL_TIMED) return run_flush_check(t, pr);
		if (!s_flush_tex[FLUSH_TEXTURES - 1]) return "no RAM";
		reason = big_bake_grid(16, 1, FLUSH_SIZE, 1, 16, bind_next_flush_texture, t, r);
		break;
	case PG_INDEX:
		reason = bake_index_test(t, pr);
		break;
	case PG_SPRITE:
		reason = bake_sprite_test(t, pr);
		break;
	case PG_ALPHA:
		if (!s_alpha_tex || !s_alpha_clut) return "no RAM";
		reason = big_bake_grid(16, 1, 256, 0, 1, NULL, NULL, r);
		count_covered = 0;   /* half the pixels are rejected by design: count all the pixels drawn */
		r->px_per_pass = (double)BIG_AREA_W * BIG_AREA_H;
		if (t->alpha_test || t->blend) r->coverage_expected = BIG_AREA_COVERAGE / 2;
		break;
	case PG_COST:
		reason = bake_cost_test(t, pr);
		break;
	case PG_GUARD:
		reason = bake_guard_test(t, pr);
		break;
	default:   /* PG_FILL */
		reason = big_bake_grid(16, 1, 256, 0, 1, NULL, NULL, r);
		break;
	}
	if (reason) return reason;
	big_measure_ex(r, apply_port_state, t, t->group == PG_FLUSH ? s_flush_tex[0] : NULL, t->fb_8888,
		count_covered, SHOW_FRAMES);
	return NULL;
}

/* The row's own figure (log column `derived`), from its best run. */
static void derive(const PortTest *t, PortResult *pr)
{
	double mtris = big_best(pr->r.mtris);
	if (t->group == PG_INDEX && pr->r.tris_per_pass) {
		pr->derived = mtris * pr->verts_per_pass / pr->r.tris_per_pass;
		pr->derived_unit = "Mvert/s";
	} else if (t->group == PG_SPRITE && pr->r.tris_per_pass) {
		pr->derived = mtris * pr->rects_per_pass / pr->r.tris_per_pass;
		pr->derived_unit = "Mrect/s";
	} else if (t->group == PG_COST && mtris > 0) {
		double base;
		if (t->kind == COST_LIGHT && !t->light_count) s_light_base = mtris;
		if (t->kind == COST_PLAIN) s_plain_base = mtris;
		base = t->kind == COST_LIGHT ? s_light_base : s_plain_base;
		pr->derived = base > 0 ? 1000.0 / mtris - 1000.0 / base : 0.0;   /* a strip: ~1 vertex per triangle */
		pr->derived_unit = "ns/vtx";
	}
}

static void run_port_test(int i)
{
	const PortTest *t = &g_port_tests[i];
	PortResult *pr = &g_port_results[i];
	char status[64];

	snprintf(status, sizeof(status), "running %s (%d/%d)...", t->id, i + 1, g_num_port_tests);
	print_port_geometry(i, status, i / PORT_ROWS_PER_PAGE);
	memset(pr, 0, sizeof(*pr));
	pr->r.skip_reason = prepare_and_measure(t, pr);
	if (!pr->r.skip_reason) derive(t, pr);
}

/* Runs the whole suite. The caller prints and logs the results. */
void run_port_geometry(void)
{
	int i;
	memset(g_port_results, 0, sizeof(g_port_results));
	g_big_vram_peak = 0;
	g_big_vram_overflow = 0;
	g_big_list_peak = 0;
	s_light_base = s_plain_base = 0;
	pspDebugScreenClear();
	set_clock(0);
	print_port_geometry(0, "making textures...", 0);
	make_textures();
	make_packets();
	calibrate_face();
	for (i = 0; i < g_num_port_tests && !g_exit; ++i)
		run_port_test(i);
	reset_port_state();
	make_big_texture();   /* the pool overwrote the main table's 256x256 texture in VRAM */
	set_clock(0);
}
