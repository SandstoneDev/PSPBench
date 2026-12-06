/* me_boot.h - Media Engine bring-up through ARK's kubridge (kuKernelCall). See me_boot.c for the
 * complete list of hardware writes (W1-W10, also in README.md, "Kernel / hardware writes"). */
#ifndef ME_BOOT_H
#define ME_BOOT_H

#include <stdint.h>
#include "mebench.h"

/* Clock registers read (never written) from kernel mode. 0xFFFFFFFF = the kernel call failed. */
typedef struct MeRegs {
	uint32_t pll_fc;      /* 0xBC1000FC */
	uint32_t pll_68;      /* 0xBC100068 */
	uint32_t div0, div1, div2;  /* 0xBC200000 / 04 / 08 */
	uint32_t reset_4c;    /* 0xBC10004C */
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

#endif
