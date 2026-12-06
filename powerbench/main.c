/*
 * POWERBENCH - battery drain and stability at one CPU clock per launch.
 *
 * Only numbers from a real PSP, running on its battery, count. PPSSPP is a boot / no-crash
 * smoke test: its battery readings and timings are not the console's.
 *
 * The clock is chosen by a button HELD while the program starts (as MEBENCH), once, at launch:
 *   nothing   scePowerSetClockFrequency(333, 333, 166)
 *   SQUARE    scePowerSetClockFrequency(222, 222, 111)
 *   R         do not touch the clocks: the run for ARK's "443" profile (really ~454 MHz)
 * Hold TRIANGLE together with that button (or alone, for 333) for the LONG STRESS mode.
 *
 * Normal run (about 13 minutes, the PSP on battery, START on the check screen):
 *   REF  before the clock change: every workload twice, the GE scene twice -> the references;
 *        then once more at the chosen clock
 *   P0   idle: display on, the main thread sleeping in sceDisplayWaitVblankStart
 *   P1   CPU: integer, FPU and VFPU checksum loops on the main thread
 *   P2   GE: the fill-heavy scene drawn continuously; the CPU sleeps in sceGuSync (and reads one
 *        CRC test frame every GE_CRC_EVERY frames)
 *   P3   full: P1's loops + P2's GE scene + the memory pattern test, together
 * Each phase lasts PHASE_SECONDS; the battery is sampled every SAMPLE_MS into RAM; the first
 * SETTLE_SECONDS are logged but left out of the means. The log goes to the card once at the end
 * of each phase.
 *
 * Stress mode: P3 for STRESS_SECONDS, a log line (errors + battery) every STRESS_LOG_S, one card
 * write every STRESS_FLUSH_S, so a hang or a power-off still leaves the minutes before it.
 *
 * User mode only (see powerbench.h). Writes: its own RAM, VRAM, the log file, shotNNN.bmp.
 */
#include <pspkernel.h>
#include <pspdebug.h>
#include <pspctrl.h>
#include <psppower.h>
#include <pspdisplay.h>
#include <pspgu.h>
#include <pspwlan.h>
#include <stdio.h>
#include <string.h>
#include "powerbench.h"

PSP_MODULE_INFO("POWERBENCH", 0, 1, 0);
PSP_MAIN_THREAD_ATTR(THREAD_ATTR_USER | THREAD_ATTR_VFPU);   /* the VFPU workload runs on the main thread */
PSP_HEAP_SIZE_KB(4096);                                      /* the memory test block comes from the partition */

const char *const g_phase_name[PH_COUNT] = { "REF", "P0", "P1", "P2", "P3", "STRESS" };
const char *const g_check_name[CK_COUNT] = { "int", "fpu", "vfpu", "ge", "mem" };
static const char *const g_phase_title[PH_COUNT] = {
	"reference", "P0 idle", "P1 CPU", "P2 GE", "P3 full", "STRESS full load" };

Check g_ck[CK_COUNT];
RunInfo g_run;
char g_dir[256];
volatile int g_exit;
static Sample g_samples[MAX_SAMPLES];

/* ------------------------------------------------------------------ checks */
void check_result(int ck, int phase, uint32_t v)
{
	Check *c = &g_ck[ck];
	c->repeats[phase]++;
	c->last = v;
	if (!c->have_ref) { c->ref = v; c->have_ref = 1; }
	if (c->konst && v != c->konst) c->const_miss[phase]++;
	/* integer: the host constant is exact, so it is the reference; the others: the first result */
	int bad = (ck == CK_INT && c->konst) ? v != c->konst : v != c->ref;
	if (!bad) return;
	c->errors[phase]++;
	if (c->first_fail_phase < 0) {
		c->first_fail_phase = phase;
		c->first_fail_repeat = c->repeats[phase];
		c->first_fail_value = v;
	}
}

uint32_t check_total_errors(void)
{
	uint32_t t = 0;
	for (int k = 0; k < CK_COUNT; k++)
		for (int p = 0; p < PH_COUNT; p++) t += g_ck[k].errors[p];
	return t;
}

static void log_checks(int phase)
{
	char line[256];
	int o = snprintf(line, sizeof line, "%s errors:", g_phase_name[phase]);
	for (int k = 0; k < CK_COUNT; k++)
		o += snprintf(line + o, sizeof line - o, " %s=%u/%u", g_check_name[k], (unsigned)g_ck[k].errors[phase],
		              (unsigned)g_ck[k].repeats[phase]);
	log_printf("%s (errors/repeats; ge = frames, mem = bad words/MB verified)\n", line);
	log_printf("%s const misses: int=%u fpu=%u; ge_frames_total=%u ge_short_frames=%u mem_passes=%u\n",
	           g_phase_name[phase], (unsigned)g_ck[CK_INT].const_miss[phase], (unsigned)g_ck[CK_FPU].const_miss[phase],
	           (unsigned)g_ge_frames, (unsigned)g_ge_yields, (unsigned)mem_passes());
	for (int k = 0; k < CK_COUNT; k++) {
		const Check *c = &g_ck[k];
		if (c->first_fail_phase == phase)
			log_printf("FIRST FAIL %s: %s repeat %u value 0x%08X (ref 0x%08X)\n", g_check_name[k],
			           g_phase_name[phase], (unsigned)c->first_fail_repeat, (unsigned)c->first_fail_value,
			           (unsigned)c->ref);
	}
	mem_log_first_bad();
}

/* ------------------------------------------------------------------ exit */
static int exit_cb(int a, int b, void *c)
{
	(void)a; (void)b; (void)c;
	g_exit = 1;
	sceKernelExitGame();
	return 0;
}

static int exit_thread(SceSize args, void *argp)
{
	(void)args; (void)argp;
	int cb = sceKernelCreateCallback("pb_exit", exit_cb, NULL);
	sceKernelRegisterExitCallback(cb);
	sceKernelSleepThreadCB();
	return 0;
}

/* ------------------------------------------------------------------ one unit of CPU work */
static int g_rot;

static void cpu_unit(int phase, int with_mem)
{
	switch (g_rot++ % (with_mem ? 4 : 3)) {
	case 0: check_result(CK_INT, phase, work_int()); break;
	case 1: check_result(CK_FPU, phase, work_fpu()); break;
	case 2: check_result(CK_VFPU, phase, work_vfpu()); break;
	default: mem_unit(phase); break;
	}
}

enum { LOAD_IDLE, LOAD_CPU, LOAD_GE, LOAD_FULL };

static int battery_stop_reason(const Sample *s)
{
	if (s->low > 0) return 1;
	if (s->pct >= 0 && s->pct <= 8) return 1;
	return 0;
}

/* One power phase (or the stress run). Returns 0 if it was cut short. */
static int run_phase(int phase, int load, uint32_t seconds)
{
	const int stress = phase == PH_STRESS;
	PhaseStats *ps = &g_ps[phase];
	int n = 0, ok = 1;
	uint32_t next_ms = 0, next_log_s = 0, next_flush_s = STRESS_FLUSH_S;
	Sample s;

	log_printf("--- %s: %u s, a battery sample every %u ms, the first %u s left out of the means ---\n",
	           g_phase_title[phase], (unsigned)seconds, (unsigned)SAMPLE_MS, (unsigned)SETTLE_SECONDS);
	if (stress)
		log_printf("t_s;elec;volt_mV;temp_C;pct;remain_mAh;online;mhz;err_int;err_fpu;err_vfpu;err_ge;err_mem;ge_frames;mem_passes\n");
	else
		battery_log_header();
	memset(ps, 0, sizeof *ps);
	if (load == LOAD_GE || load == LOAD_FULL) ge_start(phase);
	uint32_t t0 = now_us();
	for (;;) {
		uint32_t el_ms = (now_us() - t0) / 1000u;
		if (el_ms >= next_ms) {
			battery_read(&s, el_ms);
			s.settled = el_ms >= SETTLE_SECONDS * 1000u;
			if (n < MAX_SAMPLES) g_samples[n++] = s;
			if (!stress) battery_log_sample(&s);
			scePowerTick(PSP_POWER_TICK_ALL);          /* no backlight dimming, no auto-sleep */
			ui_run_screen(g_phase_title[phase], el_ms / 1000u, seconds, &s);
			next_ms += SAMPLE_MS;
			if (stress && el_ms / 1000u >= next_log_s) {
				/* the clock with the GE paused, so the GE thread does not steal time from the loop */
				ge_stop();
				double mhz = cpu_mhz_measure();
				ge_start(phase);
				log_printf("%u;%d;%d;%d;%d;%d;%d;%.1f;%u;%u;%u;%u;%u;%u;%u\n", (unsigned)(el_ms / 1000u),
				           s.elec == ELEC_NONE ? 0 : s.elec, s.volt, s.temp, s.pct, s.remain, s.online, mhz,
				           (unsigned)g_ck[CK_INT].errors[phase], (unsigned)g_ck[CK_FPU].errors[phase],
				           (unsigned)g_ck[CK_VFPU].errors[phase], (unsigned)g_ck[CK_GE].errors[phase],
				           (unsigned)g_ck[CK_MEM].errors[phase], (unsigned)g_ge_frames, (unsigned)mem_passes());
				if (g_run.st_rows < MAX_STRESS_ROWS) {
					int r = g_run.st_rows++;
					g_run.st[r].t_s = (uint16_t)(el_ms / 1000u);
					g_run.st[r].elec = (int16_t)(s.elec == ELEC_NONE ? 0 : s.elec);
					g_run.st[r].volt = (int16_t)(s.volt > 0 && s.volt < 32767 ? s.volt : 0);
					g_run.st[r].temp = (int8_t)(s.temp > -100 && s.temp < 127 ? s.temp : 0);
					g_run.st[r].pct = (uint8_t)(s.pct < 0 ? 0 : s.pct);
					g_run.st[r].mhz = (float)mhz;
					uint32_t e = 0;
					for (int k = 0; k < CK_COUNT; k++) e += g_ck[k].errors[phase];
					g_run.st[r].errors = e;
				}
				next_log_s += STRESS_LOG_S;
			}
			if (stress && el_ms / 1000u >= next_flush_s) {
				log_flush();                               /* once per minute, one write */
				next_flush_s += STRESS_FLUSH_S;
			}
			if (g_exit) { ok = 0; snprintf(g_run.stop_reason, sizeof g_run.stop_reason, "HOME"); break; }
			if (battery_stop_reason(&s)) {
				ok = 0;
				snprintf(g_run.stop_reason, sizeof g_run.stop_reason, "battery low (%d%%)", s.pct);
				break;
			}
#ifndef POWERBENCH_SMOKE
			if (!stress && s.online > 0) {
				ok = 0;
				snprintf(g_run.stop_reason, sizeof g_run.stop_reason, "charger connected during %s", g_phase_name[phase]);
				break;
			}
#endif
			if (el_ms >= seconds * 1000u) break;           /* the last sample is at the end of the phase */
		}
		switch (load) {
		case LOAD_CPU: cpu_unit(phase, 0); break;
		case LOAD_FULL: cpu_unit(phase, 1); break;
		default: sceDisplayWaitVblankStart(); break;   /* idle and GE: the main thread sleeps */
		}
	}
	if (load == LOAD_GE || load == LOAD_FULL) ge_stop();
	ps->aborted = !ok;
	ps->mhz_end = cpu_mhz_measure();
	battery_stats(g_samples, n, ps);
	ps->valid = ok;
	battery_log_stats(phase, ps);
	log_checks(phase);
	g_run.bat_end = s;
	return ok;
}

/* ------------------------------------------------------------------ launch */
static void log_sample_line(const char *what, const Sample *s)
{
	log_printf("%s: online=%d charging=%d low=%d pct=%d life_min=%d remain_mAh=%d full_mAh=%d volt_mV=%d temp_C=%d "
	           "elec_rc=%d elec_ptr=0x%08X elec=%d (src %c)\n", what, s->online, s->charging, s->low, s->pct,
	           s->life_min, s->remain, s->full, s->volt, s->temp, s->elec_rc, (unsigned)s->elec_ptr,
	           s->elec == ELEC_NONE ? 0 : s->elec, s->elec_src);
}

/* Each workload `times` times into PH_REF; logs the value and the ms per repeat. */
static void reference_round(const char *when, int times)
{
	for (int i = 0; i < times; i++) {
		uint32_t t0, ti, tf, tv, tg;
		uint32_t vi, vf, vv, vg;
		t0 = now_us(); vi = work_int();  ti = now_us() - t0;
		t0 = now_us(); vf = work_fpu();  tf = now_us() - t0;
		t0 = now_us(); vv = work_vfpu(); tv = now_us() - t0;
		t0 = now_us(); vg = ge_crc_once(); tg = now_us() - t0;
		check_result(CK_INT, PH_REF, vi);
		check_result(CK_FPU, PH_REF, vf);
		check_result(CK_VFPU, PH_REF, vv);
		check_result(CK_GE, PH_REF, vg);
		log_printf("REF %s #%d: int=0x%08X (%.1f ms) fpu=0x%08X (%.1f ms) vfpu=0x%08X (%.1f ms) ge_crc=0x%08X (%.1f ms)\n",
		           when, i + 1, (unsigned)vi, ti / 1000.0, (unsigned)vf, tf / 1000.0, (unsigned)vv, tv / 1000.0,
		           (unsigned)vg, tg / 1000.0);
	}
}

static uint32_t buttons_now(void)
{
	SceCtrlData pad;
	sceCtrlPeekBufferPositive(&pad, 1);
	return pad.Buttons;
}

/* The check screen before the run: START begins (not while on AC in the normal mode), X exits. */
static int wait_start(void)
{
#ifdef POWERBENCH_SMOKE
	battery_read(&g_run.bat_start, 0);
	g_run.wlan_switch = sceWlanGetSwitchState();
	return 1;
#else
	uint32_t old = 0xFFFFFFFFu;
	int frame = 0;
	for (;;) {
		Sample s;
		if ((frame++ % 30) == 0) {
			battery_read(&s, 0);
			int wlan = sceWlanGetSwitchState();
			ui_clear();
			ui_message(0, C_WHITE, "POWERBENCH b%d - %s", BUILD_NUM,
			           g_run.stress ? "LONG STRESS (full load)" : "battery and stability");
			ui_message(1, C_GREY, "clock %s | CPU measured %.1f MHz | getters %d/%d", g_run.clk_req, g_run.real_mhz,
			           g_run.getter_cpu, g_run.getter_bus);
			if (g_run.clock_warn) ui_clock_warning(2);
			ui_message(4, C_WHITE, "battery %s%%  %s mV  %s C  remain %s / %s mAh  life %s min", ui_iv(s.pct),
			           ui_iv(s.volt), ui_iv(s.temp), ui_iv(s.remain), ui_iv(s.full), ui_iv(s.life_min));
			if (s.online > 0) {
				ui_big(8, 6 * 8, 3, C_RED, "UNPLUG THE");
				ui_big(8, 9 * 8, 3, C_RED, "CHARGER");
				ui_message(13, C_RED, g_run.stress ? "On AC the stress test runs, but its current is not the battery's."
				                                  : "Current cannot be measured on AC: the run waits until you unplug.");
			} else {
				ui_big(8, 6 * 8, 3, C_GREEN, "ON BATTERY");
			}
			ui_message(15, wlan > 0 ? C_YELLOW : C_WHITE, "Wi-Fi switch: %s%s", wlan < 0 ? "unknown" : wlan ? "ON" : "off",
			           wlan > 0 ? "  <- switch Wi-Fi OFF for comparable numbers" : "");
			ui_message(16, C_YELLOW, "Brightness: set a FIXED level (same for every run); this program");
			ui_message(17, C_YELLOW, "cannot read it in user mode. Do not touch it during the run.");
			ui_message(18, C_WHITE, "No headphones / USB / UMD changes during the run.");
			ui_message(20, C_WHITE, g_run.stress ? "Run: %u minutes of full load, then the results pages."
			                                     : "Run: 4 phases x %u s (about 13 min), then the results pages.",
			           g_run.stress ? STRESS_SECONDS / 60u : (unsigned)PHASE_SECONDS);
			if (s.pct >= 0 && s.pct < 30)
				ui_message(22, C_YELLOW, "Battery below 30%%: charge it and start again for a clean run.");
			ui_message(25, (s.online > 0 && !g_run.stress) ? C_GREY : C_GREEN, "START = begin      X = exit");
			g_run.wlan_switch = wlan;
			g_run.bat_start = s;
		}
		uint32_t b = buttons_now(), pressed = b & ~old;
		old = b;
		if (pressed & PSP_CTRL_CROSS) return 0;
		if ((pressed & PSP_CTRL_START) && (g_run.stress || g_run.bat_start.online <= 0)) return 1;
		if (g_exit) return 0;
		scePowerTick(PSP_POWER_TICK_ALL);
		sceDisplayWaitVblankStart();
	}
#endif
}

static void finish(void)
{
	ge_quit();
	sceGuTerm();
	sceKernelExitGame();
}

int main(int argc, char **argv)
{
	ui_init();
	SceUID th = sceKernelCreateThread("pb_exit", exit_thread, 0x11, 0xFA0, 0, NULL);
	if (th >= 0) sceKernelStartThread(th, 0, NULL);
	sceCtrlSetSamplingCycle(0);
	sceCtrlSetSamplingMode(PSP_CTRL_MODE_DIGITAL);
	uint32_t held = buttons_now();

	if (argc > 0 && argv[0]) {
		strncpy(g_dir, argv[0], sizeof g_dir - 1);
		char *sl = strrchr(g_dir, '/');
		if (sl) sl[1] = 0; else g_dir[0] = 0;
	}
	if (!g_dir[0]) strcpy(g_dir, "ms0:/PSP/GAME/POWERBENCH/");
	log_init(g_dir);
	for (int k = 0; k < CK_COUNT; k++) g_ck[k].first_fail_phase = -1;
	g_ck[CK_INT].konst = REF_INT_CONST;
	g_ck[CK_FPU].konst = REF_FPU_CONST;

#ifdef POWERBENCH_SMOKE
	held = 0;                                  /* the smoke build runs the plain 333 run, then a short stress */
#endif
	g_run.stress = (held & PSP_CTRL_TRIANGLE) != 0;
	ui_message(0, C_WHITE, "POWERBENCH b%d: boot clock and references...", BUILD_NUM);

	/* 1. references at the boot clock, before any clock change */
	g_run.boot_mhz = cpu_mhz_measure();
	int ge_ok = ge_init();
	int mem_ok = mem_init();
	g_run.mem_bytes = mem_bytes();
	log_printf("=== POWERBENCH build %d %s ===\n", BUILD_NUM, g_run.stress ? "STRESS" : "normal");
#ifdef POWERBENCH_SMOKE
	log_printf("SMOKE BUILD (emulator only): short phases, AC ignored, a short stress after the phases - numbers are NOT real\n");
#endif
	log_printf("boot clock measured %.1f MHz (getters %d/%d)\n", g_run.boot_mhz, scePowerGetCpuClockFrequencyInt(),
	           scePowerGetBusClockFrequencyInt());
	log_printf("fw=0x%08X ge_thread=%d mem_ok=%d mem_block=%u bytes (max free %u) iters int=%u fpu=%u vfpu=%u "
	           "ge: %d sprites/frame, crc scene %d tris every %d frames\n",
	           (unsigned)sceKernelDevkitVersion(), ge_ok, mem_ok, (unsigned)mem_bytes(), (unsigned)sceKernelMaxFreeMemSize(),
	           INT_ITERS, FPU_ITERS, VFPU_ITERS, GE_FILL_SPRITES, GE_CRC_TRIS, GE_CRC_EVERY);
	log_printf("host constants: int=0x%08X fpu=0x%08X (tools/refcalc.c); vfpu: none, the first result is the reference\n",
	           (unsigned)REF_INT_CONST, (unsigned)REF_FPU_CONST);
	reference_round("boot clock", 2);

	/* 2. the clock, once */
	const char *clk = "333/333/166";
	int req = 333, rc = 0;
	if (held & PSP_CTRL_RTRIGGER) { clk = "as booted (R held)"; req = 0; }
	else if (held & PSP_CTRL_SQUARE) { clk = "222/222/111"; req = 222; rc = scePowerSetClockFrequency(222, 222, 111); }
	else rc = scePowerSetClockFrequency(333, 333, 166);
	sceKernelDelayThread(100000);
	snprintf(g_run.clk_req, sizeof g_run.clk_req, "%s", clk);
	g_run.req_mhz = req;
	g_run.set_rc = rc;
	g_run.getter_cpu = scePowerGetCpuClockFrequencyInt();
	g_run.getter_bus = scePowerGetBusClockFrequencyInt();
	g_run.real_mhz = cpu_mhz_measure();
	g_run.fw = (unsigned)sceKernelDevkitVersion();
	{
		int ref = req ? req : g_run.getter_cpu;
		double dev = ref > 0 ? (g_run.real_mhz - ref) / ref : 0.0;
		if (dev > 0.03 || dev < -0.03) g_run.clock_warn = req ? 1 : 2;
	}
	log_printf("clock request %s -> rc 0x%08X; getters %d/%d; MEASURED %.1f MHz\n", clk, (unsigned)rc, g_run.getter_cpu,
	           g_run.getter_bus, g_run.real_mhz);
	if (g_run.clock_warn == 1)
		log_printf("WARNING: CPU measured %.1f MHz, but requested %d MHz - ARK's clock setting overrides the request? "
		           "Set ARK's CPU clock to default for this run.\n", g_run.real_mhz, req);
	else if (g_run.clock_warn == 2)
		log_printf("WARNING: CPU measured %.1f MHz, but the getter says %d MHz - the clock ARK set (R held: expected "
		           "for the ARK \"443\" run)\n", g_run.real_mhz, g_run.getter_cpu);
	reference_round("run clock", 1);
	{
		Sample s;
		battery_read(&s, 0);
		log_sample_line("battery at launch", &s);
		log_printf("wlan_switch=%d; backlight: not readable in user mode (sceImposeGetParam is a kernel export) - "
		           "the owner sets a fixed brightness\n", sceWlanGetSwitchState());
	}
	log_flush();

	/* 3. the check screen */
	if (!wait_start()) {
		log_printf("exit at the check screen (X)\n");
		log_flush();
		finish();
		return 0;
	}
	ui_clear();
	log_sample_line("battery at start", &g_run.bat_start);
	log_printf("wlan_switch=%d at start; mode=%s\n", g_run.wlan_switch, g_run.stress ? "stress" : "normal");
	log_flush();

	/* 4. the run */
	if (!g_run.stress) {
		static const int loads[4] = { LOAD_IDLE, LOAD_CPU, LOAD_GE, LOAD_FULL };
		for (int p = 0; p < 4; p++) {
			int ok = run_phase(PH_P0 + p, loads[p], PHASE_SECONDS);
			log_flush();                                   /* one write per phase */
			if (!ok) break;
		}
		if (g_run.stop_reason[0] && strncmp(g_run.stop_reason, "charger", 7) == 0) g_run.no_power = 1;
	}
#ifndef POWERBENCH_SMOKE
	else
#endif
	{
		if (!g_run.stop_reason[0]) {
			run_phase(PH_STRESS, LOAD_FULL, STRESS_SECONDS);
			log_flush();
		}
	}
	g_run.end_mhz = cpu_mhz_measure();
	log_printf("==== DONE: total errors %u; clock at the end %.1f MHz; stop reason: %s; log writes %u (max %.1f ms) ====\n\n",
	           (unsigned)check_total_errors(), g_run.end_mhz, g_run.stop_reason[0] ? g_run.stop_reason : "none",
	           (unsigned)g_log_flushes, g_log_flush_us_max / 1000.0);
	log_flush();

	ui_results_loop();
	finish();
	return 0;
}
