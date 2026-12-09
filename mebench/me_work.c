/*
 * me_work.c - code that runs on the Media Engine.
 *
 * Rules (checked after every build by tools/me_check.py on me_work.o):
 *   - no libc, no syscalls, no calls out of this object (compiled -ffreestanding -fno-builtin
 *     -fno-tree-loop-distribute-patterns, so GCC cannot synthesise memcpy/memset calls);
 *   - no jump tables, no function pointers (-fno-jump-tables): the ME runs this code at its
 *     cached-kernel alias (0x80000000 | address); JAL keeps the upper address bits, a table would not;
 *   - no global or static data: everything arrives through the control block (uncached);
 *   - every shared word is read/written through the uncached alias; buffers are 64-byte aligned.
 *
 * chain_run is also called by the main CPU, so both cores time the very same instructions.
 *
 * Phase 2 (build 12): the ONLY ME code that touches ME eDRAM is in cmd_edram_probe / cmd_edram_test /
 * cmd_edram_ops (T10, E5: the whole window, only after a W5''' start)
 * (tools/stub_check.py fails the build if a kseg1 eDRAM address 0xA000xxxx-0xA0FFxxxx appears anywhere
 * else). Writes (E1): the six marker words of EDRAM_MARK_* at offsets 0x000000 0x100000 0x200000 0x300000
 * 0x1FFFFC 0x3FFFFC, then their saved originals, all inside one command. Nothing past 0x3FFFFC.
 */
#include "mebench.h"

static inline uint32_t cp0_count(void)
{
	uint32_t c;
	__asm__ volatile("mfc0 %0, $9" : "=r"(c));
	return c;
}

static inline void me_sync(void) { __asm__ volatile("sync" ::: "memory"); }

static inline void d_hit_inv(uintptr_t a, uint32_t n)
{
	uintptr_t e = (a + n + 63u) & ~(uintptr_t)63u;
	for (a &= ~(uintptr_t)63u; a < e; a += 64) __asm__ volatile("cache 0x19, 0(%0)" : : "r"(a) : "memory");
}

static inline void d_hit_wb(uintptr_t a, uint32_t n)
{
	uintptr_t e = (a + n + 63u) & ~(uintptr_t)63u;
	for (a &= ~(uintptr_t)63u; a < e; a += 64) __asm__ volatile("cache 0x1A, 0(%0)" : : "r"(a) : "memory");
	me_sync();
}

static inline void d_hit_wbinv(uintptr_t a, uint32_t n)
{
	uintptr_t e = (a + n + 63u) & ~(uintptr_t)63u;
	for (a &= ~(uintptr_t)63u; a < e; a += 64) __asm__ volatile("cache 0x1B, 0(%0)" : : "r"(a) : "memory");
	me_sync();
}

/* whole D-cache: index writeback-invalidate (16 KB, 2-way: 8 KB of indexes, twice per index) */
static inline void d_index_wbinv_all(void)
{
	me_sync();
	for (uint32_t i = 0; i < 8192u; i += 64u) {
		__asm__ volatile("cache 0x14, 0(%0)" : : "r"(i) : "memory");
		__asm__ volatile("cache 0x14, 0(%0)" : : "r"(i) : "memory");
	}
	me_sync();
}

/* ------------------------------------------------------------------ dependent chains
 * Each variant is one loop: `reps` times a body of N dependent operations + addiu/bnez/nop.
 * Two sizes per kind; the difference of their times per rep divided by the difference of N is
 * the time of ONE operation, free of the loop overhead and of the per-chunk bookkeeping. */
#define CHAIN_LOOP(INIT, BODY, CLOB...) \
	__asm__ volatile(".set push\n.set noreorder\n" \
	                 INIT \
	                 "1:\n" BODY \
	                 "    addiu %0, %0, -1\n" \
	                 "    bnez  %0, 1b\n" \
	                 "    nop\n" \
	                 ".set pop\n" : "+r"(reps) : : CLOB)

#define REPT(n, ins) ".rept " #n "\n" ins "\n.endr\n"
/* operand values that stay finite and exact forever: 1+0 = 1, 1*1 = 1 (no denormal, no FPU exception) */
#define INIT_INT  "    li $8, 1\n    li $9, 3\n"
#define INIT_FADD "    li $8, 0x3F800000\n    mtc1 $8, $f0\n    mtc1 $0, $f1\n"
#define INIT_FMUL "    li $8, 0x3F800000\n    mtc1 $8, $f0\n    mtc1 $8, $f1\n"
#define INIT_MULT "    li $8, 1\n    li $9, 1\n"

__attribute__((noinline)) void chain_run(uint32_t variant, uint32_t reps)
{
	if (reps == 0) return;
	if (variant == CH_ADDU_64)       CHAIN_LOOP(INIT_INT, REPT(64, "addu $8, $8, $9"), "$8", "$9");
	else if (variant == CH_ADDU_128) CHAIN_LOOP(INIT_INT, REPT(128, "addu $8, $8, $9"), "$8", "$9");
	else if (variant == CH_FADD_32)  CHAIN_LOOP(INIT_FADD, REPT(32, "add.s $f0, $f0, $f1"), "$8", "$f0", "$f1");
	else if (variant == CH_FADD_64)  CHAIN_LOOP(INIT_FADD, REPT(64, "add.s $f0, $f0, $f1"), "$8", "$f0", "$f1");
	else if (variant == CH_FMUL_32)  CHAIN_LOOP(INIT_FMUL, REPT(32, "mul.s $f0, $f0, $f1"), "$8", "$f0", "$f1");
	else if (variant == CH_FMUL_64)  CHAIN_LOOP(INIT_FMUL, REPT(64, "mul.s $f0, $f0, $f1"), "$8", "$f0", "$f1");
	else if (variant == CH_MULT_16)  CHAIN_LOOP(INIT_MULT, REPT(16, "mult $8, $9\n mflo $8"), "$8", "$9", "hi", "lo");
	else if (variant == CH_MULT_32)  CHAIN_LOOP(INIT_MULT, REPT(32, "mult $8, $9\n mflo $8"), "$8", "$9", "hi", "lo");
}

/* ------------------------------------------------------------------ T9a: ME eDRAM (uncached, kseg1)
 * word i = 0..5: the six marker words (E1). Build 11: nothing past 0x3FFFFC is ever accessed (build 10's read at
 * 0x400000 was a data bus error - the window is decoded 0..0x3FFFFF). */
static inline volatile uint32_t *edram_word(uint32_t i)
{
	/* arithmetic, not a table: the ME object must have no data section (me_check.py) */
	uint32_t off;
	if (i < 4) off = i << 20;                       /* 0x000000 0x100000 0x200000 0x300000 */
	else off = ((i - 3u) << 21) - 4u;               /* 0x1FFFFC 0x3FFFFC */
	return (volatile uint32_t *)(0xA0000000u | off);
}

/* one read of offset 0: does the ME reach its eDRAM at all? */
__attribute__((noinline)) static uint32_t cmd_edram_probe(void)
{
	return *edram_word(0);
}

/* The whole T9a in ONE command, so the markers never outlive it:
   save the six originals, pass A (writes ascending) + read-back, pass B (writes descending) + read-back,
   three re-reads `gap` Count ticks apart (background rewriting?), restore the originals, read-back.
   out = uncached main RAM, EDRAM_OUT_WORDS words (layout in mebench.h). */
__attribute__((noinline)) static void cmd_edram_test(volatile uint32_t *out, uint32_t gap)
{
	for (uint32_t i = 0; i < EDRAM_N_MARK; i++) out[i] = *edram_word(i);
	for (uint32_t i = 0; i < EDRAM_N_MARK; i++) *edram_word(i) = EDRAM_MARK_A | i;          /* E1 */
	me_sync();
	for (uint32_t i = 0; i < EDRAM_N_MARK; i++) out[6 + i] = *edram_word(i);
	for (uint32_t i = EDRAM_N_MARK; i-- > 0;) *edram_word(i) = EDRAM_MARK_B | i;           /* E1 */
	me_sync();
	for (uint32_t i = 0; i < EDRAM_N_MARK; i++) out[12 + i] = *edram_word(i);
	for (uint32_t k = 0; k < 3; k++) {
		uint32_t t0 = cp0_count();
		while (cp0_count() - t0 < gap) { }
		for (uint32_t i = 0; i < EDRAM_N_MARK; i++) out[18 + k * 6 + i] = *edram_word(i);
	}
	for (uint32_t i = EDRAM_N_MARK; i-- > 0;) *edram_word(i) = out[i];                      /* E1: restore */
	me_sync();
	for (uint32_t i = 0; i < EDRAM_N_MARK; i++) out[36 + i] = *edram_word(i);
	me_sync();
}

/* ------------------------------------------------------------------ T10 (build 12, E5): the ME's own eDRAM as memory
 * Only run after a start with W5''' (0xBC100050 = 7: eDRAM live). Every access is inside [0, EDRAM_WINDOW_MAX)
 * (the main CPU passes 0x200000 on a PSP-1000 through off/bytes); cached = kseg0 0x80000000 | off,
 * uncached = kseg1 0xA0000000 | off. */
__attribute__((noinline)) static uint32_t cmd_edram_ops(volatile MeCtl *c, uint32_t op, uint32_t off, uint32_t bytes,
                                                        uint32_t arg, uint32_t flags)
{
	uint32_t r0 = 0, r1 = 0xFFFFFFFFu;
	off &= ~63u;
	bytes &= ~63u;
	if (off >= EDRAM_WINDOW_MAX) { c->err = 2; return 0; }
	if (bytes > EDRAM_WINDOW_MAX - off) bytes = EDRAM_WINDOW_MAX - off;          /* never past 0x3FFFFF */
	uintptr_t base = (flags & EF_UNCACHED) ? 0xA0000000u : 0x80000000u;
	uintptr_t a = base | off;
	volatile uint32_t *p = (volatile uint32_t *)a;
	uint32_t n = bytes / 4u;
	if (op == EOP_CHASE_BUILD) {
		/* lines = a power of two; an odd step visits every line once: a full cycle without any table.
		   Built through the uncached alias, so no cache line of the old content survives. */
		uint32_t lines = bytes / 64u, step = ((lines * 5u) / 8u) | 1u, i = 0;
		volatile uint32_t *u = (volatile uint32_t *)(0xA0000000u | off);
		if (lines >= 2 && (lines & (lines - 1)) == 0) {
			for (uint32_t k = 0; k < lines; k++) {
				uint32_t nx = (i + step) & (lines - 1);
				u[i * 16u] = (uint32_t)(base | (off + nx * 64u));
				i = nx;
			}
			r0 = (uint32_t)a;
		} else {
			c->err = 3;
		}
	} else if (op == EOP_FILL) {
		for (uint32_t i = 0; i < n; i++) p[i] = arg ^ ((off + i * 4u) * 0x9E3779B1u);
		if (!(flags & EF_UNCACHED)) d_hit_wb(a, bytes);
	} else if (op == EOP_CHECK) {
		for (uint32_t i = 0; i < n; i++)
			if (p[i] != (arg ^ ((off + i * 4u) * 0x9E3779B1u))) { if (!r0) r1 = off + i * 4u; r0++; }
	} else if (op == EOP_READ) {
		uint32_t s0 = 0, s1 = 0, s2 = 0, s3 = 0;
		for (uint32_t r = 0; r < arg; r++)
			for (uint32_t i = 0; i < n; i += 8) {
				s0 += p[i]; s1 += p[i + 1]; s2 += p[i + 2]; s3 += p[i + 3];
				s0 += p[i + 4]; s1 += p[i + 5]; s2 += p[i + 6]; s3 += p[i + 7];
			}
		r0 = s0 ^ s1 ^ s2 ^ s3;
	} else if (op == EOP_WRITE) {
		for (uint32_t r = 0; r < arg; r++) {
			for (uint32_t i = 0; i < n; i += 8) {
				p[i] = r; p[i + 1] = r; p[i + 2] = r; p[i + 3] = r;
				p[i + 4] = r; p[i + 5] = r; p[i + 6] = r; p[i + 7] = r;
			}
			if (!(flags & EF_UNCACHED)) d_hit_wb(a, bytes);
		}
	} else if (op == EOP_COPY_FROM_RAM || op == EOP_COPY_TO_RAM) {
		volatile uint32_t *ram = (volatile uint32_t *)arg;
		volatile uint32_t *d = op == EOP_COPY_FROM_RAM ? p : ram;
		const volatile uint32_t *s = op == EOP_COPY_FROM_RAM ? ram : p;
		for (uint32_t i = 0; i < n; i += 8) {
			uint32_t t0 = s[i], t1 = s[i + 1], t2 = s[i + 2], t3 = s[i + 3];
			uint32_t t4 = s[i + 4], t5 = s[i + 5], t6 = s[i + 6], t7 = s[i + 7];
			d[i] = t0; d[i + 1] = t1; d[i + 2] = t2; d[i + 3] = t3;
			d[i + 4] = t4; d[i + 5] = t5; d[i + 6] = t6; d[i + 7] = t7;
		}
		if (op == EOP_COPY_TO_RAM) d_hit_wb(arg, bytes);
		else if (!(flags & EF_UNCACHED)) d_hit_wb(a, bytes);
	} else {
		c->err = 1;
	}
	c->r1 = r1;
	me_sync();
	return r0;
}

/* ------------------------------------------------------------------ commands */
static void cmd_spin(volatile MeCtl *c, uint32_t variant, uint32_t reps)
{
	uint32_t p = 0;
	c->progress = 0;
	for (;;) {
		chain_run(variant, reps);
		c->pcount = cp0_count();
		me_sync();
		c->progress = ++p;
		if (c->stop) break;
	}
}

static void cmd_echo(volatile MeCtl *c, uint32_t n, uint32_t backoff)
{
	uint32_t last = c->ping, i = 0, idle = 0;
	while (i < n) {
		uint32_t v = c->ping;
		if (v != last) {
			c->pong = v;
			last = v;
			i++;
			continue;
		}
		for (uint32_t k = 0; k < backoff; k++) __asm__ volatile("nop");
		if ((++idle & 255u) == 0 && c->stop) break;
	}
	c->r0 = i;
}

static uint32_t cmd_chase(uintptr_t first, uint32_t steps)
{
	uintptr_t p = first;
	for (uint32_t i = 0; i < steps; i++) p = *(volatile uintptr_t *)p;
	return (uint32_t)p;
}

static uint32_t cmd_read(uintptr_t buf, uint32_t bytes, uint32_t reps)
{
	uint32_t s0 = 0, s1 = 0, s2 = 0, s3 = 0;
	for (uint32_t r = 0; r < reps; r++) {
		const volatile uint32_t *p = (const volatile uint32_t *)buf, *e = p + bytes / 4u;
		for (; p < e; p += 8) {
			s0 += p[0]; s1 += p[1]; s2 += p[2]; s3 += p[3];
			s0 += p[4]; s1 += p[5]; s2 += p[6]; s3 += p[7];
		}
	}
	return s0 ^ s1 ^ s2 ^ s3;
}

static void cmd_write(uintptr_t buf, uint32_t bytes, uint32_t reps, uint32_t writeback)
{
	for (uint32_t r = 0; r < reps; r++) {
		volatile uint32_t *p = (volatile uint32_t *)buf, *e = p + bytes / 4u;
		uint32_t v = r;
		for (; p < e; p += 8) {
			p[0] = v; p[1] = v; p[2] = v; p[3] = v;
			p[4] = v; p[5] = v; p[6] = v; p[7] = v;
		}
		if (writeback) d_hit_wb(buf, bytes);
	}
	me_sync();
}

static void cmd_copy(uintptr_t dst, uintptr_t src, uint32_t bytes, uint32_t reps)
{
	for (uint32_t r = 0; r < reps; r++) {
		volatile uint32_t *d = (volatile uint32_t *)dst;
		const volatile uint32_t *s = (const volatile uint32_t *)src, *e = s + bytes / 4u;
		for (; s < e; s += 16, d += 16) {
			uint32_t t0 = s[0], t1 = s[1], t2 = s[2], t3 = s[3], t4 = s[4], t5 = s[5], t6 = s[6], t7 = s[7];
			d[0] = t0; d[1] = t1; d[2] = t2; d[3] = t3; d[4] = t4; d[5] = t5; d[6] = t6; d[7] = t7;
			t0 = s[8]; t1 = s[9]; t2 = s[10]; t3 = s[11]; t4 = s[12]; t5 = s[13]; t6 = s[14]; t7 = s[15];
			d[8] = t0; d[9] = t1; d[10] = t2; d[11] = t3; d[12] = t4; d[13] = t5; d[14] = t6; d[15] = t7;
		}
		d_hit_wb(dst, bytes);
	}
}

/* Each rep: prepare the lines (untimed), then time ONLY the cache op with CP0 Count.
 * prep 0 = lines not in the cache, 1 = present and clean, 2 = present and dirty.
 * Returns the summed Count ticks of the ops alone. */
static uint32_t cmd_cacheop(uint32_t op, uintptr_t buf, uint32_t bytes, uint32_t reps, uint32_t prep)
{
	uint32_t ticks = 0;
	for (uint32_t r = 0; r < reps; r++) {
		d_hit_wbinv(buf, bytes);                  /* known start: nothing of the range cached */
		if (prep == 1) {
			for (uintptr_t a = buf; a < buf + bytes; a += 64) (void)*(volatile uint32_t *)a;
		} else if (prep == 2) {
			for (uintptr_t a = buf; a < buf + bytes; a += 64) *(volatile uint32_t *)a = r;
		}
		me_sync();
		uint32_t t0 = cp0_count();
		if (op == COP_HIT_WB) d_hit_wb(buf, bytes);
		else if (op == COP_HIT_INV) d_hit_inv(buf, bytes);
		else if (op == COP_HIT_WBINV) d_hit_wbinv(buf, bytes);
		else if (op == COP_INDEX_WBINV_ALL) d_index_wbinv_all();
		me_sync();
		ticks += cp0_count() - t0;
	}
	d_hit_wbinv(buf, bytes);
	return ticks;
}

static void cmd_publish(uintptr_t buf, uint32_t bytes, uint32_t seed, uint32_t cached)
{
	volatile uint32_t *p = (volatile uint32_t *)buf;
	for (uint32_t i = 0; i < bytes / 4u; i++) p[i] = seed ^ (i * 0x9E3779B1u);
	if (cached) d_hit_wb(buf, bytes);
	me_sync();
}

static uint32_t cmd_count_ne(uintptr_t buf, uint32_t words, uint32_t value, uint32_t inval)
{
	if (inval) d_hit_inv(buf, words * 4u);
	uint32_t n = 0;
	const volatile uint32_t *p = (const volatile uint32_t *)buf;
	for (uint32_t i = 0; i < words; i++) n += p[i] != value;
	return n;
}

static void run(volatile MeCtl *c)
{
	uint32_t cmd = c->cmd, keep = c->flags & CF_KEEP_CACHE;
	uint32_t a0 = c->a0, a1 = c->a1, a2 = c->a2, a3 = c->a3, a4 = c->a4, r0 = 0;
	c->err = 0;
	if (!keep) d_index_wbinv_all();           /* start every timed command with an empty, clean D-cache */
	uint32_t t0 = cp0_count();
	if (cmd == CMD_NOP) {
		/* nothing */
	} else if (cmd == CMD_SPIN) {
		cmd_spin(c, a0, a1);
	} else if (cmd == CMD_ECHO) {
		cmd_echo(c, a0, a1);
		r0 = c->r0;
	} else if (cmd == CMD_CHASE) {
		r0 = cmd_chase(a0, a1);
	} else if (cmd == CMD_READ) {
		r0 = cmd_read(a0, a1, a2);
	} else if (cmd == CMD_WRITE) {
		cmd_write(a0, a1, a2, a3);
	} else if (cmd == CMD_COPY) {
		cmd_copy(a0, a1, a2, a3);
	} else if (cmd == CMD_CACHEOP) {
		r0 = cmd_cacheop(a0, a1, a2, a3, a4);
	} else if (cmd == CMD_PUBLISH) {
		cmd_publish(a0, a1, a2, a3);
	} else if (cmd == CMD_TOUCH) {
		for (uintptr_t a = a0; a < a0 + a1; a += 64) r0 += *(volatile uint32_t *)a;
	} else if (cmd == CMD_COUNT_NE) {
		r0 = cmd_count_ne(a0, a1, a2, a3);
	} else if (cmd == CMD_DIRTY) {
		for (uint32_t i = 0; i < a1; i++) *(volatile uint32_t *)(a0 + i * 64u) = a2;
	} else if (cmd == CMD_WB) {
		d_hit_wb(a0, a1);
	} else if (cmd == CMD_JOB) {
		while (cp0_count() - t0 < a0) { }
	} else if (cmd == CMD_EDRAM_PROBE) {
		r0 = cmd_edram_probe();
	} else if (cmd == CMD_EDRAM_TEST) {
		cmd_edram_test((volatile uint32_t *)a0, a1);
	} else if (cmd == CMD_EDRAM_OPS) {
		r0 = cmd_edram_ops(c, a0, a1, a2, a3, a4);
	} else {
		c->err = 1;
	}
	uint32_t t1 = cp0_count();
	if (!keep) d_index_wbinv_all();           /* and leave nothing dirty behind it */
	c->r0 = r0;
	c->count_start = t0;
	c->count_end = t1;
	me_sync();
}

/* Entry: the reset stub jumps here (kseg0 alias) with $sp in the private region and the
 * UNCACHED control block in $a0. */
void me_main(volatile MeCtl *c)
{
	__asm__ volatile("mtc0 $0, $9\n sync");   /* CP0 Count is frozen after reset until written */
	uint32_t cfg;
	__asm__ volatile("mfc0 %0, $16" : "=r"(cfg));   /* CP0 Config: cache sizes (read only) */
	c->config = cfg;
	c->boots = c->boots + 1;
	c->state = 1;
	me_sync();
	for (;;) {
		c->heartbeat = c->heartbeat + 1;
		c->count = cp0_count();
		if (c->exit_req) break;
		uint32_t s = c->seq;
		if (s != c->ack) {
			run(c);
			c->ack = s;
			me_sync();
		} else {
			for (int k = 0; k < 64; k++) __asm__ volatile("nop");
		}
	}
	d_index_wbinv_all();
	c->state = 2;
	me_sync();
	for (;;) __asm__ volatile(".word 0x70000000");   /* Allegrex HALT */
}
