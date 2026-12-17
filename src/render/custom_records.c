/* The player's records, for custom maps (see custom_records.h).
 *
 * QPR2_RECORDS_DEBUG=1 writes the game's records to the log whenever they are
 * saved, loaded or reset, and whenever a map's are swapped in or out. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "host.h"
#ifndef _WIN32
#include <sys/stat.h>
#endif
#define RECOMP_GENERATED_CODE
#include "recomp/gen/recomp_types.h"
#include "custom_records.h"

#define RECORDS 0x1D3F0Cu           /* pointer to the game's records object */
#define FREESTYLE_SETUP 0x1DA954u   /* pointer to what Setup\Freestyle.xml holds */

/* from the runtime and vehicles_ext.c */
uint32_t Vehicles_GuestCall(void (*function)(void), uint32_t self, int count, const uint32_t *args);
void sub_000E18A0(void);            /* a game string takes a C string */
void sub_0012B267(void);            /* operator new */

/* A record in the game: a float (seconds, or points), a string (begin, end, end
 * of room, allocator) holding the name, then rider and vehicle numbers. */
#define ENTRY 24u
#define NAME 32
#define TRACKS 19                   /* one object per track slot */
#define PER_TRACK 5
#define FREESTYLE_N 15              /* five times, each gold, silver and bronze */
#define TRIAL_N (TRACKS * PER_TRACK)   /* time trial: the best five of every track slot */
#define NO_TIME 666.66f             /* seconds: the game's time for no time yet */

/* The same as we keep it: names as text, as the game's strings own their memory. */
typedef struct {
    float value;
    char name[NAME];
    uint8_t rider, vehicle;
} Record;

typedef struct {
    Record lap[PER_TRACK];          /* one map, so one block for every slot ... */
    Record trial[PER_TRACK];        /* ... and one time trial list */
    Record freestyle[FREESTYLE_N];
} Map;

typedef struct {                    /* the player's own, while a map's are in */
    Record track[TRACKS][PER_TRACK];
    Record freestyle[FREESTYLE_N];
    Record trial[TRIAL_N];
} Own;

static Map map;
static Own own;
static uint32_t swapped;            /* the records object holding a map's, or 0 */
static char map_folder[64], map_file[1100];
static int unsaved;

static int debug_on(void)
{
    static int on = -1;
    if (on < 0)
        on = getenv("QPR2_RECORDS_DEBUG") != NULL;
    return on;
}

/* ---- the game's records -------------------------------------------------- */

static uint32_t track_entries(uint32_t records, int slot)
{
    return MEM32(records + 0xCu + 4u * (uint32_t)slot) + 8u;
}

static uint32_t freestyle_entries(uint32_t records)
{
    return MEM32(records + 4u) + 4u;
}

static uint32_t trial_entries(uint32_t records)
{
    return MEM32(records + 8u) + 4u;
}

/* Are all the objects there to be read? */
static int ready(uint32_t records)
{
    int s;
    if (!records || !MEM32(records + 4u) || !MEM32(records + 8u))
        return 0;
    for (s = 0; s < TRACKS; s++)
        if (!MEM32(records + 0xCu + 4u * (uint32_t)s))
            return 0;
    return 1;
}

static void read_entries(uint32_t address, Record *to, int count)
{
    int i;
    for (i = 0; i < count; i++, address += ENTRY, to++) {
        uint32_t begin = MEM32(address + 4u), length = MEM32(address + 8u) - begin;
        memset(to, 0, sizeof *to);
        to->value = MEMF(address);
        if (begin && length < NAME)
            memcpy(to->name, (const void *)XBOX_PTR(begin), length);
        to->rider = MEM8(address + 0x14u);
        to->vehicle = MEM8(address + 0x15u);
    }
}

/* Only what differs is written, and a name by the game's own string function,
 * which makes room for it. */
static void write_entries(uint32_t address, const Record *from, int count)
{
    static uint32_t text;           /* a C string in the game's memory, to hand it over */
    int i;
    if (!text) {
        uint32_t size = NAME;
        text = Vehicles_GuestCall(sub_0012B267, 0, 1, &size);
    }
    for (i = 0; i < count; i++, address += ENTRY, from++) {
        Record now;
        read_entries(address, &now, 1);
        MEMF(address) = from->value;
        MEM8(address + 0x14u) = from->rider;
        MEM8(address + 0x15u) = from->vehicle;
        if (text && strcmp(now.name, from->name)) {
            memcpy((void *)XBOX_PTR(text), from->name, NAME);
            Vehicles_GuestCall(sub_000E18A0, address + 4u, 1, &text);
        }
    }
}

static void dump_entries(const char *what, int which, uint32_t address, int count)
{
    int i;
    for (i = 0; i < count; i++) {
        Record r;
        read_entries(address + ENTRY * (uint32_t)i, &r, 1);
        fprintf(stderr, "[RECORDS]   %s %d %d: %.9g '%s' %u %u\n", what, which, i, (double)r.value,
                r.name, r.rider, r.vehicle);
    }
}

void CustomRecords_Log(const char *why)
{
    uint32_t records = MEM32(RECORDS);
    int s;
    if (!debug_on())
        return;
    if (!ready(records)) {
        fprintf(stderr, "[RECORDS] %s: none yet\n", why);
        return;
    }
    fprintf(stderr, "[RECORDS] %s: object %08X, holding %s\n", why, records,
            swapped ? map_folder : "the player's");
    dump_entries("freestyle", 0, freestyle_entries(records), FREESTYLE_N);
    dump_entries("trial", 0, trial_entries(records), TRIAL_N);
    for (s = 0; s < TRACKS; s++)
        dump_entries("track", s, track_entries(records, s), PER_TRACK);
}

/* ---- the file ------------------------------------------------------------ *
 * One record to a line: which list, its place in it, the value, rider, vehicle
 * and the name (to the end of the line). */

static Record *record_of(const char *list, int i)
{
    if (!strcmp(list, "lap") && i >= 0 && i < PER_TRACK)
        return &map.lap[i];
    if (!strcmp(list, "timetrial") && i >= 0 && i < PER_TRACK)
        return &map.trial[i];
    if (!strcmp(list, "freestyle") && i >= 0 && i < FREESTYLE_N)
        return &map.freestyle[i];
    return NULL;
}

/* Reads over the starting records, so a short or damaged file costs only the
 * lines that are not there. */
static void read_file(void)
{
    FILE *file = fopen(map_file, "r");
    char line[128];
    if (!file)
        return;
    while (fgets(line, sizeof line, file)) {
        char list[16], name[NAME] = "";
        int i;
        float value;
        unsigned rider, vehicle;
        Record *r;
        if (sscanf(line, "%15s %d %f %u %u %31[^\r\n]", list, &i, &value, &rider, &vehicle, name) < 5 ||
            !(r = record_of(list, i)) || !(value >= 0.0f))
            continue;
        memset(r, 0, sizeof *r);
        r->value = value;
        r->rider = (uint8_t)rider;
        r->vehicle = (uint8_t)vehicle;
        memcpy(r->name, name, sizeof r->name - 1);
    }
    fclose(file);
}

static void write_list(FILE *file, const char *list, const Record *r, int count)
{
    int i;
    for (i = 0; i < count; i++, r++)
        fprintf(file, "%s %d %.9g %u %u %s\n", list, i, (double)r->value, r->rider, r->vehicle,
                r->name);
}

/* Written beside the old file first, so stopping half way loses nothing. */
static void write_file(void)
{
    char next[1110], folder[1100], *slash;
    FILE *file;
    snprintf(folder, sizeof folder, "%s", map_file);
    slash = strrchr(folder, '/');
    if (slash) {
        *slash = 0;
#ifdef _WIN32
        CreateDirectoryA(folder, NULL);
#else
        mkdir(folder, 0755);
#endif
    }
    snprintf(next, sizeof next, "%s.new", map_file);
    file = fopen(next, "w");
    if (!file) {
        fprintf(stderr, "[RECORDS] cannot write %s\n", next);
        return;
    }
    fprintf(file, "# records of the custom map '%s': list, place, value, rider, vehicle, name\n",
            map_folder);
    write_list(file, "lap", map.lap, PER_TRACK);
    write_list(file, "timetrial", map.trial, PER_TRACK);
    write_list(file, "freestyle", map.freestyle, FREESTYLE_N);
    if (fclose(file)) {
        remove(next);
        return;
    }
#ifdef _WIN32
    if (!MoveFileExA(next, map_file, MOVEFILE_REPLACE_EXISTING))
#else
    if (rename(next, map_file))
#endif
        fprintf(stderr, "[RECORDS] cannot replace %s\n", map_file);
    else
        unsaved = 0;
}

/* ---- the swap ------------------------------------------------------------ */

/* A block every slot holds a copy of: the game writes to the one it races, so
 * a change in any is the map's, and goes to all the others. */
static void gather_slots(uint32_t records, uint32_t (*block)(uint32_t, int), Record *kept)
{
    Record now[PER_TRACK];
    int s, i, other;
    for (s = 0; s < TRACKS; s++) {
        read_entries(block(records, s), now, PER_TRACK);
        for (i = 0; i < PER_TRACK; i++)
            if (memcmp(&kept[i], &now[i], sizeof now[i])) {
                kept[i] = now[i];
                for (other = 0; other < TRACKS; other++)
                    write_entries(block(records, other) + ENTRY * (uint32_t)i, &kept[i], 1);
                unsaved = 1;
            }
    }
}

static uint32_t trial_block(uint32_t records, int slot)
{
    return trial_entries(records) + ENTRY * PER_TRACK * (uint32_t)slot;
}

/* Take what the game has changed since the map's records went in. */
static void gather(uint32_t records)
{
    Record now[FREESTYLE_N];
    read_entries(freestyle_entries(records), now, FREESTYLE_N);
    if (memcmp(map.freestyle, now, sizeof map.freestyle)) {
        memcpy(map.freestyle, now, sizeof map.freestyle);
        unsaved = 1;
    }
    gather_slots(records, track_entries, map.lap);
    gather_slots(records, trial_block, map.trial);
}

/* The player's own records back where they were. */
static void take_out(void)
{
    uint32_t records = MEM32(RECORDS);
    int s;
    if (!swapped)
        return;
    if (records == swapped && ready(records)) {     /* else the game has made new ones */
        gather(records);
        if (unsaved)
            write_file();
        write_entries(freestyle_entries(records), own.freestyle, FREESTYLE_N);
        write_entries(trial_entries(records), own.trial, TRIAL_N);
        for (s = 0; s < TRACKS; s++)
            write_entries(track_entries(records, s), own.track[s], PER_TRACK);
    }
    swapped = 0;
    CustomRecords_Log("the player's are back");
}

/* A record nobody has set, as the game has its own time trial ones: the name
 * and no rider. A time is beaten by being shorter, a stunt by being bigger. */
static void no_record(Record *r, float value)
{
    memset(r, 0, sizeof *r);
    r->value = value;
    strcpy(r->name, "No Record");
    r->rider = r->vehicle = 255;
}

/* What a map starts with: no race records at all (the game's are made up riders
 * on its own tracks, which nobody drove here), and the freestyle targets, which
 * are what there is to play for. */
static void starting_records(uint32_t records)
{
    uint32_t setup = MEM32(FREESTYLE_SETUP);
    int t, i;
    read_entries(freestyle_entries(records), map.freestyle, FREESTYLE_N);
    if (setup)
        for (t = 0; t < FREESTYLE_N / 3; t++)
            read_entries(setup + 0x10u + 0x4Cu * (uint32_t)t, &map.freestyle[3 * t], 3);
    /* in the game's order: best lap, then longest and highest jump, wheelie, bicycle */
    for (i = 0; i < PER_TRACK; i++) {
        no_record(&map.lap[i], i == 0 ? NO_TIME : 0.0f);
        no_record(&map.trial[i], NO_TIME);
    }
}

static void put_in(uint32_t records)
{
    int s;
    read_entries(freestyle_entries(records), own.freestyle, FREESTYLE_N);
    read_entries(trial_entries(records), own.trial, TRIAL_N);
    for (s = 0; s < TRACKS; s++)
        read_entries(track_entries(records, s), own.track[s], PER_TRACK);
    starting_records(records);
    read_file();
    write_entries(freestyle_entries(records), map.freestyle, FREESTYLE_N);
        for (s = 0; s < TRACKS; s++) {
        write_entries(track_entries(records, s), map.lap, PER_TRACK);
        write_entries(trial_block(records, s), map.trial, PER_TRACK);
    }
    swapped = records;
    unsaved = 0;
    CustomRecords_Log("a map's are in");
}

void CustomRecords_Frame(const char *folder, const char *file)
{
    uint32_t records;
    static DWORD written;

    if (swapped && (!folder || strcmp(folder, map_folder)))
        take_out();
    if (!folder)
        return;
    records = MEM32(RECORDS);
    if (swapped && records != swapped)
        swapped = 0;
    if (!swapped) {
        if (!ready(records))
            return;
        snprintf(map_folder, sizeof map_folder, "%s", folder);
        snprintf(map_file, sizeof map_file, "%s", file);
        put_in(records);
    } else {
        gather(records);
        if (unsaved && GetTickCount() - written >= 1000) {
            write_file();
            written = GetTickCount();
        }
    }
}

/* The save is about to be written or read: with the player's own records in,
 * as if no custom map existed. The next frame puts the map's back. */
void CustomRecords_Serialize(void)
{
    take_out();
    CustomRecords_Log("save or load");
}

void CustomRecords_Reset(void)
{
    take_out();
    CustomRecords_Log("reset");
}
