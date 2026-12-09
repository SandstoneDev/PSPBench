/* me_boot.h - Media Engine bring-up through ARK's kubridge (kuKernelCall). See me_boot.c for the
 * complete list of hardware writes (W1-W10, also in README.md, "Kernel / hardware writes"). */
#ifndef ME_BOOT_H
#define ME_BOOT_H

#include <stdint.h>
#include "mebench.h"

/* R1 (build 14): the main-CPU sysreg offsets read by k_regs at every start and liveness check (reads only).
   Exactly the 0xBC1000xx words that the firmware's own code reads (uofw tree); 0x70 bit 2 = me_wrapper's record
   of the AVC power rail. Not the whole 0x00-0xFC block. */
#define R1_N 17
#define R1_OFFSETS { 0x00, 0x04, 0x10, 0x40, 0x4C, 0x50, 0x54, 0x58, 0x60, 0x64, 0x68, 0x70, 0x78, 0x7C, 0x80, 0x90, 0xFC }

/* Clock registers read (never written) from kernel mode. 0xFFFFFFFF = the kernel call failed. */
typedef struct MeRegs {
	uint32_t pll_fc;      /* 0xBC1000FC */
	uint32_t pll_68;      /* 0xBC100068 */
	uint32_t div0, div1, div2;  /* 0xBC200000 / 04 / 08 */
	uint32_t reset_4c;    /* 0xBC10004C */
	uint32_t ge_hw_size;  /* 0xBD400008 (E3, build 10+) */
	uint32_t ge_en_size;  /* 0xBD400400 (E3) */
	uint32_t busclk_50;   /* 0xBC100050, main CPU view (E3) */
	uint32_t ramsize_40;  /* 0xBC100040, main CPU view (E3) */
	uint32_t sys[17];     /* R1 (build 14): 0xBC100000 + R1_OFFSETS, the sysreg words Sony's own code reads */
	int kcall_rc;
} MeRegs;

int me_boot_stub_bytes(void);                  /* size of the reset stub copied to 0xBFC00000 */
int me_boot_is_emulator(void);
/* Start me_main(ctl) on the ME. ctl = the CACHED address of a 64-byte aligned MeCtl (this file uses
 * its uncached alias). Returns 1 when the heartbeat ticks within 100 ms; else 0 and `why`.
 * t_kcall_us = time of the kernel call, t_alive_us = from its return to the first heartbeat. */
int me_boot_start(MeCtl *ctl, char *why, int why_n, uint32_t *t_kcall_us, uint32_t *t_alive_us);
int me_boot_stop(int timeout_ms, uint32_t *ack_us); /* exit request -> state 2 -> reset held. 1 = acknowledged */
int me_boot_park(void);                        /* hold the ME in reset now (no handshake) */
int me_boot_running(void);
int me_boot_kcall_nop(void);                   /* kuKernelCall of an empty kernel function (T0d) */
void me_boot_read_regs(MeRegs *r);
int me_boot_exception(uint32_t *cause, uint32_t *epc, uint32_t *badvaddr);
uint32_t me_boot_reset_reg_seen(void);
void me_boot_regs_found(uint32_t *r40, uint32_t *r50);
int me_boot_power_lock_rc(void);               /* scePowerLock result: 1 = no takeover yet, 0 = held, < 0 refused */
int me_boot_power_init(void);                  /* power callback that parks the ME on a suspend/standby */
uint32_t me_boot_power_parks(void);
/* T9b / G2: sceGe_driver eDRAM functions through kubridge (see me_boot.c). ge_init: 1 = sceGE_Manager found.
 * me_boot_ge: op 0 GetHwSize, 1 GetSize (driver), 2 SetSize(arg = 0x200000 / 0x400000 only);
 * -100 not found, -101 refused, -102 emulator, else the function's result. */
int me_boot_ge_init(char *why, int why_n);
int me_boot_ge(int op, uint32_t arg);
uint32_t me_boot_w5_value(void);               /* what the stub stored to 0xBC100050 at the last start: 6 or 7 */
/* Arm the NEXT start (only) to store 7 to 0xBC100050 (W5'' / W5'''). Each kind at most once per run;
 * W5_T10_REVIVE only after me_boot_mark_dead_after_ge(). Returns 1 armed, 0 refused. */
enum { W5_T9A = 0, W5_T10 = 1, W5_T10_REVIVE = 2 };
int me_boot_arm_w5(int kind);
void me_boot_mark_dead_after_ge(void);
/* build 12: log one line per start step (scePowerLock, k_start, released, alive) while set; NULL = off */
void me_boot_set_trace(void (*fn)(const char *));
uint32_t me_boot_w4_value(void);               /* the value W4' gave the ME at the last start (main CPU & 3) */

#endif
