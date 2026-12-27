#include "scores.hpp"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define SUMMIT 30
#define OLD_SITE 11   /* room (3,1): the game shows "old site" there instead of "1200 m" */

static char g_path[600] = "";
static HighScore g_best = { -1, 0 };
static bool g_dirty = false;
static int g_run_stage = -1, g_run_score = 0;

static bool better(int stage, int score) {
	return stage > g_best.stage || (stage == g_best.stage && score > g_best.score);
}

static void note_run(void) {
	if (g_run_stage >= 0 && better(g_run_stage, g_run_score)) {
		g_best.stage = g_run_stage; g_best.score = g_run_score; g_dirty = true;
	}
}

void scores_init(const char *savedir) {
	snprintf(g_path, sizeof g_path, "%s/scores.txt", savedir);
	g_best.stage = -1; g_best.score = 0; g_dirty = false;
	FILE *f = fopen(g_path, "r");
	if (!f) return;
	char line[128]; int stage = -1, score = 0;
	while (fgets(line, sizeof line, f)) {
		int v;
		if (sscanf(line, "stage=%d", &v) == 1) stage = v;
		else if (sscanf(line, "score=%d", &v) == 1) score = v;
	}
	fclose(f);
	if (stage >= 0 && stage <= SUMMIT && score >= 0 && score < 1000) { g_best.stage = stage; g_best.score = score; }
}

const HighScore *scores_best(void) { return g_best.stage >= 0 ? &g_best : NULL; }

void scores_new_run(void) { g_run_stage = -1; g_run_score = 0; }
int scores_run_stage(void) { return g_run_stage; }
int scores_run_score(void) { return g_run_score; }

/* "123" -> 123, anything else -> -1 */
static int all_digits(const char *s) {
	if (!*s) return -1;
	int v = 0;
	for (; *s; s++) { if (*s < '0' || *s > '9') return -1; v = v * 10 + (*s - '0'); if (v > 100000) return -1; }
	return v;
}

void scores_on_print(const char *str, int x, int y) {
	if (y == 62) {   /* the room title, shown for a second as a room opens */
		int stage = -1;
		if (!strcmp(str, "summit")) stage = SUMMIT;
		else if (!strcmp(str, "old site")) stage = OLD_SITE;
		else {
			size_t n = strlen(str);
			if (n > 2 && !strcmp(str + n - 2, " m")) {
				char num[16];
				if (n - 2 < sizeof num) {
					memcpy(num, str, n - 2); num[n - 2] = 0;
					int m = all_digits(num);
					if (m >= 100 && m <= 3000 && m % 100 == 0) stage = m / 100 - 1;
				}
			}
		}
		if (stage >= 0 && stage > g_run_stage) { g_run_stage = stage; note_run(); }
	} else if (x == 64 && y == 9 && str[0] == 'x') {   /* the summit screen's strawberry count */
		int n = all_digits(str + 1);
		if (n >= 0 && n < 1000) { g_run_score = n; if (g_run_stage < SUMMIT) g_run_stage = SUMMIT; note_run(); }
	}
}

void scores_on_sfx(int id) {
	if (id == 13) { g_run_score++; note_run(); }   /* the strawberry pickup sound */
}

void scores_flush(void) {
	if (!g_dirty || !g_path[0]) return;
	char tmp[620]; snprintf(tmp, sizeof tmp, "%s.tmp", g_path);
	FILE *f = fopen(tmp, "w");
	if (!f) return;
	fprintf(f, "stage=%d\nscore=%d\n", g_best.stage, g_best.score);
	if (fclose(f) != 0) return;
	if (rename(tmp, g_path) == 0) g_dirty = false;
}

void scores_reset(void) {
	g_best.stage = -1; g_best.score = 0; g_dirty = false;
	if (g_path[0]) remove(g_path);
	/* the run in progress starts counting from nothing, so it cannot put the old best straight back */
	g_run_stage = -1; g_run_score = 0;
}

void scores_stage_name(int stage, char *out, size_t cap) {
	if (stage == SUMMIT) snprintf(out, cap, "summit");
	else if (stage == OLD_SITE) snprintf(out, cap, "old site");
	else snprintf(out, cap, "%d m", (stage + 1) * 100);
}
