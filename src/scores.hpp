/* The player's best run: the furthest stage reached, and (for that stage) the most strawberries.
 *
 * The game keeps no score of its own, so this watches what the game says. celeste.c is not touched: every room opens with a title
 * ("700 m", "old site", "summit") drawn through the print callback, picking a strawberry plays sound 13, and the summit screen prints the
 * strawberry count as "x<n>". Those are fed in by the front end. */
#ifndef SCORES_HPP
#define SCORES_HPP
#include <stddef.h>

struct HighScore { int stage; int score; };   /* stage: 0 = the first room (100 m) ... 30 = the summit; score: strawberries */

void scores_init(const char *savedir);        /* loads <savedir>/scores.txt if there is one */
const HighScore *scores_best(void);           /* NULL until a run has reached a stage */
void scores_new_run(void);                    /* call whenever the game starts over */
void scores_on_print(const char *str, int x, int y);   /* every text the game draws, as the game gave it (before any camera shift) */
void scores_on_sfx(int id);                   /* every sound the game asks for */
void scores_flush(void);                      /* writes the file if the best run changed */
void scores_reset(void);                      /* forgets the best run (and deletes the file) */
void scores_stage_name(int stage, char *out, size_t cap);   /* "1700 m", "old site", "summit" */
int scores_run_stage(void);                   /* the current run, for tests: -1 until its first room */
int scores_run_score(void);

#endif
