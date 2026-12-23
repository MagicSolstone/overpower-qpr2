/* boost_pads.c against made-up game memory: a quad driven over a pad as the game's step drives it. Built and run by
 * test_boost_pads.py: boost_pads_test <folder with boost.txt>. */
#include <math.h>
#include <stdio.h>
#include <string.h>
#include "recomp/gen/recomp_types.h"
#include "guest.h"
#include "boost_pads.h"

static uint32_t memory[0x200000 / 4];
ptrdiff_t g_xbox_mem_offset;
uint32_t g_ecx, g_esp;
static const char *files;
const char *CustomTracks_Files(void) { return files; }
static int failed;
#define CHECK(x) do { if (!(x)) { printf("line %d: %s\n", __LINE__, #x); failed = 1; } } while (0)

enum { RACE = 0x18000, LINK = 0x19000, CONTROLS = 0x1A000, STACK = 0x1C000, MASS = 300 };
#define QUAD(n) (0x40000u + (n) * 0x2000u)
#define SPEED(quad, k) GFLOAT((quad) + 0x1800 + 0x60 + 4 * (k))

static int boosted;                     /* did the game see the button in the last step */

static void new_quad(uint32_t quad, float x, float y, float z, float speed, float tank)
{
    memset((char *)memory + quad, 0, 0x2000);
    G32(quad + 0x48) = LINK; G32(LINK + 0x48) = RACE; G32(RACE + 0x254) = 2;
    G32(quad + 0x18) = quad + 0x1800;       /* the body, with the speed; the quad itself points along z */
    GFLOAT(quad + 0xA8) = 1;
    GFLOAT(quad + 0x54) = x; GFLOAT(quad + 0x58) = y; GFLOAT(quad + 0x5C) = z;
    SPEED(quad, 2) = speed;
    GFLOAT(quad + 0x4C + 0x110) = MASS;
    GFLOAT(quad + 0x1114) = tank;
}

/* One step along z, as the game does it: the forces move the body, a boost empties the tank. */
static void step(uint32_t quad, float dt, uint32_t pressed)
{
    int k;

    G32(CONTROLS + 0x2C) = pressed;
    g_esp = STACK; g_ecx = quad;
    G32(g_esp + 4) = CONTROLS; GFLOAT(g_esp + 8) = dt;
    CHECK(BoostPads_Enter(0x0001C150));
    boosted = G32(CONTROLS + 0x2C) && GFLOAT(quad + 0x1114) > 0;
    g_ecx = 0x12345678;                 /* the game's function keeps nothing in it */
    CHECK(BoostPads_Leave(0x0001C150));
    CHECK(G32(CONTROLS + 0x2C) == pressed);
    for (k = 0; k < 3; k++) {
        SPEED(quad, k) += GFLOAT(quad + 0x12C + 4 * k) / MASS * dt;
        GFLOAT(quad + 0x12C + 4 * k) = 0;
        GFLOAT(quad + 0x54 + 4 * k) += SPEED(quad, k) * dt;
    }
    if (boosted)
        GFLOAT(quad + 0x1114) = fmaxf(0, GFLOAT(quad + 0x1114) - 0.2f * dt);
}

/* Drives from 10 m before the middle pad; the speed won, and for how long the game boosted. */
static float drive(float x, float y, float speed, float tank, float dt, float *time)
{
    int i;

    new_quad(QUAD(0), x, y, -10, speed, tank);
    *time = 0;
    for (i = 0; i < 6 / dt; i++) {
        step(QUAD(0), dt, 0);
        *time += boosted ? dt : 0;
    }
    return SPEED(QUAD(0), 2) - speed;
}

int main(int argc, char **argv)
{
    float won, more, time, longer;
    int i;

    (void)argc;
    g_xbox_mem_offset = (ptrdiff_t)memory;
    CHECK(!BoostPads_Enter(0x000A1340) && !BoostPads_Leave(0x000A1340));
    files = NULL;
    won = drive(0, 0.5f, 15, 0.3f, 1 / 60.0f, &time);       /* the game's own tracks */
    CHECK(won == 0 && time == 0);
    files = argv[1];
    won = drive(0, 0.5f, 15, 0, 1 / 60.0f, &time);          /* with nothing in the tank */
    CHECK(won > 14 && won < 20);
    CHECK(time > 1.6f && time < 2.2f);
    CHECK(GFLOAT(QUAD(0) + 0x1114) == 0);
    more = drive(0, 0.5f, 15, 0.3f, 1 / 120.0f, &longer);   /* the same whatever the step, and the tank as it was */
    CHECK(fabsf(more - won) < 0.4f && fabsf(longer - time) < 0.05f);
    CHECK(fabsf(GFLOAT(QUAD(0) + 0x1114) - 0.3f) < 1e-5f);
    CHECK(drive(4, 0.5f, 15, 1, 1 / 60.0f, &time) == 0 && time == 0);       /* beside it, over it, under it */
    CHECK(drive(0, 3, 15, 1, 1 / 60.0f, &time) == 0);
    CHECK(drive(0, -2, 15, 1, 1 / 60.0f, &time) == 0);
    won = drive(0, 0.5f, 34, 1, 1 / 60.0f, &time);          /* there is a top speed */
    CHECK(won > 2 && won < 5 && drive(0, 0.5f, 45, 1, 1 / 60.0f, &time) == 0 && time > 1.5f);
    /* a turned, tilted pad at 100, 7, 0 going up x at 30 degrees; twice as strong */
    new_quad(QUAD(1), 100, 7.6f, 0, 0, 0.5f);
    SPEED(QUAD(1), 0) = 10; SPEED(QUAD(1), 1) = 5.77f;
    step(QUAD(1), 1 / 60.0f, 0);
    CHECK(boosted && SPEED(QUAD(1), 0) > 10.3f && SPEED(QUAD(1), 1) > 5.9f && SPEED(QUAD(1), 2) == 0);
    new_quad(QUAD(16), 102, 7.0f, 0, 10, 0.5f);             /* flat it would be over it; as tilted it is under */
    step(QUAD(16), 1 / 60.0f, 0);
    CHECK(!boosted);
    /* standing on it when the race starts: nothing before, then forwards */
    new_quad(QUAD(2), 0, 0.5f, 0, 0, 0);
    G32(RACE + 0x254) = 1;
    step(QUAD(2), 1 / 60.0f, 0);
    CHECK(!boosted && SPEED(QUAD(2), 2) == 0);
    G32(RACE + 0x254) = 2;
    step(QUAD(2), 1 / 60.0f, 0);
    CHECK(boosted && SPEED(QUAD(2), 2) > 0.1f);
    /* the rider presses too: their own tank pays; a trick pays in */
    new_quad(QUAD(3), 0, 0.5f, 0, 1, 0.5f);
    step(QUAD(3), 0.1f, 1); step(QUAD(3), 0.1f, 1);
    CHECK(fabsf(GFLOAT(QUAD(3) + 0x1114) - 0.46f) < 1e-5f);
    step(QUAD(3), 0.1f, 0);
    GFLOAT(QUAD(3) + 0x1114) += 0.25f;
    step(QUAD(3), 0.1f, 0);
    CHECK(GFLOAT(QUAD(3) + 0x1114) > 0.6f);
    /* twelve at once, each for itself */
    for (i = 0; i < 12; i++)
        new_quad(QUAD(4 + i), 0, 0.5f, i % 2 ? 0 : 500, 1, 0.2f);
    for (int n = 0; n < 5; n++)
        for (i = 0; i < 12; i++) {
            step(QUAD(4 + i), 1 / 60.0f, 0);
            CHECK(boosted == i % 2);
        }
    /* nonsense is let be */
    g_esp = STACK; G32(g_esp + 4) = 5; g_ecx = QUAD(0);
    CHECK(BoostPads_Enter(0x0001C150) && BoostPads_Leave(0x0001C150));
    g_ecx = 7;
    CHECK(BoostPads_Enter(0x0001C150) && BoostPads_Leave(0x0001C150));
    printf(failed ? "FAILED\n" : "boost pads right\n");
    return failed;
}
