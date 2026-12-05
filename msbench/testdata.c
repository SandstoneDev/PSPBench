/*
 * The test data in <launch>/data/:
 *   big.bin                     32 MiB of position-dependent pattern (all read tests)
 *   small.bin                   4 KiB (open tests)
 *   d1/d2/d3/s3.bin             4 KiB, 3 directories deeper
 *   d1/d2/d3/d4/d5/d6/s6.bin    4 KiB, 6 directories deeper
 *   many/F0000.BIN..F0383.BIN   384 empty files: a big directory to scan
 *   READY.TXT                   written last, so an interrupted creation is detected
 * Names are 8.3 so FAT needs no long-file-name entries, which would change the scan cost.
 */
#include <pspkernel.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "msbench.h"

int g_data_created = 0;
int g_data_create_err = 0;
unsigned int g_create_big_us = 0, g_create_many_us = 0;
int g_deleted_files, g_deleted_dirs, g_delete_errors;
SceDevInf g_card;
int g_card_query_rc = 0;

/* Directories in creation order; deleted in reverse. */
static const char *k_dirs[] = { "d1", "d1/d2", "d1/d2/d3", "d1/d2/d3/d4", "d1/d2/d3/d4/d5",
                                "d1/d2/d3/d4/d5/d6", "many" };
#define DIR_COUNT ((int)(sizeof(k_dirs) / sizeof(k_dirs[0])))

/* Every other name the program may leave in data/ (including the write tests' temporary files). */
static const char *k_files[] = { "big.bin", "small.bin", "d1/d2/d3/s3.bin", "d1/d2/d3/d4/d5/d6/s6.bin",
                                 "wtmp.bin", "wpre.bin", "wf.bin", "wc.bin", "READY.TXT" };
#define FILE_COUNT ((int)(sizeof(k_files) / sizeof(k_files[0])))

void many_file_path(char *out, int index)
{
	char relative[32];
	snprintf(relative, sizeof(relative), "many/F%04d.BIN", index);
	data_path(out, relative);
}

/* Cluster size and free space of the card we were launched from. */
void query_card(void)
{
	SceDevctlCmd cmd;
	memset(&g_card, 0, sizeof(g_card));
	cmd.dev_inf = &g_card;
	g_card_query_rc = sceIoDevctl(g_device, SCE_PR_GETDEV, &cmd, sizeof(cmd), NULL, 0);
}

unsigned int card_free_mib(void)
{
	unsigned long long bytes = (unsigned long long)g_card.freeClusters * g_card.sectorSize * g_card.sectorCount;
	return (unsigned int)(bytes >> 20);
}

/* Writes `size` bytes of pattern, 1 MiB per sceIoWrite. Returns 0 or an error code. */
int write_pattern_file(const char *path, unsigned int size)
{
	unsigned int offset = 0;
	SceUID fd = guarded_open_write(path, PSP_O_WRONLY | PSP_O_CREAT | PSP_O_TRUNC);
	if (fd < 0)
		return fd;
	while (offset < size && !g_exit_requested) {
		unsigned int n = size - offset > IO_BUFFER_SIZE ? IO_BUFFER_SIZE : size - offset;
		int written;
		fill_pattern(g_io_buf, offset, n);
		written = sceIoWrite(fd, g_io_buf, n);
		if (written != (int)n) {
			sceIoClose(fd);
			return written < 0 ? written : ERR_SHORT;
		}
		offset += n;
		if (size > IO_BUFFER_SIZE)
			screen_status(0, "creating data: big.bin %u/%u MiB", offset >> 20, size >> 20);
	}
	sceIoClose(fd);
	return 0;
}

/* True when a complete data set of the current version is present. */
int test_data_ready(void)
{
	char path[256];
	char text[32];
	SceIoStat st;
	SceUID fd;
	int n;

	data_path(path, "READY.TXT");
	fd = sceIoOpen(path, PSP_O_RDONLY, 0);
	if (fd < 0)
		return 0;
	n = sceIoRead(fd, text, sizeof(text) - 1);
	sceIoClose(fd);
	if (n <= 0)
		return 0;
	text[n] = 0;
	if (strncmp(text, "MSBENCH data v", 14) != 0 || atoi(text + 14) != DATA_VERSION)
		return 0;

	data_path(path, "big.bin");
	if (sceIoGetstat(path, &st) < 0 || st.st_size != BIG_FILE_SIZE)
		return 0;
	many_file_path(path, MANY_FILES - 1);
	return sceIoGetstat(path, &st) >= 0;
}

static void count_delete(int rc, int *ok_counter)
{
	if (rc >= 0)
		++*ok_counter;
	else if (rc != ERR_NOT_FOUND)              /* already gone is fine */
		++g_delete_errors;
}

/* Removes only the names this program creates: no wildcards, no recursion. */
void delete_test_data(void)
{
	char path[256];
	int i;
	g_deleted_files = g_deleted_dirs = g_delete_errors = 0;
	if (!g_paths_ok)
		return;

	data_path(path, "READY.TXT");          /* first, so an interrupted delete forces a full re-create */
	guarded_remove(path);
	for (i = 0; i < FILE_COUNT; ++i) {
		data_path(path, k_files[i]);
		count_delete(guarded_remove(path), &g_deleted_files);
	}
	for (i = 0; i < MANY_FILES; ++i) {
		many_file_path(path, i);
		count_delete(guarded_remove(path), &g_deleted_files);
		if ((i & 63) == 0)
			screen_status(g_page, "deleting data: many/ %d/%d", i, MANY_FILES);
	}
	for (i = DIR_COUNT - 1; i >= 0; --i) {
		data_path(path, k_dirs[i]);
		count_delete(guarded_rmdir(path), &g_deleted_dirs);
	}
	count_delete(guarded_rmdir(g_data_dir), &g_deleted_dirs);
}

static int make_dirs(void)
{
	char path[256];
	int i, rc;
	rc = guarded_mkdir(g_data_dir);
	if (rc < 0 && rc != ERR_EXISTS)
		return rc;
	for (i = 0; i < DIR_COUNT; ++i) {
		data_path(path, k_dirs[i]);
		rc = guarded_mkdir(path);
		if (rc < 0 && rc != ERR_EXISTS)
			return rc;
	}
	return 0;
}

static int write_small_files(void)
{
	static const char *names[] = { "small.bin", "d1/d2/d3/s3.bin", "d1/d2/d3/d4/d5/d6/s6.bin" };
	char path[256];
	int i, rc;
	for (i = 0; i < 3; ++i) {
		data_path(path, names[i]);
		rc = write_pattern_file(path, SMALL_FILE_SIZE);
		if (rc < 0)
			return rc;
	}
	return 0;
}

static int create_many_files(void)
{
	char path[256];
	int i;
	for (i = 0; i < MANY_FILES && !g_exit_requested; ++i) {
		SceUID fd;
		many_file_path(path, i);
		fd = guarded_open_write(path, PSP_O_WRONLY | PSP_O_CREAT | PSP_O_TRUNC);
		if (fd < 0)
			return fd;
		sceIoClose(fd);
		if ((i & 15) == 0)
			screen_status(0, "creating data: many/ %d/%d files", i, MANY_FILES);
	}
	return g_exit_requested ? ERR_SHORT : 0;
}

static int write_ready_marker(void)
{
	char path[256];
	char text[32];
	int n;
	SceUID fd;
	data_path(path, "READY.TXT");
	fd = guarded_open_write(path, PSP_O_WRONLY | PSP_O_CREAT | PSP_O_TRUNC);
	if (fd < 0)
		return fd;
	n = snprintf(text, sizeof(text), "MSBENCH data v%d\n", DATA_VERSION);
	sceIoWrite(fd, text, n);
	sceIoClose(fd);
	return 0;
}

/* Builds the whole data set. Its timings are also logged: they are write measurements too. */
int create_test_data(void)
{
	char path[256];
	unsigned int t0;
	int rc;

	delete_test_data();                    /* leftovers of an interrupted create */
	if ((rc = make_dirs()) < 0)
		return rc;
	query_card();
	if (g_card_query_rc >= 0 && g_card.sectorSize > 0 && card_free_mib() < (FREE_SPACE_NEEDED >> 20))
		return ERR_NO_SPACE;

	t0 = now_us();
	data_path(path, "big.bin");
	if ((rc = write_pattern_file(path, BIG_FILE_SIZE)) < 0)
		return rc;
	g_create_big_us = now_us() - t0;

	if ((rc = write_small_files()) < 0)
		return rc;

	t0 = now_us();
	if ((rc = create_many_files()) < 0)
		return rc;
	g_create_many_us = now_us() - t0;

	return write_ready_marker();
}
