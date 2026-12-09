/*
 * c11_env.c - C11: can the profiler's environment block trust its clock probe?
 *
 * The probe (clock.c) times two dependent addu chains against the 1 MHz timer. A profiler runs it at
 * init, when other threads may already be alive (the exit-time probe of one port read 34056 us instead
 * of about 30300 because audio and watchdog threads ran). Here: three single probes alone, then three
 * with a busy thread above main (priority 0x18, 2 ms spin / 2 ms sleep). Build 2's rule, a spread of more
 * than 1% between the three probes, missed the busy case on hardware (74 MHz read for 220, spread 0.09%).
 * Build 3 adds the windowed probe (fastest of 40 short windows) and the rule: the long probe and the
 * windowed one disagree by more than 2% -> disturbed. The windowed value is the one a profiler would keep.
 */
#include <pspkernel.h>
#include <psppower.h>
#include "profcal.h"

C11Res g_c11;
static volatile int g_stop;

static int busy(SceSize args, void *argp)
{
	(void)args; (void)argp;
	while (!g_stop) {
		spin_cycles(660000);               /* about 2 ms */
		sceKernelDelayThread(2000);
	}
	return 0;
}

static int disagree(double longp, double win)
{
	double d = longp - win;
	if (d < 0) d = -d;
	return win > 0 && d / win > 0.02;
}

static double spread_pct(const double v[3])
{
	double lo = v[0], hi = v[0];
	for (int i = 1; i < 3; i++) { if (v[i] < lo) lo = v[i]; if (v[i] > hi) hi = v[i]; }
	return hi > 0 ? (hi - lo) / hi * 100.0 : 0;
}

void c11_run(void)
{
	progress("C11: clock probe alone and with a busy thread...");
	g_c11.getter = scePowerGetCpuClockFrequencyInt();
	for (int i = 0; i < 3; i++) { g_c11.quiet[i] = cpu_mhz_measure_once(); g_c11.wq[i] = cpu_mhz_windowed(); }
	g_stop = 0;
	SceUID th = sceKernelCreateThread("profcal_busy", busy, 0x18, 0x1000, PSP_THREAD_ATTR_USER, NULL);
	if (th >= 0) {
		sceKernelStartThread(th, 0, NULL);
		for (int i = 0; i < 3; i++) { g_c11.busy[i] = cpu_mhz_measure_once(); g_c11.wb[i] = cpu_mhz_windowed(); }
		g_stop = 1;
		sceKernelWaitThreadEnd(th, NULL);
		sceKernelDeleteThread(th);
	}
	g_c11.quiet_spread_pct = spread_pct(g_c11.quiet);
	g_c11.busy_spread_pct = spread_pct(g_c11.busy);
	g_c11.busy_flagged = g_c11.busy_spread_pct > 1.0;
	g_c11.quiet_disturbed = disagree(g_c11.quiet[0], g_c11.wq[0]);
	g_c11.busy_disturbed = disagree(g_c11.busy[0], g_c11.wb[0]);
	g_c11.have = 1;
	log_printf("--- C11 clock probe ---\n");
	log_printf("C11 alone: %.1f %.1f %.1f MHz (spread %.2f%%); with a busy thread: %.1f %.1f %.1f MHz (spread %.2f%%, "
	           "%s by the 1%% rule)\n", g_c11.quiet[0], g_c11.quiet[1], g_c11.quiet[2], g_c11.quiet_spread_pct,
	           g_c11.busy[0], g_c11.busy[1], g_c11.busy[2], g_c11.busy_spread_pct,
	           g_c11.busy_flagged ? "flagged" : "NOT flagged");
	log_printf("C11 windowed (fastest of 40 windows): alone %.1f %.1f %.1f, busy %.1f %.1f %.1f MHz; getter %.0f\n",
	           g_c11.wq[0], g_c11.wq[1], g_c11.wq[2], g_c11.wb[0], g_c11.wb[1], g_c11.wb[2], g_c11.getter);
	log_printf("C11 build 3 rule (long vs windowed > 2%%): alone %s, busy %s\n",
	           g_c11.quiet_disturbed ? "DISTURBED" : "clean", g_c11.busy_disturbed ? "DISTURBED (caught)" : "clean (MISSED)");
}
