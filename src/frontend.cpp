/* SF3500 frontend for ccleste (Celeste Classic C port). Replaces
 * sdl12main.c's video-mode/event/audio plumbing with the device's real
 * hwdisp/joykey/sf3500_mixer backends, reusing its pico8emu/Xblit/p8_*
 * software-blit drawing code verbatim (that part is pure SDL_Surface
 * manipulation with zero display-device assumptions, so it needs no
 * changes - see cceleste_handoff memory). */
#include <SDL.h>
#define STB_VORBIS_HEADER_ONLY
#include "sf3500/stb_vorbis.h"
#include "sf3500/hwdisp.hpp"
#include "sf3500/joykey.hpp"
#include "sf3500/sf3500_mixer.hpp"
#include "celeste.h"
#include "gamefs.hpp"
#include "scores.hpp"
#include "settings.hpp"
#include <sys/stat.h>

#include <math.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <assert.h>
#include <time.h>

static void ErrLog(const char *fmt, ...) {
	va_list ap;
	va_start(ap, fmt);
	vfprintf(stderr, fmt, ap);
	va_end(ap);
}

/* Game draws onto this at native 128x128 (scale=1 - the original desktop
 * build pre-scales 4x in software before its own SDL_Flip; we skip that and
 * let the present step below do a single combined upscale+RGB565 convert,
 * same "own the final buffer" principle as supertux/tinystg). */
#define PICO8_W 128
#define PICO8_H 128
static const int scale = 1;

SDL_Surface *screen = NULL;
SDL_Surface *gfx = NULL;
SDL_Surface *font = NULL;

static const SDL_Color base_palette[16] = {
	{0x00, 0x00, 0x00}, {0x1d, 0x2b, 0x53}, {0x7e, 0x25, 0x53}, {0x00, 0x87, 0x51},
	{0xab, 0x52, 0x36}, {0x5f, 0x57, 0x4f}, {0xc2, 0xc3, 0xc7}, {0xff, 0xf1, 0xe8},
	{0xff, 0x00, 0x4d}, {0xff, 0xa3, 0x00}, {0xff, 0xec, 0x27}, {0x00, 0xe4, 0x36},
	{0x29, 0xad, 0xff}, {0x83, 0x76, 0x9c}, {0xff, 0x77, 0xa8}, {0xff, 0xcc, 0xaa}
};
static SDL_Color palette[16];

static inline Uint32 getcolor(unsigned char idx) {
	SDL_Color c = palette[idx % 16];
	return SDL_MapRGB(screen->format, c.r, c.g, c.b);
}

static void ResetPalette(void) {
	memcpy(palette, base_palette, sizeof palette);
}

static Uint32 getpixel(SDL_Surface *surface, int x, int y) {
	Uint8 *p = (Uint8 *)surface->pixels + y * surface->pitch + x * surface->format->BytesPerPixel;
	return *p; /* gfx/font are always 8bpp, loaded below */
}

static void loadbmpscale(const char *filename, SDL_Surface **s) {
	SDL_Surface *surf = *s;
	if (surf) { SDL_FreeSurface(surf); surf = *s = NULL; }

	size_t blen = 0;
	unsigned char *bbuf = gamefs_read(filename, &blen);
	SDL_Surface *bmp = bbuf ? SDL_LoadBMP_RW(SDL_RWFromConstMem(bbuf, (int)blen), 1) : NULL;
	free(bbuf);
	if (!bmp) {
		ErrLog("error loading bmp '%s': %s\n", filename, SDL_GetError());
		return;
	}

	int w = bmp->w, h = bmp->h;
	surf = SDL_CreateRGBSurface(SDL_SWSURFACE, w * scale, h * scale, 8, 0, 0, 0, 0);
	assert(surf != NULL);
	unsigned char *data = (unsigned char *)surf->pixels;
	for (int y = 0; y < h; y++) for (int x = 0; x < w; x++) {
		unsigned char pix = (unsigned char)getpixel(bmp, x, y);
		for (int i = 0; i < scale; i++) for (int j = 0; j < scale; j++)
			data[x * scale + i + (y * scale + j) * w * scale] = pix;
	}
	SDL_FreeSurface(bmp);
	SDL_SetPalette(surf, SDL_PHYSPAL | SDL_LOGPAL, (SDL_Color *)base_palette, 0, 16);
	SDL_SetColorKey(surf, SDL_SRCCOLORKEY, 0);
	*s = surf;
}

/* ---- audio: static (sfx) + streaming (music) voices via sf3500_mixer ---- */

static Sf3500Voice *sndvoice[64] = {NULL};

struct MusicStream { stb_vorbis *v; int channels; int rate; };
static MusicStream musicstream[5];
static Sf3500Voice *musicvoice[5] = {NULL};
static Sf3500Voice *current_music = NULL;
static int wanted_music = -1;   /* what the game last asked for with music(); played only while the music options allow it */

/* Starts or stops the music so that it matches what the game wants and what the options allow. restart = play from the top
 * (the game asked for a track), otherwise a track that is already playing is left alone. */
static void music_apply(bool restart) {
	Sf3500Voice *want = (wanted_music >= 0 && musicvoice[wanted_music / 10]) ? musicvoice[wanted_music / 10] : NULL;
	if (settings_music_gain() <= 0.f) want = NULL;
	if (current_music && current_music != want) { sf3500_voice_stop(current_music); current_music = NULL; }
	if (want && (restart || current_music != want || !sf3500_voice_playing(want))) {
		current_music = want;
		sf3500_voice_play(want);
	}
}

/* Pushes the volume options to every voice. */
static void apply_volumes(void) {
	float sg = settings_sfx_gain(), mg = settings_music_gain();
	for (int i = 0; i < 64; i++) if (sndvoice[i]) sf3500_voice_set_gain(sndvoice[i], sg);
	for (int i = 0; i < 5; i++) if (musicvoice[i]) sf3500_voice_set_gain(musicvoice[i], mg);
	music_apply(false);
}

static void play_sfx(int id) {
	if (id >= 0 && id < 64 && sndvoice[id] && settings_sfx_gain() > 0.f) sf3500_voice_play(sndvoice[id]); //play() resets position, no separate stop needed
}

static int music_fill(void *userdata, int16_t *dst, int frames_wanted) {
	MusicStream *m = (MusicStream *)userdata;
	int got = stb_vorbis_get_samples_short_interleaved(m->v, m->channels, dst, frames_wanted * m->channels);
	if (got < frames_wanted) {
		/* loop: pico-8 music tracks always loop until explicitly stopped */
		stb_vorbis_seek_start(m->v);
		int remaining = frames_wanted - got;
		got += stb_vorbis_get_samples_short_interleaved(m->v, m->channels, dst + got * m->channels, remaining * m->channels);
	}
	return got;
}

static void LoadData(void) {
	loadbmpscale("gfx.bmp", &gfx);
	loadbmpscale("font.bmp", &font);

	static const int sndids[] = {0,1,2,3,4,5,6,7,8,9,13,14,15,16,23,35,37,38,40,50,51,54,55};
	for (size_t i = 0; i < sizeof sndids / sizeof *sndids; i++) {
		int id = sndids[i];
		char name[32];
		snprintf(name, sizeof name, "snd%i.wav", id);

		SDL_AudioSpec spec;
		Uint8 *wavbuf; Uint32 wavlen;
		size_t flen = 0;
		unsigned char *fbuf = gamefs_read(name, &flen);
		SDL_AudioSpec *got = fbuf ? SDL_LoadWAV_RW(SDL_RWFromConstMem(fbuf, (int)flen), 1, &spec, &wavbuf, &wavlen) : NULL;
		free(fbuf);
		if (!got) {
			ErrLog("snd%i: SDL_LoadWAV: %s\n", id, SDL_GetError());
			continue;
		}
		SDL_AudioCVT cvt;
		if (SDL_BuildAudioCVT(&cvt, spec.format, spec.channels, spec.freq, AUDIO_S16SYS, 2, 48000) < 0) {
			ErrLog("snd%i: SDL_BuildAudioCVT: %s\n", id, SDL_GetError());
			SDL_FreeWAV(wavbuf);
			continue;
		}
		cvt.len = wavlen;
		cvt.buf = (Uint8 *)malloc(wavlen * (size_t)cvt.len_mult);
		memcpy(cvt.buf, wavbuf, wavlen);
		SDL_FreeWAV(wavbuf);
		SDL_ConvertAudio(&cvt);
		/* cvt.buf now owned by the voice for program lifetime - never freed,
		 * ponytail: fine, loaded once at startup, OS reclaims at exit. */
		int frames = cvt.len_cvt / (2 * (int)sizeof(int16_t));
		sndvoice[id] = sf3500_voice_create_static((const int16_t *)cvt.buf, frames);
	}

	static const int musids[] = {0, 10, 20, 30, 40};
	for (size_t i = 0; i < sizeof musids / sizeof *musids; i++) {
		int id = musids[i];
		char name[32];
		snprintf(name, sizeof name, "mus%i.ogg", id);

		int err = 0;
		size_t olen = 0;
		unsigned char *obuf = gamefs_read(name, &olen); /* the decoder reads from this for as long as the game runs */
		stb_vorbis *v = obuf ? stb_vorbis_open_memory(obuf, (int)olen, &err, NULL) : NULL;
		if (!v) {
			ErrLog("mus%i: stb_vorbis_open_memory failed, err=%d\n", id, err);
			free(obuf);
			continue;
		}
		stb_vorbis_info info = stb_vorbis_get_info(v);
		int idx = id / 10;
		musicstream[idx].v = v;
		musicstream[idx].channels = info.channels;
		musicstream[idx].rate = (int)info.sample_rate;
		musicvoice[idx] = sf3500_voice_create_stream(music_fill, &musicstream[idx], (int)info.sample_rate, info.channels);
	}
}

#include "tilemap.h"

static int gettileflag(int tile, int flag) {
	return tile < (int)(sizeof(tile_flags) / sizeof(*tile_flags)) && (tile_flags[tile] & (1 << flag)) != 0;
}

/* ---- on-screen display for transient messages (pause/screenshake) ---- */
static void p8_rectfill(int x0, int y0, int x1, int y1, int col);
static void p8_print(const char *str, int x, int y, int col);

static char osd_text[200] = "";
static int osd_timer = 0;
static void OSDset(const char *fmt, ...) {
	va_list ap;
	va_start(ap, fmt);
	vsnprintf(osd_text, sizeof osd_text, fmt, ap);
	osd_text[sizeof osd_text - 1] = '\0';
	osd_timer = 30;
	va_end(ap);
}
static void OSDdraw(void) {
	if (osd_timer > 0) {
		--osd_timer;
		const int x = 4;
		const int y = 120 + (osd_timer < 10 ? 10 - osd_timer : 0);
		p8_rectfill(x-2, y-2, x+4*(int)strlen(osd_text), y+6, 6);
		p8_rectfill(x-1, y-1, x+4*(int)strlen(osd_text)-1, y+5, 0);
		p8_print(osd_text, x, y, 7);
	}
}

static _Bool enable_screenshake = 1;
static _Bool running = 1;
static void *initial_game_state = NULL;
static Uint16 buttons_state = 0;

/* A temporary SDL_Rect for the one fill call it is made for (the original C code wrote these as compound literals). */
static inline SDL_Rect *rc(int x, int y, int w, int h) {
	static SDL_Rect r;
	r.x = (Sint16)x; r.y = (Sint16)y; r.w = (Uint16)w; r.h = (Uint16)h;
	return &r;
}

/* ---- software blit helpers, verbatim from sdl12main.c (device-agnostic) ---- */

static void p8_line(int, int, int, int, unsigned char);

static inline void Xblit(SDL_Surface *src, SDL_Rect *srcrect, SDL_Surface *dst, SDL_Rect *dstrect, int color, int flipx, int flipy) {
	assert(src && dst && !src->locked && !dst->locked);
	assert(dst->format->BitsPerPixel == 32 && src->format->BitsPerPixel == 8);
	SDL_Rect fulldst;
	if (!dstrect) dstrect = (fulldst = SDL_Rect{0,0,(Uint16)dst->w,(Uint16)dst->h}, &fulldst);

	int srcx, srcy, w, h;
	if (srcrect) {
		int maxw, maxh;
		srcx = srcrect->x; w = srcrect->w;
		if (srcx < 0) { w += srcx; dstrect->x -= srcx; srcx = 0; }
		maxw = src->w - srcx; if (maxw < w) w = maxw;

		srcy = srcrect->y; h = srcrect->h;
		if (srcy < 0) { h += srcy; dstrect->y -= srcy; srcy = 0; }
		maxh = src->h - srcy; if (maxh < h) h = maxh;
	} else {
		srcx = srcy = 0; w = src->w; h = src->h;
	}

	{
		SDL_Rect *clip = &dst->clip_rect;
		int dx, dy;
		dx = clip->x - dstrect->x;
		if (dx > 0) { w -= dx; dstrect->x += dx; srcx += dx; }
		dx = dstrect->x + w - clip->x - clip->w;
		if (dx > 0) w -= dx;

		dy = clip->y - dstrect->y;
		if (dy > 0) { h -= dy; dstrect->y += dy; srcy += dy; }
		dy = dstrect->y + h - clip->y - clip->h;
		if (dy > 0) h -= dy;
	}

	if (w && h) {
		unsigned char *srcpix = (unsigned char *)src->pixels;
		int srcpitch = src->pitch;
		Uint32 *dstpix = (Uint32 *)dst->pixels;
		#define _blitter(dp, xflip) do                                                                  \
		for (int y = 0; y < h; y++) for (int x = 0; x < w; x++) {                                       \
			unsigned char p = srcpix[!xflip ? srcx+x+(srcy+y)*srcpitch : srcx+(w-x-1)+(srcy+y)*srcpitch]; \
			if (p) dstpix[dstrect->x+x + (dstrect->y+y)*dst->w] = getcolor((unsigned char)(dp));         \
		} while(0)
		if (color && flipx) _blitter(color, 1);
		else if (!color && flipx) _blitter(p, 1);
		else if (color && !flipx) _blitter(color, 0);
		else if (!color && !flipx) _blitter(p, 0);
		#undef _blitter
	}
}

static void p8_rectfill(int x0, int y0, int x1, int y1, int col) {
	int w = (x1 - x0 + 1) * scale;
	int h = (y1 - y0 + 1) * scale;
	if (w > 0 && h > 0) {
		SDL_Rect rc = {(Sint16)(x0*scale), (Sint16)(y0*scale), (Uint16)w, (Uint16)h};
		SDL_FillRect(screen, &rc, getcolor((unsigned char)col));
	}
}

static void p8_print(const char *str, int x, int y, int col) {
	for (char c = *str; c; c = *(++str)) {
		c &= 0x7F;
		SDL_Rect srcrc = {(Sint16)(8*(c%16)*scale), (Sint16)(8*(c/16)*scale), (Uint16)(8*scale), (Uint16)(8*scale)};
		SDL_Rect dstrc = {(Sint16)(x*scale), (Sint16)(y*scale), (Uint16)scale, (Uint16)scale};
		Xblit(font, &srcrc, screen, &dstrc, col, 0, 0);
		x += 4;
	}
}

static void p8_line(int x0, int y0, int x1, int y1, unsigned char color) {
	#define CLAMP(v,mn,mx) v = v < mn ? mn : v >= mx ? mx-1 : v;
	CLAMP(x0,0,screen->w); CLAMP(y0,0,screen->h);
	CLAMP(x1,0,screen->w); CLAMP(y1,0,screen->h);
	#undef CLAMP
	Uint32 realcolor = getcolor(color);
	#define PLOT(x,y) do { SDL_FillRect(screen, rc((Sint16)(x*scale),(Sint16)(y*scale),(Uint16)scale,(Uint16)scale), realcolor); } while(0)
	int sx, sy, dx, dy, err, e2;
	dx = abs(x1-x0); dy = abs(y1-y0);
	if (!dx && !dy) return;
	sx = (x0 < x1) ? 1 : -1;
	sy = (y0 < y1) ? 1 : -1;
	err = dx - dy;
	if (!dx) { for (int y = y0; y != y1; y += sy) PLOT(x0,y); return; }
	if (!dy) { for (int x = x0; x != x1; x += sx) PLOT(x,y0); return; }
	while (x0 != x1 || y0 != y1) {
		PLOT(x0,y0);
		e2 = 2*err;
		if (e2 > -dy) { err -= dy; x0 += sx; }
		if (e2 < dx) { err += dx; y0 += sy; }
	}
	#undef PLOT
}

/* ---- pico8emu: verbatim game-callback logic, audio calls swapped for sf3500_mixer ---- */

int pico8emu(CELESTE_P8_CALLBACK_TYPE call, ...) {
	static int camera_x = 0, camera_y = 0;
	if (!enable_screenshake) camera_x = camera_y = 0;

	va_list args;
	int ret = 0;
	va_start(args, call);

	#define   INT_ARG() va_arg(args, int)
	#define  BOOL_ARG() (Celeste_P8_bool_t)va_arg(args, int)
	#define RET_INT(_i)   do {ret = (_i); goto end;} while (0)
	#define RET_BOOL(_b) RET_INT(!!(_b))

	switch (call) {
		case CELESTE_P8_MUSIC: { //music(idx,fade,mask)
			int index = INT_ARG();
			INT_ARG(); //fade - dropped: mixer has no fade ramp, direct switch instead
			//ponytail: a gain-ramp fade would need a timed tween the mixer doesn't expose; direct cut is a minor cosmetic loss, add if it's ever actually noticed
			INT_ARG(); //mask - irrelevant, sfx/music are already separate voice pools

			wanted_music = index;
			music_apply(true);
		} break;
		case CELESTE_P8_SPR: { //spr(sprite,x,y,cols,rows,flipx,flipy)
			int sprite = INT_ARG();
			int x = INT_ARG();
			int y = INT_ARG();
			INT_ARG(); //cols
			INT_ARG(); //rows
			int flipx = BOOL_ARG();
			int flipy = BOOL_ARG();

			if (sprite >= 0) {
				SDL_Rect srcrc = {(Sint16)(8*(sprite%16)*scale), (Sint16)(8*(sprite/16)*scale), (Uint16)(scale*8), (Uint16)(scale*8)};
				SDL_Rect dstrc = {(Sint16)((x-camera_x)*scale), (Sint16)((y-camera_y)*scale), (Uint16)scale, (Uint16)scale};
				Xblit(gfx, &srcrc, screen, &dstrc, 0, flipx, flipy);
			}
		} break;
		case CELESTE_P8_BTN: { //btn(b)
			int b = INT_ARG();
			assert(b >= 0 && b <= 5);
			RET_BOOL(buttons_state & (1 << b));
		} break;
		case CELESTE_P8_SFX: { //sfx(id)
			int id = INT_ARG();
			scores_on_sfx(id);
			play_sfx(id);
		} break;
		case CELESTE_P8_PAL: { //pal(a,b)
			int a = INT_ARG();
			int b = INT_ARG();
			if (a >= 0 && a < 16 && b >= 0 && b < 16) palette[a] = base_palette[b];
		} break;
		case CELESTE_P8_PAL_RESET: { //pal()
			ResetPalette();
		} break;
		case CELESTE_P8_CIRCFILL: { //circfill(x,y,r,col)
			int cx = INT_ARG() - camera_x;
			int cy = INT_ARG() - camera_y;
			int r = INT_ARG();
			int col = INT_ARG();
			Uint32 realcolor = getcolor((unsigned char)col);

			if (r <= 1) {
				SDL_FillRect(screen, rc((Sint16)(scale*(cx-1)), (Sint16)(scale*cy), (Uint16)(scale*3), (Uint16)scale), realcolor);
				SDL_FillRect(screen, rc((Sint16)(scale*cx), (Sint16)(scale*(cy-1)), (Uint16)scale, (Uint16)(scale*3)), realcolor);
			} else if (r <= 2) {
				SDL_FillRect(screen, rc((Sint16)(scale*(cx-2)), (Sint16)(scale*(cy-1)), (Uint16)(scale*5), (Uint16)(scale*3)), realcolor);
				SDL_FillRect(screen, rc((Sint16)(scale*(cx-1)), (Sint16)(scale*(cy-2)), (Uint16)(scale*3), (Uint16)(scale*5)), realcolor);
			} else if (r <= 3) {
				SDL_FillRect(screen, rc((Sint16)(scale*(cx-3)), (Sint16)(scale*(cy-1)), (Uint16)(scale*7), (Uint16)(scale*3)), realcolor);
				SDL_FillRect(screen, rc((Sint16)(scale*(cx-1)), (Sint16)(scale*(cy-3)), (Uint16)(scale*3), (Uint16)(scale*7)), realcolor);
				SDL_FillRect(screen, rc((Sint16)(scale*(cx-2)), (Sint16)(scale*(cy-2)), (Uint16)(scale*5), (Uint16)(scale*5)), realcolor);
			} else {
				int f = 1 - r, ddFx = 1, ddFy = -2*r, x = 0, y = r;
				p8_line(cx,cy-y, cx,cy+r, (unsigned char)col);
				p8_line(cx+r,cy, cx-r,cy, (unsigned char)col);
				while (x < y) {
					if (f >= 0) { y--; ddFy += 2; f += ddFy; }
					x++; ddFx += 2; f += ddFx;
					p8_line(cx+x,cy+y, cx-x,cy+y, (unsigned char)col);
					p8_line(cx+x,cy-y, cx-x,cy-y, (unsigned char)col);
					p8_line(cx+y,cy+x, cx-y,cy+x, (unsigned char)col);
					p8_line(cx+y,cy-x, cx-y,cy-x, (unsigned char)col);
				}
			}
		} break;
		case CELESTE_P8_PRINT: { //print(str,x,y,col)
			const char *str = va_arg(args, const char *);
			int rawx = INT_ARG(), rawy = INT_ARG();
			scores_on_print(str, rawx, rawy);
			int x = rawx - camera_x;
			int y = rawy - camera_y;
			int col = INT_ARG() % 16;
			p8_print(str,x,y,col);
		} break;
		case CELESTE_P8_RECTFILL: { //rectfill(x0,y0,x1,y1,col)
			int x0 = INT_ARG() - camera_x;
			int y0 = INT_ARG() - camera_y;
			int x1 = INT_ARG() - camera_x;
			int y1 = INT_ARG() - camera_y;
			int col = INT_ARG();
			p8_rectfill(x0,y0,x1,y1,col);
		} break;
		case CELESTE_P8_LINE: { //line(x0,y0,x1,y1,col)
			int x0 = INT_ARG() - camera_x;
			int y0 = INT_ARG() - camera_y;
			int x1 = INT_ARG() - camera_x;
			int y1 = INT_ARG() - camera_y;
			int col = INT_ARG();
			p8_line(x0,y0,x1,y1,(unsigned char)col);
		} break;
		case CELESTE_P8_MGET: { //mget(tx,ty)
			int tx = INT_ARG();
			int ty = INT_ARG();
			RET_INT(tilemap_data[tx+ty*128]);
		} break;
		case CELESTE_P8_CAMERA: { //camera(x,y)
			if (enable_screenshake) { camera_x = INT_ARG(); camera_y = INT_ARG(); }
		} break;
		case CELESTE_P8_FGET: { //fget(tile,flag)
			int tile = INT_ARG();
			int flag = INT_ARG();
			RET_INT(gettileflag(tile, flag));
		} break;
		case CELESTE_P8_MAP: { //map(mx,my,tx,ty,mw,mh,mask)
			int mx = INT_ARG(), my = INT_ARG();
			int tx = INT_ARG(), ty = INT_ARG();
			int mw = INT_ARG(), mh = INT_ARG();
			int mask = INT_ARG();
			for (int x = 0; x < mw; x++) for (int y = 0; y < mh; y++) {
				int tile = tilemap_data[x + mx + (y + my)*128];
				if (mask == 0 || (mask == 4 && tile_flags[tile] == 4) || gettileflag(tile, mask != 4 ? mask-1 : mask)) {
					SDL_Rect srcrc = {(Sint16)(8*(tile%16)*scale), (Sint16)(8*(tile/16)*scale), (Uint16)(scale*8), (Uint16)(scale*8)};
					SDL_Rect dstrc = {(Sint16)((tx+x*8-camera_x)*scale), (Sint16)((ty+y*8-camera_y)*scale), (Uint16)(scale*8), (Uint16)(scale*8)};
					Xblit(gfx, &srcrc, screen, &dstrc, 0, 0, 0);
				}
			}
		} break;
	}

	end:
	va_end(args);
	return ret;
}

/* ---- present: 128x128 32bpp -> RGB565, nearest 4x upscale, hwdisp ---- */

/* 128*4=512 would exceed the real 640x480 HCGE canvas in height once padded
 * to 4:3 - confirmed on real hardware (log: "Frame is too large than screen
 * size" every frame, black screen with audio still playing). 384x384 (then
 * padded to 512x384 for 4:3) fits with margin. */
#define HW_SCALE 3
#define OUT_W (PICO8_W * HW_SCALE)
#define OUT_H (PICO8_H * HW_SCALE)
static unsigned short presentbuf[OUT_W * OUT_H];

static void Present(void) {
	for (int y = 0; y < PICO8_H; y++) {
		Uint32 *srow = (Uint32 *)((Uint8 *)screen->pixels + y * screen->pitch);
		for (int x = 0; x < PICO8_W; x++) {
			Uint32 px = srow[x];
			unsigned short c = (unsigned short)(((px >> 8) & 0xF800) | ((px >> 5) & 0x07E0) | ((px >> 3) & 0x001F));
			for (int j = 0; j < HW_SCALE; j++) {
				unsigned short *drow = presentbuf + (y*HW_SCALE+j) * OUT_W + x*HW_SCALE;
				for (int i = 0; i < HW_SCALE; i++) drow[i] = c;
			}
		}
	}
	hwdisp_present(presentbuf, OUT_W, OUT_H, OUT_W * sizeof(unsigned short));
}

/* ---- menus ----
 * Everything here is drawn with the game's own font, strawberry sprite, sounds and, behind the main menu, its own title screen. */

enum Ui { UI_GAME, UI_MAIN, UI_SCORES, UI_SCORES_RESET, UI_OPTIONS, UI_PAUSE };
static Ui ui = UI_MAIN;
static Ui options_from = UI_MAIN;     /* where Back leaves the options to: the main menu or the pause menu */
static int cursor_main = 0, cursor_pause = 0, cursor_options = 0;
static SDL_Surface *snapshot = NULL;  /* the last game frame, kept while the pause menu is up */
static int inject_a = 0;              /* frames of "A held" fed to the game's title screen, so Play starts the game */

static void ui_text(const char *str, int x, int y, int col) { p8_print(str, x, y, col); }
static void ui_center(const char *str, int y, int col) { p8_print(str, (PICO8_W - 4 * (int)strlen(str)) / 2, y, col); }
static void ui_spr(int sprite, int x, int y) {   /* an 8x8 sprite of the game's own sheet, never shaken */
	SDL_Rect srcrc = {(Sint16)(8*(sprite%16)*scale), (Sint16)(8*(sprite/16)*scale), (Uint16)(scale*8), (Uint16)(scale*8)};
	SDL_Rect dstrc = {(Sint16)(x*scale), (Sint16)(y*scale), (Uint16)scale, (Uint16)scale};
	Xblit(gfx, &srcrc, screen, &dstrc, 0, 0, 0);
}
static void ui_box(int x0, int y0, int x1, int y1) {   /* black panel with a thin grey frame, like the game's own text boxes */
	p8_rectfill(x0, y0, x1, y1, 5);
	p8_rectfill(x0 + 1, y0 + 1, x1 - 1, y1 - 1, 0);
}
static void ui_cursor(int x, int y) { ui_spr(26, x, y - 1); }   /* the strawberry */
static void ui_sfx(int id) { play_sfx(id); }
/* sounds of the game that fit a menu: 1 is the jump, 13 the strawberry, 2 the wall jump, 0 the death */
enum { SFX_MOVE = 1, SFX_OK = 13, SFX_BACK = 2, SFX_WARN = 0 };

struct Nav { int up, down, left, right, ok, back, start, x; };
static Nav read_nav(unsigned jk, unsigned pressed) {
	static int hold_l = 0, hold_r = 0;
	Nav n = {0, 0, 0, 0, 0, 0, 0, 0};
	n.up = !!(pressed & (1 << JK_UP));
	n.down = !!(pressed & (1 << JK_DOWN));
	n.ok = !!(pressed & (1 << JK_A));
	n.back = !!(pressed & (1 << JK_B));
	n.start = !!(pressed & (1 << JK_START));
	n.x = !!(pressed & (1 << JK_X));
	/* left/right repeat while held: after about 0.4 s, then every 0.1 s */
	hold_l = (jk & (1 << JK_LEFT)) ? hold_l + 1 : 0;
	hold_r = (jk & (1 << JK_RIGHT)) ? hold_r + 1 : 0;
	n.left = hold_l == 1 || (hold_l > 12 && (hold_l - 12) % 3 == 0);
	n.right = hold_r == 1 || (hold_r > 12 && (hold_r - 12) % 3 == 0);
	return n;
}

static void flush_saves(void) { scores_flush(); settings_save(); }

/* Back to a fresh game: the title screen, scores for a new run. */
static void reset_game(void) {
	if (initial_game_state) Celeste_P8_load_state(initial_game_state);
	Celeste_P8_set_rndseed((unsigned)(time(NULL) + SDL_GetTicks()));
	for (int i = 0; i < 64; i++) if (sndvoice[i]) sf3500_voice_stop(sndvoice[i]);
	wanted_music = -1;
	music_apply(false);
	Celeste_P8_init();
	scores_new_run();
}

static void go_main_menu(void) {
	flush_saves();
	reset_game();   /* the game's title screen is the backdrop of the main menu, so it has to be showing */
	ui = UI_MAIN;
}

static void draw_main_menu(void) {
	static const char *const items[4] = {"play celeste classic", "high score", "options", "exit game"};
	p8_rectfill(0, 76, 127, 127, 0);    /* covers the title screen's own "x+c" and credits */
	for (int i = 0; i < 4; i++) {
		int y = 82 + i * 9;
		ui_center(items[i], y, i == cursor_main ? 7 : 5);
		if (i == cursor_main) ui_cursor((PICO8_W - 4 * (int)strlen(items[i])) / 2 - 11, y);
	}
}

static void draw_scores(void) {
	p8_rectfill(0, 0, 127, 127, 0);
	ui_spr(26, 28, 11); ui_spr(26, 92, 11);
	ui_center("high score", 14, 7);
	const HighScore *b = scores_best();
	if (!b) {
		ui_center("no run yet", 52, 6);
	} else {
		char name[32], line[40];
		scores_stage_name(b->stage, name, sizeof name);
		ui_center("stage", 38, 5);
		ui_center(name, 46, 7);
		ui_center("score", 62, 5);
		snprintf(line, sizeof line, "x%d", b->score);
		int w = 4 * (int)strlen(line) + 9;
		int x = (PICO8_W - w) / 2;
		ui_spr(26, x, 69);
		ui_text(line, x + 9, 72, 7);
	}
	if (ui == UI_SCORES_RESET) {
		ui_box(14, 82, 113, 112);
		ui_center("reset the high score?", 88, 8);
		ui_center("a yes     b no", 100, 6);
	} else {
		ui_center(b ? "x reset   b back" : "b back", 116, 5);
	}
}

static const int OPT_ROWS = 7;
static void draw_bar(int x, int y, int level, int col_on) {
	for (int i = 0; i < VOL_MAX; i++) p8_rectfill(x + i * 3, y, x + i * 3 + 1, y + 4, i < level ? col_on : 5);
}
static void draw_options(void) {
	p8_rectfill(0, 0, 127, 127, 0);
	ui_center("options", 8, 7);
	static const char *const labels[7] = {"sound effects", "effects volume", "music", "music volume", "mute all", "screenshake", "back"};
	for (int i = 0; i < OPT_ROWS; i++) {
		int y = 24 + i * 11;
		int sel = i == cursor_options;
		ui_text(labels[i], 12, y, sel ? 7 : 6);
		if (sel) ui_cursor(2, y);
		char *v = NULL; int bar = -1, dim = 0;
		switch (i) {
			case 0: v = (char *)(g_set.sfx_on ? "on" : "off"); break;
			case 1: bar = g_set.sfx_vol; dim = !g_set.sfx_on; break;
			case 2: v = (char *)(g_set.music_on ? "on" : "off"); break;
			case 3: bar = g_set.music_vol; dim = !g_set.music_on; break;
			case 4: v = (char *)(g_set.mute ? "on" : "off"); break;
			case 5: v = (char *)(enable_screenshake ? "on" : "off"); break;
		}
		int vcol = (i == 4 && g_set.mute) ? 8 : (sel ? 7 : 6);
		if (v) ui_text(v, 86, y, vcol);
		if (bar >= 0) draw_bar(86, y, bar, (g_set.mute || dim) ? 6 : 7);
	}
	if (g_set.mute) ui_center("everything is muted", 104, 8);
	ui_center(cursor_options == OPT_ROWS - 1 ? "a back" : "left right change   b back", 116, 5);
}

static void draw_pause(void) {
	static const char *const items[3] = {"continue", "options", "main menu"};
	ui_box(28, 38, 99, 92);
	ui_center("paused", 44, 6);
	for (int i = 0; i < 3; i++) {
		int y = 58 + i * 10;
		ui_center(items[i], y, i == cursor_pause ? 7 : 5);
		if (i == cursor_pause) ui_cursor(34, y);
	}
}

/* returns 1 if the options screen should close */
static int options_input(const Nav &n) {
	int d = 0, flip = 0;
	if (n.up) { cursor_options = (cursor_options + OPT_ROWS - 1) % OPT_ROWS; ui_sfx(SFX_MOVE); return 0; }
	if (n.down) { cursor_options = (cursor_options + 1) % OPT_ROWS; ui_sfx(SFX_MOVE); return 0; }
	if (n.back || n.start) { ui_sfx(SFX_BACK); return 1; }
	if (n.left) d = -1;
	if (n.right) d = 1;
	if (n.ok) flip = 1;
	if (!d && !flip) return 0;
	int changed = 0, preview = 0;
	switch (cursor_options) {
		case 0: if (d || flip) { g_set.sfx_on = !g_set.sfx_on; changed = preview = 1; } break;
		case 1: { int v = g_set.sfx_vol + d; if (d && v >= 0 && v <= VOL_MAX) { g_set.sfx_vol = v; changed = preview = 1; } } break;
		case 2: if (d || flip) { g_set.music_on = !g_set.music_on; changed = 1; } break;
		case 3: { int v = g_set.music_vol + d; if (d && v >= 0 && v <= VOL_MAX) { g_set.music_vol = v; changed = 1; } } break;
		case 4: if (d || flip) { g_set.mute = !g_set.mute; changed = preview = 1; } break;
		case 5: if (d || flip) { enable_screenshake = !enable_screenshake; g_set.shake = enable_screenshake; changed = 1; ui_sfx(SFX_MOVE); } break;
		case 6: if (flip) { ui_sfx(SFX_BACK); return 1; } break;
	}
	if (changed) { apply_volumes(); if (preview) ui_sfx(SFX_MOVE); }
	return 0;
}

static void DoExit(void) {
	flush_saves();
	hwdisp_deinit();
	sf3500_mixer_deinit();
	exit(0);
}

/* ---- input + main loop ---- */

static void mainLoop(void) {
	unsigned int jk = joykey_read();
	static unsigned int prev_jk = 0;
	unsigned int pressed = jk & ~prev_jk;
	prev_jk = jk;

	//standing failsafe exit convention on this device
	if ((jk & ((1<<JK_SELECT)|(1<<JK_START))) == ((1<<JK_SELECT)|(1<<JK_START))) DoExit();

	Nav nav = read_nav(jk, pressed);
	static int flush_timer = 0;
	if (++flush_timer >= 900) { flush_timer = 0; scores_flush(); }   /* every half minute at most, only if the best run changed */

	switch (ui) {
	case UI_MAIN: {
		buttons_state = 0;   /* the game's title screen must not see the pad: A there would start the game */
		if (inject_a > 0) { buttons_state |= 1 << 4; inject_a--; }
		Celeste_P8_update();
		Celeste_P8_draw();
		if (nav.up) { cursor_main = (cursor_main + 3) % 4; ui_sfx(SFX_MOVE); }
		if (nav.down) { cursor_main = (cursor_main + 1) % 4; ui_sfx(SFX_MOVE); }
		if (nav.ok || nav.start) {
			ui_sfx(SFX_OK);
			switch (cursor_main) {
				case 0: ui = UI_GAME; inject_a = 2; break;   /* the game's own title screen takes it from here */
				case 1: ui = UI_SCORES; break;
				case 2: options_from = UI_MAIN; cursor_options = 0; ui = UI_OPTIONS; break;
				case 3: DoExit(); break;
			}
		}
		if (ui == UI_MAIN) draw_main_menu();
	} break;

	case UI_SCORES:
		draw_scores();
		if (nav.back || nav.start) { ui_sfx(SFX_BACK); ui = UI_MAIN; }
		else if (nav.x && scores_best()) { ui_sfx(SFX_WARN); ui = UI_SCORES_RESET; }
		break;

	case UI_SCORES_RESET:
		draw_scores();
		if (nav.ok) { scores_reset(); ui_sfx(SFX_OK); ui = UI_SCORES; }
		else if (nav.back || nav.start) { ui_sfx(SFX_BACK); ui = UI_SCORES; }
		break;

	case UI_OPTIONS:
		draw_options();
		if (options_input(nav)) { settings_save(); ui = options_from; }
		break;

	case UI_PAUSE:
		SDL_BlitSurface(snapshot, NULL, screen, NULL);
		draw_pause();
		if (nav.up) { cursor_pause = (cursor_pause + 2) % 3; ui_sfx(SFX_MOVE); }
		if (nav.down) { cursor_pause = (cursor_pause + 1) % 3; ui_sfx(SFX_MOVE); }
		if (nav.start || nav.back) { ui_sfx(SFX_BACK); ui = UI_GAME; }
		else if (nav.ok) {
			ui_sfx(SFX_OK);
			if (cursor_pause == 0) ui = UI_GAME;
			else if (cursor_pause == 1) { options_from = UI_PAUSE; cursor_options = 0; ui = UI_OPTIONS; }
			else go_main_menu();
		}
		break;

	case UI_GAME: {
		//hold L1+R1 for 30 frames to start the game over, from its title screen
		static int reset_timer = 0;
		if (initial_game_state && (jk & (1<<JK_L1)) && (jk & (1<<JK_R1))) {
			if (++reset_timer >= 30) {
				reset_timer = 0;
				OSDset("reset");
				reset_game();
			}
		} else reset_timer = 0;

		if (pressed & (1<<JK_START)) {
			scores_flush();
			SDL_BlitSurface(screen, NULL, snapshot, NULL);
			cursor_pause = 0;
			ui = UI_PAUSE;
			draw_pause();
			break;
		}
		if (pressed & (1<<JK_X)) {
			enable_screenshake = !enable_screenshake;
			g_set.shake = enable_screenshake;
			settings_save();
			OSDset("screenshake: %s", enable_screenshake ? "on" : "off");
		}

		buttons_state = 0;
		if (jk & (1<<JK_LEFT))  buttons_state |= (1<<0);
		if (jk & (1<<JK_RIGHT)) buttons_state |= (1<<1);
		if (jk & (1<<JK_UP))    buttons_state |= (1<<2);
		if (jk & (1<<JK_DOWN))  buttons_state |= (1<<3);
		if (jk & (1<<JK_A))     buttons_state |= (1<<4); //jump
		if (jk & (1<<JK_B))     buttons_state |= (1<<5); //dash
		if (inject_a > 0) { buttons_state |= (1<<4); inject_a--; }

		Celeste_P8_update();
		Celeste_P8_draw();
		OSDdraw();
	} break;
	}

	Present();

	//30fps pacing, alternating 33/34ms like the original (33.333... avg)
	static int t = 0;
	static unsigned frame_start = 0;
	unsigned frame_end = SDL_GetTicks();
	unsigned frame_time = frame_end - frame_start;
	unsigned target_millis = (t < 2) ? 33 : 34;
	if (++t == 3) t = 0;
	if (frame_time < target_millis) SDL_Delay(target_millis - frame_time);
	frame_start = SDL_GetTicks();
}

int main(int argc, char **argv) {
	/* The player's data folder, and the folder for what the port saves (options, high score): given on the command line by run.sh. */
	const char *gamedir = argc > 1 ? argv[1] : "gamedata";
	const char *savedir = argc > 2 ? argv[2] : "save";
	if (gamefs_open(gamedir) != 0) {
		ErrLog("ccleste: Celeste Classic's data files were not found in %s\n", gamedir);
		return 2;
	}
	ErrLog("ccleste: data from %s\n", gamefs_source());
	mkdir(savedir, 0777);
	settings_init(savedir);
	scores_init(savedir);
	enable_screenshake = g_set.shake;

	/* SDL is only used for surfaces and decoding; nothing is shown through it. Its video start-up still opens the console and the
	 * mouse, which fails on the device without these (the old launcher exported them too), so set them unless already set. */
	setenv("SDL_NOMOUSE", "1", 0);
	setenv("SDL_VIDEODRIVER", "fbcon", 0);
	if (SDL_Init(SDL_INIT_VIDEO) != 0) {
		ErrLog("SDL_Init: %s\n", SDL_GetError());
		return 1;
	}
	if (hwdisp_init() != 0) { ErrLog("hwdisp_init failed\n"); return 1; }
	hwdisp_set_target_aspect(4, 3); //matches hwdisp's real 640x480 HW_W/HW_H canvas; pillarboxes our square 128x128 game correctly
	joykey_init();
	if (!sf3500_mixer_init()) ErrLog("sf3500_mixer_init failed, continuing without audio\n");

	screen = SDL_CreateRGBSurface(SDL_SWSURFACE, PICO8_W*scale, PICO8_H*scale, 32, 0x00FF0000, 0x0000FF00, 0x000000FF, 0);
	snapshot = SDL_CreateRGBSurface(SDL_SWSURFACE, PICO8_W*scale, PICO8_H*scale, 32, 0x00FF0000, 0x0000FF00, 0x000000FF, 0);
	if (!screen || !snapshot) { ErrLog("SDL_CreateRGBSurface: %s\n", SDL_GetError()); return 1; }

	ResetPalette();
	LoadData();
	apply_volumes();

	Celeste_P8_set_call_func(pico8emu);

	initial_game_state = malloc(Celeste_P8_get_state_size());
	if (initial_game_state) Celeste_P8_save_state(initial_game_state);

	reset_game();
	ui = UI_MAIN;

	while (running) mainLoop();

	flush_saves();
	hwdisp_deinit();
	sf3500_mixer_deinit();
	SDL_Quit();
	return 0;
}
