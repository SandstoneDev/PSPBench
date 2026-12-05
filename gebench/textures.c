/*
 * The test textures and their palette, and the texture helpers of the big-scene suite.
 *
 * All textures are T8 (8-bit indices into a 256-entry 8888 CLUT) and swizzled:
 * stored in blocks of 16 bytes x 8 lines, the layout the GE texture cache reads
 * fastest (GE Users Manual, texture cache). Two sizes, to separate the texture
 * cache from memory bandwidth:
 *  - 32x32 (1 KB) fits the GE's 8 KB texture cache: tests C, D, D8, E, F, G, H;
 *  - 256x256 (64 KB) does not fit: tests T1-T4, with one copy in VRAM and one in
 *    main RAM so the texture's location can be chosen per test.
 */
#include <pspkernel.h>
#include <pspgu.h>
#include <string.h>
#include "gebench.h"

unsigned char *g_ram_big_texture = NULL;

/* Byte offset of texel (x,y) in a swizzled T8 texture `width` texels wide. */
static unsigned swizzled_offset(int x, int y, int width)
{
	int block = (x / 16) + (y / 8) * (width / 16);
	return (unsigned)block * 128 + (x % 16) + (y % 8) * 16;
}

/* 32x32 checker-and-gradient texture + the palette, both in VRAM. */
void make_small_texture(void)
{
	unsigned char linear[32 * 32];
	unsigned char *tex = (unsigned char *)(VRAM_UNCACHED + SMALL_TEX_OFS);
	unsigned int *clut = (unsigned int *)(VRAM_UNCACHED + CLUT_OFS);
	int x, y;
	for (y = 0; y < 32; ++y)
		for (x = 0; x < 32; ++x)
			linear[y * 32 + x] = (unsigned char)(((x >> 2) ^ (y >> 2)) & 1 ? (x * 8) : (255 - y * 8));
	for (y = 0; y < 32; ++y)
		for (x = 0; x < 32; ++x)
			tex[swizzled_offset(x, y, 32)] = linear[y * 32 + x];
	for (x = 0; x < 256; ++x)
		clut[x] = 0xFF000000u | ((unsigned)x << 16) | ((unsigned)(255 - x) << 8) | 0x80u;
}

/* 256x256 texture, written to VRAM (BIG_TEX_OFS) and to its main-RAM copy. */
void make_big_texture(void)
{
	unsigned char *vram_tex = (unsigned char *)(VRAM_UNCACHED + BIG_TEX_OFS);
	int x, y;
	for (y = 0; y < 256; ++y)
		for (x = 0; x < 256; ++x) {
			unsigned char c = (unsigned char)((x ^ y) * 3 + (x >> 3) + (y << 1));
			unsigned o = swizzled_offset(x, y, 256);
			vram_tex[o] = c;
			if (g_ram_big_texture) g_ram_big_texture[o] = c;
		}
	/* The GE reads main RAM directly, not through the CPU cache. */
	if (g_ram_big_texture) sceKernelDcacheWritebackInvalidateRange(g_ram_big_texture, 65536);
}

/* ------------------------------------------------------------------ big-scene textures */

/* Bytes of one width x height texture level. */
unsigned int texture_bytes(int psm, int width, int height)
{
	unsigned int texels = (unsigned int)width * (unsigned int)height;
	switch (psm) {
	case GU_PSM_T4:
	case GU_PSM_DXT1: return texels / 2;
	case GU_PSM_T8:
	case GU_PSM_DXT3:
	case GU_PSM_DXT5: return texels;
	case GU_PSM_8888:
	case GU_PSM_T32:  return texels * 4;
	default:          return texels * 2;     /* 5650, 5551, 4444, T16 */
	}
}

/*
 * Fills one texture level with a busy pattern (so neighbouring texels differ), linear or
 * swizzled. Every format is made so that no texel can come out black: the coverage probe
 * counts black pixels as "not drawn". T4/T8/T16/T32 index the CLUT (only the low 8 bits
 * are used), whose colours are never black; the colour formats always have some blue.
 * DXT is never swizzled. A DXT1 block is 8 bytes: two colours and 2-bit indices; the PSP
 * stores the indices before the colours, the PC format after. The block below reads the
 * same either way, and its first colour is the larger one, so it is opaque 4-colour DXT1.
 * DXT3 and DXT5 blocks are 16 bytes: 8 bytes of alpha and an 8-byte colour block, in either
 * order; two copies of the same block give non-black colours whichever half is which.
 */
void fill_texture(unsigned char *dst, int psm, int width, int height, int swizzled, int seed)
{
	static const unsigned char dxt1_block[8] = { 0xEF, 0x7B, 0xE7, 0x39, 0xEF, 0x7B, 0xE7, 0x39 };
	unsigned int bytes = texture_bytes(psm, width, height);
	unsigned int row_bytes = bytes / (unsigned int)height;
	unsigned int texel_bytes = psm == GU_PSM_T4 ? 0 : texture_bytes(psm, 1, 1);   /* T4: 2 texels per byte */
	int x, y;

	memset(dst, 0, bytes);
	if (psm == GU_PSM_DXT1 || psm == GU_PSM_DXT3 || psm == GU_PSM_DXT5) {
		unsigned int o;
		for (o = 0; o < bytes; o += 8) memcpy(dst + o, dxt1_block, 8);
		return;
	}
	for (y = 0; y < height; ++y)
		for (x = 0; x < width; ++x) {
			unsigned int pattern = (unsigned)((x ^ y) * 3 + (x >> 3) + (y << 1) + seed * 29);
			unsigned int byte_x = psm == GU_PSM_T4 ? (unsigned)x / 2 : (unsigned)x * texel_bytes;
			unsigned int o = swizzled ? swizzled_offset((int)byte_x, y, (int)row_bytes) : y * row_bytes + byte_x;
			switch (psm) {
			case GU_PSM_T4:
				dst[o] |= (unsigned char)((pattern & 15) << ((x & 1) * 4));   /* low nibble = even texel */
				break;
			case GU_PSM_T8:
				dst[o] = (unsigned char)pattern;
				break;
			case GU_PSM_8888:
				*(unsigned int *)(dst + o) = 0xFF000000u | ((0x40u + (pattern & 0x3F)) << 16) |
					(((pattern * 5) & 0xFF) << 8) | (pattern & 0xFF);
				break;
			case GU_PSM_T16:
				*(unsigned short *)(dst + o) = (unsigned short)(pattern * 257);
				break;
			case GU_PSM_T32:
				*(unsigned int *)(dst + o) = pattern * 0x01010101u;
				break;
			case GU_PSM_4444:   /* red in the low 4 bits, then green, blue, alpha */
				*(unsigned short *)(dst + o) = (unsigned short)(0xF000u | ((8u | (pattern & 7)) << 8) |
					(((pattern >> 3) & 15) << 4) | (pattern & 15));
				break;
			case GU_PSM_5551:   /* red in the low 5 bits, then green, blue, alpha */
				*(unsigned short *)(dst + o) = (unsigned short)(0x8000u | ((16u | (pattern & 15)) << 10) |
					(((pattern >> 2) & 31) << 5) | (pattern & 31));
				break;
			default:   /* 5650: red in the low 5 bits, blue in the top 5 */
				*(unsigned short *)(dst + o) = (unsigned short)((pattern & 31) | (((pattern >> 2) & 63) << 5) |
					((16u | (pattern & 15)) << 11));
				break;
			}
		}
}
