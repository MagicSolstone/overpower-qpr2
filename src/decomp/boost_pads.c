/* Boost pads: a quad that rides over one is boosted, player or computer rider, whatever is in its own boost tank.
 *
 * A pad is an object of the map like any other, a flat plate that is not solid; the game knows nothing of it. Where they
 * lie is in <files>\boost.txt beside the map (tools\water.py), one a line:
 *   x y z  its three axes (3 numbers each, as the game's objects have them)  half width  half length  power
 *
 * 1C150 is the quad's own step: it takes the controls (its first argument) and the length of the step (its second), for
 * every quad and every step. While a pad is at work the boost button is held for it there, so that the game does what
 * it does for a boost: the torque, the flame, the sound, the camera. The tank, which this empties a little later in the
 * frame (1A9F0), is filled up again at the next step, unless the rider pressed the button too. A quad's own boost is
 * weak at speed and does nothing in the air, so there is a push besides, the way the quad is going, for as long as
 * PUSH_TIME and up to a speed; it is a force, so the length of a step does not matter. */
#include <math.h>
#include <stdio.h>
#include <string.h>
#define RECOMP_GENERATED_CODE
#include "recomp/gen/recomp_types.h"
#include "guest.h"
#include "boost_pads.h"
#include "../render/custom_tracks.h"

#define QUAD_STEP   0x0001C150u
#define BOOST_TIME  1.6f        /* seconds of the game's boost, from leaving the pad */
#define PUSH_TIME   0.7f        /* of them with the push */
#define PUSH        15.0f       /* metres a second, each second, for a pad of power 1 */
#define PUSH_SPEED  38.0f       /* and not beyond this: 85 mph */
#define QUADS       16

typedef struct { float at[3], axis[9], half_a, half_b, power; } Pad;

static Pad s_pads[PADS_MOST];
static int s_count;
static char s_map[1024];
static struct { uint32_t quad; float left, power, tank; int owed; } s_quads[QUADS];    /* owed: tank is what it must have again */
/* what the step in hand had */
static uint32_t s_quad, s_controls, s_pressed;
static int s_place;
static float s_tank;

static int guest_object(uint32_t at)
{
    return at >= 0x10000u && at < 0x03F00000u;
}

static void follow_map(void)
{
    const char *files = CustomTracks_Files();
    char path[1100], line[512];
    FILE *f;

    if (!files)
        files = "";
    if (!strcmp(files, s_map))
        return;
    snprintf(s_map, sizeof s_map, "%s", files);
    memset(s_quads, 0, sizeof s_quads);
    s_count = 0;
    if (!*files)
        return;
    snprintf(path, sizeof path, "%s/boost.txt", files);
    f = fopen(path, "rb");
    if (!f)
        return;
    while (s_count < PADS_MOST && fgets(line, sizeof line, f)) {
        Pad *p = &s_pads[s_count];
        float *v = p->at;
        int i, read = 0, n, ok = 1;
        const char *at = line;

        for (i = 0; i < 15 && sscanf(at, "%f%n", &v[i], &n) == 1; i++, read++, at += n)
            ok &= isfinite(v[i]) != 0;
        if (read == 15 && ok && p->half_a > 0 && p->half_b > 0 && p->power > 0 && p->power <= 4)
            s_count++;
    }
    fclose(f);
    if (s_count)
        fprintf(stderr, "[BOOST] %d pads on this map\n", s_count);
}

/* The power of the pad the point is over, or 0. A quad's middle is some half a metre over the ground. */
static float over_pad(const float at[3])
{
    int i, k, n;

    for (i = 0; i < s_count; i++) {
        const Pad *p = &s_pads[i];
        float off[3] = { 0, 0, 0 };

        for (k = 0; k < 3; k++)
            for (n = 0; n < 3; n++)
                off[k] += (at[n] - p->at[n]) * p->axis[3 * k + n];
        if (fabsf(off[0]) <= p->half_a + 0.4f && fabsf(off[2]) <= p->half_b + 0.4f && off[1] > -0.5f && off[1] < 1.6f)
            return p->power;
    }
    return 0;
}

/* Which of ours is this quad's; one that has nothing left makes room for another. */
static int place_of(uint32_t quad)
{
    int i, spare = -1;

    for (i = 0; i < QUADS; i++) {
        if (s_quads[i].quad == quad)
            return i;
        if (spare < 0 && s_quads[i].left <= 0 && !s_quads[i].owed)
            spare = i;
    }
    return spare;
}

int BoostPads_Enter(uint32_t va)
{
    uint32_t quad = g_ecx, controls, race, moving;
    float at[3], speed = 0, way[3], step, power;
    int i, k;

    if (va != QUAD_STEP)
        return 0;
    s_quad = 0;
    follow_map();
    if (!s_count || !guest_object(quad))
        return 1;
    controls = G32(g_esp + 4);
    step = GFLOAT(g_esp + 8);
    /* only while the race runs, as the game has it for its own boost */
    race = G32(quad + 0x48);
    race = guest_object(race) ? G32(race + 0x48) : 0;
    if (!guest_object(controls) || !(step > 0 && step < 0.5f) || !guest_object(race) || G32(race + 0x254) != 2)
        return 1;
    for (k = 0; k < 3; k++)
        at[k] = GFLOAT(quad + 0x54 + 4 * k);
    i = place_of(quad);
    if (i < 0)
        return 1;
    if (s_quads[i].quad == quad && s_quads[i].owed) {
        s_quads[i].owed = 0;
        if (GFLOAT(quad + 0x1114) < s_quads[i].tank)        /* more: a trick has paid in */
            GFLOAT(quad + 0x1114) = s_quads[i].tank;
    }
    power = over_pad(at);
    if (power > 0) {
        if (s_quads[i].quad != quad)
            s_quads[i].owed = 0;
        s_quads[i].quad = quad;
        s_quads[i].left = BOOST_TIME;
        s_quads[i].power = power;
    }
    if (s_quads[i].quad != quad || !(s_quads[i].left > 0))
        return 1;
    s_quads[i].left -= step;
    power = s_quads[i].power;

    s_quad = quad;
    s_place = i;
    s_controls = controls;
    s_pressed = G32(controls + 0x2C);
    s_tank = GFLOAT(quad + 0x1114);
    G32(controls + 0x2C) = 1;
    if (!(s_tank > 0.5f))
        GFLOAT(quad + 0x1114) = 0.5f;           /* the game boosts from a tank that holds something */

    /* its body at +18 has the speed it goes at, in metres a second; +A0 is only the way it points, 1 long. (Until 1.0.16
     * the two were taken for each other: the push then grew with the speed and had no end, and threw quads off the map.) */
    moving = G32(quad + 0x18);
    if (!guest_object(moving))
        return 1;
    for (k = 0; k < 3; k++) {
        way[k] = GFLOAT(moving + 0x60 + 4 * k);
        speed += way[k] * way[k];
    }
    speed = sqrtf(speed);
    if (s_quads[i].left > BOOST_TIME - PUSH_TIME && speed < PUSH_SPEED * (0.7f + 0.3f * power) && G32(quad + 0x4C + 0x1E8) != 2) {
        if (speed < 3) {                        /* hardly moving: the way it points */
            for (k = 0; k < 3; k++)
                way[k] = GFLOAT(quad + 0xA0 + 4 * k);
            speed = 1;
        }
        for (k = 0; k < 3; k++)                 /* the body's sum of forces; its mass is at +110 */
            GFLOAT(quad + 0x4C + 0xE0 + 4 * k) += way[k] / speed * PUSH * power * GFLOAT(quad + 0x4C + 0x110);
    }
    return 1;
}

int BoostPads_Leave(uint32_t va)
{
    if (va != QUAD_STEP)
        return 0;
    if (s_quad) {
        GFLOAT(s_quad + 0x1114) = s_tank;
        s_quads[s_place].tank = s_tank;
        s_quads[s_place].owed = !s_pressed;
        G32(s_controls + 0x2C) = s_pressed;
        s_quad = 0;
    }
    return 1;
}
