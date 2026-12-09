/*
 * exitseq.c - MEBENCH build 21 (= build 19 + the same-start eDRAM cross-checks below): one ordered, logged exit path, linked in
 *
 * The build-12 objects (main.o, me_boot.o, me_work.o, ui.o) are linked unchanged and in the same order; this object
 * comes last, so every function of build 12 keeps its address (the ME eDRAM result depends on the ME
 * code's placement - RESULTS.md "Builds 17 and 18"). It hooks three calls with the linker's --wrap:
 *   sceKernelExitGame        -> exit_sequence() below, then the real call
 *   scePowerRegisterCallback -> the real call; the slot it returns is kept, so the exit can unregister it
 *   sceIoOpen                -> the real call; the path of mebench_log.txt is kept, so the exit appends to that log
 *
 * Hardware: NONE written here. The only kernel call is me_boot_read_regs() (k_regs: the approved read-only set).
 * User-mode calls only: scePowerUnregisterCallback, sceCtrlPeekBufferPositive, sceIo*, sceKernelDelayThread.
 * The ME is already stopped and held in reset by build 12's own code before DONE; if it is somehow still running,
 * me_boot_stop() (build 12's approved stop: exit request, then W10) runs first.
 */
#include <pspkernel.h>
#include <psppower.h>
#include <pspctrl.h>
#include <string.h>
#include <stdio.h>
#include <stdarg.h>
#include <kubridge.h>
#include "me_boot.h"
#include "mebench.h"

void __real_sceKernelExitGame(void);
int __real_scePowerRegisterCallback(int slot, SceUID cbid);
SceUID __real_sceIoOpen(const char *file, int flags, SceMode mode);

static char g_xlog[300];
static volatile int g_pw_slot = -1;
static volatile int g_exit_owner;

SceUID __wrap_sceIoOpen(const char *file, int flags, SceMode mode)
{
	if (!g_xlog[0] && file && strstr(file, "mebench_log.txt") && strlen(file) < sizeof g_xlog)
		strcpy(g_xlog, file);
	return __real_sceIoOpen(file, flags, mode);
}

int __wrap_scePowerRegisterCallback(int slot, SceUID cbid)
{
	int r = __real_scePowerRegisterCallback(slot, cbid);
	if (r >= 0) g_pw_slot = slot >= 0 ? slot : r;          /* slot -1 asks for a free one: the result is its number */
	return r;
}

/* one line, written and closed before the next step: a console that switches off shows the last step it reached */
static void xsay(const char *fmt, ...)
{
	char b[256];
	va_list ap;
	va_start(ap, fmt);
	vsnprintf(b, sizeof b, fmt, ap);
	va_end(ap);
	if (!g_xlog[0]) return;
	SceUID fd = __real_sceIoOpen(g_xlog, PSP_O_WRONLY | PSP_O_CREAT | PSP_O_APPEND, 0777);
	if (fd >= 0) {
		sceIoWrite(fd, b, strlen(b));
		sceIoClose(fd);
	}
}

/* ------------------------------------------------------------------ builds 20-21: same-start eDRAM cross-checks
 * Every live reading so far came from build 12's T9a command (cmd_edram_test, run with CF_KEEP_CACHE); the T10-style
 * fill/check (cmd_edram_ops, run without it: the ME D-cache is index-written-back around the command) never read
 * live, and the two never ran in the same start. Build 21 runs both kinds in ONE start, with build 12's ME code
 * (no ME code added or moved), so the next reading separates "this start is live" from "this check can see it".
 *  - PSP-3008 (model != 0): on the first me_boot_stop() of a W5 = 7 start (the park after build 12's W5'' T9a, the
 *    slim's live start #22), before that stop: fill/check 4 KB at 0x080000 with CF_KEEP_CACHE, 4 KB at 0x0C0000
 *    without it, then the T9a command again (six markers, restored) into a buffer of our own.
 *  - PSP-1000 (model 0, as build 20): the restart after the T9a fault becomes W5'' = 7 (#22); fill/check 4 KB at
 *    0x000000 / 0x100000 / 0x1FF000 without CF_KEEP_CACHE (build 20's check), then at 0x040000 / 0x140000 / 0x1BF000
 *    with it. Nothing past 0x1FFFFF (the fat's window). */
int __real_me_boot_start(MeCtl *ctl, char *why, int why_n, uint32_t *t_kcall_us, uint32_t *t_alive_us);
int __real_me_boot_stop(int timeout_ms, uint32_t *ack_us);
static int g_fat_done, g_slim_done;
static MeCtl *g_ctl_seen;
static uint32_t g_xout[64] __attribute__((aligned(64)));

/* one command through build 12's control block; seq advances past build 12's own counter (its next issue still runs) */
static int me_cmd(volatile MeCtl *c, uint32_t cmd, uint32_t flags, uint32_t a0, uint32_t a1, uint32_t a2, uint32_t a3,
                  uint32_t a4, uint32_t timeout_us, uint32_t *r0)
{
	c->cmd = cmd;
	c->flags = flags;
	c->stop = 0;
	c->a0 = a0; c->a1 = a1; c->a2 = a2; c->a3 = a3; c->a4 = a4;
	__asm__ volatile("sync");
	uint32_t s = c->seq + 1u;
	c->seq = s;
	__asm__ volatile("sync");
	uint32_t t0 = sceKernelGetSystemTimeLow();
	while (c->ack != s) {
		if (sceKernelGetSystemTimeLow() - t0 > timeout_us) { c->stop = 1; return 0; }
	}
	if (r0) *r0 = c->r0;
	return 1;
}

/* fill then check one 4 KB block (E5'); returns wrong words, 0xFFFFFFFF = the ME did not answer */
static uint32_t blk(volatile MeCtl *c, uint32_t flags, uint32_t off, uint32_t seed, int fill, int check)
{
	uint32_t r = 0;
	if (fill && !me_cmd(c, CMD_EDRAM_OPS, flags, EOP_FILL, off, 4096u, seed, EF_UNCACHED, 200000u, &r)) return 0xFFFFFFFFu;
	if (!check) return 0;
	if (!me_cmd(c, CMD_EDRAM_OPS, flags, EOP_CHECK, off, 4096u, seed, EF_UNCACHED, 200000u, &r)) return 0xFFFFFFFFu;
	return r;
}

static const char *verdict3(const uint32_t *w)
{
	if (w[0] == 0xFFFFFFFFu || w[1] == 0xFFFFFFFFu || w[2] == 0xFFFFFFFFu) return "the ME did NOT answer";
	if (!w[0] && !w[1] && !w[2]) return "LIVE";
	if (w[0] == 1024u && w[1] == 1024u && w[2] == 1024u) return "INERT";
	return "PARTLY (mirror or partial window)";
}

int __wrap_me_boot_start(MeCtl *ctl, char *why, int why_n, uint32_t *t_kcall_us, uint32_t *t_alive_us)
{
	g_ctl_seen = ctl;
	uint32_t cause = 0, epc = 0, bad = 0;
	int fat = !g_fat_done && kuKernelGetModel() == 0 && me_boot_exception(&cause, &epc, &bad);
	if (fat) {
		g_fat_done = 1;
		me_boot_next_start_w5pp();                            /* this one start: W5'' = 7 (the stub's selector) */
	}
	int ok = __real_me_boot_start(ctl, why, why_n, t_kcall_us, t_alive_us);
	if (!fat) return ok;
	if (!ok) { xsay("  b21 fat W5'': start FAILED (%s)\n", why ? why : "?"); return ok; }
	volatile MeCtl *c = (volatile MeCtl *)UNCACHED(ctl);
	static const uint32_t offA[3] = { 0x000000u, 0x100000u, 0x1FF000u }, offB[3] = { 0x040000u, 0x140000u, 0x1BF000u };
	uint32_t wa[3], wb[3];
	int k;
	for (k = 0; k < 3; k++) blk(c, 0, offA[k], 0x0F0A0000u + (uint32_t)k, 1, 0);
	for (k = 0; k < 3; k++) wa[k] = blk(c, 0, offA[k], 0x0F0A0000u + (uint32_t)k, 0, 1);
	for (k = 0; k < 3; k++) blk(c, CF_KEEP_CACHE, offB[k], 0x0F0B0000u + (uint32_t)k, 1, 0);
	for (k = 0; k < 3; k++) wb[k] = blk(c, CF_KEEP_CACHE, offB[k], 0x0F0B0000u + (uint32_t)k, 0, 1);
	xsay("-- b21 fat W5'': the restart after the T9a fault stored W5 = %u (22nd start)\n"
	     "  fill/check, D-cache flushed around (as T10 / b20), 4 KB at 0 / 1 MB / 0x1FF000: wrong %u / %u / %u -> %s\n"
	     "  fill/check, CF_KEEP_CACHE (as T9a), 4 KB at 0x40000 / 0x140000 / 0x1BF000: wrong %u / %u / %u -> %s\n",
	     (unsigned)me_boot_w5_value(), (unsigned)wa[0], (unsigned)wa[1], (unsigned)wa[2], verdict3(wa),
	     (unsigned)wb[0], (unsigned)wb[1], (unsigned)wb[2], verdict3(wb));
	return ok;
}

int __wrap_me_boot_stop(int timeout_ms, uint32_t *ack_us)
{
	if (!g_slim_done && g_ctl_seen && me_boot_running() && me_boot_w5_value() == 7u && kuKernelGetModel() != 0) {
		g_slim_done = 1;
		volatile MeCtl *c = (volatile MeCtl *)UNCACHED(g_ctl_seen);
		uint32_t wk = blk(c, CF_KEEP_CACHE, 0x080000u, 0x0E0A0000u, 1, 1);
		uint32_t wf = blk(c, 0, 0x0C0000u, 0x0E0B0000u, 1, 1);
		volatile uint32_t *out = (volatile uint32_t *)UNCACHED(g_xout);
		int i, ok = 1;
		for (i = 0; i < 64; i++) out[i] = 0xCCCCCCCCu;
		__asm__ volatile("sync");
		int ans = me_cmd(c, CMD_EDRAM_TEST, CF_KEEP_CACHE, (uint32_t)(uintptr_t)out, 333000u, 0, 0, 0, 1000000u, 0);
		for (i = 0; i < EDRAM_N_MARK; i++) {
			ok &= out[6 + i] == (EDRAM_MARK_A | (uint32_t)i);
			ok &= out[12 + i] == (EDRAM_MARK_B | (uint32_t)i);
		}
		int restored = 0;
		for (i = 0; i < EDRAM_N_MARK; i++) restored += out[36 + i] == out[i];
		xsay("-- b21 same-start check (W5 = 7 start, before its park): fill/check 4 KB at 0x80000 CF_KEEP_CACHE: wrong %u "
		     "-> %s; 4 KB at 0xC0000 D-cache flushed: wrong %u -> %s; T9a command again: %s (pass A %08x, pass B %08x; "
		     "restored %d/6)\n", (unsigned)wk, wk == 0 ? "LIVE" : wk == 1024u ? "INERT" : wk == 0xFFFFFFFFu ?
		     "NO ANSWER" : "PARTLY", (unsigned)wf, wf == 0 ? "LIVE" : wf == 1024u ? "INERT" : wf == 0xFFFFFFFFu ?
		     "NO ANSWER" : "PARTLY", !ans ? "NO ANSWER" : ok ? "LIVE, 6 markers" : "not live",
		     (unsigned)out[6], (unsigned)out[12], restored);
	}
	return __real_me_boot_stop(timeout_ms, ack_us);
}

void __wrap_sceKernelExitGame(void)
{
	int me = sceKernelGetThreadId();
	if (g_exit_owner && g_exit_owner != me) for (;;) sceKernelDelayThread(1000000);   /* only the first caller */
	g_exit_owner = me;
	uint32_t t0 = sceKernelGetSystemTimeLow();
	xsay("exit 1/5: exit requested (thread %08x)\n", (unsigned)me);

	int was = me_boot_running(), ack = 0;
	if (was) ack = me_boot_stop(100, 0);                      /* build 12's approved stop (exit request, then W10) */
	MeRegs r;
	me_boot_read_regs(&r);                                    /* approved reads only */
	xsay("exit 2/5: ME %s; BC10004C %08x (bit 2 = held in reset) BC100040 %08x BC100050 %08x BD400400 %08x; "
	     "power-callback parks %u\n", !was ? "already stopped" : ack ? "was running: stopped (acknowledged)"
	     : "was running: NOT acknowledged, held in reset", (unsigned)r.reset_4c, (unsigned)r.ramsize_40,
	     (unsigned)r.busclk_50, (unsigned)r.ge_en_size, (unsigned)me_boot_power_parks());

	int slot = g_pw_slot, ur = 0x7FFFFFFF;
	if (slot >= 0) { ur = scePowerUnregisterCallback(slot); g_pw_slot = -1; }
	xsay("exit 3/5: power callback slot %d unregistered: %08x (7fffffff = none); scePowerLock %d kept until the "
	     "reboot\n", slot, (unsigned)ur, me_boot_power_lock_rc());

	SceCtrlData pad;
	int i;
	for (i = 0; i < 40; i++) {                                /* at most 2 s: no button still held into the XMB */
		sceCtrlPeekBufferPositive(&pad, 1);
		if (!(pad.Buttons & 0xF3F9u)) break;                  /* the 12 game buttons only (b19 also counted HOME and
		                                                         the system bits and timed out after a HOME-menu exit) */
		sceKernelDelayThread(50000);
	}
	sceKernelDelayThread(100000);
	xsay("exit 4/5: buttons %s after %d ms\n", i < 40 ? "released" : "STILL HELD", i * 50 + 100);

	xsay("exit 5/5: sceKernelExitGame (%u ms after the request)\n",
	     (unsigned)((sceKernelGetSystemTimeLow() - t0) / 1000u));
	__real_sceKernelExitGame();
	for (;;) sceKernelDelayThread(1000000);
}
