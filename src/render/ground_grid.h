/* A ground of our own held in PC memory: a grid of heights, read from a file, and
 * the questions the game asks its collision surface. Nothing here touches the
 * game, so it can be tested alone (tools\ground_test.c).
 *
 * Two files are read, both little-endian, metres, y up:
 *
 * QGR1 (tools\make_ground.py): one grid, one surface type.
 *   "QGR1", u32 columns, u32 rows (of heights), f32 x0, f32 z0, f32 spacing,
 *   u32 surface, f32 heights[rows][columns] (NaN: no ground).
 *
 * QGT1 (tools\tiled.py): tiles, read as they are first asked about.
 *   header, 40 bytes: "QGT1", u32 n (cells along a tile), u32 tiles_x,
 *   u32 tiles_z, f32 x0, f32 z0, f32 spacing, f32 y0, f32 y_step, u32 0
 *   then u32 offset[tiles_z][tiles_x] from the start of the file (0: no tile),
 *   each tile: i16 height[n+1][n+1] (y = y0 + value * y_step; -32768: no
 *   ground), u8 surface[n][n]. Rows run along x, one row per z. A tile holds
 *   its far edge too, so it needs no neighbour, and neighbouring tiles hold the
 *   same numbers there: the ground has no seams. */
#ifndef QPR2_GROUND_GRID_H
#define QPR2_GROUND_GRID_H

#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include "roads.h"
#include "water.h"

#define OWN_TRIANGLE_BYTES 92   /* one record of the game's collision format */
#define GROUND_HOLE (-32768)

typedef struct {
    int16_t *height;            /* (n+1)^2, or NULL while not read */
    uint8_t *surface;           /* n^2 */
} GroundTile;

typedef struct {
    unsigned columns, rows;     /* of heights; 0 when there is no ground */
    float x0, z0, spacing;
    uint32_t surface;           /* QGR1: the one surface type */
    float *height;              /* QGR1: x fastest */
    /* QGT1 */
    unsigned n, tiles_x, tiles_z;
    float y0, y_step;
    uint32_t *offset;
    GroundTile *tile;
    FILE *file;
    unsigned loaded;            /* tiles read so far */
    size_t bytes;               /* of PC memory holding heights */
    Roads roads;                /* the trails over it, if any */
    Water water;                /* and the water over both */
} GroundGrid;

/* 1 if the file holds a ground; else the grid is left empty. */
int Ground_Open(GroundGrid *g, const char *path);
void Ground_Close(GroundGrid *g);

/* The two triangles of a cell, as corner points, and the surface type it
 * drives as (a trail's where one lies over it); 0 if the cell has no ground. */
int Ground_Cell(GroundGrid *g, unsigned column, unsigned row, float corner[2][3][3], uint32_t *surface);

/* The height at a grid point; 0 where there is no ground. */
int Ground_Point(GroundGrid *g, unsigned column, unsigned row, float *y);

uint32_t Ground_Drive(uint32_t paint);

/* The paint of a cell, or -1 where there is no ground. */
int Ground_Surface(GroundGrid *g, unsigned column, unsigned row);

/* Writes collision records for the triangles touching the box {min, max}, at
 * most `most`; returns how many, their common box in `bounds`, and how many
 * more there were in `left_out` (which may be NULL). */
int Ground_Triangles(GroundGrid *g, const float box[6], uint8_t *records, int most, float bounds[6],
                     int *left_out);

/* Where the line start..start+delta first meets ground whose surface type is not
 * in `ignore`, as a fraction of delta, if that is below `limit`; then writes the
 * triangle's record. Visits only the cells under the line, in order. */
int Ground_Ray(GroundGrid *g, const float start[3], const float delta[3], const uint32_t *ignore,
               unsigned ignored, float *limit, uint8_t *record);

#endif
