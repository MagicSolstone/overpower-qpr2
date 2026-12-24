/* Prizes of challenges of your own: a rider, a vehicle or a map that stays shut until a medal is won (prizes.c). A PC
 * addition, not game code. */
#ifndef QPR2_PRIZES_H
#define QPR2_PRIZES_H

#include <stddef.h>
#include "challenges.h"

/* One of your maps: its folder, its name on the screens, its challenge (NULL without one) and the best medal anyone has
 * there. All are named once, when the game starts. */
void Prizes_AddMap(const char *folder, const char *title, const Challenge *challenge, int medal);
/* Whether a thing is still to be won, and where, for the screen: "SILVER ON CANYON TOWER". */
int Prizes_Locked(int kind, const char *name, char *why, size_t size);
/* A medal on a map. The names of what that opened, for the screen; how many. */
int Prizes_Won(const char *folder, int medal, char *news, size_t size);
/* Prize `n` (from 0) of a map's challenge, in words: "SILVER WINS" and "BIG RED". Whether there is one. */
int Prizes_Tell(const char *folder, int n, char *medal, char *thing, size_t size, int *won);

#endif
