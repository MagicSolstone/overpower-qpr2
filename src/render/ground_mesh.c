/* See ground_mesh.h.
 *
 * A vertex is a function of the grid point and of how widely it looks round it
 * (its step), so two tiles that look as widely make the same vertex. A point on
 * a tile's edge takes the widest step of the tiles that touch it, and the points
 * of a fine edge that the coarse side does not have are laid on the line between
 * the two it does: the sides then meet exactly. */
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "ground_mesh.h"

/* How coarsely a tile is drawn: every `step`th height; 0 if not at all. */
static unsigned step_of(const GroundGrid *g, int tx, int tz, int near_x, int near_z, int far)
{
    int dx = tx > near_x ? tx - near_x : near_x - tx, dz = tz > near_z ? tz - near_z : near_z - tz;
    int away = dx > dz ? dx : dz;
    unsigned step;

    if (tx < 0 || tz < 0 || tx >= (int)g->tiles_x || tz >= (int)g->tiles_z)
        return 0;
    step = away <= GROUND_NEAR_TILES ? 1 : away <= GROUND_MIDDLE_TILES ? 4 : away <= GROUND_FAR_TILES ? 8 :
           away > far ? 0 : away <= GROUND_WIDE_TILES ? 16 : 32;
    while (step > 1 && g->n % step)
        step /= 2;
    return step;
}

/* The widest step of the tiles touching a grid point. */
static unsigned widest(const GroundGrid *g, unsigned c, unsigned r, int near_x, int near_z, int far)
{
    unsigned most = 0;

    for (int i = 0; i < 4; i++) {
        int tx = ((int)c - (i & 1)) / (int)g->n, tz = ((int)r - (i >> 1)) / (int)g->n;
        unsigned step = (int)c - (i & 1) < 0 || (int)r - (i >> 1) < 0 ? 0 : step_of(g, tx, tz, near_x, near_z, far);
        if (step > most)
            most = step;
    }
    return most;
}

/* Which picture a surface type is drawn with: 0 sand, 1 grass, 2 dirt, 3 snow,
 * 4 mud, 5 tarmac, then SceneryVertex's `extra` in its order: 6 ice, 7 wood,
 * 8 sand bank, 9 rock face, 10 moss, 11 gravel, 12 concrete, 13 rocky snow;
 * 14 the rest (rock). The numbers from 64 are paints that only look different
 * (ground_grid.c says how they drive). */
#define PICTURES 14     /* besides rock */
static int picture(int surface)
{
    switch (surface) {
    case 10: case 11: return 0;
    case 9: return 1;
    case 5: case 6: return 2;
    case 16: case 17: return 3;
    case 13: case 14: return 4;
    case 2: return 5;
    case 19: return 6;
    case 21: return 7;
    case 12: return 8;
    case 64: return 9;
    case 65: return 10;
    case 66: return 11;
    case 67: return 12;
    case 68: return 13;
    default: return PICTURES;
    }
}

/* The share of each picture in the cells within half a step of a point; rock's
 * is what the others leave. */
static void shares(GroundGrid *g, unsigned c, unsigned r, unsigned step, float share[PICTURES])
{
    int reach = step > 1 ? (int)step / 2 : 1;
    int skip = step > 8 ? (int)step / 8 : 1;    /* far off, a few cells stand for all */
    unsigned counted = 0, of[PICTURES + 1] = { 0 };

    for (int y = (int)r - reach; y < (int)r + reach; y += skip)
        for (int x = (int)c - reach; x < (int)c + reach; x += skip) {
            int surface = x < 0 || y < 0 ? -1 : Ground_Surface(g, (unsigned)x, (unsigned)y);
            if (surface < 0)
                continue;
            counted++;
            of[picture(surface)]++;
        }
    for (int k = 0; k < PICTURES; k++)
        share[k] = counted ? (float)of[k] / counted : 0;
}

/* The vertex of a grid point looked at `step` wide; 0 where there is no ground. */
static int sample(GroundGrid *g, unsigned c, unsigned r, unsigned step, SceneryVertex *v)
{
    float y, side[4], slope_x, slope_z, length;
    unsigned west = c >= step ? c - step : c, east = c + step < g->columns ? c + step : c;
    unsigned north = r >= step ? r - step : r, south = r + step < g->rows ? r + step : r;

    memset(v, 0, sizeof *v);
    if (!Ground_Point(g, c, r, &y))
        return 0;
    if (!Ground_Point(g, west, r, &side[0])) { side[0] = y; west = c; }
    if (!Ground_Point(g, east, r, &side[1])) { side[1] = y; east = c; }
    if (!Ground_Point(g, c, north, &side[2])) { side[2] = y; north = r; }
    if (!Ground_Point(g, c, south, &side[3])) { side[3] = y; south = r; }
    slope_x = east > west ? (side[1] - side[0]) / ((east - west) * g->spacing) : 0;
    slope_z = south > north ? (side[3] - side[2]) / ((south - north) * g->spacing) : 0;
    length = sqrtf(slope_x * slope_x + 1 + slope_z * slope_z);
    v->position[0] = g->x0 + c * g->spacing;
    v->position[1] = y;
    v->position[2] = g->z0 + r * g->spacing;
    v->normal[0] = -slope_x / length;
    v->normal[1] = 1 / length;
    v->normal[2] = -slope_z / length;
    float share[PICTURES];
    shares(g, c, r, step, share);
    memcpy(v->colour, share, sizeof v->colour);
    v->pad0 = share[3];
    v->pad1 = share[4];
    v->tinted = SCENERY_TEXTURED + share[5];
    memcpy(v->extra, share + 6, sizeof v->extra);
    return 1;
}

static void between(const SceneryVertex *a, const SceneryVertex *b, float t, SceneryVertex *v)
{
    float length;

    *v = *a;
    v->pad0 += (b->pad0 - a->pad0) * t;
    v->pad1 += (b->pad1 - a->pad1) * t;
    v->tinted += (b->tinted - a->tinted) * t;
    for (int k = 0; k < 8; k++)
        v->extra[k] += (b->extra[k] - a->extra[k]) * t;
    for (int k = 0; k < 3; k++) {
        v->position[k] += (b->position[k] - a->position[k]) * t;
        v->normal[k] += (b->normal[k] - a->normal[k]) * t;
        v->colour[k] += (b->colour[k] - a->colour[k]) * t;
    }
    length = sqrtf(v->normal[0] * v->normal[0] + v->normal[1] * v->normal[1] + v->normal[2] * v->normal[2]);
    for (int k = 0; k < 3; k++)
        v->normal[k] /= length;
}

/* The vertex a tile drawn `step` wide uses at a grid point. */
static int vertex(GroundGrid *g, unsigned c, unsigned r, unsigned step, int near_x, int near_z, int far,
                  SceneryVertex *v)
{
    int on_column = c % g->n == 0, on_row = r % g->n == 0;
    unsigned wide, along, from;
    SceneryVertex a, b;

    if (!on_column && !on_row)
        return sample(g, c, r, step, v);
    wide = widest(g, c, r, near_x, near_z, far);
    if (on_column && on_row)
        return sample(g, c, r, wide, v);
    along = on_column ? r : c;
    from = along - along % wide;
    if (from == along)
        return sample(g, c, r, wide, v);
    if (on_column ? !vertex(g, c, from, wide, near_x, near_z, far, &a) ||
                        !vertex(g, c, from + wide, wide, near_x, near_z, far, &b)
                  : !vertex(g, from, r, wide, near_x, near_z, far, &a) ||
                        !vertex(g, from + wide, r, wide, near_x, near_z, far, &b))
        return sample(g, c, r, step, v);    /* a hole beside: nothing to meet */
    between(&a, &b, (float)(along - from) / wide, v);
    return 1;
}

/* The sun our ground is lit by (vk_scenery.inc) stands 56 degrees up, toward -z
 * and a little -x. Swept a row at a time away from it: the shade a row casts on
 * the next is the higher of its ground and its own shade, less what the sun's
 * slope takes off over one row. */
#define SUN_ASIDE 0.3274f       /* metres of x for each metre of z, toward the sun */
#define SUN_DROP 1.546f         /* how far the edge of a shadow falls for each metre of z */
#define SOFT 0.5f               /* metres below the edge at which the shade is full */

static uint8_t *hill_shade(GroundGrid *g)
{
    uint8_t *shade = calloc((size_t)g->columns * g->rows, 1);
    float *before = malloc(g->columns * sizeof *before), *after = malloc(g->columns * sizeof *after);

    if (shade && before && after)
        for (unsigned r = 0; r < g->rows; r++) {
            for (unsigned c = 0; c < g->columns; c++) {
                float y, top = -1e9f;
                if (r) {
                    float at = c > SUN_ASIDE ? c - SUN_ASIDE : 0;
                    unsigned a = (unsigned)at, b = a + 1 < g->columns ? a + 1 : a;
                    top = before[a] + (before[b] - before[a]) * (at - a) - SUN_DROP * g->spacing;
                }
                if (Ground_Point(g, c, r, &y)) {
                    float deep = (top - y) / SOFT;
                    shade[(size_t)r * g->columns + c] = deep <= 0 ? 0 : deep >= 1 ? 255 : (uint8_t)(deep * 255);
                    if (y > top)
                        top = y;
                }
                after[c] = top;
            }
            memcpy(before, after, g->columns * sizeof *before);
        }
    free(before);
    free(after);
    return shade;
}

uint8_t *GroundShadow_Make(GroundGrid *g, const char *file, unsigned *side)
{
    char magic[4];
    uint32_t n = 0;
    uint8_t *out = NULL, *hills;
    FILE *f;

    if (!g->columns || !file[0] || !(f = fopen(file, "rb")))
        return NULL;
    if (fread(magic, 4, 1, f) == 1 && !memcmp(magic, "QSHD", 4) && fread(&n, 4, 1, f) == 1 &&
        n >= 64 && n <= 4096 && !(n & (n - 1)))
        out = malloc((size_t)n * n);
    if (out && fread(out, 1, (size_t)n * n, f) != (size_t)n * n) {
        free(out);
        out = NULL;
    }
    fclose(f);
    if (!out)
        return NULL;
    hills = hill_shade(g);
    for (uint32_t j = 0; hills && j < n; j++) {
        unsigned r = (unsigned)((j + 0.5f) * (g->rows - 1) / n + 0.5f);
        for (uint32_t i = 0; i < n; i++) {
            unsigned c = (unsigned)((i + 0.5f) * (g->columns - 1) / n + 0.5f);
            uint8_t hill = hills[(size_t)r * g->columns + c];
            if (hill > out[(size_t)j * n + i])
                out[(size_t)j * n + i] = hill;
        }
    }
    free(hills);
    *side = n;
    return out;
}

size_t GroundMesh_Most(const GroundGrid *g, int near_x, int near_z, int far)
{
    size_t most = 0;

    for (int tz = near_z - far; tz <= near_z + far; tz++)
        for (int tx = near_x - far; tx <= near_x + far; tx++) {
            unsigned step = step_of(g, tx, tz, near_x, near_z, far);
            if (step)
                most += (size_t)(g->n / step) * (g->n / step) * 6;
        }
    return most;
}

void GroundMesh_Forget(GroundMeshCache *cache)
{
    for (unsigned i = 0; i < cache->tiles; i++)
        free(cache->tile[i].vertex);
    free(cache->tile);
    cache->tile = NULL;
    cache->tiles = 0;
}

/* The steps of a tile and the eight round it, six bits each. */
static uint64_t around(const GroundGrid *g, int tx, int tz, int near_x, int near_z, int far)
{
    uint64_t steps = 0;

    for (int dz = -1; dz <= 1; dz++)
        for (int dx = -1; dx <= 1; dx++)
            steps = steps << 6 | step_of(g, tx + dx, tz + dz, near_x, near_z, far);
    return steps;
}

size_t GroundMesh_Build(GroundGrid *g, int near_x, int near_z, int far, GroundMeshCache *cache, SceneryVertex *mesh)
{
    /* two rows of a tile's vertices at a time: most corners are shared by four
     * squares */
    static SceneryVertex line[2][257];
    static char there[2][257];
    size_t count = 0;

    if (cache && cache->tiles != g->tiles_x * g->tiles_z) {
        GroundMesh_Forget(cache);
        if ((cache->tile = calloc((size_t)g->tiles_x * g->tiles_z, sizeof *cache->tile)))
            cache->tiles = g->tiles_x * g->tiles_z;
    }
    /* what has gone out of sight is let go */
    for (unsigned i = 0; cache && i < cache->tiles; i++)
        if (cache->tile[i].vertex && !step_of(g, (int)(i % g->tiles_x), (int)(i / g->tiles_x), near_x, near_z, far)) {
            free(cache->tile[i].vertex);
            cache->tile[i].vertex = NULL;
        }

    for (int tz = near_z - far; tz <= near_z + far; tz++)
        for (int tx = near_x - far; tx <= near_x + far; tx++) {
            unsigned step = step_of(g, tx, tz, near_x, near_z, far), across;
            if (!step)
                continue;
            GroundMeshTile *kept = cache && cache->tiles ? &cache->tile[(size_t)tz * g->tiles_x + tx] : NULL;
            uint64_t steps = kept ? around(g, tx, tz, near_x, near_z, far) : 0;
            size_t first = count;
            if (kept && kept->vertex && kept->steps == steps) {
                memcpy(mesh + count, kept->vertex, kept->count * sizeof *mesh);
                count += kept->count;
                continue;
            }
            across = g->n / step;
            for (unsigned j = 0; j <= across; j++) {
                unsigned now = j & 1;
                for (unsigned i = 0; i <= across; i++)
                    there[now][i] = (char)vertex(g, tx * g->n + i * step, tz * g->n + j * step, step,
                                                 near_x, near_z, far, &line[now][i]);
                if (!j)
                    continue;
                for (unsigned i = 0; i < across; i++) {
                    unsigned was = now ^ 1;
                    if (!there[was][i] || !there[was][i + 1] || !there[now][i] || !there[now][i + 1])
                        continue;
                    /* the same diagonal as the collision triangles */
                    mesh[count++] = line[was][i];
                    mesh[count++] = line[now][i];
                    mesh[count++] = line[was][i + 1];
                    mesh[count++] = line[was][i + 1];
                    mesh[count++] = line[now][i];
                    mesh[count++] = line[now][i + 1];
                }
            }
            if (kept) {
                free(kept->vertex);
                kept->count = (unsigned)(count - first);
                kept->steps = steps;
                if ((kept->vertex = malloc(kept->count * sizeof *mesh + 1)))
                    memcpy(kept->vertex, mesh + first, kept->count * sizeof *mesh);
            }
        }
    return count;
}
