/* See ground_mesh.h.
 *
 * A tile is drawn at one of five levels, by how many tiles it is from the camera's. Each of its vertices also says where
 * it would be on the next coarser level (`later`), and between which distances from the camera it goes there. A tile
 * changes level when the camera enters another tile, so all of it must have gone over by the nearest it can be then, and
 * must not have begun to where it touches a finer one: that one lies on its lines there. FADE has the distances that do
 * both. So the ground never steps from one level to another, and no two levels part. */
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "ground_mesh.h"

#define LEVELS 5
static const unsigned STEP[LEVELS] = { 1, 4, 8, 16, 32 };       /* every so many heights */
static const int UNTIL[LEVELS] = { GROUND_NEAR_TILES, GROUND_MIDDLE_TILES, GROUND_FAR_TILES, GROUND_WIDE_TILES, 1 << 20 };
/* In tiles. The end: UNTIL. The start: at least a tile past the UNTIL of the level before. */
static const float FADE[LEVELS] = { GROUND_NEAR_TILES * 0.7f, GROUND_NEAR_TILES + 1, GROUND_MIDDLE_TILES + 1, GROUND_FAR_TILES + 5, 0 };

static unsigned step_at(const GroundGrid *g, int level)
{
    unsigned step = STEP[level];

    while (step > 1 && g->n % step)
        step /= 2;
    return step;
}

/* The level a tile is drawn at; -1 if not at all. */
static int level_of(const GroundGrid *g, int tx, int tz, int near_x, int near_z, int far)
{
    int dx = tx > near_x ? tx - near_x : near_x - tx, dz = tz > near_z ? tz - near_z : near_z - tz;
    int away = dx > dz ? dx : dz, level = 0;

    if (tx < 0 || tz < 0 || tx >= (int)g->tiles_x || tz >= (int)g->tiles_z || away > far)
        return -1;
    while (away > UNTIL[level])
        level++;
    return level;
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

/* The ground at a grid point, looked at `step` wide. */
typedef struct { float y, normal[3], share[PICTURES]; char there; } Point;

static void sample(GroundGrid *g, unsigned c, unsigned r, unsigned step, Point *p)
{
    float y, side[4], slope_x, slope_z, length;
    unsigned west = c >= step ? c - step : c, east = c + step < g->columns ? c + step : c;
    unsigned north = r >= step ? r - step : r, south = r + step < g->rows ? r + step : r;

    p->there = 0;
    if (!Ground_Point(g, c, r, &y))
        return;
    if (!Ground_Point(g, west, r, &side[0])) { side[0] = y; west = c; }
    if (!Ground_Point(g, east, r, &side[1])) { side[1] = y; east = c; }
    if (!Ground_Point(g, c, north, &side[2])) { side[2] = y; north = r; }
    if (!Ground_Point(g, c, south, &side[3])) { side[3] = y; south = r; }
    slope_x = east > west ? (side[1] - side[0]) / ((east - west) * g->spacing) : 0;
    slope_z = south > north ? (side[3] - side[2]) / ((south - north) * g->spacing) : 0;
    length = sqrtf(slope_x * slope_x + 1 + slope_z * slope_z);
    p->y = y;
    p->normal[0] = -slope_x / length;
    p->normal[1] = 1 / length;
    p->normal[2] = -slope_z / length;
    shares(g, c, r, step, p->share);
    p->there = 1;
}

/* The point `u`, `v` (0 to 1 along x and z) of a square cut the way the collision's are: along the line from u 1 to v 1.
 * Its corners: x along, then z. 0 if one it needs is not there. */
static int in_square(const Point *a, const Point *x, const Point *z, const Point *xz, float u, float v, Point *out)
{
    int upper = u + v <= 1;
    const Point *of[3] = { upper ? a : xz, upper ? x : z, upper ? z : x };
    float w[3] = { upper ? 1 - u - v : u + v - 1, upper ? u : 1 - u, upper ? v : 1 - v }, length = 0;

    memset(out, 0, sizeof *out);
    for (int i = 0; i < 3; i++) {
        if (w[i] <= 0)
            continue;
        if (!of[i]->there)
            return 0;
        out->y += w[i] * of[i]->y;
        for (int k = 0; k < 3; k++)
            out->normal[k] += w[i] * of[i]->normal[k];
        for (int k = 0; k < PICTURES; k++)
            out->share[k] += w[i] * of[i]->share[k];
    }
    for (int k = 0; k < 3; k++)
        length += out->normal[k] * out->normal[k];
    for (int k = 0; k < 3; k++)
        out->normal[k] /= sqrtf(length);
    out->there = 1;
    return 1;
}

static uint32_t pack_normal(const float *n)
{
    int x = (int)lrintf(n[0] * 32767), z = (int)lrintf(n[2] * 32767);
    return ((uint32_t)x & 0xFFFFu) | (uint32_t)z << 16;
}

static void pack_shares(const float *share, uint32_t out[4])
{
    memset(out, 0, 16);
    for (int k = 0; k < PICTURES; k++)
        out[k / 4] |= (uint32_t)(share[k] * 255 + 0.5f) << 8 * (k % 4);
}

/* A tile's vertices and triangles, numbered from 0. Nothing depends on the tiles round it. */
static void make_tile(GroundGrid *g, int tx, int tz, int level, GroundMeshTile *tile)
{
    static Point coarse[129 * 129], line[257];      /* one thread makes them (scenery.c) */
    static uint32_t number[2][257];
    unsigned step = step_at(g, level), next = level + 1 < LEVELS ? step_at(g, level + 1) : step;
    unsigned across = g->n / step, wide = g->n / next, times = next / step;
    double side = (double)g->n * g->spacing;
    uint32_t fade = (uint32_t)ceil(FADE[level] * side * 4) | (uint32_t)floor((double)(level + 1 < LEVELS ? UNTIL[level] : 0) * side * 4) << 16;

    if (times == 1)
        fade = 0xFFFFFFFFu;                         /* the last level: never */
    for (unsigned j = 0; times > 1 && j <= wide; j++)
        for (unsigned i = 0; i <= wide; i++)
            sample(g, tx * g->n + i * next, tz * g->n + j * next, next, &coarse[j * (wide + 1) + i]);
    tile->vertex = malloc((size_t)(across + 1) * (across + 1) * sizeof *tile->vertex);
    tile->index = malloc((size_t)across * across * 6 * sizeof *tile->index + 1);
    tile->vertices = tile->indices = 0;
    if (!tile->vertex || !tile->index)
        return;
    for (unsigned j = 0; j <= across; j++) {
        uint32_t *now = number[j & 1], *was = number[~j & 1];
        for (unsigned i = 0; i <= across; i++) {
            unsigned c = tx * g->n + i * step, r = tz * g->n + j * step;
            GroundVertex *v = &tile->vertex[tile->vertices];
            Point then, *p = &line[i];
            int goes = 0;

            sample(g, c, r, step, p);
            now[i] = p->there ? tile->vertices++ : ~0u;
            if (!p->there)
                continue;
            if (times > 1) {
                unsigned a = i / times < wide ? i / times : wide - 1, b = j / times < wide ? j / times : wide - 1;
                const Point *q = &coarse[b * (wide + 1) + a];
                goes = in_square(q, q + 1, q + wide + 1, q + wide + 2, (float)(i - a * times) / times,
                                 (float)(j - b * times) / times, &then);
            }
            if (!goes)
                then = *p;                          /* a hole beside: nothing to go to */
            memset(v, 0, sizeof *v);
            v->position[0] = g->x0 + c * g->spacing;
            v->position[1] = p->y;
            v->position[2] = g->z0 + r * g->spacing;
            v->later = then.y;
            v->normal = pack_normal(p->normal);
            v->later_normal = pack_normal(then.normal);
            pack_shares(p->share, v->share);
            pack_shares(then.share, v->later_share);
            v->fade = fade;
        }
        for (unsigned i = 0; j && i < across; i++) {
            uint32_t *t = &tile->index[tile->indices];
            if (was[i] == ~0u || was[i + 1] == ~0u || now[i] == ~0u || now[i + 1] == ~0u)
                continue;
            /* the same diagonal as the collision triangles */
            t[0] = was[i]; t[1] = now[i]; t[2] = was[i + 1];
            t[3] = was[i + 1]; t[4] = now[i]; t[5] = now[i + 1];
            tile->indices += 6;
        }
    }
}

float GroundMesh_Fade(const GroundVertex *v, float x, float z)
{
    float dx = fabsf(v->position[0] - x), dz = fabsf(v->position[2] - z), away = 4 * (dx > dz ? dx : dz);
    float from = (float)(v->fade & 0xFFFFu), to = (float)(v->fade >> 16), part = (away - from) / (to - from);

    return from >= to ? 0 : part < 0 ? 0 : part > 1 ? 1 : part;
}

void GroundMesh_Expand(const GroundMesh *mesh, SceneryVertex *out)
{
    for (size_t i = 0; i < mesh->indices; i++, out++) {
        const GroundVertex *v = &mesh->vertex[mesh->index[i]];
        float share[16];

        memset(out, 0, sizeof *out);
        memcpy(out->position, v->position, sizeof out->position);
        out->normal[0] = (int16_t)(v->normal & 0xFFFFu) / 32767.0f;
        out->normal[2] = (int16_t)(v->normal >> 16) / 32767.0f;
        out->normal[1] = sqrtf(fmaxf(0, 1 - out->normal[0] * out->normal[0] - out->normal[2] * out->normal[2]));
        for (int k = 0; k < 16; k++)
            share[k] = (v->share[k / 4] >> 8 * (k % 4) & 255) / 255.0f;
        memcpy(out->colour, share, sizeof out->colour);
        out->pad0 = share[3];
        out->pad1 = share[4];
        out->tinted = SCENERY_TEXTURED + share[5];
        memcpy(out->extra, share + 6, sizeof out->extra);
    }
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

void GroundMesh_Forget(GroundMeshCache *cache)
{
    for (unsigned i = 0; i < cache->tiles; i++) {
        free(cache->tile[i].vertex);
        free(cache->tile[i].index);
    }
    free(cache->tile);
    cache->tile = NULL;
    cache->tiles = 0;
}

int GroundMesh_Build(GroundGrid *g, int near_x, int near_z, int far, GroundMeshCache *cache, GroundMesh *mesh)
{
    size_t vertices = 0, indices = 0;
    unsigned i, tiles = g->tiles_x * g->tiles_z;
    uint32_t first = 0, *index;

    memset(mesh, 0, sizeof *mesh);
    if (cache->tiles != tiles) {
        GroundMesh_Forget(cache);
        if (!(cache->tile = calloc(tiles, sizeof *cache->tile)))
            return 0;
        cache->tiles = tiles;
    }
    for (i = 0; i < tiles; i++) {
        GroundMeshTile *tile = &cache->tile[i];
        int tx = (int)(i % g->tiles_x), tz = (int)(i / g->tiles_x), level = level_of(g, tx, tz, near_x, near_z, far);

        if (tile->vertex && tile->level != level) {     /* out of sight, or to be drawn otherwise */
            free(tile->vertex);
            free(tile->index);
            memset(tile, 0, sizeof *tile);
        }
        if (level < 0)
            continue;
        if (!tile->vertex) {
            tile->level = level;
            make_tile(g, tx, tz, level, tile);
        }
        vertices += tile->vertices;
        indices += tile->indices;
    }
    if (!indices || !(mesh->vertex = malloc(vertices * sizeof *mesh->vertex + indices * sizeof *mesh->index)))
        return 0;
    mesh->index = index = (uint32_t *)(mesh->vertex + vertices);
    mesh->vertices = vertices;
    mesh->indices = indices;
    for (i = 0; i < tiles; i++) {
        const GroundMeshTile *tile = &cache->tile[i];
        if (!tile->indices)
            continue;
        memcpy(mesh->vertex + first, tile->vertex, tile->vertices * sizeof *mesh->vertex);
        for (unsigned k = 0; k < tile->indices; k++)
            *index++ = first + tile->index[k];
        first += tile->vertices;
    }
    mesh->vertices = first;
    return 1;
}
