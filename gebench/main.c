/*
 * GEBENCH: PSP Graphics Engine (GE) benchmark. Boot, buttons and the menu loop.
 *
 * Goal: measure on REAL hardware how many triangles per second the GE draws, to check
 * Sony's figures (2003: "T&L max 33M polygons/s"; Hot Chips 16, 2004: "Geometry 35M
 * Polygons/sec, Rendering Setup 35M Polygons/sec @166MHz"), and what GE features cost.
 * See gebench.h for the file map and README.md for every test.
 *
 * Hold at boot (until the screen appears):
 *   (nothing)  the main throughput table (~2.5 min)
 *   R          keep the clocks: never change the CPU/bus clock (overclock runs)
 *   L          GE-load sampler validation only (~10 s)
 *   DOWN       GE cost model only (~1 min)
 *   UP         big scenes only (~1 min)
 *   RIGHT      texture formats only (~1 min); R + RIGHT also keeps the clocks
 *   LEFT       port geometry only (~1.5 min); R + LEFT also keeps the clocks
 *   CROSS      vertex formats only (~1 min); R + CROSS also keeps the clocks
 *   TRIANGLE   offload: CPU vs VFPU vs GE only (~1 min); R + TRIANGLE also keeps the clocks
 * On a results screen:
 *   START      run the main table again       SQUARE  view test B's picture
 *   TRIANGLE   sampler validation             DOWN    GE cost model
 *   UP         big scenes                     RIGHT   texture formats
 *   LEFT       port geometry                  L / R   next page (port geometry, vertex formats, offload)
 *   CROSS      vertex formats                 L + TRIANGLE  offload (hold L, press TRIANGLE)
 *   CIRCLE     back to the main table         SELECT  screenshot (shotNNN.bmp)
 *   HOME       quit
 *
 * Smoke builds for the PPSSPP emulator (no buttons needed):
 *   make EXTRA_CFLAGS=-DGEBENCH_AUTO_VALIDATE   sampler validation + a screenshot at boot
 *   make EXTRA_CFLAGS=-DGEBENCH_AUTO_COST       cost model at boot
 *   make EXTRA_CFLAGS=-DGEBENCH_AUTO_BIG        big scenes + a screenshot at boot
 *   make EXTRA_CFLAGS=-DGEBENCH_AUTO_TEX        texture formats + a screenshot at boot
 *   make EXTRA_CFLAGS=-DGEBENCH_AUTO_GEOM       port geometry + a screenshot at boot
 *   make EXTRA_CFLAGS=-DGEBENCH_AUTO_VTX        vertex formats + screenshots of both pages at boot
 *   make EXTRA_CFLAGS=-DGEBENCH_AUTO_OFFLOAD    offload + screenshots of both pages at boot
 */
#include <pspkernel.h>
#include <pspdisplay.h>
#include <pspdebug.h>
#include <pspctrl.h>
#include <pspgu.h>
#include <malloc.h>
#include "gebench.h"

PSP_MODULE_INFO("GEBENCH", 0, 1, 0);
PSP_MAIN_THREAD_ATTR(THREAD_ATTR_USER | THREAD_ATTR_VFPU);
PSP_HEAP_SIZE_KB(8192);

volatile int g_exit = 0;

/* ------------------------------------------------------------------ HOME menu exit */

static int exit_callback(int arg1, int arg2, void *common)
{
	(void)arg1; (void)arg2; (void)common;
	g_exit = 1;
	sceKernelExitGame();
	return 0;
}

static int callback_thread(SceSize args, void *argp)
{
	(void)args; (void)argp;
	int cbid = sceKernelCreateCallback("exit_cb", exit_callback, NULL);
	sceKernelRegisterExitCallback(cbid);
	sceKernelSleepThreadCB();
	return 0;
}

static void setup_exit_callback(void)
{
	int th = sceKernelCreateThread("cb_thread", callback_thread, 0x11, 0xFA0, 0, 0);
	if (th >= 0) sceKernelStartThread(th, 0, 0);
}

/* ------------------------------------------------------------------ boot */

/* GE buffers, display on, and the debug text screen in its own 8888 buffer. */
static void init_display(void)
{
	sceGuInit();
	sceGuStart(GU_DIRECT, g_setup_list);
	sceGuDrawBuffer(GU_PSM_5650, (void *)RENDER_FB_OFS, BUF_W);
	sceGuDispBuffer(SCR_W, SCR_H, (void *)TEXT_FB_OFS, BUF_W);
	sceGuDepthBuffer((void *)DEPTH_OFS, BUF_W);
	sceGuFinish();
	sceGuSync(0, 0);
	sceDisplayWaitVblankStart();
	sceGuDisplay(GU_TRUE);

	sceDisplaySetMode(0, SCR_W, SCR_H);
	pspDebugScreenInitEx((void *)(VRAM_UNCACHED + TEXT_FB_OFS), PSP_DISPLAY_PIXEL_FORMAT_8888, 0);
	show_text_screen();
}

static void run_and_show_validation(void)
{
	run_validation();
	print_validation();
	write_validation_log();
}

static void run_and_show_cost_model(void)
{
	run_cost_model();
	print_cost_model();
	write_cost_log();
}

static void run_and_show_big_scenes(void)
{
	run_big_scenes();
	print_big_scenes(g_num_big_tests, "done");
	write_big_log();
}

static void run_and_show_tex_formats(void)
{
	run_tex_formats();
	print_tex_formats(g_num_tex_tests, "done");
	write_tex_log();
}

/* The page of the port-geometry screen on show, or -1 when another screen is on show. */
static int s_port_page = -1;

static void run_and_show_port_geometry(void)
{
	run_port_geometry();
	s_port_page = 0;
	print_port_geometry(g_num_port_tests, "done", s_port_page);
	write_port_log();
}

/* The page of the vertex-format screen on show, or -1 when another screen is on show. */
static int s_vtx_page = -1;

static void run_and_show_vtx_formats(void)
{
	run_vtx_formats();
	s_vtx_page = 0;
	show_vtx_page(s_vtx_page);
	write_vtx_log();
}

/* L or R on the vertex-format screen: the next page (the last one is the precision picture). */
static void turn_vtx_page(void)
{
	s_vtx_page = (s_vtx_page + 1) % vtx_pages();
	show_vtx_page(s_vtx_page);
}

/* The page of the offload screen on show, or -1 when another screen is on show. */
static int s_off_page = -1;

static void run_and_show_offload(void)
{
	run_offload();
	s_off_page = 0;
	print_offload(g_num_off_tests, "done", s_off_page);
	write_off_log();
}

/* L or R on the offload screen: the other page. */
static void turn_off_page(void)
{
	s_off_page = (s_off_page + 1) % 2;
	print_offload(g_num_off_tests, "done", s_off_page);
}

/* L or R on the port-geometry screen: the other page. */
static void turn_port_page(void)
{
	const int pages = (g_num_port_tests + PORT_ROWS_PER_PAGE - 1) / PORT_ROWS_PER_PAGE;
	s_port_page = (s_port_page + 1) % pages;
	print_port_geometry(g_num_port_tests, "done", s_port_page);
}

int main(void)
{
	SceCtrlData pad;
	unsigned int old = 0;

	setup_exit_callback();

	g_ram_mesh = (unsigned char *)memalign(64, VRAM_END - MESH_OFS);
	g_ram_big_texture = (unsigned char *)memalign(64, 65536);

	init_display();
	make_small_texture();
	make_big_texture();

	sceCtrlSetSamplingCycle(0);
	sceCtrlSetSamplingMode(PSP_CTRL_MODE_DIGITAL);
	sceCtrlReadBufferPositive(&pad, 1);
	if (pad.Buttons & PSP_CTRL_RTRIGGER) g_keep_clocks = 1;

	if (!g_ram_mesh) {
		pspDebugScreenPrintf("out of memory\n");
		sceKernelSleepThread();
	}

	set_clock(0);
	g_boot_loop_us = cpu_loop_us();
#ifdef GEBENCH_AUTO_COST
	pad.Buttons |= PSP_CTRL_DOWN;
#endif
#ifdef GEBENCH_AUTO_VALIDATE
	pad.Buttons |= PSP_CTRL_LTRIGGER;
#endif
#ifdef GEBENCH_AUTO_BIG
	pad.Buttons |= PSP_CTRL_UP;
#endif
#ifdef GEBENCH_AUTO_TEX
	pad.Buttons |= PSP_CTRL_RIGHT;
#endif
#ifdef GEBENCH_AUTO_GEOM
	pad.Buttons |= PSP_CTRL_LEFT;
#endif
#ifdef GEBENCH_AUTO_VTX
	pad.Buttons |= PSP_CTRL_CROSS;
#endif
#ifdef GEBENCH_AUTO_OFFLOAD
	pad.Buttons |= PSP_CTRL_TRIANGLE;
#endif
	if (pad.Buttons & PSP_CTRL_TRIANGLE) {   /* first, so that L + TRIANGLE also starts it, as on a results screen */
		run_and_show_offload();
#ifdef GEBENCH_AUTO_OFFLOAD
		screenshot_text_screen();    /* page 1 */
		turn_off_page();             /* page 2 */
		screenshot_text_screen();
#endif
	} else if (pad.Buttons & PSP_CTRL_DOWN) {
		run_and_show_cost_model();
	} else if (pad.Buttons & PSP_CTRL_LTRIGGER) {
		run_and_show_validation();   /* skips the 2.5 min main table */
#ifdef GEBENCH_AUTO_VALIDATE
		screenshot_text_screen();    /* exercises the BMP writer in the emulator */
#endif
	} else if (pad.Buttons & PSP_CTRL_UP) {
		run_and_show_big_scenes();
#ifdef GEBENCH_AUTO_BIG
		screenshot_text_screen();
#endif
	} else if (pad.Buttons & PSP_CTRL_RIGHT) {
		run_and_show_tex_formats();
#ifdef GEBENCH_AUTO_TEX
		screenshot_text_screen();
#endif
	} else if (pad.Buttons & PSP_CTRL_LEFT) {
		run_and_show_port_geometry();
#ifdef GEBENCH_AUTO_GEOM
		screenshot_text_screen();
#endif
	} else if (pad.Buttons & PSP_CTRL_CROSS) {
		run_and_show_vtx_formats();
#ifdef GEBENCH_AUTO_VTX
		screenshot_text_screen();    /* the table */
		turn_vtx_page();             /* the precision page */
		screenshot_text_screen();
#endif
	} else {
		run_throughput();
	}

	while (!g_exit) {
		unsigned int pressed;
		int was_precision_page;
		sceCtrlReadBufferPositive(&pad, 1);
		pressed = pad.Buttons & ~old;
		was_precision_page = s_vtx_page == vtx_pages() - 1;   /* its picture fills most of the text screen */
		if (pressed & (PSP_CTRL_START | PSP_CTRL_SQUARE | PSP_CTRL_TRIANGLE | PSP_CTRL_DOWN | PSP_CTRL_CIRCLE |
			PSP_CTRL_UP | PSP_CTRL_RIGHT | PSP_CTRL_CROSS))
			s_port_page = -1;   /* another screen comes up */
		if (pressed & (PSP_CTRL_START | PSP_CTRL_SQUARE | PSP_CTRL_TRIANGLE | PSP_CTRL_DOWN | PSP_CTRL_CIRCLE |
			PSP_CTRL_UP | PSP_CTRL_RIGHT | PSP_CTRL_LEFT))
			s_vtx_page = -1;
		if (pressed & (PSP_CTRL_START | PSP_CTRL_SQUARE | PSP_CTRL_TRIANGLE | PSP_CTRL_DOWN | PSP_CTRL_CIRCLE |
			PSP_CTRL_UP | PSP_CTRL_RIGHT | PSP_CTRL_LEFT | PSP_CTRL_CROSS))
			s_off_page = -1;
		if (pressed & PSP_CTRL_START)
			run_throughput();
		if (pressed & PSP_CTRL_SQUARE) {
			view_test_b();
			if (was_precision_page) pspDebugScreenClear();
			print_main_table(g_num_tests, "done");
		}
		if (pressed & PSP_CTRL_TRIANGLE) {   /* L held: offload, otherwise the sampler validation */
			if (pad.Buttons & PSP_CTRL_LTRIGGER) run_and_show_offload();
			else run_and_show_validation();
		}
		if (pressed & PSP_CTRL_SELECT)
			screenshot_text_screen();
		if (pressed & PSP_CTRL_DOWN)
			run_and_show_cost_model();
		if (pressed & PSP_CTRL_CIRCLE) {
			pspDebugScreenClear();
			print_main_table(g_num_tests, "done");
		}
		if (pressed & PSP_CTRL_UP)
			run_and_show_big_scenes();
		if (pressed & PSP_CTRL_RIGHT)
			run_and_show_tex_formats();
		if (pressed & PSP_CTRL_LEFT)
			run_and_show_port_geometry();
		if (pressed & PSP_CTRL_CROSS)
			run_and_show_vtx_formats();
		if ((pressed & (PSP_CTRL_LTRIGGER | PSP_CTRL_RTRIGGER)) && s_port_page >= 0)
			turn_port_page();
		if ((pressed & (PSP_CTRL_LTRIGGER | PSP_CTRL_RTRIGGER)) && s_vtx_page >= 0)
			turn_vtx_page();
		if ((pressed & (PSP_CTRL_LTRIGGER | PSP_CTRL_RTRIGGER)) && s_off_page >= 0 && !(pressed & PSP_CTRL_TRIANGLE))
			turn_off_page();   /* not when L and TRIANGLE came in the same frame: the new results start on page 1 */
		old = pad.Buttons;
		sceDisplayWaitVblankStart();
	}
	sceKernelExitGame();
	return 0;
}
