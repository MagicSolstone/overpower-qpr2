/* The Rider Select page for more than 24 riders. A PC addition, not game code.
 * See docs/rider-format.md for what the page is made of; rider_ext.c holds the list of
 * copies and the rider manager.
 *
 * The page is page number 2 (and 5, 9, 0x18, 0x1F, 0x21, 0x24, 0x29), the class made by
 * 0x0005FAF0 (object size 0x66C), whose init is 0x0005F310. It builds
 *   - 24 rider widgets (a 3D rider each, global table 0x001D8538, made by 0x00064A70
 *     through 0x00039070 -> 0x00038F70, which loads "Frontend/Characters/<model>.rom" for
 *     the model name in the rider's record) placed on a ring with 0x00038B90 / 0x00038EA0
 *     (index, 24), and the angle of the shown one with 0x00038B20 (index, flag, 24);
 *   - a carousel (the strip of mug pictures, builder 0x00057B40, sheet FrontEnd\RiderMugs)
 *     of 24 items, one 0x00057E60 call each with the rider's unlock flag.
 * The page's own array of the 24 widgets (page+0x1DC) is read in two places only, both
 * in the loops this file does again for riders 24.. .
 *
 * What changes for N riders, no code of the game rewritten except the widget table's builder:
 *   - 0x00064A70 is written here so the table gets N widgets (0..23 in the game's own
 *     table, 24.. in s_widgets) and the entry hook of 0x00065030 frees the rest;
 *   - every call of the ring functions that passes the game's 24 gets N (entry hooks);
 *   - the carousel is told N items (entry hook of 0x00057B40 from 0x0005F883);
 *   - the trick book reads the widget table by the chosen rider's number, in 0x00039300 (its
 *     figure) and 0x00062180; around those two calls an added rider's widget takes its base
 *     rider's place in the table and the number says so (Riders_BorrowSlot),
 *   - the page's 24-iteration loops cannot run longer, so the entry hook of the allocator
 *     at the call that follows them (return address 0x0005F938) does what the loops would
 *     have done for riders 24.. : the same widget calls and the same carousel call. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "../render/host.h"
#define RECOMP_GENERATED_CODE
#include "recomp/gen/recomp_types.h"
#include "recomp/gen/recomp_funcs.h"
#include "guest.h"
#include "prizes.h"

#define ARG(n) MEM32(g_esp + 4u + 4u * (n))
#define BASE_COUNT 24
#define MAX_RIDERS 32                   /* the profile's unlock mask is 32 bits */
#define TABLE 0x001D8538u               /* the 24 rider widgets */
#define RIDER_MANAGER 0x001DA114u       /* global: the object made by 0x000A41D0 */
#define RIDER_RECORD 0x60u
#define BACK_FROM_COUNT 0x0005F888u     /* the page's call of the carousel builder returns here */

int Riders_Count(void);
uint32_t Riders_BaseNumber(int extra);
int Riders_HasIcon(int extra);
const char *Riders_ExtraName(int extra);
void Riders_ProfileCount(uint32_t from, uint32_t *count);       /* rider_profile.c */
uint32_t Riders_OfProfile(void);
uint32_t Vehicles_GuestCall(void (*function)(void), uint32_t self, int count, const uint32_t *args);

static uint32_t s_widgets[MAX_RIDERS];  /* the rider widgets of riders 24.. */

static int debug_on(void)
{
    static int on = -1;
    if (on < 0)
        on = getenv("QPR2_RIDERS_DEBUG") != NULL;
    return on;
}

static uint32_t gcall(void (*fn)(void), uint32_t self, int count, const uint32_t *args)
{
    return Vehicles_GuestCall(fn, self, count, args);
}

static uint32_t rider_count(void)
{
    int n = Riders_Count();
    return (uint32_t)(n > MAX_RIDERS ? MAX_RIDERS : n);
}

/* A call through a guest object's vtable. */
static uint32_t gvirtual(uint32_t object, uint32_t slot, uint32_t arg)
{
    return gcall(recomp_lookup(MEM32(MEM32(object) + slot)), object, 1, &arg);
}

/* Is rider `index` unlocked? The test is a method of the profile's unlock object
 * (profile global 0x001D3F08, +0x18; its mask is at +0x18): a copy follows its base rider
 * (the same rule as decomp_00013900 in rider_ext.c), but the profile's own rider is always
 * open: a new profile may choose any added rider (rider_profile.c). */
static uint32_t rider_open(uint32_t index)
{
    uint32_t unlocks = MEM32(MEM32(0x001D3F08u) + 0x18u);
    if (index >= BASE_COUNT && index == Riders_OfProfile())
        return 1u;
    if (index >= BASE_COUNT && Prizes_Locked(PRIZE_RIDER, Riders_ExtraName((int)index - BASE_COUNT), NULL, 0))
        return 0u;
    if (index >= BASE_COUNT)
        index = Riders_BaseNumber((int)index - BASE_COUNT);
    return (MEM32(unlocks + 0x18u) >> index) & 1u;
}

uint32_t Riders_Widget(uint32_t rider)
{
    return rider < BASE_COUNT ? MEM32(TABLE + rider * 4u) : rider < MAX_RIDERS ? s_widgets[rider] : 0;
}

/* Under a locked rider the page says how he is unlocked, line 0x279 of the game's text table or 0x27A (0x0005EC8E, after the
 * call this hook is on). For a prize those two lines say where it is to be won, for as long as that rider is shown. */
#define TEXT_TABLE 0x001DB454u
void Riders_LockedText(uint32_t page)
{
    static uint32_t were[2], text, array;
    uint32_t table = MEM32(MEM32(TEXT_TABLE) + 4u) + 0x279u * 4u, rider = MEM32(MEM32(page + 0x140u) + 0x40u), size = 128;
    char why[100];

    if (array == table && MEM32(table) == text && text) {
        MEM32(table) = were[0];
        MEM32(table + 4u) = were[1];
    }
    if (rider < BASE_COUNT || rider >= rider_count() || rider_open(rider)
        || !Prizes_Locked(PRIZE_RIDER, Riders_ExtraName((int)rider - BASE_COUNT), why, sizeof why))
        return;
    if (!text && !(text = gcall(sub_0012B267, 0, 1, &size)))
        return;
    snprintf((char *)XBOX_PTR(text), size, "WIN %s", why);
    array = table;
    were[0] = MEM32(table);
    were[1] = MEM32(table + 4u);
    MEM32(table) = MEM32(table + 4u) = text;
}

/* The text at a guest address when it looks like a name, else NULL (for the log). */
static const char *guest_text(uint32_t address)
{
    const char *p;
    uint32_t k;
    if (address < 0x10000u || address > 0x03F00000u)
        return NULL;
    p = (const char *)XBOX_PTR(address);
    for (k = 0; k < 40; k++) {
        if (!p[k])
            return k >= 2 ? p : NULL;
        if ((unsigned char)p[k] < 32 || (unsigned char)p[k] > 126)
            return NULL;
    }
    return NULL;
}

/* Entry hook of 0x0005F310: the rider select page's init (page = ecx). With
 * QPR2_RIDERS_DEBUG set: the page, the manager and each rider's number, model name and
 * availability, which is how the layout in docs/rider-format.md was found. */
void Riders_PageInit(void)
{
    uint32_t page = g_ecx, manager = MEM32(RIDER_MANAGER), i, n = rider_count();
    if (!debug_on())
        return;
    fprintf(stderr, "[RIDERS] rider select page %08X (called from %08X), shared data %08X, %u riders\n", page,
            MEM32(g_esp), MEM32(page + 0x140u), n);
    for (i = 0; manager && i < n; i++) {
        uint32_t record = manager + 4u + i * RIDER_RECORD;
        const char *model = guest_text(MEM32(record + 8u));
        fprintf(stderr, "[RIDERS]   rider %u: model %s, availability %u, skill %u, number in record %u\n", i,
                model ? model : "?", MEM32(record + 4u), MEM32(record + 0x18u), MEM32(record + 0x48u));
    }
}

/* 0x00064A70: the rider widgets (what the game does for 24, for N). */
void decomp_00064A70(void)
{
    uint32_t group = 0x001B2358u, resources = MEM32(0x001DE460) + 0x20u, i, n = rider_count();
    gcall(sub_000EA080, resources, 1, &group);
    for (i = 0; i < n; i++) {
        uint32_t size = 0xF4, widget = gcall(sub_0012B267, 0, 1, &size);
        if (widget) {
            gcall(sub_000FA160, widget + 4u, 0, NULL);
            MEM32(widget + 0xC4u) = 0;
            MEM32(widget) = 0x001B22A0u;
            gcall(sub_00039070, widget, 1, &i);
        }
        if (i < BASE_COUNT)
            MEM32(TABLE + i * 4u) = widget;
        else
            s_widgets[i] = widget;
    }
    gcall(sub_000EA110, resources, 1, &group);
    if (n != BASE_COUNT)
        fprintf(stderr, "[RIDERS] %u rider widgets made\n", n);
    g_eax = 1;
    g_esp += 4u;
}

/* 0x00039300 (the trick book's figure: the number at this+0xDC) and 0x00062180 (the number
 * at [this+0x140]+0x40) take TABLE[number], which ends at 24: an added rider's number read
 * what followed the table, and the trick book never left its loading picture. Both are in
 * traces.def, so the lifter wraps them and calls these before and after. */
static uint32_t s_lent_field, s_lent_number, s_lent_slot, s_lent_widget;

void Riders_BorrowSlot(uint32_t va)
{
    uint32_t field, number;
    switch (va) {
    case 0x00039300u: field = g_ecx + 0xDCu; break;
    case 0x00062180u: field = MEM32(g_ecx + 0x140u) + 0x40u; break;
    case 0x0005A9C0u: field = g_ecx + 0x148u; break;    /* naming a new profile */
    case 0x0003B3F0u: field = g_ecx + 0x94u; break;     /* the rider progress page */
    default: return;
    }
    number = MEM32(field);
    if (number < BASE_COUNT || number >= MAX_RIDERS || !s_widgets[number])
        return;
    s_lent_field = field;
    s_lent_number = number;
    s_lent_slot = Riders_BaseNumber((int)number - BASE_COUNT);
    s_lent_widget = MEM32(TABLE + s_lent_slot * 4u);
    MEM32(TABLE + s_lent_slot * 4u) = s_widgets[number];
    MEM32(field) = s_lent_slot;
}

void Riders_ReturnSlot(uint32_t va)
{
    if (!s_lent_field || (va != 0x00039300u && va != 0x00062180u && va != 0x0005A9C0u && va != 0x0003B3F0u))
        return;
    MEM32(TABLE + s_lent_slot * 4u) = s_lent_widget;
    MEM32(s_lent_field) = s_lent_number;
    s_lent_field = 0;
}

/* Called from the entry hook of 0x00065030, which frees the 24 in the table: free the rest. */
void Riders_FreeWidgets(void)
{
    uint32_t i;
    for (i = BASE_COUNT; i < MAX_RIDERS; i++) {
        if (s_widgets[i]) {
            uint32_t flag = 1;
            gcall(recomp_lookup(MEM32(MEM32(s_widgets[i]))), s_widgets[i], 1, &flag);
            s_widgets[i] = 0;
        }
    }
}

/* Entry hooks of 0x00038B20 (the angle of the shown rider: index, flag, count), 0x00038B90
 * and 0x00038EA0 (a widget's place on the ring: index, count): every caller that passes
 * the game's 24 gets the real count. */
void Riders_RingAngle(void)
{
    Riders_ProfileCount(MEM32(g_esp), &ARG(2));
    if (ARG(2) == BASE_COUNT)
        ARG(2) = rider_count();
}

void Riders_RingPlace(void)
{
    Riders_ProfileCount(MEM32(g_esp), &ARG(1));
    if (ARG(1) == BASE_COUNT)
        ARG(1) = rider_count();
}

/* Entry hook of 0x00057B40 (the carousel's builder; its second argument points at the
 * item count): the Rider Select page's call builds for every rider. */
void Riders_CarouselCount(void)
{
    if (MEM32(g_esp) == BACK_FROM_COUNT)
        MEM32(MEM32(g_esp + 8u)) = rider_count();
    Riders_ProfileCount(MEM32(g_esp), &MEM32(MEM32(g_esp + 8u)));
}

/* Called from the allocator's entry hook at the Rider Select page's constructor, just
 * after its two loops over 24 riders (the call returns to 0x0005F938; the page is g_esi,
 * its widget layer page+0x23C, its carousel page+0x240): the same steps for riders 24.. . */
void Riders_SelectExtras(void)
{
    uint32_t page = g_esi, layer = MEM32(page + 0x23Cu), carousel = MEM32(page + 0x240u);
    uint32_t n = rider_count(), i, saved_esp = g_esp;
    for (i = BASE_COUNT; i < n; i++) {      /* what 0x0005DAA0 does for each rider */
        uint32_t widget = s_widgets[i], child, args[2];
        if (!widget)
            continue;
        args[0] = i;
        args[1] = n;
        gcall(sub_00038B90, widget, 2, args);
        gvirtual(widget, 4, 0x3F800000u);
        gcall(sub_00037C50, layer, 1, &widget);
        child = MEM32(widget + 0xF0u);
        gcall(sub_00038EA0, child, 2, args);
        gcall(sub_00037C50, layer, 1, &child);
    }
    for (i = BASE_COUNT; i < n; i++) {      /* what the page's second loop does for each rider */
        uint32_t widget = s_widgets[i], args[2], open;
        if (!widget)
            continue;
        open = rider_open(i);
        g_esp -= 8u;                        /* the carousel call takes pointers to the index and the flag */
        MEM32(g_esp) = i;
        MEM32(g_esp + 4u) = open;           /* the carousel flag: unlocked */
        MEM32(widget + 0xE8u) = open ? 0u : 1u;     /* the picture flag: locked */
        args[0] = g_esp;
        args[1] = g_esp + 4u;
        gcall(sub_00057E60, carousel, 2, args);
        g_esp = saved_esp;
    }
    /* The strip's pictures are the cells of one sheet in the game's data (24 cells), so an
     * item from 24 on would show an empty cell: it takes its base rider's cell, the
     * texture rectangle (four floats at +0x30 of the item's sprite, +0x70 of the item).
     * A copy with a face of its own has it in the sheet's empty fourth row (the Studio
     * draws it there): the cell of the same column in the first row, moved down by three
     * times the step from item 0 to item 8 (the sheet has eight cells a row). */
    for (i = BASE_COUNT; i < n; i++) {
        uint32_t items = MEM32(carousel + 0xB8u), base = Riders_BaseNumber((int)i - BASE_COUNT);
        uint32_t from = MEM32(MEM32(items + base * 4u) + 0x70u), to = MEM32(MEM32(items + i * 4u) + 0x70u), k;
        if (!from || !to)
            continue;
        if (Riders_HasIcon((int)i - BASE_COUNT)) {
            uint32_t top = MEM32(MEM32(items) + 0x70u), next = MEM32(MEM32(items + 8u * 4u) + 0x70u);
            uint32_t column = MEM32(MEM32(items + (i - BASE_COUNT) * 4u) + 0x70u);
            if (top && next && column) {
                for (k = 0x30u; k < 0x40u; k += 4u) {
                    float a, b, at;
                    memcpy(&a, XBOX_PTR(top + k), 4);
                    memcpy(&b, XBOX_PTR(next + k), 4);
                    memcpy(&at, XBOX_PTR(column + k), 4);
                    at += 3.0f * (b - a);
                    memcpy(XBOX_PTR(to + k), &at, 4);
                }
                continue;
            }
        }
        for (k = 0x30u; k < 0x40u; k += 4u)
            MEM32(to + k) = MEM32(from + k);
    }
    if (debug_on())
        fprintf(stderr, "[RIDERS] rider select page %08X: %u riders in the carousel\n", page, n);
}
