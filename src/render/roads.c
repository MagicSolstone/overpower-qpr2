/* See roads.h. */
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "roads.h"

#define MOST_SEGMENTS 100000u
#define MOST_ACROSS 512         /* squares along one side of the grid */
#define SQUARE 16.0f
#define HEADER 5

void Roads_Close(Roads *r)
{
    free(r->segment);
    free(r->cells);
    memset(r, 0, sizeof *r);
}

/* The squares a segment's width reaches: {first column, first row, last, last}. */
static void reached(const RoadSegment *s, float x0, float z0, float side, int out[4])
{
    float half = fmaxf(s->half, s->half_b);
    out[0] = (int)((fminf(s->ax, s->bx) - half - x0) / side);
    out[1] = (int)((fminf(s->az, s->bz) - half - z0) / side);
    out[2] = (int)((fmaxf(s->ax, s->bx) + half - x0) / side);
    out[3] = (int)((fmaxf(s->az, s->bz) + half - z0) / side);
}

static int make_grid(Roads *r)
{
    float low[2] = { 1e9f, 1e9f }, high[2] = { -1e9f, -1e9f }, side;
    unsigned columns, rows, squares;
    uint32_t *first, *list, total = 0;
    int at[4];

    for (unsigned i = 0; i < r->segments; i++) {
        const RoadSegment *s = &r->segment[i];
        if (!(fabsf(s->ax) < 1e5f && fabsf(s->az) < 1e5f && fabsf(s->bx) < 1e5f && fabsf(s->bz) < 1e5f &&
              s->half > 0 && s->half < 100 && s->half_b > 0 && s->half_b < 100 && s->run > 0 && s->kind < ROAD_KINDS))
            return 0;
        float half = fmaxf(s->half, s->half_b);
        low[0] = fminf(low[0], fminf(s->ax, s->bx) - half);
        low[1] = fminf(low[1], fminf(s->az, s->bz) - half);
        high[0] = fmaxf(high[0], fmaxf(s->ax, s->bx) + half);
        high[1] = fmaxf(high[1], fmaxf(s->az, s->bz) + half);
    }
    side = fmaxf(SQUARE, fmaxf(high[0] - low[0], high[1] - low[1]) / (MOST_ACROSS - 1));
    columns = (unsigned)((high[0] - low[0]) / side) + 1;
    rows = (unsigned)((high[1] - low[1]) / side) + 1;
    squares = columns * rows;
    /* count, then place: first[] is one ahead while filling */
    first = calloc(squares + 2, sizeof *first);
    if (!first)
        return 0;
    for (unsigned i = 0; i < r->segments; i++) {
        reached(&r->segment[i], low[0], low[1], side, at);
        for (int z = at[1]; z <= at[3]; z++)
            for (int x = at[0]; x <= at[2]; x++, total++)
                first[z * columns + x + 2]++;
    }
    for (unsigned i = 2; i < squares + 2; i++)
        first[i] += first[i - 1];
    r->words = HEADER + (squares + 1) + total;
    r->cells = malloc(r->words * sizeof *r->cells);
    if (!r->cells) {
        free(first);
        return 0;
    }
    list = r->cells + HEADER + squares + 1;
    for (unsigned i = 0; i < r->segments; i++) {
        reached(&r->segment[i], low[0], low[1], side, at);
        for (int z = at[1]; z <= at[3]; z++)
            for (int x = at[0]; x <= at[2]; x++)
                list[first[z * columns + x + 1]++] = i;
    }
    memcpy(&r->cells[0], &low[0], 4);
    memcpy(&r->cells[1], &low[1], 4);
    memcpy(&r->cells[2], &side, 4);
    r->cells[3] = columns;
    r->cells[4] = rows;
    memcpy(r->cells + HEADER, first, (squares + 1) * sizeof *first);
    free(first);
    return 1;
}

/* A beta 15 file's segments: one width, and the picture's length from it. */
static int read_old(RoadSegment *out, uint32_t count, FILE *f)
{
    struct { float ax, az, bx, bz, along, half; uint32_t kind, road; } old;

    for (uint32_t i = 0; i < count; i++) {
        if (fread(&old, sizeof old, 1, f) != 1)
            return 0;
        out[i] = (RoadSegment){ old.ax, old.az, old.bx, old.bz, old.along, old.half, old.half,
                                (old.kind == 4 ? 2 : 4) * old.half, old.kind, old.road };
    }
    return 1;
}

int Roads_Open(Roads *r, const char *path)
{
    char magic[4];
    uint32_t count = 0;
    FILE *f;
    int ok = 0;

    memset(r, 0, sizeof *r);
    f = fopen(path, "rb");
    if (!f)
        return 0;
    if (fread(magic, 4, 1, f) == 1 && (!memcmp(magic, "QRD1", 4) || !memcmp(magic, "QRD2", 4)) &&
        fread(&count, 4, 1, f) == 1 && count > 0 && count <= MOST_SEGMENTS &&
        (r->segment = malloc(count * sizeof *r->segment)) &&
        (magic[3] == '1' ? read_old(r->segment, count, f) : fread(r->segment, sizeof *r->segment, count, f) == count)) {
        r->segments = count;
        ok = make_grid(r);
    }
    fclose(f);
    if (!ok)
        Roads_Close(r);
    return ok;
}

int Roads_Surface(const Roads *r, float x, float z)
{
    /* by kind, the game's surface types */
    static const int surface[ROAD_KINDS] = { 10, 5, 8, 16, 13, 2 };
    float x0, z0, side;
    const uint32_t *first;
    uint32_t columns, rows, c, w;
    int found = -1;

    if (!r->cells)
        return -1;
    memcpy(&x0, &r->cells[0], 4);
    memcpy(&z0, &r->cells[1], 4);
    memcpy(&side, &r->cells[2], 4);
    columns = r->cells[3];
    rows = r->cells[4];
    if (x < x0 || z < z0)
        return -1;
    c = (uint32_t)((x - x0) / side);
    w = (uint32_t)((z - z0) / side);
    if (c >= columns || w >= rows)
        return -1;
    first = r->cells + HEADER + w * columns + c;
    for (uint32_t i = first[0]; i < first[1]; i++) {
        const RoadSegment *s = &r->segment[r->cells[HEADER + columns * rows + 1 + i]];
        float dx = s->bx - s->ax, dz = s->bz - s->az, length = dx * dx + dz * dz;
        float t = length > 0 ? ((x - s->ax) * dx + (z - s->az) * dz) / length : 0, px, pz;
        t = t < 0 ? 0 : t > 1 ? 1 : t;
        float half = s->half + (s->half_b - s->half) * t;
        px = x - s->ax - dx * t;
        pz = z - s->az - dz * t;
        /* the soft edge is left as the ground: most of the width drives as the trail */
        if (px * px + pz * pz < 0.72f * half * half)
            found = surface[s->kind];
    }
    return found;
}
