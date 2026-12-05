/*
 * Vertex formats and the triangle-strip "carpet" generators.
 *
 * A carpet is a grid of square cells. Each strip is one row of cells, and each cell
 * is two triangles, so a strip of N cells has 2(N+1) vertices and 2N triangles. There
 * are no degenerate triangles and no indices, so "triangles drawn" is simply
 * sum over strips of (vertices - 2). Rows wrap vertically inside the screen; the
 * overdraw this causes for big cells is fine, because depth test is off (except in D8,
 * where every z is equal and LEQUAL passes).
 *
 * Positions are written in normalized device coordinates. With identity matrices and an
 * ortho projection of [-1,1] (see gestate.c), screen pixel (px,py) maps to
 * x = px/240 - 1, y = 1 - py/136. s16 formats store that value times 32768.
 */
#include <pspgu.h>
#include "gebench.h"

const VertexFormat g_formats[] = {
	[FMT_S16]     = { 6,  GU_VERTEX_16BIT | GU_TRANSFORM_3D, "s16 pos (6B)" },
	[FMT_UV8_S16] = { 8,  GU_TEXTURE_8BIT | GU_VERTEX_16BIT | GU_TRANSFORM_3D, "u8 uv+s16 pos (8B)" },
	[FMT_SPP10]   = { 10, GU_TEXTURE_8BIT | GU_COLOR_5551 | GU_VERTEX_16BIT | GU_TRANSFORM_3D, "SPP 10B" },
	[FMT_FLOAT36] = { 36, GU_TEXTURE_32BITF | GU_COLOR_8888 | GU_NORMAL_32BITF | GU_VERTEX_32BITF | GU_TRANSFORM_3D,
	                  "float 36B" },
};

unsigned char *g_ram_mesh = NULL;

static short clamp_s16(int v)
{
	if (v > 32767) v = 32767;
	if (v < -32768) v = -32768;
	return (short)v;
}

float screen_x_to_float(float px) { return px / (SCR_W * 0.5f) - 1.0f; }
float screen_y_to_float(float py) { return 1.0f - py / (SCR_H * 0.5f); }
short screen_x_to_s16(float px) { return clamp_s16((int)(screen_x_to_float(px) * 32768.0f)); }
short screen_y_to_s16(float py) { return clamp_s16((int)(screen_y_to_float(py) * 32768.0f)); }

static void write_s16_pos(unsigned char *p, float px, float py)
{
	short *s = (short *)p;
	s[0] = screen_x_to_s16(px);
	s[1] = screen_y_to_s16(py);
	s[2] = 0;
}

/*
 * One vertex of a main-table carpet (also used by portgeom.c). col = vertex column in the strip, strip = strip
 * number, bottom = 1 for the lower edge of the strip. Texture coordinates and colours
 * vary over the carpet so the texture and colour units have real work to do.
 */
void write_format_vertex(unsigned char *p, int format, float px, float py, int col, int strip, int bottom)
{
	unsigned char u = (unsigned char)(col * 8);
	unsigned char v = (unsigned char)(strip * 8 + (bottom ? 8 : 0));
	switch (format) {
	case FMT_S16:
		write_s16_pos(p, px, py);
		break;
	case FMT_UV8_S16:
		p[0] = u;
		p[1] = v;
		write_s16_pos(p + 2, px, py);
		break;
	case FMT_SPP10: {
		unsigned short colour_5551 = 0x8000 | (((col * 3) & 31) << 0) | (((strip * 5) & 31) << 5) | (31 << 10);
		p[0] = u;
		p[1] = v;
		*(unsigned short *)(p + 2) = colour_5551;
		write_s16_pos(p + 4, px, py);
		break; }
	case FMT_FLOAT36: {
		float *f = (float *)p;
		f[0] = col * 0.0625f;                                    /* u, v */
		f[1] = strip * 0.0625f + (bottom ? 0.0625f : 0.0f);
		*(unsigned int *)(p + 8) = 0xFF000000u | ((unsigned)((col * 7) & 255) << 8) | 0xFFu;   /* colour */
		f[3] = 0.0f; f[4] = 0.0f; f[5] = 1.0f;                   /* normal */
		f[6] = screen_x_to_float(px); f[7] = screen_y_to_float(py); f[8] = 0.0f;
		break; }
	}
}

/*
 * The carpet of the main table: strips of up to 120 cells, starting at (8,8), enough
 * strips for TRI_TARGET_PASS triangles. dst must be 16-byte aligned.
 * Returns the bytes written.
 */
unsigned int build_carpet(unsigned char *dst, int format, int cell, int *out_strips, int *out_verts_per_strip)
{
	const int x0 = 8, y0 = 8;
	int cols = (SCR_W - 2 * x0) / cell;
	if (cols > 120) cols = 120;
	int strips = (TRI_TARGET_PASS + 2 * cols - 1) / (2 * cols);
	int verts_per_strip = 2 * (cols + 1);
	int rows_fit = (SCR_H - 2 * y0) / cell;
	int stride = g_formats[format].stride;
	unsigned char *p = dst;
	int strip, col;
	for (strip = 0; strip < strips; ++strip) {
		float y_top = (float)(y0 + (strip % rows_fit) * cell);
		float y_bottom = y_top + (float)cell;
		for (col = 0; col <= cols; ++col) {
			float x = (float)(x0 + col * cell);
			write_format_vertex(p, format, x, y_top, col, strip, 0); p += stride;
			write_format_vertex(p, format, x, y_bottom, col, strip, 1); p += stride;
		}
	}
	*out_strips = strips;
	*out_verts_per_strip = verts_per_strip;
	return (unsigned int)(p - dst);
}

/*
 * The carpet of the cost model: any vertex layout (write_vertex callback), and at most
 * max_cols cells per strip. Short strips are laid side by side across the screen
 * ("sets") instead of all starting at the left edge, so short draws still cover the
 * screen like long ones. Returns the bytes written.
 */
unsigned int build_custom_carpet(unsigned char *dst, int stride, VertexWriter write_vertex, int cell,
	int max_cols, int *out_strips, int *out_verts_per_strip)
{
	const int x0 = 8, y0 = 8;
	int cols = (SCR_W - 2 * x0) / cell;
	if (cols > max_cols) cols = max_cols;
	int strips = (TRI_TARGET_PASS + 2 * cols - 1) / (2 * cols);
	int verts_per_strip = 2 * (cols + 1);
	int rows_fit = (SCR_H - 2 * y0) / cell;
	int sets = (SCR_W - 2 * x0) / (cols * cell);
	unsigned char *p = dst;
	int strip, col;
	if (sets < 1) sets = 1;
	for (strip = 0; strip < strips; ++strip) {
		int row = strip % rows_fit, set = (strip / rows_fit) % sets;
		float y_top = (float)(y0 + row * cell), y_bottom = y_top + (float)cell;
		float x_start = (float)(x0 + set * cols * cell);
		for (col = 0; col <= cols; ++col) {
			float x = x_start + (float)(col * cell);
			write_vertex(p, x, y_top, col, strip, 0); p += stride;
			write_vertex(p, x, y_bottom, col, strip, 1); p += stride;
		}
	}
	*out_strips = strips;
	*out_verts_per_strip = verts_per_strip;
	return (unsigned int)(p - dst);
}

/*
 * The big-scene grid: a width x height px rectangle at (x0,y0) of `cell` px cells, with
 * float texture coordinates and s16 positions (UV_VERTEX_BYTES = 16 per vertex).
 * Float UVs because minified tests need up to 14 texture repeats across the screen,
 * more than u8 or u16 UVs can hold. texels_per_px sets the texel:pixel ratio for a
 * texture tex_size texels wide. vertical = 0: one strip per row of cells; vertical = 1:
 * one strip per column (the texture-switching tests need strips of exactly 16 cells).
 * Both orders give the triangles the same winding as build_carpet, so they are visible
 * with the calibrated front face. Returns the bytes written.
 */
static unsigned char *write_uv_vertex(unsigned char *p, float x, float y, float u, float v)
{
	float *f = (float *)p;
	f[0] = u;
	f[1] = v;
	write_s16_pos(p + 8, x, y);
	p[14] = 0;
	p[15] = 0;
	return p + UV_VERTEX_BYTES;
}

unsigned int build_uv_grid(unsigned char *dst, int x0, int y0, int width, int height, int cell,
	float texels_per_px, int tex_size, int vertical, int *out_strips, int *out_verts_per_strip)
{
	const float uv_per_px = texels_per_px / (float)tex_size;
	int cols = width / cell, rows = height / cell;
	unsigned char *p = dst;
	int strip, i;
	if (!vertical) {
		for (strip = 0; strip < rows; ++strip) {
			float y_top = (float)(y0 + strip * cell), y_bottom = y_top + (float)cell;
			for (i = 0; i <= cols; ++i) {
				float x = (float)(x0 + i * cell);
				p = write_uv_vertex(p, x, y_top, (x - x0) * uv_per_px, (y_top - y0) * uv_per_px);
				p = write_uv_vertex(p, x, y_bottom, (x - x0) * uv_per_px, (y_bottom - y0) * uv_per_px);
			}
		}
		*out_strips = rows;
		*out_verts_per_strip = 2 * (cols + 1);
	} else {
		for (strip = 0; strip < cols; ++strip) {
			float x_left = (float)(x0 + strip * cell), x_right = x_left + (float)cell;
			for (i = 0; i <= rows; ++i) {
				float y = (float)(y0 + i * cell);
				p = write_uv_vertex(p, x_right, y, (x_right - x0) * uv_per_px, (y - y0) * uv_per_px);
				p = write_uv_vertex(p, x_left, y, (x_left - x0) * uv_per_px, (y - y0) * uv_per_px);
			}
		}
		*out_strips = cols;
		*out_verts_per_strip = 2 * (rows + 1);
	}
	return (unsigned int)(p - dst);
}
