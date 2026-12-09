/*
 * report.c - the RAM log and the text of the results pages.
 *
 * The log is collected in RAM and appended to <launch>/cmpbench_log.txt with ONE open/write/close at
 * the end of the run: writing to the card while measuring would disturb T6 (and per-frame card writes
 * are a known way to stall a PSP). Lines are semicolon-separated where they are table rows, so a
 * spreadsheet can open them; results of different builds are compared by row key.
 *
 * Pages are plain text (60 columns, 30 lines), built after the run from the results (build_pages in
 * main.c); ui.c draws them and saves them as BMP screenshots.
 */
#include <pspkernel.h>
#include <pspiofilemgr.h>
#include <stdarg.h>
#include <stdio.h>
#include <string.h>
#include "cmpbench.h"

#define LOG_BYTES (192 * 1024)
static char g_log[LOG_BYTES];
static uint32_t g_log_len, g_log_dropped;

void log_printf(const char *fmt, ...)
{
	char line[512];
	va_list ap;
	va_start(ap, fmt);
	int n = vsnprintf(line, sizeof line, fmt, ap);
	va_end(ap);
	if (n < 0) return;
	if (n >= (int)sizeof line) n = sizeof line - 1;
	if (g_log_len + (uint32_t)n > LOG_BYTES) { g_log_dropped++; return; }
	memcpy(g_log + g_log_len, line, (size_t)n);
	g_log_len += (uint32_t)n;
}

int log_flush(const char *unused)
{
	(void)unused;
	if (g_log_dropped) {
		char note[80];
		int n = snprintf(note, sizeof note, "(log: %u lines dropped, buffer full)\n", (unsigned)g_log_dropped);
		if (g_log_len + (uint32_t)n <= LOG_BYTES) { memcpy(g_log + g_log_len, note, (size_t)n); g_log_len += (uint32_t)n; }
		g_log_dropped = 0;
	}
	if (!g_log_len) return 0;
	int fd = guarded_open_log();
	if (fd < 0) return fd;
	int w = sceIoWrite(fd, g_log, g_log_len);
	sceIoClose(fd);
	if (w == (int)g_log_len) g_log_len = 0;
	return w;
}

/* ------------------------------------------------------------------ pages */
#define PAGE_LINES 30
#define LINE_CHARS 61
typedef struct { char title[LINE_CHARS]; char text[PAGE_LINES][LINE_CHARS]; unsigned color[PAGE_LINES]; int n; } Page;
static Page g_pages[MAX_PAGES];
static int g_npages, g_cur;

void page_begin(int page, const char *title)
{
	if (page < 0 || page >= MAX_PAGES) return;
	g_cur = page;
	memset(&g_pages[page], 0, sizeof g_pages[page]);
	snprintf(g_pages[page].title, LINE_CHARS, "%s", title);
	if (page + 1 > g_npages) g_npages = page + 1;
}

void page_line(unsigned color, const char *fmt, ...)
{
	Page *p = &g_pages[g_cur];
	if (p->n >= PAGE_LINES) return;
	va_list ap;
	va_start(ap, fmt);
	vsnprintf(p->text[p->n], LINE_CHARS, fmt, ap);
	va_end(ap);
	p->color[p->n++] = color;
}

int page_count(void) { return g_npages; }
const char *page_title(int page) { return g_pages[page].title; }
int page_lines(int page) { return g_pages[page].n; }
const char *page_text(int page, int line, unsigned *color)
{
	*color = g_pages[page].color[line];
	return g_pages[page].text[line];
}
