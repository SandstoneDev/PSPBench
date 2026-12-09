/*
 * paths.c - where CMPBENCH may write, and the guard that enforces it (as MSBENCH).
 *
 * It writes in exactly three places, all inside its own launch folder:
 *   <launch>/data/<name>       the T6 load-test files (created on the first run, TRIANGLE x2 deletes them)
 *   <launch>/cmpbench_log.txt  the log, appended once at the end of a run
 *   <launch>/shotNNN.bmp       screenshots of the results pages
 * A name with '/' or ".." is refused and counted (safety_trips in the log). The launch folder must be a
 * sub-folder of ms0:/PSP/GAME* or ef0:/PSP/GAME*, else nothing is written at all.
 */
#include <pspkernel.h>
#include <pspiofilemgr.h>
#include <stdio.h>
#include <string.h>
#include "cmpbench.h"

char g_launch_dir[192];
int g_paths_ok = 0;
int g_path_refusals = 0;

void paths_init(const char *argv0)
{
	g_paths_ok = 0;
	if (!argv0) return;
	snprintf(g_launch_dir, sizeof g_launch_dir, "%s", argv0);
	char *slash = strrchr(g_launch_dir, '/');
	if (!slash) return;
	*slash = 0;
	if (strncmp(g_launch_dir, "ms0:/PSP/GAME", 13) && strncmp(g_launch_dir, "ef0:/PSP/GAME", 13)) return;
	if (strstr(g_launch_dir, "..") || !strchr(g_launch_dir + 13, '/')) return;
	g_paths_ok = 1;
}

static int name_ok(const char *name)
{
	if (!g_paths_ok || !name[0] || strchr(name, '/') || strstr(name, "..")) { g_path_refusals++; return 0; }
	return 1;
}

int file_exists(const char *name)
{
	char p[256];
	SceIoStat st;
	if (!g_paths_ok) return 0;
	snprintf(p, sizeof p, "%s/%s", g_launch_dir, name);
	return sceIoGetstat(p, &st) >= 0;
}

void data_path(char *out, int cap, const char *name) { snprintf(out, cap, "%s/data/%s", g_launch_dir, name); }

int guarded_mkdir_data(void)
{
	char p[256];
	if (!g_paths_ok) { g_path_refusals++; return -1; }
	snprintf(p, sizeof p, "%s/data", g_launch_dir);
	int r = sceIoMkdir(p, 0777);
	return (r >= 0 || r == (int)0x80010011) ? 0 : r;        /* 0x80010011: exists already */
}

int guarded_open_write(const char *name, int trunc)
{
	char p[256];
	if (!name_ok(name)) return -1;
	data_path(p, sizeof p, name);
	return sceIoOpen(p, PSP_O_WRONLY | PSP_O_CREAT | (trunc ? PSP_O_TRUNC : 0), 0777);
}

int guarded_remove(const char *name)
{
	char p[256];
	if (!name_ok(name)) return -1;
	data_path(p, sizeof p, name);
	return sceIoRemove(p);
}

int guarded_open_shot(int index)
{
	char p[256];
	if (!g_paths_ok || index < 0 || index > 999) { g_path_refusals++; return -1; }
	snprintf(p, sizeof p, "%s/shot%03d.bmp", g_launch_dir, index);
	return sceIoOpen(p, PSP_O_WRONLY | PSP_O_CREAT | PSP_O_TRUNC, 0777);
}

int guarded_open_log(void)
{
	char p[256];
	if (!g_paths_ok) { g_path_refusals++; return -1; }
	snprintf(p, sizeof p, "%s/cmpbench_log.txt", g_launch_dir);
	return sceIoOpen(p, PSP_O_WRONLY | PSP_O_CREAT | PSP_O_APPEND, 0777);
}
