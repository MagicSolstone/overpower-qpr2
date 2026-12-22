/* Ground of our own (see ground_grid.h). Triangles are made from the heights each
 * time they are asked for, in the 92-byte record of the game's collision file:
 *   plane (normal, d), three edge planes (inside is <= 0), box {min, max}, type.
 * So the ground's size is limited by PC memory, not the console's. */
#include <math.h>
#include <stdlib.h>
#include <string.h>
#include "ground_grid.h"

#define MOST_SIDE 16385u        /* heights along one side */

void Ground_Close(GroundGrid *g)
{
    if (g->tile)
        for (size_t i = 0; i < (size_t)g->tiles_x * g->tiles_z; i++) {
            free(g->tile[i].height);
            free(g->tile[i].surface);
        }
    free(g->tile);
    free(g->offset);
    free(g->height);
    Roads_Close(&g->roads);
    if (g->file)
        fclose(g->file);
    memset(g, 0, sizeof *g);
}

static int open_flat(GroundGrid *g, FILE *f)
{
    struct { uint32_t columns, rows; float x0, z0, spacing; uint32_t surface; } h;
    size_t count;

    if (fread(&h, sizeof h, 1, f) != 1 || h.columns < 2 || h.rows < 2 || h.columns > MOST_SIDE ||
        h.rows > MOST_SIDE || !(h.spacing > 0))
        return 0;
    count = (size_t)h.columns * h.rows;
    g->height = malloc(count * sizeof *g->height);
    if (!g->height || fread(g->height, sizeof *g->height, count, f) != count)
        return 0;
    g->columns = h.columns;
    g->rows = h.rows;
    g->x0 = h.x0;
    g->z0 = h.z0;
    g->spacing = h.spacing;
    g->surface = h.surface;
    g->bytes = count * sizeof *g->height;
    return 1;
}

static int open_tiles(GroundGrid *g, FILE *f)
{
    struct { uint32_t n, tiles_x, tiles_z; float x0, z0, spacing, y0, y_step; uint32_t zero; } h;
    size_t count;

    if (fread(&h, sizeof h, 1, f) != 1 || h.n < 1 || h.n > 256 || h.tiles_x < 1 || h.tiles_z < 1 ||
        h.tiles_x > (MOST_SIDE - 1) / h.n || h.tiles_z > (MOST_SIDE - 1) / h.n || !(h.spacing > 0))
        return 0;
    count = (size_t)h.tiles_x * h.tiles_z;
    g->offset = malloc(count * sizeof *g->offset);
    g->tile = calloc(count, sizeof *g->tile);
    if (!g->offset || !g->tile || fread(g->offset, sizeof *g->offset, count, f) != count)
        return 0;
    g->n = h.n;
    g->tiles_x = h.tiles_x;
    g->tiles_z = h.tiles_z;
    g->columns = h.tiles_x * h.n + 1;
    g->rows = h.tiles_z * h.n + 1;
    g->x0 = h.x0;
    g->z0 = h.z0;
    g->spacing = h.spacing;
    g->y0 = h.y0;
    g->y_step = h.y_step;
    g->file = f;
    return 1;
}

int Ground_Open(GroundGrid *g, const char *path)
{
    char magic[4];
    FILE *f;
    int ok = 0;

    memset(g, 0, sizeof *g);
    f = fopen(path, "rb");
    if (!f)
        return 0;
    if (fread(magic, 4, 1, f) == 1) {
        if (!memcmp(magic, "QGR1", 4))
            ok = open_flat(g, f);
        else if (!memcmp(magic, "QGT1", 4))
            ok = open_tiles(g, f);
    }
    if (!g->file)               /* a tiled ground keeps its file */
        fclose(f);
    if (!ok)
        Ground_Close(g);
    return ok;
}

/* The tile, read on first use; NULL where the map has none. */
static const GroundTile *tile_at(GroundGrid *g, unsigned tx, unsigned tz)
{
    size_t i = (size_t)tz * g->tiles_x + tx;
    GroundTile *t = &g->tile[i];
    size_t heights = (size_t)(g->n + 1) * (g->n + 1), cells = (size_t)g->n * g->n;

    if (t->height)
        return t;
    if (!g->offset[i] || fseek(g->file, (long)g->offset[i], SEEK_SET))
        return NULL;
    t->height = malloc(heights * sizeof *t->height);
    t->surface = malloc(cells);
    if (!t->height || !t->surface || fread(t->height, sizeof *t->height, heights, g->file) != heights ||
        fread(t->surface, 1, cells, g->file) != cells) {
        free(t->height);
        free(t->surface);
        t->height = NULL;
        t->surface = NULL;
        g->offset[i] = 0;       /* a damaged tile is left out */
        return NULL;
    }
    g->loaded++;
    g->bytes += heights * sizeof *t->height + cells;
    return t;
}

/* The game's surface type of a painted one: the numbers from 64 are the
 * Studio's extra looks (tiled.js), each driving like a type the game has. */
uint32_t Ground_Drive(uint32_t paint)
{
    static const uint8_t like[] = { 8, 9, 8, 2, 16 };  /* rock face, moss, gravel, concrete, rocky snow */

    return paint >= 64 && paint < 64 + sizeof like ? like[paint - 64] : paint;
}

int Ground_Cell(GroundGrid *g, unsigned column, unsigned row, float corner[2][3][3], uint32_t *surface)
{
    float p[4][3];      /* (0,0), (1,0), (0,1), (1,1) */
    static const int order[2][3] = { { 0, 2, 1 }, { 1, 2, 3 } };
    const GroundTile *t = NULL;
    unsigned c = 0, r = 0;

    if (!g->columns || column + 1 >= g->columns || row + 1 >= g->rows)
        return 0;
    if (g->tile) {
        t = tile_at(g, column / g->n, row / g->n);
        if (!t)
            return 0;
        c = column % g->n;
        r = row % g->n;
    }
    for (int i = 0; i < 4; i++) {
        p[i][0] = g->x0 + (column + (i & 1)) * g->spacing;
        p[i][2] = g->z0 + (row + (i >> 1)) * g->spacing;
        if (t) {
            int16_t h = t->height[(size_t)(r + (i >> 1)) * (g->n + 1) + c + (i & 1)];
            if (h == GROUND_HOLE)
                return 0;
            p[i][1] = g->y0 + h * g->y_step;
        } else {
            p[i][1] = g->height[(size_t)(row + (i >> 1)) * g->columns + column + (i & 1)];
            if (isnan(p[i][1]))
                return 0;
        }
    }
    for (int k = 0; k < 2; k++)
        for (int i = 0; i < 3; i++)
            memcpy(corner[k][i], p[order[k][i]], sizeof p[0]);
    if (surface) {
        int road = Roads_Surface(&g->roads, g->x0 + (column + 0.5f) * g->spacing, g->z0 + (row + 0.5f) * g->spacing);
        *surface = Water_Covers(&g->water, g->x0 + (column + 0.5f) * g->spacing, (p[0][1] + p[1][1] + p[2][1] + p[3][1]) / 4,
                                g->z0 + (row + 0.5f) * g->spacing) ? WATER_SURFACE
                 : road >= 0 ? (uint32_t)road : Ground_Drive(t ? t->surface[(size_t)r * g->n + c] : g->surface);
    }
    return 1;
}

int Ground_Point(GroundGrid *g, unsigned column, unsigned row, float *y)
{
    if (!g->columns || column >= g->columns || row >= g->rows)
        return 0;
    if (!g->tile) {
        *y = g->height[(size_t)row * g->columns + column];
        return !isnan(*y);
    }
    /* a point on an edge is in every tile that touches it; any of them will do */
    for (int i = 0; i < 4; i++) {
        unsigned left = i & 1, up = i >> 1, tx, tz;
        const GroundTile *t;
        int16_t h;

        if ((left && (column % g->n || !column)) || (up && (row % g->n || !row)))
            continue;
        tx = column / g->n - left;
        tz = row / g->n - up;
        if (tx >= g->tiles_x || tz >= g->tiles_z || !(t = tile_at(g, tx, tz)))
            continue;
        h = t->height[(size_t)(row - tz * g->n) * (g->n + 1) + column - tx * g->n];
        if (h == GROUND_HOLE)
            return 0;
        *y = g->y0 + h * g->y_step;
        return 1;
    }
    return 0;
}

int Ground_Surface(GroundGrid *g, unsigned column, unsigned row)
{
    const GroundTile *t;

    if (!g->columns || column + 1 >= g->columns || row + 1 >= g->rows)
        return -1;
    if (!g->tile)
        return (int)g->surface;
    t = tile_at(g, column / g->n, row / g->n);
    return t ? t->surface[(size_t)(row % g->n) * g->n + column % g->n] : -1;
}

static void cross(const float a[3], const float b[3], float out[3])
{
    out[0] = a[1] * b[2] - a[2] * b[1];
    out[1] = a[2] * b[0] - a[0] * b[2];
    out[2] = a[0] * b[1] - a[1] * b[0];
}

static float dot(const float a[3], const float b[3]) { return a[0] * b[0] + a[1] * b[1] + a[2] * b[2]; }

static void plane(const float normal[3], const float on[3], float out[4])
{
    float length = sqrtf(dot(normal, normal));
    for (int k = 0; k < 3; k++)
        out[k] = normal[k] / length;
    out[3] = -dot(out, on);
}

static void record(float c[3][3], uint32_t surface, uint8_t *out)
{
    float f[22], a[3], b[3], n[3];

    for (int k = 0; k < 3; k++) {
        a[k] = c[1][k] - c[0][k];
        b[k] = c[2][k] - c[0][k];
    }
    cross(a, b, n);
    if (n[1] < 0)
        for (int k = 0; k < 3; k++)
            n[k] = -n[k];
    plane(n, c[0], f);
    for (int e = 0; e < 3; e++) {
        const float *from = c[e], *to = c[(e + 1) % 3], *other = c[(e + 2) % 3];
        float along[3] = { to[0] - from[0], to[1] - from[1], to[2] - from[2] }, side[3];
        cross(along, f, side);
        plane(side, from, f + 4 + 4 * e);
        if (dot(f + 4 + 4 * e, other) + f[7 + 4 * e] > 0)
            for (int k = 0; k < 4; k++)
                f[4 + 4 * e + k] = -f[4 + 4 * e + k];
    }
    for (int k = 0; k < 3; k++) {
        f[16 + k] = fminf(fminf(c[0][k], c[1][k]), c[2][k]);
        f[19 + k] = fmaxf(fmaxf(c[0][k], c[1][k]), c[2][k]);
    }
    memcpy(out, f, 88);
    memcpy(out + 88, &surface, 4);
}

/* The cell, along one axis, that a position falls in: -1 below, `cells` above. */
static int cell_of(float at, float origin, float spacing, unsigned cells)
{
    float c = floorf((at - origin) / spacing);
    return !(c >= 0) ? -1 : c >= (float)cells ? (int)cells : (int)c;
}

int Ground_Triangles(GroundGrid *g, const float box[6], uint8_t *records, int most, float bounds[6],
                     int *left_out)
{
    float corner[2][3][3];
    int count = 0, more = 0, c0, c1, r0, r1;

    if (left_out)
        *left_out = 0;
    if (!g->columns)
        return 0;
    c0 = cell_of(box[0], g->x0, g->spacing, g->columns - 1);
    c1 = cell_of(box[3], g->x0, g->spacing, g->columns - 1);
    r0 = cell_of(box[2], g->z0, g->spacing, g->rows - 1);
    r1 = cell_of(box[5], g->z0, g->spacing, g->rows - 1);
    if (c1 < 0 || r1 < 0 || c0 >= (int)g->columns - 1 || r0 >= (int)g->rows - 1)
        return 0;
    c0 = c0 < 0 ? 0 : c0;
    r0 = r0 < 0 ? 0 : r0;
    c1 = c1 > (int)g->columns - 2 ? (int)g->columns - 2 : c1;
    r1 = r1 > (int)g->rows - 2 ? (int)g->rows - 2 : r1;
    /* a box over much of the map asks for more than any answer holds */
    if ((double)(c1 - c0 + 1) * (r1 - r0 + 1) > 65536.0) {
        if (left_out)
            *left_out = (c1 - c0 + 1) * 2;
        c1 = c0 + 255 < c1 ? c0 + 255 : c1;
        r1 = r0 + 255 < r1 ? r0 + 255 : r1;
    }
    for (int r = r0; r <= r1; r++)
        for (int c = c0; c <= c1; c++) {
            uint32_t surface;
            if (!Ground_Cell(g, c, r, corner, &surface))
                continue;
            for (int t = 0; t < 2; t++) {
                float low = fminf(fminf(corner[t][0][1], corner[t][1][1]), corner[t][2][1]);
                float high = fmaxf(fmaxf(corner[t][0][1], corner[t][1][1]), corner[t][2][1]);
                float made[6];
                if (low > box[4] || high < box[1])
                    continue;
                if (count >= most) {
                    more++;
                    continue;
                }
                record(corner[t], surface, records + count * OWN_TRIANGLE_BYTES);
                memcpy(made, records + count * OWN_TRIANGLE_BYTES + 64, sizeof made);
                for (int k = 0; k < 3; k++) {
                    bounds[k] = count ? fminf(bounds[k], made[k]) : made[k];
                    bounds[3 + k] = count ? fmaxf(bounds[3 + k], made[3 + k]) : made[3 + k];
                }
                count++;
            }
        }
    if (left_out)
        *left_out += more;
    return count;
}

/* The nearer of a cell's two triangles that the line meets below `limit`. */
static int ray_cell(GroundGrid *g, unsigned column, unsigned row, const float start[3], const float end[3],
                    const uint32_t *ignore, unsigned ignored, float *limit, uint8_t *out)
{
    float corner[2][3][3];
    uint32_t surface;
    int hit = 0;

    if (!Ground_Cell(g, column, row, corner, &surface))
        return 0;
    for (unsigned i = 0; i < ignored; i++)
        if (ignore[i] == (surface & 0xFF))
            return 0;
    for (int t = 0; t < 2; t++) {
        uint8_t made[OWN_TRIANGLE_BYTES];
        float f[16], d0, d1, at, p[3];
        int e;
        record(corner[t], surface, made);
        memcpy(f, made, sizeof f);
        d0 = dot(f, start) + f[3];
        d1 = dot(f, end) + f[3];
        if ((d0 < 0) == (d1 < 0) || fabsf(d1 - d0) < 1e-6f)
            continue;
        at = d0 / (d0 - d1);
        if (!(at < *limit))
            continue;
        for (int k = 0; k < 3; k++)
            p[k] = start[k] + (end[k] - start[k]) * at;
        for (e = 0; e < 3 && dot(f + 4 + 4 * e, p) + f[7 + 4 * e] <= 1e-3f; e++)
            ;
        if (e < 3)
            continue;
        *limit = at;
        memcpy(out, made, sizeof made);
        hit = 1;
    }
    return hit;
}

int Ground_Ray(GroundGrid *g, const float start[3], const float delta[3], const uint32_t *ignore,
               unsigned ignored, float *limit, uint8_t *out)
{
    float end[3] = { start[0] + delta[0], start[1] + delta[1], start[2] + delta[2] };
    double from[2], way[2], cells[2], enter = 0, leave = 1, next[2], step[2];
    int at[2], move[2];

    if (!g->columns)
        return 0;
    /* the line in cell units, cut to the grid's rectangle */
    from[0] = ((double)start[0] - g->x0) / g->spacing;
    from[1] = ((double)start[2] - g->z0) / g->spacing;
    way[0] = (double)delta[0] / g->spacing;
    way[1] = (double)delta[2] / g->spacing;
    cells[0] = g->columns - 1;
    cells[1] = g->rows - 1;
    for (int a = 0; a < 2; a++) {
        if (!(fabs(from[a]) < 1e9) || !(fabs(way[a]) < 1e9))
            return 0;
        if (way[a] == 0) {
            if (from[a] < 0 || from[a] > cells[a])
                return 0;
        } else {
            double t0 = (0 - from[a]) / way[a], t1 = (cells[a] - from[a]) / way[a];
            enter = fmax(enter, fmin(t0, t1));
            leave = fmin(leave, fmax(t0, t1));
        }
    }
    if (enter > leave)
        return 0;
    for (int a = 0; a < 2; a++) {
        double here = floor(from[a] + way[a] * enter);
        at[a] = here < 0 ? 0 : here > cells[a] - 1 ? (int)cells[a] - 1 : (int)here;
        move[a] = way[a] > 0 ? 1 : -1;
        next[a] = way[a] != 0 ? (at[a] + (way[a] > 0) - from[a]) / way[a] : HUGE_VAL;
        step[a] = way[a] != 0 ? fabs(1 / way[a]) : HUGE_VAL;
    }
    /* cell by cell, nearest first: the first cell hit holds the nearest hit */
    for (double here = enter; here <= leave && here < *limit;) {
        int a = next[0] < next[1] ? 0 : 1;
        if (ray_cell(g, at[0], at[1], start, end, ignore, ignored, limit, out))
            return 1;
        here = next[a];
        next[a] += step[a];
        at[a] += move[a];
        if (at[a] < 0 || at[a] > cells[a] - 1)
            break;
    }
    return 0;
}
