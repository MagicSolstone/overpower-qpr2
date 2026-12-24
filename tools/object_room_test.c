/* object_room.c against made-up game memory. Built and run by test_object_room.py. */
#include <math.h>
#include <stdio.h>
#include <string.h>
#include "recomp/gen/recomp_types.h"
#include "guest.h"
#include "object_room.h"

static uint32_t memory[0x200000 / 4];       /* the game's first 2 MB */
ptrdiff_t g_xbox_mem_offset;
uint32_t g_ecx, g_esp;
static int failed;
static uint32_t heap = 48u << 20;
static const char *playing = "a map";
static uint32_t held;
uint32_t xbox_HeapHeld(uint32_t least) { return held >= least ? held : 0; }
uint32_t xbox_HeapRoom(uint32_t *largest) { if (largest) *largest = heap; return heap; }
const char *CustomTracks_Files(void) { return playing; }
#define CHECK(x) do { if (!(x)) { printf("line %d: %s\n", __LINE__, #x); failed = 1; } } while (0)

/* A call with these arguments, `from` being where it returns to; then argument n as the game would read it. */
static uint32_t call(uint32_t va, uint32_t from, uint32_t a, uint32_t b, uint32_t c, int n)
{
    uint32_t seen;
    g_esp = 0x20000;
    G32(g_esp) = from; G32(g_esp + 4) = a; G32(g_esp + 8) = b; G32(g_esp + 12) = c; G32(g_esp + 16) = 77;
    CHECK(ObjectRoom_Enter(va));
    seen = G32(g_esp + 4 * n);
    CHECK(G32(g_esp) == from && G32(g_esp + 16) == 77 && g_esp == 0x20000);
    CHECK(ObjectRoom_Leave(va));
    return seen;
}

/* An object of a model with `count` triangles is made solid; how many the game then sees. */
static uint32_t solid(uint32_t object, uint32_t model, uint32_t count)
{
    uint32_t seen;
    G32(object + 0x54) = model;
    G32(model + 0x90) = count;
    g_ecx = object;
    CHECK(ObjectRoom_Enter(0x000F9FF0));
    seen = G32(model + 0x90);
    CHECK(ObjectRoom_Leave(0x000F9FF0));
    CHECK(G32(model + 0x90) == count);      /* the next object of this model must find it */
    return seen;
}

/* Where the grid is asked about for this place: a grid of 10 x 5 squares of 30 m from -150, -75. */
static void square_at(float x, float z, float want_x, float want_z)
{
    uint32_t grid = 0x30000, place = 0x31000;
    volatile float *at;

    GFLOAT(grid + 0x20) = -150; GFLOAT(grid + 0x28) = -75;
    GFLOAT(grid + 0x48) = 300; GFLOAT(grid + 0x4C) = 150;
    GFLOAT(grid + 0x50) = GFLOAT(grid + 0x54) = 30;
    GFLOAT(place) = x; GFLOAT(place + 4) = 7; GFLOAT(place + 8) = z;
    g_esp = 0x20000; g_ecx = grid;
    G32(g_esp) = 0x718B9; G32(g_esp + 4) = place; G32(g_esp + 8) = 1;
    CHECK(ObjectRoom_Enter(0x00071670));
    at = &GFLOAT(G32(g_esp + 4));
    CHECK(at[0] == want_x && at[1] == 7 && at[2] == want_z);
    CHECK(G32(g_esp + 8) == 1 && (GFLOAT(place) == x || x != x) && GFLOAT(place + 8) == z);     /* the thing itself stays where it is */
    CHECK(ObjectRoom_Leave(0x00071670));
}

int main(void)
{
    unsigned i, made = 0;

    g_xbox_mem_offset = (ptrdiff_t)memory;
    /* the list of what is drawn, not the other lists the same function makes; never smaller */
    CHECK(call(0x000EEC10, 0x0001588F, 1000, 5, 6, 1) == DRAWN_ROOM);
    CHECK(call(0x000EEC10, 0x000FC521, 64, 5, 6, 1) == 64);
    CHECK(call(0x000EEC10, 0x0001588F, 9000, 5, 6, 1) == 9000);
    CHECK(call(0x00071530, 0x000A0FB3, 1, 2, 0x400, 3) == GRID_ROOM);
    CHECK(call(0x00071530, 0x000A0FB3, 1, 2, 9000, 3) == 9000);
    CHECK(GRID_ROOM > DRAWN_ROOM);          /* the one that does not look must not be the first to run out */

    square_at(20, -30, 20, -30);
    square_at(149, 74, 149, 74);
    square_at(4000, 0, 135, 0);             /* outside: the nearest square at the edge */
    square_at(-150, -1e9f, -135, -60);
    square_at(674104, 235035, 135, 60);
    square_at(nanf(""), 0, -135, 0);

    for (int map = 0; map < 2; map++) {     /* counted anew for each map */
        CHECK(ObjectRoom_Enter(0x00031480));
        for (i = made = 0; i < 40; i++)
            made += solid(0x30000, 0x40000, SOLID_ROOM / 20) != 0;
        CHECK(made == 20);
        CHECK(solid(0x30000, 0x40000, 0) == 0);
        CHECK(solid(0x30000, 0x40000, 0xFFFFFFF0u) == 0);
        CHECK(ObjectRoom_Leave(0x00031480));
    }
    CHECK(ObjectRoom_Enter(0x00031480));
    CHECK(solid(0x30000, 0x40000, SOLID_ROOM - 5) != 0);
    CHECK(solid(0x30000, 0x50000, 6) == 0);
    CHECK(solid(0x30000, 0x50000, 5) == 5); /* a small one after it still fits */
    /* what the game needs after them stays, on your own maps */
    CHECK(ObjectRoom_Enter(0x00031480));
    heap = LEFT_FOR_THE_GAME + 4000 * 116;
    CHECK(solid(0x30000, 0x40000, 4001) == 0);
    CHECK(solid(0x30000, 0x40000, 4000) == 4000);
    /* a later map: the game holds the riders' block already, so less must stay free */
    held = 16u << 20;
    heap = LEFT_LATER + 4000 * 116;
    CHECK(ObjectRoom_Enter(0x00031480));
    CHECK(solid(0x30000, 0x40000, 4001) == 0);
    CHECK(solid(0x30000, 0x40000, 4000) == 4000);
    held = 0;
    CHECK(ObjectRoom_Enter(0x00031480));
    heap = 16u << 20;
    CHECK(solid(0x30000, 0x40000, 1) == 0);
    playing = NULL;
    CHECK(solid(0x30000, 0x40000, 1) == 1);
    CHECK(LEFT_FOR_THE_GAME > (16u << 20));
    g_ecx = 0;
    CHECK(ObjectRoom_Enter(0x000F9FF0) && ObjectRoom_Leave(0x000F9FF0));
    CHECK(!ObjectRoom_Enter(0x0007EC80) && !ObjectRoom_Leave(0x0007EC80));
    return failed;
}
