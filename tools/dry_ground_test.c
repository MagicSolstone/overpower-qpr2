/* dry_ground.c against made-up game memory: a rider goes along a shore, into the water and is put back. Built and run by
 * test_dry_ground.py: dry_ground_test <folder with water.txt>. */
#include <math.h>
#include <stdio.h>
#include <string.h>
#include "recomp/gen/recomp_types.h"
#include "guest.h"
#include "dry_ground.h"

static uint32_t memory[0x200000 / 4];
ptrdiff_t g_xbox_mem_offset;
uint32_t g_ecx, g_esp;
static const char *files;
static int free_roam = 1, failed;
const char *CustomTracks_Files(void) { return files; }
int CustomTracks_FreeRoam(void) { return free_roam; }
static int tower;
int Challenges_PutBack(uint32_t rider, float at[3], float ahead[2])
{
    if (!tower || !rider)
        return 0;
    at[0] = 500; at[1] = 20; at[2] = 7;
    ahead[0] = 1; ahead[1] = 0;
    return 1;
}
#define CHECK(x) do { if (!(x)) { printf("line %d: %s\n", __LINE__, #x); failed = 1; } } while (0)

enum { QUAD = 0x40000, RIDER = 0x18000, WATCHER = 0x1A000, STACK = 0x1C000, PLACE = 0x1D000, AXES = 0x1D100 };

/* along x at 16 m/s: the ground falls away under the water (level 0) past x = 100 */
static void ride(float from, float to, int wheels)
{
    float x;

    for (x = from; x < to; x += 16 / 60.0f) {
        GFLOAT(QUAD + 0x54) = x; GFLOAT(QUAD + 0x58) = (x < 100 ? 2 : -2) + 0.5f; GFLOAT(QUAD + 0x5C) = 7;
        GFLOAT(QUAD + 0xA0) = 1;
        DryGround_Step(QUAD, 1 / 60.0f, wheels);
    }
}

static float back(void)
{
    g_ecx = WATCHER; g_esp = STACK;
    G32(STACK + 4) = PLACE; G32(STACK + 8) = AXES;
    CHECK(DryGround_Enter(0x000AC420));
    GFLOAT(PLACE) = -999;               /* the game's own answer */
    g_ecx = 0x12345678; g_esp = STACK + 12;
    CHECK(DryGround_Leave(0x000AC420));
    return GFLOAT(PLACE);
}

int main(int argc, char **argv)
{
    float first, second, x;
    int i;

    (void)argc;
    g_xbox_mem_offset = (ptrdiff_t)memory;
    files = argv[1];
    G32(QUAD + 0x48) = RIDER; G32(WATCHER) = RIDER;
    CHECK(back() == -999);              /* has not ridden yet */
    ride(0, 130, 15);
    first = back();
    CHECK(first > 60 && first < 99);    /* dry */
    CHECK(GFLOAT(PLACE + 4) > 2.5f && GFLOAT(PLACE + 4) < 3.5f && GFLOAT(PLACE + 8) == 7);
    CHECK(GFLOAT(AXES + 24) == 1 && GFLOAT(AXES + 32) == 0 && GFLOAT(AXES + 16) == 1 && GFLOAT(AXES + 8) == -1);
    ride(first, 130, 15);               /* straight in again */
    second = back();
    CHECK(second < first - 15);
    for (i = 0, x = second; i < 6; i++) {       /* and again, until only the start is left */
        ride(x, x + 1, 15);
        second = back();
        CHECK(second < x);
        x = second;
        if (second == -999)
            break;
    }
    CHECK(second == -999);
    ride(0, 130, 7);                    /* a wheel in the air all the way: no place to keep */
    CHECK(back() == -999);
    tower = 1;                          /* a tower's last checkpoint goes before all of it */
    CHECK(back() == 500 && GFLOAT(PLACE + 4) > 20 && GFLOAT(AXES + 24) == 1);
    tower = 0;
    ride(0, 90, 15);
    free_roam = 0;
    CHECK(back() == -999);              /* races are as they were */
    free_roam = 1;
    files = "elsewhere";                /* another map: nothing of this one's */
    CHECK(back() == -999);
    CHECK(!DryGround_Enter(0x0001C150) && !DryGround_Leave(0x0001C150));
    return failed;
}
