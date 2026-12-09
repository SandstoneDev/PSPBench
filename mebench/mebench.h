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
	CMD_JOB,            /* a0 = CP0 Count ticks: busy-wait that long, then ack (T2e: a job of known length) */
	CMD_EDRAM_PROBE,    /* T9a: r0 = one uncached read of ME eDRAM offset 0 */
	CMD_EDRAM_TEST,     /* T9a: a0 = out (uncached, EDRAM_OUT_WORDS), a1 = Count ticks between re-reads: the whole
	                       test incl. the restore of the six words (E1) in one command */
	CMD_EDRAM_OPS,      /* T10 (build 12, E5): a0 = EOP_*, a1 = eDRAM offset, a2 = bytes, a3 = arg, a4 = flags
	                       (EF_UNCACHED); every access stays inside 0..EDRAM_WINDOW_MAX - see me_work.c */
	CMD_LAST
};

/* T10 eDRAM operations (CMD_EDRAM_OPS a0). Offsets/bytes are clamped by the ME to EDRAM_WINDOW_MAX. */
enum {
	EOP_CHASE_BUILD = 1,   /* build a strided pointer cycle over a2 bytes at a1 (one node per 64 B line); r0 = first */
	EOP_FILL,              /* write word(off) = a3 ^ (off * 0x9E3779B1) over [a1, a1+a2) */
	EOP_CHECK,             /* compare the same pattern; r0 = mismatching words, r1 = first mismatching offset */
	EOP_READ,              /* sum the words of [a1, a1+a2), a3 reps; r0 = sum */
	EOP_WRITE,             /* store a3-rep pattern over [a1, a1+a2) (cached: + hit-writeback) */
	EOP_COPY_FROM_RAM,     /* a3 = main-RAM address (cached kseg0-able user address): copy a2 bytes RAM -> eDRAM */
	EOP_COPY_TO_RAM        /* a3 = main-RAM address: copy a2 bytes eDRAM -> RAM, then hit-writeback the RAM range */
};
#define EF_UNCACHED      1u          /* use kseg1 (uncached) instead of kseg0 (cached) for the eDRAM */
#define EDRAM_WINDOW_MAX 0x400000u   /* the slim's window; a PSP-1000 has 0x200000 (the main CPU passes the size) */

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
	uint32_t config;    /* the ME's CP0 Config register (cache sizes), read by me_main at start */
	uint32_t pad0[7];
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

/* T9a: ME eDRAM marker words (ME-physical offsets, accessed uncached through kseg1 0xA0000000 | offset).
   E1 writes exactly these six words and restores them in the same command. Nothing past 0x3FFFFC (build 10
   showed a data bus error at 0x400000). */
#define EDRAM_N_MARK   6       /* 0x000000 0x100000 0x200000 0x300000 0x1FFFFC 0x3FFFFC */
#define EDRAM_MARK_A   0xED0A0000u   /* pass A marker = EDRAM_MARK_A | index */
#define EDRAM_MARK_B   0xED0B0000u   /* pass B marker = EDRAM_MARK_B | index */
/* CMD_EDRAM_TEST out[]: [0..5] saved originals, [6..11] after pass A, [12..17] after pass B,
   [18..35] three re-reads of the pass-B markers, [36..41] after the restore */
#define EDRAM_OUT_WORDS 42

/* me_work.c: runs on the ME (and chain_run also on the SC) */
void me_main(volatile MeCtl *c);
void chain_run(uint32_t variant, uint32_t reps);
extern const uint32_t chain_ops[CH_COUNT];

#endif
