/*
 * Vertex formats: what each vertex component costs the GE, at 8-bit, 16-bit and float precision,
 * and what the smaller formats cost in position precision.
 *
 * Why: the main table compares whole vertex layouts (rows A-E: 6, 8, 10 and 36 bytes), so the
 * position width, UVs, colour, normals and the texture all change at once. Build 10 on a
 * PSP-3008 at 333 MHz gave: s16 position only 34.3 M triangles/s with every triangle culled and
 * 22.7 visible (2 px); u8 uv + s16 position + T8 texture 16.8; the SPP 10-byte vertex 15.7; the
 * float 36-byte vertex + texture 10.5. This suite changes one thing at a time on one mesh:
 *  1. position only, s8 / s16 / f32 (P rows), all culled ("c": vertex fetch + transform, no
 *     pixels) and visible 2 px triangles (as row B);
 *  2. the same in main RAM (R rows): row H ran slower from RAM than row D from VRAM;
 *  3. one component on top of the s16 position (U uv, C colour, N normal, W skinning weights) and
 *     the "full" sets F8 / F16 / Ff (uv + normal + position, all 8-bit, all 16-bit, all float),
 *     visible and all culled;
 *  4. the UV rows again with a small texture on (Ut rows), because without a texture the GE may
 *     fetch the UVs and never use them;
 *  5. through mode (GU_TRANSFORM_2D): s16 and f32 triangles and sprites (D rows);
 *  6. a precision page: a terrain of two 50 m tiles drawn with s8, s16 and f32 positions side by
 *     side, with the position error of typical objects and the cracks along the tile seam.
 *
 * The mesh is the carpet of main-table rows A and B: 64 strips of 120 cells of 2 px, 15,360
 * triangles in a 240x128 px rectangle at (8,8). Every format draws exactly the same triangles:
 * the positions are whole pixels relative to the carpet centre, and the model matrix scales
 * them back (s8 is read as value/128 and s16 as value/32768 in transform mode, so the matrix
 * scales by 128 or 32768; f32 by 1). The whole carpet is shifted by a quarter pixel, so that
 * no edge lies exactly on a pixel sample point and the formats cannot differ by rounding.
 *
 * Vertex layout (the rule PPSSPP's vertex decoder follows, from the GE documentation): the
 * components are stored in the order weights, uv, colour, normal, position; each component
 * starts at a multiple of its own element size (1, 2 or 4 bytes; 4 for a 32-bit colour), and
 * the vertex size is rounded up to the largest element size. vtx_layout() computes it from the
 * vertex type; the writer below puts every component at the computed offset. The check that
 * the layout is right is the picture: every visible row must cover exactly the pixels of the
 * s16 reference (mask_mismatch_px; the verdict is "ok" up to 1% of the reference pixels), and
 * every all-culled row must draw no pixel at all. Each strip starts on a 16-byte boundary.
 *
 * State: the same for every row, as main-table row B: no texture (except the Ut rows), no
 * lighting, no blending, no depth test, 5650 target, culling on with the calibrated front face
 * (flipped for the "c" rows), material colour 0xFF20C0FF. Normals are fetched but not used
 * (lighting is off; the cost model measures lights). The W rows skin with identity bone
 * matrices and the first weight at 1.0, so the picture does not change. The Ut rows bind a T4
 * 32x32 texture (512 bytes, swizzled, in VRAM, nearest): it stays in the 8 KB texture cache, so
 * those rows add the cost of texturing each pixel, never a texture-memory cost.
 *
 * Timing: the big-scene method (bigscene.c): one pass baked into a CALL list, passes per run
 * chosen for about 250 ms, one warm-up, 3 timed runs up to sceGuSync, best and median.
 */
#include <pspkernel.h>
#include <pspdebug.h>
#include <pspgu.h>
#include <pspgum.h>
#include <math.h>
#include <stdio.h>
#include <string.h>
#include "gebench.h"

#define SHOW_FRAMES      5          /* each row's picture for 1/12 s */
#define RAM_MESH_BYTES   (VRAM_END - MESH_OFS)   /* size of g_ram_mesh */

/* The carpet: as main-table rows A and B. */
#define CARPET_X0     8
#define CARPET_Y0     8
#define CARPET_CELL   2
#define CARPET_COLS   120
#define CARPET_ROWS   64
#define CARPET_CX     (CARPET_X0 + CARPET_COLS * CARPET_CELL / 2)    /* 128: positions are relative to it */
#define CARPET_CY     (CARPET_Y0 + CARPET_ROWS * CARPET_CELL / 2)    /* 72 */
#define CARPET_COVERAGE (100.0f * (CARPET_COLS * CARPET_CELL) * (CARPET_ROWS * CARPET_CELL) / (SCR_W * SCR_H))
#define SUBPIXEL_SHIFT  0.25f       /* px: keeps every edge away from the pixel sample points */

/* The fields of a vertex type (pspgu.h: GU_TEXTURE_SHIFT etc.). */
#define VT_UV(v)        ((v) & 3)
#define VT_COLOR(v)     (((v) >> 2) & 7)
#define VT_NORMAL(v)    (((v) >> 5) & 3)
#define VT_POS(v)       (((v) >> 7) & 3)
#define VT_WEIGHT(v)    (((v) >> 9) & 3)
#define VT_NWEIGHTS(v)  ((((v) >> 14) & 7) + 1)
#define VT_THROUGH(v)   (((v) >> 23) & 1)

enum { F_NONE, F_8, F_16, F_FLOAT };   /* the 2-bit width code of uv, normal, position, weights */

#define T4_SIZE   32
#define T4_BYTES  (T4_SIZE * T4_SIZE / 2)

/* ------------------------------------------------------------------ the tests */

#define POS8   (GU_VERTEX_8BIT | GU_TRANSFORM_3D)
#define POS16  (GU_VERTEX_16BIT | GU_TRANSFORM_3D)
#define POSF   (GU_VERTEX_32BITF | GU_TRANSFORM_3D)
#define FULL8  (GU_TEXTURE_8BIT | GU_NORMAL_8BIT | GU_VERTEX_8BIT | GU_TRANSFORM_3D)
#define FULL16 (GU_TEXTURE_16BIT | GU_NORMAL_16BIT | GU_VERTEX_16BIT | GU_TRANSFORM_3D)
#define FULLF  (GU_TEXTURE_32BITF | GU_NORMAL_32BITF | GU_VERTEX_32BITF | GU_TRANSFORM_3D)
#define SKIN(n) (GU_WEIGHTS(n) | GU_WEIGHT_8BIT | POS16)

#define CULLED   .all_culled = 1
#define IN_RAM   .in_ram = 1

const VtxTest g_vtx_tests[] = {
	/* 1. Position only, vertices in VRAM: all culled, then visible 2 px */
	{ "P8c",   "s8 pos, all culled",              "s8 pos",          VG_POS, POS8,  CULLED },
	{ "P16c",  "s16 pos, all culled (as A)",      "s16 pos",         VG_POS, POS16, CULLED },
	{ "Pfc",   "f32 pos, all culled",             "f32 pos",         VG_POS, POSF,  CULLED },
	{ "P8",    "s8 pos, visible 2 px",            "s8 pos",          VG_POS, POS8 },
	{ "P16",   "s16 pos, visible 2 px (as B)",    "s16 pos",         VG_POS, POS16 },
	{ "Pf",    "f32 pos, visible 2 px",           "f32 pos",         VG_POS, POSF },
	/* 2. The same, vertices in main RAM */
	{ "P8cR",  "s8 pos, all culled, RAM",         "s8 pos RAM",      VG_POS, POS8,  CULLED, IN_RAM },
	{ "P16cR", "s16 pos, all culled, RAM (AR)",   "s16 pos RAM",     VG_POS, POS16, CULLED, IN_RAM },
	{ "PfcR",  "f32 pos, all culled, RAM",        "f32 pos RAM",     VG_POS, POSF,  CULLED, IN_RAM },
	{ "P8R",   "s8 pos, visible, RAM",            "s8 pos RAM",      VG_POS, POS8,  IN_RAM },
	{ "P16R",  "s16 pos, visible, RAM (BR)",      "s16 pos RAM",     VG_POS, POS16, IN_RAM },
	{ "PfR",   "f32 pos, visible, RAM",           "f32 pos RAM",     VG_POS, POSF,  IN_RAM },
	/* 3. One component on top of the s16 position, visible 2 px ... */
	{ "U8",    "u8 uv + s16 pos",                 "+uv u8",          VG_COMPONENT, GU_TEXTURE_8BIT | POS16 },
	{ "U16",   "u16 uv + s16 pos",                "+uv u16",         VG_COMPONENT, GU_TEXTURE_16BIT | POS16 },
	{ "Uf",    "f32 uv + s16 pos",                "+uv f32",         VG_COMPONENT, GU_TEXTURE_32BITF | POS16 },
	{ "C565",  "5650 colour + s16 pos",           "+colour 5650",    VG_COMPONENT, GU_COLOR_5650 | POS16 },
	{ "C551",  "5551 colour + s16 pos",           "+colour 5551",    VG_COMPONENT, GU_COLOR_5551 | POS16 },
	{ "C444",  "4444 colour + s16 pos",           "+colour 4444",    VG_COMPONENT, GU_COLOR_4444 | POS16 },
	{ "C888",  "8888 colour + s16 pos",           "+colour 8888",    VG_COMPONENT, GU_COLOR_8888 | POS16 },
	{ "N8",    "s8 normal + s16 pos",             "+normal s8",      VG_COMPONENT, GU_NORMAL_8BIT | POS16 },
	{ "N16",   "s16 normal + s16 pos",            "+normal s16",     VG_COMPONENT, GU_NORMAL_16BIT | POS16 },
	{ "Nf",    "f32 normal + s16 pos",            "+normal f32",     VG_COMPONENT, GU_NORMAL_32BITF | POS16 },
	{ "W1",    "1 u8 weight (skinning) + s16",    "+1 weight u8",    VG_COMPONENT, SKIN(1) },
	{ "W4",    "4 u8 weights (skinning) + s16",   "+4 weights u8",   VG_COMPONENT, SKIN(4) },
	{ "F8",    "full s8: u8 uv, s8 nrm, s8 pos",  "full 8-bit",      VG_COMPONENT, FULL8 },
	{ "F16",   "full s16: uv, normal, pos",       "full 16-bit",     VG_COMPONENT, FULL16 },
	{ "Ff",    "full f32: uv, normal, pos",       "full float",      VG_COMPONENT, FULLF },
	/* ... and all culled */
	{ "U8c",   "u8 uv + s16 pos, culled",         "+uv u8",          VG_COMPONENT, GU_TEXTURE_8BIT | POS16, CULLED },
	{ "U16c",  "u16 uv + s16 pos, culled",        "+uv u16",         VG_COMPONENT, GU_TEXTURE_16BIT | POS16, CULLED },
	{ "Ufc",   "f32 uv + s16 pos, culled",        "+uv f32",         VG_COMPONENT, GU_TEXTURE_32BITF | POS16, CULLED },
	{ "C565c", "5650 colour + s16, culled",       "+colour 5650",    VG_COMPONENT, GU_COLOR_5650 | POS16, CULLED },
	{ "C551c", "5551 colour + s16, culled",       "+colour 5551",    VG_COMPONENT, GU_COLOR_5551 | POS16, CULLED },
	{ "C444c", "4444 colour + s16, culled",       "+colour 4444",    VG_COMPONENT, GU_COLOR_4444 | POS16, CULLED },
	{ "C888c", "8888 colour + s16, culled",       "+colour 8888",    VG_COMPONENT, GU_COLOR_8888 | POS16, CULLED },
	{ "N8c",   "s8 normal + s16 pos, culled",     "+normal s8",      VG_COMPONENT, GU_NORMAL_8BIT | POS16, CULLED },
	{ "N16c",  "s16 normal + s16 pos, culled",    "+normal s16",     VG_COMPONENT, GU_NORMAL_16BIT | POS16, CULLED },
	{ "Nfc",   "f32 normal + s16 pos, culled",    "+normal f32",     VG_COMPONENT, GU_NORMAL_32BITF | POS16, CULLED },
	{ "W1c",   "1 u8 weight + s16, culled",       "+1 weight u8",    VG_COMPONENT, SKIN(1), CULLED },
	{ "W4c",   "4 u8 weights + s16, culled",      "+4 weights u8",   VG_COMPONENT, SKIN(4), CULLED },
	{ "F8c",   "full s8, culled",                 "full 8-bit",      VG_COMPONENT, FULL8, CULLED },
	{ "F16c",  "full s16, culled",                "full 16-bit",     VG_COMPONENT, FULL16, CULLED },
	{ "Ffc",   "full f32, culled",                "full float",      VG_COMPONENT, FULLF, CULLED },
	/* 4. The UV rows with a T4 32x32 texture on (resident in the texture cache) */
	{ "Ut0",   "s16 pos, T4 texture, no uv",      "tex, no uv",      VG_TEXTURED, POS16, .textured = 1 },
	{ "Ut8",   "u8 uv + s16 pos, T4 texture",     "tex, uv u8",      VG_TEXTURED, GU_TEXTURE_8BIT | POS16, .textured = 1 },
	{ "Ut16",  "u16 uv + s16 pos, T4 texture",    "tex, uv u16",     VG_TEXTURED, GU_TEXTURE_16BIT | POS16, .textured = 1 },
	{ "Utf",   "f32 uv + s16 pos, T4 texture",    "tex, uv f32",     VG_TEXTURED, GU_TEXTURE_32BITF | POS16, .textured = 1 },
	/* 5. Through mode (screen coordinates, no transform, no culling) */
	{ "Dt16",  "2D s16 triangles 2 px",           "2D s16 strips",   VG_2D, GU_VERTEX_16BIT | GU_TRANSFORM_2D },
	{ "Dtf",   "2D f32 triangles 2 px",           "2D f32 strips",   VG_2D, GU_VERTEX_32BITF | GU_TRANSFORM_2D },
	{ "Ds16",  "2D s16 sprites 2x2 px",           "2D s16 sprites",  VG_2D, GU_VERTEX_16BIT | GU_TRANSFORM_2D, .sprites = 1 },
	{ "Dsf",   "2D f32 sprites 2x2 px",           "2D f32 sprites",  VG_2D, GU_VERTEX_32BITF | GU_TRANSFORM_2D, .sprites = 1 },
};
const int g_num_vtx_tests = (int)(sizeof(g_vtx_tests) / sizeof(g_vtx_tests[0]));

VtxResult g_vtx_results[sizeof(g_vtx_tests) / sizeof(g_vtx_tests[0])];
PrecisionResult g_vtx_precision;

/* The references of the picture check: the s16 carpet in 3D and in through mode. */
static const VtxTest s_ref_3d = { "ref3D", "reference", "-", VG_POS, POS16 };
static const VtxTest s_ref_2d = { "ref2D", "reference", "-", VG_2D, GU_VERTEX_16BIT | GU_TRANSFORM_2D };

int vtx_pages(void)
{
	return (g_num_vtx_tests + VTX_ROWS_PER_PAGE - 1) / VTX_ROWS_PER_PAGE + 1;   /* + the precision page */
}

const char *vtx_texture_label(const VtxTest *t)
{
	return t->textured ? "T4 32 swz" : "none";
}

/* ------------------------------------------------------------------ vertex layout */

/* Puts one component at the next multiple of `align`; returns its offset. */
static int place(int *ofs, int *biggest, int align, int bytes)
{
	int at = (*ofs + align - 1) & ~(align - 1);
	*ofs = at + bytes;
	if (align > *biggest) *biggest = align;
	return at;
}

/*
 * The byte layout the GE uses for vertex type `vtype`: order weights, uv, colour, normal,
 * position; each component aligned to its element size; the size rounded up to the largest.
 */
void vtx_layout(int vtype, VtxLayout *l)
{
	static const int elem[4] = { 0, 1, 2, 4 };          /* element size of a 2-bit width code */
	static const int colour[8] = { 0, 0, 0, 0, 2, 2, 2, 4 };
	int ofs = 0, biggest = 1;

	l->weights = VT_WEIGHT(vtype) ? VT_NWEIGHTS(vtype) : 0;
	l->weight_ofs = l->uv_ofs = l->color_ofs = l->normal_ofs = l->pos_ofs = -1;
	if (l->weights)
		l->weight_ofs = place(&ofs, &biggest, elem[VT_WEIGHT(vtype)], elem[VT_WEIGHT(vtype)] * l->weights);
	if (VT_UV(vtype))
		l->uv_ofs = place(&ofs, &biggest, elem[VT_UV(vtype)], 2 * elem[VT_UV(vtype)]);
	if (VT_COLOR(vtype))
		l->color_ofs = place(&ofs, &biggest, colour[VT_COLOR(vtype)], colour[VT_COLOR(vtype)]);
	if (VT_NORMAL(vtype))
		l->normal_ofs = place(&ofs, &biggest, elem[VT_NORMAL(vtype)], 3 * elem[VT_NORMAL(vtype)]);
	if (VT_POS(vtype))
		l->pos_ofs = place(&ofs, &biggest, elem[VT_POS(vtype)], 3 * elem[VT_POS(vtype)]);
	l->stride = (ofs + biggest - 1) & ~(biggest - 1);
}

/* ------------------------------------------------------------------ writing vertices */

/* Three values in width code `fmt`: F_8 (s8), F_16 (s16) or F_FLOAT. The caller gives the stored values. */
static void put3(unsigned char *p, int fmt, float a, float b, float c)
{
	if (fmt == F_8) {
		signed char *s = (signed char *)p;
		s[0] = (signed char)a; s[1] = (signed char)b; s[2] = (signed char)c;
	} else if (fmt == F_16) {
		short *s = (short *)p;
		s[0] = (short)a; s[1] = (short)b; s[2] = (short)c;
	} else {
		float *f = (float *)p;
		f[0] = a; f[1] = b; f[2] = c;
	}
}

/* A colour that is never black in the 5650 target (the picture check counts non-black pixels). */
static void put_colour(unsigned char *p, int fmt, int col, int strip)
{
	unsigned r = 0x80u | ((unsigned)(col * 5) & 0x7F), g = (unsigned)(strip * 9) & 0xFF;
	unsigned b = 0x40u | ((unsigned)((col + strip) * 3) & 0x3F);
	switch (fmt) {
	case 4:  *(unsigned short *)p = (unsigned short)((r >> 3) | ((g >> 2) << 5) | ((b >> 3) << 11)); break;           /* 5650 */
	case 5:  *(unsigned short *)p = (unsigned short)(0x8000u | (r >> 3) | ((g >> 3) << 5) | ((b >> 3) << 10)); break; /* 5551 */
	case 6:  *(unsigned short *)p = (unsigned short)(0xF000u | (r >> 4) | ((g >> 4) << 4) | ((b >> 4) << 8)); break;  /* 4444 */
	default: *(unsigned int *)p = 0xFF000000u | (b << 16) | (g << 8) | r; break;                                        /* 8888 */
	}
}

/*
 * One carpet vertex of type `vtype` at (x, y): whole pixels relative to the carpet centre in 3D
 * (y down; the model matrix flips it), screen pixels in through mode. col / strip / bottom vary
 * the UVs and colours over the carpet, as write_format_vertex() in mesh.c.
 */
static void write_vertex(unsigned char *v, int vtype, const VtxLayout *l, float x, float y, int col, int strip,
	int bottom)
{
	int k;
	memset(v, 0, (size_t)l->stride);   /* padding bytes are zero */
	if (l->weights) {
		unsigned char *w = v + l->weight_ofs;
		for (k = 0; k < l->weights; ++k) {   /* the first weight 1.0, the others 0: skinning keeps the position */
			if (VT_WEIGHT(vtype) == F_8) w[k] = k ? 0 : 128;                       /* u8: 128 = 1.0 */
			else if (VT_WEIGHT(vtype) == F_16) ((unsigned short *)w)[k] = k ? 0 : 32768;
			else ((float *)w)[k] = k ? 0.0f : 1.0f;
		}
	}
	if (l->uv_ofs >= 0) {
		/* The same UVs in every width: u8 u, v; u16 = u8 x 256; float = u8 / 128. */
		unsigned u = (unsigned)(col * 8) & 0xFF, t = (unsigned)(strip * 8 + (bottom ? 8 : 0)) & 0xFF;
		unsigned char *p = v + l->uv_ofs;
		if (VT_UV(vtype) == F_8) { p[0] = (unsigned char)u; p[1] = (unsigned char)t; }
		else if (VT_UV(vtype) == F_16) { ((unsigned short *)p)[0] = (unsigned short)(u << 8); ((unsigned short *)p)[1] = (unsigned short)(t << 8); }
		else { ((float *)p)[0] = u / 128.0f; ((float *)p)[1] = t / 128.0f; }
	}
	if (l->color_ofs >= 0) put_colour(v + l->color_ofs, VT_COLOR(vtype), col, strip);
	if (l->normal_ofs >= 0) {   /* (0, 0, 1): s8 127, s16 32767, float 1.0 */
		int fmt = VT_NORMAL(vtype);
		put3(v + l->normal_ofs, fmt, 0.0f, 0.0f, fmt == F_8 ? 127.0f : fmt == F_16 ? 32767.0f : 1.0f);
	}
	put3(v + l->pos_ofs, VT_POS(vtype), x, y, 0.0f);
}

/* ------------------------------------------------------------------ the carpet */

typedef struct {
	int draws, verts_per_draw, prim;
	unsigned draw_bytes;        /* each draw starts on a 16-byte boundary */
	unsigned total_bytes;
} Carpet;

/*
 * The carpet of rows A/B in format `vtype`: one strip per row of cells (top, bottom, top, ...),
 * or for sprites one GU_SPRITES draw per row, a 2x2 px sprite per cell. Returns the bytes.
 */
static unsigned build_vtx_carpet(unsigned char *dst, int vtype, int sprites, Carpet *c)
{
	const int through = VT_THROUGH(vtype);
	const float ox = through ? 0.0f : (float)-CARPET_CX, oy = through ? 0.0f : (float)-CARPET_CY;
	VtxLayout l;
	int row, col;

	vtx_layout(vtype, &l);
	c->draws = CARPET_ROWS;
	c->verts_per_draw = sprites ? 2 * CARPET_COLS : 2 * (CARPET_COLS + 1);
	c->prim = sprites ? GU_SPRITES : GU_TRIANGLE_STRIP;
	c->draw_bytes = ((unsigned)(c->verts_per_draw * l.stride) + 15) & ~15u;
	c->total_bytes = c->draw_bytes * (unsigned)c->draws;
	if (c->total_bytes > RAM_MESH_BYTES) return 0;
	memset(dst, 0, c->total_bytes);
	for (row = 0; row < CARPET_ROWS; ++row) {
		unsigned char *p = dst + (unsigned)row * c->draw_bytes;
		float y_top = (float)(CARPET_Y0 + row * CARPET_CELL) + oy, y_bottom = y_top + CARPET_CELL;
		if (sprites) {
			for (col = 0; col < CARPET_COLS; ++col) {   /* top-left and bottom-right corner */
				float x = (float)(CARPET_X0 + col * CARPET_CELL) + ox;
				write_vertex(p, vtype, &l, x, y_top, col, row, 0); p += l.stride;
				write_vertex(p, vtype, &l, x + CARPET_CELL, y_bottom, col + 1, row, 1); p += l.stride;
			}
		} else {
			for (col = 0; col <= CARPET_COLS; ++col) {
				float x = (float)(CARPET_X0 + col * CARPET_CELL) + ox;
				write_vertex(p, vtype, &l, x, y_top, col, row, 0); p += l.stride;
				write_vertex(p, vtype, &l, x, y_bottom, col, row, 1); p += l.stride;
			}
		}
	}
	return c->total_bytes;
}

/* ------------------------------------------------------------------ render state */

static unsigned char __attribute__((aligned(64))) s_t4[T4_BYTES];   /* copied to the VRAM pool per row */

/*
 * The model matrix of the carpet: a position value v (s8 q/128, s16 q/32768, float as is) times
 * `unit` gives pixels from the carpet centre; then to normalized device coordinates (identity
 * view, ortho [-1,1] projection, as gestate.c), y flipped, shifted by SUBPIXEL_SHIFT.
 */
static void set_carpet_matrix(float unit)
{
	ScePspFMatrix4 m;
	memset(&m, 0, sizeof(m));
	m.x.x = unit / (SCR_W * 0.5f);
	m.y.y = -unit / (SCR_H * 0.5f);
	m.z.z = unit;
	m.w.x = ((float)CARPET_CX + SUBPIXEL_SHIFT - SCR_W * 0.5f) / (SCR_W * 0.5f);
	m.w.y = (SCR_H * 0.5f - (float)CARPET_CY - SUBPIXEL_SHIFT) / (SCR_H * 0.5f);
	m.w.w = 1.0f;
	sceGuSetMatrix(GU_MODEL, &m);
}

static float pos_unit(int vtype)
{
	return VT_POS(vtype) == F_8 ? 128.0f : VT_POS(vtype) == F_16 ? 32768.0f : 1.0f;
}

/* Row B's state (big_base_state), then this row's culling, model matrix, bones and texture. */
static void apply_vtx_state(const void *test, const unsigned char *tex)
{
	static const ScePspFMatrix4 identity = { {1,0,0,0}, {0,1,0,0}, {0,0,1,0}, {0,0,0,1} };
	const VtxTest *t = (const VtxTest *)test;
	int i;

	big_base_state(0, 0);
	sceGuStart(GU_DIRECT, g_setup_list);
	if (t->group == VG_2D) {
		sceGuDisable(GU_CULL_FACE);
	} else if (t->all_culled) {   /* as face_for() for row A: every triangle back-facing */
		sceGuEnable(GU_CULL_FACE);
		sceGuFrontFace(g_visible_face == GU_CCW ? GU_CW : GU_CCW);
	}
	set_carpet_matrix(pos_unit(t->vtype));
	if (VT_WEIGHT(t->vtype))
		for (i = 0; i < VT_NWEIGHTS(t->vtype); ++i) sceGuBoneMatrix(i, &identity);
	if (t->textured && tex) {
		sceGuEnable(GU_TEXTURE_2D);
		sceGuTexMode(GU_PSM_T4, 0, 0, 1);
		sceGuClutMode(GU_PSM_8888, 0, 0x0F, 0);
		sceGuClutLoad(16 / 8, (void *)(VRAM_UNCACHED + CLUT_OFS));   /* palette entries 0-15, never black */
		sceGuTexImage(0, T4_SIZE, T4_SIZE, T4_SIZE, tex);
		sceGuTexFunc(GU_TFX_MODULATE, GU_TCC_RGB);
		sceGuTexFilter(GU_NEAREST, GU_NEAREST);
		sceGuTexWrap(GU_REPEAT, GU_REPEAT);
		sceGuTexScale(1.0f, 1.0f);
		sceGuTexOffset(0.0f, 0.0f);
	}
	sceGuFinish();
	sceGuSync(0, 0);
}

/* Leaves the state the other suites expect. */
static void reset_vtx_state(void)
{
	sceGuStart(GU_DIRECT, g_setup_list);
	sceGuDisable(GU_TEXTURE_2D);
	sceGuTexMode(GU_PSM_T8, 0, 0, 1);
	sceGuClutMode(GU_PSM_8888, 0, 0xFF, 0);
	sceGuEnable(GU_CULL_FACE);
	sceGuFrontFace(g_visible_face);
	sceGuFinish();
	sceGuSync(0, 0);
}

/* ------------------------------------------------------------------ baking a row */

/* Builds the row's carpet (in RAM, or copied to the VRAM pool) and bakes one pass. */
static const char *bake_vtx_test(const VtxTest *t, VtxResult *vr, const unsigned char **tex)
{
	const unsigned char *base;
	VtxLayout l;
	Carpet c;
	int s;

	vtx_layout(t->vtype, &l);
	vr->stride = l.stride;
	big_pool_reset();
	*tex = NULL;
	if (t->textured) {
		*tex = big_pool_copy(s_t4, T4_BYTES);
		if (!*tex) {
			g_big_vram_overflow = 1;
			return "no VRAM";
		}
	}
	if (!build_vtx_carpet(g_ram_mesh, t->vtype, t->sprites, &c)) return "mesh too big";
	sceKernelDcacheWritebackInvalidateRange(g_ram_mesh, c.total_bytes);   /* the GE reads RAM, not the cache */
	base = t->in_ram ? g_ram_mesh : big_pool_copy(g_ram_mesh, c.total_bytes);
	if (!base) {
		g_big_vram_overflow = 1;
		return "no VRAM";
	}

	big_list_begin();
	for (s = 0; s < c.draws; ++s)
		sceGuDrawArray(c.prim, t->vtype, c.verts_per_draw, NULL, base + (unsigned)s * c.draw_bytes);
	vr->r.layers_per_pass = 1;
	vr->r.draws_per_pass = c.draws;
	vr->r.tris_per_pass = t->sprites ? 2 * CARPET_COLS * CARPET_ROWS : c.draws * (c.verts_per_draw - 2);
	vr->verts_per_pass = c.draws * c.verts_per_draw;
	vr->r.coverage_expected = t->all_culled ? 0.0f : CARPET_COVERAGE;
	return big_list_end();
}

/* ------------------------------------------------------------------ the picture check */

static unsigned char s_mask_3d[SCR_W * SCR_H / 8], s_mask_2d[SCR_W * SCR_H / 8];
static int s_ref_px_3d, s_ref_px_2d;

static int drawn(const unsigned short *fb, int x, int y)
{
	return fb[y * BUF_W + x] != 0;
}

/* Saves which pixels of the 5650 render target are drawn; returns how many. */
static int save_mask(unsigned char *mask)
{
	const unsigned short *fb = (const unsigned short *)(VRAM_UNCACHED + RENDER_FB_OFS);
	int x, y, n = 0;
	memset(mask, 0, SCR_W * SCR_H / 8);
	for (y = 0; y < SCR_H; ++y)
		for (x = 0; x < SCR_W; ++x)
			if (drawn(fb, x, y)) {
				int i = y * SCR_W + x;
				mask[i >> 3] |= (unsigned char)(1 << (i & 7));
				++n;
			}
	return n;
}

/* Pixels whose drawn / not drawn state differs from `mask`; *drawn_px = drawn pixels now. */
static int mask_mismatch(const unsigned char *mask, int *drawn_px)
{
	const unsigned short *fb = (const unsigned short *)(VRAM_UNCACHED + RENDER_FB_OFS);
	int x, y, n = 0, d = 0;
	for (y = 0; y < SCR_H; ++y)
		for (x = 0; x < SCR_W; ++x) {
			int i = y * SCR_W + x, now = drawn(fb, x, y);
			d += now;
			if (now != ((mask[i >> 3] >> (i & 7)) & 1)) ++n;
		}
	*drawn_px = d;
	return n;
}

/* Draws a reference carpet once and keeps its pixel mask. */
static int draw_reference(const VtxTest *t, unsigned char *mask)
{
	VtxResult tmp;
	const unsigned char *tex;
	memset(&tmp, 0, sizeof(tmp));
	if (bake_vtx_test(t, &tmp, &tex)) return 0;
	apply_vtx_state(t, tex);
	big_run_list(1);
	return save_mask(mask);
}

/* ------------------------------------------------------------------ running a row */

static void run_vtx_test(int i)
{
	const VtxTest *t = &g_vtx_tests[i];
	VtxResult *vr = &g_vtx_results[i];
	const unsigned char *tex;
	const unsigned char *mask = t->group == VG_2D ? s_mask_2d : s_mask_3d;
	char status[64];
	double best;

	snprintf(status, sizeof(status), "running %s (%d/%d)...", t->id, i + 1, g_num_vtx_tests);
	print_vtx_formats(i, status, i / VTX_ROWS_PER_PAGE);
	memset(vr, 0, sizeof(*vr));
	vr->r.skip_reason = bake_vtx_test(t, vr, &tex);
	if (vr->r.skip_reason) {
		vr->verdict = "skipped";
		return;
	}
	big_measure_ex(&vr->r, apply_vtx_state, t, tex, 0, 1, SHOW_FRAMES);

	best = big_best(vr->r.mtris);
	vr->mverts = vr->r.tris_per_pass ? best * vr->verts_per_pass / vr->r.tris_per_pass : 0.0;
	vr->mbytes = vr->mverts * vr->stride;   /* MB/s = million vertices/s x bytes per vertex */

	/* The frame of the last run is still in the render target. */
	vr->reference_px = t->group == VG_2D ? s_ref_px_2d : s_ref_px_3d;
	vr->mask_mismatch_px = mask_mismatch(mask, &vr->drawn_px);
	if (t->all_culled) {   /* the reference of a culled row is an empty frame */
		vr->reference_px = 0;
		vr->mask_mismatch_px = vr->drawn_px;
	}
	if (g_probe_blind)
		vr->verdict = "probe blind";
	else if (t->all_culled)
		vr->verdict = vr->drawn_px == 0 ? "ok" : "pixels drawn";
	else
		vr->verdict = (vr->reference_px > 0 && vr->mask_mismatch_px * 100 <= vr->reference_px) ? "ok" : "mask differs";
}

/* ------------------------------------------------------------------ the precision page */

/*
 * A terrain of two 50x50 m tiles side by side (A: x 0-50 m, B: x 50-100 m), 32x32 cells each,
 * drawn three times: positions s8, s16, f32. Each tile is quantized inside its own box, as a
 * game chunk would be: the box holds the tile plus a margin (other objects of the chunk), so the
 * boxes of A and B do not line up at the seam. Scale in the matrix, per axis:
 *   q = round((v - centre) / half * QMAX), QMAX = 127 (s8) or 32767 (s16), so -half..+half maps to
 *   -QMAX..+QMAX and nothing is clamped; the GE reads q as q/128 or q/32768 (transform mode), so
 *   the model matrix scales by half * 128 / 127 (or 32768 / 32767) and translates by the centre.
 * f32 keeps the world position (identity model matrix), so the seam vertices of A and B are the
 * same floats and the f32 terrain is watertight: it is the reference of the crack count.
 */
#define PREC_W        160           /* one panel per format, side by side */
#define PREC_Y        16            /* text lines 2-23: the picture; line 0-1 and 24-33: text */
#define PREC_H        176
#define TILE_CELLS    32
#define TILE_M        50.0
#define TILE_VERTS    (TILE_CELLS * TILE_CELLS * 6)   /* triangle list, 2 triangles per cell */
#define SPHERE_RINGS  25
#define SPHERE_SEGS   48

static const double s_box[2][2][3] = {   /* [tile][min, max][x, y, z], metres */
	{ { -6.0, -5.0, -2.0 }, {  52.0, 9.0, 51.0 } },
	{ { 44.0, -7.0, -3.0 }, { 130.0, 6.0, 50.0 } },
};

static double terrain_height(double x, double z)
{
	return 2.5 * sin(x * 0.21) * cos(z * 0.17) + 1.5 * sin((x + z) * 0.11);   /* within -4..4 m */
}

static void tile_point(int tile, int i, int j, double *p)
{
	p[0] = tile * TILE_M + i * (TILE_M / TILE_CELLS);
	p[2] = j * (TILE_M / TILE_CELLS);
	p[1] = terrain_height(p[0], p[2]);
}

/* fmt 0 = s8, 1 = s16, 2 = f32 */
static int prec_vtype(int fmt)
{
	static const int pos[3] = { GU_VERTEX_8BIT, GU_VERTEX_16BIT, GU_VERTEX_32BITF };
	return GU_COLOR_8888 | pos[fmt] | GU_TRANSFORM_3D;
}

static int qmax_of(int fmt) { return fmt == 0 ? 127 : 32767; }

/* Quantizes p inside the box (centre c, half-size h); writes the values to q, returns the decoded position. */
static void quantize(int fmt, const double *p, const double *c, const double *h, int *q, double *decoded)
{
	int k, qm = qmax_of(fmt);
	for (k = 0; k < 3; ++k) {
		double v = floor((p[k] - c[k]) / h[k] * qm + 0.5);
		if (v > qm) v = qm;
		if (v < -qm) v = -qm;
		q[k] = (int)v;
		decoded[k] = c[k] + q[k] * h[k] / qm;
	}
}

static void box_of(int tile, double *c, double *h)
{
	int k;
	for (k = 0; k < 3; ++k) {
		c[k] = 0.5 * (s_box[tile][0][k] + s_box[tile][1][k]);
		h[k] = 0.5 * (s_box[tile][1][k] - s_box[tile][0][k]);
	}
}

/* The model matrix of one tile in one format (scale in the matrix, see above). */
static void prec_matrix(int fmt, int tile, ScePspFMatrix4 *m)
{
	double c[3], h[3];
	memset(m, 0, sizeof(*m));
	m->w.w = 1.0f;
	if (fmt == 2) {
		m->x.x = m->y.y = m->z.z = 1.0f;
		return;
	}
	box_of(tile, c, h);
	{
		const double norm = fmt == 0 ? 128.0 : 32768.0;
		m->x.x = (float)(h[0] * norm / qmax_of(fmt));
		m->y.y = (float)(h[1] * norm / qmax_of(fmt));
		m->z.z = (float)(h[2] * norm / qmax_of(fmt));
		m->w.x = (float)c[0];
		m->w.y = (float)c[1];
		m->w.z = (float)c[2];
	}
}

/* Error statistics of one set of positions: accumulates max and sum of |exact - stored|, metres. */
typedef struct { double max[3], sum[3]; int n; } ErrStats;

static void add_error(ErrStats *e, const double *p, const double *c, const double *h)
{
	int fmt, k, q[3];
	for (fmt = 0; fmt < 3; ++fmt) {
		double d[3], err = 0;
		if (fmt < 2) {
			quantize(fmt, p, c, h, q, d);
		} else {
			for (k = 0; k < 3; ++k) d[k] = (double)(float)p[k];
		}
		for (k = 0; k < 3; ++k) err += (p[k] - d[k]) * (p[k] - d[k]);
		err = sqrt(err);
		if (err > e->max[fmt]) e->max[fmt] = err;
		e->sum[fmt] += err;
	}
	++e->n;
}

static void finish_row(PrecisionRow *row, const ErrStats *e, double step_s8, double step_s16)
{
	int fmt;
	row->verts = e->n;
	row->step_mm[0] = step_s8 * 1000.0;
	row->step_mm[1] = step_s16 * 1000.0;
	for (fmt = 0; fmt < 3; ++fmt) {
		row->max_mm[fmt] = e->max[fmt] * 1000.0;
		row->mean_mm[fmt] = e->n ? e->sum[fmt] / e->n * 1000.0 : 0.0;
	}
}

/* A UV sphere of diameter `size` in the box [-size/2, size/2]^3, as a prop / building / area. */
static void sphere_row(PrecisionRow *row, const char *name, double size)
{
	const double c[3] = { 0, 0, 0 }, r = size * 0.5, h[3] = { r, r, r };
	ErrStats e;
	int i, j;
	memset(&e, 0, sizeof(e));
	for (i = 0; i < SPHERE_RINGS; ++i)
		for (j = 0; j < SPHERE_SEGS; ++j) {
			double phi = M_PI * i / (SPHERE_RINGS - 1), theta = 2.0 * M_PI * j / SPHERE_SEGS, p[3];
			p[0] = r * sin(phi) * cos(theta);
			p[1] = r * cos(phi);
			p[2] = r * sin(phi) * sin(theta);
			add_error(&e, p, c, h);
		}
	row->object = name;
	row->size_m = size;
	finish_row(row, &e, r / 127.0, r / 32767.0);
}

/* The two terrain tiles as drawn. */
static void terrain_row(PrecisionRow *row)
{
	ErrStats e;
	double step8 = 0, step16 = 0;
	int tile, i, j, k;
	memset(&e, 0, sizeof(e));
	for (tile = 0; tile < 2; ++tile) {
		double c[3], h[3], p[3];
		box_of(tile, c, h);
		for (k = 0; k < 3; ++k) {
			if (h[k] / 127.0 > step8) step8 = h[k] / 127.0;
			if (h[k] / 32767.0 > step16) step16 = h[k] / 32767.0;
		}
		for (i = 0; i <= TILE_CELLS; ++i)
			for (j = 0; j <= TILE_CELLS; ++j) {
				tile_point(tile, i, j, p);
				add_error(&e, p, c, h);
			}
	}
	row->object = "terrain";
	row->size_m = 2 * TILE_M;
	finish_row(row, &e, step8, step16);
}

/* One tile vertex: 8888 colour + position in format `fmt`. */
static unsigned char *write_terrain_vertex(unsigned char *v, int fmt, const VtxLayout *l, int tile, int i, int j,
	unsigned colour)
{
	double p[3], c[3], h[3], d[3];
	int q[3];
	tile_point(tile, i, j, p);
	memset(v, 0, (size_t)l->stride);
	*(unsigned int *)(v + l->color_ofs) = colour;
	if (fmt == 2) {
		put3(v + l->pos_ofs, F_FLOAT, (float)p[0], (float)p[1], (float)p[2]);
	} else {
		box_of(tile, c, h);
		quantize(fmt, p, c, h, q, d);
		put3(v + l->pos_ofs, fmt == 0 ? F_8 : F_16, (float)q[0], (float)q[1], (float)q[2]);
	}
	return v + l->stride;
}

/* A checker, orange on tile A and green on tile B, brighter on the hills. Never black. */
static unsigned terrain_colour(int tile, int i, int j)
{
	static const unsigned base[2][2][3] = { { { 230, 140, 60 }, { 170, 100, 40 } },
	                                        { { 90, 200, 110 }, { 60, 150, 80 } } };
	double p[3], f;
	const unsigned *rgb = base[tile][(i + j) & 1];
	tile_point(tile, i, j, p);
	f = 0.6 + 0.4 * (p[1] + 4.0) / 8.0;
	return 0xFF000000u | ((unsigned)(rgb[2] * f) << 16) | ((unsigned)(rgb[1] * f) << 8) | (unsigned)(rgb[0] * f);
}

/* Builds one tile in format fmt at dst (triangle list); returns the bytes. */
static unsigned build_tile(unsigned char *dst, int fmt, int tile)
{
	static const int corner[6][2] = { { 0, 0 }, { 0, 1 }, { 1, 0 }, { 1, 0 }, { 0, 1 }, { 1, 1 } };
	VtxLayout l;
	unsigned char *p = dst;
	int i, j, k;
	vtx_layout(prec_vtype(fmt), &l);
	for (i = 0; i < TILE_CELLS; ++i)
		for (j = 0; j < TILE_CELLS; ++j) {
			unsigned colour = terrain_colour(tile, i, j);
			for (k = 0; k < 6; ++k)
				p = write_terrain_vertex(p, fmt, &l, tile, i + corner[k][0], j + corner[k][1], colour);
		}
	return (unsigned)(p - dst);
}

/* Draws the three panels into the render target and counts the seam cracks. */
static void render_precision(PrecisionResult *pr)
{
	ScePspFVector3 eye = { 50.0f, 20.0f, 5.0f }, centre = { 50.0f, 0.0f, 22.0f }, up = { 0.0f, 1.0f, 0.0f };
	const unsigned short *fb = (const unsigned short *)(VRAM_UNCACHED + RENDER_FB_OFS);
	unsigned char *mesh[3][2];
	unsigned char *p = g_ram_mesh;
	int fmt, tile, x, y;

	for (fmt = 0; fmt < 3; ++fmt)
		for (tile = 0; tile < 2; ++tile) {
			mesh[fmt][tile] = p;
			p += (build_tile(p, fmt, tile) + 63) & ~63u;
		}
	sceKernelDcacheWritebackInvalidateRange(g_ram_mesh, (unsigned)(p - g_ram_mesh));

	big_base_state(0, 1);   /* clears colour and depth; depth test LEQUAL with writes */
	sceGuStart(GU_DIRECT, g_setup_list);
	sceGuDisable(GU_CULL_FACE);
	sceGuDisable(GU_TEXTURE_2D);
	sceGumMatrixMode(GU_PROJECTION);
	sceGumLoadIdentity();
	sceGumPerspective(40.0f, (float)PREC_W / PREC_H, 1.0f, 200.0f);
	sceGumMatrixMode(GU_VIEW);
	sceGumLoadIdentity();
	sceGumLookAt(&eye, &centre, &up);
	sceGumMatrixMode(GU_MODEL);
	sceGumLoadIdentity();
	sceGumUpdateMatrix();
	for (fmt = 0; fmt < 3; ++fmt) {
		int x0 = fmt * PREC_W;
		sceGuViewport(2048 - SCR_W / 2 + x0 + PREC_W / 2, 2048 - SCR_H / 2 + PREC_Y + PREC_H / 2, PREC_W, PREC_H);
		sceGuScissor(x0, PREC_Y, x0 + PREC_W, PREC_Y + PREC_H);
		for (tile = 0; tile < 2; ++tile) {
			ScePspFMatrix4 m;
			prec_matrix(fmt, tile, &m);
			sceGuSetMatrix(GU_MODEL, &m);
			sceGuDrawArray(GU_TRIANGLES, prec_vtype(fmt), TILE_VERTS, NULL, mesh[fmt][tile]);
		}
	}
	sceGuFinish();
	sceGuSync(0, 0);

	/* A crack pixel: the clear colour in this panel where the f32 panel shows terrain. */
	memset(pr->crack_px, 0, sizeof(pr->crack_px));
	pr->panel_px = 0;
	for (y = PREC_Y; y < PREC_Y + PREC_H; ++y)
		for (x = 0; x < PREC_W; ++x) {
			if (!drawn(fb, x + 2 * PREC_W, y)) continue;
			++pr->panel_px;
			for (fmt = 0; fmt < 3; ++fmt)
				if (!drawn(fb, x + fmt * PREC_W, y)) ++pr->crack_px[fmt];
		}

	sphere_row(&pr->rows[0], "2 m prop", 2.0);
	sphere_row(&pr->rows[1], "50 m chunk", 50.0);
	sphere_row(&pr->rows[2], "400 m area", 400.0);
	terrain_row(&pr->rows[3]);
	pr->valid = 1;
}

/* Copies the panels from the 5650 render target into the 8888 text screen, with 1 px separators. */
static void copy_panels_to_text_screen(void)
{
	const unsigned short *fb = (const unsigned short *)(VRAM_UNCACHED + RENDER_FB_OFS);
	unsigned int *text = (unsigned int *)(VRAM_UNCACHED + TEXT_FB_OFS);
	int x, y;
	for (y = PREC_Y; y < PREC_Y + PREC_H; ++y)
		for (x = 0; x < SCR_W; ++x) {
			unsigned c = fb[y * BUF_W + x];   /* red in the low bits */
			unsigned r = (c & 31) << 3, g = ((c >> 5) & 63) << 2, b = ((c >> 11) & 31) << 3;
			if (x == PREC_W || x == 2 * PREC_W) r = g = b = 0xFF;
			text[y * BUF_W + x] = 0xFF000000u | (b << 16) | (g << 8) | r;
		}
}

/* ------------------------------------------------------------------ pages and the suite */

/* Shows page `page` of the results: the tables, or (last page) the precision picture and its numbers. */
void show_vtx_page(int page)
{
	pspDebugScreenClear();
	if (page < vtx_pages() - 1) {
		print_vtx_formats(g_num_vtx_tests, "done", page);
		return;
	}
	render_precision(&g_vtx_precision);
	copy_panels_to_text_screen();
	print_vtx_precision(page);
}

/* Runs the whole suite. The caller prints and logs the results. */
void run_vtx_formats(void)
{
	int i;
	memset(g_vtx_results, 0, sizeof(g_vtx_results));
	memset(&g_vtx_precision, 0, sizeof(g_vtx_precision));
	g_big_vram_peak = 0;
	g_big_vram_overflow = 0;
	g_big_list_peak = 0;
	pspDebugScreenClear();
	set_clock(0);
	print_vtx_formats(0, "making references...", 0);
	fill_texture(s_t4, GU_PSM_T4, T4_SIZE, T4_SIZE, 1, 3);
	calibrate_face();
	s_ref_px_3d = draw_reference(&s_ref_3d, s_mask_3d);
	s_ref_px_2d = draw_reference(&s_ref_2d, s_mask_2d);
	for (i = 0; i < g_num_vtx_tests && !g_exit; ++i)
		run_vtx_test(i);
	if (!g_exit) {
		print_vtx_formats(g_num_vtx_tests, "precision picture...", 0);
		render_precision(&g_vtx_precision);
		show_render_target(0, 60);   /* the three panels for 1 s */
	}
	reset_vtx_state();
	make_big_texture();   /* the pool overwrote the main table's 256x256 texture in VRAM */
	set_clock(0);
}
