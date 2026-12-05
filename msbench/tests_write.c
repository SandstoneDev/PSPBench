/*
 * Writes, all inside data/ (every path goes through the guard in paths.c).
 * Each timed run includes open and close: close is where FAT metadata reaches the card,
 * so a time without it would flatter the write.
 */
#include <pspkernel.h>
#include <stdio.h>
#include "msbench.h"

/*
 * W512..W1M, WO: write with block size `size`.
 * Big blocks write 4 MiB per run; 512 B and 2 KiB write 256 KiB / 1 MiB, because at ~1.8 MiB/s
 * a 4 MiB run of 512 B writes would take seconds. Together with 32K and 1M this is BlackSPEED's grid.
 * WRITE_NEW_FILE creates a new file each run (cluster allocation included) and times the remove
 * separately; WRITE_OVERWRITE rewrites an existing file in place (no allocation).
 */
void test_write(Row *row)
{
	const unsigned int block = row->size;
	const unsigned int run_size = block >= 32768 ? WRITE_RUN_SIZE : block * 512u;
	const int overwrite = (row->variant == WRITE_OVERWRITE);
	const int open_flags = overwrite ? PSP_O_WRONLY : (PSP_O_WRONLY | PSP_O_CREAT | PSP_O_TRUNC);
	unsigned int remove_us[RUNS];
	char path[256];
	int k, rc;

	data_path(path, overwrite ? "wpre.bin" : "wtmp.bin");
	row->bytes = run_size;
	row->ops = run_size / block;
	if (overwrite && (rc = write_pattern_file(path, WRITE_RUN_SIZE)) < 0) {   /* the file to overwrite */
		row_fail(row, rc);
		return;
	}
	fill_pattern(g_io_buf, 0, IO_BUFFER_SIZE);

	for (k = 0; k < RUNS && !g_exit_requested; ++k) {
		unsigned int offset, t0 = now_us();
		SceUID fd = guarded_open_write(path, open_flags);
		if (fd < 0) {
			row_fail(row, fd);
			break;
		}
		for (offset = 0; offset < run_size; offset += block) {
			int written = sceIoWrite(fd, g_io_buf + (offset % IO_BUFFER_SIZE), block);
			if (written != (int)block) {
				row_fail(row, written < 0 ? written : ERR_SHORT);
				break;
			}
		}
		sceIoClose(fd);
		row_run_done(row, k, now_us() - t0);

		remove_us[k] = 0;
		if (!overwrite) {
			t0 = now_us();
			rc = guarded_remove(path);
			remove_us[k] = now_us() - t0;
			if (rc < 0)
				row_fail(row, rc);
		}
		if (k == 0)
			row->first_us = row->us[0] / row->ops;
	}
	if (overwrite)
		guarded_remove(path);
	if (row->runs_done)
		snprintf(row->extra, sizeof(row->extra), "%uKiB per run incl open+close; remove_med_us=%u",
		         run_size >> 10, median_of(remove_us, row->runs_done));
}

/* WF: 4 KB fwrites with stdio's default buffer into a new 4 MiB file, fopen and fclose included. */
void test_fwrite(Row *row)
{
	const unsigned int chunk = 4096;
	char path[256];
	int k;

	data_path(path, "wf.bin");
	row->bytes = WRITE_RUN_SIZE;
	row->ops = WRITE_RUN_SIZE / chunk;
	fill_pattern(g_io_buf, 0, IO_BUFFER_SIZE);
	for (k = 0; k < RUNS && !g_exit_requested; ++k) {
		unsigned int offset, t0 = now_us();
		FILE *f = guarded_fopen_write(path);
		if (!f) {
			row_fail(row, ERR_PATH_REFUSED);
			break;
		}
		for (offset = 0; offset < WRITE_RUN_SIZE; offset += chunk)
			if (fwrite(g_io_buf + (offset % IO_BUFFER_SIZE), 1, chunk, f) != chunk) {
				row_fail(row, ERR_SHORT);
				break;
			}
		fclose(f);
		row_run_done(row, k, now_us() - t0);
		guarded_remove(path);
		if (k == 0)
			row->first_us = row->us[0] / row->ops;
	}
	snprintf(row->extra, sizeof(row->extra), "stdio default buffer, incl fopen+fclose");
}

/* WC: create an empty file, close it, remove it; 16 per run. The log splits the three costs. */
void test_create_remove(Row *row)
{
	unsigned long long create_sum = 0, close_sum = 0, remove_sum = 0;
	char path[256];
	int k, i;

	data_path(path, "wc.bin");
	row->ops = 16;
	for (k = 0; k < RUNS && !g_exit_requested; ++k) {
		unsigned int total = 0;
		for (i = 0; i < row->ops; ++i) {
			unsigned int t0 = now_us(), t_created, t_closed, t_removed;
			int rc;
			SceUID fd = guarded_open_write(path, PSP_O_WRONLY | PSP_O_CREAT | PSP_O_TRUNC);
			t_created = now_us();
			if (fd >= 0)
				sceIoClose(fd);
			else
				row_fail(row, fd);
			t_closed = now_us();
			rc = guarded_remove(path);
			t_removed = now_us();
			if (rc < 0)
				row_fail(row, rc);
			create_sum += t_created - t0;
			close_sum += t_closed - t_created;
			remove_sum += t_removed - t_closed;
			if (k == 0 && i == 0)
				row->first_us = t_removed - t0;
			total += t_removed - t0;
		}
		row_run_done(row, k, total);
	}
	if (row->runs_done) {
		unsigned int n = (unsigned int)(row->runs_done * row->ops);
		snprintf(row->extra, sizeof(row->extra), "avg us: create=%u close=%u remove=%u",
		         (unsigned)(create_sum / n), (unsigned)(close_sum / n), (unsigned)(remove_sum / n));
	}
}
