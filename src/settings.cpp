#include "settings.hpp"

#include <stdio.h>

Settings g_set = { 1, VOL_MAX, 1, VOL_MAX, 0, 1 };
static char g_path[600] = "";

static int clampi(int v, int lo, int hi) { return v < lo ? lo : v > hi ? hi : v; }

void settings_init(const char *savedir) {
	snprintf(g_path, sizeof g_path, "%s/settings.txt", savedir);
	g_set.sfx_on = 1; g_set.sfx_vol = VOL_MAX; g_set.music_on = 1; g_set.music_vol = VOL_MAX; g_set.mute = 0; g_set.shake = 1;
	FILE *f = fopen(g_path, "r");
	if (!f) return;
	char line[128]; int v;
	while (fgets(line, sizeof line, f)) {
		if (sscanf(line, "sfx_on=%d", &v) == 1) g_set.sfx_on = v != 0;
		else if (sscanf(line, "sfx_volume=%d", &v) == 1) g_set.sfx_vol = clampi(v, 0, VOL_MAX);
		else if (sscanf(line, "music_on=%d", &v) == 1) g_set.music_on = v != 0;
		else if (sscanf(line, "music_volume=%d", &v) == 1) g_set.music_vol = clampi(v, 0, VOL_MAX);
		else if (sscanf(line, "mute=%d", &v) == 1) g_set.mute = v != 0;
		else if (sscanf(line, "screenshake=%d", &v) == 1) g_set.shake = v != 0;
	}
	fclose(f);
}

void settings_save(void) {
	if (!g_path[0]) return;
	char tmp[620]; snprintf(tmp, sizeof tmp, "%s.tmp", g_path);
	FILE *f = fopen(tmp, "w");
	if (!f) return;
	fprintf(f, "sfx_on=%d\nsfx_volume=%d\nmusic_on=%d\nmusic_volume=%d\nmute=%d\nscreenshake=%d\n", g_set.sfx_on, g_set.sfx_vol, g_set.music_on, g_set.music_vol, g_set.mute, g_set.shake);
	if (fclose(f) == 0) rename(tmp, g_path);
}

/* Volume steps follow loudness, not amplitude: level 10 is the nominal 1.0 and each step down is a similar change to the ear. */
static float gain_for(int on, int vol) {
	if (g_set.mute || !on || vol <= 0) return 0.f;
	float l = (float)vol / VOL_MAX;
	return l * l;
}
float settings_sfx_gain(void) { return gain_for(g_set.sfx_on, g_set.sfx_vol); }
float settings_music_gain(void) { return gain_for(g_set.music_on, g_set.music_vol); }
