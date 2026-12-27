/* Checks src/scores.cpp against the game's real drawing code: celeste.c (as built, patched for GCC 6) is compiled into this file so
 * that real rooms can be opened, a real strawberry picked up and the real summit screen drawn. */
#include <stdarg.h>
#include <stdio.h>
#include <string.h>
#include <unistd.h>
#include "celeste.h"
#include CELESTE_SOURCE
#include "../src/scores.hpp"
#include "tilemap.h"

static int checks = 0, failures = 0;
#define CHECK(cond, ...) do { checks++; if (!(cond)) { failures++; printf("FAIL line %d: ", __LINE__); printf(__VA_ARGS__); printf("\n"); } } while (0)

static int cb(CELESTE_P8_CALLBACK_TYPE call, ...) {
	va_list a; va_start(a, call); int ret = 0;
	switch (call) {
		case CELESTE_P8_PRINT: { const char *s = va_arg(a, const char *); int x = va_arg(a, int), y = va_arg(a, int); scores_on_print(s, x, y); } break;
		case CELESTE_P8_SFX: scores_on_sfx(va_arg(a, int)); break;
		case CELESTE_P8_MGET: { int x = va_arg(a, int), y = va_arg(a, int); ret = tilemap_data[x + y * 128]; } break;
		case CELESTE_P8_FGET: { int t = va_arg(a, int), f = va_arg(a, int); ret = t < (int)(sizeof tile_flags / sizeof *tile_flags) && (tile_flags[t] & (1 << f)) != 0; } break;
		default: break;
	}
	va_end(a); return ret;
}

static void run(int frames) { for (int i = 0; i < frames; i++) { Celeste_P8_update(); Celeste_P8_draw(); } }
static void open_stage(int idx) { load_room(idx % 8, idx / 8); run(45); }   /* the title is shown for about 35 frames */

int main(int argc, char **argv) {
	const char *dir = argc > 1 ? argv[1] : ".";
	char path[700]; snprintf(path, sizeof path, "%s/scores.txt", dir); unlink(path);
	scores_init(dir);
	CHECK(scores_best() == NULL, "fresh start has no best");

	Celeste_P8_set_call_func(cb);
	Celeste_P8_set_rndseed(8);
	Celeste_P8_init();     /* the title screen */
	run(60);
	CHECK(scores_run_stage() == -1, "the title screen is not a stage (got %d)", scores_run_stage());

	scores_new_run();
	for (int idx = 0; idx <= 30; idx++) {
		open_stage(idx);
		char name[32]; scores_stage_name(idx, name, sizeof name);
		CHECK(scores_run_stage() == idx, "opened room %d, tracker says %d (%s)", idx, scores_run_stage(), name);
	}
	{ char n[32];
	  scores_stage_name(0, n, sizeof n);  CHECK(!strcmp(n, "100 m"), "name 0 = %s", n);
	  scores_stage_name(16, n, sizeof n); CHECK(!strcmp(n, "1700 m"), "name 16 = %s", n);
	  scores_stage_name(11, n, sizeof n); CHECK(!strcmp(n, "old site"), "name 11 = %s", n);
	  scores_stage_name(30, n, sizeof n); CHECK(!strcmp(n, "summit"), "name 30 = %s", n); }

	/* a real strawberry: put one on top of the player in room 2 (the first room that has a berry is irrelevant here) */
	scores_new_run();
	open_stage(1);
	OBJ *player = NULL;
	for (int i = 0; i < MAX_OBJECTS; i++) if (objects[i].active && objects[i].type == OBJ_PLAYER) { player = &objects[i]; break; }
	CHECK(player != NULL, "no player in room 1");
	if (player) {
		int before = scores_run_score();
		init_object(OBJ_FRUIT, (float)player->x, (float)player->y);
		run(3);
		CHECK(scores_run_score() == before + 1, "strawberry pickup counted: %d -> %d", before, scores_run_score());
		run(3);
		CHECK(scores_run_score() == before + 1, "and only once: %d", scores_run_score());
	}

	/* the summit screen: the game's own count wins over ours */
	scores_new_run();
	open_stage(29);
	for (int i = 0; i < 4; i++) scores_on_sfx(13);          /* counted 4 on the way... */
	open_stage(30);
	for (int i = 0; i < 30; i++) got_fruit[i] = false;
	for (int i = 0; i < 7; i++) got_fruit[i] = true;        /* ...but the game says 7 */
	deaths = 23; minutes = 83; seconds = 45;
	OBJ flag; memset(&flag, 0, sizeof flag); FLAG_init(&flag); flag.show = true;
	FLAG_draw(&flag);
	CHECK(scores_run_stage() == 30, "summit stage %d", scores_run_stage());
	CHECK(scores_run_score() == 7, "summit score is the game's 7, got %d", scores_run_score());
	CHECK(scores_best() && scores_best()->stage == 30 && scores_best()->score == 7, "best is summit/7");

	/* ordering: stage first, then score; a worse run does not replace it */
	scores_flush();
	scores_init(dir);
	CHECK(scores_best() && scores_best()->stage == 30 && scores_best()->score == 7, "reloaded from file");
	scores_new_run(); open_stage(5); scores_on_sfx(13); scores_on_sfx(13); scores_on_sfx(13);
	CHECK(scores_best()->stage == 30 && scores_best()->score == 7, "a shorter run with more strawberries does not beat a further one");
	scores_reset();
	CHECK(scores_best() == NULL, "reset clears");
	scores_init(dir); CHECK(scores_best() == NULL, "reset also deleted the file");
	scores_new_run(); open_stage(5); scores_on_sfx(13);
	CHECK(scores_best() && scores_best()->stage == 5 && scores_best()->score == 1, "after reset a new best starts from the new run");
	scores_new_run(); open_stage(5); scores_on_sfx(13); scores_on_sfx(13);
	CHECK(scores_best()->stage == 5 && scores_best()->score == 2, "same stage, more strawberries wins");
	scores_new_run(); open_stage(8);
	CHECK(scores_best()->stage == 8 && scores_best()->score == 0, "a further stage wins even with fewer strawberries");
	scores_flush(); scores_init(dir);
	CHECK(scores_best() && scores_best()->stage == 8 && scores_best()->score == 0, "file round trip");

	/* the text the game draws elsewhere must not be mistaken for a score */
	scores_reset(); scores_new_run();
	scores_on_print("x+c", 58, 80); scores_on_print("x3", 10, 10); scores_on_print("1000", 20, 20); scores_on_print("12 m", 52, 30);
	scores_on_print("999 m", 52, 62); scores_on_print("2050 m", 52, 62); scores_on_print("x9", 64, 10);
	CHECK(scores_best() == NULL && scores_run_stage() == -1 && scores_run_score() == 0, "stray text ignored (stage %d score %d)", scores_run_stage(), scores_run_score());

	unlink(path);
	printf("%d checks, %d failed\n", checks, failures);
	return failures != 0;
}
