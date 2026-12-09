/*
 * PROFCAL - calibration of a PSP profiler on real hardware (see profcal.h).
 *
 * Run order:
 *   clock measured at boot -> C11 (clock probe alone / disturbed) -> set 333/333/166 -> C1 at 333 ->
 *   set 222/222/111 -> C1 at 222 -> set 333/333/166 -> C2 -> C3 -> C4 -> C9 -> C10 -> C5 (with C7) ->
 *   ONE write of the log -> results pages -> exit line, written.
 * Hold R while starting the program to keep the clock the PSP booted with (no clock change, no 222
 * run). Hold L to skip C5 part 2 (syscalls inside the VTimer handler).
 *
 * Under ARK, a fixed CPU clock in ARK's settings makes scePowerSetClockFrequency return 0 and change
 * nothing (PSPBench MEBENCH, POWERBENCH). Every C1 block therefore logs the clock measured by a timed
 * addu chain next to the getters, and the summary page shows 222 in yellow when it was not reached.
 *
 * User mode only. Writes: its own RAM, the text screen in VRAM, profcal_log.txt and shotNNN.bmp next
 * to the EBOOT.
 */
#include <pspkernel.h>
#include <pspdebug.h>
#include <pspctrl.h>
#include <psppower.h>
#include <pspdisplay.h>
#include <stdio.h>
#include <string.h>
#include "profcal.h"

PSP_MODULE_INFO("PROFCAL", 0, 1, 0);
PSP_MAIN_THREAD_ATTR(THREAD_ATTR_USER);
PSP_HEAP_SIZE_KB(-4096);
PSP_HEAP_THRESHOLD_SIZE_KB(4096);

char g_dir[256];
volatile int g_exit;
static volatile int g_exit_ready;
volatile uint32_t g_sink;
int g_clock_ok = 1;

static int exit_cb(int a, int b, void *c)
{
	(void)a; (void)b; (void)c;
	g_exit = 1;
	for (int i = 0; i < 50 && !g_exit_ready; i++) sceKernelDelayThread(20000);
	sceKernelExitGame();
	return 0;
}

static int callback_thread(SceSize args, void *argp)
{
	(void)args; (void)argp;
	int cb = sceKernelCreateCallback("profcal_exit", exit_cb, NULL);
	sceKernelRegisterExitCallback(cb);
	sceKernelSleepThreadCB();
	return 0;
}

static uint32_t buttons_now(void)
{
	SceCtrlData pad;
	sceCtrlPeekBufferPositive(&pad, 1);
	return pad.Buttons;
}

/* set a clock (unless kept), let it settle, measure it */
static void clock_to(C1Res *r, int want, int keep)
{
	r->want = want;
	r->set_rc = 0;
	if (!keep) {
		if (want == 333) r->set_rc = scePowerSetClockFrequency(333, 333, 166);
		else r->set_rc = scePowerSetClockFrequency(222, 222, 111);
	}
	sceKernelDelayThread(200000);
	r->mhz = cpu_mhz_measure();
	r->getter_cpu = scePowerGetCpuClockFrequencyInt();
	r->getter_bus = scePowerGetBusClockFrequencyInt();
	/* build 3: a request that returned 0 but changed nothing (ARK's fixed or "default" clock) is said out loud */
	double d = r->mhz - want;
	if (d < 0) d = -d;
	r->applied = keep || d <= want * 0.03;
	if (!r->applied) {
		g_clock_ok = 0;
		log_printf("CLOCK NOT APPLIED: asked %d MHz, scePowerSetClockFrequency rc 0x%08X, measured %.1f MHz, getters "
		           "%d/%d. The results below are at %.0f MHz. Set ARK's CPU clock to the value you want and rerun.\n",
		           want, (unsigned)r->set_rc, r->mhz, r->getter_cpu, r->getter_bus, r->mhz);
	}
}

int main(int argc, char **argv)
{
	ui_init();
	SceUID th = sceKernelCreateThread("profcal_cb", callback_thread, 0x11, 0x1000, PSP_THREAD_ATTR_USER, NULL);
	if (th >= 0) sceKernelStartThread(th, 0, NULL);
	sceCtrlSetSamplingCycle(0);
	sceCtrlSetSamplingMode(PSP_CTRL_MODE_DIGITAL);
	uint32_t held = buttons_now();
#ifdef PROFCAL_SMOKE
	held = 0;
#endif
	int keep = (held & PSP_CTRL_RTRIGGER) != 0;
	int skip_threads = (held & PSP_CTRL_LTRIGGER) != 0;

	if (argc > 0 && argv[0]) {
		strncpy(g_dir, argv[0], sizeof g_dir - 1);
		char *sl = strrchr(g_dir, '/');
		if (sl) sl[1] = 0; else g_dir[0] = 0;
	}
	if (!g_dir[0]) strcpy(g_dir, "ms0:/PSP/GAME/PROFCAL/");
	log_init(g_dir);

	ui_message(0, C_WHITE, "PROFCAL b%d - profiler calibration", BUILD_NUM);
	ui_message(1, C_GREY, "User mode only. About 2 minutes. Results pages follow.");
	ui_message(2, C_GREY, "Do not press HOME or sleep the PSP until the results pages show.");

	double boot_mhz = cpu_mhz_measure();
	log_printf("=== PROFCAL build %d ===\n", BUILD_NUM);
#ifdef PROFCAL_SMOKE
	log_printf("SMOKE BUILD (emulator only): every page is saved, then exit - numbers are NOT real\n");
#endif
	log_printf("boot clock measured %.1f MHz; getters %d/%d; fw 0x%08X; buttons held at launch 0x%08X (%s%s); "
	           "main thread priority 0x%X; free %u B, largest %u B\n", boot_mhz, scePowerGetCpuClockFrequencyInt(),
	           scePowerGetBusClockFrequencyInt(), (unsigned)sceKernelDevkitVersion(), (unsigned)held,
	           keep ? "R: clock kept, no 222 run" : "clock set by the test",
	           skip_threads ? ", L: C5 part 2 skipped" : "", (unsigned)sceKernelGetThreadCurrentPriority(),
	           (unsigned)sceKernelTotalFreeMemSize(), (unsigned)sceKernelMaxFreeMemSize());

	trk_register(0);                       /* the main thread is slot 0 of the thread tracker (C4 m, C5 part 2) */
	g_trk_cur = 0;                         /* ... and it is running */
	c11_run();

	/* C1 at 333, then at 222 */
	clock_to(&g_c1[0], 333, keep);
	c1_run(&g_c1[0]);
	if (!keep) {
		clock_to(&g_c1[1], 222, 0);
		double dd = g_c1[1].mhz - g_c1[0].mhz;
		if (dd < 0) dd = -dd;
		if (dd > g_c1[0].mhz * 0.03) c1_run(&g_c1[1]);
		else log_printf("C1 at 222 not run: the clock is the same as for C1 at 333 (%.1f vs %.1f MHz)\n",
		                g_c1[1].mhz, g_c1[0].mhz);
		C1Res back;
		memset(&back, 0, sizeof back);
		clock_to(&back, 333, 0);
		log_printf("clock back to 333: rc 0x%08X, measured %.1f MHz, getters %d/%d\n", (unsigned)back.set_rc,
		           back.mhz, back.getter_cpu, back.getter_bus);
		g_c2.mhz = g_c3.mhz = g_c4.mhz = g_c5.mhz = back.mhz;
	} else {
		log_printf("C1 at 222 not run (R held: clock kept)\n");
		g_c2.mhz = g_c3.mhz = g_c4.mhz = g_c5.mhz = g_c1[0].mhz;
	}

	c2_run();
	c3_run();
	c4_run();
	c9_run();
	c10_run();
	c5_run(skip_threads);

	progress("Writing the log...");
	int w = log_flush();
	ui_clear();
	ui_message(4, w >= 0 ? C_GREEN : C_RED, "log %s (%d)", w >= 0 ? "written" : "write FAILED", w);
	ui_results_loop();
	log_printf("exit (%s)\n\n", g_exit ? "HOME" : "X");
	log_flush();
	g_exit_ready = 1;
	sceKernelExitGame();
	return 0;
}
