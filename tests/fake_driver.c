/* Stand-in for the device's driver_sf3500.so for running the port under qemu-mipsel: accepts frames and audio, writes a few
 * frames as PPM files into $FAKE_OUT, reports the audio it was given, and ends the program after $FAKE_FRAMES frames.
 * Build: see tests/run_qemu_test.sh */
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int frames, limit = 600;
static long audio_frames, nonzero; static int peak;
int video_drivers_init(void) { const char *l = getenv("FAKE_FRAMES"); if (l) limit = atoi(l); return 1; }
void video_driver_deinit(void) {}
static void dump(const unsigned short *p, int w, int h, int pitch, const char *tag) {
	const char *dir = getenv("FAKE_OUT"); if (!dir) return;
	char path[512]; snprintf(path, sizeof path, "%s/frame-%s.ppm", dir, tag);
	FILE *f = fopen(path, "wb"); if (!f) return;
	fprintf(f, "P6\n%d %d\n255\n", w, h);
	for (int y = 0; y < h; y++) for (int x = 0; x < w; x++) {
		unsigned v = ((const unsigned short *)((const char *)p + y * pitch))[x];
		unsigned char c[3] = { (unsigned char)(((v >> 11) & 31) * 255 / 31), (unsigned char)(((v >> 5) & 63) * 255 / 63), (unsigned char)((v & 31) * 255 / 31) };
		fwrite(c, 1, 3, f);
	}
	fclose(f);
}
int video_driver_disp_frame(void *src, int w, int h, int pitch) {
	frames++;
	if (frames == 1) fprintf(stderr, "fake driver: frame size %dx%d pitch %d\n", w, h, pitch);
	{   /* $FAKE_DUMP: comma separated frame numbers to save as PPM, in addition to the first, 30th, 200th and last */
		const char *d = getenv("FAKE_DUMP"); int want = frames == 30 || frames == 200 || frames == limit;
		for (; d && *d; ) { int n = atoi(d); if (n == frames) want = 1; d = strchr(d, ','); if (d) d++; }
		if (want) { char t[16]; snprintf(t, sizeof t, "%d", frames); dump((const unsigned short *)src, w, h, pitch, t); }
	}
	if (frames >= limit) {
		fprintf(stderr, "fake driver: %d frames shown; audio %ld frames, %ld non-zero samples, peak %d\n", frames, audio_frames, nonzero, peak);
		fflush(stderr); exit(0);
	}
	return 0;
}
int sound_driver_init(void *name, int rate, int ch) { (void)name; fprintf(stderr, "fake driver: audio init rate %d channels %d\n", rate, ch); return 1; }
int sound_driver_playframe(const void *buf, int n) {
	const short *s = (const short *)buf; audio_frames += n;
	for (int i = 0; i < n * 2; i++) { if (s[i]) nonzero++; int a = abs(s[i]); if (a > peak) peak = a; }
	return n;
}
int sound_driver_deinit(void) { return 0; }
