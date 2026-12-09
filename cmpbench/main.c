/*
 * CMPBENCH - decompression on a real PSP: is it worth keeping data compressed in RAM?
 *
 * Start reading at cmpbench.h (map of the files). PPSSPP can tell whether this runs; its times are
 * the host's and mean nothing here.
 *
 * Launch:   nothing held = 333/333/166   SQUARE = 222/222/111   TRIANGLE = 333/166/166 (CPU 166, PLL 333)
 *           R = keep the clock as it is (for ARK's "443" profile)
 * Files next to the EBOOT (all optional, all empty):
 *   me_on.txt    allow T5 (Media Engine, kernel mode through ARK's kubridge; read README "Safety")
 *   sys_on.txt   allow the firmware/ARK decompressors in T1 (kernel-mode code through ARK)
 *   no_stick.txt skip T6 (no files are written to data/)
 * Buttons on the results pages: L/R page, SELECT screenshot, START run again, TRIANGLE twice = delete
 * the T6 files, HOME = quit. Every page is saved as a screenshot at the end of a run by itself.
 */
#include <pspkernel.h>
#include <pspctrl.h>
#include <pspdisplay.h>
#include <psppower.h>
#include <malloc.h>
#include <stdio.h>
#include <string.h>
#include "cmpbench.h"
#include "me_boot.h"
#include <kubridge.h>

PSP_MODULE_INFO("CMPBENCH", 0, 1, 0);
PSP_MAIN_THREAD_ATTR(THREAD_ATTR_USER);
PSP_MAIN_THREAD_PRIORITY(0x20);
PSP_HEAP_SIZE_KB(16384);             /* fixed (MEBENCH/MEMBENCH ran 16 MB on a PSP-1000 too) */

volatile int g_exit_requested = 0;
int g_me_on = 0, g_stick_on = 1, g_clock_mode = 0, g_is_emulator = 0;
double g_mhz_start = 0, g_mhz_end = 0;
uint8_t *g_work_a, *g_work_b;
extern char g_me_status[96];
extern int g_stick_created;
void stick_delete_files(void);

static int exit_cb(int a, int b, void *c)
{
	(void)a; (void)b; (void)c;
	g_exit_requested = 1;
	if (me_boot_running()) me_boot_stop(20);
	sceKernelExitGame();
	return 0;
}
static int cb_thread(SceSize a, void *p)
{
	(void)a; (void)p;
	sceKernelRegisterExitCallback(sceKernelCreateCallback("exit_cb", exit_cb, NULL));
	sceKernelSleepThreadCB();
	return 0;
}

/* ------------------------------------------------------------------ T1 pages from the results */
static void cell_text(char *out, int w, int c, int d, int what)
{
	const Cell *x = &g_cell[c][d];
	if (x->csize == -100) { snprintf(out, 8, "%*s", w, "off"); return; }
	if (x->bad) { snprintf(out, 8, "%*s", w, "BAD"); return; }
	if (x->csize <= 0) { snprintf(out, 8, "%*s", w, x->csize ? "ERR" : "-"); return; }
	double v = what == 0 ? mbps(DATA_BYTES, x->d_us) : what == 1 ? 100.0 * x->csize / DATA_BYTES : mbps(DATA_BYTES, x->c_us);
	if (what == 1) snprintf(out, 8, "%*.0f", w, v);
	else if (v < 10) snprintf(out, 8, "%*.2f", w, v);
	else snprintf(out, 8, "%*.1f", w, v);
}

static void matrix_page(int page, const char *title, const int *cols, int ncol, int w, int what)
{
	char line[96], cellt[8];
	page_begin(page, title);
	int n = snprintf(line, sizeof line, "%-5s", "data");
	for (int i = 0; i < ncol; i++) n += snprintf(line + n, sizeof line - n, " %*.*s", w - 1, w - 1, g_codecs[cols[i]].id);
	page_line(COLOR_LIGHT, "%s", line);
	for (int d = 0; d < D_COUNT; d++) {
		n = snprintf(line, sizeof line, "%-5s", g_data[d].id);
		int red = 0;
		for (int i = 0; i < ncol; i++) {
			cell_text(cellt, w, cols[i], d, what);
			if (g_cell[cols[i]][d].bad) red = 1;
			n += snprintf(line + n, sizeof line - n, "%s", cellt);
		}
		page_line(red ? COLOR_RED : COLOR_WHITE, "%s", line);
	}
	/* "all": the ten sets as one pack (sizes and times summed) */
	n = snprintf(line, sizeof line, "%-5s", "ALL");
	for (int i = 0; i < ncol; i++) {
		int c = cols[i], ok = 1;
		uint64_t cs = 0, cu = 0, du = 0;
		for (int d = 0; d < D_COUNT; d++) {
			const Cell *x = &g_cell[c][d];
			if (x->csize <= 0 || x->bad || !x->d_us) ok = 0;
			cs += x->csize > 0 ? (uint32_t)x->csize : 0;
			cu += x->c_us;
			du += x->d_us;
		}
		double v = what == 0 ? (du ? (double)D_COUNT * DATA_BYTES / du : 0) : what == 1 ? 100.0 * cs / (D_COUNT * DATA_BYTES)
		                                                                        : (cu ? (double)D_COUNT * DATA_BYTES / cu : 0);
		if (!ok) snprintf(cellt, 8, "%*s", w, "-");
		else if (what == 1) snprintf(cellt, 8, "%*.0f", w, v);
		else if (v < 10) snprintf(cellt, 8, "%*.2f", w, v);
		else snprintf(cellt, 8, "%*.1f", w, v);
		n += snprintf(line + n, sizeof line - n, "%s", cellt);
	}
	page_line(COLOR_CYAN, "%s", line);
}

void build_pages(void)
{
	static const int p0[] = { C_COPY, C_RLE, C_LZSS, C_LZSB, C_LZ4, C_LZ4HC, C_L4OWN, C_L4SPA, C_DL4 };
	static const int p1[] = { C_ZS1, C_ZS19, C_DZS, C_ZL1, C_ZL9, C_LZMA, C_KDFL, C_KLZ4 };
	static const int p2[] = { C_RLE, C_LZSS, C_LZSB, C_LZ4, C_LZ4HC, C_DL4, C_ZS1, C_ZS19, C_DZS, C_ZL9, C_LZMA };
	static const int p3[] = { C_RLE, C_LZSS, C_LZ4, C_LZ4HC, C_DL4, C_ZS1, C_ZS19, C_ZL1, C_ZL9 };
	matrix_page(0, "T1 decode MB/s, LZ family", p0, 9, 6, 0);
	page_line(COLOR_GREY, "MB/s of output, 10^6 B, cold cache, best of %d", RUNS);
	page_line(COLOR_GREY, "l4own/l4spa = LZ4HC bytes, own / SPA v0.1 decoder");
	matrix_page(1, "T1 decode MB/s, strong + firmware", p1, 8, 6, 0);
	page_line(COLOR_GREY, "zs = zstd window 64K; zl = deflate via zlib inflate");
	page_line(COLOR_GREY, "kdfl/klz4: firmware inflate / ARK LZ4, sys_on.txt only");
	matrix_page(2, "T1 compressed size, % of raw", p2, 11, 5, 1);
	page_line(COLOR_GREY, "lower is better; > 100 = the codec expands the data");
	page_line(COLOR_GREY, "zl1 (deflate 1): in the log");
	matrix_page(3, "T1 compress MB/s (input) on the PSP", p3, 9, 6, 2);
	page_line(COLOR_GREY, "one run each, cold cache");
}

/* ------------------------------------------------------------------ one run */
static void log_header(void)
{
	MeRegs r;
	me_boot_read_regs(&r);
	log_printf("=== CMPBENCH build %d ===\n", BUILD_NUM);
	log_printf("launch=%s emulator=%d clock_mode=%d (0 333/333/166, 1 222/222/111, 2 333/166/166, 3 kept) "
	           "cpu_reported=%d bus_reported=%d cpu_measured_MHz=%.1f\n", g_launch_dir, g_is_emulator, g_clock_mode,
	           scePowerGetCpuClockFrequencyInt(), scePowerGetBusClockFrequencyInt(), g_mhz_start);
	log_printf("devkit=0x%08X model=%d total_free=%u max_free=%u me_on=%d sys_on=%d stick_on=%d runs=%d data_bytes=%u\n",
	           (unsigned)sceKernelDevkitVersion(), g_is_emulator ? -1 : kuKernelGetModel(), (unsigned)sceKernelTotalFreeMemSize(),
	           (unsigned)sceKernelMaxFreeMemSize(), g_me_on, g_sys_on, g_stick_on, RUNS, DATA_BYTES);
	log_printf("battery_pct=%d ac=%d (T5 refuses the ME below 40%% without AC)\n", scePowerGetBatteryLifePercent(),
	           scePowerIsPowerOnline());
	if (r.kcall_rc == 0)
		log_printf("regs (read only): PLL BC1000FC=%08x BC100068=%08x div %08x %08x %08x reset BC10004C=%08x\n",
		           (unsigned)r.pll_fc, (unsigned)r.pll_68, (unsigned)r.div0, (unsigned)r.div1, (unsigned)r.div2,
		           (unsigned)r.reset_4c);
	else log_printf("regs: not read (kcall %d)\n", r.kcall_rc);
	log_printf("data;id;crc32;desc\n");
	for (int d = 0; d < D_COUNT; d++) log_printf("data;%s;%08x;%s\n", g_data[d].id, (unsigned)g_data[d].crc, g_data[d].desc);
}

static void run_all(void)
{
	uint32_t t0 = now_us();
	memset(g_cell, 0, sizeof g_cell);
	status("generating test data (10 x 256 KB)");
	g_mhz_start = cpu_mhz_measure();
	log_header();
	if (!g_exit_requested) t_matrix();
	log_printf("arena (allocated at start): A %p B %p C %p, max_free %u, heap in use %u\n", (void *)g_arena[0],
	           (void *)g_arena[1], (void *)g_arena[2], (unsigned)sceKernelMaxFreeMemSize(), (unsigned)mallinfo().uordblks);
	if (!g_exit_requested) t_access();
	if (!g_exit_requested) t_cache();
	if (!g_exit_requested) t_work_memory();
	if (!g_exit_requested) t_me();
	if (!g_exit_requested) t_stick();
	g_mhz_end = cpu_mhz_measure();
	log_printf("end: cpu_measured_MHz=%.1f total_s=%.1f me=%s stick_files_created=%d safety_trips=%d\n==== DONE ====\n\n",
	           g_mhz_end, (now_us() - t0) / 1e6, g_me_status, g_stick_created, g_path_refusals);
	build_pages();
	int lr = log_flush(NULL);
	/* every page to a screenshot, after all measurements */
	char st[96];
	snprintf(st, sizeof st, "run done in %.0f s, end clock %.0f MHz, log %s", (now_us() - t0) / 1e6, g_mhz_end,
	         lr > 0 ? "written" : "NOT WRITTEN");
	int shots = 0;
	for (int p = 0; p < page_count() && !g_exit_requested; p++) {
		ui_draw_page(p, st);
		if (ui_screenshot() >= 0) shots++;
	}
	snprintf(st + strlen(st), sizeof st - strlen(st), ", %d shots", shots);
	ui_draw_page(0, st);
}

/* ------------------------------------------------------------------ start-up */
int main(int argc, char **argv)
{
	SceUID th = sceKernelCreateThread("cb", cb_thread, 0x11, 0xFA0, 0, 0);
	if (th >= 0) sceKernelStartThread(th, 0, 0);
	paths_init(argc > 0 ? argv[0] : NULL);
	ui_init();

	SceCtrlData pad;
	sceCtrlSetSamplingCycle(0);
	sceCtrlSetSamplingMode(PSP_CTRL_MODE_DIGITAL);
	sceCtrlReadBufferPositive(&pad, 1);
	if (pad.Buttons & PSP_CTRL_RTRIGGER) g_clock_mode = 3;
	else if (pad.Buttons & PSP_CTRL_SQUARE) { g_clock_mode = 1; scePowerSetClockFrequency(222, 222, 111); }
	else if (pad.Buttons & PSP_CTRL_TRIANGLE) { g_clock_mode = 2; scePowerSetClockFrequency(333, 166, 166); }
	else scePowerSetClockFrequency(333, 333, 166);   /* once, before any ME work; never after (MEBENCH) */

	g_is_emulator = me_boot_is_emulator();
	g_me_on = file_exists("me_on.txt") && !g_is_emulator;
	g_sys_on = file_exists("sys_on.txt") && !g_is_emulator;
	g_stick_on = !file_exists("no_stick.txt");

	if (!g_paths_ok) {
		status("unexpected launch path: copy EBOOT.PBP to ms0:/PSP/GAME/CMPBENCH/");
		while (!g_exit_requested) sceKernelDelayThread(100000);
		return 0;
	}
	status("generating test data (10 x 256 KB)");
	/* build 4: the big buffers first, so they are the lowest in the heap (the ME's T5 buffers live there) and
	   nothing allocated later can split them; T1 keeps its compressed copies in arena A too */
	if (arena_alloc() || data_generate() || codecs_init()) {
		log_printf("=== CMPBENCH build %d: out of memory at start ===\n", BUILD_NUM);
		log_flush(NULL);
		status("OUT OF MEMORY at start - HOME to quit");
		while (!g_exit_requested) sceKernelDelayThread(100000);
		return 0;
	}
	run_all();

	int page = 0, armed = 0;
	unsigned prev = 0;
	while (!g_exit_requested) {
		sceCtrlReadBufferPositive(&pad, 1);
		unsigned pressed = pad.Buttons & ~prev;
		prev = pad.Buttons;
		if (pressed & PSP_CTRL_RTRIGGER) { page = (page + 1) % page_count(); ui_draw_page(page, ""); armed = 0; }
		else if (pressed & PSP_CTRL_LTRIGGER) { page = (page + page_count() - 1) % page_count(); ui_draw_page(page, ""); armed = 0; }
		else if (pressed & PSP_CTRL_SELECT) {
			int r = ui_screenshot();
			char st[64];
			snprintf(st, sizeof st, r >= 0 ? "saved shot%03d.bmp" : "screenshot FAILED %d", r);
			ui_draw_page(page, st);
		} else if (pressed & PSP_CTRL_START) { armed = 0; run_all(); page = 0; }
		else if (pressed & PSP_CTRL_TRIANGLE) {
			if (!armed) { armed = 1; ui_draw_page(page, "TRIANGLE again = delete data/pool_*.bin"); }
			else { armed = 0; stick_delete_files(); log_flush(NULL); ui_draw_page(page, "T6 files deleted"); }
		} else if (pressed && armed) { armed = 0; ui_draw_page(page, "delete cancelled"); }
		sceDisplayWaitVblankStart();
	}
	return 0;
}
