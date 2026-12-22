/* See water.h. */
#include <math.h>
#include <stdio.h>
#include <string.h>
#include "water.h"

int Water_Open(Water *w, const char *path)
{
    char line[512];
    FILE *f;

    memset(w, 0, sizeof *w);
    f = fopen(path, "rb");
    if (!f)
        return 0;
    while (w->count < WATER_MOST && fgets(line, sizeof line, f)) {
        WaterSheet s;
        float *v = &s.x, length;
        int i, ok = 1;

        if (sscanf(line, "%f %f %f %f %f %f %f %f %f %f %f", v, v + 1, v + 2, v + 3, v + 4, v + 5, v + 6, v + 7, v + 8,
                   v + 9, v + 10) != 11)
            continue;
        for (i = 0; i < 11; i++)
            ok &= isfinite(v[i]) != 0;
        length = hypotf(s.ax, s.az);
        if (!ok || !(length > 0.5f && length < 2) || !(s.half_a > 0) || !(s.half_b > 0))
            continue;
        s.ax /= length;
        s.az /= length;
        w->sheet[w->count++] = s;
    }
    fclose(f);
    return w->count;
}

int Water_Covers(const Water *w, float x, float y, float z)
{
    int i;

    for (i = 0; i < w->count; i++) {
        const WaterSheet *s = &w->sheet[i];
        float dx = x - s->x, dz = z - s->z;

        if (y < s->y - 0.1f && fabsf(dx * s->ax + dz * s->az) <= s->half_a && fabsf(dz * s->ax - dx * s->az) <= s->half_b)
            return 1;
    }
    return 0;
}
