/*
 * MSBENCH - what Memory Stick I/O really costs on a PSP.
 *
 * It measures opens, sequential and random reads, seeks, stdio buffering, async overlap,
 * contention with the GE and the CPU, and writes, each several times, and prints a table
 * and appends a log. Results from a real PSP and the method are in README.md / RESULTS.md.
 * PPSSPP can tell whether this runs; its times are the host disk's and mean nothing here.
 *
 * Start reading at msbench.h (map of the files) and rows.c (the list of tests).
 *
 * Buttons on the results screen:
 *   L / R     switch page          SELECT   save a screenshot (shotNNN.bmp next to the EBOOT)
 *   START     run everything again TRIANGLE twice: delete the test data
 *   R held at launch: never change the CPU clock (for overclock runs)
 */
#include <pspkernel.h>
#include <pspctrl.h>
#include <pspdisplay.h>
#include <pspdebug.h>
#include <psppower.h>
#include <malloc.h>
#include <stdio.h>
#include <string.h>
#include "msbench.h"

PSP_MODULE_INFO("MSBENCH", 0, 1, 0);
PSP_MAIN_THREAD_ATTR(THREAD_ATTR_USER);
PSP_MAIN_THREAD_PRIORITY(0x20);      /* the async tests compare other priorities against this one */
PSP_HEAP_SIZE_KB(12288);             /* a fixed heap; -1 ("all but 1 KB") left stdio broken on hardware */

volatile int g_exit_requested = 0;
unsigned char *g_io_buf;
unsigned char *g_stdio_buf;
unsigned int g_cpu_loop_us = 0;
int g_keep_clocks = 0;

/* ------------------------------------------------------------------ HOME button */

static int exit_callback(int arg1, int arg2, void *common)
{
	g_exit_requested = 1;
	sceKernelExitGame();
	return 0;
}

static int callback_thread(SceSize args, void *argp)
{
	int id = sceKernelCreateCallback("exit_cb", exit_callback, NULL);
	sceKernelRegisterExitCallback(id);
	sceKernelSleepThreadCB();
	return 0;
}

static void install_exit_callback(void)
{
	int thread = sceKernelCreateThread("cb_thread", callback_thread, 0x11, 0xFA0, 0, 0);
	if (thread >= 0)
		sceKernelStartThread(thread, 0, 0);
}

/* ------------------------------------------------------------------ one full run */

static void clear_results(void)
{
	int i;
	for (i = 0; i < g_row_count; ++i) {
		Row *row = &g_rows[i];
		row->ops = 0;
		row->bytes = 0;
		row->first_us = 0;
		row->runs_done = 0;
		row->err = 0;
		row->bad = 0;
		row->extra[0] = 0;
		memset(row->us, 0, sizeof(row->us));
	}
	g_probe_window = -1;
	g_data_created = 0;
	g_data_create_err = 0;
}

/* Returns 0 when the data set is ready, or the error that stopped its creation. */
static int ensure_test_data(void)
{
	if (test_data_ready())
		return 0;
	screen_status(0, "creating test data (~40 MiB, about 30 s)...");
	g_data_created = 1;
	g_data_create_err = create_test_data();
	query_card();                          /* free space changed */
	return g_data_create_err;
}

static void run_all(void)
{
	unsigned int t0 = now_us();
	int i;

	clear_results();
	if (!g_keep_clocks)
		scePowerSetClockFrequency(333, 333, 166);   /* stock clock; ARK may lock it, the loop below shows the truth */
	g_cpu_loop_us = measure_cpu_loop_us();
	query_card();

	if (ensure_test_data() < 0) {
		read_ark_settings();
		write_log();
		screen_status(0, "DATA CREATE FAILED 0x%08X - log %s", (unsigned)g_data_create_err,
		              g_log_result == 1 ? "written" : "NOT written");
		return;
	}

	for (i = 0; i < g_row_count && !g_exit_requested; ++i) {
		Row *row = &g_rows[i];
		screen_status(row->page, "running %s (%d/%d) %s ...", row->id, i + 1, g_row_count, row->desc);
		row->run(row);
	}
	g_total_ms = (now_us() - t0) / 1000;
	read_ark_settings();
	write_log();
	screen_status(g_page, "done in %u s, log %s", g_total_ms / 1000,
	              g_log_result == 1 ? "written: msbench_log.txt" : "NOT written");
}

/* ------------------------------------------------------------------ results screen */

static void screenshot_current_page(void)
{
	int result = save_screenshot();
	if (result >= 0)
		screen_status(g_page, "saved shot%03d.bmp (page %d)", result, g_page + 1);
	else
		screen_status(g_page, "screenshot FAILED 0x%08X", (unsigned)result);
}

#ifdef MSBENCH_SELFTEST
/*
 * Emulator smoke test of the paths a button would take: screenshot both pages, then
 * delete the data set, and append one line to the log. Never copy this build to a PSP.
 */
static void self_test(void)
{
	int shot1, shot2;
	FILE *f;
	g_page = 0;
	pspDebugScreenClear();
	screen_draw(screen_last_status());
	shot1 = save_screenshot();
	g_page = 1;
	pspDebugScreenClear();
	screen_draw(screen_last_status());
	shot2 = save_screenshot();
	delete_test_data();
	f = fopen(g_log_path, "a");
	if (f) {
		fprintf(f, "selftest shots=%d,%d delete files=%d dirs=%d errs=%d safety_trips=%d data_ready_after=%d\n\n",
		        shot1, shot2, g_deleted_files, g_deleted_dirs, g_delete_errors, g_path_refusals, test_data_ready());
		fclose(f);
	}
	screen_status(g_page, "SELFTEST: shots %d,%d; deleted %d files %d dirs, errors %d",
	              shot1, shot2, g_deleted_files, g_deleted_dirs, g_delete_errors);
}
#endif

static void results_screen_loop(void)
{
	const char *delete_prompt = "TRIANGLE again = delete test data, other = cancel";
	SceCtrlData pad;
	unsigned int previous = 0;
	int delete_armed = 0;

	while (!g_exit_requested) {
		unsigned int pressed;
		sceCtrlReadBufferPositive(&pad, 1);
		pressed = pad.Buttons & ~previous;       /* only buttons that went down this frame */
		previous = pad.Buttons;

		if (pressed & (PSP_CTRL_LTRIGGER | PSP_CTRL_RTRIGGER)) {
			g_page = (g_page + 1) % PAGE_COUNT;
			pspDebugScreenClear();
			screen_draw(delete_armed ? delete_prompt : screen_last_status());
		} else if (pressed & PSP_CTRL_SELECT) {
			delete_armed = 0;
			screenshot_current_page();
		} else if (pressed & PSP_CTRL_START) {
			delete_armed = 0;
			run_all();
		} else if (pressed & PSP_CTRL_TRIANGLE) {
			if (!delete_armed) {
				delete_armed = 1;                /* two presses, so one stray press deletes nothing */
				screen_draw(delete_prompt);
			} else {
				delete_armed = 0;
				delete_test_data();
				screen_status(g_page, "deleted %d files %d dirs, errors %d",
				              g_deleted_files, g_deleted_dirs, g_delete_errors);
			}
		} else if (pressed && delete_armed) {
			delete_armed = 0;
			screen_draw("delete cancelled");
		}
		if (pressed)
			scePowerTick(PSP_POWER_TICK_ALL);
		sceDisplayWaitVblankStart();
	}
}

/* ------------------------------------------------------------------ start-up */

static void wait_for_home(void)
{
	while (!g_exit_requested)
		sceKernelDelayThread(100000);
}

int main(int argc, char **argv)
{
	SceCtrlData pad;

	install_exit_callback();
	paths_init(argc > 0 ? argv[0] : NULL);
	g_io_buf = (unsigned char *)memalign(64, IO_BUFFER_SIZE + 64);   /* +64: room for the odd-address test */
	g_stdio_buf = (unsigned char *)memalign(64, STDIO_BUFFER_MAX);
	screen_init();
	snprintf(g_ark_mscache, sizeof(g_ark_mscache), "mscache ?");

	sceCtrlSetSamplingCycle(0);
	sceCtrlSetSamplingMode(PSP_CTRL_MODE_DIGITAL);
	sceCtrlReadBufferPositive(&pad, 1);
	g_keep_clocks = (pad.Buttons & PSP_CTRL_RTRIGGER) != 0;

	if (!g_io_buf || !g_stdio_buf) {
		screen_line(COLOR_RED, "out of memory");
		wait_for_home();
		return 0;
	}
	if (!g_paths_ok) {
		screen_line(COLOR_RED, "MSBENCH: unexpected launch path, nothing written:");
		screen_line(COLOR_RED, "%.58s", g_argv0);
		screen_line(COLOR_WHITE, "Copy EBOOT.PBP to ms0:/PSP/GAME/MSBENCH/. HOME = quit");
		wait_for_home();
		return 0;
	}

	run_all();
#ifdef MSBENCH_SELFTEST
	self_test();
#endif
	results_screen_loop();
	sceKernelExitGame();
	return 0;
}
