/* More vehicles than the game's eleven. A PC addition, not game code.
 *
 * The game keeps its vehicles in one object (the vehicle manager, global
 * 0x001DA128): a vtable, then eleven records of 0x478 bytes. Its constructor
 * (0x000A4AA0) builds the records and fills each from the "Setup\VehicleSetup.XML"
 * element whose name the table at 0x001CE4B4 (index, name pairs, count at
 * 0x001CE4B8) gives for that index. Every other place reaches a record by
 * index * 0x478, so more records only need:
 *   - the allocation made bigger (an entry hook on the allocator, for that one
 *     size),
 *   - the table given the new names, and
 *   - the constructor to build the new records too. A new vehicle is made like
 *     its base vehicle (the XML element of the base), under its own name, so its
 *     files are looked up as cars\<name>\<name>.params and so on.
 *
 * The list of new vehicles is "Name=Base" lines, each optionally followed by
 * " unlock=Other" (the vehicle that has to be unlocked first) and then by
 * " title=Text" (what the screens call it, when not its name; spaces allowed, so
 * it is last on the line; see add_pair). */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "../render/host.h"
#define RECOMP_GENERATED_CODE
#include "recomp/gen/recomp_types.h"
#include "recomp/gen/recomp_funcs.h"
#include "guest.h"

#define ARG(n) MEM32(g_esp + 4u + 4u * (n))
#define BASE_COUNT 11
#define MAX_EXTRA 21                        /* 32 vehicles: the profile's unlock mask is 32 bits */
#define RECORD 0x478u
#define MANAGER_SIZE 0x312Cu
#define NAME_TABLE 0x001CE4B4u
#define NAME_COUNT 0x001CE4B8u

static int s_extra = -1;
static char s_name[MAX_EXTRA][40], s_base[MAX_EXTRA][40], s_unlock[MAX_EXTRA][40];   /* s_unlock: "unlock=" requirement, or "" */
static char s_title[MAX_EXTRA][40];         /* "title=": the name on the screens, or "" */
static uint32_t s_name_at[MAX_EXTRA];       /* the new names, in guest memory */

static uint32_t guest_call(void (*function)(void), uint32_t self, int count, const uint32_t *args)
{
    uint32_t saved_esp = g_esp, saved_ecx = g_ecx, saved_edx = g_edx, result;
    while (count--) {
        g_esp -= 4;
        MEM32(g_esp) = args[count];
    }
    g_esp -= 4;
    MEM32(g_esp) = 0;
    g_ecx = self;
    function();
    result = g_eax;
    g_esp = saved_esp;
    g_ecx = saved_ecx;
    g_edx = saved_edx;
    return result;
}

/* The same call for the other files that rewrite game functions. */
uint32_t Vehicles_GuestCall(void (*function)(void), uint32_t self, int count, const uint32_t *args)
{
    return guest_call(function, self, count, args);
}

static uint32_t guest_alloc(uint32_t size)
{
    return guest_call(sub_0012B267, 0, 1, &size);
}

/* One "Name=Base" per line (or comma): QPR2_EXTRA_VEHICLES for a test, else the
 * file vehicles.txt in the mods' files folder (RECOMP_FILE_OVERLAY), which the
 * Vehicle Studio writes. */
static void add_pair(char *item)
{
    char *equals = strchr(item, '=');
    size_t n;
    if (!equals || s_extra >= MAX_EXTRA)
        return;
    *equals++ = 0;
    while (*item == ' ') item++;
    n = strlen(equals);
    while (n && (equals[n - 1] == '\r' || equals[n - 1] == '\n' || equals[n - 1] == ' '))
        equals[--n] = 0;
    n = strlen(item);
    while (n && item[n - 1] == ' ')
        item[--n] = 0;
    if (!*item || !*equals || strlen(item) > 16)
        return;
    snprintf(s_name[s_extra], sizeof s_name[0], "%s", item);
    s_unlock[s_extra][0] = 0;
    s_title[s_extra][0] = 0;
    {                                       /* "Base unlock=Other title=Text" */
        char *space = strpbrk(equals, " \t");
        if (space) {
            char *req, *title;
            *space++ = 0;
            title = strstr(space, "title=");
            if (title) {                    /* the rest of the line */
                snprintf(s_title[s_extra], sizeof s_title[0], "%s", title + 6);
                *title = 0;
            }
            req = strstr(space, "unlock=");
            if (req) {
                req[7 + strcspn(req + 7, " \t")] = 0;
                snprintf(s_unlock[s_extra], sizeof s_unlock[0], "%s", req + 7);
            }
        }
    }
    snprintf(s_base[s_extra], sizeof s_base[0], "%s", equals);
    s_extra++;
}

static void read_list(void)
{
    const char *text = getenv("QPR2_EXTRA_VEHICLES");
    const char *folder = getenv("RECOMP_FILE_OVERLAY");
    char copy[1024], line[256], *item, *next;
    if (s_extra >= 0)
        return;
    s_extra = 0;
    if (text && *text) {
        snprintf(copy, sizeof copy, "%s", text);
        for (item = copy; item && *item; item = next) {
            next = strchr(item, ',');
            if (next)
                *next++ = 0;
            add_pair(item);
        }
    } else if (folder && *folder) {
        FILE *f;
        snprintf(copy, sizeof copy, "%s/vehicles.txt", folder);
        f = fopen(copy, "r");
        if (f) {
            while (fgets(line, sizeof line, f))
                add_pair(line);
            fclose(f);
        }
    }
}

/* How many vehicles there are now. */
int Vehicles_Count(void)
{
    read_list();
    return BASE_COUNT + s_extra;
}

/* The name table with the new names added (once). */
static int s_table_done;
static void extend_table(void)
{
    uint32_t old, count, table;
    int i;
    if (s_table_done)
        return;
    s_table_done = 1;
    read_list();
    if (!s_extra)
        return;
    old = MEM32(NAME_TABLE);
    count = MEM32(NAME_COUNT);
    table = guest_alloc((count + (uint32_t)s_extra) * 8u);
    if (!table)
        return;
    memcpy((void *)XBOX_PTR(table), (void *)XBOX_PTR(old), count * 8u);
    for (i = 0; i < s_extra; i++) {
        uint32_t at = guest_alloc(48);
        if (!at)
            return;
        strcpy((char *)XBOX_PTR(at), s_name[i]);
        s_name_at[i] = at;
        MEM32(table + (count + (uint32_t)i) * 8u) = (uint32_t)(BASE_COUNT + i);
        MEM32(table + (count + (uint32_t)i) * 8u + 4u) = at;
    }
    MEM32(NAME_TABLE) = table;
    MEM32(NAME_COUNT) = count + (uint32_t)s_extra;
    fprintf(stderr, "[VEHICLES] %d extra vehicle(s):", s_extra);
    for (i = 0; i < s_extra; i++)
        fprintf(stderr, " %s(like %s)", s_name[i], s_base[i]);
    fprintf(stderr, "\n");
}

/* Entry hook of the game's allocator: the vehicle manager is made bigger. */
void Vehicles_SelectExtras(void);
void CustomTracks_SelectExtras(void);
void Riders_SelectExtras(void);
uint32_t Riders_ManagerSize(uint32_t size);
void Vehicles_Alloc(void)
{
    if (MEM32(g_esp) == 0x00046617u) {      /* the ATV Select page's constructor, past its loops */
        Vehicles_SelectExtras();
        return;
    }
    if (MEM32(g_esp) == 0x00061582u) {      /* the Track Select page's constructor, past its loop of 15 */
        CustomTracks_SelectExtras();        /* (an entry hook is one per function: this one serves both pages) */
        return;
    }
    if (MEM32(g_esp) == 0x0005F938u) {      /* the Rider Select page's constructor, past its two loops of 24 */
        Riders_SelectExtras();
        return;
    }
    MEM32(g_esp + 4u) = Riders_ManagerSize(MEM32(g_esp + 4u));     /* the rider manager (rider_ext.c) */
    if (MEM32(g_esp + 4u) != MANAGER_SIZE)
        return;
    extend_table();
    MEM32(g_esp + 4u) = MANAGER_SIZE + (uint32_t)(s_extra > 0 ? s_extra : 0) * RECORD;
}

/* A vehicle's own wheels. The game has one set of wheels for all: a quad's four wheels (0x45C
 * bytes each, the quad at +0x424) are loaded one by one by 0x000358B0 from the name its caller
 * wrote, "cars\\generic\\<surface>_wheel_<place>.rom" (or ATC_front_wheel). This entry hook puts
 * "cars\\<vehicle>\\wheel_<place>.rom" there when the mods folder has it. The quad's vehicle
 * record is known by then (+0xEE0), so computer riders get their own vehicle's wheels too. */
int xbox_overlay_has(const char *relative);     /* runtime: kernel_path.c */

void Vehicles_Wheel(void)
{
    static const char *const places[] = { "front_left", "rear_left", "rear_right" };
    char own[96];
    char *path;
    const char *vehicle, *place = NULL;
    uint32_t quad, record;
    int i;

    if (MEM32(g_esp) != 0x0001F705u)        /* the loop over a quad's wheels */
        return;
    quad = MEM32(g_ecx + 0x424u);
    record = quad ? MEM32(quad + 0xEE0u) : 0;
    if (!record || !MEM32(record + 0x18u)) /* the name; 0x1C from the manager, whose records start at 4 */
        return;
    vehicle = (const char *)XBOX_PTR(MEM32(record + 0x18u));
    path = (char *)XBOX_PTR(ARG(0));        /* the caller's buffer: 0x100 bytes */
    if (strstr(path, "ATC_front_wheel"))
        place = places[0];
    for (i = 0; i < 3 && !place; i++)
        if (strstr(path, places[i]))
            place = places[i];
    if (!place)
        return;
    snprintf(own, sizeof own, "cars\\%.40s\\wheel_%s.rom", vehicle, place);
    if (!xbox_overlay_has(own))
        return;
    strcpy(path, own);
    if (getenv("QPR2_VEHICLE_LOG"))
        fprintf(stderr, "[VEHICLES] wheel %s\n", own);
}

/* The text key of the vehicle a new vehicle is made like, for a name that is one of
 * the new ones (0 for any other name): the game's text table has no entry for a new
 * vehicle's name, so its screen text is the base vehicle's. */
uint32_t Vehicles_BaseNameOf(uint32_t guest_name)
{
    int i;
    uint32_t b;
    const char *name = (const char *)XBOX_PTR(guest_name);
    read_list();
    for (i = 0; i < s_extra; i++) {
        if (strcmp(name, s_name[i]))
            continue;
        for (b = 0; b < BASE_COUNT; b++) {
            uint32_t n = MEM32(MEM32(NAME_TABLE) + b * 8u + 4u);
            if (n && !strcmp((const char *)XBOX_PTR(n), s_base[i]))
                return n;
        }
    }
    return 0;
}

/* Which new vehicle (0-based, so its number is 11 + that) a guest name string is, or -1. */
int Vehicles_ExtraOf(uint32_t guest_name)
{
    int i;
    read_list();
    for (i = 0; i < s_extra; i++)
        if (!strcmp((const char *)XBOX_PTR(guest_name), s_name[i]))
            return i;
    return -1;
}

/* The name given to new vehicle `extra`. */
const char *Vehicles_ExtraName(int extra)
{
    return extra >= 0 && extra < s_extra ? s_name[extra] : "";
}

/* What the screens call new vehicle `extra`: its "title=", else its name. */
const char *Vehicles_ExtraTitle(int extra)
{
    return extra >= 0 && extra < s_extra && s_title[extra][0] ? s_title[extra] : Vehicles_ExtraName(extra);
}

/* The number (0..10) of the vehicle new vehicle `extra` is made like, or 0 when its base is not found. */
uint32_t Vehicles_BaseNumber(int extra)
{
    uint32_t b, table = MEM32(NAME_TABLE), count = MEM32(NAME_COUNT);
    for (b = 0; b < count; b++) {
        uint32_t n = MEM32(table + b * 8u + 4u);
        if (n && extra >= 0 && extra < s_extra && !strcmp((const char *)XBOX_PTR(n), s_base[extra]))
            return MEM32(table + b * 8u);
    }
    return 0;
}

/* The name the table gives an index (its entry's text), or 0. */
static uint32_t table_name(uint32_t index)
{
    uint32_t table = MEM32(NAME_TABLE), count = MEM32(NAME_COUNT), i;
    for (i = 0; i < count; i++)
        if (MEM32(table + i * 8u) == index)
            return MEM32(table + i * 8u + 4u);
    return 0;
}

/* 0x000A4AA0: the vehicle manager's constructor, for any number of vehicles.
 * Same steps as the game's, with the loops running to the new count; a new
 * vehicle looks up its base vehicle's element in the XML. */
void decomp_000A4AA0(void)
{
    uint32_t self = g_ecx, records = self + 4u, doc, args[3], i, count;
    read_list();
    extend_table();
    count = (uint32_t)Vehicles_Count();
    MEM32(self) = 0x001BF09C;
    for (i = 0; i < count; i++)
        guest_call(sub_000A4970, records + i * RECORD, 0, NULL);
    g_esp -= 0x240;                         /* the XML reader lives on the stack */
    doc = g_esp;
    args[0] = 0x001BF048;                   /* Setup\VehicleSetup.XML */
    args[1] = 0x34;
    args[2] = MEM32(0x001BF044);
    guest_call(sub_000F8F90, doc, 3, args);
    guest_call(sub_000F9280, doc, 0, NULL);
    for (i = 0; i < count; i++) {
        uint32_t name = i < BASE_COUNT ? table_name(i) : 0, record = records + i * RECORD, found;
        if (i >= BASE_COUNT) {              /* find the base vehicle's element */
            uint32_t b;
            const char *base = s_base[i - BASE_COUNT];
            name = 0;
            for (b = 0; b < BASE_COUNT; b++) {
                uint32_t n = table_name(b);
                if (n && !strcmp((const char *)XBOX_PTR(n), base))
                    name = n;
            }
        }
        if (!name)
            name = table_name(0);
        found = 0;
        if (i >= BASE_COUNT && s_name_at[i - BASE_COUNT]) {
            uint32_t own = s_name_at[i - BASE_COUNT];   /* its own element, if the mod made one */
            found = guest_call(sub_000F7E10, doc, 1, &own);
        }
        if (!found)
            found = guest_call(sub_000F7E10, doc, 1, &name);
        if (found) {
            args[0] = doc;
            args[1] = i;
            guest_call(sub_000A4DE0, record, 2, args);
            args[0] = 0;
            guest_call(sub_000F7590, doc, 1, args);
        }
    }
    guest_call(sub_000F7550, doc, 0, NULL);
    guest_call(sub_000F7480, doc, 0, NULL);
    g_esp += 0x240;
    g_eax = self;
    g_esp += 4u;                            /* ret */
}

/* The vehicle (0..10 the game's, 11.. the copies) that copy `extra` needs unlocked first,
 * or -1 for none (or a name that is no vehicle: logged once, the copy is then open). */
int Vehicles_RequiredIndex(int extra)
{
    uint32_t table = MEM32(NAME_TABLE), count = MEM32(NAME_COUNT), i;
    if (extra < 0 || extra >= s_extra || !s_unlock[extra][0])
        return -1;
    for (i = 0; i < count; i++) {
        uint32_t n = MEM32(table + i * 8u + 4u);
        if (n && !strcmp((const char *)XBOX_PTR(n), s_unlock[extra]))
            return (int)MEM32(table + i * 8u);
    }
    if (s_unlock[extra][0] != '!') {
        fprintf(stderr, "[VEHICLES] %s wants %s unlocked first, but there is no such vehicle: it is open\n",
                s_name[extra], s_unlock[extra]);
        s_unlock[extra][0] = '!';           /* not again */
    }
    return -1;
}

/* The name of vehicle `index` (the name table's entry), "" when there is none. */
const char *Vehicles_NameOf(int index)
{
    uint32_t n = table_name((uint32_t)index);
    return n ? (const char *)XBOX_PTR(n) : "";
}

/* QPR2_VEHICLE_PICK=<name>, the Studio's "Try it in the game": the vehicle the menus have chosen (the player's race
 * setup, +0x38) becomes that one while the quick start goes through them. */
void Vehicles_QuickPick(void)
{
    const char *wanted = getenv("QPR2_VEHICLE_PICK");
    uint32_t setup = MEM32(0x001D8634u);
    int i;

    if (!wanted || !*wanted || setup < 0x10000u || setup > 0x3FFFB00u)
        return;
    for (i = 0; i < Vehicles_Count(); i++)
        if (!strcmp(Vehicles_NameOf(i), wanted)) {
            if (MEM32(setup + 0x38u) != (uint32_t)i)
                fprintf(stderr, "[VEHICLES] %s chosen in place of number %u\n", wanted, MEM32(setup + 0x38u));
            MEM32(setup + 0x38u) = (uint32_t)i;
        }
}

/* sub_0001A590: where a quad's (ecx) exhaust smoke comes from, in the quad's own space: the record's
 * "exhauston" place while its engine pushes (engine +0x1A18), "exhaustoff" otherwise. The game asks once
 * for each puff and for each burst of flame.
 *
 * A PC addition: a vehicle with more exhausts has more points in its .pts, "exhaustonsmoke2centre" and
 * "exhaustoffsmoke2centre" and on (the vehicle Studio writes them, vehicles.with_smoke), and each puff
 * takes one of the places by chance: taking turns would give two quads in step one exhaust each. The
 * added points already have the game's +0x54 (0, -0.42, 0) in them, so they are used as they are. */
#define POINT 0x50u
#define GAME_POINTS 29u
#define MOST_PLACES 8u

static uint32_t added_place(uint32_t record, int on)
{
    static uint32_t chance = 0x2545F491u;       /* its own, so that the game's random numbers stay as they were */
    uint32_t points = MEM32(record + 4u), first, count, i, places[MOST_PLACES], found = 1;
    const char *like = on ? "exhaustonsmoke" : "exhaustoffsmoke";
    size_t length = strlen(like);

    if (!points)
        return 0;
    first = MEM32(points);
    count = MEM32(points + 4u);
    if (!first || count <= GAME_POINTS || count > 200u)
        return 0;
    places[0] = 0;
    for (i = GAME_POINTS; i < count && found < MOST_PLACES; i++) {
        uint32_t at = first + i * POINT;
        const char *name = (const char *)XBOX_PTR(at);

        if (!strncmp(name, like, length) && name[length] >= '2' && name[length] <= '9')
            places[found++] = at + 0x20u;
    }
    chance ^= chance << 13;
    chance ^= chance >> 17;
    chance ^= chance << 5;
    return places[(chance >> 8) % found];
}

void decomp_0001A590(void)
{
    uint32_t quad = g_ecx, record = MEM32(quad + 0xEE0u);
    int on = MEM32(MEM32(quad + 0xAB0u) + 0x1A18u) != 0;
    uint32_t added = added_place(record, on);

    g_eax = added ? added : record + (on ? 0x60u : 0x6Cu);
    g_esp += 4u;                            /* ret */
}
