/*
 * What it costs to find a file: open, stat, directory scan, async open.
 *
 * Each operation is timed on its own and summed per run, so "first_us" can show
 * whether the very first open since power-on (a cold cache) costs more.
 * [M] on a PSP-3008: no, every open costs the same 15-18 ms (see RESULTS.md).
 */
#include <pspkernel.h>
#include <stdio.h>
#include <string.h>
#include "msbench.h"

#define OPS_PER_RUN 32

/* Times one open+close of `path`; reports whether it opened and the firmware's return code. */
static unsigned int timed_open_close(const char *path, int api, int *opened, int *rc)
{
	unsigned int t0 = now_us();
	if (api == API_STDIO) {
		FILE *f = fopen(path, "rb");
		if (f)
			fclose(f);
		*opened = (f != NULL);
		*rc = 0;                           /* libcglue does not give the firmware's code */
	} else {
		SceUID fd = sceIoOpen(path, PSP_O_RDONLY, 0);
		if (fd >= 0)
			sceIoClose(fd);
		*opened = (fd >= 0);
		*rc = fd;
	}
	return now_us() - t0;
}

/*
 * O1-O6: open+close the same file 32 times per run.
 * variant: which file (OPEN_SMALL, OPEN_MISSING, OPEN_DEPTH3, OPEN_DEPTH6); api: sceIo or stdio.
 * A miss is a success when the open fails, and its error code goes to the log.
 */
void test_open(Row *row)
{
	static const char *targets[] = { "small.bin", "nope_missing.bin", "d1/d2/d3/s3.bin", "d1/d2/d3/d4/d5/d6/s6.bin" };
	const int expect_missing = (row->variant == OPEN_MISSING);
	char path[256];
	int k, i, miss_rc = 0;

	data_path(path, targets[row->variant]);
	row->ops = OPS_PER_RUN;
	for (k = 0; k < RUNS && !g_exit_requested; ++k) {
		unsigned int total = 0;
		for (i = 0; i < row->ops; ++i) {
			int opened, rc;
			unsigned int dt = timed_open_close(path, row->api, &opened, &rc);
			if (opened == expect_missing)
				row_fail(row, opened ? ERR_SHORT : rc);
			else if (expect_missing)
				miss_rc = rc;
			if (k == 0 && i == 0)
				row->first_us = dt;
			total += dt;
		}
		row_run_done(row, k, total);
	}
	if (expect_missing && row->api == API_SCEIO)
		snprintf(row->extra, sizeof(row->extra), "miss_rc=0x%08X", (unsigned)miss_rc);
}

/*
 * O7/O8: open 32 different files near the start or the end of a 384-entry directory.
 * FAT directories are scanned in order, so the difference is the cost of the scan.
 */
void test_open_in_big_dir(Row *row)
{
	const int first_index = (row->variant == DIR_LAST_32) ? MANY_FILES - OPS_PER_RUN : 0;
	char path[256];
	int k, i;

	row->ops = OPS_PER_RUN;
	for (k = 0; k < RUNS && !g_exit_requested; ++k) {
		unsigned int total = 0;
		for (i = 0; i < row->ops; ++i) {
			int opened, rc;
			unsigned int dt;
			many_file_path(path, first_index + i);
			dt = timed_open_close(path, API_SCEIO, &opened, &rc);
			if (!opened)
				row_fail(row, rc);
			if (k == 0 && i == 0)
				row->first_us = dt;
			total += dt;
		}
		row_run_done(row, k, total);
	}
	snprintf(row->extra, sizeof(row->extra), "files F%04d..F%04d, run0 = first touch this boot",
	         first_index, first_index + OPS_PER_RUN - 1);
}

/* O9/O10: sceIoGetstat, the other common "does this file exist?" probe. */
void test_getstat(Row *row)
{
	const int expect_missing = (row->variant == STAT_MISS);
	char path[256];
	SceIoStat st;
	int k, i, rc = 0;

	data_path(path, expect_missing ? "nope_missing.bin" : "small.bin");
	row->ops = OPS_PER_RUN;
	for (k = 0; k < RUNS && !g_exit_requested; ++k) {
		unsigned int total = 0;
		for (i = 0; i < row->ops; ++i) {
			unsigned int t0 = now_us(), dt;
			rc = sceIoGetstat(path, &st);
			dt = now_us() - t0;
			if (expect_missing ? (rc >= 0) : (rc < 0 || st.st_size != SMALL_FILE_SIZE))
				row_fail(row, rc < 0 ? rc : ERR_SHORT);
			if (k == 0 && i == 0)
				row->first_us = dt;
			total += dt;
		}
		row_run_done(row, k, total);
	}
	if (expect_missing)
		snprintf(row->extra, sizeof(row->extra), "miss_rc=0x%08X", (unsigned)rc);
}

/* O11: list the whole 384-entry directory once per run. */
void test_list_dir(Row *row)
{
	static SceIoDirent entry;                 /* large struct: keep it off the stack */
	char path[256];
	int k, entries = 0;

	data_path(path, "many");
	row->ops = 1;
	for (k = 0; k < RUNS && !g_exit_requested; ++k) {
		unsigned int t0 = now_us();
		SceUID dir = sceIoDopen(path);
		entries = 0;
		if (dir >= 0) {
			memset(&entry, 0, sizeof(entry));     /* the firmware expects d_private zeroed */
			while (sceIoDread(dir, &entry) > 0) {
				++entries;
				memset(&entry, 0, sizeof(entry));
			}
			sceIoDclose(dir);
		} else {
			row_fail(row, dir);
		}
		row_run_done(row, k, now_us() - t0);
		if (k == 0)
			row->first_us = row->us[0];
	}
	if (entries < MANY_FILES)
		row_fail(row, ERR_SHORT);
	snprintf(row->extra, sizeof(row->extra), "entries=%d (incl . and ..)", entries);
}

/*
 * O12: sceIoOpenAsync + sceIoWaitAsync.
 * Sony's IO File Manager Reference (6.60 devkit) p40 says the call "returns immediately once
 * it can allocate a file descriptor. The existence of the file is checked asynchronously."
 * The log records how long the call itself takes: if that is much less than the whole open,
 * the open could be hidden behind other work (with a raised async priority, see test_async_read).
 */
void test_open_async(Row *row)
{
	char path[256];
	unsigned long long call_us_sum = 0;
	unsigned int call_us_max = 0;
	int k, i;

	data_path(path, "small.bin");
	row->ops = OPS_PER_RUN;
	for (k = 0; k < RUNS && !g_exit_requested; ++k) {
		unsigned int total = 0;
		for (i = 0; i < row->ops; ++i) {
			SceInt64 result = -1;
			unsigned int t0 = now_us(), call_us, dt;
			SceUID fd = sceIoOpenAsync(path, PSP_O_RDONLY, 0);
			int rc;
			call_us = now_us() - t0;
			if (fd < 0) {
				row_fail(row, fd);
				continue;
			}
			rc = sceIoWaitAsync(fd, &result);
			dt = now_us() - t0;
			if (rc < 0)
				row_fail(row, rc);
			else if (result < 0)
				row_fail(row, (int)result);
			sceIoClose(fd);
			call_us_sum += call_us;
			if (call_us > call_us_max)
				call_us_max = call_us;
			if (k == 0 && i == 0)
				row->first_us = dt;
			total += dt;
		}
		row_run_done(row, k, total);
	}
	if (row->runs_done)
		snprintf(row->extra, sizeof(row->extra),
		         "us/op = call..WaitAsync done; call_return_avg_us=%u call_return_max_us=%u",
		         (unsigned)(call_us_sum / (unsigned)(row->runs_done * row->ops)), call_us_max);
}
