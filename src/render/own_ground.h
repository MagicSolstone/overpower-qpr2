/* Ground of our own: a grid of heights in PC memory, from <track>.ground in the
 * QPR2_SCENERY folder (tools\make_ground.py). The world layer draws it and the
 * collision functions answer the game's questions about it. */
#ifndef QPR2_OWN_GROUND_H
#define QPR2_OWN_GROUND_H

#include <stdint.h>

#define OWN_TRIANGLE_BYTES 92   /* one record of the game's collision format */

typedef struct {
    unsigned columns, rows;     /* of heights; 0 when there is no ground */
    float x0, z0, spacing;
    uint32_t surface;           /* the game's surface type */
    const float *height;        /* x fastest; NaN where there is no ground */
    unsigned version;           /* changes when another file is loaded */
} OwnGround;

/* The track the game has chosen, e.g. "Dunes1"; NULL if none. */
const char *OwnGround_Track(void);

/* The ground for that track. Never NULL. */
const OwnGround *OwnGround_Get(void);

/* The two triangles of a cell, as corner points; 0 if the cell has no ground. */
int OwnGround_Cell(const OwnGround *g, unsigned column, unsigned row, float corner[2][3][3]);

/* Writes collision records for the triangles touching the box {min, max}. */
int OwnGround_Triangles(const float box[6], uint8_t *records, int most, float bounds[6]);

/* Where the line start..start+delta first meets the ground, as a fraction of
 * delta, if that is below `limit`; writes the triangle's record. */
int OwnGround_Ray(const float start[3], const float delta[3], float *limit, uint8_t *record);

#endif
