/* A rider is put back on the last dry ground they stood on, on free-roam maps of your own.
 *
 * AC420 says where a rider goes when put back (after deep water, a crash, a fall): ecx is what watches the rider (its first
 * word is the rider), the arguments are where the place (3 numbers) and the way to look (3 axes of 3) are to be written.
 * In a race that is on the driving line. In freestyle it is the nearest box named Respot, or else a start position; a made
 * map has no such boxes, and one near a lake could stand in it: the rider then came off in the water again and again.
 *
 * So the places a quad stood on are kept, one each few metres: all wheels down, level enough, out of the water. The rider
 * goes back to the last of them that is a moment old. Put back twice in a short while, they go further back along the way
 * they came, so nobody is caught at a shore or an edge. With none left the game's own answer stands. */
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#define RECOMP_GENERATED_CODE
#include "recomp/gen/recomp_types.h"
#include "guest.h"
#include "dry_ground.h"
#include "challenges.h"
#include "../render/custom_tracks.h"
#include "../render/water.h"

#define PUT_BACK    0x000AC420u
#define RIDERS      16
#define SPOTS       32
#define APART       8.0f        /* metres between two of them */
#define OLD         0.8f        /* seconds: the very last may be the edge they went over */
#define AGAIN       12.0f       /* put back within this of the last time: further back */
#define FURTHER     3           /* by so many spots */
#define LIFT        0.4f

typedef struct { float at[3], ahead[2], time; } Spot;
typedef struct { uint32_t rider; int count, used; float time, back; Spot spot[SPOTS]; } Trail;

static Trail s_trails[RIDERS];
static Water s_water;
static char s_map[1024];
static uint32_t s_watcher, s_place, s_axes;

static int guest_object(uint32_t at)
{
    return at >= 0x10000u && at < 0x03F00000u;
}

static void follow_map(void)
{
    const char *files = CustomTracks_Files();
    char path[1100];

    if (!files)
        files = "";
    if (!strcmp(files, s_map))
        return;
    snprintf(s_map, sizeof s_map, "%s", files);
    memset(s_trails, 0, sizeof s_trails);
    memset(&s_water, 0, sizeof s_water);
    if (!*files)
        return;
    snprintf(path, sizeof path, "%s/water.txt", files);
    Water_Open(&s_water, path);
}

static Trail *trail_of(uint32_t rider, int make)
{
    int i;

    for (i = 0; i < RIDERS; i++)
        if (s_trails[i].rider == rider)
            return &s_trails[i];
    for (i = 0; make && i < RIDERS; i++)
        if (!s_trails[i].rider) {
            s_trails[i].rider = rider;
            s_trails[i].back = -1000;
            return &s_trails[i];
        }
    return NULL;
}

void DryGround_Step(uint32_t quad, float step, int wheels)
{
    uint32_t rider;
    Trail *t;
    Spot *last;
    float at[3], ahead[3], flat;
    int k;

    follow_map();
    if (!CustomTracks_FreeRoam() || !guest_object(quad) || !(step > 0 && step < 0.5f))
        return;
    rider = G32(quad + 0x48);
    if (!guest_object(rider) || !(t = trail_of(rider, 1)))
        return;
    t->time += step;
    for (k = 0; k < 3; k++) {
        at[k] = GFLOAT(quad + 0x54 + 4 * k);
        ahead[k] = GFLOAT(quad + 0xA0 + 4 * k);
    }
    /* its middle is some half a metre over the ground */
    if (wheels != 15 || !(fabsf(ahead[1]) < 0.35f) || Water_Covers(&s_water, at[0], at[1] - 0.8f, at[2]))
        return;
    flat = hypotf(ahead[0], ahead[2]);
    last = t->count ? &t->spot[t->count - 1] : NULL;
    if (!(flat > 0.5f) || (last && hypotf(at[0] - last->at[0], at[2] - last->at[2]) < APART && fabsf(at[1] - last->at[1]) < APART))
        return;
    if (t->count == SPOTS) {
        memmove(t->spot, t->spot + 1, sizeof t->spot - sizeof t->spot[0]);
        t->count--;
        t->used -= t->used > 0;
    }
    last = &t->spot[t->count++];
    memcpy(last->at, at, sizeof at);
    last->ahead[0] = ahead[0] / flat;
    last->ahead[1] = ahead[2] / flat;
    last->time = t->time;
}

int DryGround_Enter(uint32_t va)
{
    if (va != PUT_BACK)
        return 0;
    s_watcher = g_ecx;
    s_place = G32(g_esp + 4);
    s_axes = G32(g_esp + 8);
    return 1;
}

static void put_down(const Spot *spot)
{
    float x = spot->ahead[0], z = spot->ahead[1];
    float axes[9] = { z, 0, -x, 0, 1, 0, x, 0, z };
    int k;

    for (k = 0; k < 3; k++)
        GFLOAT(s_place + 4 * k) = spot->at[k] + (k == 1 ? LIFT : 0);
    for (k = 0; k < 9; k++)
        GFLOAT(s_axes + 4 * k) = axes[k];
}

int DryGround_Leave(uint32_t va)
{
    Trail *t;
    Spot tower = { 0 };
    const Spot *spot;
    int n;

    if (va != PUT_BACK)
        return 0;
    follow_map();
    if (!CustomTracks_FreeRoam() || !guest_object(s_watcher) || !guest_object(s_place) || !guest_object(s_axes))
        return 1;
    if (Challenges_PutBack(G32(s_watcher), tower.at, tower.ahead)) {
        put_down(&tower);
        return 1;
    }
    if (!(t = trail_of(G32(s_watcher), 0)))
        return 1;
    n = t->count - 1;
    while (n > 0 && t->time - t->spot[n].time < OLD)
        n--;
    if (t->time - t->back < AGAIN && n > t->used - FURTHER)
        n = t->used - FURTHER;
    t->back = t->time;
    t->used = n > 0 ? n : 0;
    t->count = n > 0 ? n + 1 : 0;
    if (n < 0)
        return 1;                       /* the start */
    spot = &t->spot[n];
    put_down(spot);
    if (getenv("QPR2_RACE_LOG"))
        fprintf(stderr, "[BACK] %.1f to %.1f %.1f %.1f, spot %d\n", t->time, spot->at[0], spot->at[1], spot->at[2], n);
    return 1;
}
