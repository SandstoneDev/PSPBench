/*
 * log.c - the RAM log.
 *
 * Every line goes into a RAM buffer. log_flush() appends the buffer to <EBOOT dir>/memmap_log.txt
 * with ONE open / write / close and empties it. main.c calls it at the end of each section, never
 * inside a timed window. The scratchpad section (S3) also writes it before every step that could
 * fault, so a crash there loses only the step that crashed.
 *
 * If the buffer fills up before a flush, the line is dropped and counted (reported at the next
 * flush); with 64 KB and a few KB per section this does not happen.
 */
#include <pspkernel.h>
#include <pspiofilemgr.h>
#include <stdarg.h>
#include <stdio.h>
#include <string.h>
#include "memmap.h"

#define LOG_BYTES (64 * 1024)

static char g_buf[LOG_BYTES];
static uint32_t g_len, g_dropped;
static char g_path[300];

void log_init(const char *dir)
{
	snprintf(g_path, sizeof g_path, "%s%s", dir, LOG_FILE);
	g_len = 0;
	g_dropped = 0;
}

void log_printf(const char *fmt, ...)
{
	char line[512];
	va_list ap;
	va_start(ap, fmt);
	int n = vsnprintf(line, sizeof line, fmt, ap);
	va_end(ap);
	if (n < 0) return;
	if (n >= (int)sizeof line) n = sizeof line - 1;
	if (g_len + (uint32_t)n > LOG_BYTES) { g_dropped++; return; }
	memcpy(g_buf + g_len, line, n);
	g_len += n;
}

int log_flush(void)
{
	if (g_dropped) {
		char note[80];
		int n = snprintf(note, sizeof note, "(log: %u lines dropped, buffer full)\n", (unsigned)g_dropped);
		if (g_len + (uint32_t)n <= LOG_BYTES) { memcpy(g_buf + g_len, note, n); g_len += n; g_dropped = 0; }
	}
	if (g_len == 0) return 0;
	SceUID fd = sceIoOpen(g_path, PSP_O_WRONLY | PSP_O_CREAT | PSP_O_APPEND, 0777);
	if (fd < 0) return fd;
	int w = sceIoWrite(fd, g_buf, g_len);
	sceIoClose(fd);
	if (w == (int)g_len) g_len = 0;   /* on a failed write keep the text for the next try */
	return w;
}
