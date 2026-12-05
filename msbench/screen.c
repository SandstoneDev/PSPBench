/*
 * The on-screen results table and the screenshot.
 *
 * The table is drawn by the CPU (pspDebugScreen) into an 8888 framebuffer at
 * TEXT_SCREEN_OFS. The GE never draws there (the GE load test uses GE_TARGET_OFS),
 * so the text screen and the screenshot are never touched by the GE.
 */
#include <pspkernel.h>
#include <pspdisplay.h>
#include <pspdebug.h>
#include <pspgu.h>
#include <psppower.h>
#include <stdarg.h>
#include <stdio.h>
#include <string.h>
#include <strings.h>
#include "msbench.h"

#define LINE_CHARS 60                  /* 480 px / 8 px per character */

int g_page = 0;
static char s_status[96];
static unsigned int __attribute__((aligned(16))) s_gu_init_list[256];

void screen_init(void)
{
	sceGuInit();
	sceGuStart(GU_DIRECT, s_gu_init_list);
	sceGuDrawBuffer(GU_PSM_5650, (void *)GE_TARGET_OFS, FRAME_STRIDE);
	sceGuDispBuffer(SCREEN_W, SCREEN_H, (void *)TEXT_SCREEN_OFS, FRAME_STRIDE);
	sceGuFinish();
	sceGuSync(0, 0);
	sceDisplayWaitVblankStart();
	sceGuDisplay(GU_TRUE);
	sceDisplaySetMode(0, SCREEN_W, SCREEN_H);
	/* InitEx clears its buffer, so it is called once here, never per redraw */
	pspDebugScreenInitEx((void *)(VRAM_UNCACHED + TEXT_SCREEN_OFS), PSP_DISPLAY_PIXEL_FORMAT_8888, 0);
	sceDisplaySetFrameBuf((void *)(VRAM_UNCACHED + TEXT_SCREEN_OFS), FRAME_STRIDE,
	                      PSP_DISPLAY_PIXEL_FORMAT_8888, PSP_DISPLAY_SETBUF_NEXTFRAME);
}

/* Prints one line padded to the full width, so it overwrites whatever was there before. */
void screen_line(unsigned int color, const char *fmt, ...)
{
	char text[128];
	va_list ap;
	int n;
	va_start(ap, fmt);
	n = vsnprintf(text, sizeof(text), fmt, ap);
	va_end(ap);
	if (n < 0)
		n = 0;
	while (n < LINE_CHARS && n < (int)sizeof(text) - 2)
		text[n++] = ' ';
	text[LINE_CHARS] = 0;
	pspDebugScreenSetTextColor(color);
	pspDebugScreenPrintf("%s\n", text);
}

static void draw_settings_line(void)
{
	char probe[16];
	if (g_probe_window < 0)
		snprintf(probe, sizeof(probe), "?");
	else if (g_probe_window == 0)
		snprintf(probe, sizeof(probe), "none");
	else
		snprintf(probe, sizeof(probe), "%dK", g_probe_window / 1024);
	screen_line(COLOR_WHITE, "loop %uus%s %s probe %s clu %dK", g_cpu_loop_us, g_keep_clocks ? " KEEP-CLK" : "",
	            g_ark_mscache, probe, (int)(g_card.sectorSize * g_card.sectorCount) / 1024);
}

static void draw_row(const Row *row)
{
	const char *status = row_status(row);
	unsigned int color = (row->err || row->bad) ? COLOR_RED : (row->runs_done ? COLOR_WHITE : COLOR_GREY);
	if (row->runs_done == 0) {
		screen_line(color, "%-5s%-22s%9s%8s%6s %s", row->id, row->desc, "", "", "", status);
		return;
	}
	if (row->bytes)
		screen_line(color, "%-5s%-22s%9.1f%8.1f%6.2f %s", row->id, row->desc,
		            per_op(best_us(row), row->ops), per_op(median_us(row), row->ops),
		            mib_per_s(row->bytes, median_us(row)), status);
	else
		screen_line(color, "%-5s%-22s%9.1f%8.1f%6s %s", row->id, row->desc,
		            per_op(best_us(row), row->ops), per_op(median_us(row), row->ops), "", status);
}

void screen_draw(const char *status)
{
	int i;
	pspDebugScreenSetXY(0, 0);
	screen_line(COLOR_WHITE, "MSBENCH build %d - Memory Stick I/O    page %d/%d", BUILD_NUM, g_page + 1, PAGE_COUNT);
	screen_line(COLOR_YELLOW, "%s", status);
	draw_settings_line();
	screen_line(COLOR_LIGHT, "ID   test                    best_us  med_us MiB/s st");
	for (i = 0; i < g_row_count; ++i)
		if (g_rows[i].page == g_page)
			draw_row(&g_rows[i]);
	screen_line(COLOR_WHITE, "");
	screen_line(COLOR_WHITE, "L/R page SELECT shot START rerun TRIANGLE x2 delete");
}

/* Sets the status line, switches to `page` if needed, and redraws. */
void screen_status(int page, const char *fmt, ...)
{
	va_list ap;
	va_start(ap, fmt);
	vsnprintf(s_status, sizeof(s_status), fmt, ap);
	va_end(ap);
	if (page != g_page) {
		g_page = page;
		pspDebugScreenClear();
	}
	screen_draw(s_status);
	scePowerTick(PSP_POWER_TICK_ALL);       /* no auto-sleep or backlight-off during an unattended run */
}

const char *screen_last_status(void)
{
	return s_status;
}

/* ------------------------------------------------------------------ screenshot */

/*
 * The next free shot number, from ONE directory listing. Probing shot000, shot001, ...
 * with an open each would cost 15-18 ms per existing shot ([M] RESULTS.md, rows O1/O3).
 */
static int next_shot_index(void)
{
	static SceIoDirent entry;
	int next = 0;
	SceUID dir = sceIoDopen(g_launch_dir);
	if (dir < 0)
		return dir;
	memset(&entry, 0, sizeof(entry));
	while (sceIoDread(dir, &entry) > 0) {
		const char *name = entry.d_name;    /* FAT may report "SHOT001.BMP": compare without case */
		if (strncasecmp(name, "shot", 4) == 0 && strlen(name) == 11 && strcasecmp(name + 7, ".bmp") == 0 &&
		    name[4] >= '0' && name[4] <= '9' && name[5] >= '0' && name[5] <= '9' && name[6] >= '0' && name[6] <= '9') {
			int index = (name[4] - '0') * 100 + (name[5] - '0') * 10 + (name[6] - '0');
			if (index >= next)
				next = index + 1;
		}
		memset(&entry, 0, sizeof(entry));
	}
	sceIoDclose(dir);
	return next;
}

static void put_u32(unsigned char *p, unsigned int v)
{
	p[0] = (unsigned char)v;
	p[1] = (unsigned char)(v >> 8);
	p[2] = (unsigned char)(v >> 16);
	p[3] = (unsigned char)(v >> 24);
}

/* A 24-bit BMP of the text screen, built in g_io_buf (the tests are idle when this runs). */
static unsigned int build_bmp(unsigned char *out)
{
	const unsigned int row_bytes = SCREEN_W * 3;          /* 1440: already a multiple of 4, no padding */
	const unsigned int pixel_bytes = row_bytes * SCREEN_H;
	const unsigned int *screen = (const unsigned int *)(VRAM_UNCACHED + TEXT_SCREEN_OFS);
	unsigned char *p = out + 54;
	int x, y;

	memset(out, 0, 54);
	out[0] = 'B';
	out[1] = 'M';
	put_u32(out + 2, 54 + pixel_bytes);   /* file size */
	put_u32(out + 10, 54);                /* pixel data offset */
	put_u32(out + 14, 40);                /* BITMAPINFOHEADER size */
	put_u32(out + 18, SCREEN_W);
	put_u32(out + 22, SCREEN_H);          /* positive height: rows stored bottom-up */
	out[26] = 1;                          /* planes */
	out[28] = 24;                         /* bits per pixel */
	put_u32(out + 34, pixel_bytes);

	for (y = SCREEN_H - 1; y >= 0; --y) {
		for (x = 0; x < SCREEN_W; ++x) {
			unsigned int c = screen[y * FRAME_STRIDE + x];    /* 8888 is 0xAABBGGRR: red in the low byte */
			*p++ = (unsigned char)(c >> 16);                  /* BMP stores blue, green, red */
			*p++ = (unsigned char)(c >> 8);
			*p++ = (unsigned char)c;
		}
	}
	return 54 + pixel_bytes;
}

int save_screenshot(void)
{
	unsigned int size;
	int index, written;
	SceUID fd;

	sceGuSync(0, 0);                         /* GE idle before reading VRAM */
	index = next_shot_index();
	if (index < 0)
		return index;
	fd = guarded_open_screenshot(index);
	if (fd < 0)
		return fd;
	size = build_bmp(g_io_buf);
	written = sceIoWrite(fd, g_io_buf, size);   /* one write: ~383 KiB */
	sceIoClose(fd);
	return written == (int)size ? index : ERR_SHORT;
}
