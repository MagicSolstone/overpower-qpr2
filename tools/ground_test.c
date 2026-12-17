/* Checks src\render\ground_grid.c and ground_mesh.c on tiled grounds that
 * test_ground_tiles.py wrote: heights and surfaces across tile edges, holes, box
 * and line queries against a search of every cell, and a drawn mesh with no gap
 * between its levels of detail. usage: ground_test FILE BIGFILE */
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "ground_mesh.h"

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

/* The mesh round a camera on a 16 x 16 tile ground of 8 cells a tile: every
 * corner that lies on another triangle's straight edge is at its height (else
 * there is a crack between them), and every level of detail is there. */
static void check_mesh(const char *path, int at, int far, float narrow, float middle)
{
    GroundGrid g;
    SceneryVertex *mesh;
    size_t most, count, cracks = 0, met = 0, wide[3] = { 0, 0, 0 };

    if (!Ground_Open(&g, path)) {
        CHECK(!"the big ground opens");
        return;
    }
    most = GroundMesh_Most(&g, at, at, far);
    mesh = malloc(most * sizeof *mesh);
    count = GroundMesh_Build(&g, at, at, far, NULL, mesh);
    {   /* with tiles kept from views a few tiles away, the mesh is the same */
        GroundMeshCache cache = { 0 };
        SceneryVertex *other = malloc(GroundMesh_Most(&g, at, at, far) * 4 * sizeof *other);
        for (int move = -2; move <= 0; move++)
            CHECK(GroundMesh_Build(&g, at + move, at - move, far, &cache, other) > 0);
        CHECK(GroundMesh_Build(&g, at, at, far, &cache, other) == count && !memcmp(other, mesh, count * sizeof *mesh));
        free(other);
        GroundMesh_Forget(&cache);
    }
    CHECK(count > 0 && count <= most && count % 3 == 0);
    for (size_t t = 0; t < count; t += 3) {
        /* the first edge of each triangle runs along z: its length is the step */
        float side = fabsf(mesh[t + 1].position[2] - mesh[t].position[2]);
        wide[side > middle ? 2 : side > narrow ? 1 : 0]++;
    }
    CHECK((wide[0] || narrow == 0) && wide[1] && wide[2]);
    for (size_t i = 0; i < count; i++) {
        const SceneryVertex *v = &mesh[i];
        float sum = v->colour[0] + v->colour[1] + v->colour[2] + v->pad0 + v->pad1 + v->tinted - SCENERY_TEXTURED;
        for (int k = 0; k < 8; k++)
            sum += v->extra[k];
        float length = v->normal[0] * v->normal[0] + v->normal[1] * v->normal[1] + v->normal[2] * v->normal[2];
        CHECK(v->tinted >= SCENERY_TEXTURED && v->tinted <= SCENERY_TEXTURED + 1 && sum > -1e-4f && sum < 1.0001f);
        CHECK(fabsf(length - 1) < 1e-3f && v->normal[1] > 0);
    }
    for (size_t t = 0; t < count; t += 3)
        for (int e = 0; e < 3; e++) {
            const float *a = mesh[t + e].position, *b = mesh[t + (e + 1) % 3].position;
            int axis = a[0] == b[0] ? 2 : a[2] == b[2] ? 0 : -1;    /* the way it runs */
            if (axis < 0)
                continue;
            for (size_t i = 0; i < count; i++) {
                const float *p = mesh[i].position;
                float along;
                if (p[2 - axis] != a[2 - axis])
                    continue;
                along = (p[axis] - a[axis]) / (b[axis] - a[axis]);
                if (along <= 0 || along >= 1)
                    continue;
                met++;
                cracks += fabsf(a[1] + (b[1] - a[1]) * along - p[1]) > 1e-3f;
            }
        }
    CHECK(met > 20 && !cracks);
    printf("%zu triangles, %zu corners on longer edges, %zu off them\n", count / 3, met, cracks);
    free(mesh);
    Ground_Close(&g);
}

int main(int argc, char **argv)
{
    GroundGrid g;
    float corner[2][3][3];
    uint32_t surface;
    uint8_t records[64 * OWN_TRIANGLE_BYTES], one[OWN_TRIANGLE_BYTES];
    float bounds[6];
    int left, hits = 0;

    CHECK(Ground_Drive(10) == 10 && Ground_Drive(64) == 8 && Ground_Drive(68) == 16);

    if (argc < 4 || !Ground_Open(&g, argv[1]))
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
    {   /* the same heights and surfaces, one point or cell at a time */
        float y;
        CHECK(Ground_Point(&g, 8, 0, &y) && fabsf(y - 2.0f) < 1e-4f);
        CHECK(Ground_Surface(&g, 7, 0) == 1 && Ground_Surface(&g, 8, 0) == 2);
        CHECK(Ground_Surface(&g, 20, 12) == -1 && !Ground_Point(&g, 24, 16, &y));
        CHECK(Ground_Point(&g, 16, 12, &y));    /* held by the tile beside the absent one */
    }
    Ground_Close(&g);
    check_mesh(argv[2], 7, GROUND_FAR_TILES, 2, 6);
    check_mesh(argv[3], -10, GROUND_MOST_TILES, 0, 20);     /* from far off: the widest levels */
    printf("%d rays hit, %d failures\n", hits, failures);
    return failures != 0;
}
