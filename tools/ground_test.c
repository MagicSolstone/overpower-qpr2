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

/* The height of the ground as drawn for a camera over x, z, at every grid point; -1e9 where there is none. Two triangles
 * that disagree on a point (on their shared edge, say) are a crack: they are counted. */
static size_t surface(const GroundGrid *g, const GroundMesh *mesh, float x, float z, float *out, size_t *twice)
{
    size_t cracks = 0;

    for (size_t i = 0; i < (size_t)g->columns * g->rows; i++)
        out[i] = -1e9f;
    for (size_t t = 0; t < mesh->indices; t += 3) {
        float at[3][3], low[2] = { 1e9f, 1e9f }, high[2] = { -1e9f, -1e9f }, area;
        for (int i = 0; i < 3; i++) {
            const GroundVertex *v = &mesh->vertex[mesh->index[t + i]];
            float part = GroundMesh_Fade(v, x, z);
            at[i][0] = (v->position[0] - g->x0) / g->spacing;
            at[i][1] = v->position[1] + (v->later - v->position[1]) * part;
            at[i][2] = (v->position[2] - g->z0) / g->spacing;
            for (int k = 0; k < 2; k++) {
                low[k] = fminf(low[k], at[i][2 * k]);
                high[k] = fmaxf(high[k], at[i][2 * k]);
            }
        }
        area = (at[1][0] - at[0][0]) * (at[2][2] - at[0][2]) - (at[2][0] - at[0][0]) * (at[1][2] - at[0][2]);
        CHECK(area != 0);
        for (int r = (int)low[1]; r <= (int)high[1]; r++)
            for (int c = (int)low[0]; c <= (int)high[0]; c++) {
                float a = ((c - at[0][0]) * (at[2][2] - at[0][2]) - (at[2][0] - at[0][0]) * (r - at[0][2])) / area;
                float b = ((at[1][0] - at[0][0]) * (r - at[0][2]) - (c - at[0][0]) * (at[1][2] - at[0][2])) / area;
                float y = at[0][1] + a * (at[1][1] - at[0][1]) + b * (at[2][1] - at[0][1]), *had = &out[(size_t)r * g->columns + c];
                if (a < -1e-4f || b < -1e-4f || a + b > 1.0001f)
                    continue;
                if (*had > -1e8f) {
                    ++*twice;
                    cracks += fabsf(*had - y) > 2e-3f;
                }
                *had = y;
            }
    }
    return cracks;
}

/* The mesh round a camera on a square of tiles: no gaps wherever in its tile the camera is; the same ground, to the eye,
 * from both sides of every tile's edge it may cross; and every level of detail is there. */
static void check_mesh(const char *path, int at, int far, float narrow, float middle)
{
    GroundGrid g;
    GroundMesh mesh, other;
    GroundMeshCache cache = { 0 }, cache2 = { 0 };
    size_t twice = 0, wide[3] = { 0, 0, 0 }, fading = 0;
    float *one, *two, side, worst = 0, most_apart = 0;

    if (!Ground_Open(&g, path)) {
        CHECK(!"the big ground opens");
        return;
    }
    side = g.n * g.spacing;
    one = malloc((size_t)g.columns * g.rows * sizeof *one);
    two = malloc((size_t)g.columns * g.rows * sizeof *two);
    CHECK(GroundMesh_Build(&g, at, at, far, &cache, &mesh));
    /* with tiles kept from views a few tiles away, the mesh is the same */
    for (int move = -2; move <= 0; move++) {
        CHECK(GroundMesh_Build(&g, at + move, at - move, far, &cache2, &other));
        if (move)
            free(other.vertex);
    }
    CHECK(other.vertices == mesh.vertices && other.indices == mesh.indices
          && !memcmp(other.vertex, mesh.vertex, mesh.vertices * sizeof *mesh.vertex + mesh.indices * sizeof *mesh.index));
    free(other.vertex);
    CHECK(mesh.indices > 0 && mesh.indices % 3 == 0);
    for (size_t t = 0; t < mesh.indices; t += 3) {
        /* the first edge of each triangle runs along z: its length is the step */
        const GroundVertex *a = &mesh.vertex[mesh.index[t]], *b = &mesh.vertex[mesh.index[t + 1]];
        float step = fabsf(b->position[2] - a->position[2]);
        wide[step > middle ? 2 : step > narrow ? 1 : 0]++;
    }
    CHECK((wide[0] || narrow == 0) && wide[1] && wide[2]);
    {   /* the older renderer's: whole normals, shares that add up */
        SceneryVertex *plain = malloc(mesh.indices * sizeof *plain);
        GroundMesh_Expand(&mesh, plain);
        for (size_t i = 0; i < mesh.indices; i++) {
            const SceneryVertex *v = &plain[i];
            float sum = v->colour[0] + v->colour[1] + v->colour[2] + v->pad0 + v->pad1 + v->tinted - SCENERY_TEXTURED;
            for (int k = 0; k < 8; k++)
                sum += v->extra[k];
            float length = v->normal[0] * v->normal[0] + v->normal[1] * v->normal[1] + v->normal[2] * v->normal[2];
            CHECK(v->tinted >= SCENERY_TEXTURED && v->tinted <= SCENERY_TEXTURED + 1 && sum > -1e-4f && sum < 1.02f);
            CHECK(fabsf(length - 1) < 1e-3f && v->normal[1] > 0);
            CHECK(!memcmp(v->position, mesh.vertex[mesh.index[i]].position, 12));
        }
        free(plain);
    }
    for (int k = 0; k < 9; k++) {
        float x = g.x0 + (at + k % 3 * 0.5f) * side, z = g.z0 + (at + k / 3 * 0.5f) * side;
        size_t cracks = surface(&g, &mesh, x, z, one, &twice);
        CHECK(!cracks);
        for (size_t i = 0; i < mesh.vertices; i++) {
            float part = GroundMesh_Fade(&mesh.vertex[i], x, z);
            fading += part > 0 && part < 1;
        }
    }
    for (int way = 0; way < 4; way++) {     /* the camera on an edge or a corner: made round this tile, or the next */
        int dx = way == 1 ? -1 : way != 2, dz = way == 2 ? 1 : way == 3 ? -1 : 0;
        float x = g.x0 + (at + 0.3f) * side, z = g.z0 + (at + 0.7f) * side;
        if (dx) x = g.x0 + (at + (dx > 0)) * side;
        if (dz) z = g.z0 + (at + (dz > 0)) * side;
        surface(&g, &mesh, x, z, one, &twice);
        CHECK(GroundMesh_Build(&g, at + dx, at + dz, far, &cache2, &other));
        surface(&g, &other, x, z, two, &twice);
        for (size_t i = 0; i < (size_t)g.columns * g.rows; i++)
            if (one[i] > -1e8f && two[i] > -1e8f)
                worst = fmaxf(worst, fabsf(one[i] - two[i]));
        /* and the check itself sees something: from the middle of the tile they are not the same */
        surface(&g, &other, x + 0.5f * side, z, two, &twice);
        for (size_t i = 0; i < (size_t)g.columns * g.rows; i++)
            if (one[i] > -1e8f && two[i] > -1e8f)
                most_apart = fmaxf(most_apart, fabsf(one[i] - two[i]));
        free(other.vertex);
    }
    CHECK(worst < 2e-3f);
    CHECK(most_apart > 0.05f && fading > 100 && twice > 1000);
    printf("%zu triangles, %zu corners; %zu points on more than one, none apart; %.2g m off across an edge, %.2g m within\n",
           mesh.indices / 3, mesh.vertices, twice, worst, most_apart);
    free(mesh.vertex);
    free(one);
    free(two);
    GroundMesh_Forget(&cache);
    GroundMesh_Forget(&cache2);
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
