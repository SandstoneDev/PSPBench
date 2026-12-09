/*
 * data.c - the test data: ten synthetic stand-ins for real PSP asset types, generated on the PSP.
 *
 * Why synthetic: the bench and its results are public, and real game assets are not ours to publish.
 * Why generated on the PSP: no data files to ship, and every console tests the very same bytes (all
 * generators use fixed seeds and integer maths only; the CRC of each set is in the log so two runs
 * can be compared).
 *
 * The stand-ins try to compress like the real thing, not to look like it. Calibration (README,
 * "Data"): on a private set of real PSP-native assets (swizzled GIM textures and s16 strip models of
 * one port) LZ4HC kept 44 % of the textures and 34 % of the models, zstd-19 36 % and 25 %.
 *
 * Every set is exactly DATA_BYTES (256 KB): items are appended with emit(), and the last item is
 * cut where the buffer ends.
 */
#include <string.h>
#include "cmpbench.h"

DataSet g_data[D_COUNT] = {
	{ "t8",    "T8 swizzled textures + CLUT",      0,   0, 0 },
	{ "t4",    "T4 swizzled textures + CLUT",      0,   0, 0 },
	{ "c16",   "16-bit 5650 textures, swizzled",   2,   0, 0 },
	{ "geo16", "vertices u16 uv, 5650, s16 xyz",   12,  0, 0 },
	{ "geof",  "vertices f32 uv, 8888, f32 xyz",   0,   0, 0 },
	{ "anim",  "anim keys s16 quat+pos, 48 bones", 768, 0, 0 },
	{ "pcm",   "16-bit stereo PCM music",          4,   0, 0 },
	{ "adpcm", "PSP ADPCM (VAG) music",            0,   0, 0 },
	{ "text",  "text and script lines",            0,   0, 0 },
	{ "level", "entity records + collision grid",  32,  0, 0 },
};

/* ------------------------------------------------------------------ output cursor */
static uint8_t *g_out;
static uint32_t g_pos;

static void emit(const void *p, uint32_t n)
{
	if (g_pos >= DATA_BYTES) return;
	if (n > DATA_BYTES - g_pos) n = DATA_BYTES - g_pos;
	memcpy(g_out + g_pos, p, n);
	g_pos += n;
}
static int full(void) { return g_pos >= DATA_BYTES; }

/* ------------------------------------------------------------------ integer noise */
static uint32_t hash32(uint32_t x)
{
	x ^= x >> 16; x *= 0x7FEB352Du;
	x ^= x >> 15; x *= 0x846CA68Bu;
	x ^= x >> 16;
	return x;
}
static int lattice(int x, int y, uint32_t seed) { return (int)(hash32((uint32_t)x * 73856093u ^ (uint32_t)y * 19349663u ^ seed) & 255); }

/* value noise 0..255 at (x, y) / 2^shift, smoothstep-interpolated in 8.8 fixed point */
static int vnoise(int x, int y, int shift, uint32_t seed)
{
	int xi = x >> shift, yi = y >> shift;
	int fx = (x & ((1 << shift) - 1)) << (8 - shift), fy = (y & ((1 << shift) - 1)) << (8 - shift);
	fx = (fx * fx * (768 - 2 * fx)) >> 16;      /* 3t^2 - 2t^3, t in 0..256 */
	fy = (fy * fy * (768 - 2 * fy)) >> 16;
	int a = lattice(xi, yi, seed), b = lattice(xi + 1, yi, seed);
	int c = lattice(xi, yi + 1, seed), d = lattice(xi + 1, yi + 1, seed);
	int ab = a + (((b - a) * fx) >> 8), cd = c + (((d - c) * fx) >> 8);
	return ab + (((cd - ab) * fy) >> 8);
}
/* fractal noise: octaves from 2^top down to 2^(top-oct+1); 0..255 */
static int fbm(int x, int y, int top, int oct, uint32_t seed)
{
	int sum = 0, wsum = 0, w = 128;
	for (int o = 0; o < oct && top - o >= 1; o++) {
		sum += vnoise(x, y, top - o, seed + (uint32_t)o * 977u) * w;
		wsum += w;
		w = w * 5 / 8;
	}
	return sum / wsum;
}

static uint32_t g_rng = 12345u;
uint32_t rng_next(uint32_t *s)
{
	uint32_t x = *s;
	x ^= x << 13; x ^= x >> 17; x ^= x << 5;
	return *s = x;
}
static uint32_t rnd(uint32_t n) { return rng_next(&g_rng) % n; }

static int clampi(int v, int lo, int hi) { return v < lo ? lo : v > hi ? hi : v; }

/* integer sine: angle in 1/1024 turn, result * 32767 (quarter-wave table built once) */
static int16_t g_sin[1024];
static void sin_init(void)
{
	/* Bhaskara-free: a tiny integer CORDIC-less generator - recurrence for sin/cos by rotation */
	int32_t c = 1 << 30, s = 0;                 /* Q30 */
	const int32_t k_c = 1073721611, k_s = 6588356;   /* cos, sin of 2*pi/1024 in Q30 */
	for (int i = 0; i < 1024; i++) {
		g_sin[i] = (int16_t)(s >> 15);
		int64_t nc = ((int64_t)c * k_c - (int64_t)s * k_s) >> 30;
		int64_t ns = ((int64_t)s * k_c + (int64_t)c * k_s) >> 30;
		c = (int32_t)nc;
		s = (int32_t)ns;
	}
}
static int isin(uint32_t a) { return g_sin[a & 1023]; }
static int icos(uint32_t a) { return g_sin[(a + 256) & 1023]; }

/* ------------------------------------------------------------------ swizzle (GE fast mode) */
/* blocks of 16 bytes x 8 rows, blocks in row-major order; width_bytes multiple of 16, rows of 8 */
static void swizzle(const uint8_t *in, uint8_t *out, int width_bytes, int rows)
{
	uint8_t *o = out;
	for (int by = 0; by < rows; by += 8)
		for (int bx = 0; bx < width_bytes; bx += 16)
			for (int y = 0; y < 8; y++) {
				memcpy(o, in + (by + y) * width_bytes + bx, 16);
				o += 16;
			}
}

/* ------------------------------------------------------------------ palettized textures
 * kind 0: photo-like (fbm + fine noise, permuted palette: quantisers do not sort colours)
 * kind 1: cartoon (flat regions with edges, few colours)
 * kind 2: foliage cutout (index 0 = transparent where a mask is below a threshold)
 * kind 3: smooth (gradient-like, sorted palette: a small mip or a sky) */
static uint8_t g_tex_lin[256 * 256], g_tex_swz[256 * 256];

static void make_indices(int w, int h, int kind, int colours, uint32_t seed, uint8_t *idx)
{
	uint8_t perm[256];
	for (int i = 0; i < 256; i++) perm[i] = (uint8_t)i;
	uint32_t s = seed | 1;
	for (int i = 255; i > 0; i--) { int j = (int)(rng_next(&s) % (uint32_t)(i + 1)); uint8_t t = perm[i]; perm[i] = perm[j]; perm[j] = t; }
	for (int y = 0; y < h; y++)
		for (int x = 0; x < w; x++) {
			int v;
			if (kind == 0) {
				v = fbm(x, y, 5, 4, seed) + (int)(hash32((uint32_t)(x * 131 + y * 7919) ^ seed) & 15) - 8;
				v = clampi(v, 0, 255) * colours / 256;
				v = perm[v] % colours;
			} else if (kind == 1) {
				int r = fbm(x, y, 5, 2, seed);
				v = (r / 40) * 3 + ((x / 32 + y / 32) & 1);          /* posterised regions + a tile pattern */
				if (((x * 7 + y * 3) & 63) == 0) v = colours - 1;      /* thin outline dots */
				v = perm[clampi(v, 0, colours - 1)] % colours;
			} else if (kind == 2) {
				int m = fbm(x, y, 4, 3, seed ^ 0x55u);
				if (m < 120) v = 0;
				else {
					v = 1 + (fbm(x, y, 3, 3, seed) + (int)(hash32((uint32_t)(x * 31 + y * 1013) ^ seed) & 15)) * (colours - 1) / 272;
					v = 1 + perm[clampi(v, 1, colours - 1)] % (colours - 1);
				}
			} else {
				v = clampi((x + y) * colours / (w + h) + ((fbm(x, y, 6, 2, seed) - 128) >> 5), 0, colours - 1);
			}
			idx[y * w + x] = (uint8_t)v;
		}
}

static void emit_clut(int colours, uint32_t seed)
{
	uint32_t s = seed | 1, c[256];
	for (int i = 0; i < colours; i++) {
		uint32_t r = rng_next(&s);
		c[i] = 0xFF000000u | (r & 0x00F8FCF8u);    /* 8888 entries with the low bits a quantiser leaves */
	}
	c[0] &= 0x00FFFFFFu;                           /* entry 0: transparent */
	emit(c, (uint32_t)colours * 4u);
}

static void gen_t8(void)
{
	static const int kinds[8] = { 0, 1, 2, 3, 1, 2, 0, 3 };
	for (int t = 0; !full(); t++) {
		uint32_t seed = 0x7800u + (uint32_t)t * 101u;
		emit_clut(256, seed);
		int colours = kinds[t & 7] == 1 ? 24 : kinds[t & 7] == 3 ? 64 : 128;
		make_indices(128, 248, kinds[t & 7], colours, seed, g_tex_lin);
		swizzle(g_tex_lin, g_tex_swz, 128, 248);
		emit(g_tex_swz, 128 * 248);
	}
}

static void gen_t4(void)
{
	static const int kinds[8] = { 0, 1, 2, 3, 1, 2, 3, 0 };
	for (int t = 0; !full(); t++) {
		uint32_t seed = 0x4400u + (uint32_t)t * 37u;
		emit_clut(16, seed);
		make_indices(256, 248, kinds[t & 7], 16, seed, g_tex_lin);
		/* pack two texels per byte, low nibble first (GE T4 order) */
		for (int i = 0; i < 256 * 248 / 2; i++) g_tex_lin[i] = (uint8_t)((g_tex_lin[2 * i] & 15) | (g_tex_lin[2 * i + 1] << 4));
		swizzle(g_tex_lin, g_tex_swz, 128, 248);
		emit(g_tex_swz, 128 * 248);
	}
}

static void gen_c16(void)
{
	static uint16_t px[128 * 128];
	for (int t = 0; !full(); t++) {
		uint32_t seed = 0x1600u + (uint32_t)t * 53u;
		int smooth = (t & 3) == 3;
		for (int y = 0; y < 128; y++)
			for (int x = 0; x < 128; x++) {
				int n = (int)(hash32((uint32_t)(x * 2654435761u) ^ (uint32_t)(y * 40503) ^ seed) & 15) - 8;
				if (smooth) n >>= 2;
				int r = clampi(fbm(x, y, 5, 4, seed) + n, 0, 255);
				int g = clampi(fbm(x, y, 5, 4, seed + 1) * 3 / 4 + 40 + n, 0, 255);
				int b = clampi((r + g) / 3 + y / 2 + n, 0, 255);
				px[y * 128 + x] = (uint16_t)((r >> 3) | ((g >> 2) << 5) | ((b >> 3) << 11));
			}
		swizzle((const uint8_t *)px, g_tex_swz, 256, 128);
		emit(g_tex_swz, 128 * 128 * 2);
	}
}

/* ------------------------------------------------------------------ geometry */
typedef struct { uint16_t u, v, col; int16_t x, y, z; } V16;
typedef struct { float u, v; uint32_t col; float x, y, z; } VF;

static V16 g_v16[DATA_BYTES / sizeof(V16) + 1];
static int g_nv;

static void put_v(int u, int v, int col, int x, int y, int z)
{
	if (g_nv >= (int)(DATA_BYTES / sizeof(V16) + 1)) return;
	V16 *p = &g_v16[g_nv++];
	p->u = (uint16_t)u; p->v = (uint16_t)v; p->col = (uint16_t)col;
	p->x = (int16_t)clampi(x, -32768, 32767); p->y = (int16_t)clampi(y, -32768, 32767); p->z = (int16_t)clampi(z, -32768, 32767);
}

static int shade(int l) { l = clampi(l, 0, 255); return (l >> 3) | ((l >> 2) << 5) | ((l >> 3) << 11); }

/* terrain patches: strips of 2 x 33 vertices over a height field, uv in 1/2048 tile units (min-floor),
   then props: boxes and cylinders with random placement; geometry in s16 units of 1/64 m */
static void build_geometry(void)
{
	const int cap = (int)(DATA_BYTES / sizeof(V16)) + 1;
	g_nv = 0;
	uint32_t seed = 0x6E0u;
	for (int patch = 0; g_nv < cap * 7 / 10; patch++) {
		int ox = (patch % 8) * 2048, oz = (patch / 8) * 2048;
		for (int r = 0; r < 32 && g_nv < cap * 7 / 10; r++) {
			for (int c = 0; c <= 32; c++)
				for (int k = 0; k < 2; k++) {
					int gx = ox + c * 64, gz = oz + (r + k) * 64;
					int h = fbm(gx / 8, gz / 8, 6, 4, seed) * 24 - 3000;
					int hx = fbm(gx / 8 + 8, gz / 8, 6, 4, seed) * 24 - 3000;
					put_v(c * 512, (r + k) * 512, shade(128 + (h - hx) / 4), gx - 8192, h, gz - 8192);
				}
		}
	}
	while (g_nv < cap) {
		int px = (int)rnd(16000) - 8000, pz = (int)rnd(16000) - 8000, py = (int)rnd(2000) - 1000;
		int sx = 64 + (int)rnd(400), sy = 64 + (int)rnd(800), sz = 64 + (int)rnd(400);
		if (rnd(2)) {   /* box: 6 faces as strips of 4 */
			for (int f = 0; f < 6; f++)
				for (int i = 0; i < 4; i++) {
					int a = (i & 1) ? 1 : -1, b = (i & 2) ? 1 : -1;
					int x = f < 2 ? (f ? sx : -sx) : f < 4 ? a * sx : b * sx;
					int y = f < 2 ? a * sy : f < 4 ? (f == 2 ? sy : -sy) : a * sy;
					int z = f < 2 ? b * sz : f < 4 ? b * sz : (f == 4 ? sz : -sz);
					put_v((i & 1) * 2048, (i >> 1) * 2048, shade(90 + f * 25), px + x, py + y, pz + z);
				}
		} else {        /* cylinder: one strip around, 16 segments */
			for (int sgm = 0; sgm <= 16; sgm++)
				for (int k = 0; k < 2; k++) {
					uint32_t a = (uint32_t)sgm * 64u;
					put_v(sgm * 256, k * 4096, shade(100 + isin(a) / 300), px + icos(a) * sx / 32767, py + (k ? sy : -sy),
					      pz + isin(a) * sz / 32767);
				}
		}
	}
}

/* s16 models as a PSP-native format stores them: per submesh a small GE packet (texture scale/offset,
   vertex address, one PRIM per strip, RET), then the strip vertices */
static void gen_geo16(void)
{
	int i = 0, sub = 0;
	while (!full() && i < g_nv) {
		int nv = 66 + (sub % 5) * 34;
		if (nv > g_nv - i) nv = g_nv - i;
		uint32_t pk[16];
		pk[0] = (0x48u << 24) | 0x4000u;                     /* TEXSCALE U */
		pk[1] = (0x49u << 24) | 0x4000u;                     /* TEXSCALE V */
		pk[2] = (0x4Au << 24) | (uint32_t)((sub & 3) << 10); /* TEXOFFSET U */
		pk[3] = (0x4Bu << 24);                               /* TEXOFFSET V */
		pk[4] = (0x10u << 24) | 0x080000u;                   /* BASE */
		pk[5] = (0x01u << 24) | (uint32_t)(0x100000 + i * 12); /* VADDR */
		pk[6] = (0x12u << 24) | 0x00118Eu;                   /* VTYPE: u16 uv, 5650, s16 xyz */
		for (int k = 7; k < 14; k++) pk[k] = (0x04u << 24) | (4u << 16) | (uint32_t)(nv / 7);   /* PRIM strips */
		pk[14] = (0x0Bu << 24);                              /* RET */
		pk[15] = 0;
		emit(pk, sizeof pk);
		emit(&g_v16[i], (uint32_t)nv * sizeof(V16));
		i += nv;
		sub++;
	}
}

static void gen_geof(void)
{
	for (int i = 0; !full() && i < g_nv; i++) {
		VF v;
		const V16 *s = &g_v16[i];
		v.u = s->u / 2048.0f;
		v.v = s->v / 2048.0f;
		int r = (s->col & 31) << 3, g = ((s->col >> 5) & 63) << 2, b = (s->col >> 11) << 3;
		v.col = 0xFF000000u | ((uint32_t)b << 16) | ((uint32_t)g << 8) | (uint32_t)r;
		v.x = s->x / 64.0f + 0.013f * (float)(i & 7);   /* float sources are not on a 1/64 grid */
		v.y = s->y / 64.0f;
		v.z = s->z / 64.0f - 0.007f * (float)(i & 3);
		emit(&v, sizeof v);
	}
}

/* ------------------------------------------------------------------ animation keys
 * frame-major: frame f = 48 bones x {s16 qx qy qz qw, s16 px py pz, s16 pad}. Rotations are smooth
 * curves (a few sines per bone); 12 bones never move (fingers, props): their keys repeat exactly. */
static void gen_anim(void)
{
	int16_t key[8];
	for (int f = 0; !full(); f++)
		for (int b = 0; b < 48; b++) {
			int moving = (b % 4) != 3;
			uint32_t a1 = moving ? (uint32_t)(f * (3 + b % 5) + b * 97) : (uint32_t)(b * 97);
			uint32_t a2 = moving ? (uint32_t)(f * (2 + b % 3) + b * 41) : (uint32_t)(b * 41);
			int hx = isin(a1) / 6, hy = icos(a2) / 7, hz = isin(a1 + a2) / 9;
			/* normalise (x, y, z, w) roughly: w = sqrt(1 - x^2 - y^2 - z^2) by Newton steps on integers */
			int64_t rest = (int64_t)32767 * 32767 - (int64_t)hx * hx - (int64_t)hy * hy - (int64_t)hz * hz;
			int64_t w = 32767;
			for (int it = 0; it < 6; it++) w = (w + rest / (w ? w : 1)) / 2;
			key[0] = (int16_t)hx; key[1] = (int16_t)hy; key[2] = (int16_t)hz; key[3] = (int16_t)w;
			if (b == 0) { key[4] = (int16_t)(f * 37); key[5] = (int16_t)(isin((uint32_t)f * 9u) / 64); key[6] = (int16_t)(f * 5); }
			else { key[4] = (int16_t)(b * 300); key[5] = 0; key[6] = (int16_t)(b * 11); }
			key[7] = 0;
			emit(key, sizeof key);
		}
}

/* ------------------------------------------------------------------ audio */
/* one sample of a small synthetic song at sample index n (44.1 kHz): bass + 3-note chord with two
   harmonics, a hi-hat (noise burst) and a kick, chords change every half second */
static int song(uint32_t n, int ch)
{
	static const uint16_t chords[8][3] = { { 262, 330, 392 }, { 220, 262, 330 }, { 175, 220, 262 }, { 196, 247, 294 },
	                                       { 262, 330, 392 }, { 294, 349, 440 }, { 196, 247, 294 }, { 247, 294, 370 } };
	uint32_t beat = n / 11025u, pos = n % 11025u;
	const uint16_t *c = chords[(n / 22050u) & 7];
	int s = 0;
	for (int k = 0; k < 3; k++) {
		uint32_t ph = (uint32_t)(((uint64_t)n * c[k] * 1024u) / 44100u);
		s += isin(ph) / 6 + isin(ph * 2) / 18 + isin(ph * 3) / 40;
	}
	uint32_t bph = (uint32_t)(((uint64_t)n * c[0] * 1024u) / 88200u);
	s += isin(bph) / 4;
	int env = pos < 400 ? (int)pos * 64 / 400 : 64 - (int)(pos * 40 / 11025u);   /* attack/decay per beat */
	s = s * env / 64;
	if ((beat & 1) && pos < 2500) s += ((int)(hash32(n * 2654435761u) & 4095) - 2048) * (2500 - (int)pos) / 2500;   /* hat */
	if (!(beat & 1) && pos < 3000) s += isin((uint32_t)(pos * pos / 4000u)) * (3000 - (int)pos) / 6000;           /* kick */
	s += ((int)(hash32(n ^ 0xABCDu) & 255) - 128) / 2;   /* noise floor */
	if (ch) s = s * 7 / 8 + isin((uint32_t)(n / 7)) / 64;
	return clampi(s, -32768, 32767);
}

static void gen_pcm(void)
{
	int16_t fr[2];
	for (uint32_t n = 0; !full(); n++) {
		fr[0] = (int16_t)song(n, 0);
		fr[1] = (int16_t)song(n, 1);
		emit(fr, 4);
	}
}

/* PSP / PS-ADPCM (VAG body): 16-byte frames of 28 samples; byte 0 = filter << 4 | shift, byte 1 = flags,
   14 bytes of 4-bit residuals. The encoder tries the five filters and keeps the one with the smallest error,
   tracking the decoder's own history so the stream decodes exactly as written. */
static const int k_f[5][2] = { { 0, 0 }, { 60, 0 }, { 115, -52 }, { 98, -55 }, { 122, -60 } };

static int adpcm_frame(const int *in, int *h1, int *h2, uint8_t *out, int do_write)
{
	int best_err = 0x7FFFFFFF, best_f = 0, best_s = 0;
	for (int f = 0; f < 5; f++) {
		/* the shift from the largest residual under this filter (predicting from the true input) */
		int p1 = *h1, p2 = *h2, maxr = 0;
		for (int i = 0; i < 28; i++) {
			int r = in[i] - ((p1 * k_f[f][0] + p2 * k_f[f][1]) >> 6);
			if (r < 0) r = -r;
			if (r > maxr) maxr = r;
			p2 = p1; p1 = in[i];
		}
		int sh = 12;
		while (sh > 0 && (maxr >> (12 - sh)) > 7) sh--;
		/* encode for real and measure the error */
		int d1 = *h1, d2 = *h2, err = 0;
		for (int i = 0; i < 28; i++) {
			int pred = (d1 * k_f[f][0] + d2 * k_f[f][1]) >> 6;
			int r = in[i] - pred;
			int q = sh >= 0 ? ((r << sh) + (r < 0 ? -2048 : 2048)) >> 12 : 0;
			q = clampi(q, -8, 7);
			int dec = clampi(((q << 12) >> sh) + pred, -32768, 32767);
			err += (dec - in[i]) < 0 ? in[i] - dec : dec - in[i];
			d2 = d1; d1 = dec;
		}
		if (err < best_err) { best_err = err; best_f = f; best_s = sh; }
	}
	if (do_write) {
		int d1 = *h1, d2 = *h2;
		memset(out, 0, 16);
		out[0] = (uint8_t)((best_f << 4) | best_s);
		for (int i = 0; i < 28; i++) {
			int pred = (d1 * k_f[best_f][0] + d2 * k_f[best_f][1]) >> 6;
			int r = in[i] - pred;
			int q = clampi(((r << best_s) + (r < 0 ? -2048 : 2048)) >> 12, -8, 7);
			int dec = clampi(((q << 12) >> best_s) + pred, -32768, 32767);
			out[2 + i / 2] |= (uint8_t)((q & 15) << ((i & 1) * 4));
			d2 = d1; d1 = dec;
		}
		*h1 = d1; *h2 = d2;
	}
	return best_err;
}

static void gen_adpcm(void)
{
	int in[28], h1 = 0, h2 = 0;
	uint8_t fr[16];
	for (uint32_t n = 0; !full(); n += 28) {
		for (int i = 0; i < 28; i++) in[i] = song(n + (uint32_t)i, 0);
		adpcm_frame(in, &h1, &h2, fr, 1);
		emit(fr, 16);
	}
}

/* ------------------------------------------------------------------ text and scripts */
static const char *const k_words[] = {
	"the", "you", "and", "to", "of", "a", "is", "in", "it", "that", "we", "this", "for", "not", "on", "with", "be",
	"have", "are", "they", "what", "all", "can", "there", "out", "up", "if", "about", "go", "get", "know", "time",
	"city", "car", "police", "money", "boss", "deal", "street", "night", "house", "gun", "phone", "friend", "job",
	"back", "now", "here", "fast", "right", "left", "follow", "him", "her", "me", "my", "your", "down", "town",
	"bridge", "harbor", "airport", "mission", "failed", "passed", "reward", "respect", "wanted", "level", "stars",
	"press", "button", "to", "enter", "vehicle", "lost", "found", "garage", "save", "game", "loading", "please",
	"wait", "never", "again", "listen", "man", "look", "where", "when", "why", "how", "come", "on", "hurry",
	"trust", "family", "brother", "sister", "old", "new", "big", "small", "red", "blue", "black", "white", "east",
	"west", "north", "south", "side", "beach", "hills", "desert", "river", "train", "plane", "boat", "bike", "drive" };
#define NWORDS ((int)(sizeof k_words / sizeof k_words[0]))

static void emit_str(const char *s) { emit(s, (uint32_t)strlen(s)); }
static void emit_num(int v)
{
	char b[12];
	int n = 0;
	if (v == 0) b[n++] = '0';
	while (v > 0 && n < 11) { b[n++] = (char)('0' + v % 10); v /= 10; }
	while (n > 0) emit(&b[--n], 1);
}
static void emit_sentence(void)
{
	int n = 3 + (int)rnd(10);
	for (int i = 0; i < n; i++) {
		const char *w = k_words[(rnd(NWORDS) * rnd(NWORDS)) / NWORDS];   /* skewed: common words more often */
		if (i == 0) { char c = (char)(w[0] - 32); emit(&c, 1); emit_str(w + 1); }
		else emit_str(w);
		emit_str(i + 1 < n ? " " : (rnd(3) ? "." : "!"));
	}
}

static void gen_text(void)
{
	for (int line = 0; !full(); line++) {
		uint32_t k = rnd(10);
		if (k < 4) {            /* dialogue: say(actor, "text") */
			emit_str("say(npc_"); emit_num((int)rnd(80)); emit_str(", \""); emit_sentence(); emit_str("\");\n");
		} else if (k < 6) {     /* subtitle id = text */
			emit_str("SUB_"); emit_num(line); emit_str(" = \""); emit_sentence(); emit_str(" "); emit_sentence(); emit_str("\"\n");
		} else if (k < 8) {     /* script logic */
			emit_str("if (flag["); emit_num((int)rnd(64)); emit_str("] == "); emit_num((int)rnd(2));
			emit_str(") goto label_"); emit_num((int)rnd(200)); emit_str(";\n");
		} else if (k < 9) {
			emit_str("spawn(\"veh_"); emit_str(k_words[rnd(NWORDS)]); emit_str("\", "); emit_num((int)rnd(4000));
			emit_str(".0, "); emit_num((int)rnd(400)); emit_str(".5, "); emit_num((int)rnd(4000)); emit_str(".0);\n");
		} else {
			emit_str("label_"); emit_num(line % 200); emit_str(":\n");
		}
	}
}

/* ------------------------------------------------------------------ level data */
typedef struct { uint32_t id; uint16_t type, flags; float x, y, z, yaw; uint32_t model; uint16_t zone, pad; } Ent;

static void gen_level(void)
{
	/* 128 KB of entity records (4096), sorted by zone as a level packer would, then a collision grid */
	for (int i = 0; i < 4096 && !full(); i++) {
		Ent e;
		int zone = i / 64;
		e.id = 1000u + (uint32_t)i;
		e.type = (uint16_t)((rnd(40) * rnd(40)) / 40);
		e.flags = (uint16_t)(rnd(8) == 0 ? 0x11 : 0x01);
		e.x = (float)((zone % 8) * 256 + (int)rnd(64) * 4) + (rnd(4) ? 0.0f : 0.5f);
		e.y = (float)(rnd(3) ? 0 : (int)rnd(40));
		e.z = (float)((zone / 8) * 256 + (int)rnd(64) * 4);
		e.yaw = (float)(rnd(4) * 90);
		e.model = hash32(e.type) & 0xFFFFFF00u;
		e.zone = (uint16_t)zone;
		e.pad = 0;
		emit(&e, sizeof e);
	}
	/* grid of u16 triangle-list indices: runs of the same index, many empty cells */
	uint16_t run = 0;
	while (!full()) {
		uint16_t len = (uint16_t)(1 + rnd(12));
		run = rnd(3) ? (uint16_t)0 : (uint16_t)(run + 1 + rnd(5));
		for (int i = 0; i < len; i++) emit(&run, 2);
	}
}

/* ------------------------------------------------------------------ all */
int data_generate(void)
{
	sin_init();
	build_geometry();
	for (int d = 0; d < D_COUNT; d++) {
		g_data[d].buf = (uint8_t *)xalloc(DATA_BYTES);
		if (!g_data[d].buf) return -1;
		g_out = g_data[d].buf;
		g_pos = 0;
		g_rng = 0x1234567u + (uint32_t)d * 7777u;
		memset(g_out, 0, DATA_BYTES);
		switch (d) {
		case D_T8: gen_t8(); break;
		case D_T4: gen_t4(); break;
		case D_C16: gen_c16(); break;
		case D_GEO16: gen_geo16(); break;
		case D_GEOF: gen_geof(); break;
		case D_ANIM: gen_anim(); break;
		case D_PCM: gen_pcm(); break;
		case D_ADPCM: gen_adpcm(); break;
		case D_TEXT: gen_text(); break;
		case D_LEVEL: gen_level(); break;
		}
		g_data[d].crc = crc32_buf(g_data[d].buf, DATA_BYTES);
	}
	return 0;
}
