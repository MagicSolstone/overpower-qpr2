/* Challenges of your own on free-roam maps: hill climb, death run and tower (challenges.c). A PC addition, not game code. */
#ifndef QPR2_CHALLENGES_H
#define QPR2_CHALLENGES_H

#include <stddef.h>
#include <stdint.h>

#define CHALLENGE_GATES   64
#define CHALLENGE_PLAYERS 4

enum { CHALLENGE_NONE, CHALLENGE_HILL, CHALLENGE_DEATH, CHALLENGE_TOWER };
enum { RUN_WAIT, RUN_ON, RUN_DONE, RUN_OUT };       /* DONE: reached the goal; OUT: no time left */

/* A map's files\challenge.txt, one thing to a line:
 *     type hill | death | tower
 *     time SECONDS             on the clock at the start
 *     add MOST LESS LEAST      death run: a gate's seconds, how many fewer for each one passed, never under
 *     fall METRES MOST         tower: this far under the lower of the last gate and the next is off it, and the rider is put
 *                              back at the last gate; falling more than MOST times ends the run (0: as often as they like)
 *     medals GOLD SILVER BRONZE    hill, tower: seconds taken; death: gates passed
 *     gate X Y Z RADIUS DEGREES    in the order they are taken; a hill's or tower's last is its goal, a death run goes round
 *                              and round. DEGREES, the way a rider put back there looks (0 is +z, 90 is +x), may be left out */
typedef struct {
    int type, gates;
    float time, add, less, least, medal[3];
    float fall; int falls;
    float gate[CHALLENGE_GATES][5];
} Challenge;

/* One rider's run. It is only this and the rules: each player of a split screen has their own. */
typedef struct {
    int state, passed, medal, best;     /* medal: 3 gold, 2 silver, 1 bronze, 0 none; best: of all on this map */
    int falls, off;                     /* off: fallen or stuck, and not put back yet */
    int trying; float stuck, spot[2];   /* trying: works the controls; for how long without getting away from a spot */
    float left, taken, from, highest, shown;
    float last[3];
    char flash[64];                     /* news to show for a moment, and for how long still */
    float flash_left;
} Run;

int Challenge_Read(Challenge *c, const char *path);
void Challenge_Step(const Challenge *c, Run *r, const float at[3], float step);
/* The line on the player's screen now. */
void Challenge_Line(const Challenge *c, const Run *r, char *out, size_t size);

/* The best results on a map, best first, kept in mods\records\<map>.challenge.txt: a line is "VALUE MEDAL NAME". */
#define CHALLENGE_BEST 10
typedef struct { float value; int medal; char name[24]; } Best;
int Challenge_ReadBest(const char *path, Best *best);
/* Where a result comes in the list, from 0, or -1. Each player has one line, their best. */
int Challenge_PutBest(int type, Best *best, int *count, const Best *one);
int Challenge_WriteBest(const char *path, const Best *best, int count);
/* A result in words: "0:41.20" or "12 CHECKPOINTS". */
const char *Challenge_Name(int type);
void Challenge_Value(int type, float value, char *out, size_t size);

/* From qpr2_trace_enter: 1 is never answered, as others follow the same function. */
void Challenges_Enter(uint32_t va);
/* Where a rider is to be put back (dry_ground.c): on a tower at the last gate passed. 1 when there is such a place. */
int Challenges_PutBack(uint32_t rider, float at[3], float ahead[2]);
/* A challenge is about to be loaded: the game's result screen is to say so. */
void Challenges_NameRide(void);
/* The game's own words back: a menu page is made. */
void Challenges_TextBack(void);

#endif
