/*
 * Where MSBENCH may write, and the guard that enforces it.
 *
 * The program writes in exactly three places, all inside its own launch folder:
 *   <launch>/data/...        test data and temporary write files
 *   <launch>/msbench_log.txt the log, appended once per run
 *   <launch>/shotNNN.bmp     screenshots, when the user presses SELECT
 * Every create, write, remove, mkdir and rmdir goes through a guarded_* function.
 * A refused path is counted (g_path_refusals, "safety_trips" in the log) and returns
 * ERR_PATH_REFUSED. Reads are not guarded: they cannot change the card.
 */
#include <pspkernel.h>
#include <stdio.h>
#include <string.h>
#include "msbench.h"

char g_launch_dir[192];
char g_data_dir[224];
char g_log_path[224];
char g_device[8];
char g_argv0[192];
int g_paths_ok = 0;
int g_path_refusals = 0;

/*
 * The launch folder comes from argv[0] (".../EBOOT.PBP"). We only accept a sub-folder
 * of ms0:/PSP/GAME* or ef0:/PSP/GAME* (ef0 = PSP Go internal storage), so a strange
 * launcher or a path we do not understand means "write nothing" rather than a guess.
 * Absolute paths also avoid ARK's missing working directory (0x8002032C) on XMB launch.
 */
void paths_init(const char *argv0)
{
	char *last_slash;
	g_paths_ok = 0;
	snprintf(g_argv0, sizeof(g_argv0), "%s", argv0 ? argv0 : "(null)");
	if (!argv0)
		return;
	snprintf(g_launch_dir, sizeof(g_launch_dir), "%s", argv0);
	last_slash = strrchr(g_launch_dir, '/');
	if (!last_slash)
		return;
	*last_slash = 0;                                    /* drop "/EBOOT.PBP" */
	if (strncmp(g_launch_dir, "ms0:/PSP/GAME", 13) != 0 && strncmp(g_launch_dir, "ef0:/PSP/GAME", 13) != 0)
		return;
	if (strstr(g_launch_dir, ".."))
		return;
	if (!strchr(g_launch_dir + 13, '/'))                /* must be a folder inside PSP/GAME*, not GAME itself */
		return;
	memcpy(g_device, g_launch_dir, 4);
	g_device[4] = 0;
	snprintf(g_data_dir, sizeof(g_data_dir), "%s/data", g_launch_dir);
	snprintf(g_log_path, sizeof(g_log_path), "%s/msbench_log.txt", g_launch_dir);
	g_paths_ok = 1;
}

void data_path(char *out, const char *relative)
{
	snprintf(out, 256, "%s/%s", g_data_dir, relative);
}

/* True when `path` is g_data_dir itself or something inside it. */
static int inside_data_dir(const char *path)
{
	size_t n = strlen(g_data_dir);
	if (!g_paths_ok || n < 8)
		return 0;
	if (strncmp(path, g_data_dir, n) != 0)
		return 0;
	if (path[n] != 0 && path[n] != '/')               /* ".../data2" is not inside ".../data" */
		return 0;
	return strstr(path, "..") == NULL;
}

static int refuse(void)
{
	++g_path_refusals;
	return ERR_PATH_REFUSED;
}

SceUID guarded_open_write(const char *path, int flags)
{
	if (!inside_data_dir(path))
		return refuse();
	return sceIoOpen(path, flags, 0777);
}

int guarded_remove(const char *path)
{
	if (!inside_data_dir(path))
		return refuse();
	return sceIoRemove(path);
}

int guarded_mkdir(const char *path)
{
	if (!inside_data_dir(path))
		return refuse();
	return sceIoMkdir(path, 0777);
}

int guarded_rmdir(const char *path)
{
	if (!inside_data_dir(path))
		return refuse();
	return sceIoRmdir(path);
}

FILE *guarded_fopen_write(const char *path)
{
	if (!inside_data_dir(path)) {
		refuse();
		return NULL;
	}
	return fopen(path, "wb");
}

/* The screenshot name is built here from a number, so no caller-supplied path is ever written. */
SceUID guarded_open_screenshot(int index)
{
	char path[256];
	if (!g_paths_ok || index < 0 || index > 999)
		return refuse();
	snprintf(path, sizeof(path), "%s/shot%03d.bmp", g_launch_dir, index);
	return sceIoOpen(path, PSP_O_WRONLY | PSP_O_CREAT | PSP_O_EXCL, 0777);  /* EXCL: never overwrite */
}
