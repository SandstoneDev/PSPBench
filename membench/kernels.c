/*
 * kernels.c - the inner loops being measured.
 *
 * Contract for every copy/set loop here: dst is 64-byte aligned, src is
 * 16-byte aligned, and n is a non-zero multiple of 64 bytes (one D-cache line).
 * The benchmark only calls them that way; they do not handle odd sizes.
 *
 * NO_LIBCALL stops gcc from recognising a loop as "memcpy" or "memset" and
 * replacing it with a call to the library function we are comparing against.
 */
#include "bench.h"

#define NO_LIBCALL __attribute__((noinline, optimize("no-tree-loop-distribute-patterns")))

/* ------------------------------------------------------------------ plain CPU loops */

/*
 * Copy using CACHE op 0x18 "Create Dirty Exclusive" on each destination line.
 * A normal store miss first READS the old line from memory, and that read is
 * wasted when we overwrite all 64 bytes anyway. Create-Dirty-Exclusive
 * allocates the line in the D-cache without reading it (Sony ALLEGREX Users
 * Manual 4.4, p56-57: CACHE function code 24 = 0x18). Only safe because we
 * fill the whole line, and only on a CACHED address: the manual forbids it on
 * a non-cached one, so callers always pass the cached view.
 */
void NO_LIBCALL copy_cde(void *dst, const void *src, unsigned n)
{
	unsigned *d = (unsigned *)dst;
	const unsigned *s = (const unsigned *)src;
	for (; n; n -= 64, d += 16, s += 16) {
		unsigned a0, a1, a2, a3, a4, a5, a6, a7;
		__asm__ volatile("cache 0x18, 0(%0)" : : "r"(d) : "memory");
		a0 = s[0]; a1 = s[1]; a2 = s[2]; a3 = s[3]; a4 = s[4]; a5 = s[5]; a6 = s[6]; a7 = s[7];
		d[0] = a0; d[1] = a1; d[2] = a2; d[3] = a3; d[4] = a4; d[5] = a5; d[6] = a6; d[7] = a7;
		a0 = s[8]; a1 = s[9]; a2 = s[10]; a3 = s[11]; a4 = s[12]; a5 = s[13]; a6 = s[14]; a7 = s[15];
		d[8] = a0; d[9] = a1; d[10] = a2; d[11] = a3; d[12] = a4; d[13] = a5; d[14] = a6; d[15] = a7;
	}
}

void NO_LIBCALL set_cde(void *dst, unsigned v, unsigned n)
{
	unsigned *d = (unsigned *)dst;
	for (; n; n -= 64, d += 16) {
		__asm__ volatile("cache 0x18, 0(%0)" : : "r"(d) : "memory");
		d[0] = v; d[1] = v; d[2] = v; d[3] = v; d[4] = v; d[5] = v; d[6] = v; d[7] = v;
		d[8] = v; d[9] = v; d[10] = v; d[11] = v; d[12] = v; d[13] = v; d[14] = v; d[15] = v;
	}
}

/* Word stores to an uncached address go through the CPU's write buffer
 * instead of the D-cache. dst must already be an uncached pointer. */
void NO_LIBCALL copy_to_uncached(volatile unsigned *dst, const unsigned *src, unsigned n)
{
	for (; n; n -= 32, dst += 8, src += 8) {
		unsigned a0 = src[0], a1 = src[1], a2 = src[2], a3 = src[3];
		unsigned a4 = src[4], a5 = src[5], a6 = src[6], a7 = src[7];
		dst[0] = a0; dst[1] = a1; dst[2] = a2; dst[3] = a3;
		dst[4] = a4; dst[5] = a5; dst[6] = a6; dst[7] = a7;
	}
}

void NO_LIBCALL set_to_uncached(volatile unsigned *dst, unsigned v, unsigned n)
{
	for (; n; n -= 32, dst += 8) {
		dst[0] = v; dst[1] = v; dst[2] = v; dst[3] = v;
		dst[4] = v; dst[5] = v; dst[6] = v; dst[7] = v;
	}
}

/* Reads every word; four independent sums so the adds never wait on each other. */
unsigned NO_LIBCALL sum_words(const volatile unsigned *p, unsigned n)
{
	unsigned s0 = 0, s1 = 0, s2 = 0, s3 = 0;
	for (; n; n -= 64, p += 16) {
		s0 += p[0] + p[4] + p[8] + p[12];
		s1 += p[1] + p[5] + p[9] + p[13];
		s2 += p[2] + p[6] + p[10] + p[14];
		s3 += p[3] + p[7] + p[11] + p[15];
	}
	return s0 + s1 + s2 + s3;
}

/* Follows a chain of pointers; every load depends on the previous one, so
 * the time per load is the memory latency. Unrolled to hide loop overhead. */
unsigned NO_LIBCALL chase_pointers(unsigned p, int loads)
{
	while (loads > 0) {
		p = *(volatile unsigned *)p; p = *(volatile unsigned *)p;
		p = *(volatile unsigned *)p; p = *(volatile unsigned *)p;
		p = *(volatile unsigned *)p; p = *(volatile unsigned *)p;
		p = *(volatile unsigned *)p; p = *(volatile unsigned *)p;
		loads -= 8;
	}
	return p;
}

/* Time of a fixed 2M-iteration loop (addiu + bnez + delay-slot nop = 5 cycles
 * per iteration), best of 3. It scales as 1/real CPU clock. The power getters
 * keep reporting 333 MHz under a CFW PLL overclock; this loop does not lie. */
unsigned cpu_loop_us(void)
{
	unsigned best = 0xFFFFFFFFu;
	int k;
	for (k = 0; k < 3; ++k) {
		int n = 2000000;
		SceInt64 t0 = now_us(), dt;
		__asm__ volatile(".set push\n\t.set noreorder\n"
			"1:\taddiu %0, %0, -1\n\tbnez %0, 1b\n\tnop\n\t.set pop\n" : "+r"(n));
		dt = now_us() - t0;
		if ((unsigned)dt < best) best = (unsigned)dt;
	}
	return best;
}

/* ------------------------------------------------------------------ VFPU loops
 *
 * The VFPU loads and stores 16 bytes per instruction (lv.q / sv.q). We use
 * only the four column registers of matrix 6 (C600..C630), which no system
 * library uses, and we never expect a VFPU register to survive between two
 * asm blocks (gcc does not know these registers exist).
 *
 * Any thread running this code must be created with PSP_THREAD_ATTR_VFPU.
 *
 * Rules from Sony's VFPU manuals (PSP SDK hardware manuals, not publicly
 * redistributed) that these loops follow (page = printed page):
 *  - "sv.q ..., wb" to an UNCACHED address goes through the VFPU's own write
 *    buffer (8 x 16 bytes), bypassing the CPU's load/store unit. It is the
 *    fastest way to write memory, and the software must keep coherency itself
 *    (Users Manual 2.5, p18).
 *  - Errata: lv.q right after sv.q,wb or vflush can load wrong data. Execute
 *    vsync2 immediately before such an lv.q (Users Manual 2.4.1, p16-17;
 *    Instruction Manual p27 and p147).
 *  - Errata: after sv.q,wb, a VFPU instruction that writes a register needs a
 *    vnop in front of it (Users Manual 2.5.1, p18-19; Instruction Manual p27).
 *    lv.q writes a register, so it needs both.
 *  - vflush drains the write buffer before the data counts as written
 *    (Users Manual 2.5, p18).
 * Our assembler does not know the vsync2 mnemonic, so it is emitted from its
 * documented encoding 0x486000FF (VFPU Instruction Manual p393).
 */
#define VSYNC2 ".word 0x486000FF\n\t"

/* Copy with the destination written through the normal (cached) path. */
void NO_LIBCALL vfpu_copy(void *dst, const void *src, unsigned n)
{
	__asm__ volatile(
		".set push\n\t.set noreorder\n"
		"1:\n\t"
		"lv.q   C600,  0(%1)\n\t"
		"lv.q   C610, 16(%1)\n\t"
		"lv.q   C620, 32(%1)\n\t"
		"lv.q   C630, 48(%1)\n\t"
		"sv.q   C600,  0(%0)\n\t"
		"sv.q   C610, 16(%0)\n\t"
		"sv.q   C620, 32(%0)\n\t"
		"sv.q   C630, 48(%0)\n\t"
		"addiu  %1, %1, 64\n\t"
		"addiu  %2, %2, -64\n\t"
		"bnez   %2, 1b\n\t"
		"addiu  %0, %0, 64\n\t"          /* delay slot */
		".set pop\n"
		: "+r"(dst), "+r"(src), "+r"(n) : : "memory");
}

/*
 * Copy with the destination written through the VFPU write buffer.
 * dst is the CACHED pointer; the stores go to its uncached alias.
 *
 * Per destination line, before storing through the uncached alias:
 *  - CACHE 0x19 (Hit Invalidate, ALLEGREX Users Manual p56-57) drops any copy of that line the D-cache still
 *    holds. A stale dirty copy would otherwise be written back later, on top
 *    of the new data.
 *  - SYNC lets the CPU's own write-back buffer finish first, so a line the
 *    cache evicted a moment ago cannot reach memory after our stores.
 */
void NO_LIBCALL vfpu_copy_wb(void *dst, const void *src, unsigned n)
{
	void *dst_unc = UNCACHED(dst);
	__asm__ volatile(
		".set push\n\t.set noreorder\n"
		"1:\n\t"
		VSYNC2                           /* lv.q may follow sv.q,wb / vflush */
		"lv.q   C600,  0(%1)\n\t"
		"lv.q   C610, 16(%1)\n\t"
		"lv.q   C620, 32(%1)\n\t"
		"lv.q   C630, 48(%1)\n\t"
		"cache  0x19, 0(%0)\n\t"         /* Hit Invalidate the cached dst line */
		"sync\n\t"
		"sv.q   C600,  0(%3), wb\n\t"
		"sv.q   C610, 16(%3), wb\n\t"
		"sv.q   C620, 32(%3), wb\n\t"
		"sv.q   C630, 48(%3), wb\n\t"
		"vnop\n\t"                       /* before the next register write */
		"addiu  %0, %0, 64\n\t"
		"addiu  %1, %1, 64\n\t"
		"addiu  %3, %3, 64\n\t"
		"addiu  %2, %2, -64\n\t"
		"bnez   %2, 1b\n\t"
		"nop\n\t"                        /* delay slot */
		"vflush\n\t"                     /* drain the write buffer to memory */
		VSYNC2                           /* hold the CPU until it has drained */
		".set pop\n"
		: "+r"(dst), "+r"(src), "+r"(n), "+r"(dst_unc) : : "memory");
}

/* Fill: broadcast v into all four lanes of C600, then store it. */
void NO_LIBCALL vfpu_set(void *dst, unsigned v, unsigned n)
{
	__asm__ volatile(
		".set push\n\t.set noreorder\n\t"
		"mtv    %2, S600\n\t"
		"vmov.q C600, C600[x,x,x,x]\n"
		"1:\n\t"
		"sv.q   C600,  0(%0)\n\t"
		"sv.q   C600, 16(%0)\n\t"
		"sv.q   C600, 32(%0)\n\t"
		"sv.q   C600, 48(%0)\n\t"
		"addiu  %1, %1, -64\n\t"
		"bnez   %1, 1b\n\t"
		"addiu  %0, %0, 64\n\t"          /* delay slot */
		".set pop\n"
		: "+r"(dst), "+r"(n) : "r"(v) : "memory");
}

/* Fill through the VFPU write buffer; same line handling as vfpu_copy_wb.
 * The loop writes no VFPU register, so it needs no vnop inside. */
void NO_LIBCALL vfpu_set_wb(void *dst, unsigned v, unsigned n)
{
	void *dst_unc = UNCACHED(dst);
	__asm__ volatile(
		".set push\n\t.set noreorder\n\t"
		"mtv    %3, S600\n\t"
		"vmov.q C600, C600[x,x,x,x]\n"
		"1:\n\t"
		"cache  0x19, 0(%0)\n\t"         /* Hit Invalidate the cached dst line */
		"sync\n\t"
		"sv.q   C600,  0(%2), wb\n\t"
		"sv.q   C600, 16(%2), wb\n\t"
		"sv.q   C600, 32(%2), wb\n\t"
		"sv.q   C600, 48(%2), wb\n\t"
		"addiu  %0, %0, 64\n\t"
		"addiu  %2, %2, 64\n\t"
		"addiu  %1, %1, -64\n\t"
		"bnez   %1, 1b\n\t"
		"nop\n\t"                        /* delay slot */
		"vflush\n\t"
		VSYNC2
		".set pop\n"
		: "+r"(dst), "+r"(n), "+r"(dst_unc) : "r"(v) : "memory");
}

/* Loads every 16 bytes into VFPU registers and discards them: read bandwidth. */
void NO_LIBCALL vfpu_read(const void *src, unsigned n)
{
	__asm__ volatile(
		".set push\n\t.set noreorder\n"
		"1:\n\t"
		"lv.q   C600,  0(%0)\n\t"
		"lv.q   C610, 16(%0)\n\t"
		"lv.q   C620, 32(%0)\n\t"
		"lv.q   C630, 48(%0)\n\t"
		"addiu  %1, %1, -64\n\t"
		"bnez   %1, 1b\n\t"
		"addiu  %0, %0, 64\n\t"          /* delay slot */
		".set pop\n"
		: "+r"(src), "+r"(n) : : "memory");
}
