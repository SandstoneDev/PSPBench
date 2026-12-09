/*
 * lz4own.h - our own LZ4 *block* decoder, written for the Allegrex (PSP CPU and Media Engine).
 *
 * Header only and self-contained (no libc, no global data, no function pointers), so that me_work.c
 * can include it and the Media Engine runs exactly the code the main CPU runs.
 *
 * Format: the public LZ4 block format (sequences of token, literals, 16-bit offset, match). Every
 * length and offset is checked: it never reads outside [src, src + n) and never writes outside
 * [dst, dst + cap). It returns the number of bytes written, or a negative error.
 *
 * Speed tricks, all plain C:
 *   - copies move 8 bytes per step through unaligned word loads/stores (lwl/lwr, swl/swr), which
 *     GCC emits for the packed struct below; the Allegrex has no unaligned trap for these;
 *   - short literal runs (<= 16, the common case) and matches are copied as whole 8-byte chunks
 *     that may run past the end of the run ("wild copy") as long as they stay inside dst + cap:
 *     the bytes beyond the run are rewritten by the next sequence anyway;
 *   - overlapping matches with offset < 8 (runs, small periods) are first spread to 8 bytes.
 * NOT for in-place decoding (output inside the input buffer): the wild copy may write up to 7 bytes
 * past a run, which in place could overwrite input not yet read. The SPA format decodes in place and
 * needs a decoder without wild copies, or a larger in-place margin.
 */
#ifndef LZ4OWN_H
#define LZ4OWN_H

#include <stdint.h>

typedef struct { uint32_t v; } __attribute__((packed, may_alias)) lz4o_u32u;

static inline uint32_t lz4o_ld(const uint8_t *p) { return ((const lz4o_u32u *)p)->v; }
static inline void lz4o_st(uint8_t *p, uint32_t v) { ((lz4o_u32u *)p)->v = v; }
static inline void lz4o_copy8(uint8_t *d, const uint8_t *s)
{
	uint32_t a = lz4o_ld(s), b = lz4o_ld(s + 4);
	lz4o_st(d, a);
	lz4o_st(d + 4, b);
}

#define LZ4O_E_INPUT  (-1)    /* truncated input */
#define LZ4O_E_OUTPUT (-2)    /* output larger than cap */
#define LZ4O_E_OFFSET (-3)    /* offset 0 or before the start of dst */

static inline int lz4own_decode(const uint8_t *src, uint32_t n, uint8_t *dst, uint32_t cap)
{
	const uint8_t *ip = src;
	const uint8_t *const iend = src + n;
	uint8_t *op = dst;
	uint8_t *const oend = dst + cap;

	for (;;) {
		if (ip >= iend) return LZ4O_E_INPUT;
		uint32_t token = *ip++;
		uint32_t lit = token >> 4;

		/* ---- literals */
		if (lit < 15 && (uint32_t)(iend - ip) >= 16 + 2 && (uint32_t)(oend - op) >= 16) {
			/* fast path: copy 16 bytes, keep `lit` of them */
			lz4o_copy8(op, ip);
			lz4o_copy8(op + 8, ip + 8);
			op += lit;
			ip += lit;
		} else {
			if (lit == 15) {
				uint32_t s;
				do {
					if (ip >= iend) return LZ4O_E_INPUT;
					s = *ip++;
					lit += s;
				} while (s == 255);
			}
			if (lit > (uint32_t)(iend - ip)) return LZ4O_E_INPUT;
			if (lit > (uint32_t)(oend - op)) return LZ4O_E_OUTPUT;
			uint8_t *e = op + lit;
			if ((uint32_t)(oend - e) >= 8 && (uint32_t)(iend - (ip + lit)) >= 8) {
				do { lz4o_copy8(op, ip); op += 8; ip += 8; } while (op < e);
				ip -= op - e;
				op = e;
			} else {
				while (op < e) *op++ = *ip++;
			}
		}
		if (ip >= iend) break;                       /* the last sequence has literals only */

		/* ---- match */
		if ((uint32_t)(iend - ip) < 2) return LZ4O_E_INPUT;
		uint32_t off = (uint32_t)ip[0] | ((uint32_t)ip[1] << 8);
		ip += 2;
		if (off == 0 || off > (uint32_t)(op - dst)) return LZ4O_E_OFFSET;
		uint32_t ml = token & 15;
		if (ml == 15) {
			uint32_t s;
			do {
				if (ip >= iend) return LZ4O_E_INPUT;
				s = *ip++;
				ml += s;
			} while (s == 255);
		}
		ml += 4;
		if (ml > (uint32_t)(oend - op)) return LZ4O_E_OUTPUT;
		const uint8_t *m = op - off;
		uint8_t *e = op + ml;
		if ((uint32_t)(oend - e) >= 8) {
			if (off >= 8) {
				do { lz4o_copy8(op, m); op += 8; m += 8; } while (op < e);
			} else {
				/* spread the first 8 bytes byte by byte (they overlap), then the period is 8-aligned:
				   copying from op - 8k keeps the pattern; use the smallest multiple of off that is >= 8 */
				for (int i = 0; i < 8; i++) op[i] = m[i];
				uint32_t step = off;
				while (step < 8) step += off;
				m = op + 8 - step;
				op += 8;
				while (op < e) { lz4o_copy8(op, m); op += 8; m += 8; }
			}
			op = e;
		} else {
			while (op < e) *op++ = *m++;
		}
	}
	return (int)(op - dst);
}

/*
 * lz4own_decode_aligned - the same format, but every store is a whole, 4-byte-aligned word (`sw`).
 *
 * Why (CMPBENCH build 4): on a PSP-3008 the Media Engine took a data bus error on the first `swl` of
 * lz4own_decode while writing its output (builds 2 and 3); its loads (`lbu`, `lwl/lwr`) worked. Until the probes
 * of T5 say which access the ME cannot do, the ME uses this decoder, which never issues a partial store.
 * Output bytes are collected in a register and stored a word at a time; a match that reaches into the bytes not
 * yet stored reads them from that register. dst must be 4-byte aligned and the output size a multiple of 4.
 * Loads may be unaligned (lwl/lwr through the packed struct above). Same checks and return values as above.
 */
static inline int lz4own_decode_aligned(const uint8_t *src, uint32_t n, uint8_t *dst, uint32_t cap)
{
	const uint8_t *ip = src;
	const uint8_t *const iend = src + n;
	uint32_t *wp = (uint32_t *)dst;                   /* next word to store */
	uint32_t pos = 0;                                 /* output bytes produced (stored + pending) */
	uint32_t acc = 0;                                 /* pending bytes, little-endian */
	uint32_t nacc = 0;                                /* how many: 0..3 */
	if (((uintptr_t)dst & 3u) || (cap & 3u)) return LZ4O_E_OUTPUT;

#define LZ4A_PUT(b) do { acc |= (uint32_t)(b) << (nacc * 8u); if (++nacc == 4u) { *wp++ = acc; acc = 0; nacc = 0; } pos++; } while (0)
/* byte at output position p (< pos): from memory if stored, else from the pending register */
#define LZ4A_GET(p) ((p) >= pos - nacc ? (uint8_t)(acc >> (((p) - (pos - nacc)) * 8u)) : dst[(p)])

	for (;;) {
		if (ip >= iend) return LZ4O_E_INPUT;
		uint32_t token = *ip++;
		uint32_t lit = token >> 4;
		if (lit == 15) {
			uint32_t s;
			do {
				if (ip >= iend) return LZ4O_E_INPUT;
				s = *ip++;
				lit += s;
			} while (s == 255);
		}
		if (lit > (uint32_t)(iend - ip)) return LZ4O_E_INPUT;
		if (lit > cap - pos) return LZ4O_E_OUTPUT;
		/* literals: bytes until the word is aligned, then whole words (unaligned load, aligned store) */
		while (lit && nacc) { LZ4A_PUT(*ip); ip++; lit--; }
		while (lit >= 4) { *wp++ = lz4o_ld(ip); ip += 4; pos += 4; lit -= 4; }
		while (lit) { LZ4A_PUT(*ip); ip++; lit--; }
		if (ip >= iend) break;

		if ((uint32_t)(iend - ip) < 2) return LZ4O_E_INPUT;
		uint32_t off = (uint32_t)ip[0] | ((uint32_t)ip[1] << 8);
		ip += 2;
		if (off == 0 || off > pos) return LZ4O_E_OFFSET;
		uint32_t ml = token & 15;
		if (ml == 15) {
			uint32_t s;
			do {
				if (ip >= iend) return LZ4O_E_INPUT;
				s = *ip++;
				ml += s;
			} while (s == 255);
		}
		ml += 4;
		if (ml > cap - pos) return LZ4O_E_OUTPUT;
		while (ml && nacc) { uint32_t p = pos - off; LZ4A_PUT(LZ4A_GET(p)); ml--; }
		/* aligned now: whole words while the source word lies entirely in stored output (off >= 4) */
		if (off >= 4)
			while (ml >= 4) { *wp++ = lz4o_ld(dst + (pos - off)); pos += 4; ml -= 4; }
		while (ml) { uint32_t p = pos - off; LZ4A_PUT(LZ4A_GET(p)); ml--; }
	}
	if (nacc) return LZ4O_E_OUTPUT;                   /* output size not a multiple of 4 */
	return (int)pos;
#undef LZ4A_PUT
#undef LZ4A_GET
}

#endif
