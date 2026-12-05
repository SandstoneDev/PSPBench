/*
 * Texture formats: palettes, texture binds, the mipmap cache question, LOD modes, and every
 * texel format the GE has.
 *
 * Why: build 8 on a PSP-3008 at 333 MHz left open questions:
 *  - mipmaps cost 24-47% even at exactly 1:1, where only level 0 is ever used;
 *  - a texture bind costs about 7 us, and 8 or 64 different textures cost no more than
 *    rebinding one;
 *  - only five texel formats were measured.
 * Leads from the GE documentation, each with the rows that check it:
 *  - with MXL >= 1 the 8 KB texture cache is split between even and odd mip levels, so
 *    level 0 gets only 4 KB (D rows);
 *  - libgu's sceGuTexMode and sceGuTexImage each emit a TFLUSH, so a typical bind flushes
 *    twice (B rows);
 *  - the on-chip CLUT holds 512 16-bit or 256 32-bit entries, and a T4 texture can switch
 *    between 16-entry palettes by CSA alone, without reloading (P rows);
 *  - LOD can be automatic with a bias, fixed, or slope-based (L rows); the GIM format keeps
 *    the mip chain going below 16 px, each small level padded to a 128-byte tile (L8 rows);
 *  - DXT3/DXT5 exist and the EXT bit changes the DXT colour expansion (F rows).
 *
 * Every row reuses the big-scene machinery (bigscene.c): the 448x256 rectangle, the baked
 * pass, adaptive passes per run, best/median of 3, the coverage probe, the VRAM pool.
 * Two layouts:
 *  - TL_LAYER, the FT8 setup: one layer of 128 px triangles, 1:1, bilinear, texture in RAM,
 *    5650 target;
 *  - TL_SWITCH, the X layout of the big scenes: 128x128 textures, columns of 16 cells
 *    (32 triangles) per draw, 28 draws per layer, 16 layers per pass, so the list can change
 *    the palette or the texture before every draw.
 * Raw GE commands go through sceGuSendCommandi (open pspsdk only).
 */
#include <pspkernel.h>
#include <pspdebug.h>
#include <pspgu.h>
#include <malloc.h>
#include <stdio.h>
#include <string.h>
#include "gebench.h"

#define CELL           16           /* 128 px triangles, as FT8 */
#define SWITCH_LAYERS  16           /* 16 layers x 28 draws = 448 draws: a multiple of 8, 32 and 64 */
#define BIND_TEXTURES  8            /* the bind tests cycle through 8 textures, like X8 */
#define PALETTES       64           /* the palette-reload tests cycle through 64 palettes */
#define CSA_PALETTES   32           /* 32 x 16 entries x 2 bytes = 1 KB = the whole on-chip CLUT */
#define BLEND_HALF     0x808080
#define DXT_EXT_BIT    0x100        /* bit 8 of the texture format: DXT colour expansion */

/* Raw GE commands (the GE command numbers of the open documentation and libgu). */
#define GE_CMD_TBP0    0xA0         /* texture address, low 24 bits */
#define GE_CMD_TBW0    0xA8         /* texture buffer width + address bits 24-27 */
#define GE_CMD_TSIZE0  0xB8         /* log2 width, log2 height */
#define GE_CMD_TFUNC   0xC9         /* texture function; bit 16 = colour doubling */
#define GE_CMD_TFLUSH  0xCB         /* flush the texture cache */

/* ------------------------------------------------------------------ test textures */

enum {
	TX_T8_256, TX_8888_256, TX_T8_32, TX_T8_128, TX_T4_128,
	TX_DXT1_256, TX_DXT1_32, TX_DXT3_256, TX_DXT5_256,
	TX_4444_256, TX_5551_256, TX_T16_256, TX_T32_256,
	TX_T8_480_LINEAR, TX_T8_512, TX_T8_256_FULL, NUM_TX
};

typedef struct {
	const char *label;
	int psm, width, height;     /* as bound: TSIZE (powers of two) */
	int data_width;             /* texels per row in memory (= TBW); 0 = width */
	int swizzled, levels, copies;
	int pad_small;              /* levels narrower than 16 bytes are padded to one 16-byte x 8-row tile */
	unsigned char *ram;         /* copies one after another, 64-byte aligned; NULL = not made */
	unsigned bytes;             /* one copy, all levels */
} TexTexture;

static TexTexture s_tex[NUM_TX] = {
	/*                    label              format        w    h   data swz levels copies */
	[TX_T8_256]        = { "T8 256 swz",      GU_PSM_T8,   256, 256, 0,   1, 5, 1 },   /* levels 256..16 */
	[TX_8888_256]      = { "8888 256 swz",    GU_PSM_8888, 256, 256, 0,   1, 1, 1 },
	[TX_T8_32]         = { "T8 32 swz",       GU_PSM_T8,   32,  32,  0,   1, 2, 1 },   /* + its 16x16 level */
	[TX_T8_128]        = { "T8 128 swz",      GU_PSM_T8,   128, 128, 0,   1, 1, BIND_TEXTURES },
	[TX_T4_128]        = { "T4 128 swz",      GU_PSM_T4,   128, 128, 0,   1, 1, 1 },
	[TX_DXT1_256]      = { "DXT1 256",        GU_PSM_DXT1, 256, 256, 0,   0, 1, 1 },   /* DXT is never swizzled */
	[TX_DXT1_32]       = { "DXT1 32",         GU_PSM_DXT1, 32,  32,  0,   0, 1, 1 },
	[TX_DXT3_256]      = { "DXT3 256",        GU_PSM_DXT3, 256, 256, 0,   0, 1, 1 },
	[TX_DXT5_256]      = { "DXT5 256",        GU_PSM_DXT5, 256, 256, 0,   0, 1, 1 },
	[TX_4444_256]      = { "4444 256 swz",    GU_PSM_4444, 256, 256, 0,   1, 1, 1 },
	[TX_5551_256]      = { "5551 256 swz",    GU_PSM_5551, 256, 256, 0,   1, 1, 1 },
	[TX_T16_256]       = { "T16 256 swz",     GU_PSM_T16,  256, 256, 0,   1, 1, 1 },
	[TX_T32_256]       = { "T32 256 swz",     GU_PSM_T32,  256, 256, 0,   1, 1, 1 },
	[TX_T8_480_LINEAR] = { "T8 480x256 lin",  GU_PSM_T8,   512, 256, 480, 0, 1, 1 },   /* NPOT: TBW 480, TSIZE 512 */
	[TX_T8_512]        = { "T8 512x256 swz",  GU_PSM_T8,   512, 256, 0,   1, 1, 1 },
	/* The chain as the GIM format stores it: down to 2 px (8 levels, the most the GE has), the
	 * levels below 16 px each padded to a full 128-byte swizzle tile (TBW 16). */
	[TX_T8_256_FULL]   = { "T8 256 swz full", GU_PSM_T8,   256, 256, 0,   1, 8, 1, 1 },
};

static int row_texels(const TexTexture *tex)
{
	return tex->data_width ? tex->data_width : tex->width;
}

/* Texels per row (= TBW) and rows of level `level` in memory: padded levels are a 16x8 T8 tile. */
static void level_layout(const TexTexture *tex, int level, int *row, int *rows)
{
	*row = row_texels(tex) >> level;
	*rows = tex->height >> level;
	if (tex->pad_small && *row < 16) {
		*row = 16;
		*rows = 8;
	}
}

/* Byte offset of mip level `level` inside one copy. */
static unsigned level_offset(const TexTexture *tex, int level)
{
	unsigned ofs = 0;
	int l, row, rows;
	for (l = 0; l < level; ++l) {
		level_layout(tex, l, &row, &rows);
		ofs += texture_bytes(tex->psm, row, rows);
	}
	return ofs;
}

/* Palettes, all in main RAM: 64 different 256-entry palettes in 8888 and in 5650, and 32
 * 16-entry 5650 palettes for the CSA test. No entry is black. */
static unsigned int *s_pal32;
static unsigned short *s_pal16;
static unsigned short *s_pal_csa;

static void make_palettes(void)
{
	int p, i;
	if (!s_pal32) s_pal32 = (unsigned int *)memalign(64, PALETTES * 256 * 4);
	if (!s_pal16) s_pal16 = (unsigned short *)memalign(64, PALETTES * 256 * 2);
	if (!s_pal_csa) s_pal_csa = (unsigned short *)memalign(64, CSA_PALETTES * 16 * 2);
	for (p = 0; s_pal32 && s_pal16 && p < PALETTES; ++p)
		for (i = 0; i < 256; ++i) {
			s_pal32[p * 256 + i] = 0xFF000000u | ((0x80u + ((i + p) & 0x3F)) << 16) | (((i * 3 + p) & 0xFF) << 8) |
				((i + p * 7) & 0xFF);
			s_pal16[p * 256 + i] = (unsigned short)(((i + p) & 31) | (((i * 3 + p) & 63) << 5) | ((16 | (i & 15)) << 11));
		}
	for (i = 0; s_pal_csa && i < CSA_PALETTES * 16; ++i)
		s_pal_csa[i] = (unsigned short)((i & 31) | (((i * 5) & 63) << 5) | ((16 | ((i >> 4) & 15)) << 11));
	if (s_pal32) sceKernelDcacheWritebackInvalidateRange(s_pal32, PALETTES * 256 * 4);
	if (s_pal16) sceKernelDcacheWritebackInvalidateRange(s_pal16, PALETTES * 256 * 2);
	if (s_pal_csa) sceKernelDcacheWritebackInvalidateRange(s_pal_csa, CSA_PALETTES * 16 * 2);
}

/* Makes every texture once per boot (~1.6 MB of main RAM). A failed allocation leaves ram = NULL. */
static void make_textures(void)
{
	int t, c, l, row, rows;
	for (t = 0; t < NUM_TX; ++t) {
		TexTexture *tex = &s_tex[t];
		if (tex->ram) continue;
		tex->bytes = level_offset(tex, tex->levels);
		tex->ram = (unsigned char *)memalign(64, tex->bytes * tex->copies);
		if (!tex->ram) continue;
		for (c = 0; c < tex->copies; ++c)
			for (l = 0; l < tex->levels; ++l) {
				level_layout(tex, l, &row, &rows);
				fill_texture(tex->ram + c * tex->bytes + level_offset(tex, l), tex->psm, row, rows, tex->swizzled,
					t * 11 + c * 3 + l);
			}
		sceKernelDcacheWritebackInvalidateRange(tex->ram, tex->bytes * tex->copies);
	}
	make_palettes();
}

static const unsigned char *bind_texture(int i)
{
	return s_tex[TX_T8_128].ram + i * s_tex[TX_T8_128].bytes;
}

/* ------------------------------------------------------------------ the tests */

enum { FILTER_BILINEAR, FILTER_LINEAR_NO_MIP, FILTER_TRILINEAR };
enum { CLUT_VRAM_8888, CLUT_RAM_8888, CLUT_RAM_5650, CLUT_CSA_5650 };
enum {
	PER_DRAW_NONE, PER_DRAW_CLUT_8888, PER_DRAW_CLUT_5650, PER_DRAW_CSA,
	PER_DRAW_BIND_IMAGE, PER_DRAW_BIND_LIBGU, PER_DRAW_BIND_RAW, PER_DRAW_BIND_CALL, PER_DRAW_BIND_NOFLUSH
};
enum { TEXFUNC_MODULATE, TEXFUNC_DECAL, TEXFUNC_REPLACE, TEXFUNC_ADD, TEXFUNC_RGBA, TEXFUNC_DOUBLE, TEXFUNC_SCALE_OFFSET };

#define LAYER(tx)    .layout = TL_LAYER, .texture = (tx)
#define SWITCH(tx)   .layout = TL_SWITCH, .texture = (tx)

const TexTest g_tex_tests[] = {
	/* 1. Palette switching (X layout; T8 or T4 128x128) and CLUT format fill rate (FT8 layout) */
	{ "P32r",   "T8, 8888 CLUT reloaded every draw",       "CLUT 8888 256 reload/draw", SWITCH(TX_T8_128), .clut = CLUT_RAM_8888, .per_draw = PER_DRAW_CLUT_8888, .may_be_stale = 1 },
	{ "P16r",   "T8, 5650 CLUT reloaded every draw",       "CLUT 5650 256 reload/draw", SWITCH(TX_T8_128), .clut = CLUT_RAM_5650, .per_draw = PER_DRAW_CLUT_5650, .may_be_stale = 1 },
	{ "P4csa",  "T4, 32 palettes loaded once, CSA/draw",   "CSA switch/draw",           SWITCH(TX_T4_128), .clut = CLUT_CSA_5650, .per_draw = PER_DRAW_CSA, .may_be_stale = 1 },
	{ "P4one",  "T4, one palette (CSA 0), no switching",   "CSA fixed",                 SWITCH(TX_T4_128), .clut = CLUT_CSA_5650 },
	{ "Pshare", "T8, one 8888 CLUT, no reload",            "CLUT 8888 once",            SWITCH(TX_T8_128) },
	{ "PF16",   "T8 256, 5650 CLUT, FT8 layout",           "CLUT 5650",                 LAYER(TX_T8_256), .clut = CLUT_RAM_5650 },
	{ "PF32",   "T8 256, 8888 CLUT, FT8 layout",           "CLUT 8888",                 LAYER(TX_T8_256), .clut = CLUT_RAM_8888 },
	/* 2. Bind cost (X layout): a different T8 128x128 texture before every draw */
	{ "Bonce",  "one texture, bound once",                 "bound once",                SWITCH(TX_T8_128) },
	{ "Bimg",   "sceGuTexImage every draw (as X8)",        "TBP+TBW+TSIZE+TFLUSH",      SWITCH(TX_T8_128), .per_draw = PER_DRAW_BIND_IMAGE },
	{ "Blibgu", "sceGuTexMode + sceGuTexImage every draw", "TMODE+TPF+2 TFLUSH",        SWITCH(TX_T8_128), .per_draw = PER_DRAW_BIND_LIBGU },
	{ "Braw",   "raw TBP0/TBW0/TSIZE0 + one TFLUSH",       "raw, 1 TFLUSH",             SWITCH(TX_T8_128), .per_draw = PER_DRAW_BIND_RAW },
	{ "Bcall",  "prebuilt bind packet via CALL",           "CALL bind packet",          SWITCH(TX_T8_128), .per_draw = PER_DRAW_BIND_CALL },
	{ "Bnofl",  "raw TBP0/TBW0, no TFLUSH",                "raw, no TFLUSH",            SWITCH(TX_T8_128), .per_draw = PER_DRAW_BIND_NOFLUSH, .may_be_stale = 1 },
	/* 3. Mipmaps at 1:1: is it the cache split? (T8 256 unless noted) */
	{ "D0",     "MXL 0 (FT8)",                             "MXL0",                      LAYER(TX_T8_256) },
	{ "D1auto", "MXL 1, auto LOD, mip filter",             "MXL1 auto",                 LAYER(TX_T8_256), .levels = 2 },
	{ "D1lin",  "MXL 1, non-mip LINEAR filter",            "MXL1 filter LINEAR",        LAYER(TX_T8_256), .levels = 2, .filter = FILTER_LINEAR_NO_MIP },
	{ "D1fix0", "MXL 1, fixed LOD 0",                      "MXL1 const LOD 0",          LAYER(TX_T8_256), .levels = 2, .lod_mode = GU_TEXTURE_CONST },
	{ "D0s32",  "T8 32x32, MXL 0",                         "MXL0 small",                LAYER(TX_T8_32) },
	{ "D1s32",  "T8 32x32 + 16x16 level, MXL 1",           "MXL1 small",                LAYER(TX_T8_32), .levels = 2 },
	{ "D2auto", "2 texels/px, full chain, auto (M2bm)",    "MXL4 auto span 2",          LAYER(TX_T8_256), .levels = 5, .span = 2 },
	{ "D2cpu",  "level 1 bound as level 0, MXL 0",         "CPU picks level 1",         LAYER(TX_T8_256), .first_level = 1 },
	/* 4. LOD bias and modes: T8 256, full chain (MXL 4), 1:1 */
	{ "Lb0",    "auto, bias 0 (M1bm)",                     "auto bias 0",               LAYER(TX_T8_256), .levels = 5 },
	{ "Lb025",  "auto, bias +0.25",                        "auto bias 0.25",            LAYER(TX_T8_256), .levels = 5, .lod_bias = 0.25f },
	{ "Lb05",   "auto, bias +0.5",                         "auto bias 0.5",             LAYER(TX_T8_256), .levels = 5, .lod_bias = 0.5f },
	{ "Lb1",    "auto, bias +1",                           "auto bias 1",               LAYER(TX_T8_256), .levels = 5, .lod_bias = 1.0f },
	{ "Lfix1",  "fixed level 1",                           "const LOD 1",               LAYER(TX_T8_256), .levels = 5, .lod_mode = GU_TEXTURE_CONST, .lod_bias = 1.0f },
	{ "Lslope", "slope mode, slope 1",                     "slope 1",                   LAYER(TX_T8_256), .levels = 5, .lod_mode = GU_TEXTURE_SLOPE, .lod_slope = 1.0f },
	{ "L8cut",  "8 texels/px, chain 256..16 (ours)",       "chain to 16 px, span 8",    LAYER(TX_T8_256), .levels = 5, .span = 8 },
	{ "L8full", "8 texels/px, chain 256..2, GIM padding",  "chain to 2 px, span 8",     LAYER(TX_T8_256_FULL), .levels = 8, .span = 8 },
	/* 5. Formats: 256x256 in RAM, 1:1, swizzled where allowed */
	{ "FD1",    "DXT1 256x256, 32 KB",                     "DXT1",                      LAYER(TX_DXT1_256) },
	{ "FD1x32", "DXT1 32x32, 512 bytes: fits the cache",   "DXT1 small",                LAYER(TX_DXT1_32) },
	{ "FD1V",   "DXT1 256x256 in VRAM",                    "DXT1 VRAM",                 LAYER(TX_DXT1_256), .in_vram = 1 },
	{ "FD1ext", "DXT1 256x256, EXT bit set",               "DXT1 EXT",                  LAYER(TX_DXT1_256), .dxt_ext = 1 },
	{ "FD3",    "DXT3 256x256, 64 KB",                     "DXT3",                      LAYER(TX_DXT3_256) },
	{ "FD5",    "DXT5 256x256, 64 KB",                     "DXT5",                      LAYER(TX_DXT5_256) },
	{ "F4444",  "4444 256x256, 128 KB",                    "4444",                      LAYER(TX_4444_256) },
	{ "F5551",  "5551 256x256, 128 KB",                    "5551",                      LAYER(TX_5551_256) },
	{ "FT16",   "T16 256x256, 128 KB, 8888 CLUT",          "T16",                       LAYER(TX_T16_256) },
	{ "FT32",   "T32 256x256, 256 KB, 8888 CLUT",          "T32",                       LAYER(TX_T32_256) },
	/* 6. Texture in VRAM or RAM while the frame buffer is busy (blend + depth on) */
	{ "VT8r",   "T8 256 in RAM, blend + depth",            "T8 RAM, FB load",           LAYER(TX_T8_256), .blend = 1, .depth = 1 },
	{ "VT8v",   "T8 256 in VRAM, blend + depth",           "T8 VRAM, FB load",          LAYER(TX_T8_256), .in_vram = 1, .blend = 1, .depth = 1 },
	{ "V88r",   "8888 256 in RAM, blend + depth",          "8888 RAM, FB load",         LAYER(TX_8888_256), .blend = 1, .depth = 1 },
	{ "V88v",   "8888 256 in VRAM, blend + depth",         "8888 VRAM, FB load",        LAYER(TX_8888_256), .in_vram = 1, .blend = 1, .depth = 1 },
	{ "Vclut",  "T8 256 in RAM, CLUT in RAM, blend+depth", "CLUT RAM, FB load",         LAYER(TX_T8_256), .clut = CLUT_RAM_8888, .blend = 1, .depth = 1 },
	/* 7. Trilinear: T8 256, full chain */
	{ "Tri1",   "trilinear, 1 texel/px",                   "LINEAR_MIPMAP_LINEAR",      LAYER(TX_T8_256), .levels = 5, .filter = FILTER_TRILINEAR },
	{ "Tri2",   "trilinear, 2 texels/px",                  "LINEAR_MIPMAP_LINEAR",      LAYER(TX_T8_256), .levels = 5, .filter = FILTER_TRILINEAR, .span = 2 },
	{ "Tri4",   "trilinear, 4 texels/px",                  "LINEAR_MIPMAP_LINEAR",      LAYER(TX_T8_256), .levels = 5, .filter = FILTER_TRILINEAR, .span = 4 },
	/* 8. Width not a power of two */
	{ "N480",   "T8 480x256 linear, TBW 480, TSIZE 512",   "NPOT linear",               LAYER(TX_T8_480_LINEAR) },
	{ "N512",   "T8 512x256 swizzled (padded)",            "POT swizzled",              LAYER(TX_T8_512) },
	/* 9. Texture function: T8 256, 1:1 */
	{ "TFmod",  "MODULATE, RGB (FT8)",                     "MODULATE RGB",              LAYER(TX_T8_256) },
	{ "TFdec",  "DECAL",                                   "DECAL",                     LAYER(TX_T8_256), .tex_func = TEXFUNC_DECAL },
	{ "TFrep",  "REPLACE",                                 "REPLACE",                   LAYER(TX_T8_256), .tex_func = TEXFUNC_REPLACE },
	{ "TFadd",  "ADD",                                     "ADD",                       LAYER(TX_T8_256), .tex_func = TEXFUNC_ADD },
	{ "TFrgba", "MODULATE, RGBA",                          "MODULATE RGBA",             LAYER(TX_T8_256), .tex_func = TEXFUNC_RGBA },
	{ "TFx2",   "MODULATE, colour doubling",               "MODULATE x2",               LAYER(TX_T8_256), .tex_func = TEXFUNC_DOUBLE },
	{ "TFso",   "MODULATE, texture offset on",             "offset 0.125,0.25",         LAYER(TX_T8_256), .tex_func = TEXFUNC_SCALE_OFFSET },
};
const int g_num_tex_tests = (int)(sizeof(g_tex_tests) / sizeof(g_tex_tests[0]));

BigResult g_tex_results[sizeof(g_tex_tests) / sizeof(g_tex_tests[0])];

const char *tex_texture_label(const TexTest *t)
{
	return s_tex[t->texture].label;
}

const char *tex_texture_place(const TexTest *t)
{
	return t->in_vram ? "VRAM" : "RAM";
}

static int levels_of(const TexTest *t)
{
	return t->levels ? t->levels : 1;
}

const char *tex_filter_label(const TexTest *t)
{
	if (t->filter == FILTER_TRILINEAR) return "linear_mip_linear";
	if (levels_of(t) > 1 && t->filter == FILTER_BILINEAR) return "linear_mip_nearest";
	return "linear";
}

/* ------------------------------------------------------------------ render state */

static int is_indexed(int psm)
{
	return psm == GU_PSM_T4 || psm == GU_PSM_T8 || psm == GU_PSM_T16 || psm == GU_PSM_T32;
}

static void set_clut(const TexTest *t)
{
	switch (t->clut) {
	case CLUT_RAM_8888:
		sceGuClutMode(GU_PSM_8888, 0, 0xFF, 0);
		sceGuClutLoad(256 * 4 / 32, s_pal32);
		break;
	case CLUT_RAM_5650:
		sceGuClutMode(GU_PSM_5650, 0, 0xFF, 0);
		sceGuClutLoad(256 * 2 / 32, s_pal16);
		break;
	case CLUT_CSA_5650:   /* all 32 palettes at once; CSA picks one: index = T4 texel | CSA << 4 */
		sceGuClutMode(GU_PSM_5650, 0, 0x0F, 0);
		sceGuClutLoad(CSA_PALETTES * 16 * 2 / 32, s_pal_csa);
		break;
	default:
		sceGuClutMode(GU_PSM_8888, 0, 0xFF, 0);
		sceGuClutLoad(256 * 4 / 32, (void *)(VRAM_UNCACHED + CLUT_OFS));
		break;
	}
}

/* Binds `levels` levels, starting at the test's first_level, as levels 0, 1, ... */
static void bind_levels(const TexTest *t, const TexTexture *info, const unsigned char *tex, int levels)
{
	int l, row, rows;
	for (l = 0; l < levels; ++l) {
		int src = t->first_level + l;
		level_layout(info, src, &row, &rows);
		sceGuTexImage(l, info->width >> src, info->height >> src, row, tex + level_offset(info, src));
	}
}

static void set_tex_func(const TexTest *t)
{
	switch (t->tex_func) {
	case TEXFUNC_DECAL:   sceGuTexFunc(GU_TFX_DECAL, GU_TCC_RGB); break;
	case TEXFUNC_REPLACE: sceGuTexFunc(GU_TFX_REPLACE, GU_TCC_RGB); break;
	case TEXFUNC_ADD:     sceGuTexFunc(GU_TFX_ADD, GU_TCC_RGB); break;
	case TEXFUNC_RGBA:    sceGuTexFunc(GU_TFX_MODULATE, GU_TCC_RGBA); break;
	case TEXFUNC_DOUBLE:  /* raw, so libgu's own state keeps doubling off for the other suites */
		sceGuSendCommandi(GE_CMD_TFUNC, GU_TFX_MODULATE | (GU_TCC_RGB << 8) | (1 << 16));
		break;
	default:              sceGuTexFunc(GU_TFX_MODULATE, GU_TCC_RGB); break;
	}
}

/*
 * big_base_state() (targets, culling, depth, matrices, clear), then the texture state of
 * test t. `tex` = the texture bound for the whole pass.
 */
static void apply_tex_state(const void *test, const unsigned char *tex)
{
	const TexTest *t = (const TexTest *)test;
	const TexTexture *info = &s_tex[t->texture];
	const int levels = levels_of(t);
	/* Non-square textures: scale v so that both axes are 1:1 (UVs are made for the width). */
	const float scale_v = (float)(info->width >> t->first_level) / (float)(info->height >> t->first_level);

	big_base_state(0, t->depth);
	sceGuStart(GU_DIRECT, g_setup_list);
	sceGuColor(0xFFFFFFFF);   /* white: MODULATE shows the texels unchanged */
	sceGuEnable(GU_TEXTURE_2D);
	/* The format goes first: a CLUT load fails while the format is DXT1. */
	sceGuTexMode(info->psm | (t->dxt_ext ? DXT_EXT_BIT : 0), levels - 1, 0, info->swizzled);
	if (is_indexed(info->psm)) set_clut(t);
	bind_levels(t, info, tex, levels);
	sceGuTexLevelMode(t->lod_mode, t->lod_bias);
	if (t->lod_mode == GU_TEXTURE_SLOPE) sceGuTexSlope(t->lod_slope);
	set_tex_func(t);
	if (t->filter == FILTER_TRILINEAR) sceGuTexFilter(GU_LINEAR_MIPMAP_LINEAR, GU_LINEAR);
	else if (levels > 1 && t->filter == FILTER_BILINEAR) sceGuTexFilter(GU_LINEAR_MIPMAP_NEAREST, GU_LINEAR);
	else sceGuTexFilter(GU_LINEAR, GU_LINEAR);
	sceGuTexWrap(GU_REPEAT, GU_REPEAT);
	sceGuTexScale(1.0f, scale_v);
	if (t->tex_func == TEXFUNC_SCALE_OFFSET) sceGuTexOffset(0.125f, 0.25f);
	else sceGuTexOffset(0.0f, 0.0f);
	sceGuBlendFunc(GU_ADD, GU_FIX, GU_FIX, BLEND_HALF, BLEND_HALF);
	if (t->blend) sceGuEnable(GU_BLEND);
	sceGuFinish();
	sceGuSync(0, 0);
}

/* Leaves the state the other suites expect: no blend, LOD auto 0, scale 1, a non-DXT format. */
static void reset_tex_state(void)
{
	sceGuStart(GU_DIRECT, g_setup_list);
	sceGuDisable(GU_BLEND);
	sceGuTexMode(GU_PSM_T8, 0, 0, 1);
	sceGuTexLevelMode(GU_TEXTURE_AUTO, 0.0f);
	sceGuTexFunc(GU_TFX_MODULATE, GU_TCC_RGB);
	sceGuTexScale(1.0f, 1.0f);
	sceGuTexOffset(0.0f, 0.0f);
	sceGuFinish();
	sceGuSync(0, 0);
}

/* ------------------------------------------------------------------ what the list does before every draw */

static unsigned int __attribute__((aligned(16))) s_bind_packets[BIND_TEXTURES][16];

/* One CALL list per texture: TBP0, TBW0, TSIZE0, TFLUSH, RET (sceGuTexImage + the end of a CALL list). */
static void make_bind_packets(void)
{
	int i;
	for (i = 0; i < BIND_TEXTURES; ++i) {
		sceGuStart(GU_CALL, s_bind_packets[i]);
		sceGuTexImage(0, 128, 128, 128, bind_texture(i));
		sceGuFinish();
	}
}

static void raw_bind(const unsigned char *tex, int flush)
{
	unsigned addr = (unsigned)tex;
	sceGuSendCommandi(GE_CMD_TBP0, (int)(addr & 0xFFFFFF));
	sceGuSendCommandi(GE_CMD_TBW0, (int)(((addr >> 8) & 0x0F0000) | 128));
	if (flush) {
		sceGuSendCommandi(GE_CMD_TSIZE0, (7 << 8) | 7);   /* 128 x 128 */
		sceGuSendCommandi(GE_CMD_TFLUSH, 0);
	}
}

static void before_draw(int draw, const void *ctx)
{
	const TexTest *t = (const TexTest *)ctx;
	switch (t->per_draw) {
	case PER_DRAW_CLUT_8888:    sceGuClutLoad(256 * 4 / 32, s_pal32 + (draw % PALETTES) * 256); break;
	case PER_DRAW_CLUT_5650:    sceGuClutLoad(256 * 2 / 32, s_pal16 + (draw % PALETTES) * 256); break;
	case PER_DRAW_CSA:          sceGuClutMode(GU_PSM_5650, 0, 0x0F, draw % CSA_PALETTES); break;
	case PER_DRAW_BIND_IMAGE:   sceGuTexImage(0, 128, 128, 128, bind_texture(draw % BIND_TEXTURES)); break;
	case PER_DRAW_BIND_LIBGU:
		sceGuTexMode(GU_PSM_T8, 0, 0, 1);
		sceGuTexImage(0, 128, 128, 128, bind_texture(draw % BIND_TEXTURES));
		break;
	case PER_DRAW_BIND_RAW:     raw_bind(bind_texture(draw % BIND_TEXTURES), 1); break;
	case PER_DRAW_BIND_CALL:    sceGuCallList(s_bind_packets[draw % BIND_TEXTURES]); break;
	case PER_DRAW_BIND_NOFLUSH: raw_bind(bind_texture(draw % BIND_TEXTURES), 0); break;
	default: break;
	}
}

/* ------------------------------------------------------------------ running a test */

/* Puts the texture in place and bakes the pass. Returns why the test cannot run, or NULL. */
static const char *prepare_tex_test(const TexTest *t, BigResult *r, const unsigned char **pass_texture)
{
	const TexTexture *info = &s_tex[t->texture];
	const int span = t->span ? t->span : 1;
	const int tex_size = info->width >> t->first_level;

	big_pool_reset();
	*pass_texture = info->ram;
	if (!info->ram || !s_pal32 || !s_pal16 || !s_pal_csa) return "no RAM for the texture";
	if (t->in_vram) {
		*pass_texture = big_pool_copy(info->ram, info->bytes);
		if (!*pass_texture) {
			g_big_vram_overflow = 1;
			return "no VRAM";
		}
	}
	if (t->per_draw == PER_DRAW_BIND_CALL) make_bind_packets();
	if (t->layout == TL_SWITCH)
		return big_bake_grid(CELL, span, tex_size, 1, SWITCH_LAYERS, t->per_draw ? before_draw : NULL, t, r);
	return big_bake_grid(CELL, span, tex_size, 0, 1, NULL, NULL, r);
}

static void run_tex_test(int i)
{
	const TexTest *t = &g_tex_tests[i];
	BigResult *r = &g_tex_results[i];
	const unsigned char *tex;
	char status[64];

	snprintf(status, sizeof(status), "running %s (%d/%d)...", t->id, i + 1, g_num_tex_tests);
	print_tex_formats(i, status);
	memset(r, 0, sizeof(*r));
	r->coverage_expected = BIG_AREA_COVERAGE;
	r->skip_reason = prepare_tex_test(t, r, &tex);
	if (r->skip_reason) return;
	big_measure(r, apply_tex_state, t, tex, 0, 1);
}

/* Runs the whole suite. The caller prints and logs the results. */
void run_tex_formats(void)
{
	int i;
	memset(g_tex_results, 0, sizeof(g_tex_results));
	g_big_vram_peak = 0;
	g_big_vram_overflow = 0;
	g_big_list_peak = 0;
	pspDebugScreenClear();
	set_clock(0);
	print_tex_formats(0, "making textures...");
	make_textures();
	calibrate_face();
	for (i = 0; i < g_num_tex_tests && !g_exit; ++i)
		run_tex_test(i);
	reset_tex_state();
	make_big_texture();   /* the pool overwrote the main table's 256x256 texture in VRAM */
	set_clock(0);
}
