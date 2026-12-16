/* Checks src\render\ground_grid.c on a tiled ground that test_ground_tiles.py
 * wrote: heights and surfaces across tile edges, holes, box and line queries
 * against a search of every cell. usage: ground_test FILE */
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "ground_grid.h"

static int failures;
#define CHECK(c) do { if (!(c)) { failures++; printf("line %d: %s\n", __LINE__, #c); } } while (0)

static float rnd(float low, float high) { return low + (high - low) * (float)(rand() / (RAND_MAX + 1.0)); }

/* The nearest hit found by asking every cell's box (the slow, sure way). */
static float slow_ray(GroundGrid *g, const float *start, const float *delta)
{
    static uint8_t records[20000 * OWN_TRIANGLE_BYTES];
    float best = 2, box[6] = { -1e6f, -1e6f, -1e6f, 1e6f, 1e6f, 1e6f }, bounds[6];
    int count = Ground_Triangles(g, box, records, 20000, bounds, NULL);
    for (int i = 0; i < count; i++) {
        float f[22], p[3], d0, d1, at;
        int e, k;
        memcpy(f, records + i * OWN_TRIANGLE_BYTES, sizeof f);
        d0 = f[0] * start[0] + f[1] * start[1] + f[2] * start[2] + f[3];
        d1 = d0 + f[0] * delta[0] + f[1] * delta[1] + f[2] * delta[2];
        if ((d0 < 0) == (d1 < 0) || fabsf(d1 - d0) < 1e-6f)
            continue;
        at = d0 / (d0 - d1);
        for (k = 0; k < 3; k++)
            p[k] = start[k] + delta[k] * at;
        for (e = 0; e < 3; e++)
            if (f[4 + 4 * e] * p[0] + f[5 + 4 * e] * p[1] + f[6 + 4 * e] * p[2] + f[7 + 4 * e] > 1e-3f)
                break;
        if (e == 3 && at < best)
            best = at;
    }
    return best;
}

int main(int argc, char **argv)
{
    GroundGrid g;
    float corner[2][3][3];
    uint32_t surface;
    uint8_t records[64 * OWN_TRIANGLE_BYTES], one[OWN_TRIANGLE_BYTES];
    float bounds[6];
    int left, hits = 0;

    if (argc < 2 || !Ground_Open(&g, argv[1]))
        return 2;
    /* 3 x 2 tiles of 8 cells, 2 m apart from (-24, -16); height = column/4 + row/8;
     * surface = tile number + 1; tile 5 (the last) absent */
    CHECK(g.columns == 25 && g.rows == 17 && g.loaded == 0);
    CHECK(Ground_Cell(&g, 7, 0, corner, &surface) && surface == 1);
    CHECK(g.loaded == 1);
    CHECK(fabsf(corner[0][2][0] - (-24 + 16)) < 1e-4f && fabsf(corner[0][2][1] - 2.0f) < 1e-4f);
    CHECK(Ground_Cell(&g, 8, 0, corner, &surface) && surface == 2);   /* over the seam */
    CHECK(fabsf(corner[0][0][1] - 2.0f) < 1e-4f);
    CHECK(!Ground_Cell(&g, 20, 12, corner, &surface));                 /* the absent tile */
    CHECK(!Ground_Cell(&g, 24, 0, corner, &surface));

    {   /* a box over the corner where four tiles meet: 2 x 2 cells */
        float box[6] = { -9.0f, -50, -1.0f, -7.0f, 50, 1.0f };
        CHECK(Ground_Triangles(&g, box, records, 64, bounds, &left) == 8 && !left);
        CHECK(Ground_Triangles(&g, box, records, 3, bounds, &left) == 3 && left == 5);
    }

    srand(1);
    for (int i = 0; i < 2000; i++) {
        float start[3] = { rnd(-40, 40), rnd(0, 12), rnd(-30, 30) };
        float delta[3] = { rnd(-60, 60), rnd(-15, 15), rnd(-50, 50) };
        float limit = 2, want;
        if (i % 4 == 0)
            delta[0] = delta[2] = 0;                                    /* a wheel's */
        want = slow_ray(&g, start, delta);
        if (want > 1)
            want = 2;
        Ground_Ray(&g, start, delta, NULL, 0, &limit, one);
        CHECK(fabsf(limit - want) < 1e-4f);
        hits += limit <= 1;
    }
    CHECK(hits > 200);

    {   /* a surface asked to be ignored is passed through */
        float start[3] = { -20, 30, -10 }, delta[3] = { 0, -60, 0 }, limit = 2;
        uint32_t ignore = 1;
        CHECK(!Ground_Ray(&g, start, delta, &ignore, 1, &limit, one) && limit == 2);
        CHECK(Ground_Ray(&g, start, delta, NULL, 0, &limit, one) && limit < 1);
    }
    Ground_Close(&g);
    printf("%d rays hit, %d failures\n", hits, failures);
    return failures != 0;
}
