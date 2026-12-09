/* Ground of our own (see own_ground.h). Triangles are made from the heights each
 * time the game asks, in the 92-byte record it expects:
 *   plane (normal, d), three edge planes (inside is <= 0), box {min, max}, type.
 * So the ground's size is limited by PC memory, not the console's. */
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "host.h"
#include "xbox_memory_layout.h"
#include "own_ground.h"

#define TRACK_NUMBER 0x1D8654u      /* the chosen track */
#define TRACK_TABLE  0x1CCB10u      /* 19 pairs: number, folder name */
#define TRACKS 19

const char *OwnGround_Track(void)
{
    const uint8_t *memory = (const uint8_t *)xbox_GetMemoryOffset();
    uint32_t number = *(const uint32_t *)(memory + TRACK_NUMBER);
    for (int i = 0; i < TRACKS; i++) {
        const uint32_t *pair = (const uint32_t *)(memory + TRACK_TABLE + i * 8);
        if (pair[0] == number && pair[1] >= 0x10000u && pair[1] < 0x4000000u)
            return (const char *)(memory + pair[1]);
    }
    return NULL;
}

static OwnGround s_ground;
static float *s_heights;
static char s_track[32];

static void load(const char *track)
{
    const char *folder = getenv("QPR2_SCENERY");
    char path[MAX_PATH];
    struct { char magic[4]; uint32_t columns, rows; float x0, z0, spacing; uint32_t surface; } header;
    unsigned version = s_ground.version + 1;
    FILE *f;

    snprintf(s_track, sizeof s_track, "%s", track);
    free(s_heights);
    s_heights = NULL;
    memset(&s_ground, 0, sizeof s_ground);
    s_ground.version = version;
    if (!folder || !*folder)
        return;
    snprintf(path, sizeof path, "%s/%s.ground", folder, s_track);
    f = fopen(path, "rb");
    if (!f)
        return;
    if (fread(&header, sizeof header, 1, f) == 1 && !memcmp(header.magic, "QGR1", 4) &&
        header.columns >= 2 && header.rows >= 2 && header.columns <= 8192 && header.rows <= 8192 &&
        header.spacing > 0) {
        size_t count = (size_t)header.columns * header.rows;
        s_heights = malloc(count * sizeof *s_heights);
        if (s_heights && fread(s_heights, sizeof *s_heights, count, f) == count) {
            s_ground.columns = header.columns;
            s_ground.rows = header.rows;
            s_ground.x0 = header.x0;
            s_ground.z0 = header.z0;
            s_ground.spacing = header.spacing;
            s_ground.surface = header.surface;
            s_ground.height = s_heights;
        }
    }
    fclose(f);
    fprintf(stderr, "[GROUND] track %s: %u x %u heights from %s\n", s_track, s_ground.columns, s_ground.rows, path);
}

const OwnGround *OwnGround_Get(void)
{
    const char *track = OwnGround_Track();
    if (track && strncmp(track, s_track, sizeof s_track - 1))
        load(track);
    return &s_ground;
}

int OwnGround_Cell(const OwnGround *g, unsigned column, unsigned row, float corner[2][3][3])
{
    float p[4][3];      /* (0,0), (1,0), (0,1), (1,1) */
    static const int order[2][3] = { { 0, 2, 1 }, { 1, 2, 3 } };

    if (column + 1 >= g->columns || row + 1 >= g->rows)
        return 0;
    for (int i = 0; i < 4; i++) {
        unsigned c = column + (i & 1), r = row + (i >> 1);
        p[i][0] = g->x0 + c * g->spacing;
        p[i][1] = g->height[(size_t)r * g->columns + c];
        p[i][2] = g->z0 + r * g->spacing;
        if (isnan(p[i][1]))
            return 0;
    }
    for (int t = 0; t < 2; t++)
        for (int i = 0; i < 3; i++)
            memcpy(corner[t][i], p[order[t][i]], sizeof p[0]);
    return 1;
}

static void cross(const float a[3], const float b[3], float out[3])
{
    out[0] = a[1] * b[2] - a[2] * b[1];
    out[1] = a[2] * b[0] - a[0] * b[2];
    out[2] = a[0] * b[1] - a[1] * b[0];
}

static float dot(const float a[3], const float b[3]) { return a[0] * b[0] + a[1] * b[1] + a[2] * b[2]; }

static void plane(float normal[3], const float on[3], float out[4])
{
    float length = sqrtf(dot(normal, normal));
    for (int k = 0; k < 3; k++)
        out[k] = normal[k] / length;
    out[3] = -dot(out, on);
}

static void record(const float c[3][3], uint32_t surface, uint8_t *out)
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

/* The cells whose x/z range touches [min, max]; 0 if none. */
static int cells(const OwnGround *g, float min_x, float min_z, float max_x, float max_z, int range[4])
{
    if (!g->columns)
        return 0;
    float c0 = floorf((min_x - g->x0) / g->spacing), c1 = floorf((max_x - g->x0) / g->spacing);
    float r0 = floorf((min_z - g->z0) / g->spacing), r1 = floorf((max_z - g->z0) / g->spacing);
    if (!(c1 >= 0 && r1 >= 0 && c0 <= g->columns - 2.0f && r0 <= g->rows - 2.0f))
        return 0;
    range[0] = (int)fmaxf(c0, 0);
    range[1] = (int)fminf(c1, g->columns - 2.0f);
    range[2] = (int)fmaxf(r0, 0);
    range[3] = (int)fminf(r1, g->rows - 2.0f);
    return 1;
}

int OwnGround_Triangles(const float box[6], uint8_t *records, int most, float bounds[6])
{
    const OwnGround *g = OwnGround_Get();
    int range[4], count = 0;
    float corner[2][3][3];

    if (!cells(g, box[0], box[2], box[3], box[5], range))
        return 0;
    for (int r = range[2]; r <= range[3]; r++)
        for (int c = range[0]; c <= range[1]; c++) {
            if (!OwnGround_Cell(g, c, r, corner))
                continue;
            for (int t = 0; t < 2 && count < most; t++) {
                float made[22];
                record((const float (*)[3])corner[t], g->surface, records + count * OWN_TRIANGLE_BYTES);
                memcpy(made, records + count * OWN_TRIANGLE_BYTES, 88);
                if (made[17] > box[4] || made[20] < box[1])
                    continue;
                for (int k = 0; k < 3; k++) {
                    bounds[k] = count ? fminf(bounds[k], made[16 + k]) : made[16 + k];
                    bounds[3 + k] = count ? fmaxf(bounds[3 + k], made[19 + k]) : made[19 + k];
                }
                count++;
            }
        }
    return count;
}

int OwnGround_Ray(const float start[3], const float delta[3], float *limit, uint8_t *out)
{
    const OwnGround *g = OwnGround_Get();
    float end[3] = { start[0] + delta[0], start[1] + delta[1], start[2] + delta[2] };
    float corner[2][3][3];
    int range[4], hit = 0;

    if (!cells(g, fminf(start[0], end[0]), fminf(start[2], end[2]),
               fmaxf(start[0], end[0]), fmaxf(start[2], end[2]), range))
        return 0;
    for (int r = range[2]; r <= range[3]; r++)
        for (int c = range[0]; c <= range[1]; c++) {
            if (!OwnGround_Cell(g, c, r, corner))
                continue;
            for (int t = 0; t < 2; t++) {
                uint8_t made[OWN_TRIANGLE_BYTES];
                float f[16], d0, d1, at, p[3];
                int e;
                record((const float (*)[3])corner[t], g->surface, made);
                memcpy(f, made, sizeof f);
                d0 = dot(f, start) + f[3];
                d1 = dot(f, end) + f[3];
                if ((d0 < 0) == (d1 < 0) || fabsf(d1 - d0) < 1e-6f)
                    continue;
                at = d0 / (d0 - d1);
                if (!(at < *limit))
                    continue;
                for (int k = 0; k < 3; k++)
                    p[k] = start[k] + delta[k] * at;
                for (e = 0; e < 3 && dot(f + 4 + 4 * e, p) + f[7 + 4 * e] <= 1e-4f; e++)
                    ;
                if (e < 3)
                    continue;
                *limit = at;
                memcpy(out, made, sizeof made);
                hit = 1;
            }
        }
    return hit;
}
