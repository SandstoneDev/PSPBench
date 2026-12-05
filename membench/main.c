/*
 * MEMBENCH - PSP memory bandwidth, copy methods and bus contention benchmark.
 *
 * Only numbers from a real PSP count. PPSSPP can tell whether the program
 * runs and whether copied data is correct, never how fast anything is.
 *
 * Sections, in run order:
 *   1+2. copy and memset: method x route x size  (copytest.c)
 *   3.   streaming read bandwidth                (memtests.c)
 *   4.   dependent-load latency                  (memtests.c)
 *   5.   CPU and GE at the same time             (contention.c)
 * Results are shown on 7 pages and appended once, at the end, to
 * membench_log.txt next to the EBOOT (report.c). SELECT saves a BMP of the
 * page on screen.
 *
 * Buttons: R held at boot = do not touch the clocks (for CFW overclock runs).
 * After the run: L/R page, SELECT screenshot, START rerun, HOME quit.
 *
 * User mode only. Writes only to its own heap buffers, the VRAM areas listed
 * in bench.h, membench_log.txt and shotNNN.bmp.
 */
#include <pspkernel.h>
#include <pspdisplay.h>
#include <pspdebug.h>
#include <pspctrl.h>
#include <pspgu.h>
#include <psppower.h>
#include <pspsysmem.h>
#include <malloc.h>
#include <string.h>
#include "bench.h"

PSP_MODULE_INFO("MEMBENCH", 0, 1, 0);
PSP_MAIN_THREAD_ATTR(THREAD_ATTR_USER | THREAD_ATTR_VFPU);
PSP_HEAP_SIZE_KB(16384);   /* fixed: leaves the rest of user memory to the system */

unsigned char *ram_a, *ram_b, *mesh_geo, *mesh_fill;
unsigned char *const vtest = (unsigned char *)(VRAM_CACHED + VTEST_OFS);
volatile int g_exit = 0;
volatile unsigned g_sink;
int g_keep_clocks = 0;
int g_done = 0;
unsigned g_loop_us[3];
float g_cpu_mhz = 333.0f;
int g_kern_copy_ok, g_kern_set_ok;
unsigned g_kern_copy_ret, g_kern_set_ret;
unsigned g_free_total, g_free_max;

/* ------------------------------------------------------------------ HOME button */
static int on_exit_request(int a, int b, void *c)
{
	(void)a; (void)b; (void)c;
	g_exit = 1;
	sceKernelExitGame();
	return 0;
}

static int exit_callback_thread(SceSize args, void *argp)
{
	(void)args; (void)argp;
	sceKernelRegisterExitCallback(sceKernelCreateCallback("exit_cb", on_exit_request, NULL));
	sceKernelSleepThreadCB();
	return 0;
}

/* ------------------------------------------------------------------ run */

/* The Kernel_Library stubs (kstubs.S) are hand-made: check them once on a
 * small buffer before trusting any table row that uses them. */
static void probe_kernel_library(void)
{
	unsigned *a = (unsigned *)ram_a, *b = (unsigned *)ram_b;
	unsigned i;
	void *ret;

	for (i = 0; i < 64; ++i) { a[i] = i * 2654435761u; b[i] = 0; }
	ret = sceKernelMemcpy(b, a, 256);
	g_kern_copy_ret = (unsigned)ret;
	g_kern_copy_ok = (ret == (void *)b) && memcmp(a, b, 256) == 0;

	ret = sceKernelMemset(b, 0x3C, 256);
	g_kern_set_ret = (unsigned)ret;
	g_kern_set_ok = (ret == (void *)b);
	for (i = 0; i < 64; ++i) if (b[i] != 0x3C3C3C3Cu) g_kern_set_ok = 0;
}

static void clear_results(void)
{
	memset(copy_results, 0, sizeof(copy_results));
	memset(read_results, 0, sizeof(read_results));
	memset(latency_results, 0, sizeof(latency_results));
	memset(contention, 0, sizeof(contention));
	memset(cpu_alone, 0, sizeof(cpu_alone));
}

static void run_all(void)
{
	clear_results();
	g_done = 0;
	pspDebugScreenClear();

	/* Under ARK this request is ignored (clock calls are stubbed), so the
	 * real clock is always taken from the timing loop, never assumed. */
	if (!g_keep_clocks) scePowerSetClockFrequency(333, 333, 166);
	g_loop_us[0] = cpu_loop_us();
	g_loop_us[1] = g_loop_us[2] = 0;
	g_cpu_mhz = g_loop_us[0] ? 1.0e7f / (float)g_loop_us[0] : 0.0f;   /* 2M iterations x 5 cycles */
	probe_kernel_library();

	run_copy_tests();
	g_loop_us[1] = cpu_loop_us();
	if (!g_exit) run_read_tests();
	if (!g_exit) run_latency_tests();
	if (!g_exit) run_contention_tests();
	g_loop_us[2] = cpu_loop_us();

	if (g_exit) return;
	report_status(report_page(), "writing log...");
	report_write_log();
	g_done = 1;
	report_status(0, "done - log appended to membench_log.txt");
}

static int allocate_buffers(void)
{
	ram_a = (unsigned char *)memalign(64, RAM_BUF_SIZE);
	ram_b = (unsigned char *)memalign(64, RAM_BUF_SIZE);
	mesh_geo = (unsigned char *)memalign(64, 128 * KB);
	mesh_fill = (unsigned char *)memalign(64, 128 * KB);
	g_free_total = sceKernelTotalFreeMemSize();
	g_free_max = sceKernelMaxFreeMemSize();
	return ram_a && ram_b && mesh_geo && mesh_fill;
}

static void init_display(void)
{
	gpu_init();
	sceDisplayWaitVblankStart();
	sceGuDisplay(GU_TRUE);
	sceDisplaySetMode(0, SCR_W, SCR_H);
	pspDebugScreenInitEx((void *)(VRAM_UNCACHED + TEXT_FB_OFS), PSP_DISPLAY_PIXEL_FORMAT_8888, 0);
	sceDisplaySetFrameBuf((void *)(VRAM_UNCACHED + TEXT_FB_OFS), BUF_W, PSP_DISPLAY_PIXEL_FORMAT_8888,
		PSP_DISPLAY_SETBUF_NEXTFRAME);
}

#ifdef MEMBENCH_SMOKE
/* Emulator smoke build: no buttons, so save one screenshot of every page. */
static void screenshot_all_pages(void)
{
	int p;
	for (p = 0; p < NPAGES; ++p) {
		report_show_page(p);
		report_save_screenshot();
	}
	report_show_page(0);
}
#endif

/* Results screen: L/R pages, SELECT screenshot, START rerun. */
static void results_loop(void)
{
	SceCtrlData pad;
	unsigned held = 0;
	while (!g_exit) {
		unsigned pressed;
		sceCtrlReadBufferPositive(&pad, 1);
		pressed = pad.Buttons & ~held;
		held = pad.Buttons;
		if (pressed & PSP_CTRL_START) { run_all(); continue; }
		if (pressed & PSP_CTRL_RTRIGGER) report_show_page((report_page() + 1) % NPAGES);
		if (pressed & PSP_CTRL_LTRIGGER) report_show_page((report_page() + NPAGES - 1) % NPAGES);
		if ((pressed & PSP_CTRL_SELECT) && g_done) report_save_screenshot();
		sceDisplayWaitVblankStart();
	}
}

/* Everything runs in this thread, created with PSP_THREAD_ATTR_VFPU: a
 * thread without it must not execute VFPU instructions (kernels.c). */
static int bench_thread(SceSize args, void *argp)
{
	SceCtrlData pad;
	(void)args; (void)argp;

	int buffers_ok = allocate_buffers();
	init_display();

	sceCtrlSetSamplingCycle(0);
	sceCtrlSetSamplingMode(PSP_CTRL_MODE_DIGITAL);
	sceCtrlReadBufferPositive(&pad, 1);
	if (pad.Buttons & PSP_CTRL_RTRIGGER) g_keep_clocks = 1;

	if (!buffers_ok) {
		pspDebugScreenPrintf("out of memory (need 8.3 MB of heap)\n");
		while (!g_exit) sceDisplayWaitVblankStart();
		return 0;
	}

	gpu_build_loads();
	run_all();
#ifdef MEMBENCH_SMOKE
	if (g_done) screenshot_all_pages();
#endif
	results_loop();
	return 0;
}

int main(void)
{
	SceUID th = sceKernelCreateThread("exit_cb", exit_callback_thread, 0x11, 0xFA0, 0, 0);
	if (th >= 0) sceKernelStartThread(th, 0, 0);

	th = sceKernelCreateThread("membench", bench_thread, 0x18, 256 * 1024,
		PSP_THREAD_ATTR_USER | PSP_THREAD_ATTR_VFPU, NULL);
	if (th < 0) {
		pspDebugScreenInit();
		pspDebugScreenPrintf("sceKernelCreateThread failed %08X\n", (unsigned)th);
		while (!g_exit) sceDisplayWaitVblankStart();
	} else {
		sceKernelStartThread(th, 0, NULL);
		sceKernelWaitThreadEnd(th, NULL);
	}
	sceKernelExitGame();
	return 0;
}
