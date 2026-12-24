/* How many objects a map may have.
 *
 * The game keeps everything it draws (objects, gates, quads, riders) in one list, made as it starts with room for
 * 1000; what comes after that is never drawn, and nothing says so. Everything placed is also in the world's grid of
 * squares, which has 1024 places and does not look whether one is left: past them it writes over other memory. Both
 * sizes are arguments, so both are made larger here on the way in (traces.def wraps the functions).
 *
 * What then runs out is memory. Each object with a solid shape gets a copy of all its triangles, turned and moved to
 * where it stands: 92 bytes each, and some 20 more for finding them. The game has 48 MB for everything and does not look
 * whether it got what it asked for. So the copies are counted, and past SOLID_ROOM, or once they would take what it needs
 * later (LEFT_FOR_THE_GAME: tests 11 to 15 did not look at that), an object is made without: it is drawn, and you drive
 * through it. The Studio warns before that. */
#include <stdio.h>
#define RECOMP_GENERATED_CODE
#include "recomp/gen/recomp_types.h"
#include "guest.h"
#include "object_room.h"
#include "../render/custom_tracks.h"

#define DRAWN_LIST 0x001D3EA4u              /* where the game keeps the list */
#define FROM_BOOT  0x0001588Fu              /* the call that makes it; other lists are made by the same function */

uint32_t xbox_HeapRoom(uint32_t *largest);  /* patches\xboxrecomp-heap-room.patch: free in all, and in one piece */
uint32_t xbox_HeapHeld(uint32_t least);     /* in use, in pieces of at least this size */

#define TRIANGLE_BYTES 116u                 /* of a copy, with what finds it */

static uint32_t s_solid, s_left_out;        /* on this map */
static uint32_t s_keep = LEFT_FOR_THE_GAME; /* what must stay free on it, in one piece */
static uint32_t s_model, s_count;           /* the model whose count is hidden for the moment */

static int guest_object(uint32_t at)
{
    return at >= 0x10000u && at < 0x03F00000u;
}

/* Which square of the grid is this place in? The game answers none for a place outside the map, and then forgets the
 * thing without taking it out of the square it was in. That square's list later leads back into itself and the race step
 * never ends: the game froze when a vehicle left the map, or when an object stood outside it. A place outside gets the
 * square at the edge nearest to it instead. Only the grid's own functions ask (0x00071880, 0x00071900). */
static void keep_on_the_grid(uint32_t grid, volatile uint32_t *place)
{
    uint32_t copy = g_esp - 0x400;          /* under the stack, deeper than this function goes */
    float x, z, wide, deep, in;

    if (!guest_object(grid) || !guest_object(*place))
        return;
    x = GFLOAT(*place) - GFLOAT(grid + 0x20);
    z = GFLOAT(*place + 8) - GFLOAT(grid + 0x28);
    wide = GFLOAT(grid + 0x48);
    deep = GFLOAT(grid + 0x4C);
    if (x > 0 && x < wide && z > 0 && z < deep)
        return;
    in = GFLOAT(grid + 0x50) / 2;           /* half a square in from the edge; what is no number goes to the first */
    x = x < wide - in ? (x > in ? x : in) : x > in ? wide - in : in;
    in = GFLOAT(grid + 0x54) / 2;
    z = z < deep - in ? (z > in ? z : in) : z > in ? deep - in : in;
    GFLOAT(copy) = x + GFLOAT(grid + 0x20);
    GFLOAT(copy + 4) = GFLOAT(*place + 4);
    GFLOAT(copy + 8) = z + GFLOAT(grid + 0x28);
    *place = copy;
}

int ObjectRoom_Enter(uint32_t va)
{
    switch (va) {
    case 0x00071670u:                       /* Grid::SquareAt(place, make) */
        keep_on_the_grid(g_ecx, &G32(g_esp + 4));
        return 1;
    case 0x000EEC10u:                       /* DrawList(room) */
        if (G32(g_esp) == FROM_BOOT && G32(g_esp + 4) < DRAWN_ROOM)
            G32(g_esp + 4) = DRAWN_ROOM;
        return 1;
    case 0x00071530u:                       /* Grid(square, smallest, places, collision) */
        if (G32(g_esp + 12) < GRID_ROOM)
            G32(g_esp + 12) = GRID_ROOM;
        return 1;
    case 0x00031480u:                       /* a map's objects are made, all in this one call */
        s_solid = s_left_out = 0;
        s_keep = xbox_HeapHeld(RIDERS_BLOCK) ? LEFT_LATER : LEFT_FOR_THE_GAME;
        return 1;
    case 0x000F9FF0u: {                     /* one object's solid shape, from its model's */
        uint32_t model = guest_object(g_ecx) ? G32(g_ecx + 0x54) : 0;
        uint32_t count = guest_object(model) ? G32(model + 0x90) : 0, largest = 0;

        s_model = 0;
        if (!count)
            return 1;
        if (count <= SOLID_ROOM - s_solid && CustomTracks_Files())
            xbox_HeapRoom(&largest);
        else
            largest = ~0u;                  /* the game's own maps are as they were made to be */
        if (count > SOLID_ROOM - s_solid || largest < s_keep + count * TRIANGLE_BYTES) {
            s_left_out++;
            s_model = model;
            s_count = count;
            G32(model + 0x90) = 0;
        } else
            s_solid += count;
        return 1;
    }
    }
    return 0;
}

int ObjectRoom_Leave(uint32_t va)
{
    switch (va) {
    case 0x000F9FF0u:
        if (s_model)
            G32(s_model + 0x90) = s_count;
        s_model = 0;
        return 1;
    case 0x00031480u: {
        uint32_t list = G32(DRAWN_LIST), largest = 0, room = xbox_HeapRoom(&largest);

        fprintf(stderr, "[WORLD] %u things to draw once the map's objects are made (room for %u), %u solid triangles "
                "(room for %u)\n", guest_object(list) ? G32(list + 0x18) : 0, DRAWN_ROOM, s_solid, SOLID_ROOM);
        fprintf(stderr, "[WORLD] the game's memory: %.1f MB free, %.1f in one piece, %.1f held for riders\n", room / 1048576.0,
                largest / 1048576.0, xbox_HeapHeld(RIDERS_BLOCK) / 1048576.0);
        if (s_left_out)
            fprintf(stderr, "[WORLD] too many solid triangles on this map: %u objects can be driven through\n", s_left_out);
        return 1;
    }
    case 0x000EEC10u:
    case 0x00071530u:
    case 0x00071670u:
        return 1;
    }
    return 0;
}
