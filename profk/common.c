/*
 * common.c - what both PROFK EBOOTs share: the log, the clock probe, the text screen, the HOME exit path and
 * the kuKernelCall wrapper.
 *
 * The log is a RAM buffer appended to <EBOOT dir>/<log file> by log_flush(). PROFK flushes after each
 * step, outside every measured window: if a kernel step kills the program, the steps before it are on the
 * card.
 */
#include <pspkernel.h>
#include <pspdebug.h>
#include <pspctrl.h>
#include <pspiofilemgr.h>
#include <kubridge.h>
#include <stdarg.h>
#include <stdio.h>
#include <string.h>
#include "profk.h"

char g_dir[256];
volatile int g_exit;
volatile uint32_t g_sink;
int g_emulator;

static void (*s_on_exit)(void);
static volatile int s_cleaned;

uint32_t now_us(void) { return sceKernelGetSystemTimeLow(); }

/* ------------------------------------------------------------------ log */
#define LOG_BYTES (96 * 1024)
static char g_buf[LOG_BYTES];
static uint32_t g_len, g_dropped;
static char g_path[300];

void log_init(const char *dir, const char *file)
{
	snprintf(g_path, sizeof g_path, "%s%s", dir, file);
	g_len = 0;
	g_dropped = 0;
}

void log_printf(const char *fmt, ...)
{
	char line[768];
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
	if (w == (int)g_len) g_len = 0;
	return w;
}

/* ------------------------------------------------------------------ screen */
void screen_init(void)
{
	pspDebugScreenInit();
	pspDebugScreenClear();
}

void say(const char *fmt, ...)
{
	char line[768];
	va_list ap;
	va_start(ap, fmt);
	vsnprintf(line, sizeof line, fmt, ap);
	va_end(ap);
	pspDebugScreenPrintf("%s", line);
	log_printf("%s", line);
}

/* ------------------------------------------------------------------ clock (as PROFV2 clock.c) */
#define CHAIN_LOOP(BODY) \
	__asm__ volatile(".set push\n.set noreorder\n" \
	                 "    li $8, 1\n    li $9, 3\n" \
	                 "1:\n" BODY \
	                 "    addiu %0, %0, -1\n" \
	                 "    bnez  %0, 1b\n" \
	                 "    nop\n" \
	                 ".set pop\n" : "+r"(reps) : : "$8", "$9")
#define REPT(n, ins) ".rept " #n "\n" ins "\n.endr\n"
static __attribute__((noinline)) void chain64(uint32_t reps)  { CHAIN_LOOP(REPT(64, "addu $8, $8, $9")); }
static __attribute__((noinline)) void chain128(uint32_t reps) { CHAIN_LOOP(REPT(128, "addu $8, $8, $9")); }

double cpu_mhz_windowed(void)
{
	const uint32_t reps = 2500u;
	uint32_t best_a = 0xFFFFFFFFu, best_b = 0xFFFFFFFFu;
	for (int k = 0; k < 40; k++) {
		uint32_t t0 = now_us();
		chain64(reps);
		uint32_t a = now_us() - t0;
		t0 = now_us();
		chain128(reps);
		uint32_t b = now_us() - t0;
		if (a < best_a) best_a = a;
		if (b < best_b) best_b = b;
	}
	if (best_b <= best_a) return 0.0;
	return (double)reps * 64.0 / (double)(best_b - best_a);
}

/* ------------------------------------------------------------------ kernel bridge */
int kcall(int (*fn)(uint32_t, uint32_t), uint32_t a1, uint32_t a2)
{
	struct KernelCallArg a;
	memset(&a, 0, sizeof a);
	a.arg1 = a1;
	a.arg2 = a2;
	int r = kuKernelCall((void *)fn, &a);
	return r < 0 ? r : (int)a.ret1;
}

/* ------------------------------------------------------------------ exit */
static void cleanup_once(void)
{
	if (s_cleaned) return;
	s_cleaned = 1;
	if (s_on_exit) s_on_exit();
}

static int exit_cb(int a, int b, void *c)
{
	(void)a; (void)b; (void)c;
	g_exit = 1;
	cleanup_once();            /* the kernel steps' restore runs before the exit, whatever the main thread does */
	log_printf("exit (HOME)\n");
	log_flush();
	sceKernelExitGame();
	return 0;
}

static int callback_thread(SceSize args, void *argp)
{
	(void)args; (void)argp;
	int cb = sceKernelCreateCallback("profk_exit", exit_cb, NULL);
	sceKernelRegisterExitCallback(cb);
	sceKernelSleepThreadCB();
	return 0;
}

int common_start(int argc, char **argv, const char *default_dir, const char *log_file, void (*on_exit)(void))
{
	s_on_exit = on_exit;
	int th = sceKernelCreateThread("profk_cb", callback_thread, 0x11, 0x1000, PSP_THREAD_ATTR_USER, NULL);
	if (th >= 0) sceKernelStartThread(th, 0, NULL);
	if (argc > 0 && argv[0]) {
		strncpy(g_dir, argv[0], sizeof g_dir - 1);
		char *sl = strrchr(g_dir, '/');
		if (sl) sl[1] = 0; else g_dir[0] = 0;
	}
	if (!g_dir[0]) strncpy(g_dir, default_dir, sizeof g_dir - 1);
	log_init(g_dir, log_file);
	int out = 0;
	g_emulator = sceIoDevctl("kemulator:", 0x00000003, NULL, 0, &out, sizeof out) >= 0;
	screen_init();
	sceCtrlSetSamplingCycle(0);
	sceCtrlSetSamplingMode(PSP_CTRL_MODE_DIGITAL);
	return 0;
}

void wait_exit_button(void)
{
	SceCtrlData pad;
	say("\nDone. Press X to exit.\n");
	log_flush();
	if (g_emulator) { sceKernelDelayThread(500000); return; }
	for (;;) {
		sceCtrlReadBufferPositive(&pad, 1);
		if (pad.Buttons & PSP_CTRL_CROSS) break;
		if (g_exit) break;
	}
}

void finish(void)
{
	cleanup_once();
	log_printf("exit (X)\n");
	log_flush();
	sceKernelExitGame();
}
