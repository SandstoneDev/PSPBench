/*
 * MEMMAP - every byte of memory a PSP homebrew can get, and how fast each kind is.
 *
 * Only numbers from a real PSP count. PPSSPP is a boot / no-crash smoke test.
 *
 * Run order (memmap.h has the details of each section):
 *   S1 partition map + newlib heap -> RAM speed (heap, L1) -> S2 volatile -> S4 VRAM ->
 *   S3 scratchpad (last raw test: a fault there leaves everything before it on the card) ->
 *   S5 library -> results pages (with the hardware tests of systest.c: sleep, system dialogs).
 * The log goes to the card once per section (S3: before each step). Hold L while starting the
 * program to skip S3 (if the scratchpad ever faults on some firmware). The clock is set once to
 * 333/333/166 (MEMBENCH's numbers are at 333); hold R to keep the clock the PSP booted with.
 *
 * Heap setting: PSP_HEAP_SIZE_KB(-4096) together with PSP_HEAP_THRESHOLD_SIZE_KB(4096). In the
 * current pspsdk (libcglue glue.c, _sbrk) ANY negative heap size means "largest free block minus
 * the threshold", and the threshold defaults to 512 KB: -4096 alone would leave 512 KB, exactly
 * like -1. The threshold line makes the reserve really 4 MB (thread stacks, file buffers and
 * sceKernelAllocPartitionMemory come from that reserve, not from the heap).
 *
 * PSP_LARGE_MEMORY = 1 in the Makefile (MEMSIZE=1 in PARAM.SFO): with ARK's highmem allowed, a
 * 64 MB PSP gives partition 2 its big size (ARK-4 core/compat/psp/high_mem.c: up to 51 MB with
 * the 4 MB partition 11 kept). A PSP-1000 ignores it.
 *
 * User mode only. Writes: its own RAM, the volatile block while it holds it, the scratchpad (saved
 * and restored in S3; the sleep test's pattern on the results pages), VRAM above 0x110000 and the
 * text screen (the dialog test also draws into 0x088000), the log file, shotNNN.bmp.
 *
 * Build 3: hold SQUARE while starting the program for the dialog diagnostics mode (dlgdiag.c: no
 * memory tests, only the system message dialog in variants D1-D6). The MEMMAPD EBOOT (make
 * DIAG_EBOOT=1) is that mode alone with an 8 MB heap; it runs D1 and D2 by itself.
 *
 * Exit: X on the results pages, or HOME -> Yes. Both write the log's last lines and give the
 * volatile block back before the program ends.
 */
#include <pspkernel.h>
#include <pspdebug.h>
#include <pspctrl.h>
#include <psppower.h>
#include <pspdisplay.h>
#include <pspsuspend.h>
#include <malloc.h>
#include <stdarg.h>
#include <stdio.h>
#include <string.h>
#include "memmap.h"
#include "lib/pspmem.h"

#ifdef MEMMAP_DIAG_EBOOT
/* MEMMAPD (build 3): the dialog diagnostics alone, with an 8 MB heap. A positive heap size is taken
 * as it is (no threshold), so partition 2 keeps everything else: about 15 MB with 24 MB, about 42 MB
 * with ARK's 51 MB. If the dialog needs more user memory than MEMMAP's 4 MB, MEMMAPD shows it. */
PSP_MODULE_INFO("MEMMAPD", 0, 1, 0);
PSP_MAIN_THREAD_ATTR(THREAD_ATTR_USER);
PSP_HEAP_SIZE_KB(8192);
#else
PSP_MODULE_INFO("MEMMAP", 0, 1, 0);
PSP_MAIN_THREAD_ATTR(THREAD_ATTR_USER);
PSP_HEAP_SIZE_KB(-4096);
PSP_HEAP_THRESHOLD_SIZE_KB(4096);
#endif

Speed g_speed[K_COUNT];
char g_dir[256];
volatile int g_exit;
static volatile int g_exit_ready;   /* main() has written the log and given the block back */
volatile uint32_t g_sink;
volatile uint32_t g_pw_suspends, g_pw_resumes, g_pw_vol_unlocks, g_pw_last_flags;
volatile int g_s2_holding;
static SceUID g_s2_guard = -1;

void s2_guard_enter(void) { sceKernelWaitSema(g_s2_guard, 1, NULL); }
void s2_guard_leave(void) { sceKernelSignalSema(g_s2_guard, 1); }

void progress(const char *fmt, ...)
{
	char b[80];
	va_list ap;
	va_start(ap, fmt);
	vsnprintf(b, sizeof b, fmt, ap);
	va_end(ap);
	ui_message(4, C_YELLOW, "%-66s", b);
}

/* ------------------------------------------------------------------ exit + power callbacks */
/* HOME -> Yes: ask the results loop to stop, give main() up to 1 s to write the log, then exit */
static int exit_cb(int a, int b, void *c)
{
	(void)a; (void)b; (void)c;
	g_exit = 1;
	for (int i = 0; i < 50 && !g_exit_ready; i++) sceKernelDelayThread(20000);
	sceKernelExitGame();
	return 0;
}

/* S2's callback: gives the volatile block back before a suspend if S2 holds it. (The library has
 * its own callback for its own lock.) A suspend waits until this returns. */
static int power_cb(int count, int flags, void *arg)
{
	(void)count; (void)arg;
	g_pw_last_flags = (uint32_t)flags;
	if (flags & (PSP_POWER_CB_SUSPENDING | PSP_POWER_CB_STANDBY)) {
		g_pw_suspends++;
		s2_guard_enter();
		if (g_s2_holding) {
			sceKernelVolatileMemUnlock(0);
			g_s2_holding = 0;
			g_pw_vol_unlocks++;
		}
		s2_guard_leave();
	}
	if (flags & PSP_POWER_CB_RESUME_COMPLETE) g_pw_resumes++;
	return 0;
}

static int callback_thread(SceSize args, void *argp)
{
	(void)args; (void)argp;
	int cb = sceKernelCreateCallback("memmap_exit", exit_cb, NULL);
	sceKernelRegisterExitCallback(cb);
	int pcb = sceKernelCreateCallback("memmap_power", power_cb, NULL);
	scePowerRegisterCallback(-1, pcb);
	sceKernelSleepThreadCB();
	return 0;
}

/* ------------------------------------------------------------------ main RAM speed */
void ram_speed(void *buf)
{
	Speed *h = &g_speed[K_HEAP], *l = &g_speed[K_L1];
	uint8_t *b = (uint8_t *)buf;
	progress("RAM speed (heap)...");
	h->rd_c = m_read(b, BW_BYTES, 1);
	h->rd_u = m_read(UNCACHED(b), BW_BYTES, 1);
	h->wr_c = m_write(b, BW_BYTES, 1);
	h->wr_u = m_write(UNCACHED(b), BW_BYTES, 1);
	h->lat_c = m_latency(b, LAT_BYTES, 1);
	h->lat_u = m_latency(UNCACHED(b), LAT_BYTES, 1);
	h->dma_in = h->dma_out = m_dma(b + BW_BYTES, b, BW_BYTES, &h->dma_in_rc);
	h->dma_out_rc = h->dma_in_rc;
	h->have = 1;
	/* 16 KB that live in the L1 after the first pass: what "fast memory" means on this CPU */
	l->rd_c = m_read(b, SCRATCH_SIZE, 64);
	l->wr_c = m_write(b, SCRATCH_SIZE, 64);
	l->lat_c = m_latency(b, SCRATCH_SIZE / 2, 0);   /* 8 KB: fits the 16 KB L1 with room for the stack */
	l->rd_u = m_read(UNCACHED(b), SCRATCH_SIZE, 64);
	l->wr_u = m_write(UNCACHED(b), SCRATCH_SIZE, 64);
	l->lat_u = m_latency(UNCACHED(b), SCRATCH_SIZE, 1);
	l->dma_in = l->dma_out = m_dma(b + BW_BYTES, b, SCRATCH_SIZE, &l->dma_in_rc);
	l->dma_out_rc = l->dma_in_rc;
	l->have = 1;
	log_printf("--- RAM speed (heap buffer %08X) ---\n", (unsigned)(uintptr_t)b);
	log_printf("heap 1 MB: read cached %.1f uncached %.1f MB/s; write cached %.1f uncached %.1f MB/s; latency cached "
	           "%.1f uncached %.1f ns; DMA heap->heap %.1f MB/s (rc 0x%08X)\n", h->rd_c, h->rd_u, h->wr_c, h->wr_u,
	           h->lat_c, h->lat_u, h->dma_in, (unsigned)h->dma_in_rc);
	log_printf("heap 16 KB x64 (L1 after pass 1): read %.1f uncached %.1f MB/s; write %.1f uncached %.1f MB/s; "
	           "latency hot %.1f uncached %.1f ns; DMA 16 KB %.1f MB/s\n", l->rd_c, l->rd_u, l->wr_c, l->wr_u,
	           l->lat_c, l->lat_u, l->dma_in);
}

static uint32_t buttons_now(void)
{
	SceCtrlData pad;
	sceCtrlPeekBufferPositive(&pad, 1);
	return pad.Buttons;
}

static void log_summary(void)
{
	log_printf("--- summary (bytes) ---\n");
	log_printf("heap (malloc)          %u\n", (unsigned)g_s1.heap_malloc_total);
	log_printf("partition 2 reserve    %u (outside the heap: thread stacks / IO need part of it)\n",
	           (unsigned)g_s1.heap_max_free_after);
	log_printf("volatile               %u\n", (unsigned)vol_bytes());
	log_printf("scratchpad             %u\n", (unsigned)scr_bytes());
	log_printf("VRAM free              %u (GetSize %u minus 16-bit double buffer + depth)\n",
	           (unsigned)vram_free_typical(), (unsigned)g_s4.edram_size);
	log_printf("TOTAL beyond the heap  %u = %.2f MB (+ %.2f MB partition reserve)\n", (unsigned)beyond_heap(),
	           beyond_heap() / 1048576.0, g_s1.heap_max_free_after / 1048576.0);
}

/* the end of the dialog diagnostics mode: the last log line, then exit (never returns) */
static void diag_exit(void)
{
	log_printf("exit (%s) from the dialog diagnostics\n\n", g_exit ? "HOME" : "TRIANGLE");
	log_flush();
	g_exit_ready = 1;
	sceKernelExitGame();
	for (;;) sceKernelSleepThread();
}

int main(int argc, char **argv)
{
	/* first thing: the partition before this program allocates (newlib took its heap block already) */
	g_s1.total_free0 = (uint32_t)sceKernelTotalFreeMemSize();
	g_s1.max_free0 = (uint32_t)sceKernelMaxFreeMemSize();

	ui_init();
	g_s2_guard = sceKernelCreateSema("memmap_s2", 0, 1, 1, NULL);
	SceUID th = sceKernelCreateThread("memmap_cb", callback_thread, 0x11, 0x1000, PSP_THREAD_ATTR_USER, NULL);
	if (th >= 0) sceKernelStartThread(th, 0, NULL);
	sceCtrlSetSamplingCycle(0);
	sceCtrlSetSamplingMode(PSP_CTRL_MODE_DIGITAL);
	uint32_t held = buttons_now();
#ifdef MEMMAP_SMOKE
	held = 0;
#endif

	if (argc > 0 && argv[0]) {
		strncpy(g_dir, argv[0], sizeof g_dir - 1);
		char *sl = strrchr(g_dir, '/');
		if (sl) sl[1] = 0; else g_dir[0] = 0;
	}
#ifdef MEMMAP_DIAG_EBOOT
	if (!g_dir[0]) strcpy(g_dir, "ms0:/PSP/GAME/MEMMAPD/");
#else
	if (!g_dir[0]) strcpy(g_dir, "ms0:/PSP/GAME/MEMMAP/");
#endif
	log_init(g_dir);

	ui_message(0, C_WHITE, "MEMMAP b%d - every byte of memory", BUILD_NUM);
	ui_message(1, C_GREY, "User mode only. About 15 s. Results pages follow.");
	ui_message(2, C_GREY, "Do not press HOME or sleep the PSP until the results pages show.");
	double boot_mhz = cpu_mhz_measure();
	/* the clock, once, as the other PSPBench programs: 333/333/166 (MEMBENCH's numbers are at 333),
	 * or R held = keep the clock the PSP booted with (ARK's "443" profile) */
	int clk_rc = 0;
	if (!(held & PSP_CTRL_RTRIGGER)) clk_rc = scePowerSetClockFrequency(333, 333, 166);
	sceKernelDelayThread(100000);
	g_s1.mhz = cpu_mhz_measure();
#ifdef MEMMAP_DIAG_EBOOT
	log_printf("=== MEMMAPD build %d (dialog test, small heap) ===\n", BUILD_NUM);
#else
	log_printf("=== MEMMAP build %d ===\n", BUILD_NUM);
#endif
#ifdef MEMMAP_SMOKE
	log_printf("SMOKE BUILD (emulator only): the hardware tests run by themselves, every page is saved, then exit - "
	           "numbers are NOT real\n");
#endif
	log_printf("boot clock measured %.1f MHz; %s rc 0x%08X; getters %d/%d; CPU MEASURED %.1f MHz; buttons held at "
	           "launch 0x%08X\n", boot_mhz, (held & PSP_CTRL_RTRIGGER) ? "R held: clock kept" : "set 333/333/166",
	           (unsigned)clk_rc, scePowerGetCpuClockFrequencyInt(), scePowerGetBusClockFrequencyInt(), g_s1.mhz,
	           (unsigned)held);

	/* build 3: the dialog diagnostics, before any memory test (dlgdiag.c). MEMMAPD runs D1 and D2 at
	 * once; MEMMAP with SQUARE held shows the variant list (START runs them). Neither goes on to the
	 * memory tests: the program ends with TRIANGLE or HOME. The smoke build runs every variant first,
	 * then goes on with the normal run. */
#ifdef MEMMAP_DIAG_EBOOT
	log_printf("mode: dialog diagnostics (MEMMAPD: D1 and D2 run at once)\n");
	diag_main(0x3u, "MEMMAPD");
	diag_exit();
#else
	if (held & PSP_CTRL_SQUARE) {
		log_printf("mode: dialog diagnostics (SQUARE held at launch)\n");
		diag_main(0, "MEMMAP");
		diag_exit();
	}
#ifdef MEMMAP_SMOKE
	diag_main(0, "MEMMAP smoke");
#endif
#endif

	s1_run();
	log_flush();

	void *buf = memalign(64, 2u * BW_BYTES);
	if (!buf) {
		log_printf("FATAL: no 2 MB heap buffer for the speed tests\n");
		log_flush();
		ui_message(6, C_RED, "No 2 MB heap buffer: see memmap_log.txt");
		sceKernelDelayThread(5000000);
		sceKernelExitGame();
		return 0;
	}
	ram_speed(buf);
	log_flush();
	s2_run(buf);
	log_flush();
	s4_run(buf);
	log_flush();
	if (held & PSP_CTRL_LTRIGGER) {
		log_printf("--- S3 scratchpad SKIPPED (L held at launch) ---\n");
	} else {
		s3_run(buf);
	}
	log_flush();
	s5_run();
	log_summary();
	log_flush();
	systest_init();
#ifdef MEMMAP_SMOKE
	systest_smoke();
#endif
	ui_results_loop();
	pspmem_stats st;
	pspmem_get_stats(&st);
	log_printf("exit (%s): main.c power callback saw %u suspends, %u resumes (last flags %08X); library: %u callbacks, "
	           "suspends %u, resumes %u, relocks %u, relock failures %u, volatile %s\n\n", g_exit ? "HOME" : "X",
	           (unsigned)g_pw_suspends, (unsigned)g_pw_resumes, (unsigned)g_pw_last_flags, (unsigned)st.callbacks,
	           (unsigned)st.suspends, (unsigned)st.resumes, (unsigned)st.relocks, (unsigned)st.relock_failures,
	           pspmem_volatile_held() ? "held" : "not held");
	log_flush();
	pspmem_shutdown();
	g_exit_ready = 1;
	sceKernelExitGame();
	return 0;
}
