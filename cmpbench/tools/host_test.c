/*
 * host_test.c - checks the PSP-independent parts of CMPBENCH on a PC (Linux/WSL gcc):
 *   - the data generators run and give the same CRCs every time (printed; compare with the PSP log);
 *   - every own codec round-trips every data set;
 *   - lz4own_decode (and the SPA reference decoder) decode reference LZ4 blocks byte-exactly, at
 *     block sizes 1K..256K, fast and HC, and survive truncated and corrupted input with no write past
 *     cap (guard zone). The reference blocks come from the official LZ4 library through python-lz4:
 *       ./host_test dump  -> data_<id>.bin;  python3 mk_lz4_vectors.py -> vec_<id>.bin;  ./host_test
 * Build: gcc -O2 -I.. -o host_test host_test.c ../data.c ../own_lz.c
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdarg.h>
#include "cmpbench.h"
#include "lz4own.h"

void *xalloc(uint32_t n) { void *p = NULL; return posix_memalign(&p, 64, n) ? NULL : p; }
uint32_t crc32_buf(const uint8_t *p, uint32_t n)
{
	uint32_t c = 0xFFFFFFFFu;
	for (uint32_t i = 0; i < n; i++) {
		c ^= p[i];
		for (int k = 0; k < 8; k++) c = (c >> 1) ^ (0xEDB88320u & -(c & 1));
	}
	return ~c;
}

static int fails;
#define CHECK(c, ...) do { if (!(c)) { fails++; printf("FAIL: " __VA_ARGS__); printf("\n"); } } while (0)

typedef int (*Fn)(const uint8_t *, uint32_t, uint8_t *, uint32_t);

static void roundtrip(const char *name, Fn c, Fn d, const uint8_t *src, uint32_t n, const char *did)
{
	uint8_t *cb = malloc(n * 2 + 4096), *db = malloc(n + 64);
	int cs = c(src, n, cb, n * 2 + 4096);
	CHECK(cs > 0, "%s compress %s rc %d", name, did, cs);
	if (cs <= 0) return;
	memset(db, 0xAA, n + 64);
	int ds = d(cb, (uint32_t)cs, db, n);
	CHECK(ds == (int)n && !memcmp(db, src, n), "%s roundtrip %s (ds %d)", name, did, ds);
	for (int i = 0; i < 64; i++) CHECK(db[n + i] == 0xAA, "%s wrote past cap", name);
	printf("  %-6s %-6s %6.1f%%\n", name, did, 100.0 * cs / n);
	free(cb); free(db);
}

static void lz4own_checks(const uint8_t *src, uint32_t n, const char *did)
{
	char name[64];
	snprintf(name, sizeof name, "vec_%s.bin", did);
	FILE *f = fopen(name, "rb");
	CHECK(f != NULL, "missing %s (run mk_lz4_vectors.py)", name);
	if (!f) return;
	uint32_t hdr[4], blocks = 0;
	/* records: hc, block size, offset in the data, compressed length, then the block */
	while (fread(hdr, 4, 4, f) == 4) {
		uint32_t hc = hdr[0], bs = hdr[1], o = hdr[2], cs = hdr[3];
		uint32_t len = n - o < bs ? n - o : bs;
		uint8_t *cb = malloc(cs + 1), *db = malloc(len + 64);
		if (fread(cb, 1, cs, f) != cs) { CHECK(0, "short vector"); break; }
		memset(db, 0xAA, len + 64);
		int ds = lz4own_decode(cb, cs, db, len);
		CHECK(ds == (int)len && !memcmp(db, src + o, len), "lz4own %s hc%u bs%u off%u ds %d", did, hc, bs, o, ds);
		for (int i = 0; i < 64; i++) if (db[len + i] != 0xAA) { CHECK(0, "lz4own past cap %s", did); break; }
		memset(db, 0xAA, len + 64);
		int ad = lz4own_decode_aligned(cb, cs, db, len);
		CHECK(ad == (int)len && !memcmp(db, src + o, len), "lz4own_aligned %s hc%u bs%u off%u ad %d", did, hc, bs, o, ad);
		for (int i = 0; i < 64; i++) if (db[len + i] != 0xAA) { CHECK(0, "aligned past cap %s", did); break; }
		if (o == 0 && bs == 4096)
			for (uint32_t t = 1; t < cs; t += 1 + cs / 97) {
				memset(db, 0xAA, len + 64);
				int r = lz4own_decode_aligned(cb, t, db, len);
				CHECK(r <= (int)len, "aligned trunc");
				for (int i = 0; i < 64; i++) if (db[len + i] != 0xAA) { CHECK(0, "aligned trunc past cap"); break; }
			}
		if (o == 0 && bs == 4096)
			for (uint32_t t = 0; t < cs; t += 1 + cs / 211) {
				uint8_t keep = cb[t];
				cb[t] ^= 0x5A;
				memset(db, 0xAA, len + 64);
				(void)lz4own_decode_aligned(cb, cs, db, len);
				for (int i = 0; i < 64; i++) if (db[len + i] != 0xAA) { CHECK(0, "aligned corrupt past cap"); break; }
				cb[t] = keep;
			}
		int sd = spa_lz4_decode_ref(cb, cs, db, len);
		CHECK(sd == (int)len && !memcmp(db, src + o, len), "spa_ref %s hc%u bs%u", did, hc, bs);
		if (o == 0 && bs == 4096) {
			for (uint32_t t = 1; t < cs; t += 1 + cs / 97) {
				memset(db, 0xAA, len + 64);
				int r = lz4own_decode(cb, t, db, len);
				CHECK(r <= (int)len, "trunc");
				for (int i = 0; i < 64; i++) if (db[len + i] != 0xAA) { CHECK(0, "trunc past cap"); break; }
			}
			for (uint32_t t = 0; t < cs; t += 1 + cs / 211) {
				uint8_t keep = cb[t];
				cb[t] ^= 0x5A;
				memset(db, 0xAA, len + 64);
				(void)lz4own_decode(cb, cs, db, len);
				for (int i = 0; i < 64; i++) if (db[len + i] != 0xAA) { CHECK(0, "corrupt past cap"); break; }
				cb[t] = keep;
			}
		}
		free(cb); free(db);
		blocks++;
	}
	fclose(f);
	CHECK(blocks > 0, "no vectors for %s", did);
}

int main(int argc, char **argv)
{
	int dump = argc > 1 && !strcmp(argv[1], "dump");
	if (data_generate()) { printf("data_generate failed\n"); return 1; }
	for (int d = 0; d < D_COUNT; d++) {
		printf("%-6s crc %08x  %s\n", g_data[d].id, g_data[d].crc, g_data[d].desc);
		if (dump) {
		char name[64];
		snprintf(name, sizeof name, "data_%s.bin", g_data[d].id);
		FILE *f = fopen(name, "wb");
		fwrite(g_data[d].buf, 1, DATA_BYTES, f);
		fclose(f);
		}
	}
	if (dump) return 0;
	uint32_t crc0 = g_data[0].crc;
	for (int d = 0; d < D_COUNT; d++) {
		const uint8_t *s = g_data[d].buf;
		roundtrip("rle", rle_compress, rle_decompress, s, DATA_BYTES, g_data[d].id);
		roundtrip("lzss", lzss_compress, lzss_decompress, s, DATA_BYTES, g_data[d].id);
		roundtrip("lzsb", lzsb_compress, lzsb_decompress, s, DATA_BYTES, g_data[d].id);
		lz4own_checks(s, DATA_BYTES, g_data[d].id);
		/* delta round trip */
		uint8_t *t = malloc(DATA_BYTES);
		memcpy(t, s, DATA_BYTES);
		delta_encode(t, DATA_BYTES, g_data[d].stride ? g_data[d].stride : 6);
		delta_decode(t, DATA_BYTES, g_data[d].stride ? g_data[d].stride : 6);
		CHECK(!memcmp(t, s, DATA_BYTES), "delta %s", g_data[d].id);
		free(t);
	}
	/* determinism: generate again */
	data_generate();
	CHECK(g_data[0].crc == crc0, "data not deterministic");
	printf("%s (%d failures)\n", fails ? "FAILED" : "ALL PASS", fails);
	return fails != 0;
}
