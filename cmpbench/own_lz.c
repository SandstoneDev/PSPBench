/*
 * own_lz.c - our own small codecs (MIT, like the rest of PSPBench):
 *
 *   RLE   PackBits-style: control byte c < 128: c + 1 literal bytes follow; c >= 128: the next byte
 *         repeats c - 125 times (3..130).
 *   LZSS  byte-aligned, the classic layout: one flag byte per 8 items (bit = 1: literal byte,
 *         0: match), a match is 2 bytes: 12-bit offset - 1 (1..4096) and 4-bit length - 3 (3..18).
 *   LZSB  bit-packed LZSS in the style of heatshrink (window 2 KB, lookahead 4 bits): 1 tag bit;
 *         literal = 8 bits; match = 11-bit offset - 1 and 4-bit length - 2 (2..17). MSB-first.
 *         Not heatshrink's code or exact bitstream (ours is a fixed parameter set), same design.
 *   delta u16 lanes `stride` bytes apart: w[i] -= w[i - stride/2] (encode, backwards), += (decode).
 *   spa_lz4_decode_ref: the LZ4 decoder of our asset-format draft "SPA v0.1" (MIT, same author), copied
 *         unchanged except for its return values, so CMPBENCH measures that decoder as it is.
 *
 * The LZSS/LZSB compressors find matches with a 3-byte hash and a chain of earlier positions
 * (at most 32 candidates tried): good enough for a ratio row, not tuned for speed.
 */
#include <string.h>
#include "cmpbench.h"

/* ------------------------------------------------------------------ RLE */
int rle_compress(const uint8_t *s, uint32_t n, uint8_t *d, uint32_t cap)
{
	uint32_t i = 0, o = 0;
	while (i < n) {
		uint32_t r = 1;
		while (i + r < n && r < 130 && s[i + r] == s[i]) r++;
		if (r >= 3) {
			if (o + 2 > cap) return -1;
			d[o++] = (uint8_t)(r + 125);
			d[o++] = s[i];
			i += r;
			continue;
		}
		/* a literal run: up to 128 bytes, stops before a run of 3 */
		uint32_t start = i, len = 0;
		while (i < n && len < 128) {
			if (i + 2 < n && s[i] == s[i + 1] && s[i] == s[i + 2]) break;
			i++;
			len++;
		}
		if (o + 1 + len > cap) return -1;
		d[o++] = (uint8_t)(len - 1);
		memcpy(d + o, s + start, len);
		o += len;
	}
	return (int)o;
}

int rle_decompress(const uint8_t *s, uint32_t n, uint8_t *d, uint32_t cap)
{
	const uint8_t *ip = s, *iend = s + n;
	uint8_t *op = d, *oend = d + cap;
	while (ip < iend) {
		uint32_t c = *ip++;
		if (c < 128) {
			uint32_t len = c + 1;
			if (len > (uint32_t)(iend - ip) || len > (uint32_t)(oend - op)) return -1;
			memcpy(op, ip, len);
			op += len;
			ip += len;
		} else {
			uint32_t len = c - 125;
			if (ip >= iend || len > (uint32_t)(oend - op)) return -1;
			memset(op, *ip++, len);
			op += len;
		}
	}
	return (int)(op - d);
}

/* ------------------------------------------------------------------ match finder (LZSS, LZSB) */
#define HASH_BITS 13
static int32_t g_head[1 << HASH_BITS];
static int32_t g_prev[DATA_BYTES];          /* previous position with the same hash */

static inline uint32_t h3(const uint8_t *p) { return ((p[0] << 16 | p[1] << 8 | p[2]) * 2654435761u) >> (32 - HASH_BITS); }

static void mf_reset(void)
{
	for (int i = 0; i < (1 << HASH_BITS); i++) g_head[i] = -1;
}
static inline void mf_insert(const uint8_t *s, uint32_t pos, uint32_t n)
{
	if (pos + 3 > n || pos >= DATA_BYTES) return;
	uint32_t h = h3(s + pos);
	g_prev[pos] = g_head[h];
	g_head[h] = (int32_t)pos;
}
/* longest match for s[pos..] at distance 1..window, length <= maxlen; returns length, *off = distance */
static uint32_t mf_find(const uint8_t *s, uint32_t pos, uint32_t n, uint32_t window, uint32_t maxlen, uint32_t *off)
{
	uint32_t best = 0;
	if (pos + 3 > n) return 0;
	if (maxlen > n - pos) maxlen = n - pos;
	int32_t cand = g_head[h3(s + pos)];
	for (int tries = 0; cand >= 0 && tries < 32; tries++, cand = g_prev[cand]) {
		uint32_t dist = pos - (uint32_t)cand;
		if (dist > window) break;
		uint32_t l = 0;
		while (l < maxlen && s[cand + l] == s[pos + l]) l++;
		if (l > best) { best = l; *off = dist; if (l == maxlen) break; }
	}
	return best;
}

/* ------------------------------------------------------------------ LZSS (byte-aligned) */
int lzss_compress(const uint8_t *s, uint32_t n, uint8_t *d, uint32_t cap)
{
	uint32_t i = 0, o = 0, flagpos = 0;
	int bit = 8;
	if (n > DATA_BYTES) return -2;
	mf_reset();
	while (i < n) {
		if (bit == 8) {
			if (o + 1 > cap) return -1;
			flagpos = o;
			d[o++] = 0;
			bit = 0;
		}
		uint32_t off = 0, len = mf_find(s, i, n, 4096, 18, &off);
		if (len >= 3) {
			if (o + 2 > cap) return -1;
			d[o++] = (uint8_t)(off - 1);
			d[o++] = (uint8_t)(((off - 1) >> 8 << 4) | (len - 3));
			for (uint32_t k = 0; k < len; k++) mf_insert(s, i + k, n);
			i += len;
		} else {
			if (o + 1 > cap) return -1;
			d[flagpos] |= (uint8_t)(1u << bit);
			d[o++] = s[i];
			mf_insert(s, i, n);
			i++;
		}
		bit++;
	}
	return (int)o;
}

int lzss_decompress(const uint8_t *s, uint32_t n, uint8_t *d, uint32_t cap)
{
	const uint8_t *ip = s, *iend = s + n;
	uint8_t *op = d, *oend = d + cap;
	while (ip < iend) {
		uint32_t flags = *ip++;
		for (int b = 0; b < 8 && ip < iend; b++, flags >>= 1) {
			if (flags & 1) {
				if (op >= oend) return -1;
				*op++ = *ip++;
			} else {
				if (iend - ip < 2) return -1;
				uint32_t off = ((uint32_t)ip[0] | ((uint32_t)(ip[1] >> 4) << 8)) + 1, len = (ip[1] & 15u) + 3;
				ip += 2;
				if (off > (uint32_t)(op - d) || len > (uint32_t)(oend - op)) return -1;
				const uint8_t *m = op - off;
				while (len--) *op++ = *m++;
			}
		}
	}
	return (int)(op - d);
}

/* ------------------------------------------------------------------ LZSB (bit-packed, heatshrink-style) */
#define SB_W 11
#define SB_L 4

typedef struct { uint8_t *d; uint32_t cap, o; uint32_t acc; int nb; } BitW;
static int bw_put(BitW *w, uint32_t v, int bits)
{
	w->acc = (w->acc << bits) | (v & ((1u << bits) - 1));
	w->nb += bits;
	while (w->nb >= 8) {
		if (w->o >= w->cap) return -1;
		w->nb -= 8;
		w->d[w->o++] = (uint8_t)(w->acc >> w->nb);
	}
	return 0;
}

int lzsb_compress(const uint8_t *s, uint32_t n, uint8_t *d, uint32_t cap)
{
	BitW w = { d, cap, 0, 0, 0 };
	uint32_t i = 0;
	if (n > DATA_BYTES) return -2;
	mf_reset();
	while (i < n) {
		uint32_t off = 0, len = mf_find(s, i, n, 1u << SB_W, (1u << SB_L) + 1, &off);
		if (len >= 2 && !(len == 2 && off > 256)) {   /* 16 bits per match: a 2-byte match only pays if near */
			if (bw_put(&w, 0, 1) || bw_put(&w, off - 1, SB_W) || bw_put(&w, len - 2, SB_L)) return -1;
			for (uint32_t k = 0; k < len; k++) mf_insert(s, i + k, n);
			i += len;
		} else {
			if (bw_put(&w, 1, 1) || bw_put(&w, s[i], 8)) return -1;
			mf_insert(s, i, n);
			i++;
		}
	}
	if (w.nb) {                         /* pad the last byte with 0 bits: a 0 tag + short field = no item */
		if (w.o >= cap) return -1;
		d[w.o++] = (uint8_t)(w.acc << (8 - w.nb));
	}
	return (int)w.o;
}

int lzsb_decompress(const uint8_t *s, uint32_t n, uint8_t *d, uint32_t cap)
{
	const uint8_t *ip = s, *iend = s + n;
	uint8_t *op = d, *oend = d + cap;
	uint32_t acc = 0;
	int nb = 0;
#define NEED(k) do { while (nb < (k)) { if (ip >= iend) goto done; acc = (acc << 8) | *ip++; nb += 8; } } while (0)
#define TAKE(k) ((acc >> (nb -= (k))) & ((1u << (k)) - 1))
	for (;;) {
		NEED(1);
		if (TAKE(1)) {
			NEED(8);
			if (op >= oend) return -1;
			*op++ = (uint8_t)TAKE(8);
		} else {
			NEED(SB_W + SB_L);
			uint32_t off = TAKE(SB_W) + 1, len = TAKE(SB_L) + 2;
			if (off > (uint32_t)(op - d) || len > (uint32_t)(oend - op)) return -1;
			const uint8_t *m = op - off;
			while (len--) *op++ = *m++;
		}
	}
done:
	return (int)(op - d);
#undef NEED
#undef TAKE
}

/* ------------------------------------------------------------------ delta filter */
void delta_encode(uint8_t *buf, uint32_t n, unsigned stride)
{
	uint16_t *w = (uint16_t *)buf;
	uint32_t k = stride / 2, nw = n / 2;
	if (!k) return;
	for (uint32_t i = nw; i-- > k;) w[i] = (uint16_t)(w[i] - w[i - k]);
}

void delta_decode(uint8_t *buf, uint32_t n, unsigned stride)
{
	uint16_t *w = (uint16_t *)buf;
	uint32_t k = stride / 2, nw = n / 2;
	if (!k) return;
	uint32_t i = k;
	/* 4 lanes per step when the lag allows it (k >= 4): the adds are independent */
	if (k >= 4)
		for (; i + 4 <= nw; i += 4) {
			w[i] = (uint16_t)(w[i] + w[i - k]);
			w[i + 1] = (uint16_t)(w[i + 1] + w[i + 1 - k]);
			w[i + 2] = (uint16_t)(w[i + 2] + w[i + 2 - k]);
			w[i + 3] = (uint16_t)(w[i + 3] + w[i + 3 - k]);
		}
	for (; i < nw; i++) w[i] = (uint16_t)(w[i] + w[i - k]);
}

/* ------------------------------------------------------------------ SPA v0.1 reference decoder
 * From our asset-format draft "SPA v0.1" (MIT, same author), unchanged but for the return values
 * (SPA_E_LZ4 -> -1, SPA_OK -> bytes written). Byte-exact, in-place safe, uses memcpy per run. */
int spa_lz4_decode_ref(const uint8_t *src, uint32_t src_len, uint8_t *dst, uint32_t dst_len)
{
	const uint8_t *ip = src, *const iend = src + src_len;
	uint8_t *op = dst, *const oend = dst + dst_len;
	for (;;) {
		uint32_t lit, ml, off;
		unsigned token;
		if (ip >= iend) return -1;
		token = *ip++;
		lit = token >> 4;
		if (lit == 15) {
			unsigned s;
			do {
				if (ip >= iend) return -1;
				s = *ip++;
				lit += s;
			} while (s == 255);
		}
		if (lit > (uint32_t)(oend - op) || lit > (uint32_t)(iend - ip)) return -1;
		if (op + lit <= ip || op >= iend) {
			uint32_t k;
			if (op + lit <= ip && ((uintptr_t)op & 3) == 0 && ((uintptr_t)ip & 3) == 0) {
				memcpy(op, ip, lit);
			} else {
				for (k = 0; k < lit; ++k) op[k] = ip[k];
			}
		} else {
			uint32_t k;
			if (op > ip) return -1;
			for (k = 0; k < lit; ++k) op[k] = ip[k];
		}
		op += lit;
		ip += lit;
		if (ip >= iend) break;
		if (iend - ip < 2) return -1;
		off = (uint32_t)ip[0] | ((uint32_t)ip[1] << 8);
		ip += 2;
		if (off == 0 || off > (uint32_t)(op - dst)) return -1;
		ml = token & 15;
		if (ml == 15) {
			unsigned s;
			do {
				if (ip >= iend) return -1;
				s = *ip++;
				ml += s;
			} while (s == 255);
		}
		ml += 4;
		if (ml > (uint32_t)(oend - op)) return -1;
		if (!(op + ml <= ip || op >= iend)) return -1;
		{
			const uint8_t *m = op - off;
			uint32_t k;
			if (off >= ml && off >= 4) memcpy(op, m, ml);
			else for (k = 0; k < ml; ++k) op[k] = m[k];
			op += ml;
		}
	}
	return op == oend ? (int)(op - dst) : -1;
}
