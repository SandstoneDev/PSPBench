/*
 * t_stick.c - T6: loading from the Memory Stick, raw against compressed.
 *
 * Three files in <launch>/data/ hold the same 2.5 MB pool (all ten data sets):
 *   pool_raw.bin   as is
 *   pool_lz4.bin   64 KB blocks, LZ4HC 9   } header: "CMPK", block count, block size, then
 *   pool_zst.bin   64 KB blocks, zstd 19   } (count + 1) u32 offsets from the end of the header
 * They are written on the first run (about 10 s of compression, 5 MB of writes) and reused after;
 * TRIANGLE twice on the results screen deletes them. Every load is checked: the output must equal the
 * pool in RAM (CRC), else the row is BAD.
 *
 * Rows (each RUNS times; one open + 256 KB reads into a 64-byte aligned buffer, as MSBENCH found best):
 *   raw            open, read 2.5 MB, close
 *   lz4 serial     open, read the compressed file, close, then decode every block (own decoder)
 *   lz4 overlap    the reads are asynchronous (sceIoReadAsync, async priority raised to 0x10 above
 *                  the main thread's 0x20 - MSBENCH: at the default priority async overlaps 0 %);
 *                  block b is decoded as soon as its bytes have arrived, while the next 256 KB loads
 *   zstd serial / zstd overlap   the same with zstd
 * MB/s here is decompressed (useful) bytes per second of the whole load.
 */
#include <pspkernel.h>
#include <pspiofilemgr.h>
#include <stdlib.h>
#include <string.h>
#include <lz4hc.h>
#define ZSTD_STATIC_LINKING_ONLY
#include <zstd.h>
#include "cmpbench.h"
#include "lz4own.h"

#define POOL (D_COUNT * DATA_BYTES)
#define BLK (64u * KiB)
#define NBLK (POOL / BLK)
#define CHUNK (256u * KiB)
#define HDR_BYTES (16u + (NBLK + 1) * 4u)

static const char *k_files[3] = { "pool_raw.bin", "pool_lz4.bin", "pool_zst.bin" };
static uint8_t *g_pool, *g_file, *g_out;
static uint32_t g_pool_crc;
static ZSTD_DCtx *g_zd;
int g_stick_created = 0;

static int file_size(const char *name)
{
	char p[256];
	SceIoStat st;
	data_path(p, sizeof p, name);
	return sceIoGetstat(p, &st) < 0 ? -1 : (int)st.st_size;
}

/* builds file image `kind` (0 raw, 1 lz4, 2 zstd) into g_file; returns its size */
static int build_image(int kind)
{
	if (kind == 0) { memcpy(g_file, g_pool, POOL); return (int)POOL; }
	uint32_t *h = (uint32_t *)g_file, o = 0;
	h[0] = 0x4B504D43u; h[1] = NBLK; h[2] = BLK; h[3] = (uint32_t)kind;
	uint8_t *body = g_file + HDR_BYTES;
	ZSTD_CCtx *zc = kind == 2 ? ZSTD_createCCtx() : NULL;
	for (uint32_t b = 0; b < NBLK; b++) {
		h[4 + b] = o;
		int cs;
		status("T6 compressing %s block %u/%u", kind == 1 ? "lz4hc" : "zstd19", (unsigned)b + 1, (unsigned)NBLK);
		if (kind == 1) cs = LZ4_compress_HC((const char *)g_pool + b * BLK, (char *)body + o, (int)BLK, (int)(POOL - o), 9);
		else {
			cs = zstd_compress_w16(zc, body + o, POOL - o, g_pool + b * BLK, BLK, 19);
		}
		if (cs <= 0) { if (zc) ZSTD_freeCCtx(zc); return -1; }
		o += (uint32_t)cs;
	}
	h[4 + NBLK] = o;
	if (zc) ZSTD_freeCCtx(zc);
	return (int)(HDR_BYTES + o);
}

static int write_file(int kind)
{
	int n = build_image(kind);
	if (n <= 0) return -1;
	int fd = guarded_open_write(k_files[kind], 1);
	if (fd < 0) return fd;
	int w = 0;
	for (int o = 0; o < n; o += (int)CHUNK) {
		int len = n - o < (int)CHUNK ? n - o : (int)CHUNK;
		int r = sceIoWrite(fd, g_file + o, (SceSize)len);
		if (r != len) { w = -1; break; }
	}
	sceIoClose(fd);
	return w;
}

static int decode_blk(int kind, const uint8_t *body, const uint32_t *offs, uint32_t b)
{
	const uint8_t *s = body + offs[b];
	uint32_t n = offs[b + 1] - offs[b];
	if (kind == 1) return lz4own_decode(s, n, g_out + b * BLK, BLK);
	size_t r = ZSTD_decompressDCtx(g_zd, g_out + b * BLK, BLK, s, n);
	return ZSTD_isError(r) ? -1 : (int)r;
}

/* one load; returns us, or 0 on error. overlap: async reads + decode as blocks arrive. */
static uint32_t load(int kind, int overlap, int *bad)
{
	char p[256];
	data_path(p, sizeof p, k_files[kind]);
	int size = file_size(k_files[kind]);              /* outside the timed part: a real game knows sizes */
	if (size <= 0) { (*bad)++; return 0; }
	uint8_t *dst = kind == 0 ? g_out : g_file;
	dcache_flush_all();
	uint32_t t0 = now_us();
	SceUID fd = sceIoOpen(p, PSP_O_RDONLY, 0);
	if (fd < 0) { (*bad)++; return 0; }
	if (!overlap) {
		for (int o = 0; o < size; o += (int)CHUNK) {
			int len = size - o < (int)CHUNK ? size - o : (int)CHUNK;
			if (sceIoRead(fd, dst + o, (SceSize)len) != len) { (*bad)++; break; }
		}
		sceIoClose(fd);
		if (kind) {
			const uint32_t *h = (const uint32_t *)g_file;
			for (uint32_t b = 0; b < NBLK; b++)
				if (decode_blk(kind, g_file + HDR_BYTES, h + 4, b) != (int)BLK) { (*bad)++; break; }
		}
	} else {
		sceIoChangeAsyncPriority(fd, 0x10);
		uint32_t issued = 0, arrived = 0, b = 0;
		int inflight = 0;
		SceInt64 res;
		const uint32_t *h = (const uint32_t *)g_file;
		while (b < NBLK) {
			if (!inflight && issued < (uint32_t)size) {
				uint32_t len = (uint32_t)size - issued < CHUNK ? (uint32_t)size - issued : CHUNK;
				if (sceIoReadAsync(fd, g_file + issued, len) < 0) { (*bad)++; break; }
				issued += len;
				inflight = 1;
			}
			/* the header must be in before any offset is read */
			uint32_t need = arrived >= HDR_BYTES ? HDR_BYTES + h[4 + b + 1] : HDR_BYTES;
			if (arrived < need || (inflight && sceIoPollAsync(fd, &res) == 0)) {
				if (inflight) {
					if (arrived < need) sceIoWaitAsync(fd, &res);   /* nothing to decode yet: wait */
					arrived += (uint32_t)res;
					inflight = 0;
					if (res <= 0) { (*bad)++; break; }
				} else if (arrived < need) {
					(*bad)++;                                     /* file shorter than its offsets say */
					break;
				}
				continue;
			}
			if (decode_blk(kind, g_file + HDR_BYTES, h + 4, b) != (int)BLK) { (*bad)++; break; }
			b++;
		}
		if (inflight) sceIoWaitAsync(fd, &res);
		sceIoClose(fd);
	}
	uint32_t t = now_us() - t0;
	if (crc32_buf(g_out, POOL) != g_pool_crc) (*bad)++;
	return t;
}

void t_stick(void)
{
	if (!g_stick_on || !g_paths_ok) {
		log_printf("T6 skipped (no_stick.txt or launch path)\n");
		page_begin(8, "T6 Memory Stick");
		page_line(COLOR_GREY, "not run (no_stick.txt)");
		return;
	}
	g_pool = g_arena[1];
	g_file = g_arena[0];                       /* 3008 KB >= POOL + POOL/8 + header */
	g_out = g_arena[2];
	g_zd = ZSTD_createDCtx();
	if (!g_pool || !g_file || !g_out || !g_zd) {
		log_printf("T6 NOT RUN: buffers missing (arena %p %p %p, zstd %p)\n", (void *)g_file, (void *)g_pool, (void *)g_out, (void *)g_zd);
		page_begin(8, "T6 Memory Stick");
		page_line(COLOR_RED, "not run: out of memory (see log)");
		goto out;
	}
	for (int d = 0; d < D_COUNT; d++) memcpy(g_pool + d * DATA_BYTES, g_data[d].buf, DATA_BYTES);
	g_pool_crc = crc32_buf(g_pool, POOL);

	/* create the files once (or when a previous file looks wrong) */
	if (file_size(k_files[0]) != (int)POOL || file_size(k_files[1]) <= 0 || file_size(k_files[2]) <= 0) {
		guarded_mkdir_data();
		g_stick_created = 1;
		for (int k = 0; k < 3; k++) {
			status("T6 writing %s", k_files[k]);
			int r = write_file(k);
			log_printf("T6 create %s: %d\n", k_files[k], r);
		}
	}
	log_printf("T6;row;file_bytes;runs;best_us;median_us;MBps_useful_best;bad\n");
	page_begin(8, "T6 load 2.5 MB from the Memory Stick");
	page_line(COLOR_LIGHT, "row            file KB  best ms  median ms  MB/s useful");
	static const char *names[5] = { "raw", "lz4 serial", "lz4 overlap", "zstd serial", "zstd overlap" };
	static const int kinds[5] = { 0, 1, 1, 2, 2 }, ovl[5] = { 0, 0, 1, 0, 1 };
	for (int r = 0; r < 5 && !g_exit_requested; r++) {
		uint32_t t[RUNS], best = 0xFFFFFFFFu;
		int bad = 0, n = 0;
		for (int i = 0; i < RUNS; i++) {
			status("T6 %s, run %d/%d", names[r], i + 1, RUNS);
			t[n] = load(kinds[r], ovl[r], &bad);
			if (t[n]) { if (t[n] < best) best = t[n]; n++; }
		}
		for (int i = 0; i < n; i++) for (int j = i + 1; j < n; j++) if (t[j] < t[i]) { uint32_t x = t[i]; t[i] = t[j]; t[j] = x; }
		log_printf("T6;%s;%d;%d;%u;%u;%.2f;%d\n", names[r], file_size(k_files[kinds[r]]), n, n ? (unsigned)best : 0u,
		           n ? (unsigned)t[n / 2] : 0u, n ? mbps(POOL, best) : 0.0, bad);
		page_line(bad ? COLOR_RED : COLOR_WHITE, "%-13s %8d %8.1f %10.1f %8.2f", names[r], file_size(k_files[kinds[r]]) / 1024,
		          n ? best / 1000.0 : 0.0, n ? t[n / 2] / 1000.0 : 0.0, n ? mbps(POOL, best) : 0.0);
	}
out:
	if (g_zd) ZSTD_freeDCtx(g_zd);
	g_pool = g_file = g_out = 0;
	g_zd = 0;
}

void stick_delete_files(void)
{
	for (int k = 0; k < 3; k++) log_printf("T6 delete %s: %d\n", k_files[k], guarded_remove(k_files[k]));
}
