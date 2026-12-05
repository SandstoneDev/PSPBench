/*
 * Showing frame buffers, the SQUARE view of test B, and screenshots.
 *
 * Two frame buffers in VRAM: the tests render into RENDER_FB_OFS (5650, or 8888 for
 * D8), and the text tables live in TEXT_FB_OFS (8888, drawn by the CPU). The display
 * normally shows the text screen; after each test it shows the render target briefly.
 *
 * Screenshots: SELECT writes shotNNN.bmp (480x272, 24-bit) next to the EBOOT.
 *  - The number comes from ONE directory listing (max + 1). Probing shot000, shot001, ...
 *    with an open each would cost 15-18 ms per existing file on a real Memory Stick.
 *  - The file is opened with PSP_O_EXCL, so an existing file is never overwritten.
 *  - The folder is the C library's working directory (the EBOOT's folder, from argv[0]),
 *    given to the kernel as an absolute path: under ARK, an EBOOT launched from the XMB
 *    has no kernel working directory, and relative sceIo paths fail.
 *  - The whole image is built in memory and written with one sceIoWrite.
 */
#include <pspkernel.h>
#include <pspdisplay.h>
#include <pspdebug.h>
#include <pspctrl.h>
#include <malloc.h>
#include <stdio.h>
#include <string.h>
#include <strings.h>
#include <unistd.h>
#include "gebench.h"

#define MAX_SHOTS    1000           /* shot000 .. shot999 */
#define BMP_HEADER   54
#define BMP_ROW      (SCR_W * 3)    /* 1440 bytes: a multiple of 4, so no row padding */
#define BMP_PIXELS   (BMP_ROW * SCR_H)

/* ------------------------------------------------------------------ frame buffers */

void show_text_screen(void)
{
	sceDisplaySetFrameBuf((void *)(VRAM_UNCACHED + TEXT_FB_OFS), BUF_W, PSP_DISPLAY_PIXEL_FORMAT_8888,
		PSP_DISPLAY_SETBUF_NEXTFRAME);
}

/* Shows the render target for `frames` vblanks, then the text screen again. */
void show_render_target(int fb_8888, int frames)
{
	int i;
	sceDisplaySetFrameBuf((void *)(VRAM_UNCACHED + RENDER_FB_OFS), BUF_W,
		fb_8888 ? PSP_DISPLAY_PIXEL_FORMAT_8888 : PSP_DISPLAY_PIXEL_FORMAT_565, PSP_DISPLAY_SETBUF_NEXTFRAME);
	for (i = 0; i < frames && !g_exit; ++i) sceDisplayWaitVblankStart();
	show_text_screen();
}

/* ------------------------------------------------------------------ screenshots */

/* "shotNNN.bmp" in any letter case (FAT may report "SHOT001.BMP") -> NNN, otherwise -1. */
static int shot_number(const char *name)
{
	if (strlen(name) != 11 || strncasecmp(name, "shot", 4) != 0 || strcasecmp(name + 7, ".bmp") != 0)
		return -1;
	if (name[4] < '0' || name[4] > '9' || name[5] < '0' || name[5] > '9' || name[6] < '0' || name[6] > '9')
		return -1;
	return (name[4] - '0') * 100 + (name[5] - '0') * 10 + (name[6] - '0');
}

/* One listing of `dir`: the highest shot number + 1, 0 if there is none, < 0 on error. */
static int next_shot_index(const char *dir)
{
	static SceIoDirent entry;
	int next = 0;
	SceUID d = sceIoDopen(dir);
	if (d < 0) return -1;
	for (;;) {
		int n;
		memset(&entry, 0, sizeof(entry));   /* d_private must be NULL, or the driver writes through it */
		if (sceIoDread(d, &entry) <= 0) break;
		n = shot_number(entry.d_name);
		if (n >= next) next = n + 1;
	}
	sceIoDclose(d);
	return next;
}

static void put_u32(unsigned char *p, unsigned int v)
{
	p[0] = (unsigned char)v;
	p[1] = (unsigned char)(v >> 8);
	p[2] = (unsigned char)(v >> 16);
	p[3] = (unsigned char)(v >> 24);
}

/* A 24-bit BMP of a 480x272 frame buffer. is_5650: 5650 render target, else 8888. */
static void build_bmp(unsigned char *out, const void *fb_uncached, int is_5650)
{
	unsigned char *p = out + BMP_HEADER;
	int x, y;

	memset(out, 0, BMP_HEADER);
	out[0] = 'B';
	out[1] = 'M';
	put_u32(out + 2, BMP_HEADER + BMP_PIXELS);   /* file size */
	put_u32(out + 10, BMP_HEADER);               /* pixel data offset */
	put_u32(out + 14, 40);                       /* BITMAPINFOHEADER size */
	put_u32(out + 18, SCR_W);
	put_u32(out + 22, SCR_H);                    /* positive height: rows are stored bottom-up */
	out[26] = 1;                                 /* planes */
	out[28] = 24;                                /* bits per pixel */
	put_u32(out + 34, BMP_PIXELS);

	for (y = SCR_H - 1; y >= 0; --y) {
		for (x = 0; x < SCR_W; ++x) {
			unsigned r, g, b;
			if (is_5650) {
				unsigned c = ((const unsigned short *)fb_uncached)[y * BUF_W + x];   /* red in the low bits */
				r = (c & 31) << 3; g = ((c >> 5) & 63) << 2; b = ((c >> 11) & 31) << 3;
			} else {
				unsigned c = ((const unsigned *)fb_uncached)[y * BUF_W + x];         /* 0xAABBGGRR */
				r = c & 0xFF; g = (c >> 8) & 0xFF; b = (c >> 16) & 0xFF;
			}
			*p++ = (unsigned char)b;   /* BMP stores blue, green, red */
			*p++ = (unsigned char)g;
			*p++ = (unsigned char)r;
		}
	}
}

/* Saves a frame buffer as the next shotNNN.bmp. Returns NNN, or -1 on failure. */
static int save_screenshot(const void *fb_uncached, int is_5650)
{
	char dir[192], path[256];
	unsigned char *bmp;
	int index, written;
	size_t len;
	SceUID fd;

	if (!getcwd(dir, sizeof(dir))) return -1;
	index = next_shot_index(dir);
	if (index < 0 || index >= MAX_SHOTS) return -1;
	len = strlen(dir);
	snprintf(path, sizeof(path), "%s%sshot%03d.bmp", dir, (len && dir[len - 1] == '/') ? "" : "/", index);

	bmp = (unsigned char *)malloc(BMP_HEADER + BMP_PIXELS);
	if (!bmp) return -1;
	build_bmp(bmp, fb_uncached, is_5650);
	fd = sceIoOpen(path, PSP_O_WRONLY | PSP_O_CREAT | PSP_O_EXCL, 0777);   /* EXCL: never overwrite */
	written = fd < 0 ? -1 : sceIoWrite(fd, bmp, BMP_HEADER + BMP_PIXELS);
	if (fd >= 0) sceIoClose(fd);
	free(bmp);
	return written == BMP_HEADER + BMP_PIXELS ? index : -1;
}

/* Saves the text screen and prints the result on its last line. */
void screenshot_text_screen(void)
{
	int index = save_screenshot((const void *)(VRAM_UNCACHED + TEXT_FB_OFS), 0);
	pspDebugScreenSetXY(0, 33);
	if (index >= 0) pspDebugScreenPrintf("saved shot%03d.bmp                     ", index);
	else pspDebugScreenPrintf("screenshot FAILED                      ");
}

/* ------------------------------------------------------------------ SQUARE view */

/* Shows test B's picture until SQUARE is pressed again. SELECT saves it as a screenshot. */
void view_test_b(void)
{
	const Test *t = &g_tests[TEST_B];
	Result r;
	SceCtrlData pad;
	unsigned int old = PSP_CTRL_SQUARE;
	memset(&r, 0, sizeof(r));
	prepare_test(t, &r);
	apply_state(t, face_for(t));
	timed_run(1);
	sceDisplaySetFrameBuf((void *)(VRAM_UNCACHED + RENDER_FB_OFS), BUF_W, PSP_DISPLAY_PIXEL_FORMAT_565,
		PSP_DISPLAY_SETBUF_NEXTFRAME);
	while (!g_exit) {
		unsigned int pressed;
		sceCtrlReadBufferPositive(&pad, 1);
		pressed = pad.Buttons & ~old;
		if (pressed & PSP_CTRL_SQUARE) break;
		if (pressed & PSP_CTRL_SELECT)
			save_screenshot((const void *)(VRAM_UNCACHED + RENDER_FB_OFS), 1);
		old = pad.Buttons;
		sceDisplayWaitVblankStart();
	}
	show_text_screen();
}
