/*
 * Reads from data/big.bin: the mscache probe, sequential reads by block size,
 * stdio reads with different buffers, random reads, and seeks.
 * The file is opened once per test, outside the timed part: these rows measure
 * requests and bytes, not opens (tests_open.c measures those).
 */
#include <pspkernel.h>
#include <stdio.h>
#include <string.h>
#include "msbench.h"

int g_probe_window = -1;

static SceUID open_big_file(Row *row)
{
	char path[256];
	SceUID fd;
	data_path(path, "big.bin");
	fd = sceIoOpen(path, PSP_O_RDONLY, 0);
	if (fd < 0)
		row_fail(row, fd);
	return fd;
}

/* Bytes per sequential run: 2048 requests, at least 1 MiB (enough to time), at most 8 MiB (keeps the run short). */
unsigned int seq_run_bytes(unsigned int block)
{
	unsigned int bytes = block * 2048u;
	if (bytes < (1u << 20))
		bytes = 1u << 20;
	if (bytes > (8u << 20))
		bytes = 8u << 20;
	return bytes;
}

/* Each run reads a different part of the file, so a small cache cannot serve a run from the previous one. */
static unsigned int seq_run_start(int k, unsigned int bytes)
{
	unsigned int start = (k * bytes) % BIG_FILE_SIZE;
	return (start + bytes > BIG_FILE_SIZE) ? 0 : start;
}

/* Reads `bytes` from `start` in `block`-sized sceIoRead calls into `dst`. Returns the time in us. */
unsigned int timed_seq_read(Row *row, SceUID fd, unsigned int start, unsigned int bytes,
                            unsigned int block, unsigned char *dst)
{
	unsigned int offset, t0;
	sceIoLseek(fd, start, PSP_SEEK_SET);      /* free: the seek cost arrives with the first read */
	t0 = now_us();
	for (offset = 0; offset < bytes; offset += block) {
		int n = sceIoRead(fd, dst, block);
		if (n != (int)block) {
			row_fail(row, n < 0 ? n : ERR_SHORT);
			break;
		}
		if (!pattern_matches(dst, start + offset, block))
			++row->bad;
	}
	return now_us() - t0;
}

/*
 * MC: which ARK mscache window is really active.
 * ARK's mscache (SystemControl/src/msstor_cache.c) is one read buffer under the FAT layer:
 * a read miss of up to cacheSize bytes fetches a whole window from that position, and the
 * following reads inside the window are memcpy hits. So 512 B sequential reads through a
 * 4K/8K/16K cache show one slow read every 8/16/32 reads. We time each read and report the
 * median gap between slow ones. The setting only applies at boot, so if SETTINGS.TXT says 8k
 * while this says 16K, the PSP was not rebooted after the change.
 */
#define PROBE_READS 512
static unsigned int probe_one_run(Row *row, SceUID fd, int k, int *slow_count, unsigned int *fast_us,
                                  unsigned int *slow_avg_us, int *reads_ok)
{
	static unsigned int times[PROBE_READS], sorted[PROBE_READS], gaps[PROBE_READS];
	const unsigned int start = (20u << 20) + k * (1u << 20);
	unsigned long long slow_sum = 0;
	unsigned int total = 0, threshold;
	int i, reads = 0, slow = 0, gap_count = 0, last_slow = -1;

	sceIoLseek(fd, start, PSP_SEEK_SET);
	for (i = 0; i < PROBE_READS; ++i) {
		unsigned int t0 = now_us();
		int n = sceIoRead(fd, g_io_buf, 512);
		times[i] = now_us() - t0;
		total += times[i];
		if (n != 512) {
			row_fail(row, n < 0 ? n : ERR_SHORT);
			break;
		}
		if (!pattern_matches(g_io_buf, start + i * 512u, 512))
			++row->bad;
		++reads;
	}

	/* "slow" = more than twice the 25th percentile (+30 us against timer noise) */
	memcpy(sorted, times, sizeof(unsigned int) * reads);
	sort_values(sorted, reads);
	*fast_us = reads ? sorted[reads / 4] : 0;
	threshold = *fast_us * 2 + 30;
	for (i = 1; i < reads; ++i) {             /* read 0 is always a miss: skip it */
		if (times[i] <= threshold)
			continue;
		++slow;
		slow_sum += times[i];
		if (last_slow >= 0)
			gaps[gap_count++] = (unsigned int)(i - last_slow);
		last_slow = i;
	}
	*slow_count = slow;
	*slow_avg_us = slow ? (unsigned int)(slow_sum / slow) : 0;
	*reads_ok = (reads == PROBE_READS);
	if (k == 0)
		row->first_us = times[0];
	row_run_done(row, k, total);
	return gap_count >= 3 ? median_of(gaps, gap_count) * 512u : 0;   /* window in bytes, 0 = no pattern */
}

void test_mscache_probe(Row *row)
{
	unsigned int windows[RUNS], sorted[RUNS], fast_us = 0, slow_avg_us = 0;
	int k, slow_count = 0, reads_ok = 1;
	SceUID fd = open_big_file(row);
	if (fd < 0)
		return;
	row->ops = PROBE_READS;
	row->bytes = PROBE_READS * 512;
	for (k = 0; k < RUNS && !g_exit_requested && reads_ok; ++k)
		windows[k] = probe_one_run(row, fd, k, &slow_count, &fast_us, &slow_avg_us, &reads_ok);
	sceIoClose(fd);
	if (row->runs_done == 0)
		return;

	memcpy(sorted, windows, sizeof(unsigned int) * row->runs_done);
	g_probe_window = (int)median_of(sorted, row->runs_done);
	snprintf(row->extra, sizeof(row->extra), "window_med=%d windows=", g_probe_window);
	for (k = 0; k < row->runs_done; ++k)
		str_append(row->extra, sizeof(row->extra), "%s%u", k ? "/" : "", windows[k]);
	str_append(row->extra, sizeof(row->extra),
	           " last_run: slow=%d fast_p25_us=%u slow_avg_us=%u (0 = no periodic pattern)",
	           slow_count, fast_us, slow_avg_us);
}

/* S512..S1M, S64U: sequential sceIoRead with block size `size`. BUFFER_ODD_ADDRESS reads into buf+1. */
void test_seq_read(Row *row)
{
	unsigned char *dst = g_io_buf + (row->variant == BUFFER_ODD_ADDRESS ? 1 : 0);
	SceUID fd;
	int k;
	row->bytes = seq_run_bytes(row->size);
	row->ops = row->bytes / row->size;
	fd = open_big_file(row);
	if (fd < 0)
		return;
	for (k = 0; k < RUNS && !g_exit_requested; ++k) {
		row_run_done(row, k, timed_seq_read(row, fd, seq_run_start(k, row->bytes), row->bytes, row->size, dst));
		if (k == 0)
			row->first_us = row->us[0] / row->ops;
	}
	sceIoClose(fd);
}

/* F0..F256: sequential 4 KB freads, 4 MiB per run. size = setvbuf size, 0 = newlib's default buffer. */
void test_seq_fread(Row *row)
{
	const unsigned int chunk = 4096, bytes = 4u << 20;
	char path[256];
	int k;
	data_path(path, "big.bin");
	row->bytes = bytes;
	row->ops = bytes / chunk;
	for (k = 0; k < RUNS && !g_exit_requested; ++k) {
		unsigned int start = k * bytes, offset, t0;
		FILE *f = fopen(path, "rb");
		if (!f) {
			row_fail(row, ERR_NOT_FOUND);
			return;
		}
		if (row->size)
			setvbuf(f, (char *)g_stdio_buf, _IOFBF, (size_t)row->size);
		fseek(f, (long)start, SEEK_SET);
		t0 = now_us();
		for (offset = 0; offset < bytes; offset += chunk) {
			if (fread(g_io_buf, 1, chunk, f) != chunk) {
				row_fail(row, ERR_SHORT);
				break;
			}
			if (!pattern_matches(g_io_buf, start + offset, chunk))
				++row->bad;
		}
		row_run_done(row, k, now_us() - t0);
		fclose(f);
		if (k == 0)
			row->first_us = row->us[0] / row->ops;
	}
	snprintf(row->extra, sizeof(row->extra), "vbuf=%u (0 = newlib default), fopen/fseek untimed", row->size);
}

/* A random 4-byte-aligned offset where a `size`-byte blob still fits. */
static unsigned int random_offset(unsigned int *seed, unsigned int size)
{
	return (next_random(seed) % (BIG_FILE_SIZE - size)) & ~3u;
}

/* R1K..R64K: 64 blobs of `size` bytes at random offsets per run; each op = sceIoLseek + sceIoRead. */
void test_random_read(Row *row)
{
	const unsigned int blob = row->size;
	SceUID fd;
	int k, i;
	row->ops = 64;
	row->bytes = blob * row->ops;
	fd = open_big_file(row);
	if (fd < 0)
		return;
	for (k = 0; k < RUNS && !g_exit_requested; ++k) {
		unsigned int seed = 0x1234u + k * 7919u + blob, total = 0;
		for (i = 0; i < row->ops; ++i) {
			unsigned int offset = random_offset(&seed, blob);
			unsigned int t0 = now_us(), dt;
			int n;
			sceIoLseek(fd, offset, PSP_SEEK_SET);
			n = sceIoRead(fd, g_io_buf, blob);
			dt = now_us() - t0;
			if (n != (int)blob)
				row_fail(row, n < 0 ? n : ERR_SHORT);
			else if (!pattern_matches(g_io_buf, offset, blob))
				++row->bad;
			if (k == 0 && i == 0)
				row->first_us = dt;
			total += dt;
		}
		row_run_done(row, k, total);
	}
	sceIoClose(fd);
	snprintf(row->extra, sizeof(row->extra), "random 4-aligned offsets in 32MiB, us/op = seek+read");
}

/* K: sceIoLseek alone, 256 random targets per run. */
void test_seek_only(Row *row)
{
	SceUID fd;
	int k, i;
	row->ops = 256;
	fd = open_big_file(row);
	if (fd < 0)
		return;
	for (k = 0; k < RUNS && !g_exit_requested; ++k) {
		unsigned int seed = 0x777u + k, t0 = now_us();
		for (i = 0; i < row->ops; ++i) {
			SceOff target = (SceOff)(next_random(&seed) % BIG_FILE_SIZE);
			SceOff got = sceIoLseek(fd, target, PSP_SEEK_SET);
			if (got != target)
				row_fail(row, got < 0 ? (int)got : ERR_SHORT);
		}
		row_run_done(row, k, now_us() - t0);
		if (k == 0)
			row->first_us = row->us[0] / row->ops;
	}
	sceIoClose(fd);
}

/*
 * Q256..QNB: random 4 KB blobs through stdio, buffer `size` (0 = _IONBF).
 * The trap this shows: an fseek outside the current buffer window makes the next fread refill
 * the WHOLE buffer, so a 256 KB buffer hauls 64x the bytes you asked for. Compare with R4K.
 */
void test_random_fread(Row *row)
{
	const unsigned int blob = 4096;
	char path[256];
	FILE *f;
	int k, i;
	data_path(path, "big.bin");
	row->ops = 64;
	row->bytes = blob * row->ops;
	f = fopen(path, "rb");
	if (!f) {
		row_fail(row, ERR_NOT_FOUND);
		return;
	}
	if (row->size)
		setvbuf(f, (char *)g_stdio_buf, _IOFBF, (size_t)row->size);
	else
		setvbuf(f, NULL, _IONBF, 0);
	for (k = 0; k < RUNS && !g_exit_requested; ++k) {
		unsigned int seed = 0x4321u + k * 7919u, total = 0;
		for (i = 0; i < row->ops; ++i) {
			unsigned int offset = random_offset(&seed, blob);
			unsigned int t0 = now_us(), dt;
			size_t n;
			fseek(f, (long)offset, SEEK_SET);
			n = fread(g_io_buf, 1, blob, f);
			dt = now_us() - t0;
			if (n != blob)
				row_fail(row, ERR_SHORT);
			else if (!pattern_matches(g_io_buf, offset, blob))
				++row->bad;
			if (k == 0 && i == 0)
				row->first_us = dt;
			total += dt;
		}
		row_run_done(row, k, total);
	}
	fclose(f);
	snprintf(row->extra, sizeof(row->extra), "vbuf=%u (0 = _IONBF); compare us/op with R4K", row->size);
}
