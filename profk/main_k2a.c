/*
 * main_k2a.c - PROFK2A: where does a kernel timer handler find the PC of the code it interrupted?
 * Approved step K2a of SandstonePSPTools docs/PROFILER_V2_KERNEL_WRITE_TABLE.md: READ-ONLY discovery.
 * Every kernel-mode access is in prx/profk2a_prx.c (its header lists them); this file runs in user mode and
 * only calls the module's three functions through ARK's kuKernelCall.
 *
 * Phases, each with the kernel sampler at a 1 ms mean period (0.75..1.25 ms), at most 64 samples:
 *   A  the main thread spins in spin_a (a known address range; its $ra is spin_a_ret)
 *   B  the same in spin_b, at other addresses
 *   S  the main thread sleeps (the idle thread runs)
 *   Y  the main thread calls sceKernelGetSystemTimeLow in a loop (time inside a syscall)
 * Per sample the module keeps EPC, Status, Cause, CP0 control register 14, its $sp, 64 words at the address
 * in control register 14 and 256 words above its $sp. Here, for A and B: how often EPC lies in the spin range,
 * and which word offsets of the two windows hold a value in the range (the saved EPC) or spin_x_ret (the
 * saved $ra). An offset that holds the spin range in A and in B, in nearly every sample, is the answer for K2b.
 * The raw records go to profk2a.bin for the PC.
 */
#include <pspkernel.h>
#include <pspdebug.h>
#include <psppower.h>
#include <pspiofilemgr.h>
#include <string.h>
#include <stdio.h>
#include "profk.h"

PSP_MODULE_INFO("PROFK2A", 0, 1, 0);
PSP_MAIN_THREAD_ATTR(PSP_THREAD_ATTR_USER);
PSP_HEAP_SIZE_KB(1024);

/* must match prx/profk2a_prx.c */
typedef struct {
	uint32_t magic, version, fn_start, fn_stop, fn_read, rec_words, cap, ring_addr;
} K2aBlock;
#define MAGIC_BLK   0x4B324131u
#define HDR_WORDS   8u
#define FRAME_WORDS 64u
#define STACK_WORDS 256u
#define REC_WORDS   (HDR_WORDS + FRAME_WORDS + STACK_WORDS)
#define CAP         64u

/* spin loops at known addresses, each called from an asm caller so that $ra inside is a known label */
__asm__(
	".set push\n.set noreorder\n.text\n"
	".align 6\n.global spin_a\nspin_a:\n"
	"1: addiu $4,$4,-1\n bnez $4,1b\n nop\n jr $31\n nop\n"
	".global spin_a_end\nspin_a_end:\n"
	".align 6\n.global call_spin_a\ncall_spin_a:\n"
	" addiu $sp,$sp,-16\n sw $31,0($sp)\n jal spin_a\n nop\n"
	".global spin_a_ret\nspin_a_ret:\n"
	" lw $31,0($sp)\n jr $31\n addiu $sp,$sp,16\n"
	".align 8\n"
	".rept 256\n nop\n.endr\n"
	".global spin_b\nspin_b:\n"
	"1: addiu $4,$4,-1\n bnez $4,1b\n nop\n jr $31\n nop\n"
	".global spin_b_end\nspin_b_end:\n"
	".align 6\n.global call_spin_b\ncall_spin_b:\n"
	" addiu $sp,$sp,-16\n sw $31,0($sp)\n jal spin_b\n nop\n"
	".global spin_b_ret\nspin_b_ret:\n"
	" lw $31,0($sp)\n jr $31\n addiu $sp,$sp,16\n"
	".set pop\n");
extern char spin_a[], spin_a_end[], spin_a_ret[], spin_b[], spin_b_end[], spin_b_ret[];
void call_spin_a(uint32_t n);
void call_spin_b(uint32_t n);

static K2aBlock g_blk __attribute__((aligned(64)));
static uint32_t g_buf[CAP * REC_WORDS] __attribute__((aligned(64)));
static SceUID g_mod = -1;
static int g_running;

typedef int (*kfn)(uint32_t, uint32_t);

static void on_exit_k2a(void)
{
	if (g_running && g_blk.magic == MAGIC_BLK) {
		int n = kcall((kfn)g_blk.fn_stop, 0, 0);
		g_running = 0;
		log_printf("k2a_stop at exit: %d records\n", n);
	}
	if (g_mod >= 0) {
		int st = 0;
		int r1 = sceKernelStopModule(g_mod, 0, NULL, &st, NULL);
		int r2 = sceKernelUnloadModule(g_mod);
		log_printf("module stop rc 0x%08X, unload rc 0x%08X\n", (unsigned)r1, (unsigned)r2);
		g_mod = -1;
	}
}

static void save_raw(int phase, uint32_t n)
{
	char path[300];
	snprintf(path, sizeof path, "%sprofk2a.bin", g_dir);
	SceUID fd = sceIoOpen(path, PSP_O_WRONLY | PSP_O_CREAT | PSP_O_APPEND, 0777);
	if (fd < 0) { log_printf("profk2a.bin open failed 0x%08X\n", (unsigned)fd); return; }
	uint32_t hdr[8] = { 0x50484153u, (uint32_t)phase, n, REC_WORDS,
	                    (uint32_t)(uintptr_t)spin_a, (uint32_t)(uintptr_t)spin_a_end,
	                    (uint32_t)(uintptr_t)spin_b, (uint32_t)(uintptr_t)spin_b_end };
	sceIoWrite(fd, hdr, sizeof hdr);
	sceIoWrite(fd, g_buf, n * REC_WORDS * 4u);
	sceIoClose(fd);
}

static void analyse(const char *name, uint32_t n, uint32_t lo, uint32_t hi, uint32_t ret)
{
	uint32_t epc_in = 0, f_ok = 0, s_ok = 0;
	static uint16_t f_hit[FRAME_WORDS], s_hit[STACK_WORDS], f_ra[FRAME_WORDS], s_ra[STACK_WORDS];
	memset(f_hit, 0, sizeof f_hit); memset(s_hit, 0, sizeof s_hit);
	memset(f_ra, 0, sizeof f_ra); memset(s_ra, 0, sizeof s_ra);
	uint32_t c14_first = 0, c14_same = 0, sp_min = 0xFFFFFFFFu, sp_max = 0;
	for (uint32_t i = 0; i < n; i++) {
		const uint32_t *r = &g_buf[i * REC_WORDS];
		if (r[1] >= lo && r[1] < hi) epc_in++;
		if (i == 0) c14_first = r[4];
		if (r[4] == c14_first) c14_same++;
		if (r[5] < sp_min) sp_min = r[5];
		if (r[5] > sp_max) sp_max = r[5];
		if (r[7] & 1u) { f_ok++; for (uint32_t k = 0; k < FRAME_WORDS; k++) { uint32_t v = r[HDR_WORDS + k]; if (v >= lo && v < hi) f_hit[k]++; if (v == ret) f_ra[k]++; } }
		if (r[7] & 2u) { s_ok++; for (uint32_t k = 0; k < STACK_WORDS; k++) { uint32_t v = r[HDR_WORDS + FRAME_WORDS + k]; if (v >= lo && v < hi) s_hit[k]++; if (v == ret) s_ra[k]++; } }
	}
	log_printf("phase %s: %u samples; EPC (mfc0 $14) in the spin range in %u; Status[0] 0x%08X Cause[0] 0x%08X\n",
	           name, (unsigned)n, (unsigned)epc_in, n ? (unsigned)g_buf[2] : 0u, n ? (unsigned)g_buf[3] : 0u);
	log_printf("  ctrl reg 14: 0x%08X (same in %u of %u), frame window read in %u; handler $sp 0x%08X..0x%08X, "
	           "stack window read in %u\n", (unsigned)c14_first, (unsigned)c14_same, (unsigned)n, (unsigned)f_ok,
	           (unsigned)sp_min, (unsigned)sp_max, (unsigned)s_ok);
	if (lo == hi) return;
	log_printf("  frame-window offsets holding a spin-range value (word: samples):");
	for (uint32_t k = 0; k < FRAME_WORDS; k++) if (f_hit[k]) log_printf(" %u:%u", (unsigned)k, (unsigned)f_hit[k]);
	log_printf("\n  frame-window offsets holding spin_x_ret ($ra):");
	for (uint32_t k = 0; k < FRAME_WORDS; k++) if (f_ra[k]) log_printf(" %u:%u", (unsigned)k, (unsigned)f_ra[k]);
	log_printf("\n  stack-window offsets holding a spin-range value:");
	for (uint32_t k = 0; k < STACK_WORDS; k++) if (s_hit[k]) log_printf(" %u:%u", (unsigned)k, (unsigned)s_hit[k]);
	log_printf("\n  stack-window offsets holding spin_x_ret ($ra):");
	for (uint32_t k = 0; k < STACK_WORDS; k++) if (s_ra[k]) log_printf(" %u:%u", (unsigned)k, (unsigned)s_ra[k]);
	log_printf("\n");
}

static int run_phase(int phase, const char *name)
{
	say("phase %s ...", name);
	int r = kcall((kfn)g_blk.fn_start, 1000, (uint32_t)phase);
	if (r != 0) { say(" k2a_start rc %d\n", r); log_flush(); return r; }
	g_running = 1;
	uint32_t t0 = now_us();
	while (now_us() - t0 < 150000u) {
		switch (phase) {
		case 1: call_spin_a(20000); break;
		case 2: call_spin_b(20000); break;
		case 3: sceKernelDelayThread(150000); break;
		case 4: for (int k = 0; k < 1000; k++) g_sink += sceKernelGetSystemTimeLow(); break;
		}
	}
	int n = kcall((kfn)g_blk.fn_stop, 0, 0);
	g_running = 0;
	int w = kcall((kfn)g_blk.fn_read, (uint32_t)(uintptr_t)g_buf, CAP * REC_WORDS);
	sceKernelDcacheWritebackInvalidateAll();
	say(" %d samples, %d words read\n", n, w);
	if (n < 0 || w < 0) { log_flush(); return -1; }
	uint32_t got = (uint32_t)w / REC_WORDS;
	save_raw(phase, got);
	uint32_t lo = 0, hi = 0, ret = 0;
	if (phase == 1) { lo = (uint32_t)(uintptr_t)spin_a; hi = (uint32_t)(uintptr_t)spin_a_end; ret = (uint32_t)(uintptr_t)spin_a_ret; }
	if (phase == 2) { lo = (uint32_t)(uintptr_t)spin_b; hi = (uint32_t)(uintptr_t)spin_b_end; ret = (uint32_t)(uintptr_t)spin_b_ret; }
	analyse(name, got, lo, hi, ret);
	log_flush();
	return 0;
}

int main(int argc, char **argv)
{
	common_start(argc, argv, "ms0:/PSP/GAME/PROFK2A/", "profk2a_log.txt", on_exit_k2a);
	say("PROFK2A b%d - kernel frame read (K2a)\n", BUILD_NUM);
	say("Read-only kernel step. ~5 s.\n");
	say("Do not press HOME or sleep the PSP until 'Done'.\n\n");
	log_printf("=== PROFK2A build %d ===\n", BUILD_NUM);
	int crc = scePowerSetClockFrequency(333, 333, 166);
	sceKernelDelayThread(200000);
	double mhz = cpu_mhz_windowed();
	log_printf("clock: rc 0x%08X, measured %.1f MHz, getters %d/%d\n", (unsigned)crc, mhz,
	           scePowerGetCpuClockFrequencyInt(), scePowerGetBusClockFrequencyInt());
	log_printf("spin_a 0x%08X..0x%08X ret 0x%08X; spin_b 0x%08X..0x%08X ret 0x%08X\n",
	           (unsigned)(uintptr_t)spin_a, (unsigned)(uintptr_t)spin_a_end, (unsigned)(uintptr_t)spin_a_ret,
	           (unsigned)(uintptr_t)spin_b, (unsigned)(uintptr_t)spin_b_end, (unsigned)(uintptr_t)spin_b_ret);

	char prx[300];
	snprintf(prx, sizeof prx, "%sprofk2a.prx", g_dir);
	SceKernelLMOption lm;
	memset(&lm, 0, sizeof lm);
	lm.size = sizeof lm;
	lm.mpidtext = PSP_MEMORY_PARTITION_KERNEL;
	lm.mpiddata = PSP_MEMORY_PARTITION_KERNEL;
	g_mod = sceKernelLoadModule(prx, 0, &lm);
	if (g_mod < 0) {
		say("profk2a.prx not loaded: 0x%08X\n", (unsigned)g_mod);
		wait_exit_button();
		finish();
		return 0;
	}
	memset(&g_blk, 0, sizeof g_blk);
	sceKernelDcacheWritebackInvalidateAll();
	uint32_t arg = (uint32_t)(uintptr_t)&g_blk;
	int st = 0;
	int r = sceKernelStartModule(g_mod, sizeof arg, &arg, &st, NULL);
	sceKernelDcacheWritebackInvalidateAll();
	say("profk2a.prx: start rc 0x%08X, block magic 0x%08X version %u, rec %u words, cap %u\n", (unsigned)r,
	    (unsigned)g_blk.magic, (unsigned)g_blk.version, (unsigned)g_blk.rec_words, (unsigned)g_blk.cap);
	log_printf("module functions: start 0x%08X stop 0x%08X read 0x%08X, ring 0x%08X\n", (unsigned)g_blk.fn_start,
	           (unsigned)g_blk.fn_stop, (unsigned)g_blk.fn_read, (unsigned)g_blk.ring_addr);
	log_flush();
	if (r < 0 || g_blk.magic != MAGIC_BLK || g_blk.rec_words != REC_WORDS || g_blk.cap != CAP) {
		say("module block not as expected: no sampling.\n");
		wait_exit_button();
		finish();
		return 0;
	}
	if (g_emulator) {
		say("Emulator detected: the module loaded; no kernel sampling runs.\n");
		wait_exit_button();
		finish();
		return 0;
	}
	run_phase(1, "A spin_a");
	run_phase(2, "B spin_b");
	run_phase(3, "S sleep");
	run_phase(4, "Y syscall loop");
	wait_exit_button();
	finish();
	return 0;
}
