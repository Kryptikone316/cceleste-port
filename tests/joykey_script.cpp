/* Test stand-in for src/sf3500/joykey.cpp: the pad is read from a script instead of the device's shared memory.
 * $CCLESTE_PAD_SCRIPT names a text file of lines "<frame> <buttons>": from that frame on (one frame = one joykey_read call, i.e. one
 * pass of the main loop) exactly those buttons are held. Buttons: left right up down a b l1 r1 x y start select, or "-" for none. */
#include "../src/sf3500/joykey.hpp"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static struct { int frame; unsigned mask; } steps[512];
static int nsteps = 0, frame_no = 0;
static const char *const names[JK_COUNT] = {"left", "right", "up", "down", "a", "b", "l1", "r1", "x", "y", "start", "select"};

void joykey_init(void) {
	const char *path = getenv("CCLESTE_PAD_SCRIPT");
	FILE *f = path ? fopen(path, "r") : NULL;
	if (!f) { fprintf(stderr, "joykey_script: no script\n"); return; }
	char line[256];
	while (nsteps < 512 && fgets(line, sizeof line, f)) {
		int fr; char rest[200];
		if (line[0] == '#' || sscanf(line, "%d %199[^\n]", &fr, rest) != 2) continue;
		unsigned m = 0;
		for (char *t = strtok(rest, " \t"); t; t = strtok(NULL, " \t"))
			for (int i = 0; i < JK_COUNT; i++) if (!strcmp(t, names[i])) m |= 1u << i;
		steps[nsteps].frame = fr; steps[nsteps].mask = m; nsteps++;
	}
	fclose(f);
}

unsigned int joykey_read(void) {
	unsigned m = 0;
	for (int i = 0; i < nsteps; i++) if (steps[i].frame <= frame_no) m = steps[i].mask;
	frame_no++;
	return m;
}
