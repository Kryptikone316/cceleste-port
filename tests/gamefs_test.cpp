/* Host test for gamefs: gamefs_test <folder>. Prints the data source, and the size of each needed file, or what is missing. */
#include <stdio.h>
#include <stdlib.h>
#include "gamefs.hpp"
int main(int argc, char **argv) {
	if (argc < 2) return 2;
	int rc = gamefs_open(argv[1]);
	if (rc) { printf("RESULT incomplete\n"); return 1; }
	size_t n; unsigned char *b = gamefs_read("gfx.bmp", &n);
	printf("RESULT ok source=%s gfx.bmp=%zu bytes magic=%c%c\n", gamefs_source(), n, b[0], b[1]);
	size_t total = 0; const char *names[] = {"mus0.ogg", "mus40.ogg", "snd55.wav", "font.bmp"};
	for (auto nm : names) { size_t m; unsigned char *x = gamefs_read(nm, &m); if (!x) { printf("read fail %s\n", nm); return 1; } total += m; }
	printf("spot-check bytes %zu\n", total);
	return 0;
}
