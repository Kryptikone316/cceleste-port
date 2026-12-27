/* Finds the player's own copy of Celeste Classic's data files (the `data` folder of the ccleste release or repository) and
 * hands out their bytes. This port ships none of them.
 *
 * Looked for in the game folder, in this order:
 *   1. an unpacked `data/` folder next to the program's other files (data/gfx.bmp, data/snd0.wav, ...)
 *   2. any `*.zip` in the game folder that holds such a `data/` folder at any depth: the ccleste release (ccleste-win.zip) or
 *      a "Download ZIP" of the ccleste repository, as downloaded, without unpacking it
 * File names are matched without regard to case. */
#ifndef GAMEFS_HPP
#define GAMEFS_HPP
#include <stddef.h>

/* Looks for the data under `dir` and checks that every file the game needs is there. Returns 0 if it is complete. Otherwise
 * returns nonzero and logs which files are missing. */
int gamefs_open(const char *dir);

/* Bytes of `data/<name>` (for example "gfx.bmp"), allocated with malloc, or NULL if there is no such file. */
unsigned char *gamefs_read(const char *name, size_t *len);

/* Where the data came from, for the log: a folder or a zip file name. */
const char *gamefs_source(void);
#endif
