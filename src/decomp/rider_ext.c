/* More riders than the game's 24. A PC addition, not game code. See docs/rider-format.md.
 *
 * The game keeps its riders in one object (the rider manager, global 0x001DA114, size
 * 0x968): a vtable, 24 records of 0x60 bytes, a float (mStrengthRestoreTime, +0x904) and
 * the order list (+0x908: 24 numbers, the riders sorted by skill). Its constructor
 * (0x000A41D0) builds the records and fills each from the "Setup\Riders.xml" element
 * whose name the table at 0x001CE1FC (number, name pairs, count at 0x001CE200) gives for
 * that number. Every other place reaches a record by number * 0x60 from the manager.
 * A new rider (a copy) needs:
 *   - the allocation made bigger (an entry hook on the allocator, for that one size),
 *   - the records after the 24, the float and the order list moved behind them: the only
 *     code that touches those two is 0x000A41D0, 0x000A3B00 (the sort) and 0x000A3CE0
 *     (the order list's accessor), and all three are written again here,
 *   - the name table given the new names, and
 *   - the constructor to build the new records too. A copy is made like its base rider
 *     (the XML element of the base), under its own name and number: its model is the
 *     base's (the record's mModelFilename is the base's) unless the mods' files hold a
 *     model of the copy's own (see own_model), its screen name is the copy's own name
 *     (see Text_KeyId in vehicle_select.c).
 *
 * An added rider may have ratings and bio of its own instead of the base's: "Name.field=value"
 * lines in rider_stats.txt in the mods' files folder (see own_stats). The game lets a rider do a
 * trick when the skill rating is at least the trick's level (Tricks.xml, 1 to 7).
 *
 * The list of copies is "Name=Base" lines (" icon" after the base: the copy has a face of its own): QPR2_EXTRA_RIDERS for a test (comma separated),
 * else the file riders.txt in the mods' files folder (RECOMP_FILE_OVERLAY), which the
 * Vehicle Studio writes. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include "../render/host.h"
#define RECOMP_GENERATED_CODE
#include "recomp/gen/recomp_types.h"
#include "recomp/gen/recomp_funcs.h"
#include "guest.h"
#include "prizes.h"

#define ARG(n) MEM32(g_esp + 4u + 4u * (n))
#define BASE_COUNT 24
#define MAX_EXTRA 8                         /* 32 riders: the profile's unlock mask is 32 bits */
#define RECORD 0x60u
#define MANAGER_SIZE 0x968u
#define NAME_TABLE 0x001CE1FCu              /* pointer to (number, name) pairs; count at +4 */
#define NAME_COUNT 0x001CE200u

static int s_extra = -1;
static char s_name[MAX_EXTRA][40], s_base[MAX_EXTRA][40];
static int s_icon[MAX_EXTRA];
static uint32_t s_name_at[MAX_EXTRA];       /* the new names, in guest memory */

uint32_t Vehicles_GuestCall(void (*function)(void), uint32_t self, int count, const uint32_t *args);

static uint32_t gcall(void (*fn)(void), uint32_t self, int count, const uint32_t *args)
{
    return Vehicles_GuestCall(fn, self, count, args);
}

static uint32_t guest_alloc(uint32_t size)
{
    return gcall(sub_0012B267, 0, 1, &size);
}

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
    s_icon[s_extra] = 0;
    if (n > 5 && !strcmp(equals + n - 5, " icon")) {
        s_icon[s_extra] = 1;
        for (n -= 5; n && equals[n - 1] == ' '; n--)
            ;
        equals[n] = 0;
    }
    n = strlen(item);
    while (n && item[n - 1] == ' ')
        item[--n] = 0;
    if (!*item || !*equals || strlen(item) > 24)
        return;
    snprintf(s_name[s_extra], sizeof s_name[0], "%s", item);
    snprintf(s_base[s_extra], sizeof s_base[0], "%s", equals);
    s_extra++;
}

static void read_list(void)
{
    const char *text = getenv("QPR2_EXTRA_RIDERS");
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
        snprintf(copy, sizeof copy, "%s/riders.txt", folder);
        f = fopen(copy, "r");
        if (f) {
            while (fgets(line, sizeof line, f))
                add_pair(line);
            fclose(f);
        }
    }
}

/* Whether copy `extra` has a face of its own, in cell 24 + extra of the strip's sheet. */
int Riders_HasIcon(int extra)
{
    return extra >= 0 && extra < s_extra && s_icon[extra];
}

/* How many riders there are now. */
int Riders_Count(void)
{
    read_list();
    return BASE_COUNT + s_extra;
}

/* Where the float and the order list sit in the manager: behind all the records. */
static uint32_t tail_at(void)
{
    return 0x904u + (uint32_t)s_extra * RECORD;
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
    fprintf(stderr, "[RIDERS] %d extra rider(s):", s_extra);
    for (i = 0; i < s_extra; i++)
        fprintf(stderr, " %s(like %s)", s_name[i], s_base[i]);
    fprintf(stderr, "\n");
}

/* The name the table gives a number (its entry's text), or 0. */
static uint32_t table_name(uint32_t index)
{
    uint32_t table = MEM32(NAME_TABLE), count = MEM32(NAME_COUNT), i;
    for (i = 0; i < count; i++)
        if (MEM32(table + i * 8u) == index)
            return MEM32(table + i * 8u + 4u);
    return 0;
}

/* The same rider name, ignoring capitals and treating a space as an underscore (the
 * Studio and a person writing riders.txt may write "Dana Creech"). */
static int same_name(const char *a, const char *b)
{
    for (; *a && *b; a++, b++) {
        char x = *a == ' ' ? '_' : *a >= 'A' && *a <= 'Z' ? (char)(*a + 32) : *a;
        char y = *b == ' ' ? '_' : *b >= 'A' && *b <= 'Z' ? (char)(*b + 32) : *b;
        if (x != y)
            return 0;
    }
    return *a == *b;
}

/* The number (0..23) of the rider copy `extra` is made like, or 0 (Doug Gust, logged once)
 * when its base is not a rider's name. */
uint32_t Riders_BaseNumber(int extra)
{
    static int warned[MAX_EXTRA];
    uint32_t b;
    if (extra < 0 || extra >= s_extra)
        return 0;
    for (b = 0; b < BASE_COUNT; b++) {
        uint32_t n = table_name(b);
        if (n && same_name((const char *)XBOX_PTR(n), s_base[extra]))
            return b;
    }
    if (!warned[extra]) {
        warned[extra] = 1;
        fprintf(stderr, "[RIDERS] %s is made like %s, but there is no such rider (a name such as Dana_Creech): it is made like %s\n",
                s_name[extra], s_base[extra], table_name(0) ? (const char *)XBOX_PTR(table_name(0)) : "rider 0");
    }
    return 0;
}

/* Which copy (0-based, so its number is 24 + that) a guest name string is, or -1. */
int Riders_ExtraOf(uint32_t guest_name)
{
    int i;
    read_list();
    for (i = 0; i < s_extra; i++)
        if (!strcmp((const char *)XBOX_PTR(guest_name), s_name[i]))
            return i;
    return -1;
}

/* The name given to copy `extra`. */
const char *Riders_ExtraName(int extra)
{
    return extra >= 0 && extra < s_extra ? s_name[extra] : "";
}

/* QPR2_RIDER_PICK=<name>, the Studio's "Try in game" on a rider: the rider in the player's race setup (+0x40)
 * becomes that one while the quick start goes through the menus (see Vehicles_QuickPick). */
void Riders_QuickPick(void)
{
    const char *wanted = getenv("QPR2_RIDER_PICK");
    uint32_t setup = MEM32(0x001D8634u), number = 0xFFFFFFFFu, i;

    if (!wanted || !*wanted || setup < 0x10000u || setup > 0x3FFFB00u)
        return;
    read_list();
    for (i = 0; i < (uint32_t)s_extra; i++)
        if (same_name(s_name[i], wanted))
            number = BASE_COUNT + i;
    for (i = 0; i < BASE_COUNT && number == 0xFFFFFFFFu; i++) {
        uint32_t n = table_name(i);
        if (n && same_name((const char *)XBOX_PTR(n), wanted))
            number = i;
    }
    if (number == 0xFFFFFFFFu || MEM32(setup + 0x40u) == number)
        return;
    fprintf(stderr, "[RIDERS] %s chosen in place of number %u\n", wanted, MEM32(setup + 0x40u));
    MEM32(setup + 0x40u) = number;
}

/* A copy with a model of its own. The model name in the record (a string object: begin,
 * end and capacity pointers at +8, +0xC, +0x10) is what the game builds its file names from:
 * Characters\<name>\<name>.rom for the race and Frontend\Characters\<name>.rom for the
 * select screen. When the mods' files hold both a folder Characters\<Name> and
 * FrontEnd\Characters\<Name>.rom, the copy's name is its model name; else it keeps its
 * base's (nothing to load that is not there). */
static int exists(const char *folder, const char *path, const char *name, const char *suffix)
{
    char full[512];
    struct stat st;
    snprintf(full, sizeof full, "%s/%s%s%s", folder, path, name, suffix);
    return stat(full, &st) == 0;
}

static void own_model(uint32_t record, int extra)
{
    const char *folder = getenv("RECOMP_FILE_OVERLAY"), *name = s_name[extra];
    uint32_t at, len = (uint32_t)strlen(name);
    if (!folder || !*folder || !exists(folder, "Characters/", name, "") || !exists(folder, "FrontEnd/Characters/", name, ".rom"))
        return;
    at = guest_alloc(len + 1u);
    if (!at)
        return;
    strcpy((char *)XBOX_PTR(at), name);
    MEM32(record + 8u) = at;
    MEM32(record + 0xCu) = at + len + 1u;
    MEM32(record + 0x10u) = at + len + 1u;
    fprintf(stderr, "[RIDERS] %s has a model of its own\n", name);
}

/* Gives the record a text of its own: a string object (begin, end, capacity). */
static void set_text(uint32_t string, const char *value)
{
    uint32_t len = (uint32_t)strlen(value), at = guest_alloc(len + 1u);
    if (!at)
        return;
    strcpy((char *)XBOX_PTR(at), value);
    MEM32(string) = at;
    MEM32(string + 4u) = at + len + 1u;
    MEM32(string + 8u) = at + len + 1u;
}

/* A copy's own ratings and bio, written over what was read from its base's element. A line is
 * "Name.field=value"; a number outside the field's range is brought into it. */
static void own_stats(uint32_t record, int extra)
{
    static const struct { const char *field; uint32_t at; int low, high; } NUMBERS[] = {
        { "skill", 0x18, 1, 7 },      { "ability", 0x4C, 1, 5 },  { "technique", 0x50, 1, 5 },
        { "aggression", 0x54, 1, 5 }, { "strength", 0x58, 1, 5 }, { "weight", 0x30, 1, 999 },
        { "height", 0x2C, 1, 120 },
    };
    const char *folder = getenv("RECOMP_FILE_OVERLAY");
    char path[512], line[256];
    size_t n = strlen(s_name[extra]), k;
    FILE *f;
    if (!folder || !*folder)
        return;
    snprintf(path, sizeof path, "%s/rider_stats.txt", folder);
    f = fopen(path, "r");
    if (!f)
        return;
    while (fgets(line, sizeof line, f)) {
        char *field = line + n + 1, *value;
        line[strcspn(line, "\r\n")] = 0;
        if (strncmp(line, s_name[extra], n) || line[n] != '.' || !(value = strchr(field, '=')))
            continue;
        *value++ = 0;
        if (!strcmp(field, "born"))
            set_text(record + 0x1Cu, value);
        else if (!strcmp(field, "from"))
            set_text(record + 0x38u, value);
        else
            for (k = 0; k < sizeof NUMBERS / sizeof NUMBERS[0]; k++)
                if (!strcmp(field, NUMBERS[k].field)) {
                    int v = atoi(value);
                    v = v < NUMBERS[k].low ? NUMBERS[k].low : v > NUMBERS[k].high ? NUMBERS[k].high : v;
                    MEM32(record + NUMBERS[k].at) = (uint32_t)v;
                    fprintf(stderr, "[RIDERS] %s: own %s %d\n", s_name[extra], field, v);
                }
    }
    fclose(f);
}

/* The sort of the order list (what 0x000A3B00 did for 24, and still does for the
 * game's 24; the copies keep their place behind them). The list starts as 0, 1, 2, ...
 * and a selection sort puts the riders in rising order of
 *   skill * a + (ability + technique + aggression + strength) * b
 * (the two floats at 0x001BEDF8 and 0x001AF354; the record's skill is at +0x18, the four
 * characteristics at +0x4C). Equal keys keep their order. */
static float guest_float(uint32_t address)
{
    float f;
    uint32_t bits = MEM32(address);
    memcpy(&f, &bits, 4);
    return f;
}

static float rider_key(uint32_t manager, uint32_t rider)
{
    uint32_t record = manager + 4u + rider * RECORD, k;
    float key = (float)(int32_t)MEM32(record + 0x18u) * guest_float(0x001BEDF8u);
    for (k = 0; k < 4; k++)
        key += (float)(int32_t)MEM32(record + 0x4Cu + k * 4u) * guest_float(0x001AF354u);
    return key;
}

static void sort_riders(uint32_t manager)
{
    uint32_t order = manager + 0x908u + (uint32_t)s_extra * RECORD, i, j;
    for (i = 0; i < BASE_COUNT + (uint32_t)s_extra; i++)
        MEM32(order + i * 4u) = i;
    for (i = 0; i + 1 < BASE_COUNT; i++) {
        uint32_t best = i;
        for (j = i + 1; j < BASE_COUNT; j++)
            if (rider_key(manager, MEM32(order + j * 4u)) < rider_key(manager, MEM32(order + best * 4u)))
                best = j;
        if (best != i) {
            uint32_t t = MEM32(order + i * 4u);
            MEM32(order + i * 4u) = MEM32(order + best * 4u);
            MEM32(order + best * 4u) = t;
        }
    }
}

/* 0x000A3B00: sort the order list (the manager is ecx). */
void decomp_000A3B00(void)
{
    read_list();
    sort_riders(g_ecx);
    g_esp += 4u;                            /* ret */
}

/* 0x000A3CE0: the rider at place `ARG(0)` of the order list. */
void decomp_000A3CE0(void)
{
    g_eax = MEM32(g_ecx + 0x908u + (uint32_t)s_extra * RECORD + ARG(0) * 4u);
    g_esp += 8u;                            /* ret 4 */
}

/* 0x000A41D0: the rider manager's constructor, for any number of riders. Same steps as
 * the game's with the loops running to the new count; a copy looks up its base rider's
 * element in the XML. */
void decomp_000A41D0(void)
{
    uint32_t self = g_ecx, records = self + 4u, doc, args[4], i, count, saved_esp = g_esp;
    read_list();
    extend_table();
    count = (uint32_t)Riders_Count();
    MEM32(self) = 0x001BEEC4;
    for (i = 0; i < count; i++) {
        uint32_t record = records + i * RECORD;
        MEM32(record) = 0x001BEEA4;
        gcall(sub_000E16A0, record + 8u, 0, NULL);
        gcall(sub_000E16A0, record + 0x1Cu, 0, NULL);
        gcall(sub_000E16A0, record + 0x38u, 0, NULL);
        MEM32(record + 0x4Cu) = MEM32(record + 0x50u) = MEM32(record + 0x54u) = MEM32(record + 0x58u) = 0;
    }
    g_esp -= 0x240;                         /* the XML reader lives on the stack */
    doc = g_esp;
    args[0] = 0x001BEDE4;                   /* Setup\Riders.xml */
    args[1] = 0x34;
    args[2] = MEM32(0x001BEDE0);
    gcall(sub_000F8F90, doc, 3, args);
    gcall(sub_000F9280, doc, 0, NULL);
    for (i = 0; i < count; i++) {
        uint32_t name = i < BASE_COUNT ? table_name(i) : table_name(Riders_BaseNumber((int)i - BASE_COUNT)), found;
        uint32_t record = records + i * RECORD;
        found = name ? gcall(sub_000F7E10, doc, 1, &name) : 0;
        if (found) {
            args[0] = doc;
            args[1] = i;
            gcall(sub_000A4070, record, 2, args);
            args[0] = 0;
            gcall(sub_000F7590, doc, 1, args);
            if (i >= BASE_COUNT) {
                own_model(record, (int)i - BASE_COUNT);
                own_stats(record, (int)i - BASE_COUNT);
            }
        }
    }
    MEM32(self + tail_at()) = 0x40A00000u;  /* 5.0: the default of mStrengthRestoreTime */
    args[0] = 0x001BEEAC;
    args[1] = self + tail_at();
    args[2] = 0xFF7FFFFFu;
    args[3] = 0x7F7FFFFFu;
    gcall(sub_000F79E0, doc, 4, args);
    gcall(sub_000F7550, doc, 0, NULL);
    sort_riders(self);
    gcall(sub_000F7480, doc, 0, NULL);
    g_esp = saved_esp;
    g_eax = self;
    g_esp += 4u;                            /* ret */
}

/* Entry hook of the game's allocator: the rider manager is made bigger (its size is the
 * one the game asks for at a dozen places: 0x968). Returns the size to ask for. */
uint32_t Riders_ManagerSize(uint32_t size)
{
    read_list();
    if (size == MANAGER_SIZE && s_extra > 0)
        return MANAGER_SIZE + (uint32_t)s_extra * (RECORD + 4u);
    return size;
}

uint32_t Riders_OfProfile(void);            /* rider_profile.c */

/* 0x00013900: is rider `index` unlocked in the profile's unlock object (ecx; its mask is
 * at +0x18)? The game's 24 are their bit. A copy is unlocked when its base rider is, unless it
 * is a challenge's prize still to be won (prizes.c). */
void decomp_00013900(void)
{
    uint32_t index = ARG(0);
    read_list();
    if (index >= BASE_COUNT && index == Riders_OfProfile()) {
        g_eax = 1u;                         /* the profile's own rider is always open */
        g_esp += 8u;
        return;
    }
    if (index >= BASE_COUNT && Prizes_Locked(PRIZE_RIDER, Riders_ExtraName((int)index - BASE_COUNT), NULL, 0)) {
        g_eax = 0;
        g_esp += 8u;
        return;
    }
    if (index >= BASE_COUNT)
        index = Riders_BaseNumber((int)index - BASE_COUNT);
    g_eax = (MEM32(g_ecx + 0x18u) >> index) & 1u;
    g_esp += 8u;                            /* ret 4 */
}
