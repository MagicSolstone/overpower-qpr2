/* Your own animations (the Studio's Animations page). A PC addition, not game code.
 *
 * RIDING MOVES. The game has no animation for a wheelie, for two wheels or for a jump without a trick: while riding
 * it adds up small changes (0x00029DB0: steering, the lean back or forward, the lean to a side, a landing), each a
 * file whose keys are scrubbed by how far. This adds one more layer: while a rider is in one of the situations of
 * MOVE below and there is a file for it,
 *
 *     Animations/Vehicle/<vehicle>/Riding/<move>.cuban     that vehicle's own, for whoever rides it
 *     Animations/Riding/<move>.cuban                       for every vehicle
 *
 * the rider blends into that animation, which goes round at 20 keys a second, and blends back afterwards. The file
 * holds whole poses (flag 0). The blending is done here: each rider has an animation slot of its own past the
 * game's 98, whose second key is written anew every step with the change that leads from sitting to the wanted
 * pose, and the game's own mixer adds it on (docs/animation-format.md, "Riding moves").
 *
 * OWN TRICKS. A trick is one of 28 records (0x30 bytes, made from Setup\Tricks.xml), its rider animation a file in
 * Animations/Stunts, which the file overlay already serves from the mods. What a new animation needs besides
 * (its speed, where it is held, whether the vehicle moves too, its name and points) is in
 *
 *     Animations/tricks.txt  and  Animations/Vehicle/<vehicle>/tricks.txt     (the player's vehicle; read second)
 *
 * one line a trick: "Superman speed=0.67 flags=0 loop=4 loopexit=4 points=1500 hold=100 level=1 bike=1 title=Text".
 * It is read as each race loads, over what the game's own file says. bike=1: the vehicle's movement is
 * Animations[/Vehicle/<vehicle>]/Stunts/<trick>_vehicle.cuban (one bone).
 *
 * QPR2_MOVE_SHOW=wheelie or =trick:Superman ("Try in game"): the riders keep doing that. */
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "../render/host.h"
#define RECOMP_GENERATED_CODE
#include "recomp/gen/recomp_types.h"
#include "recomp/gen/recomp_funcs.h"
#include "guest.h"
#include "../render/cameras.h"
#include "moves_ext.h"
#include "dry_ground.h"

#define ARG(n) MEM32(g_esp + 4u + 4u * (n))
#define ANIMS 0x001D3ED0u           /* global: the animation database (count, slots) */
#define CLIP_NOW 0x001DFAB8u        /* global: the clip its makers are working on */
#define GAME_SLOTS 98u
#define SLOT 0x2Cu
#define RIDERS 8
#define RIDER_SLOTS GAME_SLOTS                  /* 98..105 */
#define BIKE_SLOTS (GAME_SLOTS + RIDERS)        /* 106..127: a clip's number is a signed byte */
#define ALL_SLOTS 128u
#define BIKES ((int)(ALL_SLOTS - BIKE_SLOTS))
#define BONES 31
#define TRICKS 28
#define TRICK_SIZE 0x30u
#define KEYS_PER_SECOND 20.0f
#define BLEND_TIME 0.28f            /* s: into a move, from one to another, and out */
#define LEAN_BACK 2u

typedef struct { float q[BONES][4], root[3]; } Pose;
typedef struct { int keys, bones; float *q, *p; } Move;        /* q[key][bone][4], p[key][3] */

enum { WHEELIE, TWO_WHEELS, TWO_WHEELS_RIGHT, NOSE, AIR, BOOST, STILL, MOVES };
static const char *const MOVE[MOVES] = { "wheelie", "two_wheels", "two_wheels_right", "nose", "air", "boost", "still" };
/* how long it has to last before the rider answers, s */
static const float PATIENCE[MOVES] = { 0.12f, 0.12f, 0.12f, 0.12f, 0.30f, 0.05f, 0.8f };

/* ---- files ------------------------------------------------------------------------------------ */

static uint32_t u32(const uint8_t *at)
{
    return at[0] | at[1] << 8 | at[2] << 16 | (uint32_t)at[3] << 24;
}

static float f32(const uint8_t *at)
{
    uint32_t w = u32(at);
    float f;

    memcpy(&f, &w, sizeof f);
    return f;
}

static uint32_t entry(const uint8_t *table, uint32_t bits, uint32_t i)
{
    return bits == 8 ? table[i] : bits == 16 ? table[2 * i] | (uint32_t)table[2 * i + 1] << 8 : u32(table + 4 * i);
}

static void drop(Move *move)
{
    free(move->q);
    free(move->p);
    memset(move, 0, sizeof *move);
}

/* A .cuban file with whole poses (docs/animation-format.md). 0 when it is not one. */
int Moves_Parse(const uint8_t *data, size_t size, int bones, struct MoveKeys *out)
{
    uint32_t n, pbits, qbits, a, b, count, pad, k, bone;
    size_t need;
    const uint8_t *pos, *quat, *ptab, *qtab;
    Move move;

    memset(&move, 0, sizeof move);
    if (size < 44 || memcmp(data, "CUBAN 1.02", 11) || u32(data + 16) != (uint32_t)bones || u32(data + 24) & 1)
        return 0;
    n = u32(data + 20);
    pbits = u32(data + 28), qbits = u32(data + 32), a = u32(data + 36), b = u32(data + 40);
    if (n < 1 || n > 4000 || a < 1 || a > 200000 || b < 1 || b > 200000
        || (pbits != 8 && pbits != 16 && pbits != 32) || (qbits != 8 && qbits != 16 && qbits != 32))
        return 0;
    count = n * (uint32_t)bones;
    pad = (4 - count % 4) % 4;                      /* in entries, as the game's loader has it */
    need = 44 + 12 * (size_t)a + 16 * (size_t)b + count * (size_t)(pbits / 8) + count * (size_t)(qbits / 8);
    if (size < need)
        return 0;
    if (size < need + pad * (pbits / 8))            /* a file without that padding */
        pad = 0;
    pos = data + 44, quat = pos + 12 * a, ptab = quat + 16 * b, qtab = ptab + (count + pad) * (pbits / 8);
    move.keys = (int)n, move.bones = bones;
    move.q = malloc(count * 4 * sizeof(float));
    move.p = malloc(n * 3 * sizeof(float));
    if (!move.q || !move.p) {
        drop(&move);
        return 0;
    }
    for (bone = 0; bone < (uint32_t)bones; bone++)
        for (k = 0; k < n; k++) {
            uint32_t pi = entry(ptab, pbits, bone * n + k), qi = entry(qtab, qbits, bone * n + k), i;
            float *q = move.q + 4 * (k * (uint32_t)bones + bone), length = 0;

            if (pi >= a || qi >= b) {
                drop(&move);
                return 0;
            }
            for (i = 0; i < 4; i++) {
                q[i] = f32(quat + 16 * qi + 4 * i);
                length += q[i] * q[i];
            }
            if (!(length > 0.5f && length < 2)) {   /* catches anything that is no number, too */
                drop(&move);
                return 0;
            }
            for (i = 0; i < 4; i++)
                q[i] /= sqrtf(length);
            for (i = 0; i < 3 && !bone; i++) {
                move.p[3 * k + i] = f32(pos + 12 * pi + 4 * i);
                if (!(fabsf(move.p[3 * k + i]) < 100)) {
                    drop(&move);
                    return 0;
                }
            }
        }
    memcpy(out, &move, sizeof move);
    return 1;
}

static int load(const char *path, int bones, Move *move)
{
    FILE *file = fopen(path, "rb");
    uint8_t *data;
    long size;
    int good = 0;

    memset(move, 0, sizeof *move);
    if (!file)
        return 0;
    fseek(file, 0, SEEK_END);
    size = ftell(file);
    fseek(file, 0, SEEK_SET);
    data = size > 0 && size < 32 << 20 ? malloc((size_t)size) : NULL;
    if (data && fread(data, 1, (size_t)size, file) == (size_t)size)
        good = Moves_Parse(data, (size_t)size, bones, (struct MoveKeys *)move);
    free(data);
    fclose(file);
    fprintf(stderr, "[MOVES] %s: %s\n", path, good ? "loaded" : "not an animation this can play");
    return good;
}

static const char *folder(void)
{
    const char *overlay = getenv("RECOMP_FILE_OVERLAY");

    return overlay && *overlay ? overlay : NULL;
}

/* ---- rotations: x y z w --------------------------------------------------------------------- */

static void times(float *out, const float *a, const float *b)
{
    float x = a[3] * b[0] + a[0] * b[3] + a[1] * b[2] - a[2] * b[1];
    float y = a[3] * b[1] + a[1] * b[3] + a[2] * b[0] - a[0] * b[2];
    float z = a[3] * b[2] + a[2] * b[3] + a[0] * b[1] - a[1] * b[0];
    float w = a[3] * b[3] - a[0] * b[0] - a[1] * b[1] - a[2] * b[2];

    out[0] = x, out[1] = y, out[2] = z, out[3] = w;
}

static void between(float *out, const float *a, const float *b, float t)
{
    float dot = a[0] * b[0] + a[1] * b[1] + a[2] * b[2] + a[3] * b[3], from = 1 - t, to = t, length = 0;
    int i;

    if (dot < 0)
        dot = -dot, to = -t;
    if (dot < 0.9995f) {
        float angle = acosf(dot), s = sinf(angle);

        from = sinf((1 - t) * angle) / s;
        to = (to < 0 ? -1 : 1) * sinf(t * angle) / s;
    }
    for (i = 0; i < 4; i++) {
        out[i] = a[i] * from + b[i] * to;
        length += out[i] * out[i];
    }
    length = sqrtf(length);
    for (i = 0; i < 4; i++)
        out[i] = length > 0.0001f ? out[i] / length : i == 3;
}

/* The bone on the other side (atvrider.skel's "mirror" lines). */
static int other_side(int bone)
{
    return bone >= 7 && bone <= 14 ? bone + 8 : bone >= 15 && bone <= 22 ? bone - 8
         : bone >= 23 && bone <= 26 ? bone + 4 : bone >= 27 && bone <= 30 ? bone - 4 : bone;
}

static void sample(const Move *move, float seconds, int mirrored, Pose *out)
{
    float at = fmodf(seconds * KEYS_PER_SECOND, (float)(move->keys > 1 ? move->keys - 1 : 1)), part;
    int k = (int)at, next, bone, i;

    if (k > move->keys - 1)
        k = move->keys - 1;
    next = k + 1 < move->keys ? k + 1 : k;
    part = at - (float)k;
    for (bone = 0; bone < BONES; bone++) {
        int from = mirrored ? other_side(bone) : bone;

        between(out->q[bone], move->q + 4 * (k * BONES + from), move->q + 4 * (next * BONES + from), part);
        if (mirrored) {
            out->q[bone][1] = -out->q[bone][1];
            out->q[bone][2] = -out->q[bone][2];
        }
    }
    for (i = 0; i < 3; i++)
        out->root[i] = move->p[3 * k + i] * (1 - part) + move->p[3 * next + i] * part;
    if (mirrored)
        out->root[0] = -out->root[0];
}

/* ---- the moves there are: read once a race ------------------------------------------------------- */

#define SETS (RIDERS + 1)           /* [0] for every vehicle, then one a vehicle in the race */
static struct { char vehicle[40]; int read; Move move[MOVES]; } s_set[SETS];

static void forget_sets(void)
{
    int i, m;

    for (i = 0; i < SETS; i++) {
        for (m = 0; m < MOVES; m++)
            drop(&s_set[i].move[m]);
        s_set[i].read = 0;
        s_set[i].vehicle[0] = 0;
    }
}

static int plain_name(const char *name)
{
    return *name && !strchr(name, '/') && !strchr(name, '\\') && !strstr(name, "..");
}

static int set_of(const char *vehicle)
{
    char path[1200];
    int i, m;

    for (i = *vehicle ? 1 : 0; i < SETS && s_set[i].read && strcmp(s_set[i].vehicle, vehicle); i++)
        if (!*vehicle)
            break;
    if (i >= SETS)
        return -1;
    if (s_set[i].read)
        return i;
    s_set[i].read = 1;
    snprintf(s_set[i].vehicle, sizeof s_set[i].vehicle, "%s", vehicle);
    if (folder() && (!*vehicle || plain_name(vehicle)))
        for (m = 0; m < MOVES; m++) {
            if (*vehicle)
                snprintf(path, sizeof path, "%s/Animations/Vehicle/%s/Riding/%s.cuban", folder(), vehicle, MOVE[m]);
            else
                snprintf(path, sizeof path, "%s/Animations/Riding/%s.cuban", folder(), MOVE[m]);
            load(path, BONES, &s_set[i].move[m]);
        }
    return i;
}

/* The animation for a situation on this vehicle; a right side without its own is the left one mirrored. */
static const Move *move_for(const char *vehicle, int situation, int *mirrored)
{
    int own = *vehicle ? set_of(vehicle) : -1, all = set_of(""), i;

    *mirrored = 0;
    for (i = 0; i < 2; i++) {
        int set = i ? all : own;

        if (set < 0)
            continue;
        if (s_set[set].move[situation].keys)
            return &s_set[set].move[situation];
        if (situation == TWO_WHEELS_RIGHT && s_set[set].move[TWO_WHEELS].keys) {
            *mirrored = 1;
            return &s_set[set].move[TWO_WHEELS];
        }
    }
    return NULL;
}

/* ---- animation slots ------------------------------------------------------------------------------- */

static int guest_object(uint32_t at)
{
    return at >= 0x10000u && at < 0x03FFF000u;
}

static uint32_t slot_at(uint32_t id)
{
    uint32_t anims = MEM32(ANIMS), slots = guest_object(anims) ? MEM32(anims + 4u) : 0;

    return guest_object(slots) && MEM32(anims) > id ? slots + id * SLOT : 0;
}

/* A filled slot of `keys` keys with one palette entry for each key and bone. extra: one more key, the base pose. */
static uint32_t make_slot(uint32_t id, int bones, int keys, int extra)
{
    uint32_t at = slot_at(id), count = (uint32_t)(bones * (keys + (extra ? 1 : 0))), i, buffer;
    uint32_t bytes = count * (16u + 12u + 4u + 4u);

    if (!at)
        return 0;
    if (MEM32(at)) {                        /* what it held (the game frees and clears them all after a race) */
        uint32_t old = MEM32(at);

        Vehicles_GuestCall(sub_0012B21C, 0, 1, &old);
    }
    memset((void *)XBOX_PTR(at), 0, SLOT);
    buffer = Vehicles_GuestCall(sub_0012B267, 0, 1, &bytes);
    if (!buffer)
        return 0;
    memset((void *)XBOX_PTR(buffer), 0, bytes);
    MEM32(at) = buffer;
    MEM32(at + 4u) = bytes;
    MEM32(at + 0x10u) = buffer;                                     /* rotations */
    MEM32(at + 0x08u) = buffer + 16u * count;                       /* positions */
    MEM32(at + 0x14u) = buffer + 28u * count;                       /* which rotation */
    MEM32(at + 0x0Cu) = buffer + 32u * count;                       /* which position */
    MEM8(at + 0x18u) = extra ? 1 : 0;
    MEM8(at + 0x19u) = (uint8_t)bones;
    MEM16(at + 0x1Au) = (uint16_t)keys;
    MEM32(at + 0x1Cu) = MEM32(at + 0x20u) = count;
    MEM8(at + 0x24u) = MEM8(at + 0x25u) = 32;
    MEM32(at + 0x28u) = 1;
    for (i = 0; i < count; i++) {
        MEM32(MEM32(at + 0x14u) + 4u * i) = MEM32(MEM32(at + 0x0Cu) + 4u * i) = i;
        MEMF(buffer + 16u * i + 12u) = 1;
    }
    return at;
}

/* Key `k` of bone `bone` in a slot (k: its number of keys = the base pose). */
static int read_key(uint32_t id, int bone, int k, float *q, float *p)
{
    uint32_t at = slot_at(id), keys, i, n, qi, pi;

    if (!at || !MEM32(at + 0x28u) || !MEM32(at) || MEM8(at + 0x19u) <= bone)
        return 0;
    keys = MEM16(at + 0x1Au);
    n = (uint32_t)k < keys ? (uint32_t)bone * keys + (uint32_t)k : keys * MEM8(at + 0x19u) + (uint32_t)bone;
    qi = entry((const uint8_t *)XBOX_PTR(MEM32(at + 0x14u)), MEM8(at + 0x25u), n);
    pi = entry((const uint8_t *)XBOX_PTR(MEM32(at + 0x0Cu)), MEM8(at + 0x24u), n);
    for (i = 0; i < 4; i++)
        q[i] = MEMF(MEM32(at + 0x10u) + 16u * qi + 4u * i);
    for (i = 0; i < 3; i++)
        p[i] = MEMF(MEM32(at + 0x08u) + 12u * pi + 4u * i);
    return 1;
}

/* ---- each rider ------------------------------------------------------------------------------------ */

static struct {
    uint32_t rider;
    int situation, wanted, mirrored;        /* -1: none */
    float lasting, playing, weight, fade;   /* wanted for so long; the move's own clock; 0 to 1; from `from` to it, 0 to 1 */
    const Move *move;
    Pose from, now;
    float ground[3];                        /* up, as the vehicle last stood on all four wheels; 0s: not yet */
    int seated;                             /* `seat` is known */
    Pose seat;                              /* sitting: the lean back's first key on its base pose */
} s_rider[RIDERS];
static int s_riders, s_there;               /* s_there: there is some move at all, looked at once a race */
static float s_dim = 1;                     /* how much of the game's own leaning the rider now being posed gets */
static uint32_t s_posed;                    /* that rider, between enter and leave */
static float s_step;

static struct { uint32_t quad; float left; } s_boost[RIDERS];

static const char *show(void);
static int wheels_down(uint32_t quad);

static uint32_t player_quad(void)
{
    QuadPlace quads[GAME_QUADS];
    int count = Quads_Read(quads), i;

    for (i = 0; i < count; i++)
        if (quads[i].player)
            return quads[i].body;
    return 0;
}

/* "Try in game" with a trick: the player's vehicle jumps by itself, wherever it is, so that the trick is seen. */
#define HOP_EVERY 2.5f              /* s on its wheels */
#define HOP_TIME 0.1f
#define HOP_GRAVITY 19.7f           /* m/s2, from how high it says a jump was */
static float s_hop_air = 1.5f;       /* s in the air: what the trick needs (show_trick) */

static void hop(uint32_t quad, float step)
{
    static float down, up;
    uint32_t race = G32(quad + 0x48);

    race = guest_object(race) ? G32(race + 0x48) : 0;
    if (!(step > 0 && step < 0.5f) || !guest_object(race) || G32(race + 0x254) != 2)     /* the race runs */
        return;
    down = wheels_down(quad) == 15 ? down + step : 0;
    if (down > HOP_EVERY) {
        down = 0;
        up = HOP_TIME;
    }
    if (up > 0) {                           /* the body's sum of forces and its mass, as the boost pads have it */
        GFLOAT(quad + 0x4C + 0xE4) += s_hop_air * HOP_GRAVITY / 2 / HOP_TIME * GFLOAT(quad + 0x4C + 0x110);
        up -= step;
    }
}

/* QPR2_BIG_HOP=up,forward (m/s): the player's vehicle is thrown so whenever it has been on its wheels for a second: far and high
 * jumps, for looking at large maps from the air. */
static void big_hop(uint32_t quad, float step)
{
    static float up = -1, along, down, left;
    uint32_t race = G32(quad + 0x48);
    int k;

    if (up < 0) {
        const char *how = getenv("QPR2_BIG_HOP");
        up = 0;
        if (how)
            sscanf(how, "%f,%f", &up, &along);
    }
    race = up > 0 && guest_object(race) ? G32(race + 0x48) : 0;
    if (!(step > 0 && step < 0.5f) || !guest_object(race) || G32(race + 0x254) != 2)
        return;
    down = wheels_down(quad) > 0 ? down + step : 0;
    if (down > 1) {
        down = 0;
        left = HOP_TIME;
        fprintf(stderr, "[MOVES] thrown %.0f m/s up\n", up);
    }
    if (left > 0) {
        for (k = 0; k < 3; k++)
            GFLOAT(quad + 0x4C + 0xE0 + 4 * k) += (k == 1 ? up : along * GFLOAT(quad + 0xA0 + 4 * k)) / HOP_TIME * GFLOAT(quad + 0x4C + 0x110);
        left -= step;
    }
}

/* QPR2_RACE_LOG=1: once a second in a race (3: ten times), where each vehicle is and what drives it: does a made map let the computer
 * riders round (tools/watch_race.py reads it). */
static void race_log(uint32_t quad, float step)
{
    static struct { uint32_t quad; float left, time; } seen[RIDERS];
    static int on = -1;
    uint32_t race = G32(quad + 0x48);
    int i;

    if (on < 0)
        on = getenv("QPR2_RACE_LOG") ? atoi(getenv("QPR2_RACE_LOG")) : 0;
    race = on && guest_object(race) ? G32(race + 0x48) : 0;
    if (!(step > 0 && step < 0.5f) || !guest_object(race) || G32(race + 0x254) != 2)
        return;
    for (i = 0; i < RIDERS && seen[i].quad && seen[i].quad != quad; i++)
        ;
    if (i == RIDERS)
        return;
    seen[i].quad = quad;
    seen[i].time += step;
    if (on > 1 && quad == player_quad())        /* 2: each step of the player's, with its speed */
        fprintf(stderr, "[STEP] %.3f %.2f %.2f %.2f points %.2f %.2f %.2f speed %.1f\n", seen[i].time, GFLOAT(quad + 0x54),
                GFLOAT(quad + 0x58), GFLOAT(quad + 0x5C), GFLOAT(quad + 0xA0), GFLOAT(quad + 0xA4), GFLOAT(quad + 0xA8), GFLOAT(quad + 0x688));
    if ((seen[i].left -= step) > 0)
        return;
    seen[i].left = on == 3 ? 0.1f : 1;
    fprintf(stderr, "[RACE] %.1f %d%s %.1f %.1f %.1f wheels %d\n", seen[i].time, i, quad == player_quad() ? "p" : "", GFLOAT(quad + 0x54),
            GFLOAT(quad + 0x58), GFLOAT(quad + 0x5C), wheels_down(quad));
}

/* 0x0001C150, once a step for each quad: is it boosting? */
void Moves_QuadStep(void)
{
    uint32_t quad = g_ecx, controls = G32(g_esp + 4);
    int i, spare = 0;

    if (!strncmp(show(), "trick:", 6) && guest_object(quad) && quad == player_quad())
        hop(quad, GFLOAT(g_esp + 8));
    if (guest_object(quad) && quad == player_quad())
        big_hop(quad, GFLOAT(g_esp + 8));
    if (guest_object(quad)) {
        race_log(quad, GFLOAT(g_esp + 8));
        DryGround_Step(quad, GFLOAT(g_esp + 8), wheels_down(quad));
    }
    if (!s_there || !guest_object(quad) || !guest_object(controls))
        return;
    for (i = 0; i < RIDERS && s_boost[i].quad != quad; i++)
        if (s_boost[i].left <= 0)
            spare = i;
    if (i == RIDERS)
        i = spare;
    s_boost[i].quad = quad;
    s_boost[i].left = G32(controls + 0x2C) && GFLOAT(quad + 0x1114) > 0 ? 0.15f : s_boost[i].left - GFLOAT(g_esp + 8);
}

static const char *show(void)
{
    static const char *shown;

    if (!shown) {
        shown = getenv("QPR2_MOVE_SHOW");
        if (!shown)
            shown = "";
    }
    return shown;
}

/* The wheels that touch the ground, front left first; -1 when that is not known. 0x00074030 reads them so. */
static int wheels_down(uint32_t quad)
{
    uint32_t springs = guest_object(quad) ? G32(quad + 0x650) : 0;

    if (!guest_object(springs))
        return -1;
    return (G32(springs + 0xBC) == 1) | (G32(springs + 0x1D0) == 1) << 1 | (G32(springs + 0x2E4) == 1) << 2
         | (G32(springs + 0x3F8) == 1) << 3;
}

#define TILT_BEGINS 0.10f           /* 6 degrees from the ground it stood on, before two wheels in the air are a wheelie... */
#define TILT_ENDS 0.04f

/* How far the vehicle's nose (or its right side) is up from the ground it last stood on, as a sine. On rough ground and over
 * crests two wheels leave the ground all the time with the vehicle level; a rider must not take that for a wheelie. */
static float tilt(const float *ground, uint32_t quad, int sideways)
{
    float up[3], way[3], right[3];
    int i;

    for (i = 0; i < 3; i++) {
        up[i] = GFLOAT(quad + 0x94 + 4 * i);
        way[i] = GFLOAT(quad + 0xA0 + 4 * i);
    }
    if (sideways) {
        for (i = 0; i < 3; i++)
            right[i] = up[(i + 1) % 3] * way[(i + 2) % 3] - up[(i + 2) % 3] * way[(i + 1) % 3];
        memcpy(way, right, sizeof way);
    }
    return way[0] * ground[0] + way[1] * ground[1] + way[2] * ground[2];
}

static int situation_of(int r, uint32_t quad)
{
    float *ground = s_rider[r].ground;
    int down = wheels_down(quad), i;

    for (i = 0; i < MOVES; i++)
        if (!strcmp(show(), MOVE[i]))
            return i;
    if (down == 15)
        for (i = 0; i < 3; i++)
            ground[i] = GFLOAT(quad + 0x94 + 4 * i);
#define TILTED(which) (s_rider[r].situation == (which) ? TILT_ENDS : TILT_BEGINS)
    switch (down) {
    case 0:  return AIR;
    case 12: return tilt(ground, quad, 0) > TILTED(WHEELIE) ? WHEELIE : -1;                     /* both rear wheels */
    case 5:  return tilt(ground, quad, 1) > TILTED(TWO_WHEELS) ? TWO_WHEELS : -1;               /* both left ones */
    case 10: return tilt(ground, quad, 1) < -TILTED(TWO_WHEELS_RIGHT) ? TWO_WHEELS_RIGHT : -1;
    case 3:  return tilt(ground, quad, 0) < -TILTED(NOSE) ? NOSE : -1;
    case -1: return -1;
    }
    for (i = 0; i < RIDERS; i++)
        if (s_boost[i].quad == quad && s_boost[i].left > 0)
            return BOOST;
    return down == 15 && GFLOAT(quad + 0x688) < 0.6f && GFLOAT(quad + 0x688) > -0.6f ? STILL : -1;
}

static const char *vehicle_of(uint32_t quad)
{
    uint32_t record = guest_object(quad) ? G32(quad + 0xEE0) : 0, name = guest_object(record) ? G32(record + 0x18) : 0;

    return guest_object(name) ? (const char *)XBOX_PTR(name) : "";
}

/* QPR2_MOVE_LOG=1: each situation as it begins, beside how the vehicle is tilted. */
static void log_situation(int r, uint32_t quad, int now)
{
    static int wanted = -1;

    if (wanted < 0)
        wanted = getenv("QPR2_MOVE_LOG") != NULL;
    if (wanted && now >= 0)
        fprintf(stderr, "[MOVES] rider %d on %s: %s, nose %.2f, right %.2f from the ground, wheels %d\n", r, vehicle_of(quad), MOVE[now],
                tilt(s_rider[r].ground, quad, 0), tilt(s_rider[r].ground, quad, 1), wheels_down(quad));
}

static int rider_number(uint32_t rider)
{
    int i;

    for (i = 0; i < s_riders; i++)
        if (s_rider[i].rider == rider)
            return i;
    if (s_riders == RIDERS)
        return -1;
    memset(&s_rider[i], 0, sizeof s_rider[i]);
    s_rider[i].rider = rider;
    s_rider[i].situation = s_rider[i].wanted = -1;
    return s_riders++;
}

static void read_seat(int r)
{
    float key[4], base[4], p[3], q[3];
    int bone, i;

    for (bone = 0; bone < BONES; bone++) {
        uint32_t at = slot_at(LEAN_BACK);

        if (!at || !read_key(LEAN_BACK, bone, 0, key, p) || !read_key(LEAN_BACK, bone, MEM16(at + 0x1Au), base, q))
            return;
        times(s_rider[r].seat.q[bone], key, base);
        for (i = 0; i < 3 && !bone; i++)
            s_rider[r].seat.root[i] = p[i] + q[i];
    }
    s_rider[r].seated = 1;
}

/* Before the game's own riding layers for one rider: where in a move that rider is. */
static void before_layers(void)
{
    uint32_t rider = g_ecx, owner, quad;
    float step = GFLOAT(g_esp + 4);
    int r, now, mirrored = 0, i, bone;
    const Move *move;
    Pose target;

    s_posed = 0;
    s_dim = 1;
    if (!s_there || !guest_object(rider) || (r = rider_number(rider)) < 0)
        return;
    /* the game leaves this out while the rider is off the quad or doing a trick: then the move starts afresh after it */
    if (G32(rider + 0x278) || (G32(rider + 0x49C) && (int32_t)G32(rider + 0x48C) < 5)) {
        s_rider[r].weight = 0;
        s_rider[r].situation = s_rider[r].wanted = -1;
        return;
    }
    if (!(step > 0 && step < 0.5f))
        return;
    owner = G32(rider + 0x478);
    quad = guest_object(owner) ? G32(owner + 0x3C) : 0;
    now = situation_of(r, quad);
    if (now != s_rider[r].wanted) {
        s_rider[r].wanted = now;
        s_rider[r].lasting = 0;
    }
    s_rider[r].lasting += step;
    if (now != s_rider[r].situation && (now < 0 ? s_rider[r].lasting > 0.08f : s_rider[r].lasting > PATIENCE[now])) {
        s_rider[r].situation = now;
        log_situation(r, quad, now);
        move = now >= 0 ? move_for(vehicle_of(quad), now, &mirrored) : NULL;
        if (move) {
            s_rider[r].move = move;
            s_rider[r].mirrored = mirrored;
            s_rider[r].playing = 0;
            s_rider[r].from = s_rider[r].now;
            s_rider[r].fade = s_rider[r].weight > 0 ? 0.0f : 1.0f;
        } else {
            s_rider[r].situation = -1;      /* nothing for it: as if riding along */
        }
    }
    s_rider[r].weight += (s_rider[r].situation >= 0 ? step : -step) / BLEND_TIME;
    if (s_rider[r].weight > 1)
        s_rider[r].weight = 1;
    if (!(s_rider[r].weight > 0) || !s_rider[r].move) {
        s_rider[r].weight = 0;
        return;
    }
    s_rider[r].playing += step;
    s_rider[r].fade = s_rider[r].fade + step / BLEND_TIME < 1 ? s_rider[r].fade + step / BLEND_TIME : 1;
    sample(s_rider[r].move, s_rider[r].playing, s_rider[r].mirrored, &target);
    if (s_rider[r].fade < 1) {
        float t = s_rider[r].fade * s_rider[r].fade * (3 - 2 * s_rider[r].fade);

        for (bone = 0; bone < BONES; bone++)
            between(target.q[bone], s_rider[r].from.q[bone], target.q[bone], t);
        for (i = 0; i < 3; i++)
            target.root[i] = s_rider[r].from.root[i] * (1 - t) + target.root[i] * t;
    }
    s_rider[r].now = target;
    if (!s_rider[r].seated)
        read_seat(r);
    if (!s_rider[r].seated)
        return;
    s_posed = rider;
    s_step = step;
    s_dim = 1 - s_rider[r].weight * s_rider[r].weight * (3 - 2 * s_rider[r].weight);
}

/* 0x000FA610 sets how far a scrubbed layer goes: the leans make room for the move. */
static void dim_lean(void)
{
    uint32_t clip = MEM32(CLIP_NOW), id;

    if (!s_posed || !guest_object(clip))
        return;
    id = MEM8(clip);
    if (id == 0 || id == 2 || id == 3)
        MEMF(g_esp + 0xCu) *= s_dim;
}

/* After them: the move, as one more layer. */
static void after_layers(void)
{
    uint32_t rider = s_posed, clip, slot, rotations, places, arg;
    float w = 1 - s_dim, still[4] = { 0, 0, 0, 1 };
    int r, bone, i;

    s_posed = 0;
    s_dim = 1;
    if (!rider || (r = rider_number(rider)) < 0)
        return;
    slot = slot_at(RIDER_SLOTS + (uint32_t)r);
    if (!slot)
        return;
    if (!MEM32(slot + 0x28u) || !MEM32(slot)) {
        slot = make_slot(RIDER_SLOTS + (uint32_t)r, BONES, 2, 1);
        if (!slot)
            return;
        for (bone = 0; bone < BONES; bone++) {      /* the base pose, for when no other layer has brought it */
            float q[4], p[3];

            if (read_key(LEAN_BACK, bone, 2, q, p)) {
                memcpy((void *)XBOX_PTR(MEM32(slot + 0x10u) + 16u * (uint32_t)(2 * BONES + bone)), q, sizeof q);
                memcpy((void *)XBOX_PTR(MEM32(slot + 0x08u) + 12u * (uint32_t)(2 * BONES + bone)), p, sizeof p);
            }
        }
    }
    rotations = MEM32(slot + 0x10u);
    places = MEM32(slot + 0x08u);
    for (bone = 0; bone < BONES; bone++) {
        const float *seat = s_rider[r].seat.q[bone];
        float back[4] = { -seat[0], -seat[1], -seat[2], seat[3] }, change[4];

        times(change, s_rider[r].now.q[bone], back);
        between(change, still, change, w);
        memcpy((void *)XBOX_PTR(rotations + 16u * (uint32_t)(2 * bone + 1)), change, sizeof change);
    }
    for (i = 0; i < 3; i++)
        MEMF(places + 12u + 4u * (uint32_t)i) = (s_rider[r].now.root[i] - s_rider[r].seat.root[i]) * w;

    g_esp -= 0x28u;                         /* the clip: as 0x000FA520 and 0x000FA610 fill it for the leans */
    clip = g_esp;
    memset((void *)XBOX_PTR(clip), 0, 0x28);
    MEM8(clip) = (uint8_t)(RIDER_SLOTS + (uint32_t)r);
    MEM8(clip + 1u) = 0xFF;
    MEM16(clip + 4u) = 1;
    MEM8(clip + 6u) = 0x24;                 /* a change on top, for this step only */
    MEM32(clip + 8u) = 0xFFFFFFFFu;         /* the whole body */
    MEMF(clip + 0xCu) = MEMF(clip + 0x20u) = 1 / KEYS_PER_SECOND;
    MEM16(clip + 0x24u) = 0xFF9C;
    arg = clip;
    Vehicles_GuestCall(sub_00020880, rider, 1, &arg);
    g_esp += 0x28u;
}

/* ---- tricks ---------------------------------------------------------------------------------------- */

static char s_title[TRICKS][40];
static uint8_t s_plain[TRICKS * TRICK_SIZE];        /* the records as Tricks.xml has them */
static int s_plain_known;
static Move s_bike[BIKES];

static int trick_named(const char *name)
{
    uint32_t table = MEM32(0x001CC4F8u), count = MEM32(0x001CC4FCu), i;

    for (i = 0; i < count && i < 200; i++) {
        uint32_t at = MEM32(table + 8u * i + 4u);

        if (guest_object(at) && !strcmp((const char *)XBOX_PTR(at), name))
            return MEM32(table + 8u * i) < TRICKS ? (int)MEM32(table + 8u * i) : -1;
    }
    return -1;
}

/* The title of the trick the game calls `name`, or NULL: for the text table (vehicle_select.c). */
const char *Moves_TrickTitle(const char *name, int *number)
{
    int n, any = 0;

    for (n = 0; n < TRICKS; n++)
        any |= s_title[n][0];
    if (!any || (n = trick_named(name)) < 0 || !s_title[n][0])
        return NULL;
    *number = n;
    return s_title[n];
}

static int bike_clip(const char *trick, const char *vehicle)
{
    char path[1200];
    uint32_t at;
    int i, k, c;

    for (i = 0; i < BIKES && s_bike[i].keys; i++)
        ;
    if (i == BIKES) {
        fprintf(stderr, "[MOVES] %s: only %d tricks can move the vehicle\n", trick, BIKES);
        return -1;
    }
    if (*vehicle)
        snprintf(path, sizeof path, "%s/Animations/Vehicle/%s/Stunts/%s_vehicle.cuban", folder(), vehicle, trick);
    else
        snprintf(path, sizeof path, "%s/Animations/Stunts/%s_vehicle.cuban", folder(), trick);
    if (!load(path, 1, &s_bike[i]))
        return -1;
    at = make_slot(BIKE_SLOTS + (uint32_t)i, 1, s_bike[i].keys, 0);
    if (!at)
        return -1;
    for (k = 0; k < s_bike[i].keys; k++) {
        for (c = 0; c < 4; c++)
            MEMF(MEM32(at + 0x10u) + 16u * (uint32_t)k + 4u * (uint32_t)c) = s_bike[i].q[4 * k + c];
        for (c = 0; c < 3; c++)
            MEMF(MEM32(at + 0x08u) + 12u * (uint32_t)k + 4u * (uint32_t)c) = s_bike[i].p[3 * k + c];
    }
    return (int)BIKE_SLOTS + i;
}

/* A number after "word=", kept between two limits. */
static float value(const char *line, const char *word, float otherwise, float low, float high)
{
    const char *at = strstr(line, word);
    float v = at ? (float)atof(at + strlen(word)) : otherwise;

    return !(v >= low) ? low : v > high ? high : v;
}

static void read_tricks(uint32_t records, const char *vehicle)
{
    char path[1200], line[400], name[40], *title;
    FILE *file;

    if (*vehicle)
        snprintf(path, sizeof path, "%s/Animations/Vehicle/%s/tricks.txt", folder(), vehicle);
    else
        snprintf(path, sizeof path, "%s/Animations/tricks.txt", folder());
    file = fopen(path, "r");
    if (!file)
        return;
    while (fgets(line, sizeof line, file)) {
        uint32_t record, slot;
        int n, keys, clip, begin, loop, loopexit;

        line[strcspn(line, "\r\n")] = 0;
        title = strstr(line, " title=");
        if (title) {
            *title = 0;
            title += 7;
        }
        if (sscanf(line, "%39s", name) != 1 || name[0] == '#')
            continue;
        n = plain_name(name) ? trick_named(name) : -1;
        if (n < 0) {
            fprintf(stderr, "[MOVES] no trick is called %s\n", name);
            continue;
        }
        record = records + (uint32_t)n * TRICK_SIZE;
        slot = slot_at(MEM32(record + 0x18u));
        keys = slot ? MEM16(slot + 0x1Au) : 0;
        if (keys < 2) {
            fprintf(stderr, "[MOVES] %s has no animation\n", name);
            continue;
        }
        MEM32(record + 0x1Cu) = MEM32(record + 0x18u);          /* the way back is the same animation */
        MEM32(record + 0x20u) = 0xFFFFFFFFu;
        begin = (int)value(line, " begin=", 0, 0, (float)(keys / 3));
        loop = (int)value(line, " loop=", 0, 0, (float)(keys - 2 - begin));
        loopexit = (int)value(line, " loopexit=", 0, 0, (float)(keys - 2 - begin));
        MEM8(record + 0x24u) = (uint8_t)(begin > 255 ? 255 : begin);
        MEM8(record + 0x25u) = 0;
        MEM8(record + 0x26u) = (uint8_t)(loop > 255 ? 255 : loop);
        MEM8(record + 0x27u) = (uint8_t)(loopexit > 255 ? 255 : loopexit);
        MEMF(record + 0x28u) = value(line, " speed=", 0.56f, 0.1f, 4);
        MEM8(record + 0x2Cu) = (uint8_t)value(line, " flags=", 0, 0, 255);
        MEM16(record + 0x08u) = (uint16_t)value(line, " points=", (float)MEM16(record + 8u), 0, 65000);
        MEM16(record + 0x0Au) = (uint16_t)value(line, " hold=", (float)MEM16(record + 0xAu), 0, 65000);
        MEM16(record) = (uint16_t)value(line, " level=", (float)MEM16(record), 0, 7);
        if (strstr(line, " bike=1") && (clip = bike_clip(name, vehicle)) >= 0)
            MEM32(record + 0x20u) = (uint32_t)clip;
        snprintf(s_title[n], sizeof s_title[n], "%s", title ? title : "");
        fprintf(stderr, "[MOVES] %s: %d keys, %.3f s each%s%s\n", name, keys, MEMF(record + 0x28u) / KEYS_PER_SECOND,
                s_title[n][0] ? ", called " : "", s_title[n]);
    }
    fclose(file);
}

const char *VehiclePose_Name(void);

/* 0x00072F70 works out how long each trick takes, once the race's animations are there. */
static void before_trick_times(void)
{
    uint32_t records = g_ecx + 4u;
    char path[1200];
    const char *vehicle = VehiclePose_Name();
    int i, m;

    if (s_plain_known)
        memcpy((void *)XBOX_PTR(records), s_plain, sizeof s_plain);
    else
        memcpy(s_plain, (void *)XBOX_PTR(records), sizeof s_plain);
    s_plain_known = 1;
    memset(s_title, 0, sizeof s_title);
    for (i = 0; i < BIKES; i++)
        drop(&s_bike[i]);
    s_riders = 0;
    forget_sets();
    s_there = 0;
    if (!folder())
        return;
    read_tricks(records, "");
    if (vehicle && plain_name(vehicle))
        read_tricks(records, vehicle);
    for (m = 0; m < MOVES; m++)             /* any riding move at all? Then the riders are looked at. */
        for (i = 0; i <= Vehicles_Count(); i++) {
            FILE *file;

            if (i == Vehicles_Count())
                snprintf(path, sizeof path, "%s/Animations/Riding/%s.cuban", folder(), MOVE[m]);
            else
                snprintf(path, sizeof path, "%s/Animations/Vehicle/%s/Riding/%s.cuban", folder(), Vehicles_NameOf(i), MOVE[m]);
            file = fopen(path, "rb");
            if (file) {
                fclose(file);
                s_there = 1;
            }
        }
}

/* "Try in game" with a trick: 0x000A3480 answers which trick the buttons ask for (-1 none, 0x1D let go). */
static uint32_t s_pad;
static float s_pad_step;

static void show_trick(void)
{
    static struct { uint32_t pad; float air; int stage; } seen[4];
    uint32_t tricks = MEM32(0x001D8930u);
    float held, way, back;
    int trick, i;

    if (strncmp(show(), "trick:", 6) || (trick = trick_named(show() + 6)) < 0 || !guest_object(s_pad)
        || !guest_object(tricks))
        return;
    /* a jump long enough to do it and come back (+10: how long it takes one way), and letting go in time for that */
    way = MEMF(tricks + 4u + (uint32_t)trick * TRICK_SIZE + 0x10u);
    way = way > 0 && way < 1.5f ? way : 1.5f;
    back = MEM32(tricks + 4u + (uint32_t)trick * TRICK_SIZE + 0x2Cu) & 1u ? 0 : way;     /* 1: once, with no way back */
    s_hop_air = way + back + 0.6f > 1.5f ? way + back + 0.6f : 1.5f;
    held = s_hop_air - 0.45f - back;
    for (i = 0; i < 3 && seen[i].pad && seen[i].pad != s_pad; i++)
        ;
    seen[i].pad = s_pad;
    if (wheels_down(player_quad()) != 0) {      /* on the ground, or not known */
        if (seen[i].stage)
            fprintf(stderr, "[MOVES] landed after %.2f s, %s\n", seen[i].air, seen[i].stage == 2 ? "let go" : "still held");
        seen[i].air = 0;
        seen[i].stage = 0;
        return;
    }
    seen[i].air += s_pad_step;
    if (seen[i].stage == 0 && seen[i].air > 0.15f) {
        seen[i].stage = 1;
        g_eax = (uint32_t)trick;
        fprintf(stderr, "[MOVES] shown: %s, %.2f s one way, let go after %.2f of %.2f s\n", show() + 6, way, held, s_hop_air);
    } else if (seen[i].stage == 1 && seen[i].air > 0.15f + held) {
        seen[i].stage = 2;
        g_eax = 0x1D;
    }
}

/* ---- where the game is met (traces.def) -------------------------------------------------------------- */

int Moves_Enter(uint32_t va)
{
    switch (va) {
    case 0x000F1B10u:                       /* the animation database is made: room for ours */
        if (MEM32(g_esp + 4u) == GAME_SLOTS)
            MEM32(g_esp + 4u) = ALL_SLOTS;
        return 1;
    case 0x00072F70u:
        before_trick_times();
        return 1;
    case 0x00029DB0u:
        before_layers();
        return 1;
    case 0x000FA610u:
        dim_lean();
        return 1;
    case 0x000A3480u:
        s_pad = g_ecx;
        s_pad_step = MEMF(g_esp + 4u);
        return 1;
    }
    return 0;
}

int Moves_Leave(uint32_t va)
{
    switch (va) {
    case 0x00029DB0u:
        after_layers();
        return 1;
    case 0x000A3480u:
        show_trick();
        return 1;
    case 0x000F1B10u:
    case 0x00072F70u:
    case 0x000FA610u:
        return 1;
    }
    return 0;
}
