/* The ATV Select screen for more than eleven vehicles. A PC addition, not game code.
 *
 * The single-race ATV Select page is the class made at page id 3 (constructor
 * 0x00046150, called from 0x000360B0). Its constructor builds:
 *   - 11 picture widgets (global table at 0x001D8508, made by 0x00064AF0), each put
 *     on the screen with three 0x00037C50 calls and placed on a ring with
 *     0x00039DA0(index, 11);
 *   - a carousel (the strip of small pictures at the bottom, builder 0x00057B40) for
 *     eleven items, then one item per vehicle with 0x00057E60 and a locked flag.
 * The selection callbacks (0x00046880 and friends) are generic: they take the
 * carousel's item number as the vehicle index.
 *
 * What changes for N vehicles, with no code of the game rewritten:
 *   - 0x00064AF0 is written here so the table gets N widgets (0..10 in the game's
 *     own table, 11.. in s_pictures) and 0x00039200, which reads the table by index,
 *     likewise;
 *   - the constant 2*pi/11 at 0x001B23D0 (read only by the vehicle ring) is set to
 *     2*pi/N, and the two places that pass a ring size of eleven (0x00039DA0 from
 *     0x0003A17B and 0x00046579) get N by an entry hook;
 *   - the carousel is told N items (entry hook of 0x00057B40 from 0x000464FE);
 *   - the page's 11-iteration loops cannot run longer, so the entry hook of the
 *     allocator at the call that follows them (return address 0x00046617) does what
 *     the loops would have done for vehicles 11.. : the same widget calls and the
 *     same carousel call. Whether a vehicle from 11 on is locked is unlocked_depth's
 *     answer (its profile bit, its XML availability, its "unlock=" requirement).
 * The other page class that holds eleven-word vehicle arrays (made by 0x00036340,
 * page id 0x25; not on the single-race path) is left as the game has it. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "../render/host.h"
#define RECOMP_GENERATED_CODE
#include "recomp/gen/recomp_types.h"
#include "recomp/gen/recomp_funcs.h"
#include "guest.h"
#include "moves_ext.h"
#include "prizes.h"

#define ARG(n) MEM32(g_esp + 4u + 4u * (n))
#define BASE_COUNT 11
#define MAX_VEHICLES 32
#define PICTURES 0x001D8508u          /* eleven picture widgets */
#define RING_STEP 0x001B23D0u         /* float: 2*pi/11 */

uint32_t Vehicles_BaseNameOf(uint32_t guest_name);
int Vehicles_ExtraOf(uint32_t guest_name);
const char *Vehicles_ExtraTitle(int extra);
uint32_t Vehicles_BaseNumber(int extra);
uint32_t Vehicles_GuestCall(void (*function)(void), uint32_t self, int count, const uint32_t *args);
int Vehicles_Count(void);
int Vehicles_RequiredIndex(int extra);
const char *Vehicles_NameOf(int index);
int Riders_ExtraOf(uint32_t guest_name);
const char *Riders_ExtraName(int extra);

static uint32_t s_pictures[MAX_VEHICLES];   /* picture widgets of vehicles 11.. */
static uint32_t unlocked_depth(uint32_t unlocks, uint32_t index, int depth);
void Riders_LockedText(uint32_t page);

static int debug_on(void)
{
    static int on = -1;
    if (on < 0)
        on = getenv("QPR2_VEHICLES_DEBUG") != NULL;
    return on;
}

static int vehicle_count(void)
{
    int n = Vehicles_Count();
    return n > MAX_VEHICLES ? MAX_VEHICLES : n;
}

static uint32_t gcall(void (*fn)(void), uint32_t self, int count, const uint32_t *args)
{
    return Vehicles_GuestCall(fn, self, count, args);
}

/* A call through a guest object's vtable. */
static uint32_t gvirtual(uint32_t object, uint32_t slot, uint32_t arg)
{
    return gcall(recomp_lookup(MEM32(MEM32(object) + slot)), object, 1, &arg);
}

static uint32_t fbits(float f)
{
    uint32_t bits;
    memcpy(&bits, &f, 4);
    return bits;
}

/* The ring step for the real count (only when it differs from the game's). */
static void apply_ring(void)
{
    int n = vehicle_count();
    if (n != BASE_COUNT)
        MEM32(RING_STEP) = fbits((float)(6.283185307179586 / n));
}

static uint32_t picture(uint32_t index)
{
    return index < BASE_COUNT ? MEM32(PICTURES + index * 4u) : s_pictures[index];
}

static uint32_t vehicle_manager(void)
{
    uint32_t m = MEM32(0x001DA128);
    if (!m) {
        uint32_t size = 0x312C;
        m = gcall(sub_0012B267, 0, 1, &size);
        if (m)
            m = gcall(sub_000A4AA0, m, 0, NULL);
        MEM32(0x001DA128) = m;
    }
    return m;
}

/* 0x000A48D0: the vehicle before `index`, wrapping to the last. */
void decomp_000A48D0(void)
{
    uint32_t index = ARG(0);
    g_eax = index ? index - 1u : (uint32_t)vehicle_count() - 1u;
    g_esp += 8u;
}

/* 0x000A48B0: the vehicle after `index`, wrapping to the first. */
void decomp_000A48B0(void)
{
    uint32_t index = ARG(0);
    g_eax = index + 1u >= (uint32_t)vehicle_count() ? 0u : index + 1u;
    g_esp += 8u;
}

/* 0x00064AF0: the vehicle picture widgets. */
void decomp_00064AF0(void)
{
    uint32_t group = 0x001B6B64u, resources = MEM32(0x001DE460) + 0x20u, i;
    uint32_t n = (uint32_t)vehicle_count();
    apply_ring();
    gcall(sub_000EA080, resources, 1, &group);
    for (i = 0; i < n; i++) {
        uint32_t size = 0xEC, widget = gcall(sub_0012B267, 0, 1, &size);
        if (widget) {
            gcall(sub_000FA160, widget + 4u, 0, NULL);
            MEM32(widget + 0xC4u) = 0;
            MEM32(widget) = 0x001B23D4u;
            gcall(sub_0003A190, widget, 1, &i);
        }
        if (i < BASE_COUNT)
            MEM32(PICTURES + i * 4u) = widget;
        else
            s_pictures[i] = widget;
    }
    gcall(sub_000EA110, MEM32(0x001DE460) + 0x20u, 1, &group);
    if (n != BASE_COUNT)
        fprintf(stderr, "[VEHICLES] %u vehicle picture widgets made\n", n);
    g_eax = 1;
    g_esp += 4u;
}

/* Entry hook of 0x00065030, which frees the eleven in the table: free the rest. */
void Riders_FreeWidgets(void);
void Vehicles_FreePictures(void)
{
    uint32_t i;
    Riders_FreeWidgets();                   /* the same function frees the rider widgets (rider_select.c) */
    for (i = BASE_COUNT; i < MAX_VEHICLES; i++) {
        if (s_pictures[i]) {
            uint32_t flag = 1;
            gcall(recomp_lookup(MEM32(MEM32(s_pictures[i]))), s_pictures[i], 1, &flag);
            s_pictures[i] = 0;
        }
    }
}

/* Entry hook of 0x00039DA0 (a ring position for (index, count)): the callers that
 * pass the game's eleven get the real count. */
void Vehicles_RingCount(void)
{
    uint32_t from = MEM32(g_esp);
    if (from == 0x0003A17Bu || from == 0x00046579u)
        MEM32(g_esp + 8u) = (uint32_t)vehicle_count();
}

/* Entry hook of 0x00057B40 (the carousel's builder; its second argument points at
 * the item count): the ATV Select page's call, which returns to 0x000464FE, builds
 * for every vehicle. */
void CustomTracks_CarouselCount(void);
void Riders_CarouselCount(void);
void Vehicles_CarouselCount(void)
{
    if (MEM32(g_esp) == 0x000464FEu)
        MEM32(MEM32(g_esp + 8u)) = (uint32_t)vehicle_count();
    else if (MEM32(g_esp) == 0x0005F888u || MEM32(g_esp) == 0x0005D56Du)
        Riders_CarouselCount();             /* the calls of Rider Select and of a new profile's rider page */
    else
        CustomTracks_CarouselCount();       /* the Track Select page's call (an entry hook is one per function) */
}

/* Called from the allocator's entry hook at the ATV Select page's constructor, just
 * after its two loops over eleven vehicles (the call returns to 0x00046617; the page
 * is g_esi, its picture layer page+0x18C, its carousel page+0x188): the same steps
 * for vehicles 11.. . */
void Vehicles_SelectExtras(void)
{
    uint32_t page = g_esi, layer = MEM32(page + 0x18Cu), carousel = MEM32(page + 0x188u);
    uint32_t n = (uint32_t)vehicle_count(), i, saved_esp = g_esp;
    for (i = BASE_COUNT; i < n; i++) {
        uint32_t widget = s_pictures[i], child, grand, args[2];
        if (!widget)
            continue;
        child = MEM32(widget + 0xE8u);
        gcall(sub_00037C50, layer, 1, &widget);
        args[0] = i;
        args[1] = n;
        gcall(sub_00039DA0, child, 2, args);
        gcall(sub_00037C50, layer, 1, &child);
        grand = MEM32(child + 0xD0u);
        gcall(sub_00037C50, layer, 1, &grand);
    }
    for (i = BASE_COUNT; i < n; i++) {
        uint32_t widget = s_pictures[i], args[2], open;
        if (!widget)
            continue;
        open = unlocked_depth(MEM32(MEM32(0x001D3F08u) + 0x18u), i, 0);
        g_esp -= 8u;                        /* the carousel call takes pointers to the index and the flag */
        MEM32(g_esp) = i;
        MEM32(g_esp + 4u) = open;           /* the carousel flag: unlocked */
        MEM32(widget + 0xE4u) = open ? 0u : 1u;     /* the picture flag: locked */
        args[0] = g_esp;
        args[1] = g_esp + 4u;
        gcall(sub_00057E60, carousel, 2, args);
        g_esp = saved_esp;
    }
    /* The strip's pictures are the cells of one sheet in the game's data (11 cells), so an
     * item from 11 on would show an empty cell: it takes its base vehicle's cell, the
     * texture rectangle (four floats at +0x30 of the item's sprite, +0x70 of the item). */
    for (i = BASE_COUNT; i < n; i++) {
        uint32_t items = MEM32(carousel + 0xB8u), base = Vehicles_BaseNumber((int)i - BASE_COUNT);
        uint32_t from = MEM32(MEM32(items + base * 4u) + 0x70u), to = MEM32(MEM32(items + i * 4u) + 0x70u), k;
        if (!from || !to)
            continue;
        for (k = 0x30u; k < 0x40u; k += 4u)
            MEM32(to + k) = MEM32(from + k);
    }
    if (debug_on())
        fprintf(stderr, "[VEHICLES] ATV select page %08X: %u vehicles in the carousel\n", page, n);
}

/* 0x00039200: the picture widget of a vehicle fetches its picture and card colours. */
void decomp_00039200(void)
{
    uint32_t self = g_ecx, index = MEM32(self + 0xC8u), widget = picture(index), arg, record;
    arg = MEM32(widget + 0x58u);
    gcall(sub_000F9DE0, self + 4u, 1, &arg);
    gvirtual(self, 4, 0x3DCCCCCDu);
    record = vehicle_manager() + index * 0x478u + 0x4Cu;
    MEM32(self + 0x138u) = MEM32(record);
    MEM32(self + 0x13Cu) = MEM32(record + 4u);
    MEM32(self + 0x140u) = MEM32(record + 8u);
    g_eax = 1;
    g_esp += 4u;
}

/* The text table's key lookup, ecx = the table (class at 0x001BAD3C, method +4):
 * the id of the text whose key is the name, -1 when there is none. The keys are
 * sorted by their first letter; 0x001CB088 holds where each letter starts, 0x001CB0F0
 * the key strings, and the table's count is at +0x10. A new vehicle's name has no
 * key, so it takes its base vehicle's. */
static int32_t text_key_id(uint32_t table, uint32_t name)
{
    const char *key = (const char *)XBOX_PTR(name);
    uint32_t i = 0, count = MEM32(table + 0x10u);
    char first = key[0];
    if ((first >= 'A' && first <= 'Z') || (first >= 'a' && first <= 'z'))
        i = MEM32(0x001CB088u + (uint32_t)(first >= 'a' ? first - 'a' : first - 'A') * 4u);
    for (; i < count; i++)
        if (!strcmp(key, (const char *)XBOX_PTR(MEM32(0x001CB0F0u + i * 4u))))
            return (int32_t)i;
    return -1;
}

/* The text of a new vehicle: the table's text array (table+4, one pointer per key, in
 * the order of the keys) is copied into a bigger one with the new names added, and
 * the id of a new vehicle's key is the count plus its number among the new ones. The
 * text is plain 8-bit characters like the game's, in capitals. A reload
 * of the table puts a new array there, which is noticed and extended again. */
static uint32_t s_text_array;

/* The array has room for the new vehicles' names (slots 0..20) and the new riders' (slots
 * 21..28, see rider_ext.c). `name` is what goes on the screen: capitals, and a rider's
 * underscores are spaces. */
#define RIDER_SLOT0 (MAX_VEHICLES - BASE_COUNT)
#define TRICK_SLOT0 (RIDER_SLOT0 + 8)            /* your own tricks' names (moves_ext.c) */
#define TEXT_SLOTS (TRICK_SLOT0 + 28)

static int32_t extra_text_id(uint32_t table, int slot, const char *name)
{
    uint32_t count = MEM32(table + 0x10u), array = MEM32(table + 4u), i, size;
    if (array != s_text_array) {
        uint32_t n = TEXT_SLOTS, bytes = (count + n) * 4u, extended;
        extended = gcall(sub_0012B267, 0, 1, &bytes);
        if (!extended)
            return -1;
        memcpy(XBOX_PTR(extended), XBOX_PTR(array), count * 4u);
        memset((uint8_t *)XBOX_PTR(extended) + count * 4u, 0, n * 4u);
        MEM32(table + 4u) = extended;
        s_text_array = extended;
        array = extended;
    }
    i = count + (uint32_t)slot;
    if (!MEM32(array + i * 4u)) {
        uint32_t len = (uint32_t)strlen(name), k, at;
        size = len + 1u;
        at = gcall(sub_0012B267, 0, 1, &size);
        if (!at)
            return -1;
        for (k = 0; k <= len; k++) {
            char c = name[k] >= 'a' && name[k] <= 'z' ? (char)(name[k] - 32) : name[k] == '_' ? ' ' : name[k];
            ((uint8_t *)XBOX_PTR(at))[k] = (uint8_t)c;
        }
        MEM32(array + i * 4u) = at;
    }
    return (int32_t)i;
}

/* A trick's own name; another race can have another one in the same place. */
static int32_t trick_text_id(uint32_t table, int number, const char *title)
{
    static char shown[28][40];
    int32_t id;

    if (strcmp(shown[number], title)) {
        snprintf(shown[number], sizeof shown[number], "%s", title);
        if (MEM32(table + 4u) == s_text_array && s_text_array)      /* the old text stays where it is: it may be on the screen */
            MEM32(s_text_array + (MEM32(table + 0x10u) + TRICK_SLOT0 + (uint32_t)number) * 4u) = 0;
    }
    id = extra_text_id(table, TRICK_SLOT0 + number, title);
    return id;
}

/* 0x0006B060 */
void decomp_0006B060(void)
{
    uint32_t table = g_ecx, name = ARG(0);
    int32_t id = text_key_id(table, name);
    const char *trick;
    int extra;
    if ((trick = Moves_TrickTitle((const char *)XBOX_PTR(name), &extra)) != NULL)
        id = trick_text_id(table, extra, trick);
    else if (id < 0 && (extra = Vehicles_ExtraOf(name)) >= 0)
        id = extra_text_id(table, extra, Vehicles_ExtraTitle(extra));
    else if (id < 0 && (extra = Riders_ExtraOf(name)) >= 0)
        id = extra_text_id(table, RIDER_SLOT0 + extra, Riders_ExtraName(extra));
    g_eax = (uint32_t)id;
    g_esp += 8u;
}

/* Is vehicle `index` unlocked? `unlocks` is the profile's unlock object (the game's
 * test is a method of it: its mask is at +0x14). The game's eleven are their bit.
 * A vehicle from 11 on is unlocked when
 *   - its bit is set (the game's own unlock-by-progress sets it: an Unlockable entry
 *     of Career.xml / Arcade.xml / Freestyle.xml with mATV="1" and the vehicle's name
 *     in mData works for a copy, because the game reads that name through the name
 *     table the copies are in, and the "N more to unlock" text is then the game's), or
 *   - it has no "unlock=" line and its XML element's mAvailability says unlocked (the
 *     profile's constructor does this for the first eleven only: 0x000A43A0 is its
 *     test, the value is at record+0xBC), or
 *   - the vehicle its "unlock=" line names is unlocked (the Vehicle Studio's choice;
 *     it decides alone, the availability is then not looked at).
 * The third needs no bit of its own: the named vehicle's bit is in the save already.
 * `depth` stops requirements that name each other in a loop. */
static uint32_t unlocked_depth(uint32_t unlocks, uint32_t index, int depth)
{
    uint32_t bit = index < 32u ? (MEM32(unlocks + 0x14u) >> index) & 1u : 0u, record, args[3];
    int required;
    if (index >= BASE_COUNT && Prizes_Locked(PRIZE_VEHICLE, Vehicles_NameOf((int)index), NULL, 0))
        return 0u;                          /* a challenge's prize, still to be won */
    if (index < BASE_COUNT || bit)
        return bit;
    required = Vehicles_RequiredIndex((int)index - BASE_COUNT);
    if (required >= 0)                      /* a requirement decides alone: a copy with no element of its own has its base's availability */
        return depth < MAX_VEHICLES ? unlocked_depth(unlocks, (uint32_t)required, depth + 1) : 0u;
    record = vehicle_manager() + 4u + index * 0x478u;
    args[0] = MEM32(record + 0xBCu);
    args[1] = args[2] = 0;
    return gcall(sub_000A43A0, 0, 3, args) ? 1u : 0u;
}

/* 0x00013940: is vehicle `index` unlocked in the profile (ecx)? */
void decomp_00013940(void)
{
    uint32_t index = ARG(0);
    g_eax = unlocked_depth(g_ecx, index, 0);
    if (debug_on() && index >= BASE_COUNT)
        fprintf(stderr, "[VEHICLES] vehicle %u unlocked=%u\n", index, g_eax);
    g_esp += 8u;
}

/* Entry hook of 0x0010FCF0, called from the ATV Select page's selection callback
 * (return address 0x00046B8D) once the text for a locked vehicle is in the page's
 * buffer (page+0x194, 128 bytes) and before the page puts it on the screen. The game
 * builds that text from the Unlockable entries (a number of things still to do); a
 * copy with an "unlock=" line has no entry, so its text names the vehicle to unlock
 * first. The game's text table has no entry for that, so the 8-bit capitals go in
 * the buffer directly, as the vehicle names do. */
void Vehicles_LockedText(void)
{
    uint32_t page, vehicle, index;
    int required;
    char *text, why[100];
    size_t k;
    if (MEM32(g_esp) == 0x0005EB01u)
        Riders_LockedText(g_ecx);           /* the Rider Select page, at the same function */
    if (MEM32(g_esp) != 0x00046B8Du)
        return;
    page = g_ecx;
    vehicle = MEM32(page + 0x140u);
    index = vehicle ? MEM32(vehicle + 0x38u) : 0u;
    if (index < BASE_COUNT)
        return;
    if (Prizes_Locked(PRIZE_VEHICLE, Vehicles_NameOf((int)index), why, sizeof why)) {
        snprintf((char *)XBOX_PTR(page + 0x194u), 128, "WIN %s", why);
        return;
    }
    required = Vehicles_RequiredIndex((int)index - BASE_COUNT);
    if (required < 0)
        return;
    text = (char *)XBOX_PTR(page + 0x194u);
    snprintf(text, 128, "UNLOCK %s FIRST", required >= BASE_COUNT ? Vehicles_ExtraTitle(required - BASE_COUNT)
                                                                   : Vehicles_NameOf(required));
    for (k = 0; text[k]; k++)
        if (text[k] >= 'a' && text[k] <= 'z')
            text[k] = (char)(text[k] - 32);
    if (debug_on())
        fprintf(stderr, "[VEHICLES] locked text for %u: %s\n", index, text);
}
