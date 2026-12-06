/*
 * log.c - the RAM log.
 *
 * Every line goes into a RAM buffer. log_flush() appends the buffer to <EBOOT dir>/powerbench_log.txt
 * with ONE open / write / close and empties it. main.c calls it at the end of each phase (and once
 * per minute in the stress mode), never per frame or per sample: a card write costs power and
 * time, and the measured windows contain none. A crash or a power-off mid-run loses only the
 * phase in progress.
 *
 * If the buffer fills up before a flush, the line is dropped and counted (reported at the next
 * flush); with 64 KB and ~6 KB per phase this does not happen in the normal run.
 */
#include <pspkernel.h>
#include <pspiofilemgr.h>
#include <stdarg.h>
#include <stdio.h>
#include <string.h>
#include "powerbench.h"

#define LOG_BYTES (64 * 1024)

static char g_buf[LOG_BYTES];
static uint32_t g_len, g_dropped;
static char g_path[300];
uint32_t g_log_flushes, g_log_flush_us_max;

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
	uint32_t t0 = now_us();
	SceUID fd = sceIoOpen(g_path, PSP_O_WRONLY | PSP_O_CREAT | PSP_O_APPEND, 0777);
	if (fd < 0) return fd;
	int w = sceIoWrite(fd, g_buf, g_len);
	sceIoClose(fd);
	uint32_t dt = now_us() - t0;
	if (dt > g_log_flush_us_max) g_log_flush_us_max = dt;
	g_log_flushes++;
	if (w == (int)g_len) g_len = 0;   /* on a failed write keep the text for the next try */
	return w;
}
