#include "gamefs.hpp"

#include <dirent.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>

#pragma GCC diagnostic ignored "-Wunused-function"
#define STB_IMAGE_IMPLEMENTATION
#define STBI_ONLY_BMP
#define STBI_SUPPORT_ZLIB
#define STBI_NO_STDIO
#include "third_party/stb_image.h"

/* Every file the game opens. Kept in step with LoadData() in frontend.cpp. */
static const char *const kNeeded[] = {
	"gfx.bmp", "font.bmp",
	"snd0.wav", "snd1.wav", "snd2.wav", "snd3.wav", "snd4.wav", "snd5.wav", "snd6.wav", "snd7.wav", "snd8.wav", "snd9.wav",
	"snd13.wav", "snd14.wav", "snd15.wav", "snd16.wav", "snd23.wav", "snd35.wav", "snd37.wav", "snd38.wav", "snd40.wav",
	"snd50.wav", "snd51.wav", "snd54.wav", "snd55.wav",
	"mus0.ogg", "mus10.ogg", "mus20.ogg", "mus30.ogg", "mus40.ogg",
};

struct ZipEntry { char name[128]; uint32_t off, csize, usize; int method; };

static char g_dir[512];       /* folder holding unpacked files, "" if the data is in a zip */
static unsigned char *g_zip;  /* the whole zip, in memory */
static size_t g_ziplen;
static ZipEntry *g_ent; static int g_nent;
static char g_source[600] = "";

static unsigned le16(const unsigned char *p) { return p[0] | (p[1] << 8); }
static uint32_t le32(const unsigned char *p) { return p[0] | (p[1] << 8) | (p[2] << 16) | ((uint32_t)p[3] << 24); }

static unsigned char *slurp(const char *path, size_t *len) {
	FILE *f = fopen(path, "rb");
	if (!f) return NULL;
	fseek(f, 0, SEEK_END); long n = ftell(f); fseek(f, 0, SEEK_SET);
	if (n < 0) { fclose(f); return NULL; }
	unsigned char *b = (unsigned char *)malloc(n ? (size_t)n : 1);
	if (!b || fread(b, 1, (size_t)n, f) != (size_t)n) { free(b); fclose(f); return NULL; }
	fclose(f);
	*len = (size_t)n;
	return b;
}

/* Fills g_ent from the zip's central directory, keeping only the entries inside a folder called "data". */
static int zip_index(void) {
	if (g_ziplen < 22) return -1;
	size_t e = g_ziplen - 22;
	for (;; e--) {
		if (le32(g_zip + e) == 0x06054b50) break;
		if (e == 0 || g_ziplen - e > 22 + 65535) return -1;
	}
	int n = (int)le16(g_zip + e + 10);
	size_t p = le32(g_zip + e + 16);
	g_ent = (ZipEntry *)calloc((size_t)n + 1, sizeof(ZipEntry));
	g_nent = 0;
	for (int i = 0; i < n; i++) {
		if (p + 46 > g_ziplen || le32(g_zip + p) != 0x02014b50) break;
		unsigned nl = le16(g_zip + p + 28), xl = le16(g_zip + p + 30), cl = le16(g_zip + p + 32);
		if (p + 46 + nl > g_ziplen) break;
		char nm[512];
		size_t k = nl < sizeof nm - 1 ? nl : sizeof nm - 1;
		memcpy(nm, g_zip + p + 46, k); nm[k] = 0;
		for (char *c = nm; *c; c++) if (*c == '\\') *c = '/';
		/* keep "<anything>/data/<file>" and remember it as "<file>" */
		const char *d = NULL;
		for (const char *s = nm; (s = strcasestr(s, "data/")); s++)
			if (s == nm || s[-1] == '/') { d = s + 5; break; }
		if (d && *d && !strchr(d, '/') && strlen(d) < sizeof g_ent[0].name) {
			ZipEntry *z = &g_ent[g_nent++];
			strcpy(z->name, d);
			z->method = (int)le16(g_zip + p + 10);
			z->csize = le32(g_zip + p + 20);
			z->usize = le32(g_zip + p + 24);
			z->off = le32(g_zip + p + 42);
		}
		p += 46 + nl + xl + cl;
	}
	return g_nent ? 0 : -1;
}

static unsigned char *zip_read(const char *name, size_t *len) {
	for (int i = 0; i < g_nent; i++) {
		ZipEntry *z = &g_ent[i];
		if (strcasecmp(z->name, name)) continue;
		size_t p = z->off;
		if (p + 30 > g_ziplen || le32(g_zip + p) != 0x04034b50) return NULL;
		p += 30 + le16(g_zip + p + 26) + le16(g_zip + p + 28);
		if (p + z->csize > g_ziplen) return NULL;
		if (z->method == 0) {
			unsigned char *o = (unsigned char *)malloc(z->usize ? z->usize : 1);
			if (!o) return NULL;
			memcpy(o, g_zip + p, z->usize); *len = z->usize; return o;
		}
		if (z->method == 8) {
			int m = 0;
			unsigned char *o = (unsigned char *)stbi_zlib_decode_noheader_malloc((const char *)g_zip + p, (int)z->csize, &m);
			if (!o || (uint32_t)m != z->usize) { free(o); return NULL; }
			*len = (size_t)m; return o;
		}
		return NULL;
	}
	return NULL;
}

unsigned char *gamefs_read(const char *name, size_t *len) {
	if (g_dir[0]) {
		char path[640];
		snprintf(path, sizeof path, "%s/%s", g_dir, name);
		return slurp(path, len);
	}
	return zip_read(name, len);
}

const char *gamefs_source(void) { return g_source; }

static int missing_files(void) {
	int missing = 0;
	for (size_t i = 0; i < sizeof kNeeded / sizeof *kNeeded; i++) {
		size_t n; unsigned char *b = gamefs_read(kNeeded[i], &n);
		if (!b) { fprintf(stderr, "gamefs: missing data/%s\n", kNeeded[i]); missing++; }
		free(b);
	}
	return missing;
}

static int is_dir(const char *p) { struct stat st; return stat(p, &st) == 0 && S_ISDIR(st.st_mode); }

/* "data" in the given folder, whatever its case. */
static int find_data_dir(const char *dir, char *out, size_t cap) {
	DIR *d = opendir(dir);
	if (!d) return 0;
	int found = 0;
	while (struct dirent *e = readdir(d)) {
		if (strcasecmp(e->d_name, "data")) continue;
		snprintf(out, cap, "%s/%s", dir, e->d_name);
		if (is_dir(out)) { found = 1; break; }
	}
	closedir(d);
	return found;
}

int gamefs_open(const char *dir) {
	g_dir[0] = 0;
	if (find_data_dir(dir, g_dir, sizeof g_dir)) {
		snprintf(g_source, sizeof g_source, "%s", g_dir);
		int m = missing_files();
		if (!m) return 0;
		fprintf(stderr, "gamefs: the folder %s is incomplete (%d files missing)\n", g_dir, m);
		g_dir[0] = 0;
	}
	DIR *d = opendir(dir);
	if (!d) { fprintf(stderr, "gamefs: cannot open %s\n", dir); return 1; }
	char best[600] = "";
	while (struct dirent *e = readdir(d)) {
		size_t l = strlen(e->d_name);
		if (l < 5 || strcasecmp(e->d_name + l - 4, ".zip")) continue;
		char path[600];
		snprintf(path, sizeof path, "%s/%s", dir, e->d_name);
		free(g_zip); free(g_ent); g_zip = NULL; g_ent = NULL; g_nent = 0;
		g_zip = slurp(path, &g_ziplen);
		if (!g_zip || zip_index() != 0) { fprintf(stderr, "gamefs: %s has no data/ folder\n", path); continue; }
		snprintf(g_source, sizeof g_source, "%s", path);
		if (missing_files() == 0) { closedir(d); return 0; }
		snprintf(best, sizeof best, "%s", path);
	}
	closedir(d);
	if (!best[0]) fprintf(stderr, "gamefs: no data folder and no zip with one in %s\n", dir);
	return 1;
}
