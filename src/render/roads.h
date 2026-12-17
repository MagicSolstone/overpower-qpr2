/* The trails of a large map: smooth lines laid over its ground, their pictures
 * running along them. They change no height. The renderer paints them in its
 * pixel shader, and the ground under one drives as it (ground_grid.c).
 *
 * <files>\ground.roads (tools\roads.py), little-endian: "QRD2", u32 segments,
 * then each segment in the order of its trail, the trails in drawing order:
 * f32 ax, az, bx, bz, along (metres from the trail's start to a), half (half
 * the width at a), half_b (at b), run (metres its picture is long), u32 kind,
 * u32 trail. "QRD1" (beta 15) had one width and no run: it is still read. */
#ifndef QPR2_ROADS_H
#define QPR2_ROADS_H

#include <stddef.h>
#include <stdint.h>

#define ROAD_KINDS 6    /* sand, dirt, gravel, snow, mud, tarmac */

typedef struct { float ax, az, bx, bz, along, half, half_b, run; uint32_t kind, road; } RoadSegment;

typedef struct {
    RoadSegment *segment;
    unsigned segments;
    /* Which segments reach each square of a grid over them, for the shader too:
     * f32 x0, z0, square's side; u32 columns, rows; u32 first[columns * rows + 1]
     * (into what follows); u32 segment numbers, rising. */
    uint32_t *cells;
    size_t words;
} Roads;

/* 1 if the file holds trails; else left empty. */
int Roads_Open(Roads *r, const char *path);
void Roads_Close(Roads *r);

/* The surface type of the trail on top at a point, or -1 where there is none. */
int Roads_Surface(const Roads *r, float x, float z);

#endif
