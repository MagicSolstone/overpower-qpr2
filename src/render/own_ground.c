/* See own_ground.h. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#ifdef _WIN32
#include <windows.h>
#endif
#include "custom_tracks.h"
#include "host.h"
#include "live.h"
#include "xbox_memory_layout.h"
#include "own_ground.h"

#define TRACK_NUMBER 0x1D8654u      /* the chosen track */
#define TRACK_TABLE  0x1CCB10u      /* 19 pairs: number, folder name */
#define TRACKS 19

const char *OwnGround_Track(void)
{
    const uint8_t *memory = (const uint8_t *)xbox_GetMemoryOffset();
    uint32_t number = *(const uint32_t *)(memory + TRACK_NUMBER);
    for (int i = 0; i < TRACKS; i++) {
        const uint32_t *pair = (const uint32_t *)(memory + TRACK_TABLE + i * 8);
        if (pair[0] == number && pair[1] >= 0x10000u && pair[1] < 0x4000000u)
            return (const char *)(memory + pair[1]);
    }
    return NULL;
}

/* The chosen track's ground file, "" if it has none. */
static void file_of(char *path, size_t size)
{
    const char *folder = CustomTracks_Files(), *track;
    FILE *f;

    if (folder) {
        snprintf(path, size, "%s/ground.tiles", folder);
        f = fopen(path, "rb");
        if (f) {
            fclose(f);
            return;
        }
    }
    folder = getenv("QPR2_SCENERY");
    track = OwnGround_Track();
    if (folder && *folder && track) {
        snprintf(path, size, "%s/%s.ground", folder, track);
        f = fopen(path, "rb");
        if (f) {
            fclose(f);
            return;
        }
    }
    path[0] = 0;
}

/* The map and track chosen now, as OwnGround.key has them. */
static void wanted_now(char *wanted, size_t size)
{
    const char *track = OwnGround_Track(), *custom = CustomTracks_Files();

    snprintf(wanted, size, "%s|%s", custom ? custom : "", track ? track : "");
}

int OwnGround_Behind(const OwnGround *ground)
{
    char wanted[1024];

    wanted_now(wanted, sizeof wanted);
    return strcmp(wanted, ground->key) != 0;
}

void OwnGround_Follow(OwnGround *ground)
{
    /* looking for the files on every question would cost too much: only when
     * the chosen track or custom map changes */
    char wanted[1024], path[1024];

    wanted_now(wanted, sizeof wanted);
    if (!strcmp(wanted, ground->key))
        return;
    snprintf(ground->key, sizeof ground->key, "%s", wanted);
    file_of(path, sizeof path);
    Ground_Close(&ground->grid);
    ground->version++;
    ground->shadow[0] = 0;
    if (path[0] && Ground_Open(&ground->grid, path)) {
        char *name = strstr(path, "ground.tiles");

        fprintf(stderr, "[GROUND] %u x %u heights, %.2f m apart, from %s\n", ground->grid.columns,
                ground->grid.rows, ground->grid.spacing, path);
        /* the trails lie beside a tiled ground, under the same name */
        if (name) {
            memcpy(name, "ground.roads", 12);
            if (Roads_Open(&ground->grid.roads, path))
                fprintf(stderr, "[GROUND] %u pieces of trail\n", ground->grid.roads.segments);
            /* and so do its shadows: "shadow" is a letter longer than "tiles" */
            snprintf(ground->shadow, sizeof ground->shadow, "%.*sground.shadow", (int)(name - path), path);
            snprintf(name, sizeof path - (size_t)(name - path), "water.txt");
            Water_Open(&ground->grid.water, path);
        }
    }
}

/* Direct3D 11 draws no ground of our own. The launcher starts Vulkan when a large
 * map is installed, so this is for a PC where Vulkan would not start, or a game
 * started some other way: say so while the track loads, before anyone rides on
 * ground they cannot see. */
static void warn_unseen(const OwnGround *ground)
{
    static int told;

    if (told || !ground->grid.n || !Live_GroundUnseen())    /* n: a tiled ground */
        return;
    told = 1;
    fprintf(stderr, "[GROUND] this map's ground is not drawn with Direct3D 11\n");
#ifdef _WIN32
    MessageBoxA(NULL,
                "This is a large map, and only the Vulkan renderer draws its ground.\n\n"
                "The game is using Direct3D 11, so the ground will be INVISIBLE.\n"
                "Choose Vulkan in the launcher (and update your graphics driver if it would not start), "
                "or pick another track.",
                "QPR2: this map needs Vulkan", MB_OK | MB_ICONWARNING | MB_TOPMOST | MB_SETFOREGROUND);
#endif
}

OwnGround *OwnGround_Get(void)
{
    static OwnGround ground;
    unsigned was = ground.version;

    OwnGround_Follow(&ground);
    if (ground.version != was)
        warn_unseen(&ground);
    return &ground;
}
