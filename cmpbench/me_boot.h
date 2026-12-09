/* me_boot.h - Media Engine start/stop (me_boot.c) and the control block shared with the ME (me_work.c).
 *
 * The control block lives in main RAM, 64-byte aligned, and both cores access it only through the
 * UNCACHED alias (address | 0x40000000). Each direction owns its own 64-byte line (MEBENCH layout). */
#ifndef ME_BOOT_H
#define ME_BOOT_H

#include <stdint.h>

#define ME_MAGIC 0x434D5031u          /* "CMP1" */
#define UNCACHED(p) ((volatile void *)((uintptr_t)(p) | 0x40000000u))

enum {
	CMD_NOP = 1,     /* round trip; r0 = ME_NOP_MAGIC */
	CMD_DECODE,      /* a0 = job table (uncached), a1 = job count, a2 = DEC_*: LZ4-decode each job; r0 = bytes, r1 = errors */
	CMD_PROBE,       /* build 4: a0 = address (cached view, 64-aligned, in user RAM), a1 = PROBE_*: one kind of access
	                    to the 128 bytes at a0 (see me_work.c); r0 = result; err = ME_ERR_TABLE if the address is refused */
	CMD_PROTREAD,    /* build 6 (R5, owner-approved, READS ONLY): a0 = out (uncached, user RAM): the ME loads the
	                    PROT_WORDS words 0xBC000000..0xBC000044 and stores them to out[0..17] */
	CMD_LAST
};

/* one decode job, 32 bytes, in a table the main CPU writes (uncached) before CMD_DECODE */
typedef struct MeJob {
	uint32_t src, n;          /* compressed bytes (cached address; the main CPU has written them back) */
	uint32_t dst, cap;        /* output (cached address, 64-byte aligned; the main CPU has written back and
	                             invalidated it and does not touch it until the command is acknowledged) */
	int32_t result;           /* written by the ME: bytes decoded or < 0 */
	uint32_t pad[3];
} MeJob;

#define ME_NOP_MAGIC 0x4E4F5021u     /* "NOP!" */
#define ME_MAX_JOBS  64u
/* job checks on the ME (build 3): every job is checked before it is touched; a bad one is skipped, its result is
   ME_BAD_JOB and its values are copied to line 3, so a wrong pointer is a log line instead of an ME exception */
#define ME_RAM_LO    0x08800000u      /* user RAM (cached view) */
#define ME_RAM_HI    0x0C000000u      /* end of 64 MB */
#define ME_JOBS_LO   0x48800000u      /* the job table: user RAM, uncached view */
#define ME_JOBS_HI   0x4C000000u
#define ME_BAD_JOB   (-900)
enum { ME_ERR_NONE = 0, ME_ERR_COUNT = 1, ME_ERR_JOB = 2, ME_ERR_TABLE = 3 };
/* CMD_PROBE kinds: what the ME does to the 128 bytes at a0 (then writes back + invalidates its cache lines) */
enum {
	PROBE_SW = 0,    /* 16 aligned word stores (sw): word i = PROBE_WORD(i) */
	PROBE_LW,        /* 16 aligned word loads (lw): r0 = their sum */
	PROBE_SB,        /* 64 byte stores (sb): byte i = PROBE_BYTE(i) */
	PROBE_SWL,       /* 15 unaligned word stores at a0 + 1 (swl/swr): the word at a0 + 1 + 4i = PROBE_WORD(i) */
	PROBE_COUNT
};
#define PROBE_WORD(i) (0xC0DE0000u | (uint32_t)(i))
/* CMD_DECODE a2 (build 5): which decoder. b4 showed partial stores work in low RAM, so the ME gets the fast one back */
enum { DEC_FAST = 0, DEC_ALIGNED = 1 };
#define PROBE_BYTE(i) ((uint8_t)(0xA0u + (uint32_t)(i)))

typedef struct MeCtl {
	/* line 0: header, written by the ME (exit_req / magic by the main CPU) */
	uint32_t magic, heartbeat, state, exit_req, count, boots, fault, fault_arg;
	uint32_t pad0[8];
	/* line 1: command, written by the main CPU */
	uint32_t seq, cmd, flags, stop, a0, a1, a2, a3;
	uint32_t pad1[8];
	/* line 2: result, written by the ME */
	uint32_t ack, r0, r1, err, count_start, count_end;
	uint32_t pad2[10];
	/* line 3: progress of CMD_DECODE, written by the ME before each job (build 3: what a fault or a hang was doing) */
	uint32_t p_index, p_src, p_n, p_dst, p_cap, p_jobs, p_count, p_bad_index;
	uint32_t pad3[8];
} MeCtl;

/* R5 (build 6): the memory-protection block 0xBC000000..0xBC000044, 18 words, read only */
#define PROT_BASE  0xBC000000u
#define PROT_WORDS 18u

typedef struct MeRegs {
	uint32_t pll_fc, pll_68, div0, div1, div2, reset_4c;
	int kcall_rc;
} MeRegs;

void me_main(volatile MeCtl *c);          /* me_work.c: runs on the ME */

int me_boot_is_emulator(void);
int me_boot_start(MeCtl *ctl_cached, char *why, int why_n);   /* 1 = heartbeat ticks */
int me_boot_stop(int timeout_ms);                            /* exit request, then park (W10) */
int me_boot_running(void);
uint32_t me_boot_w4_value(void);
int me_boot_power_lock_rc(void);
int me_boot_power_init(void);
void me_boot_read_regs(MeRegs *r);
int me_boot_read_prot(uint32_t *out);  /* R5 (build 6): out[PROT_WORDS] = 0xBC000000..44 as the main CPU reads them; kcall rc */
int me_boot_exception(uint32_t *cause, uint32_t *epc, uint32_t *badvaddr);

#endif
