/*
 * Does sceIoReadAsync really let the CPU work while the card reads?
 *
 * Setup: 16 blocks of 256 KB. For each block the main thread does CPU work that takes
 * about as long as reading one block (pure register arithmetic, no memory traffic).
 *   AS  serial: read, then work                       -> io + work
 *   AD  sceIoReadAsync, work, sceIoWaitAsync          -> default async priority
 *   AH  the same after sceIoChangeAsyncPriority(fd, 0x10)  (above main's 0x20)
 *   AL  the same with 0x30                                  (below main's 0x20)
 * overlap = how much of the shorter of (io, work) disappeared from the total; 100% = fully hidden.
 *
 * [M] PSP-3008: AD and AL 0%, AH 104%. The PSP scheduler is strictly by priority: an async
 * thread that does not outrank a busy caller never runs until the caller waits.
 */
#include <pspkernel.h>
#include <stdio.h>
#include "msbench.h"

#define BLOCK_SIZE   (256u << 10)
#define BLOCK_COUNT  16

/* Measured by the serial row (AS) and reused by the async rows. */
static unsigned int s_read_block_us = 0;   /* median time to read one block */
static unsigned int s_work_iterations = 0; /* cpu_spin count that takes about as long */
static unsigned int s_work_us = 0;         /* what that work really took */

static void calibrate_work(SceUID fd)
{
	unsigned int times[8], t0;
	int i;
	sceIoLseek(fd, 0, PSP_SEEK_SET);
	for (i = 0; i < 8; ++i) {
		t0 = now_us();
		sceIoRead(fd, g_io_buf, BLOCK_SIZE);
		times[i] = now_us() - t0;
	}
	s_read_block_us = median_of(times, 8);
	/* the 2M-iteration CPU loop took g_cpu_loop_us, so scale it to one block's read time */
	s_work_iterations = (unsigned int)((unsigned long long)s_read_block_us * 2000000ull /
	                                   (g_cpu_loop_us ? g_cpu_loop_us : 1));
	t0 = now_us();
	cpu_spin(s_work_iterations);
	s_work_us = now_us() - t0;
}

/* One block: returns 0, or an error code. */
static int read_block_with_work(SceUID fd, int serial)
{
	SceInt64 result = 0;
	int rc;
	if (serial) {
		int n = sceIoRead(fd, g_io_buf, BLOCK_SIZE);
		cpu_spin(s_work_iterations);
		return n == (int)BLOCK_SIZE ? 0 : (n < 0 ? n : ERR_SHORT);
	}
	rc = sceIoReadAsync(fd, g_io_buf, BLOCK_SIZE);
	if (rc < 0)
		return rc;
	cpu_spin(s_work_iterations);                 /* the work we hope overlaps with the read */
	rc = sceIoWaitAsync(fd, &result);
	if (rc < 0)
		return rc;
	if (result != (SceInt64)BLOCK_SIZE)
		return result < 0 ? (int)result : ERR_SHORT;
	return 0;
}

static void describe_overlap(Row *row, int priority_rc)
{
	Row *serial_row = row_by_id("AS");
	unsigned int serial_us = serial_row ? median_us(serial_row) : 0;
	unsigned int async_us = median_us(row);
	unsigned int io_total = s_read_block_us * BLOCK_COUNT, work_total = s_work_us * BLOCK_COUNT;
	unsigned int hideable = io_total < work_total ? io_total : work_total;
	double overlap = (hideable && serial_us) ? 100.0 * ((double)serial_us - (double)async_us) / (double)hideable : 0.0;
	snprintf(row->extra, sizeof(row->extra), "overlap=%.0f%% (100 = io fully hidden) serial_med=%u async_med=%u",
	         overlap, serial_us, async_us);
	if (row->variant == ASYNC_SET_PRIORITY)
		str_append(row->extra, sizeof(row->extra), " chpri_rc=0x%08X", (unsigned)priority_rc);
}

void test_async_read(Row *row)
{
	const int serial = (row->variant == ASYNC_OFF_SERIAL);
	char path[256];
	SceUID fd;
	int k, b, priority_rc = 0;

	data_path(path, "big.bin");
	row->ops = BLOCK_COUNT;
	row->bytes = BLOCK_SIZE * BLOCK_COUNT;
	fd = sceIoOpen(path, PSP_O_RDONLY, 0);
	if (fd < 0) {
		row_fail(row, fd);
		return;
	}
	if (serial)
		calibrate_work(fd);
	if (row->variant == ASYNC_SET_PRIORITY)
		priority_rc = sceIoChangeAsyncPriority(fd, row->priority);

	for (k = 0; k < RUNS && !g_exit_requested; ++k) {
		unsigned int start = ((k + 1) * row->bytes) % (BIG_FILE_SIZE - row->bytes), t0;
		sceIoLseek(fd, start, PSP_SEEK_SET);
		t0 = now_us();
		for (b = 0; b < BLOCK_COUNT; ++b) {
			int rc = read_block_with_work(fd, serial);
			if (rc < 0) {
				row_fail(row, rc);
				break;
			}
			if (!pattern_matches(g_io_buf, start + b * BLOCK_SIZE, BLOCK_SIZE))
				++row->bad;
		}
		row_run_done(row, k, now_us() - t0);
		if (k == 0)
			row->first_us = row->us[0] / row->ops;
	}
	sceIoClose(fd);

	if (serial)
		snprintf(row->extra, sizeof(row->extra), "io_blk_us=%u work_iters=%u work_us=%u (per 256K block)",
		         s_read_block_us, s_work_iterations, s_work_us);
	else
		describe_overlap(row, priority_rc);
}
