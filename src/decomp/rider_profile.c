/* Added riders as a profile's own rider. A PC addition, not game code; docs/rider-format.md, "A profile's rider".
 *
 * A new profile chooses its rider on page 0x2F (ID_CREATEPROFILE_PAGE, constructor 0x000362E0, init 0x0005D4D0), a small
 * Rider Select: a strip of 12, item i being rider 10 + i (the ten before are the pros), 12 widgets on a ring, and
 * +0x1AC, a pointer to the rider number chosen, which every part of the page reads as "item + 10". Riders 22 and 23 are
 * the two hidden ones and not offered; ours come after the 12, so here an added rider has the number two below its own.
 * That holds from the page's init to the step that names the profile (0x000BB150), which is given the real number.
 *
 * The profile keeps a rider number (+4 of the object at its +0x20) and saves it by name (mRiderType, looked up in the
 * name table that rider_ext.c makes longer): a name that is no more leaves rider 14, a new profile's. The list of
 * profiles is a header of the save with the bare number, read through 0x00012D10. */
#include <stdio.h>
#include <string.h>
#include "../render/host.h"
#define RECOMP_GENERATED_CODE
#include "recomp/gen/recomp_types.h"
#include "recomp/gen/recomp_funcs.h"
#include "guest.h"
#include "prizes.h"

#define ARG(n) MEM32(g_esp + 4u + 4u * (n))
#define BASE_COUNT 24u
#define FIRST 10u                       /* the rider of item 0 */
#define ITEMS 12u
#define HIDDEN 2u                       /* riders 22 and 23 */
#define SLOTS 10u                       /* profiles in a save */
#define DEFAULT_RIDER 14u
#define guest_object(a) ((a) > 0x10000u && (a) < 0x03F00000u)
#define SAVES 0x001D3EF0u               /* global: the save's list of profiles */

int Riders_Count(void);
int Riders_HasIcon(int extra);
const char *Riders_ExtraName(int extra);
uint32_t Riders_BaseNumber(int extra);
uint32_t Riders_Widget(uint32_t rider);
uint32_t Vehicles_GuestCall(void (*function)(void), uint32_t self, int count, const uint32_t *args);

static uint32_t extras(void)
{
    int n = Riders_Count() - (int)BASE_COUNT;
    return n > 0 ? (uint32_t)n : 0;
}

/* The rider of the profile in play. */
uint32_t Riders_OfProfile(void)
{
    uint32_t profile = MEM32(0x001D3F08u), own = guest_object(profile) ? MEM32(profile + 0x20u) : 0;

    return guest_object(own) ? MEM32(own + 4u) : ~0u;
}

/* The page's calls that pass how many riders it has. */
void Riders_ProfileCount(uint32_t from, uint32_t *count)
{
    switch (from) {
    case 0x0005D56Du:                   /* the strip */
    case 0x0005D6A3u: case 0x0005D6C1u: /* a rider's place on the ring, and its stand's */
    case 0x0005D6FCu: case 0x0005D8CDu: case 0x0005D938u:       /* the ring's angle */
        if (*count == ITEMS)
            *count += extras();
    }
}

/* Entry of 0x0005D4D0, the page's init: coming back from naming the profile, the number is a real one. */
void Riders_ProfilePage(void)
{
    uint32_t chosen = MEM32(g_ecx + 0x1ACu);

    if (guest_object(chosen) && MEM32(chosen) >= BASE_COUNT)
        MEM32(chosen) -= HIDDEN;
}

/* Entry of 0x000BB150 (slot, rider), the step after the page. */
void Riders_ProfileChosen(void)
{
    if (ARG(1) >= FIRST + ITEMS && ARG(1) < FIRST + ITEMS + extras())
        ARG(1) += HIDDEN;
}

/* The rectangle of a cell of the sheet of faces, eight to a row, from the first 12 items, which show cells 10 to 21. */
static void show_cell(uint32_t strip, uint32_t item, uint32_t cell)
{
    uint32_t items = MEM32(strip + 0xB8u), like, k;
    uint32_t to = MEM32(MEM32(items + item * 4u) + 0x70u);
    uint32_t row0 = MEM32(MEM32(items) + 0x70u), row1 = MEM32(MEM32(items + 8u * 4u) + 0x70u), from;

    for (like = 0; (like + FIRST) % 8u != cell % 8u; like++)
        ;
    from = MEM32(MEM32(items + like * 4u) + 0x70u);
    if (!to || !from || !row0 || !row1)
        return;
    for (k = 0x30u; k < 0x40u; k += 4u)
        MEMF(to + k) = MEMF(from + k)
                       + ((float)(cell / 8u) - (float)((like + FIRST) / 8u)) * (MEMF(row1 + k) - MEMF(row0 + k));
}

static void show_extras(uint32_t page)
{
    uint32_t strip = MEM32(page + 0x1A8u), layer = MEM32(page + 0x1A4u), n = extras(), i;

    for (i = 0; i < n; i++) {           /* what the page's init does for each of its 12 */
        uint32_t widget = Riders_Widget(BASE_COUNT + i), stand, place[2], base = Riders_BaseNumber((int)i);

        if (!widget)
            continue;
        place[0] = ITEMS + i;
        place[1] = ITEMS + n;
        Vehicles_GuestCall(sub_00038B90, widget, 2, place);
        Vehicles_GuestCall(sub_00037C50, layer, 1, &widget);
        stand = MEM32(widget + 0xF0u);
        Vehicles_GuestCall(sub_00038EA0, stand, 2, place);
        Vehicles_GuestCall(sub_00037C50, layer, 1, &stand);
        show_cell(strip, ITEMS + i, Riders_HasIcon((int)i) ? BASE_COUNT + i : base);
    }
}

/* The rider of the profile in `slot`, as the save's header has it. */
static uint32_t rider_in(uint32_t slot)
{
    uint32_t header = Vehicles_GuestCall(sub_0008AA10, MEM32(SAVES), 1, &slot), rider = (uint8_t)MEM8(header + 0x2Cu);
    return rider < (uint32_t)Riders_Count() ? rider : DEFAULT_RIDER;
}

/* 0x0005D3A0 (slot), once the page is made: riders that other profiles have cannot be chosen. */
void decomp_0005D3A0(void)
{
    uint32_t page = g_ecx, slot = ARG(0), strip = MEM32(page + 0x1A8u), n = MEM32(strip + 0xC4u), i, saved = g_esp, at[2];
    uint32_t taken = 0;

    MEM32(page + 0x1B0u) = slot;
    if (n > ITEMS)                      /* the strip was built with room for ours */
        show_extras(page);
    for (i = 0; i < SLOTS; i++) {
        if (i == slot || !Vehicles_GuestCall(sub_0008A9F0, MEM32(SAVES), 1, &i)
            || Vehicles_GuestCall(sub_0008B500, MEM32(SAVES), 1, &i))
            continue;                   /* its own, empty, or damaged */
        taken |= 1u << rider_in(i);
    }
    for (i = 0; i < n; i++) {
        uint32_t rider = i < ITEMS ? FIRST + i : BASE_COUNT + i - ITEMS, used = (taken >> rider) & 1u;

        if (rider >= BASE_COUNT && Prizes_Locked(PRIZE_RIDER, Riders_ExtraName((int)rider - (int)BASE_COUNT), NULL, 0))
            used = 1u;                  /* a challenge's prize, still to be won */

        g_esp -= 8u;                    /* the strip takes pointers to the item and to whether it is free */
        MEM32(g_esp) = i;
        MEM32(g_esp + 4u) = !used;
        at[0] = g_esp;
        at[1] = g_esp + 4u;
        Vehicles_GuestCall(sub_00057E60, strip, 2, at);
        g_esp = saved;
        if (Riders_Widget(rider))
            MEM32(Riders_Widget(rider) + 0xE8u) = used;
    }
    Vehicles_GuestCall(sub_00058270, strip, 0, NULL);           /* on to the next that is free */
    Vehicles_GuestCall(recomp_lookup(MEM32(MEM32(page) + 0x5Cu)), page, 0, NULL);
    if (n > ITEMS)
        fprintf(stderr, "[RIDERS] %u riders for a new profile\n", n);
    else if (extras())
        fprintf(stderr, "[RIDERS] the new profile's strip has no room for added riders\n");
    g_esp = saved + 8u;                 /* ret 4 */
}

/* 0x00012D10 (slot, out): a copy of a profile's header. A rider that is no more becomes a new profile's. */
void decomp_00012D10(void)
{
    uint32_t slot = ARG(0), out = ARG(1), header = Vehicles_GuestCall(sub_0008AA10, MEM32(SAVES), 1, &slot);

    Vehicles_GuestCall(sub_00012C60, out, 1, &header);
    if ((uint8_t)MEM8(out + 0x2Cu) >= (uint32_t)Riders_Count())
        MEM8(out + 0x2Cu) = DEFAULT_RIDER;
    g_esp += 12u;                       /* ret 8 */
}
