/*
 * mebench.h - shared between the main CPU (SC) side and the Media Engine (ME) side.
 *
 * The control block lives in main RAM, 64-byte aligned, and is always accessed through the
 * UNCACHED alias (address | 0x40000000) by both cores. Each direction owns its own 64-byte
 * line, so no cached write-back of one core can clobber a word of the other.
 */
#ifndef MEBENCH_H
#define MEBENCH_H

#include <stdint.h>

#define ME_MAGIC 0x4D454231u          /* "MEB1" */
#define UNCACHED(p) ((volatile void *)((uintptr_t)(p) | 0x40000000u))

/* commands (ctl.cmd) */
enum {
	CMD_NOP = 1,        /* nothing: command round trip */
	CMD_SPIN,           /* a0 = chain variant, a1 = reps per chunk: loop chunks until ctl.stop */
	CMD_ECHO,           /* a0 = round trips, a1 = back-off loop iterations between polls */
	CMD_CHASE,          /* a0 = first node, a1 = steps (dependent loads) */
	CMD_READ,           /* a0 = buffer, a1 = bytes, a2 = reps: sum of words */
	CMD_WRITE,          /* a0 = buffer, a1 = bytes, a2 = reps, a3 = 1: cached + hit-writeback, 0: as given (uncached) */
	CMD_COPY,           /* a0 = dst, a1 = src, a2 = bytes, a3 = reps: word copy, unrolled 16, then writeback dst */
	CMD_CACHEOP,        /* a0 = op, a1 = buffer, a2 = bytes, a3 = reps, a4 = prep (0 none, 1 clean, 2 dirty) */
	CMD_PUBLISH,        /* a0 = buffer, a1 = bytes, a2 = value seed, a3 = 1: cached + writeback, 0: uncached stores */
	CMD_TOUCH,          /* a0 = buffer, a1 = bytes: read every line (cached) - KEEPS the cache */
	CMD_COUNT_NE,       /* a0 = buffer, a1 = words, a2 = value, a3 = 1: hit-invalidate first. r0 = words != value */
	CMD_DIRTY,          /* a0 = buffer, a1 = lines, a2 = value: cached store to word 0 of each line - KEEPS the cache */
	CMD_WB,             /* a0 = buffer, a1 = bytes: hit-writeback range */
	CMD_LAST
};

/* chain variants for CMD_SPIN / chain_run (kind * 2 + big); "ops" per rep in comments */
enum {
	CH_ADDU_64 = 0,     /* 64 dependent addu */
	CH_ADDU_128,        /* 128 dependent addu */
	CH_FADD_32,         /* 32 dependent add.s */
	CH_FADD_64,         /* 64 dependent add.s */
	CH_FMUL_32,         /* 32 dependent mul.s */
	CH_FMUL_64,         /* 64 dependent mul.s */
	CH_MULT_16,         /* 16 dependent mult + mflo pairs */
	CH_MULT_32,         /* 32 dependent mult + mflo pairs */
	CH_COUNT
};

/* cache ops for CMD_CACHEOP */
enum { COP_NONE = 0, COP_HIT_WB, COP_HIT_INV, COP_HIT_WBINV, COP_INDEX_WBINV_ALL };

/* flags in ctl.flags */
#define CF_KEEP_CACHE 1u      /* do not write back + invalidate the whole ME D-cache around this command */

typedef struct MeCtl {
	/* line 0: header, written by the ME (exit_req / magic by the SC) */
	uint32_t magic, heartbeat, state, exit_req, count, boots, fault, fault_arg;
	uint32_t pad0[8];
	/* line 1: command, written by the SC */
	uint32_t seq, cmd, flags, stop, a0, a1, a2, a3, a4;
	uint32_t pad1[7];
	/* line 2: result, written by the ME */
	uint32_t ack, r0, r1, err, count_start, count_end;
	uint32_t pad2[10];
	/* line 3: progress of CMD_SPIN, written by the ME (pcount first, then progress) */
	uint32_t progress, pcount;
	uint32_t pad3[14];
	/* line 4: ping, written by the SC */
	uint32_t ping;
	uint32_t pad4[15];
	/* line 5: pong, written by the ME */
	uint32_t pong;
	uint32_t pad5[15];
} MeCtl;

/* me_work.c: runs on the ME (and chain_run also on the SC) */
void me_main(volatile MeCtl *c);
void chain_run(uint32_t variant, uint32_t reps);
extern const uint32_t chain_ops[CH_COUNT];

#endif
