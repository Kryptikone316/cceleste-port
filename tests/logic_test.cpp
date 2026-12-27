/* Headless check of the game logic: plays upstream's test-tas.txt through celeste.c with every drawing/sound callback replaced
 * by a hash of its arguments, and prints one hash per 100 frames and a final one. The same source is built for the host and for
 * the SF3500 (run under qemu-mipsel); the fixed point build must print identical lines on both. Usage: logic_test tas.txt */
#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include "celeste.h"
#include "tilemap.h"

static uint64_t h = 1469598103934665603ULL;
static void mix(uint64_t v) { h ^= v; h *= 1099511628211ULL; }
static int buttons;

static int cb(CELESTE_P8_CALLBACK_TYPE call, ...) {
	va_list a; va_start(a, call);
	int n = 0, ret = 0;
	switch (call) {
		case CELESTE_P8_MUSIC: n = 3; break;
		case CELESTE_P8_SPR: n = 7; break;
		case CELESTE_P8_BTN: { int b = va_arg(a, int); ret = !!(buttons & (1 << b)); mix(0x100 + b); va_end(a); return ret; }
		case CELESTE_P8_SFX: n = 1; break;
		case CELESTE_P8_PAL: n = 2; break;
		case CELESTE_P8_PAL_RESET: break;
		case CELESTE_P8_CIRCFILL: n = 4; break;
		case CELESTE_P8_PRINT: { const char *s = va_arg(a, const char *); for (; *s; s++) mix((unsigned char)*s); n = 3; break; }
		case CELESTE_P8_RECTFILL: n = 5; break;
		case CELESTE_P8_LINE: n = 5; break;
		case CELESTE_P8_MGET: { int x = va_arg(a, int), y = va_arg(a, int); va_end(a); return tilemap_data[x + y * 128]; }
		case CELESTE_P8_CAMERA: n = 2; break;
		case CELESTE_P8_FGET: { int t = va_arg(a, int), f = va_arg(a, int); va_end(a);
			return t < (int)(sizeof tile_flags / sizeof *tile_flags) && (tile_flags[t] & (1 << f)) != 0; }
		case CELESTE_P8_MAP: n = 7; break;
	}
	mix((uint64_t)call);
	for (int i = 0; i < n; i++) mix((uint32_t)va_arg(a, int));
	va_end(a);
	return ret;
}

int main(int argc, char **argv) {
	FILE *tas = argc > 1 ? fopen(argv[1], "r") : NULL;
	if (!tas) { fprintf(stderr, "usage: %s tas.txt\n", argv[0]); return 2; }
	Celeste_P8_set_call_func(cb);
	Celeste_P8_set_rndseed(8);
	Celeste_P8_init();
	int frames = 0;
	for (int t = 1;; t++) {
		if (t == 1) buttons = 1 << 4;
		else if (t > 80) { int b; if (fscanf(tas, "%d,", &b) != 1) break; buttons = b; }
		else buttons = 0;
		Celeste_P8_update();
		Celeste_P8_draw();
		frames++;
		if (frames % 100 == 0) printf("frame %d %016llx\n", frames, (unsigned long long)h);
	}
	printf("frames %d final %016llx\n", frames, (unsigned long long)h);
	return 0;
}
