/*
 * ui.c - the text screen (pspDebugScreen in an 8888 framebuffer in VRAM) and BMP screenshots.
 * The GE is set up only to show the framebuffer; nothing is drawn by the GE in CMPBENCH.
 */
#include <pspkernel.h>
#include <pspdisplay.h>
#include <pspdebug.h>
#include <pspgu.h>
#include <pspiofilemgr.h>
#include <psppower.h>
#include <stdio.h>
#include <string.h>
#include <strings.h>
#include "cmpbench.h"

#define SCREEN_W 480
#define SCREEN_H 272
#define STRIDE 512
#define TEXT_OFS 0x088000u
#define VRAM_UNCACHED 0x44000000u
#define LINE_CHARS 60

static unsigned int __attribute__((aligned(16))) g_gu_list[256];
static int g_page_shown = -2;

void ui_init(void)
{
	sceGuInit();
	sceGuStart(GU_DIRECT, g_gu_list);
	sceGuDrawBuffer(GU_PSM_5650, (void *)0, STRIDE);
	sceGuDispBuffer(SCREEN_W, SCREEN_H, (void *)TEXT_OFS, STRIDE);
	sceGuFinish();
	sceGuSync(0, 0);
	sceDisplayWaitVblankStart();
	sceGuDisplay(GU_TRUE);
	pspDebugScreenInitEx((void *)(VRAM_UNCACHED + TEXT_OFS), PSP_DISPLAY_PIXEL_FORMAT_8888, 0);   /* once: it clears */
	sceDisplaySetFrameBuf((void *)(VRAM_UNCACHED + TEXT_OFS), STRIDE, PSP_DISPLAY_PIXEL_FORMAT_8888,
	                      PSP_DISPLAY_SETBUF_NEXTFRAME);
}

/* one screen row, padded to the full width; positioned with SetXY and printed WITHOUT a newline, so the
   last row (33) never scrolls the screen */
static int g_row;
static void line(unsigned color, const char *text)
{
	char buf[LINE_CHARS + 2];
	int n = snprintf(buf, sizeof buf, "%s", text);
	if (n < 0) n = 0;
	while (n < LINE_CHARS) buf[n++] = ' ';
	buf[LINE_CHARS] = 0;
	pspDebugScreenSetTextColor(color);
	pspDebugScreenSetXY(0, g_row++);
	pspDebugScreenPrintData(buf, LINE_CHARS);
}

static const char *clock_name(void)
{
	static const char *names[4] = { "333/333/166", "222/222/111", "333/166/166", "kept (R)" };
	return names[g_clock_mode & 3];
}

/* page -1: the running screen (header + status); page >= 0: a results page */
void ui_draw_page(int page, const char *status_line)
{
	char t[128];
	if (page != g_page_shown) { pspDebugScreenClear(); g_page_shown = page; }
	g_row = 0;
	if (page < 0) snprintf(t, sizeof t, "CMPBENCH build %d - decompression on the PSP", BUILD_NUM);
	else snprintf(t, sizeof t, "CMPBENCH b%d  %d/%d %s", BUILD_NUM, page + 1, page_count(), page_title(page));
	line(COLOR_WHITE, t);
	snprintf(t, sizeof t, "clk %s  cpu %.0f MHz%s%s", clock_name(), g_mhz_start, g_me_on ? "  ME on" : "",
	         g_sys_on ? "  sys on" : "");
	line(COLOR_LIGHT, t);
	line(COLOR_YELLOW, status_line ? status_line : "");
	if (page >= 0) {
		for (int i = 0; i < page_lines(page); i++) {
			unsigned c;
			const char *s = page_text(page, i, &c);
			line(c, s);
		}
		g_row = 33;
		line(COLOR_GREY, "L/R page  SELECT shot  START rerun  TRIANGLE x2 delete data");
	}
	scePowerTick(PSP_POWER_TICK_ALL);
}

/* ------------------------------------------------------------------ screenshot (24-bit BMP, one write) */
static uint8_t *g_bmp;
#define BMP_BYTES (54 + SCREEN_W * 3 * SCREEN_H)

static void put32(uint8_t *p, uint32_t v) { p[0] = (uint8_t)v; p[1] = (uint8_t)(v >> 8); p[2] = (uint8_t)(v >> 16); p[3] = (uint8_t)(v >> 24); }

/* the next free shot number from ONE directory listing (an open per probe costs 15-18 ms) */
static int next_shot(void)
{
	static SceIoDirent e;
	int next = 0;
	SceUID d = sceIoDopen(g_launch_dir);
	if (d < 0) return d;
	memset(&e, 0, sizeof e);
	while (sceIoDread(d, &e) > 0) {
		const char *n = e.d_name;
		if (!strncasecmp(n, "shot", 4) && strlen(n) == 11 && !strcasecmp(n + 7, ".bmp") && n[4] >= '0' && n[4] <= '9' &&
		    n[5] >= '0' && n[5] <= '9' && n[6] >= '0' && n[6] <= '9') {
			int i = (n[4] - '0') * 100 + (n[5] - '0') * 10 + (n[6] - '0');
			if (i >= next) next = i + 1;
		}
		memset(&e, 0, sizeof e);
	}
	sceIoDclose(d);
	return next;
}

int ui_screenshot(void)
{
	if (!g_bmp) g_bmp = (uint8_t *)xalloc(BMP_BYTES);
	if (!g_bmp) return -1;
	const uint32_t *scr = (const uint32_t *)(VRAM_UNCACHED + TEXT_OFS);
	uint8_t *p = g_bmp + 54;
	memset(g_bmp, 0, 54);
	g_bmp[0] = 'B'; g_bmp[1] = 'M';
	put32(g_bmp + 2, BMP_BYTES); put32(g_bmp + 10, 54); put32(g_bmp + 14, 40);
	put32(g_bmp + 18, SCREEN_W); put32(g_bmp + 22, SCREEN_H);
	g_bmp[26] = 1; g_bmp[28] = 24;
	put32(g_bmp + 34, SCREEN_W * 3 * SCREEN_H);
	for (int y = SCREEN_H - 1; y >= 0; y--)
		for (int x = 0; x < SCREEN_W; x++) {
			uint32_t c = scr[y * STRIDE + x];          /* 0xAABBGGRR */
			*p++ = (uint8_t)(c >> 16); *p++ = (uint8_t)(c >> 8); *p++ = (uint8_t)c;
		}
	int idx = next_shot();
	if (idx < 0) return idx;
	int fd = guarded_open_shot(idx);
	if (fd < 0) return fd;
	int w = sceIoWrite(fd, g_bmp, BMP_BYTES);
	sceIoClose(fd);
	return w == BMP_BYTES ? idx : -2;
}
