/* The ground under a map's own water drives as water (ground_grid.c, water.c), cell for cell against Water_Covers.
 * Built and run by test_water.py: water_ground_test ground.tiles water.txt; prints wet and dry cells. */
#include <stdio.h>
#include "ground_grid.h"

int main(int argc, char **argv)
{
    static GroundGrid g;
    unsigned c, r, wet = 0, dry = 0, wrong = 0;

    if (argc != 3 || !Ground_Open(&g, argv[1]))
        return 2;
    if (!Water_Open(&g.water, argv[2]))
        return 3;
    for (r = 0; r + 1 < g.rows; r++)
        for (c = 0; c + 1 < g.columns; c++) {
            float corner[2][3][3], mid[3];
            uint32_t surface = 0;
            int k, under;

            if (!Ground_Cell(&g, c, r, corner, &surface))
                continue;
            for (k = 0; k < 3; k++)
                mid[k] = (corner[0][0][k] + corner[0][1][k] + corner[0][2][k] + corner[1][0][k] + corner[1][1][k] + corner[1][2][k]) / 6;
            under = Water_Covers(&g.water, mid[0], mid[1], mid[2]);
            if (under) wet++; else dry++;
            if ((surface == WATER_SURFACE) != (under != 0))
                wrong++;
        }
    printf("%u %u %u\n", wet, dry, wrong);
    Ground_Close(&g);
    return 0;
}
