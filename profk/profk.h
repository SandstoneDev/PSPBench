/*
 * PROFK: the kernel half of SandstoneProfiler v2, step by step (SandstonePSPTools
 * docs/PROFILER_V2_KERNEL_WRITE_TABLE.md). Two separate EBOOTs, one per approved step:
 *
 *   PROFK1  (main_k1.c)  K1: the ALLEGREX performance counter block at 0xBC400000.
 *           Kernel accesses, all in k1_start / k1_read / k1_stop, run through ARK's kubridge kuKernelCall:
 *             K1-R0  read  0xBC400000 (the original enable value)            k1_start, once
 *             K1-W1  write 0xBC400000 = 1                                     k1_start, once, after K1-R0
 *             K1-R1  read  0xBC400000 .. 0xBC40004C (20 words)                k1_read, each snapshot
 *             K1-W2  write 0xBC400000 = the K1-R0 value                       k1_stop: end of run, HOME exit
 *           0xBC400050 is never read or written. No counter is ever written (no clearing): windows are
 *           differences of snapshots.
 *
 *   PROFK2A (main_k2a.c + prx/profk2a_prx.c)  K2a: read-only discovery of the interrupt context.
 *           A kernel PRX (profk2a.prx) runs a VTimer handler in kernel mode. Per sample it only READS:
 *             the CPU's CP0 registers EPC ($14), Status ($12), Cause ($13) and CP0 control register 14;
 *             its own stack pointer;
 *             64 words at the address in CP0 control register 14, and 256 words above its own stack
 *             pointer - each only if the whole range lies inside kernel RAM 0x88000000..0x88800000.
 *           It writes only its own ring (in the PRX) and, when asked (k2a_read), the EBOOT's buffer after a
 *           user-range check. No hardware register is written. K2b (using the offsets) is NOT in this build.
 *
 * Neither build touches flash, NAND, IdStorage, IPL, syscon, the PLL, the clock dividers or the GE.
 * In an emulator (PPSSPP, detected by its "kemulator:" device) no kernel step runs at all.
 */
#ifndef PROFK_H
#define PROFK_H

#include <stdint.h>

#define BUILD_NUM 1        /* PROFK2A */
#define K1_BUILD_NUM 2     /* PROFK1: b2 after the b1 power-off (FPU trap, see main_k1.c) */

/* user RAM where kernel code may write the EBOOT's buffers: 0x08800000 .. 0x0C000000 (64 MB models;
   a PSP-1000 ends at 0x0A000000, its buffers lie below that anyway) */
#define USER_LO 0x08800000u
#define USER_HI 0x0C000000u

extern char g_dir[256];
extern volatile int g_exit;
extern volatile uint32_t g_sink;
extern int g_emulator;

uint32_t now_us(void);
double cpu_mhz_windowed(void);

void log_init(const char *dir, const char *file);
void log_printf(const char *fmt, ...) __attribute__((format(printf, 1, 2)));
int  log_flush(void);

void screen_init(void);
void say(const char *fmt, ...) __attribute__((format(printf, 1, 2)));   /* screen and log */

int  common_start(int argc, char **argv, const char *default_dir, const char *log_file, void (*on_exit)(void));
int  kcall(int (*fn)(uint32_t, uint32_t), uint32_t a1, uint32_t a2);  /* kuKernelCall; < 0 = bridge error */
void wait_exit_button(void);
void finish(void);   /* on_exit cleanup, final flush, sceKernelExitGame */

#endif
