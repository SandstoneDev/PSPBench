/*
 * me_work.c - the code the Media Engine runs: a command loop and LZ4 decoding (lz4own.h, the same
 * decoder the main CPU runs in T1/T5).
 *
 * Rules (checked after every build by tools/me_check.py on me_work.o, as in MEBENCH):
 *   - no libc, no syscalls, no calls out of this object (-ffreestanding -fno-builtin
 *     -fno-tree-loop-distribute-patterns: GCC cannot synthesise memcpy/memset calls);
 *   - no jump tables, no function pointers (-fno-jump-tables): the ME runs this code at its cached-kernel
 *     alias (0x80000000 | address);
 *   - no global or static data: everything arrives through the control block (uncached);
 *   - coherency is ours (MEBENCH: the ME and the main CPU do not snoop each other): before decoding a job
 *     the ME invalidates its cached copy of the input and the output range, after it writes the output
 *     back and invalidates it, so the main CPU (which invalidates on its side too) reads what was written.
 * Never touches ME eDRAM, hardware registers or anything but the buffers named in a job.
 */
#include "me_boot.h"
#include "lz4own.h"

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
static inline void d_hit_wbinv(uintptr_t a, uint32_t n)
{
	uintptr_t e = (a + n + 63u) & ~(uintptr_t)63u;
	for (a &= ~(uintptr_t)63u; a < e; a += 64) __asm__ volatile("cache 0x1B, 0(%0)" : : "r"(a) : "memory");
	me_sync();
}
static inline void d_index_wbinv_all(void)
{
	me_sync();
	for (uint32_t i = 0; i < 8192u; i += 64u) {
		__asm__ volatile("cache 0x14, 0(%0)" : : "r"(i) : "memory");
		__asm__ volatile("cache 0x14, 0(%0)" : : "r"(i) : "memory");
	}
	me_sync();
}

#ifdef CMP_MUTATE
static uint32_t g_mutate_counter;     /* mutation build only: global data in the ME object */
#endif

/* a job is decoded only if every value is sane: input and output inside user RAM, sizes in range, output
   64-byte aligned (so the ME never shares a cache line with the main CPU) */
static inline int job_ok(uint32_t src, uint32_t n, uint32_t dst, uint32_t cap)
{
	if (n == 0 || n > 0x20000u || cap == 0 || cap > 0x10000u) return 0;
	if (src < ME_RAM_LO || src >= ME_RAM_HI || n > ME_RAM_HI - src) return 0;
	if (dst < ME_RAM_LO || dst >= ME_RAM_HI || cap > ME_RAM_HI - dst || (dst & 63u)) return 0;
	return 1;
}

/* the two decoders as separate functions, so tools/me_check.py --full-word-stores can check dec_aligned alone */
__attribute__((noinline)) static int dec_fast(const uint8_t *s, uint32_t n, uint8_t *d, uint32_t cap)
{
	return lz4own_decode(s, n, d, cap);
}
__attribute__((noinline)) static int dec_aligned(const uint8_t *s, uint32_t n, uint8_t *d, uint32_t cap)
{
	return lz4own_decode_aligned(s, n, d, cap);
}

__attribute__((noinline)) static void cmd_decode(volatile MeCtl *c, volatile MeJob *jobs, uint32_t count, uint32_t kind)
{
	uint32_t bytes = 0, errors = 0;
	c->p_jobs = (uint32_t)(uintptr_t)jobs;
	c->p_count = count;
	c->p_bad_index = 0xFFFFFFFFu;
	c->err = ME_ERR_NONE;
	if (count > ME_MAX_JOBS) { c->err = ME_ERR_COUNT; c->r0 = 0; c->r1 = count; return; }
	if ((uint32_t)(uintptr_t)jobs < ME_JOBS_LO || (uint32_t)(uintptr_t)jobs >= ME_JOBS_HI - ME_MAX_JOBS * sizeof(MeJob)) {
		c->err = ME_ERR_TABLE; c->r0 = 0; c->r1 = count; return;
	}
	for (uint32_t i = 0; i < count; i++) {
		uint32_t s32 = jobs[i].src, n = jobs[i].n, d32 = jobs[i].dst, cap = jobs[i].cap;
		c->p_index = i; c->p_src = s32; c->p_n = n; c->p_dst = d32; c->p_cap = cap;
		me_sync();
		if (!job_ok(s32, n, d32, cap)) {
			jobs[i].result = ME_BAD_JOB;
			if (c->p_bad_index == 0xFFFFFFFFu) c->p_bad_index = i;
			c->err = ME_ERR_JOB;
			errors++;
			continue;
		}
		uint8_t *src = (uint8_t *)(uintptr_t)s32, *dst = (uint8_t *)(uintptr_t)d32;
		d_hit_inv((uintptr_t)src, n);              /* drop any stale copy of the input */
		d_hit_inv((uintptr_t)dst, cap);            /* and of the output (no dirty line may land later) */
		/* build 5: the fast decoder by default (build 4: partial stores work in low RAM; the builds 2-3 faults were
		   an output buffer above the ME's main-RAM window), the aligned one on request */
		int r = kind == DEC_ALIGNED ? dec_aligned(src, n, dst, cap) : dec_fast(src, n, dst, cap);
		d_hit_wbinv((uintptr_t)dst, cap);          /* the output to RAM */
		jobs[i].result = r;
		if (r < 0) errors++; else bytes += (uint32_t)r;
	}
#ifdef CMP_MUTATE
	g_mutate_counter += bytes;
	bytes = g_mutate_counter;
#endif
	c->r0 = bytes;
	c->r1 = errors;
}

/* build 4: one kind of memory access at `addr`, to learn which ones the ME can do (T5 probes) */
__attribute__((noinline)) static void cmd_probe(volatile MeCtl *c, uint32_t addr, uint32_t kind)
{
	c->err = ME_ERR_NONE;
	c->r0 = 0;
	if (addr < ME_RAM_LO || addr > ME_RAM_HI - 128u || (addr & 63u) || kind >= PROBE_COUNT) { c->err = ME_ERR_TABLE; return; }
	c->p_src = addr;
	c->p_n = kind;
	me_sync();
	d_hit_inv(addr, 128);
	if (kind == PROBE_SW) {
		volatile uint32_t *w = (volatile uint32_t *)(uintptr_t)addr;
		for (uint32_t i = 0; i < 16; i++) w[i] = PROBE_WORD(i);
	} else if (kind == PROBE_LW) {
		volatile uint32_t *w = (volatile uint32_t *)(uintptr_t)addr;
		uint32_t sum = 0;
		for (uint32_t i = 0; i < 16; i++) sum += w[i];
		c->r0 = sum;
	} else if (kind == PROBE_SB) {
		volatile uint8_t *b = (volatile uint8_t *)(uintptr_t)addr;
		for (uint32_t i = 0; i < 64; i++) b[i] = PROBE_BYTE(i);
	} else {
		uint8_t *b = (uint8_t *)(uintptr_t)addr + 1;
		for (uint32_t i = 0; i < 15; i++) lz4o_st(b + 4 * i, PROBE_WORD(i));   /* swl + swr */
	}
	d_hit_wbinv(addr, 128);
}

/* build 6, R5 (owner-approved, READS ONLY): the ME's view of the memory-protection words 0xBC000000..0xBC000044.
   Loads only (fixed offsets, unrolled); the only stores go to `out` (uncached user RAM, checked by the caller). */
__attribute__((noinline)) static void cmd_protread(volatile uint32_t *out)
{
	volatile uint32_t *p = (volatile uint32_t *)0xBC000000u;
	out[0] = p[0]; out[1] = p[1]; out[2] = p[2]; out[3] = p[3]; out[4] = p[4]; out[5] = p[5];
	out[6] = p[6]; out[7] = p[7]; out[8] = p[8]; out[9] = p[9]; out[10] = p[10]; out[11] = p[11];
	out[12] = p[12]; out[13] = p[13]; out[14] = p[14]; out[15] = p[15]; out[16] = p[16]; out[17] = p[17];
	me_sync();
}

void me_main(volatile MeCtl *c)
{
	__asm__ volatile("mtc0 $0, $9\n sync");   /* CP0 Count is frozen after reset until written */
	c->boots = c->boots + 1;
	c->state = 1;
	me_sync();
	for (;;) {
		c->heartbeat = c->heartbeat + 1;
		c->count = cp0_count();
		if (c->exit_req) break;
		uint32_t s = c->seq;
		if (s != c->ack) {
			c->count_start = cp0_count();
			uint32_t cmd = c->cmd;
			if (cmd == CMD_DECODE) cmd_decode(c, (volatile MeJob *)(uintptr_t)c->a0, c->a1, c->a2);
			else if (cmd == CMD_NOP) c->r0 = ME_NOP_MAGIC;
			else if (cmd == CMD_PROBE) cmd_probe(c, c->a0, c->a1);
			else if (cmd == CMD_PROTREAD) {
				c->err = ME_ERR_NONE;
				if (c->a0 < ME_JOBS_LO || c->a0 > ME_JOBS_HI - 128u || (c->a0 & 63u)) c->err = ME_ERR_TABLE;
				else cmd_protread((volatile uint32_t *)(uintptr_t)c->a0);
			}
			c->count_end = cp0_count();
			me_sync();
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
