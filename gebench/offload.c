/*
 * Offload: CPU vs VFPU vs GE. What moving vertex work from the main CPU to the GE (or to the
 * VFPU) saves, in microseconds per 1000 vertices.
 *
 * Why: real PSP ports are CPU-bound. In the ports measured so far the GE is busy for only 7-18% of
 * the frame, while the CPU transforms, skins and lights vertices itself, or converts meshes into
 * the GE's format every frame. This suite does the same vertex work three ways on one mesh and
 * times each part:
 *   c  CPU, scalar FPU: plain C. The CPU writes finished vertices (screen x, y, depth, and the
 *      colour when lit) to a buffer in RAM, writes the data cache back, and the GE draws them in
 *      through mode (GU_TRANSFORM_2D): no transform, no lighting, the least GE work there is.
 *   v  VFPU: the same math in VFPU assembly, the same output buffer. Its output is compared with
 *      the scalar output before it is timed.
 *   g  GE: the CPU only writes the draw commands (matrices, bones, lights, morph weights, draws);
 *      the GE reads the source vertices and does all the work (GU_TRANSFORM_3D, GU_WEIGHTS,
 *      sceGuLight, GU_VERTICES + sceGuMorphWeight).
 *
 * Workloads (rows <id>c, <id>v, <id>g):
 *   T      transform: model-view-projection of s16 positions
 *   S1-S8  skinning with 1, 2, 4, 8 u8 weights per vertex (the GE has one bone matrix per weight)
 *   L1     lighting: 1 directional light, per-vertex colour out
 *   L4     lighting: 1 directional + 3 point lights
 *   M2, M4 morphing: 2 and 4 s16 targets
 *   X      "the character": 4-bone skinning of position and normal + 1 directional light + transform
 * and the rebuild-or-cache rows (R<K>r, R<K>p), CPU only:
 *   r      every frame the CPU converts a float mesh (pos, normal, uv: 32 bytes per vertex) into the
 *          GE format (s16 pos, s8 normal, u16 uv: 14 bytes), writes the cache back and writes the
 *          draw commands, as a port's per-frame "instance" step does;
 *   p      the same mesh built once into a vertex buffer and a command sub-list; every frame the
 *          CPU writes the model matrix and one sceGuCallList.
 *
 * Measurement, per row:
 *   CPU  microseconds per 1000 vertices to produce what the GE needs: the vertex math, the output
 *        writes, the cache writeback and the draw commands. For the GE rows it is only the command
 *        list (matrix, bone, light and morph uploads included). Each timed run is CPU_FRAMES frames;
 *        one warm-up frame, then RUNS runs; the median is shown. The timer is
 *        sceKernelGetSystemTimeWide, as in every suite.
 *   GE   microseconds per 1000 vertices for the GE to draw the frame, timed as in vtxformats.c:
 *        the list baked once, passes per run chosen for about 250 ms, warm-up, 3 runs up to
 *        sceGuSync, median.
 *   total = CPU + GE (the two run one after the other here); freed = CPU of the scalar row - CPU of
 *        this row.
 *   check: each workload is first drawn once by the GE and its pixels are kept. Every row must
 *        cover the same pixels (mask_mismatch_px up to 1% of the reference); the colours of the
 *        lit rows are compared too (colour_diff_px, a pixel whose 5650 colour differs by more than
 *        ~6%). '!' on screen = mask or VFPU check failed, 'c' = colours differ on more than 5% of
 *        the pixels.
 *
 * The mesh: a height field of 40 strips x 64 cells (5200 vertices, 5120 triangles of about 4 px)
 * seen in perspective. Each workload's vertex holds what that workload needs (s16 position; + s8
 * normal when lit; + u8 weights when skinned; n s16 positions when morphed), so the GE rows can be
 * compared with the cost model's L, S and M rows. Vertices and outputs live in main RAM. Culling
 * is off (through mode has none), depth test off, 5650 target, no texture.
 *
 * The VFPU loops are short and not software-pipelined: one vertex at a time, so each vertex waits
 * for its own latencies (vtfm4 10 cycles, vdot 7, vrcp 7). They show what a straightforward VFPU
 * port of the scalar code gives, not the best a hand-scheduled loop could do.
 */
#include <pspkernel.h>
#include <pspdebug.h>
#include <pspgu.h>
#include <pspgum.h>
#include <psputils.h>
#include <malloc.h>
#include <math.h>
#include <stddef.h>
#include <stdio.h>
#include <string.h>
#include "gebench.h"

#define SHOW_FRAMES      5          /* each row's picture for 1/12 s */
#define CPU_FRAMES       8          /* frames per timed CPU run */

/* The mesh: STRIPS strips (z) of COLS cells (x), each strip top, bottom, top, ... */
#define STRIPS       40
#define COLS         64
#define STRIP_VERTS  (2 * (COLS + 1))           /* 130 */
#define MESH_VERTS   (STRIPS * STRIP_VERTS)     /* 5200 */
#define MESH_TRIS    (STRIPS * (STRIP_VERTS - 2))

/* g_ram_mesh (700 KB) during the vertex rows: source, output, and the scalar output for the VFPU check. */
#define SRC_OFS      0x00000u       /* up to 24 B x 5200 = 124,800 bytes */
#define OUT_OFS      0x20000u       /* up to 16 B x 5200 =  83,200 bytes */
#define CHK_OFS      0x38000u

/* What the CPU and VFPU rows write: through-mode vertices. */
#define OUT_POS      (GU_VERTEX_32BITF | GU_TRANSFORM_2D)                   /* float x, y, z: 12 B */
#define OUT_LIT      (GU_COLOR_8888 | GU_VERTEX_32BITF | GU_TRANSFORM_2D)   /* 8888 + x, y, z: 16 B */

/* The rebuild rows. */
#define R_FRAME_VERTS  8192         /* vertices per frame: 128 meshes of 64 ... 8 of 1024 */
#define R_STRIP        64           /* vertices per strip (one draw) */
#define R_FRAMES       8
#define R_VTYPE        (GU_TEXTURE_16BIT | GU_NORMAL_8BIT | GU_VERTEX_16BIT | GU_TRANSFORM_3D)
#define R_STRIDE       14           /* u16 uv (0), s8 normal (4), pad, s16 pos (8): vtx_layout(R_VTYPE) */

/* Tolerances of the checks. */
#define VFPU_TOL_PX      0.05f      /* x, y: VFPU vs scalar */
#define VFPU_TOL_Z       4.0f       /* depth units (0..65535) */
#define VFPU_TOL_COLOUR  2          /* 8-bit channel */

/* Colours (0xAABBGGRR) and lights. The CPU paths use byte / 255, as the GE. */
#define AMBIENT_8888   0xFF303030u
#define DIR_8888       0xFF8CBFD9u
static const unsigned s_point_8888[3] = { 0xFF2020E0u, 0xFF20E020u, 0xFFE02020u };
static const float s_point_pos[3][3] = { { -0.6f, 0.35f, 0.2f }, { 0.1f, 0.45f, -0.3f }, { 0.65f, 0.3f, 0.35f } };
static const float s_point_att[3] = { 1.0f, 0.0f, 3.0f };   /* 1 / (k0 + k1 d + k2 d^2) */

/* ------------------------------------------------------------------ the tests */

/* name: on screen, with the method (15 characters at most); variant: the workload, in the log */
#define ROWS3(id, wl, n, name, variant) \
	{ id "c", name " CPU",  variant, OW_##wl, OM_CPU,  n }, \
	{ id "v", name " VFPU", variant, OW_##wl, OM_VFPU, n }, \
	{ id "g", name " GE",   variant, OW_##wl, OM_GE,   n }
#define REBUILD(id, k) \
	{ id "r", "rebuild " #k,   "mesh of " #k " vertices", OW_REBUILD, OM_REBUILD, k }, \
	{ id "p", "call list " #k, "mesh of " #k " vertices", OW_REBUILD, OM_CACHED, k }

const OffTest g_off_tests[] = {
	ROWS3("T",  TRANSFORM, 0, "transform", "transform"),
	ROWS3("S1", SKIN,      1, "skin 1",    "skin 1 weight"),
	ROWS3("S2", SKIN,      2, "skin 2",    "skin 2 weights"),
	ROWS3("S4", SKIN,      4, "skin 4",    "skin 4 weights"),
	ROWS3("S8", SKIN,      8, "skin 8",    "skin 8 weights"),
	ROWS3("L1", LIGHT,     0, "light 1",   "1 directional light"),          /* count = point lights */
	ROWS3("L4", LIGHT,     3, "light 4",   "1 directional + 3 point lights"),
	ROWS3("M2", MORPH,     2, "morph 2",   "morph 2 targets"),
	ROWS3("M4", MORPH,     4, "morph 4",   "morph 4 targets"),
	ROWS3("X",  CHARACTER, 4, "character", "skin 4 + normals + 1 directional light"),
	REBUILD("R64", 64),
	REBUILD("R256", 256),
	REBUILD("R1024", 1024),
};
const int g_num_off_tests = (int)(sizeof(g_off_tests) / sizeof(g_off_tests[0]));

OffResult g_off_results[sizeof(g_off_tests) / sizeof(g_off_tests[0])];

const char *off_method_name(int method)
{
	static const char *const names[] = { "CPU scalar", "VFPU", "GE", "rebuild", "call list" };
	return names[method];
}

/* Page 1: transform, skinning, lighting; page 2: morphing, the character, rebuild or cache. */
int off_page_of(int i)
{
	return g_off_tests[i].workload >= OW_MORPH;
}

/* ------------------------------------------------------------------ frame data */

/*
 * Everything the vertex paths read, 16-byte aligned for lv.q. Row-major bone rows: row i =
 * (R[i][0], R[i][1], R[i][2], t[i]), so a dot product with (x, y, z, 1) gives one output coordinate.
 */
typedef struct {
	ScePspFMatrix4 screen;      /* viewport x projection x view x world: model -> pixels before the divide */
	ScePspFMatrix4 world;
	float bones[8][3][4];
	float morph[4];
	float dir[4];               /* towards the directional light, unit length */
	float dir_colour[4];
	float ambient[4];           /* global ambient x material ambient (white) */
	float consts[4];            /* 0, 1, 255/256, 2^-9 */
	float half_lsb[4];          /* 2^-9 x 4 */
	float points[3][3][4];      /* point lights: world position, colour, (k0, k1, k2) */
} __attribute__((aligned(16))) OffFrame;

static OffFrame s_frame;
static ScePspFMatrix4 s_proj, s_view, s_viewport;
static ScePspFMatrix4 s_bone_mat[8];    /* the same bones, as the GE takes them */

/* r = a x b (column vectors: r * v = a * (b * v)). */
static void mat_mul(ScePspFMatrix4 *r, const ScePspFMatrix4 *a, const ScePspFMatrix4 *b)
{
	const float *A = &a->x.x, *B = &b->x.x;
	float R[16];
	int i, j;
	for (j = 0; j < 4; ++j)
		for (i = 0; i < 4; ++i)
			R[j * 4 + i] = A[0 * 4 + i] * B[j * 4 + 0] + A[1 * 4 + i] * B[j * 4 + 1] + A[2 * 4 + i] * B[j * 4 + 2] +
				A[3 * 4 + i] * B[j * 4 + 3];
	memcpy(r, R, sizeof(R));
}

static void colour_to_float(unsigned c, float *f)
{
	f[0] = (float)(c & 0xFF) / 255.0f;
	f[1] = (float)((c >> 8) & 0xFF) / 255.0f;
	f[2] = (float)((c >> 16) & 0xFF) / 255.0f;
	f[3] = 0.0f;
}

/* The camera, the world matrix, the bones, the lights and the morph weights. Done once. */
static void make_frame_data(void)
{
	ScePspFVector3 eye = { 0.0f, 2.0f, 1.6f }, centre = { 0.0f, 0.0f, 0.0f }, up = { 0.0f, 1.0f, 0.0f };
	const float l = 1.0f / sqrtf(0.4f * 0.4f + 1.0f + 0.6f * 0.6f);
	int k;

	memset(&s_frame, 0, sizeof(s_frame));
	gumLoadIdentity(&s_proj);
	gumPerspective(&s_proj, 45.0f, (float)SCR_W / SCR_H, 0.5f, 10.0f);
	gumLoadIdentity(&s_view);
	gumLookAt(&s_view, &eye, &centre, &up);
	gumLoadIdentity(&s_frame.world);
	gumRotateY(&s_frame.world, 0.35f);

	/* As sceGuViewport(2048, 2048, 480, 272) + sceGuOffset(2048 - 240, 2048 - 136) + sceGuDepthRange(0, 65535). */
	memset(&s_viewport, 0, sizeof(s_viewport));
	s_viewport.x.x = SCR_W * 0.5f;
	s_viewport.y.y = -SCR_H * 0.5f;
	s_viewport.z.z = 32767.0f;
	s_viewport.w.x = SCR_W * 0.5f;
	s_viewport.w.y = SCR_H * 0.5f;
	s_viewport.w.z = 32767.0f;
	s_viewport.w.w = 1.0f;

	/* Bone k: a turn about the x axis (the mesh twists along x) and a small lift. */
	for (k = 0; k < 8; ++k) {
		const float a = 0.3f * sinf(1.3f * k + 0.4f), c = cosf(a), s = sinf(a);
		ScePspFMatrix4 *m = &s_bone_mat[k];
		int i;
		memset(m, 0, sizeof(*m));
		m->x.x = 1.0f;
		m->y.y = c; m->y.z = s;
		m->z.y = -s; m->z.z = c;
		m->w.y = 0.04f * cosf(0.9f * k);
		m->w.w = 1.0f;
		for (i = 0; i < 3; ++i) {
			s_frame.bones[k][i][0] = (&m->x.x)[i];
			s_frame.bones[k][i][1] = (&m->y.x)[i];
			s_frame.bones[k][i][2] = (&m->z.x)[i];
			s_frame.bones[k][i][3] = (&m->w.x)[i];
		}
	}

	s_frame.dir[0] = 0.4f * l; s_frame.dir[1] = l; s_frame.dir[2] = 0.6f * l;
	colour_to_float(DIR_8888, s_frame.dir_colour);
	colour_to_float(AMBIENT_8888, s_frame.ambient);
	s_frame.consts[0] = 0.0f;
	s_frame.consts[1] = 1.0f;
	s_frame.consts[2] = 255.0f / 256.0f;
	s_frame.consts[3] = 1.0f / 512.0f;
	for (k = 0; k < 4; ++k) s_frame.half_lsb[k] = 1.0f / 512.0f;
	for (k = 0; k < 3; ++k) {
		memcpy(s_frame.points[k][0], s_point_pos[k], sizeof(s_point_pos[k]));
		colour_to_float(s_point_8888[k], s_frame.points[k][1]);
		memcpy(s_frame.points[k][2], s_point_att, sizeof(s_point_att));
	}
}

static void set_morph_weights(int targets)
{
	static const float w2[2] = { 0.6f, 0.4f }, w4[4] = { 0.4f, 0.3f, 0.2f, 0.1f };
	memset(s_frame.morph, 0, sizeof(s_frame.morph));
	memcpy(s_frame.morph, targets == 2 ? w2 : w4, sizeof(float) * targets);
}

/* Part of the CPU work of every frame: the combined matrix (the GE rows hand the three matrices to the GE). */
static void frame_setup(void)
{
	ScePspFMatrix4 vp, vpv;
	mat_mul(&vp, &s_viewport, &s_proj);
	mat_mul(&vpv, &vp, &s_view);
	mat_mul(&s_frame.screen, &vpv, &s_frame.world);
}

/* ------------------------------------------------------------------ the mesh */

static float height(float x, float z) { return 0.06f * sinf(3.1f * x) * cosf(4.3f * z); }

/* Vertex v of the mesh: model position (x and z in -0.9..0.9 and -0.5..0.5) and unit normal. */
static void mesh_point(int v, float *p, float *n)
{
	const int strip = v / STRIP_VERTS, k = v % STRIP_VERTS;
	const int col = k >> 1, row = strip + (k & 1);
	const float x = -0.9f + 1.8f * col / COLS, z = -0.5f + 1.0f * row / STRIPS;
	const float dx = 0.06f * 3.1f * cosf(3.1f * x) * cosf(4.3f * z);
	const float dz = -0.06f * 4.3f * sinf(3.1f * x) * sinf(4.3f * z);
	const float l = 1.0f / sqrtf(dx * dx + 1.0f + dz * dz);
	p[0] = x; p[1] = height(x, z); p[2] = z;
	n[0] = -dx * l; n[1] = l; n[2] = -dz * l;
}

static short to_s16(float v) { return (short)floorf(v * 32767.0f + 0.5f); }
static signed char to_s8(float v) { return (signed char)floorf(v * 127.0f + 0.5f); }

/* n u8 weights of vertex x, summing to 128 (= 1.0): hat functions centred on the n bones along x. */
static void skin_weights(float x, int n, unsigned char *w)
{
	float raw[8], sum = 0.0f;
	int k, total = 0, big = 0;
	for (k = 0; k < n; ++k) {
		const float centre = -0.9f + 1.8f * (k + 0.5f) / n, half = 1.8f / n;
		raw[k] = 1.0f - fabsf(x - centre) / half;
		if (raw[k] < 0.0f) raw[k] = 0.0f;
		sum += raw[k];
	}
	for (k = 0; k < n; ++k) {
		w[k] = (unsigned char)(raw[k] / sum * 128.0f);
		total += w[k];
		if (raw[k] > raw[big]) big = k;
	}
	w[big] = (unsigned char)(w[big] + 128 - total);
}

/* The source vertices of workload t: the GE reads them (g rows), the CPU and VFPU paths read them too. */
static void build_source(const OffTest *t, unsigned char *dst, int *vtype, int *stride)
{
	VtxLayout l;
	int v, k;
	switch (t->workload) {
	case OW_SKIN:
		*vtype = GU_WEIGHTS(t->count) | GU_WEIGHT_8BIT | GU_VERTEX_16BIT | GU_TRANSFORM_3D;
		break;
	case OW_LIGHT:
		*vtype = GU_NORMAL_8BIT | GU_VERTEX_16BIT | GU_TRANSFORM_3D;
		break;
	case OW_MORPH:
		*vtype = GU_VERTICES(t->count) | GU_VERTEX_16BIT | GU_TRANSFORM_3D;
		break;
	case OW_CHARACTER:
		*vtype = GU_WEIGHTS(t->count) | GU_WEIGHT_8BIT | GU_NORMAL_8BIT | GU_VERTEX_16BIT | GU_TRANSFORM_3D;
		break;
	default:
		*vtype = GU_VERTEX_16BIT | GU_TRANSFORM_3D;
		break;
	}
	vtx_layout(*vtype, &l);   /* one morph target; the targets follow each other */
	*stride = t->workload == OW_MORPH ? l.stride * t->count : l.stride;
	memset(dst, 0, (size_t)(*stride * MESH_VERTS));
	for (v = 0; v < MESH_VERTS; ++v) {
		unsigned char *p = dst + v * *stride;
		float pos[3], nrm[3];
		mesh_point(v, pos, nrm);
		if (l.weights) skin_weights(pos[0], l.weights, p + l.weight_ofs);
		if (l.normal_ofs >= 0) {
			signed char *s = (signed char *)(p + l.normal_ofs);
			s[0] = to_s8(nrm[0]); s[1] = to_s8(nrm[1]); s[2] = to_s8(nrm[2]);
		}
		if (t->workload == OW_MORPH) {
			for (k = 0; k < t->count; ++k) {   /* target k: the height field with its own wave on top */
				short *s = (short *)(p + k * l.stride + l.pos_ofs);
				const float lift = k ? 0.10f * sinf(2.5f * pos[0] + 1.7f * k) * (pos[2] + 0.5f) : 0.0f;
				s[0] = to_s16(pos[0] + 0.02f * k * pos[2]);
				s[1] = to_s16(pos[1] + lift);
				s[2] = to_s16(pos[2]);
			}
		} else {
			short *s = (short *)(p + l.pos_ofs);
			s[0] = to_s16(pos[0]); s[1] = to_s16(pos[1]); s[2] = to_s16(pos[2]);
		}
	}
}

/* ------------------------------------------------------------------ scalar FPU paths */

/* screen x (x, y, z, 1), divided by w: pixels x, y and depth. */
static inline void project(const ScePspFMatrix4 *m, float x, float y, float z, float *out)
{
	const float cx = m->x.x * x + m->y.x * y + m->z.x * z + m->w.x;
	const float cy = m->x.y * x + m->y.y * y + m->z.y * z + m->w.y;
	const float cz = m->x.z * x + m->y.z * y + m->z.z * z + m->w.z;
	const float cw = m->x.w * x + m->y.w * y + m->z.w * z + m->w.w;
	const float inv = 1.0f / cw;
	out[0] = cx * inv;
	out[1] = cy * inv;
	out[2] = cz * inv;
}

#define S16(p, i) ((float)((const short *)(p))[i] * (1.0f / 32768.0f))   /* as the GE reads s16 */
#define S8(p, i)  ((float)((const signed char *)(p))[i] * (1.0f / 128.0f))
#define U8W(p, i) ((float)((const unsigned char *)(p))[i] * (1.0f / 128.0f))

static inline unsigned pack_colour(float r, float g, float b)
{
	r = r < 0.0f ? 0.0f : r > 1.0f ? 1.0f : r;
	g = g < 0.0f ? 0.0f : g > 1.0f ? 1.0f : g;
	b = b < 0.0f ? 0.0f : b > 1.0f ? 1.0f : b;
	return 0xFF000000u | ((unsigned)(b * 255.0f + 0.5f) << 16) | ((unsigned)(g * 255.0f + 0.5f) << 8) |
		(unsigned)(r * 255.0f + 0.5f);
}

static void cpu_transform(const unsigned char *src, int stride, unsigned char *out, int n)
{
	for (; n > 0; --n, src += stride, out += 12)
		project(&s_frame.screen, S16(src, 0), S16(src, 1), S16(src, 2), (float *)out);
}

/* Bone rows x (x, y, z, 1), weighted; then projected. */
static void cpu_skin(const unsigned char *src, int stride, int pos_ofs, int bones, unsigned char *out, int n)
{
	for (; n > 0; --n, src += stride, out += 12) {
		const float x = S16(src + pos_ofs, 0), y = S16(src + pos_ofs, 1), z = S16(src + pos_ofs, 2);
		float ax = 0.0f, ay = 0.0f, az = 0.0f;
		int k;
		for (k = 0; k < bones; ++k) {
			const float (*b)[4] = s_frame.bones[k];
			const float w = U8W(src, k);
			ax += w * (b[0][0] * x + b[0][1] * y + b[0][2] * z + b[0][3]);
			ay += w * (b[1][0] * x + b[1][1] * y + b[1][2] * z + b[1][3]);
			az += w * (b[2][0] * x + b[2][1] * y + b[2][2] * z + b[2][3]);
		}
		project(&s_frame.screen, ax, ay, az, (float *)out);
	}
}

static void cpu_morph(const unsigned char *src, int stride, int targets, unsigned char *out, int n)
{
	for (; n > 0; --n, src += stride, out += 12) {
		float x = 0.0f, y = 0.0f, z = 0.0f;
		int k;
		for (k = 0; k < targets; ++k) {
			const float w = s_frame.morph[k];
			x += w * S16(src + 6 * k, 0);
			y += w * S16(src + 6 * k, 1);
			z += w * S16(src + 6 * k, 2);
		}
		project(&s_frame.screen, x, y, z, (float *)out);
	}
}

/*
 * The GE's lighting with these settings: global ambient + for each light diffuse colour x max(0, N.L)
 * x attenuation (point lights: 1 / (k0 + k1 d + k2 d^2)); material white, no specular. N = world
 * normal (not renormalized), L = unit vector to the light, d = distance; wp = world position.
 */
static inline unsigned light_vertex(const float *wn, const float *wp, int points)
{
	const float *L = s_frame.dir;
	float ndl = wn[0] * L[0] + wn[1] * L[1] + wn[2] * L[2];
	float r, g, b;
	int k;
	if (ndl < 0.0f) ndl = 0.0f;
	r = s_frame.ambient[0] + s_frame.dir_colour[0] * ndl;
	g = s_frame.ambient[1] + s_frame.dir_colour[1] * ndl;
	b = s_frame.ambient[2] + s_frame.dir_colour[2] * ndl;
	for (k = 0; k < points; ++k) {
		const float (*pl)[4] = s_frame.points[k];
		const float lx = pl[0][0] - wp[0], ly = pl[0][1] - wp[1], lz = pl[0][2] - wp[2];
		const float d2 = lx * lx + ly * ly + lz * lz, inv = 1.0f / sqrtf(d2), d = d2 * inv;
		float f = (wn[0] * lx + wn[1] * ly + wn[2] * lz) * inv;
		if (f < 0.0f) f = 0.0f;
		f *= 1.0f / (pl[2][0] + pl[2][1] * d + pl[2][2] * d2);
		r += pl[1][0] * f;
		g += pl[1][1] * f;
		b += pl[1][2] * f;
	}
	return pack_colour(r, g, b);
}

static inline void world_normal(const float *n, float *wn)
{
	const ScePspFMatrix4 *w = &s_frame.world;
	wn[0] = w->x.x * n[0] + w->y.x * n[1] + w->z.x * n[2];
	wn[1] = w->x.y * n[0] + w->y.y * n[1] + w->z.y * n[2];
	wn[2] = w->x.z * n[0] + w->y.z * n[1] + w->z.z * n[2];
}

/* s8 normal at 0, s16 position at 4 (stride 10) -> 8888 colour + x, y, z. */
static void cpu_light(const unsigned char *src, int stride, int points, unsigned char *out, int n)
{
	const ScePspFMatrix4 *w = &s_frame.world;
	for (; n > 0; --n, src += stride, out += 16) {
		const float nm[3] = { S8(src, 0), S8(src, 1), S8(src, 2) };
		const float x = S16(src + 4, 0), y = S16(src + 4, 1), z = S16(src + 4, 2);
		float wn[3], wp[3] = { 0.0f, 0.0f, 0.0f };
		world_normal(nm, wn);
		if (points) {
			wp[0] = w->x.x * x + w->y.x * y + w->z.x * z + w->w.x;
			wp[1] = w->x.y * x + w->y.y * y + w->z.y * z + w->w.y;
			wp[2] = w->x.z * x + w->y.z * y + w->z.z * z + w->w.z;
		}
		*(unsigned *)out = light_vertex(wn, wp, points);
		project(&s_frame.screen, x, y, z, (float *)(out + 4));
	}
}

/* u8 weights at 0, s8 normal at 4, s16 position at 8 (stride 14): skin position and normal, light, project. */
static void cpu_character(const unsigned char *src, int stride, int bones, unsigned char *out, int n)
{
	for (; n > 0; --n, src += stride, out += 16) {
		const float x = S16(src + 8, 0), y = S16(src + 8, 1), z = S16(src + 8, 2);
		const float nx = S8(src + 4, 0), ny = S8(src + 4, 1), nz = S8(src + 4, 2);
		float ax = 0.0f, ay = 0.0f, az = 0.0f, sn[3] = { 0.0f, 0.0f, 0.0f }, wn[3];
		int k;
		for (k = 0; k < bones; ++k) {
			const float (*b)[4] = s_frame.bones[k];
			const float w = U8W(src, k);
			ax += w * (b[0][0] * x + b[0][1] * y + b[0][2] * z + b[0][3]);
			ay += w * (b[1][0] * x + b[1][1] * y + b[1][2] * z + b[1][3]);
			az += w * (b[2][0] * x + b[2][1] * y + b[2][2] * z + b[2][3]);
			sn[0] += w * (b[0][0] * nx + b[0][1] * ny + b[0][2] * nz);
			sn[1] += w * (b[1][0] * nx + b[1][1] * ny + b[1][2] * nz);
			sn[2] += w * (b[2][0] * nx + b[2][1] * ny + b[2][2] * nz);
		}
		world_normal(sn, wn);
		*(unsigned *)out = light_vertex(wn, NULL, 0);
		project(&s_frame.screen, ax, ay, az, (float *)(out + 4));
	}
}

/* ------------------------------------------------------------------ VFPU paths */

/*
 * Rules for every block below:
 *  - one asm block per batch: it loads its constants, loops over the vertices and keeps nothing in
 *    VFPU registers for later (gcc never uses the VFPU; the program links the FPU build of libpspgum,
 *    which keeps no state in VFPU registers). The main thread has THREAD_ATTR_VFPU (main.c).
 *  - matrices are loaded column by column: lv.q C<m>j0 = column j = the x, y, z or w vector of a
 *    ScePspFMatrix4. vtfm computes out[i] = (row i of the matrix operand) . v, and a matrix operand
 *    M<m>00 has the C<m>j0 vectors as its rows; so the transforms name the transposed matrix
 *    E<m>00, whose row i is (x[i], y[i], z[i], w[i]): out = v.x*x + v.y*y + v.z*z + v.w*w, as the GE.
 *    (With M<m>00 the VFPU check below fails by hundreds of pixels.) All lv.q addresses are 16-byte
 *    aligned (s_frame is); there is no ulv.q (lvl/lvr), so no PSP-1000 FPU register corruption.
 *  - transforms and dot products never write a register they read (vtfm4, vtfm3, vdot: the
 *    destination must not overlap a source).
 *  - the inputs are s16 / s8 / u8 at 2-byte or 1-byte alignment, which lv.s cannot load, so they
 *    come through GPRs (lh / lb / lbu + mtv) and vi2f converts them with the GE's scale
 *    (1/2^15 for s16 positions, 1/2^7 for s8 normals and u8 weights).
 *  - outputs leave with sv.s (4-byte aligned), into the cached output buffer; the caller writes
 *    the cache back.
 *  - .set noreorder: every branch delay slot is filled by hand, never with a VFPU instruction.
 * Registers: matrix 6 = the screen matrix; matrix 7 the per-vertex work; the others as noted.
 */

#define OFS(field) [o_##field] "i"(offsetof(OffFrame, field))

static void vfpu_transform(const unsigned char *src, int stride, unsigned char *out, int n)
{
	int a, b, c;
	if (n <= 0) return;
	__asm__ volatile(
		".set push\n\t.set noreorder\n\t"
		"lv.q    C600,  0(%[f])\n\t"           /* screen matrix, columns */
		"lv.q    C610, 16(%[f])\n\t"
		"lv.q    C620, 32(%[f])\n\t"
		"lv.q    C630, 48(%[f])\n\t"
		"vone.s  S703\n\t"                     /* C700 = (x, y, z, 1) */
		"1:\n\t"
		"lh      %[a], 0(%[src])\n\t"
		"lh      %[b], 2(%[src])\n\t"
		"lh      %[c], 4(%[src])\n\t"
		"mtv     %[a], S700\n\t"
		"mtv     %[b], S701\n\t"
		"mtv     %[c], S702\n\t"
		"vi2f.t  C700, C700, 1/2^15\n\t"       /* s16 / 32768 */
		"vtfm4.q C710, E600, C700\n\t"         /* clip-space x, y, z, w (viewport included) */
		"vrcp.s  S720, S713\n\t"               /* 1 / w */
		"vscl.t  C710, C710, S720\n\t"         /* pixels x, y, depth */
		"addu    %[src], %[src], %[stride]\n\t"
		"sv.s    S710, 0(%[out])\n\t"
		"sv.s    S711, 4(%[out])\n\t"
		"sv.s    S712, 8(%[out])\n\t"
		"addiu   %[n], %[n], -1\n\t"
		"bnez    %[n], 1b\n\t"
		"addiu   %[out], %[out], 12\n\t"       /* delay slot */
		".set pop\n"
		: [src] "+r"(src), [out] "+r"(out), [n] "+r"(n), [a] "=&r"(a), [b] "=&r"(b), [c] "=&r"(c)
		: [f] "r"(&s_frame.screen), [stride] "r"(stride)
		: "memory");
}

/*
 * Per bone k: C500, C510, C520 = bone rows (lv.q); S710..S712 = row . (x, y, z, 1); times the u8
 * weight (S730); summed into C720 (whose S723 stays 1 for the projection).
 */
static void vfpu_skin(const unsigned char *src, int stride, int pos_ofs, int bones, unsigned char *out, int n)
{
	const unsigned char *pos = src + pos_ofs;
	const float *bone0 = &s_frame.bones[0][0][0];
	const unsigned char *w;
	const float *bp;
	int a, b, c, k;
	if (n <= 0) return;
	__asm__ volatile(
		".set push\n\t.set noreorder\n\t"
		"lv.q    C600,  0(%[f])\n\t"
		"lv.q    C610, 16(%[f])\n\t"
		"lv.q    C620, 32(%[f])\n\t"
		"lv.q    C630, 48(%[f])\n\t"
		"vone.s  S703\n\t"
		"vone.s  S723\n\t"
		"1:\n\t"
		"lh      %[a], 0(%[pos])\n\t"
		"lh      %[b], 2(%[pos])\n\t"
		"lh      %[c], 4(%[pos])\n\t"
		"mtv     %[a], S700\n\t"
		"mtv     %[b], S701\n\t"
		"mtv     %[c], S702\n\t"
		"vi2f.t  C700, C700, 1/2^15\n\t"
		"vzero.t C720\n\t"                     /* skinned position */
		"move    %[w], %[src]\n\t"
		"move    %[bp], %[bone0]\n\t"
		"move    %[k], %[bones]\n\t"
		"2:\n\t"
		"lv.q    C500,  0(%[bp])\n\t"          /* bone rows */
		"lv.q    C510, 16(%[bp])\n\t"
		"lv.q    C520, 32(%[bp])\n\t"
		"lbu     %[a], 0(%[w])\n\t"
		"vdot.q  S710, C500, C700\n\t"
		"vdot.q  S711, C510, C700\n\t"
		"vdot.q  S712, C520, C700\n\t"
		"mtv     %[a], S730\n\t"
		"vi2f.s  S730, S730, 1/2^7\n\t"        /* weight / 128 */
		"addiu   %[w], %[w], 1\n\t"
		"addiu   %[bp], %[bp], 48\n\t"
		"vscl.t  C710, C710, S730\n\t"
		"addiu   %[k], %[k], -1\n\t"
		"vadd.t  C720, C720, C710\n\t"
		"bnez    %[k], 2b\n\t"
		"nop\n\t"
		"vtfm4.q C710, E600, C720\n\t"
		"vrcp.s  S730, S713\n\t"
		"vscl.t  C710, C710, S730\n\t"
		"addu    %[pos], %[pos], %[stride]\n\t"
		"addu    %[src], %[src], %[stride]\n\t"
		"sv.s    S710, 0(%[out])\n\t"
		"sv.s    S711, 4(%[out])\n\t"
		"sv.s    S712, 8(%[out])\n\t"
		"addiu   %[n], %[n], -1\n\t"
		"bnez    %[n], 1b\n\t"
		"addiu   %[out], %[out], 12\n\t"
		".set pop\n"
		: [src] "+r"(src), [pos] "+r"(pos), [out] "+r"(out), [n] "+r"(n), [a] "=&r"(a), [b] "=&r"(b),
		  [c] "=&r"(c), [k] "=&r"(k), [w] "=&r"(w), [bp] "=&r"(bp)
		: [f] "r"(&s_frame.screen), [stride] "r"(stride), [bones] "r"(bones), [bone0] "r"(bone0)
		: "memory");
}

/* Per target k: C700 = target position, times its weight (lv.s S730), summed into C720. */
static void vfpu_morph(const unsigned char *src, int stride, int targets, unsigned char *out, int n)
{
	const unsigned char *p;
	const float *wp;
	int a, b, c, k;
	if (n <= 0) return;
	__asm__ volatile(
		".set push\n\t.set noreorder\n\t"
		"lv.q    C600,  0(%[f])\n\t"
		"lv.q    C610, 16(%[f])\n\t"
		"lv.q    C620, 32(%[f])\n\t"
		"lv.q    C630, 48(%[f])\n\t"
		"vone.s  S723\n\t"
		"1:\n\t"
		"vzero.t C720\n\t"
		"move    %[p], %[src]\n\t"
		"move    %[wp], %[weights]\n\t"
		"move    %[k], %[targets]\n\t"
		"2:\n\t"
		"lh      %[a], 0(%[p])\n\t"
		"lh      %[b], 2(%[p])\n\t"
		"lh      %[c], 4(%[p])\n\t"
		"lv.s    S730, 0(%[wp])\n\t"           /* morph weight */
		"mtv     %[a], S700\n\t"
		"mtv     %[b], S701\n\t"
		"mtv     %[c], S702\n\t"
		"vi2f.t  C700, C700, 1/2^15\n\t"
		"addiu   %[p], %[p], 6\n\t"
		"addiu   %[wp], %[wp], 4\n\t"
		"vscl.t  C700, C700, S730\n\t"
		"addiu   %[k], %[k], -1\n\t"
		"vadd.t  C720, C720, C700\n\t"
		"bnez    %[k], 2b\n\t"
		"nop\n\t"
		"vtfm4.q C710, E600, C720\n\t"
		"vrcp.s  S730, S713\n\t"
		"vscl.t  C710, C710, S730\n\t"
		"addu    %[src], %[src], %[stride]\n\t"
		"sv.s    S710, 0(%[out])\n\t"
		"sv.s    S711, 4(%[out])\n\t"
		"sv.s    S712, 8(%[out])\n\t"
		"addiu   %[n], %[n], -1\n\t"
		"bnez    %[n], 1b\n\t"
		"addiu   %[out], %[out], 12\n\t"
		".set pop\n"
		: [src] "+r"(src), [out] "+r"(out), [n] "+r"(n), [a] "=&r"(a), [b] "=&r"(b), [c] "=&r"(c),
		  [k] "=&r"(k), [p] "=&r"(p), [wp] "=&r"(wp)
		: [f] "r"(&s_frame.screen), [stride] "r"(stride), [targets] "r"(targets), [weights] "r"(s_frame.morph)
		: "memory");
}

/*
 * Matrix 5 = world matrix; C400 = direction to the directional light, C410 its colour, C420 ambient,
 * C430 = (0, 1, 255/256, 2^-9); C230 = 2^-9 x 4. Per vertex: C730 = model normal, C710 = world
 * normal, C700 = position, C720 = colour. Per point light: C200 position, C210 colour,
 * C220 (k0, k1, k2), C300 = world position, C310 = vector to the light, S320.. scalars.
 * Colour out: clamp to [0, 1] (vsat0), c x 255/256 + 2^-9, x 2^31 (vf2iz), the top 8 bits of each
 * (vi2uc) = round(c x 255), as the scalar path.
 */
static void vfpu_light(const unsigned char *src, int stride, int points, unsigned char *out, int n)
{
	const float *lp;
	int a, b, c, k;
	if (n <= 0) return;
	__asm__ volatile(
		".set push\n\t.set noreorder\n\t"
		"lv.q    C600, %[o_screen]+0(%[f])\n\t"
		"lv.q    C610, %[o_screen]+16(%[f])\n\t"
		"lv.q    C620, %[o_screen]+32(%[f])\n\t"
		"lv.q    C630, %[o_screen]+48(%[f])\n\t"
		"lv.q    C500, %[o_world]+0(%[f])\n\t"
		"lv.q    C510, %[o_world]+16(%[f])\n\t"
		"lv.q    C520, %[o_world]+32(%[f])\n\t"
		"lv.q    C530, %[o_world]+48(%[f])\n\t"
		"lv.q    C400, %[o_dir](%[f])\n\t"
		"lv.q    C410, %[o_dir_colour](%[f])\n\t"
		"lv.q    C420, %[o_ambient](%[f])\n\t"
		"lv.q    C430, %[o_consts](%[f])\n\t"
		"lv.q    C230, %[o_half_lsb](%[f])\n\t"
		"vone.s  S703\n\t"
		"1:\n\t"
		"lb      %[a], 0(%[src])\n\t"
		"lb      %[b], 1(%[src])\n\t"
		"lb      %[c], 2(%[src])\n\t"
		"mtv     %[a], S730\n\t"
		"mtv     %[b], S731\n\t"
		"mtv     %[c], S732\n\t"
		"vi2f.t  C730, C730, 1/2^7\n\t"        /* model normal, s8 / 128 */
		"lh      %[a], 4(%[src])\n\t"
		"lh      %[b], 6(%[src])\n\t"
		"lh      %[c], 8(%[src])\n\t"
		"vtfm3.t C710, E500, C730\n\t"         /* world normal */
		"mtv     %[a], S700\n\t"
		"mtv     %[b], S701\n\t"
		"mtv     %[c], S702\n\t"
		"vi2f.t  C700, C700, 1/2^15\n\t"
		"vdot.t  S733, C710, C400\n\t"         /* N.L */
		"vmax.s  S733, S733, S430\n\t"
		"vscl.t  C720, C410, S733\n\t"
		"vadd.t  C720, C720, C420\n\t"         /* + ambient */
		"beqz    %[points], 4f\n\t"
		"move    %[k], %[points]\n\t"          /* delay slot */
		"vtfm4.q C300, E500, C700\n\t"         /* world position */
		"move    %[lp], %[light0]\n\t"
		"3:\n\t"
		"lv.q    C200,  0(%[lp])\n\t"
		"lv.q    C210, 16(%[lp])\n\t"
		"lv.q    C220, 32(%[lp])\n\t"
		"vsub.t  C310, C200, C300\n\t"         /* to the light */
		"vdot.t  S320, C310, C310\n\t"         /* d^2 */
		"vdot.t  S323, C710, C310\n\t"         /* N.(unnormalized L) */
		"vrsq.s  S321, S320\n\t"               /* 1 / d */
		"vmul.s  S322, S320, S321\n\t"         /* d */
		"vmul.s  S323, S323, S321\n\t"         /* N.L */
		"vmax.s  S323, S323, S430\n\t"
		"vmov.s  S330, S431\n\t"               /* (1, d, d^2) */
		"vmov.s  S331, S322\n\t"
		"vmov.s  S332, S320\n\t"
		"vdot.t  S333, C330, C220\n\t"         /* k0 + k1 d + k2 d^2 */
		"vrcp.s  S333, S333\n\t"
		"vmul.s  S323, S323, S333\n\t"
		"vscl.t  C310, C210, S323\n\t"
		"addiu   %[k], %[k], -1\n\t"
		"vadd.t  C720, C720, C310\n\t"
		"bnez    %[k], 3b\n\t"
		"addiu   %[lp], %[lp], 48\n\t"         /* delay slot */
		"4:\n\t"
		"vsat0.t C720, C720\n\t"
		"vone.s  S723\n\t"                     /* alpha 1 */
		"vscl.q  C720, C720, S432\n\t"
		"vadd.q  C720, C720, C230\n\t"
		"vf2iz.q C720, C720, 1/2^31\n\t"
		"vi2uc.q S730, C720\n\t"               /* 0xAABBGGRR */
		"vtfm4.q C710, E600, C700\n\t"
		"vrcp.s  S731, S713\n\t"
		"vscl.t  C710, C710, S731\n\t"
		"addu    %[src], %[src], %[stride]\n\t"
		"sv.s    S730, 0(%[out])\n\t"
		"sv.s    S710, 4(%[out])\n\t"
		"sv.s    S711, 8(%[out])\n\t"
		"sv.s    S712, 12(%[out])\n\t"
		"addiu   %[n], %[n], -1\n\t"
		"bnez    %[n], 1b\n\t"
		"addiu   %[out], %[out], 16\n\t"
		".set pop\n"
		: [src] "+r"(src), [out] "+r"(out), [n] "+r"(n), [a] "=&r"(a), [b] "=&r"(b), [c] "=&r"(c),
		  [k] "=&r"(k), [lp] "=&r"(lp)
		: [f] "r"(&s_frame), [stride] "r"(stride), [points] "r"(points), [light0] "r"(&s_frame.points[0][0][0]),
		  OFS(screen), OFS(world), OFS(dir), OFS(dir_colour), OFS(ambient), OFS(consts), OFS(half_lsb)
		: "memory");
}

/*
 * C400, C410, C420 = the world matrix's x, y, z columns (E400 as a 3x3: the normals), C430 = light direction;
 * C200 light colour, C210 ambient, C220 = (0, 1, 255/256, 2^-9), C230 = 2^-9 x 4. Per vertex:
 * C700 position, C730 model normal, C720 skinned position, C310 skinned normal. Per bone: C500,
 * C510, C520 rows, S710..S712 and S300..S302 the transformed position and normal, S320 the weight.
 */
static void vfpu_character(const unsigned char *src, int stride, int bones, unsigned char *out, int n)
{
	const float *bone0 = &s_frame.bones[0][0][0];
	const unsigned char *w;
	const float *bp;
	int a, b, c, k;
	if (n <= 0) return;
	__asm__ volatile(
		".set push\n\t.set noreorder\n\t"
		"lv.q    C600, %[o_screen]+0(%[f])\n\t"
		"lv.q    C610, %[o_screen]+16(%[f])\n\t"
		"lv.q    C620, %[o_screen]+32(%[f])\n\t"
		"lv.q    C630, %[o_screen]+48(%[f])\n\t"
		"lv.q    C400, %[o_world]+0(%[f])\n\t"
		"lv.q    C410, %[o_world]+16(%[f])\n\t"
		"lv.q    C420, %[o_world]+32(%[f])\n\t"
		"lv.q    C430, %[o_dir](%[f])\n\t"
		"lv.q    C200, %[o_dir_colour](%[f])\n\t"
		"lv.q    C210, %[o_ambient](%[f])\n\t"
		"lv.q    C220, %[o_consts](%[f])\n\t"
		"lv.q    C230, %[o_half_lsb](%[f])\n\t"
		"vone.s  S703\n\t"
		"vone.s  S723\n\t"
		"1:\n\t"
		"lh      %[a], 8(%[src])\n\t"
		"lh      %[b], 10(%[src])\n\t"
		"lh      %[c], 12(%[src])\n\t"
		"mtv     %[a], S700\n\t"
		"mtv     %[b], S701\n\t"
		"mtv     %[c], S702\n\t"
		"lb      %[a], 4(%[src])\n\t"
		"lb      %[b], 5(%[src])\n\t"
		"lb      %[c], 6(%[src])\n\t"
		"vi2f.t  C700, C700, 1/2^15\n\t"
		"mtv     %[a], S730\n\t"
		"mtv     %[b], S731\n\t"
		"mtv     %[c], S732\n\t"
		"vi2f.t  C730, C730, 1/2^7\n\t"
		"vzero.t C720\n\t"
		"vzero.t C310\n\t"
		"move    %[w], %[src]\n\t"
		"move    %[bp], %[bone0]\n\t"
		"move    %[k], %[bones]\n\t"
		"2:\n\t"
		"lv.q    C500,  0(%[bp])\n\t"
		"lv.q    C510, 16(%[bp])\n\t"
		"lv.q    C520, 32(%[bp])\n\t"
		"lbu     %[a], 0(%[w])\n\t"
		"vdot.q  S710, C500, C700\n\t"         /* bone x position */
		"vdot.q  S711, C510, C700\n\t"
		"vdot.q  S712, C520, C700\n\t"
		"vdot.t  S300, C500, C730\n\t"         /* bone 3x3 x normal */
		"vdot.t  S301, C510, C730\n\t"
		"vdot.t  S302, C520, C730\n\t"
		"mtv     %[a], S320\n\t"
		"vi2f.s  S320, S320, 1/2^7\n\t"
		"addiu   %[w], %[w], 1\n\t"
		"addiu   %[bp], %[bp], 48\n\t"
		"vscl.t  C710, C710, S320\n\t"
		"vscl.t  C300, C300, S320\n\t"
		"addiu   %[k], %[k], -1\n\t"
		"vadd.t  C720, C720, C710\n\t"
		"vadd.t  C310, C310, C300\n\t"
		"bnez    %[k], 2b\n\t"
		"nop\n\t"
		"vtfm3.t C300, E400, C310\n\t"         /* world normal */
		"vdot.t  S321, C300, C430\n\t"
		"vmax.s  S321, S321, S220\n\t"
		"vscl.t  C710, C200, S321\n\t"
		"vadd.t  C710, C710, C210\n\t"
		"vsat0.t C710, C710\n\t"
		"vone.s  S713\n\t"
		"vscl.q  C710, C710, S222\n\t"
		"vadd.q  C710, C710, C230\n\t"
		"vf2iz.q C710, C710, 1/2^31\n\t"
		"vi2uc.q S321, C710\n\t"
		"vtfm4.q C710, E600, C720\n\t"
		"vrcp.s  S322, S713\n\t"
		"vscl.t  C710, C710, S322\n\t"
		"addu    %[src], %[src], %[stride]\n\t"
		"sv.s    S321, 0(%[out])\n\t"
		"sv.s    S710, 4(%[out])\n\t"
		"sv.s    S711, 8(%[out])\n\t"
		"sv.s    S712, 12(%[out])\n\t"
		"addiu   %[n], %[n], -1\n\t"
		"bnez    %[n], 1b\n\t"
		"addiu   %[out], %[out], 16\n\t"
		".set pop\n"
		: [src] "+r"(src), [out] "+r"(out), [n] "+r"(n), [a] "=&r"(a), [b] "=&r"(b), [c] "=&r"(c),
		  [k] "=&r"(k), [w] "=&r"(w), [bp] "=&r"(bp)
		: [f] "r"(&s_frame), [stride] "r"(stride), [bones] "r"(bones), [bone0] "r"(bone0),
		  OFS(screen), OFS(world), OFS(dir), OFS(dir_colour), OFS(ambient), OFS(consts), OFS(half_lsb)
		: "memory");
}

/* ------------------------------------------------------------------ one frame of a vertex row */

typedef struct {
	const OffTest *t;
	unsigned char *src, *out;
	int vtype_in, stride_in, pos_ofs;
	int vtype_out, stride_out;
} RowCtx;

/* The vertex math of one frame (CPU and VFPU rows). */
static void run_paths(const RowCtx *x, int vfpu, unsigned char *out)
{
	const OffTest *t = x->t;
	frame_setup();
	switch (t->workload) {
	case OW_TRANSFORM:
		if (vfpu) vfpu_transform(x->src, x->stride_in, out, MESH_VERTS);
		else cpu_transform(x->src, x->stride_in, out, MESH_VERTS);
		break;
	case OW_SKIN:
		if (vfpu) vfpu_skin(x->src, x->stride_in, x->pos_ofs, t->count, out, MESH_VERTS);
		else cpu_skin(x->src, x->stride_in, x->pos_ofs, t->count, out, MESH_VERTS);
		break;
	case OW_LIGHT:
		if (vfpu) vfpu_light(x->src, x->stride_in, t->count, out, MESH_VERTS);
		else cpu_light(x->src, x->stride_in, t->count, out, MESH_VERTS);
		break;
	case OW_MORPH:
		if (vfpu) vfpu_morph(x->src, x->stride_in, t->count, out, MESH_VERTS);
		else cpu_morph(x->src, x->stride_in, t->count, out, MESH_VERTS);
		break;
	default:   /* OW_CHARACTER */
		if (vfpu) vfpu_character(x->src, x->stride_in, t->count, out, MESH_VERTS);
		else cpu_character(x->src, x->stride_in, t->count, out, MESH_VERTS);
		break;
	}
}

static void emit_lights(int points)
{
	ScePspFVector3 v;
	int i;
	sceGuEnable(GU_LIGHTING);
	sceGuAmbient(AMBIENT_8888);
	sceGuModelColor(0, 0xFFFFFFFF, 0xFFFFFFFF, 0xFFFFFFFF);   /* emissive 0; material white */
	v.x = s_frame.dir[0]; v.y = s_frame.dir[1]; v.z = s_frame.dir[2];
	sceGuEnable(GU_LIGHT0);
	sceGuLight(0, GU_DIRECTIONAL, GU_DIFFUSE, &v);
	sceGuLightColor(0, GU_DIFFUSE, DIR_8888);
	sceGuLightColor(0, GU_AMBIENT, 0);
	for (i = 0; i < 3; ++i) {
		if (i >= points) {
			sceGuDisable(GU_LIGHT1 + i);
			continue;
		}
		v.x = s_point_pos[i][0]; v.y = s_point_pos[i][1]; v.z = s_point_pos[i][2];
		sceGuEnable(GU_LIGHT1 + i);
		sceGuLight(1 + i, GU_POINTLIGHT, GU_DIFFUSE, &v);
		sceGuLightColor(1 + i, GU_DIFFUSE, s_point_8888[i]);
		sceGuLightColor(1 + i, GU_AMBIENT, 0);
		sceGuLightAtt(1 + i, s_point_att[0], s_point_att[1], s_point_att[2]);
	}
}

/* The frame's command list in the shared CALL list: the GE rows' state, then one draw per strip. */
static const char *emit_list(const RowCtx *x)
{
	const OffTest *t = x->t;
	const unsigned char *base = t->method == OM_GE ? x->src : x->out;
	const int vtype = t->method == OM_GE ? x->vtype_in : x->vtype_out;
	const int stride = t->method == OM_GE ? x->stride_in : x->stride_out;
	int s;
	big_list_begin();
	if (t->method == OM_GE) {
		sceGuSetMatrix(GU_PROJECTION, &s_proj);
		sceGuSetMatrix(GU_VIEW, &s_view);
		sceGuSetMatrix(GU_MODEL, &s_frame.world);
		if (t->workload == OW_SKIN || t->workload == OW_CHARACTER)
			for (s = 0; s < t->count; ++s) sceGuBoneMatrix(s, &s_bone_mat[s]);
		if (t->workload == OW_MORPH)
			for (s = 0; s < t->count; ++s) sceGuMorphWeight(s, s_frame.morph[s]);
		if (t->workload == OW_LIGHT) emit_lights(t->count);
		if (t->workload == OW_CHARACTER) emit_lights(0);
	}
	for (s = 0; s < STRIPS; ++s)
		sceGuDrawArray(GU_TRIANGLE_STRIP, vtype, STRIP_VERTS, NULL, base + (unsigned)(s * STRIP_VERTS * stride));
	return big_list_end();
}

/* ------------------------------------------------------------------ render state */

/* Row B's state (big_base_state: cleared 5650 target, no texture, no depth), culling off, morph weight 0 = 1. */
static void apply_off_state(const void *test, const unsigned char *tex)
{
	(void)test; (void)tex;
	big_base_state(0, 0);
	sceGuStart(GU_DIRECT, g_setup_list);
	sceGuDisable(GU_CULL_FACE);
	sceGuMorphWeight(0, 1.0f);
	sceGuFinish();
	sceGuSync(0, 0);
}

/* Leaves the state the other suites expect. */
static void reset_off_state(void)
{
	int i;
	sceGuStart(GU_DIRECT, g_setup_list);
	sceGuDisable(GU_LIGHTING);
	for (i = 0; i < 4; ++i) sceGuDisable(GU_LIGHT0 + i);
	sceGuMorphWeight(0, 1.0f);
	sceGuEnable(GU_CULL_FACE);
	sceGuFrontFace(g_visible_face);
	sceGuFinish();
	sceGuSync(0, 0);
}

/* ------------------------------------------------------------------ the picture check */

static unsigned short s_ref_frame[SCR_W * SCR_H];   /* the GE row's picture of the current workload */
static int s_ref_px;

static void save_reference(void)
{
	const unsigned short *fb = (const unsigned short *)(VRAM_UNCACHED + RENDER_FB_OFS);
	int x, y;
	s_ref_px = 0;
	for (y = 0; y < SCR_H; ++y)
		for (x = 0; x < SCR_W; ++x) {
			unsigned short c = fb[y * BUF_W + x];
			s_ref_frame[y * SCR_W + x] = c;
			s_ref_px += c != 0;
		}
}

static int channel_differs(unsigned a, unsigned b, int shift, unsigned mask, int tol)
{
	int d = (int)((a >> shift) & mask) - (int)((b >> shift) & mask);
	return d > tol || d < -tol;
}

/* Drawn pixels, mask mismatches and colour differences of the frame in the render target against the reference. */
static void compare_frame(OffResult *o)
{
	const unsigned short *fb = (const unsigned short *)(VRAM_UNCACHED + RENDER_FB_OFS);
	int x, y;
	o->drawn_px = o->mask_mismatch_px = o->colour_diff_px = 0;
	o->reference_px = s_ref_px;
	for (y = 0; y < SCR_H; ++y)
		for (x = 0; x < SCR_W; ++x) {
			const unsigned now = fb[y * BUF_W + x], ref = s_ref_frame[y * SCR_W + x];
			o->drawn_px += now != 0;
			if ((now != 0) != (ref != 0))
				++o->mask_mismatch_px;
			else if (now && (channel_differs(now, ref, 0, 31, 2) || channel_differs(now, ref, 5, 63, 4) ||
				channel_differs(now, ref, 11, 31, 2)))
				++o->colour_diff_px;   /* 5650: about 16/255 per channel */
		}
}

/* VFPU output against the scalar output (x, y in pixels, depth, colour bytes). Returns 1 if within tolerance. */
static int compare_outputs(const RowCtx *x, const unsigned char *vfpu, const unsigned char *cpu, OffResult *o)
{
	const int lit = x->vtype_out == OUT_LIT, pos = lit ? 4 : 0;
	float worst_xy = 0.0f, worst_z = 0.0f;
	int worst_c = 0, v, k;
	for (v = 0; v < MESH_VERTS; ++v) {
		const float *a = (const float *)(vfpu + v * x->stride_out + pos), *b = (const float *)(cpu + v * x->stride_out + pos);
		for (k = 0; k < 3; ++k) {
			float d = fabsf(a[k] - b[k]);
			if (!(d == d)) d = 1e9f;   /* NaN */
			if (k < 2 && d > worst_xy) worst_xy = d;
			if (k == 2 && d > worst_z) worst_z = d;
		}
		if (lit)
			for (k = 0; k < 4; ++k) {
				int d = (int)vfpu[v * x->stride_out + k] - (int)cpu[v * x->stride_out + k];
				if (d < 0) d = -d;
				if (d > worst_c) worst_c = d;
			}
	}
	o->vfpu_err_px = worst_xy;
	o->vfpu_err_colour = worst_c;
	return worst_xy <= VFPU_TOL_PX && worst_z <= VFPU_TOL_Z && worst_c <= VFPU_TOL_COLOUR;
}

/* ------------------------------------------------------------------ running a vertex row */

static RowCtx s_ctx;
static int s_ctx_workload = -1, s_ctx_count = -1;
static double s_scalar_cpu;     /* the c row's CPU of the current workload */

/* Builds the workload's source mesh and draws its GE reference, once per workload. */
static void prepare_workload(const OffTest *t)
{
	VtxLayout l;
	const OffTest ge = { "ref", "reference", "-", t->workload, OM_GE, t->count };
	if (s_ctx_workload == t->workload && s_ctx_count == t->count) return;
	s_ctx_workload = t->workload;
	s_ctx_count = t->count;
	s_ctx.src = g_ram_mesh + SRC_OFS;
	s_ctx.out = g_ram_mesh + OUT_OFS;
	if (t->workload == OW_MORPH) set_morph_weights(t->count);
	build_source(t, s_ctx.src, &s_ctx.vtype_in, &s_ctx.stride_in);
	vtx_layout(s_ctx.vtype_in, &l);
	s_ctx.pos_ofs = l.pos_ofs;
	sceKernelDcacheWritebackInvalidateRange(s_ctx.src, (unsigned)(s_ctx.stride_in * MESH_VERTS));
	s_ctx.vtype_out = (t->workload == OW_LIGHT || t->workload == OW_CHARACTER) ? OUT_LIT : OUT_POS;
	s_ctx.stride_out = s_ctx.vtype_out == OUT_LIT ? 16 : 12;
	s_scalar_cpu = 0.0;

	s_ctx.t = &ge;
	emit_list(&s_ctx);
	apply_off_state(NULL, NULL);
	big_run_list(1);
	save_reference();
	s_ctx.t = NULL;
}

/*
 * CPU time of one row: one warm-up frame, then RUNS runs of CPU_FRAMES frames. A frame: the vertex
 * math, the cache writeback of the output, the command list (GE rows: the list only).
 */
static void time_cpu(const RowCtx *x, OffResult *o)
{
	const double kverts = MESH_VERTS / 1000.0;
	const int method = x->t->method;
	int run, f;
	o->frames = CPU_FRAMES;
	for (run = -1; run < RUNS; ++run) {
		const int frames = run < 0 ? 1 : CPU_FRAMES;
		SceInt64 tv = 0, tw = 0, tl = 0;
		if (method == OM_GE) {
			SceInt64 t0 = sceKernelGetSystemTimeWide();
			for (f = 0; f < frames; ++f) emit_list(x);
			tl = sceKernelGetSystemTimeWide() - t0;
		} else {
			for (f = 0; f < frames; ++f) {
				SceInt64 t0 = sceKernelGetSystemTimeWide(), t1, t2;
				run_paths(x, method == OM_VFPU, x->out);
				t1 = sceKernelGetSystemTimeWide();
				sceKernelDcacheWritebackRange(x->out, (unsigned)(x->stride_out * MESH_VERTS));
				t2 = sceKernelGetSystemTimeWide();
				emit_list(x);
				tl += sceKernelGetSystemTimeWide() - t2;
				tv += t1 - t0;
				tw += t2 - t1;
			}
		}
		if (run < 0) continue;
		o->vertex_us[run] = (double)tv / frames / kverts;
		o->wb_us[run] = (double)tw / frames / kverts;
		o->list_us[run] = (double)tl / frames / kverts;
		o->cpu_us[run] = o->vertex_us[run] + o->wb_us[run] + o->list_us[run];
	}
}

/* The asm of the lit paths reads fixed offsets: light normal 0, pos 4; character weights 0, normal 4, pos 8. */
static int layout_ok(const OffTest *t)
{
	VtxLayout l;
	vtx_layout(s_ctx.vtype_in, &l);
	if (t->workload == OW_LIGHT) return l.normal_ofs == 0 && l.pos_ofs == 4 && l.stride == 10;
	if (t->workload == OW_CHARACTER) return l.weight_ofs == 0 && l.normal_ofs == 4 && l.pos_ofs == 8 && l.stride == 14;
	return 1;
}

static void run_vertex_row(const OffTest *t, OffResult *o)
{
	const char *err;
	int vfpu_ok = 1, k;
	double ge_us[RUNS];

	prepare_workload(t);
	if (!layout_ok(t)) {
		o->r.skip_reason = "layout";
		o->verdict = "skipped";
		return;
	}
	s_ctx.t = t;
	o->verts = MESH_VERTS;
	o->draws = STRIPS;
	o->vtype_in = s_ctx.vtype_in;
	o->stride_in = s_ctx.stride_in;
	o->vtype_out = t->method == OM_GE ? s_ctx.vtype_in : s_ctx.vtype_out;
	o->stride_out = t->method == OM_GE ? s_ctx.stride_in : s_ctx.stride_out;

	if (t->method == OM_VFPU) {   /* the VFPU output must match the scalar output first */
		unsigned char *chk = g_ram_mesh + CHK_OFS;
		run_paths(&s_ctx, 0, chk);
		run_paths(&s_ctx, 1, s_ctx.out);
		vfpu_ok = compare_outputs(&s_ctx, s_ctx.out, chk, o);
	}

	time_cpu(&s_ctx, o);
	o->cpu = big_median(o->cpu_us);
	if (t->method == OM_CPU) s_scalar_cpu = o->cpu;
	o->freed = s_scalar_cpu - o->cpu;

	/* The list of the last frame is in the shared CALL list; the GE draws it. */
	err = emit_list(&s_ctx);
	if (err) {
		o->r.skip_reason = err;
		o->verdict = "skipped";
		return;
	}
	o->r.layers_per_pass = 1;
	o->r.draws_per_pass = STRIPS;
	o->r.tris_per_pass = MESH_TRIS;
	o->r.coverage_expected = 100.0f * s_ref_px / (SCR_W * SCR_H);
	big_measure_ex(&o->r, apply_off_state, t, NULL, 0, 1, SHOW_FRAMES);
	for (k = 0; k < RUNS; ++k)
		ge_us[k] = o->r.passes ? o->r.ms[k] * 1000.0 / o->r.passes / (MESH_VERTS / 1000.0) : 0.0;
	memcpy(o->ge_us, ge_us, sizeof(ge_us));
	o->ge = big_median(ge_us);
	o->total = o->cpu + o->ge;

	compare_frame(o);   /* the frame of the last run is still in the render target */
	if (g_probe_blind)
		o->verdict = "probe blind";
	else if (!vfpu_ok)
		o->verdict = "vfpu differs";
	else
		o->verdict = (s_ref_px > 0 && o->mask_mismatch_px * 100 <= s_ref_px) ? "ok" : "mask differs";
}

/* ------------------------------------------------------------------ rebuild or cache */

typedef struct { float pos[3], nrm[3], uv[2]; } SrcVertex;   /* a port's float mesh: 32 bytes */

/* Float mesh -> GE format: u16 uv (value / 32768), s8 normal, s16 position. */
static void convert_mesh(const SrcVertex *s, unsigned char *d, int k)
{
	for (; k > 0; --k, ++s, d += R_STRIDE) {
		unsigned short *uv = (unsigned short *)d;
		signed char *nr = (signed char *)(d + 4);
		short *p = (short *)(d + 8);
		uv[0] = (unsigned short)(int)(s->uv[0] * 32768.0f);
		uv[1] = (unsigned short)(int)(s->uv[1] * 32768.0f);
		nr[0] = (signed char)(int)(s->nrm[0] * 127.0f);
		nr[1] = (signed char)(int)(s->nrm[1] * 127.0f);
		nr[2] = (signed char)(int)(s->nrm[2] * 127.0f);
		d[7] = 0;
		p[0] = (short)(int)(s->pos[0] * 32767.0f);
		p[1] = (short)(int)(s->pos[1] * 32767.0f);
		p[2] = (short)(int)(s->pos[2] * 32767.0f);
	}
}

static ScePspFMatrix4 s_rmat[8];

static void emit_mesh_draws(const unsigned char *verts, int k)
{
	int s;
	for (s = 0; s < k / R_STRIP; ++s)
		sceGuDrawArray(GU_TRIANGLE_STRIP, R_VTYPE, R_STRIP, NULL, verts + s * R_STRIP * R_STRIDE);
}

/* One timed run of `frames` frames; returns microseconds. */
static SceInt64 time_rebuild(int cached, const SrcVertex *src, unsigned char *out, unsigned int *const *sub,
	int k, int meshes, int frames)
{
	SceInt64 t0 = sceKernelGetSystemTimeWide();
	int f, m;
	for (f = 0; f < frames; ++f) {
		big_list_begin();
		for (m = 0; m < meshes; ++m) {
			sceGuSetMatrix(GU_MODEL, &s_rmat[m & 7]);
			if (cached) {
				sceGuCallList(sub[m]);
			} else {
				unsigned char *d = out + (unsigned)m * k * R_STRIDE;
				convert_mesh(src + m * k, d, k);
				sceKernelDcacheWritebackRange(d, (unsigned)(k * R_STRIDE));
				emit_mesh_draws(d, k);
			}
		}
		big_list_end();
	}
	return sceKernelGetSystemTimeWide() - t0;
}

/*
 * One rebuild row and one cache row share their data: run both when the rebuild row comes up and
 * store the cache row's result too (rows i and i + 1).
 */
static void run_rebuild_pair(int i)
{
	const OffTest *t = &g_off_tests[i];
	OffResult *ra = &g_off_results[i], *rb = &g_off_results[i + 1];
	const int k = t->count, meshes = R_FRAME_VERTS / k, words = (k / R_STRIP) * 8 + 16;
	const unsigned bytes = (unsigned)(R_FRAME_VERTS * R_STRIDE);
	SrcVertex *src = (SrcVertex *)memalign(64, sizeof(SrcVertex) * R_FRAME_VERTS);
	unsigned char *out = (unsigned char *)memalign(64, bytes), *built = (unsigned char *)memalign(64, bytes);
	unsigned int *subs = (unsigned int *)memalign(16, sizeof(unsigned int) * words * meshes);
	unsigned int *sub[R_FRAME_VERTS / R_STRIP];
	VtxLayout l;
	int v, m, run, pass;

	vtx_layout(R_VTYPE, &l);
	for (pass = 0; pass < 2; ++pass) {
		OffResult *o = pass ? rb : ra;
		o->verts = k;
		o->meshes = meshes;
		o->draws = meshes * (k / R_STRIP);
		o->vtype_in = R_VTYPE;
		o->stride_in = R_STRIDE;
		o->vtype_out = R_VTYPE;
		o->stride_out = R_STRIDE;
		o->frames = R_FRAMES;
	}
	if (!src || !out || !built || !subs || l.stride != R_STRIDE || l.uv_ofs != 0 || l.normal_ofs != 4 || l.pos_ofs != 8) {
		ra->r.skip_reason = rb->r.skip_reason = (l.stride != R_STRIDE) ? "layout" : "no memory";
		ra->verdict = rb->verdict = "skipped";
		goto done;
	}

	/* The float meshes: each mesh a patch of strips of R_STRIP vertices, every mesh different. */
	for (v = 0; v < R_FRAME_VERTS; ++v) {
		const int j = v % R_STRIP, strip = v / R_STRIP;
		const float x = -0.9f + 1.8f * (j >> 1) / (R_STRIP / 2), z = -0.5f + 0.03f * ((strip & 31) + (j & 1));
		SrcVertex *s = &src[v];
		s->pos[0] = x; s->pos[1] = height(x, z) + 0.001f * (v / k); s->pos[2] = z;
		s->nrm[0] = 0.0f; s->nrm[1] = 0.9f; s->nrm[2] = 0.43f;
		s->uv[0] = 0.5f + 0.45f * x; s->uv[1] = 0.5f + 0.45f * z;
	}
	for (m = 0; m < 8; ++m) {
		ScePspFVector3 move = { 0.1f * m, 0.0f, 0.0f };
		gumLoadIdentity(&s_rmat[m]);
		gumTranslate(&s_rmat[m], &move);
	}

	/* The cache row's data, built once: vertex buffers and one sub-list per mesh. */
	for (m = 0; m < meshes; ++m) {
		sub[m] = subs + m * words;
		convert_mesh(src + m * k, built + (unsigned)m * k * R_STRIDE, k);
	}
	sceKernelDcacheWritebackRange(built, bytes);
	for (m = 0; m < meshes; ++m) {
		sceGuStart(GU_CALL, sub[m]);
		emit_mesh_draws(built + (unsigned)m * k * R_STRIDE, k);
		sceGuFinish();
	}
	sceKernelDcacheWritebackRange(subs, sizeof(unsigned int) * words * meshes);

	for (pass = 0; pass < 2; ++pass) {
		OffResult *o = pass ? rb : ra;
		time_rebuild(pass, src, out, sub, k, meshes, 1);   /* warm-up */
		for (run = 0; run < RUNS; ++run)
			o->cpu_us[run] = (double)time_rebuild(pass, src, out, sub, k, meshes, R_FRAMES) / (R_FRAMES * meshes);
		o->cpu = big_median(o->cpu_us);
	}
	ra->ratio = rb->ratio = rb->cpu > 0.0 ? ra->cpu / rb->cpu : 0.0;
	rb->freed = ra->cpu - rb->cpu;   /* per mesh: what the call list saves */
	ra->verdict = memcmp(out, built, bytes) == 0 ? "ok" : "data differs";
	rb->verdict = "ok";

done:
	free(subs);
	free(built);
	free(out);
	free(src);
}

/* ------------------------------------------------------------------ the suite */

/* Runs the whole suite. The caller prints and logs the results. */
void run_offload(void)
{
	int i;
	memset(g_off_results, 0, sizeof(g_off_results));
	g_big_vram_peak = 0;
	g_big_vram_overflow = 0;
	g_big_list_peak = 0;
	s_ctx_workload = s_ctx_count = -1;
	pspDebugScreenClear();
	set_clock(0);
	print_offload(0, "making the mesh...", 0);
	make_frame_data();
	calibrate_face();
	for (i = 0; i < g_num_off_tests && !g_exit; ++i) {
		const OffTest *t = &g_off_tests[i];
		char status[64];
		snprintf(status, sizeof(status), "running %s (%d/%d)...", t->id, i + 1, g_num_off_tests);
		print_offload(i, status, off_page_of(i));
		if (t->method == OM_REBUILD) {
			run_rebuild_pair(i);
			++i;   /* the cache row ran with it */
		} else {
			run_vertex_row(t, &g_off_results[i]);
		}
	}
	reset_off_state();
	set_clock(0);
}
