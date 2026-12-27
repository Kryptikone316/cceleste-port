/* The sound options: effects and music each on/off with a volume, and one mute for everything. Kept in <savedir>/settings.txt. */
#ifndef SETTINGS_HPP
#define SETTINGS_HPP

#define VOL_MAX 10

struct Settings { int sfx_on, sfx_vol, music_on, music_vol, mute, shake; };
extern Settings g_set;

void settings_init(const char *savedir);   /* defaults, then <savedir>/settings.txt if present */
void settings_save(void);
float settings_sfx_gain(void);             /* 0 when off, at volume 0 or muted; 1 at full volume */
float settings_music_gain(void);

#endif
