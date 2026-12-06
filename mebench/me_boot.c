/*
 * me_boot.c - Media Engine bring-up for MEBENCH (phase 1).
 *
 * Derived from an ME bring-up the author had already run on a PSP-3000 in earlier homebrew: same
 * reset stub instructions, same register values. Removed here: the cold-start cache-init branch
 * (only needed after a sleep, which MEBENCH blocks), the OR-mode register variant, the sleep hook.
 * Nothing added.
 *
 * Kernel access: ONLY through ARK's resident kubridge kuKernelCall. No kernel PRX of our own.
 *
 * COMPLETE LIST OF HARDWARE WRITES (same numbers as README.md, "Kernel / hardware writes"):
 *   main CPU, kernel mode (kuKernelCall -> k_start / k_park):
 *     W1  0xBFC00000 .. +stub size (< 0x200, checked at run time): copy of me_stub (ME reset vector RAM)
 *     W2  0xBC10004C bit 2: set (hold the ME in reset), then clear (release) - other bits rewritten as read
 *     W3  sceKernelDcacheWritebackInvalidateAll + sceKernelIcacheInvalidateAll (main CPU caches)
 *     W10 0xBC10004C bit 2 set (park: ME held in reset) - before exit, on a power event, after a failed start
 *   Media Engine, kernel mode, in me_stub:
 *     W4  0xBC100040 = 2          (ME may address all 64 MB)
 *     W5  0xBC100050 = 6          (bus clocks RegA/RegB - the proven value, NOT 0x0F, NOT bit 0)
 *     W6  0xBC100004 = 0xFFFFFFFF (NMI flags, as the proven stub)
 *     W7  ME CP0: Status = 0x30000000 (CU0|CU1, interrupts off), $25 = me_fault (exception handler),
 *         Count = 0 (me_main); ME I-cache index-invalidate, ME D-cache index writeback-invalidate
 *     W8  main RAM: me_bootblk (words 6-11), the MeCtl block and the test buffers - all our own memory
 *   main CPU, user mode:
 *     W9  scePowerLock(0) before the first takeover (sleep held off; sceKernelExitGame clears it)
 * Kernel-mode READS only (k_regs): 0xBC1000FC, 0xBC100068, 0xBC200000/04/08, 0xBC10004C.
 * Never written: 0xBC2000xx dividers, PLL 0xBC1000FC/0xBC100068, memory protection 0xBC000000-44,
 * 0xBCC000xx (AVC/VME), 0xBC100044 (soft IRQ), 0xBFC00200-0xFFF, 0x88300000 (OS ME image),
 * any sysevent handler, flash/NAND/IdStorage/syscon.
 */
#include <pspkernel.h>
#include <psppower.h>
#include <pspiofilemgr.h>
#include <kubridge.h>
#include <string.h>
#include <stdio.h>
#include "me_boot.h"

#define ME_RESET_VECTOR 0xBFC00000u
#define ME_RESET_REG    0xBC10004Cu       /* bit 2 = ME held in reset */
#define ME_RESET_BIT    0x04u
#define ME_STUB_MAX     0x200u            /* 0xBFC00200.. belongs to the exception manager (uofw) */
#define HW(a)           (*(volatile uint32_t *)(a))

/* boot block, read by the stub through the uncached alias:
   [0] control block (uncached)  [1] stack top  [2] work function (kseg0)  [3] private region start
   [4] its end  [6] [7] 0xBC100040 / 0xBC100050 as the stub found them  [8..11] the exception record */
uint32_t me_bootblk[16] __attribute__((aligned(64)));

/* the ME's private memory: its stack (top 8 KB) - cached by the ME only */
#define ME_REGION_BYTES (64u * 1024u)
static uint8_t me_region[ME_REGION_BYTES] __attribute__((aligned(64)));

/* The reset stub: copied to 0xBFC00000, runs uncached in kernel mode on the ME. No stack until $sp
   is loaded at the end; only $k0/$k1/$t0-$t3 are used. */
__asm__(
    "    .section .text.me_stub,\"ax\",@progbits\n"
    "    .align 4\n"
    "    .globl me_stub\n"
    "    .globl me_stub_end\n"
    "    .set push\n"
    "    .set noreorder\n"
    "    .set noat\n"
    "me_stub:\n"
    "    la    $t0, me_bootblk\n"
    "    lui   $t1, 0x4000\n"
    "    or    $t0, $t0, $t1\n"               /* boot block through the uncached alias */
    "    lui   $k0, 0xBC10\n"
    "    lw    $t3, 0x40($k0)\n"
    "    sw    $t3, 24($t0)\n"                /* [6] = 0xBC100040 as found */
    "    li    $k1, 2\n"
    "    sw    $k1, 0x40($k0)\n"              /* W4: 0xBC100040 = 2 */
    "    lw    $t3, 0x50($k0)\n"
    "    sw    $t3, 28($t0)\n"                /* [7] = 0xBC100050 as found */
    "    li    $k1, 6\n"
    "    sw    $k1, 0x50($k0)\n"              /* W5: 0xBC100050 = 6 */
    "    li    $k1, -1\n"
    "    sw    $k1, 0x04($k0)\n"              /* W6: 0xBC100004 = NMI flags */
    "    sync\n"
    "    lui   $k0, 0x3000\n"
    "    mtc0  $k0, $12\n"                    /* W7: Status = CU0|CU1, BEV=0, interrupts off */
    "    sync\n"
    "    la    $k0, me_fault\n"
    "    lui   $k1, 0x8000\n"
    "    or    $k0, $k0, $k1\n"
    "    mtc0  $k0, $25\n"                    /* W7: exception handler = me_fault (kseg0) */
    "    sync\n"
    "    li    $k0, 0\n"                      /* I-cache: index invalidate all (8 KB of indexes, both ways) */
    "    li    $k1, 8192\n"
    "1:  cache 0x04, 0($k0)\n"
    "    cache 0x04, 0($k0)\n"
    "    addiu $k0, $k0, 64\n"
    "    bne   $k0, $k1, 1b\n"
    "    nop\n"
    "    lw    $t2, 12($t0)\n"                /* D-cache: DISCARD (hit invalidate) the private region */
    "    lw    $t3, 16($t0)\n"
    "2:  sltu  $k0, $t2, $t3\n"
    "    beq   $k0, $zero, 3f\n"
    "    nop\n"
    "    cache 0x19, 0($t2)\n"
    "    b     2b\n"
    "    addiu $t2, $t2, 64\n"
    "3:  li    $k0, 0\n"                      /* D-cache: index writeback-invalidate the rest */
    "    li    $k1, 8192\n"
    "4:  cache 0x14, 0($k0)\n"
    "    cache 0x14, 0($k0)\n"
    "    addiu $k0, $k0, 64\n"
    "    bne   $k0, $k1, 4b\n"
    "    nop\n"
    "    sync\n"
    "    lw    $sp, 4($t0)\n"
    "    lw    $a0, 0($t0)\n"
    "    lw    $k1, 8($t0)\n"
    "    la    $gp, _gp\n"
    "    jr    $k1\n"
    "    nop\n"
    "me_stub_end:\n"
    "    nop\n"
    /* the ME's exception handler (kseg0): Cause / EPC / BadVAddr + a marker into the boot block
       [8..11] through the uncached alias, then HALT for good. */
    "    .align 4\n"
    "    .globl me_fault\n"
    "me_fault:\n"
    "    la    $k0, me_bootblk\n"
    "    lui   $k1, 0x4000\n"
    "    or    $k0, $k0, $k1\n"
    "    mfc0  $k1, $13\n"
    "    sw    $k1, 32($k0)\n"
    "    mfc0  $k1, $14\n"
    "    sw    $k1, 36($k0)\n"
    "    mfc0  $k1, $8\n"
    "    sw    $k1, 40($k0)\n"
    "    lui   $k1, 0xDEAD\n"
    "    ori   $k1, $k1, 0xBEEF\n"
    "    sw    $k1, 44($k0)\n"
    "    sync\n"
    "7:  .word 0x70000000\n"
    "    b     7b\n"
    "    nop\n"
    "    .set pop\n"
    "    .text\n");
extern char me_stub[], me_stub_end[];

static volatile MeCtl *g_ctl;        /* uncached */
static int g_running;
static int g_lock_rc = 1;
static uint32_t g_reset_seen = 0xFFFFFFFFu;

static uint32_t stub_words(void) { return (uint32_t)(me_stub_end - me_stub + 3) / 4u + 1u; }
int me_boot_stub_bytes(void) { return (int)(stub_words() * 4u); }

/* ------------------------------------------------------------------ kernel-mode helpers (kuKernelCall) */
static int k_start(uint32_t a1, uint32_t a2)
{
	(void)a1; (void)a2;
	volatile uint32_t *dst = (volatile uint32_t *)ME_RESET_VECTOR;
	const uint32_t *src = (const uint32_t *)me_stub;
	uint32_t n = stub_words();
	if (n * 4u > ME_STUB_MAX) return -2;                    /* never write past 0xBFC001FF */
	uint32_t r = HW(ME_RESET_REG);
	if (g_reset_seen == 0xFFFFFFFFu) g_reset_seen = r;
	HW(ME_RESET_REG) = r | ME_RESET_BIT;                     /* W2: hold the ME */
	__asm__ volatile("sync");
	for (uint32_t i = 0; i < n; i++) dst[i] = src[i];        /* W1 */
	sceKernelDcacheWritebackInvalidateAll();                 /* W3 */
	sceKernelIcacheInvalidateAll();
	HW(ME_RESET_REG) = r | ME_RESET_BIT;
	HW(ME_RESET_REG) = r & ~ME_RESET_BIT;                    /* W2: release - the ME starts at 0xBFC00000 */
	__asm__ volatile("sync");
	return 0;
}

static int k_park(uint32_t a1, uint32_t a2)
{
	(void)a1; (void)a2;
	HW(ME_RESET_REG) = HW(ME_RESET_REG) | ME_RESET_BIT;      /* W10: held in reset until the next k_start */
	__asm__ volatile("sync");
	return 0;
}

static int k_nop(uint32_t a1, uint32_t a2)
{
	(void)a1; (void)a2;
	return 0;
}

static int k_regs(uint32_t a1, uint32_t a2)
{
	(void)a2;
	MeRegs *r = (MeRegs *)a1;                                /* READS ONLY */
	r->pll_fc = HW(0xBC1000FCu);
	r->pll_68 = HW(0xBC100068u);
	r->div0 = HW(0xBC200000u);
	r->div1 = HW(0xBC200004u);
	r->div2 = HW(0xBC200008u);
	r->reset_4c = HW(ME_RESET_REG);
	return 0;
}

static int kcall(int (*fn)(uint32_t, uint32_t), uint32_t a1)
{
	struct KernelCallArg a;
	memset(&a, 0, sizeof a);
	a.arg1 = a1;
	int r = kuKernelCall((void *)fn, &a);
	return r < 0 ? r : (int)a.ret1;                          /* kubridge status, else the helper's own result */
}

int me_boot_is_emulator(void)
{
	int out = 0;
	return sceIoDevctl("kemulator:", 0x00000003, NULL, 0, &out, sizeof out) >= 0;
}

int me_boot_start(MeCtl *ctl_cached, char *why, int why_n, uint32_t *t_kcall_us, uint32_t *t_alive_us)
{
	volatile MeCtl *ctl = (volatile MeCtl *)UNCACHED(ctl_cached);
	if (why && why_n) why[0] = 0;
	if (t_kcall_us) *t_kcall_us = 0;
	if (t_alive_us) *t_alive_us = 0;
	if (me_boot_is_emulator()) {
		if (why) snprintf(why, why_n, "emulator (PPSSPP does not emulate the Media Engine)");
		return 0;
	}
	if (((uintptr_t)ctl_cached & 63u) || stub_words() * 4u > ME_STUB_MAX) {
		if (why) snprintf(why, why_n, "refused: ctl %p, stub %u bytes", (void *)ctl_cached, stub_words() * 4u);
		return 0;
	}
	if (g_running) me_boot_stop(50, 0);
	uintptr_t rs = (uintptr_t)me_region & 0x3FFFFFFFu, re = rs + ME_REGION_BYTES;
	volatile uint32_t *bb = (volatile uint32_t *)UNCACHED(me_bootblk);
	bb[0] = (uint32_t)(uintptr_t)ctl;
	bb[1] = (uint32_t)(re - 16u);                            /* stack top (cached user address) */
	bb[2] = (uint32_t)(uintptr_t)me_main | 0x80000000u;
	bb[3] = (uint32_t)rs;
	bb[4] = (uint32_t)re;
	bb[5] = 0;
	bb[6] = bb[7] = 0xFFFFFFFFu;
	bb[8] = bb[9] = bb[10] = bb[11] = 0;
	ctl->magic = ME_MAGIC;
	ctl->state = 0;
	ctl->exit_req = 0;
	ctl->fault = 0;
	ctl->stop = 0;
	ctl->ack = ctl->seq;
	uint32_t hb0 = ctl->heartbeat, boots0 = ctl->boots;
	if (g_lock_rc == 1) g_lock_rc = scePowerLock(0);         /* W9: no suspend from now on (see README) */
	uint32_t t0 = sceKernelGetSystemTimeLow();
	int r = kcall(k_start, 0);
	uint32_t t1 = sceKernelGetSystemTimeLow();
	if (t_kcall_us) *t_kcall_us = t1 - t0;
	if (r != 0) {
		if (why) snprintf(why, why_n, "kuKernelCall %08x - kubridge (ARK) missing or stub refused", (unsigned)r);
		return 0;
	}
	g_ctl = ctl;
	/* spin (no sleep) until the ME has booted and counts: <= 100 ms */
	for (;;) {
		uint32_t t = sceKernelGetSystemTimeLow();
		if (ctl->boots != boots0 && ctl->state == 1 && ctl->heartbeat != hb0) {
			if (t_alive_us) *t_alive_us = t - t1;
			uint32_t a = ctl->heartbeat;
			sceKernelDelayThread(1000);
			if (ctl->heartbeat != a) { g_running = 1; return 1; }
			break;
		}
		if (t - t1 > 100000u) break;
	}
	if (why) snprintf(why, why_n, "heartbeat DEAD (boots %u->%u, state %u, heartbeat %u->%u, reset reg was %08x)",
	                  (unsigned)boots0, (unsigned)ctl->boots, (unsigned)ctl->state, (unsigned)hb0,
	                  (unsigned)ctl->heartbeat, (unsigned)g_reset_seen);
	kcall(k_park, 0);
	return 0;
}

/* exit request, spin (<= timeout_ms) for state 2, then hold the ME in reset (W10) */
int me_boot_stop(int timeout_ms, uint32_t *ack_us)
{
	int acked = 0;
	if (ack_us) *ack_us = 0;
	if (g_ctl && g_running) {
		uint32_t t0 = sceKernelGetSystemTimeLow();
		g_ctl->exit_req = 1;
		for (;;) {
			uint32_t t = sceKernelGetSystemTimeLow();
			if (g_ctl->state == 2) { acked = 1; if (ack_us) *ack_us = t - t0; break; }
			if (t - t0 > (uint32_t)timeout_ms * 1000u) break;
		}
	}
	if (g_ctl) kcall(k_park, 0);
	g_running = 0;
	return acked;
}

int me_boot_park(void)
{
	g_running = 0;
	return kcall(k_park, 0);
}

int me_boot_running(void) { return g_running; }
int me_boot_kcall_nop(void) { return kcall(k_nop, 0); }

void me_boot_read_regs(MeRegs *r)
{
	memset(r, 0xFF, sizeof *r);
	if (me_boot_is_emulator()) { r->kcall_rc = -1; return; }
	r->kcall_rc = kcall(k_regs, (uint32_t)(uintptr_t)r);
}

int me_boot_exception(uint32_t *cause, uint32_t *epc, uint32_t *badvaddr)
{
	volatile uint32_t *k = (volatile uint32_t *)UNCACHED(me_bootblk);
	*cause = k[8];
	*epc = k[9];
	*badvaddr = k[10];
	return k[11] == 0xDEADBEEFu;
}

uint32_t me_boot_reset_reg_seen(void) { return g_reset_seen; }

void me_boot_regs_found(uint32_t *r40, uint32_t *r50)
{
	volatile uint32_t *b = (volatile uint32_t *)UNCACHED(me_bootblk);
	*r40 = b[6];
	*r50 = b[7];
}

int me_boot_power_lock_rc(void) { return g_lock_rc; }

/* ------------------------------------------------------------------ power callback: park on a power-down */
static volatile uint32_t pw_parks;
static int pw_status = 1;

static int power_cb(int unknown, int flags, void *arg)
{
	(void)unknown; (void)arg;
	if (flags & (PSP_POWER_CB_SUSPENDING | PSP_POWER_CB_STANDBY | PSP_POWER_CB_POWER_SWITCH)) {
		if (g_running || g_ctl) {
			g_running = 0;
			kcall(k_park, 0);                                 /* W10 */
			pw_parks++;
		}
	}
	return 0;
}

static int power_thread(SceSize args, void *argp)
{
	(void)args; (void)argp;
	SceUID cb = sceKernelCreateCallback("mebench_pwr", power_cb, NULL);
	pw_status = cb < 0 ? cb : scePowerRegisterCallback(-1, cb);
	sceKernelSleepThreadCB();
	return 0;
}

int me_boot_power_init(void)
{
	if (pw_status != 1) return pw_status;
	pw_status = 0x7FFFFFFF;
	SceUID th = sceKernelCreateThread("mebench_pwr", power_thread, 0x11, 0x1000, 0, NULL);
	if (th < 0 || sceKernelStartThread(th, 0, NULL) < 0) { pw_status = th < 0 ? th : -1; return pw_status; }
	for (int i = 0; i < 20 && pw_status == 0x7FFFFFFF; i++) sceKernelDelayThread(1000);
	return pw_status;
}

uint32_t me_boot_power_parks(void) { return pw_parks; }
