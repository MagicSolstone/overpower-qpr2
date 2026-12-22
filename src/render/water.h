/* The water of a custom map: flat sheets, each a turned rectangle at one height. The game knows it by the boxes named
 * WaterBox in the map's .row, which splash, slow a quad and put a rider in deep water to swimming; this file says the
 * same to our renderer, which draws the surface (vulkan\vk_water.inc), and to a large map's ground, which drives as
 * water beneath it (ground_grid.c).
 *
 * <files>\water.txt (tools\water.py), one sheet a line, metres and 0 to 1:
 *   x y z  ax az  half width along (ax, az)  half length along (-az, ax)  red green blue  murk */
#ifndef QPR2_WATER_H
#define QPR2_WATER_H

#define WATER_MOST 32
#define WATER_SURFACE 20        /* Setup/Materials.xml: Water, as the disc's Dunes has it under its own */

typedef struct { float x, y, z, ax, az, half_a, half_b, red, green, blue, murk; } WaterSheet;
typedef struct { WaterSheet sheet[WATER_MOST]; int count; } Water;

/* How many sheets the file holds; none if it is not there. */
int Water_Open(Water *w, const char *path);

/* Whether ground at this point is covered by more than a film of water. */
int Water_Covers(const Water *w, float x, float y, float z);

#endif
