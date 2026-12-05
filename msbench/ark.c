/*
 * Records which ARK settings were in effect, so every log block says which mscache
 * ("Memory Stick speedup") and clock setting it was measured with. Read only: MSBENCH
 * never changes ARK's files; the user changes the setting in the ARK menu.
 *
 * Which file ARK reads (ARK-5 source, https://github.com/PSP-Arkfive/ARK-5, SystemControl): checkArkPath() in init.c keeps
 * arkpath = the ARK install folder, ms0:/PSP/SAVEDATA/ARK_01234/ (ef0: on a PSP Go booted
 * from internal storage), and falls back to ms0:/SEPLUGINS/ only when that folder does not
 * exist; loadSettings() in settings.c reads <arkpath>SETTINGS.TXT once at boot. mscache is
 * set up once at boot too (Compat/PSP/src/syspatch.c), so a change needs a reboot; the MC
 * row checks the window that is really active. Assumes the default folder name ARK_01234.
 *
 * This runs after the tests, so its opens cannot warm anything the open tests measure.
 */
#include <pspkernel.h>
#include <stdio.h>
#include <string.h>
#include "msbench.h"

char g_ark_report[1024];
char g_ark_mscache[48];

static const char *k_candidates[] = {
	"ms0:/PSP/SAVEDATA/ARK_01234/SETTINGS.TXT", "ef0:/PSP/SAVEDATA/ARK_01234/SETTINGS.TXT",
	"ms0:/SEPLUGINS/SETTINGS.TXT", "ef0:/SEPLUGINS/SETTINGS.TXT",
};

static const char *active_settings_file(void)
{
	SceIoStat st;
	if (sceIoGetstat("ms0:/PSP/SAVEDATA/ARK_01234", &st) >= 0)
		return k_candidates[0];
	if (sceIoGetstat("ef0:/PSP/SAVEDATA/ARK_01234", &st) >= 0)
		return k_candidates[1];
	return k_candidates[2];
}

static int is_interesting(const char *line)
{
	return strstr(line, "mscache") || strstr(line, "cpuclock") || strstr(line, "infernocache") ||
	       strstr(line, "overclock") || strstr(line, "powersave");
}

/* "always, mscache:16k, on" -> "mscache:16k on", shown in the screen's third line. */
static void remember_mscache(const char *line)
{
	const char *setting = strstr(line, "mscache");
	const char *last_field = strrchr(line, ',');
	int len = 0;
	while (setting[len] && setting[len] != ',' && len < 20)
		++len;
	snprintf(g_ark_mscache, sizeof(g_ark_mscache), "%.*s %s", len, setting,
	         (last_field && strstr(last_field, "on")) ? "on" : "off");
}

static void report_file(const char *path, int active)
{
	static char text[8192];
	char *line, *save = NULL;
	SceUID fd = sceIoOpen(path, PSP_O_RDONLY, 0);
	int n;
	if (fd < 0)
		return;
	n = sceIoRead(fd, text, sizeof(text) - 1);
	sceIoClose(fd);
	if (n <= 0)
		return;
	text[n] = 0;
	str_append(g_ark_report, sizeof(g_ark_report), "ark_file=%s%s\n", path, active ? " (ACTIVE)" : " (not read by ARK)");
	for (line = strtok_r(text, "\r\n", &save); line; line = strtok_r(NULL, "\r\n", &save)) {
		if (line[0] == '#' || !is_interesting(line))
			continue;
		str_append(g_ark_report, sizeof(g_ark_report), "ark:%s %s\n", active ? "*" : " ", line);
		/* "always" lines are the global setting; per-game lines start with a game ID */
		if (active && !g_ark_mscache[0] && strstr(line, "mscache") && strncmp(line, "always", 6) == 0)
			remember_mscache(line);
	}
}

void read_ark_settings(void)
{
	const char *active = active_settings_file();
	int i;
	g_ark_report[0] = 0;
	g_ark_mscache[0] = 0;
	str_append(g_ark_report, sizeof(g_ark_report),
	           "ark_active=%s (rule: ARK_01234 folder if it exists, else SEPLUGINS)\n", active);
	for (i = 0; i < 4; ++i)
		report_file(k_candidates[i], strcmp(k_candidates[i], active) == 0);
	if (!g_ark_mscache[0])
		snprintf(g_ark_mscache, sizeof(g_ark_mscache), "mscache ?");
}
