/* Which ground of our own the chosen track has: ground.tiles in a custom track's
 * files folder (tools\tiled.py), else <track>.ground in the QPR2_SCENERY
 * folder (tools\make_ground.py). The collision functions answer the game's
 * questions about it (recomp_glue.c) and scenery.c draws it. */
#ifndef QPR2_OWN_GROUND_H
#define QPR2_OWN_GROUND_H

#include "ground_grid.h"

typedef struct {
    GroundGrid grid;            /* columns 0 when there is none */
    char key[1024];             /* the map and track it was looked for */
    unsigned version;           /* changes when another file is loaded */
    char shadow[1024];          /* ground.shadow beside a tiled ground, "" if none */
} OwnGround;

/* The track the game has chosen, e.g. "Dunes1"; NULL if none. */
const char *OwnGround_Track(void);

/* Keeps `ground` the chosen track's. The physics and the renderer run on their
 * own threads, so each keeps its own. */
void OwnGround_Follow(OwnGround *ground);

/* Whether that would load another, or let go of the one it has. */
int OwnGround_Behind(const OwnGround *ground);

/* The physics' one, up to date. */
OwnGround *OwnGround_Get(void);

#endif
