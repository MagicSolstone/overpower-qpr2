/* Call log for the functions listed in traces.def (the lifter wraps them; see apply_function_traces in
 * recomp/tools/qpr2_pipeline.py). With QPR2_TRACE=1 every call to one is written to the game's log,
 * in order with notes from our own hooks (qpr2_trace_note), together with the object it is called on:
 *   [TRACE] #n frame f enter 0007EC80 this 01234567: 16 words
 * Used to find out in what order the game moves the camera and the racers inside one game frame. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>
#include <stdint.h>
#define RECOMP_GENERATED_CODE
#include "recomp/gen/recomp_types.h"
#include "guest.h"
#include "../render/cameras.h"
#include "object_room.h"
#include "boost_pads.h"
#include "challenges.h"
#include "dry_ground.h"
#include "moves_ext.h"
#include "audio_game.h"

static int s_on = -1;
static unsigned s_seq, s_frame;
static uint32_t s_before[64], s_object, s_racers[3];
static unsigned s_racer_count;

void qpr2_trace_racers(const char *label, const uint32_t *objects, unsigned count);   /* recomp_glue.c */

static int tracing(void)    /* 60 game frames out of every 1800 (30 s), so a race log stays readable */
{
    if (s_on < 0)
        s_on = getenv("QPR2_TRACE") != NULL;
    return s_on && s_frame % 1800 >= 600 && s_frame % 1800 < 660;
}

void qpr2_trace_frame(void)             /* once per game frame, from the renderer's take */
{
    s_frame++;
}

static void words(uint32_t object)
{
    unsigned i;

    if (object < 0x10000u || object > 0x03F00000u) {
        fprintf(stderr, "\n");
        return;
    }
    for (i = 0; i < 16; i++) {
        uint32_t w = G32(object + 4 * i);
        float f;

        memcpy(&f, &w, sizeof f);
        if (w && f > -1.0e6f && f < 1.0e6f && (w & 0x7F800000u) && (w & 0x7F800000u) != 0x7F800000u)
            fprintf(stderr, " %.3f", f);
        else
            fprintf(stderr, " %x", w);
    }
    fprintf(stderr, "\n");
}

/* The wrapper is also how two rider functions are helped (rider_select.c). */
void Riders_BorrowSlot(uint32_t va);
void Riders_ReturnSlot(uint32_t va);

/* The objects the camera step (7EC80) has been called on. Each keeps its camera's world position at +78, +7C, +80
 * (matched against the matrices of its draws to millimetres). Our ground is placed from it when a view's draws
 * carry no camera (render\ground_camera.c). Kept whether or not the call log is on. */
static uint32_t s_cameras[GAME_CAMERAS];
static unsigned s_next_camera;

static void note_camera(uint32_t object)
{
    unsigned i;

    if (object < 0x10000u || object > 0x03F00000u)
        return;
    for (i = 0; i < GAME_CAMERAS; i++)
        if (s_cameras[i] == object)
            return;
    s_cameras[s_next_camera++ % GAME_CAMERAS] = object;
}

int Cameras_Read(GameCamera *out)
{
    int count = 0, i, k;

    for (i = 0; i < GAME_CAMERAS; i++) {
        uint32_t object = s_cameras[i];
        float at[3];

        if (!object)
            continue;
        for (k = 0; k < 3; k++)
            at[k] = GFLOAT(object + 0x78 + 4 * k);
        if (!(at[0] > -1e6f && at[0] < 1e6f && at[1] > -1e6f && at[1] < 1e6f && at[2] > -1e6f && at[2] < 1e6f))
            continue;           /* the memory is something else by now */
        out[count].object = object;
        for (k = 0; k < 3; k++)
            out[count].at[k] = at[k];
        count++;
    }
    return count;
}

/* 30400 sets them from the track's entry in Setup\\Tracks.xml as a race starts, 103130 from a scene's own lamps.
 * E5430 hands them to each lit draw times the colour of what is drawn, or, for what is not lit, that colour alone:
 * so a draw's constants 101 and 102 do not tell them. Kept blue, green, red. */
int Track_Light(float *ambient, float *sun)
{
    int k;

    for (k = 0; k < 3; k++) {
        ambient[k] = GFLOAT(0x001DE7B0u - 4 * k);
        sun[k] = GFLOAT(0x001DE6A8u - 4 * k);
        if (!(ambient[k] >= 0 && ambient[k] <= 4 && sun[k] >= 0 && sun[k] <= 4))
            return 0;
    }
    return 1;
}

/* The quads, noted as the game readies each rider for a view (1C5A0, once for each
 * rider and view, whether it can be seen or not): the rider's effects object at +EF4 has the
 * quad's body at +4. A body holds where it is at +[18]+8, its up at +94 and its forward at +A0.
 * (Until 1.0.14 test 4 they were noted from AB0F0, which draws the sign over a rider's
 * head and is not called for one without a sign: that rider's shadow came and went.) */
static struct { uint32_t body, effects; unsigned frame; } s_quads[GAME_QUADS];
static unsigned s_quad_frame;

#define QUAD_VTABLE 0x001AF3A8u

static void note_quad(uint32_t effects)
{
    uint32_t body;
    int i, spare = -1;

    if (effects < 0x10000u || effects > 0x03F00000u)
        return;
    body = G32(effects + 4);
    for (i = 0; i < GAME_QUADS; i++) {
        if (s_quads[i].body == body)
            break;
        if (spare < 0 && (!s_quads[i].body || s_quad_frame - s_quads[i].frame > 2))
            spare = i;
    }
    if (i == GAME_QUADS)
        i = spare;
    if (i < 0)
        return;
    s_quads[i].body = body;
    s_quads[i].effects = effects;
    s_quads[i].frame = s_quad_frame;
}

void Quads_NewFrame(void)
{
    s_quad_frame++;
}

/* The quad each camera follows (the camera's target at +8 holds it at +3C). */
static int camera_quads(uint32_t *bodies)
{
    int count = 0, i, k;

    for (i = 0; i < GAME_CAMERAS; i++) {
        uint32_t target, body;

        if (s_cameras[i] < 0x10000u || s_cameras[i] > 0x03F00000u)
            continue;
        target = G32(s_cameras[i] + 8);
        if (target < 0x10000u || target > 0x03F00000u)
            continue;
        body = G32(target + 0x3C);
        if (body < 0x10000u || body > 0x03F00000u || G32(body) != QUAD_VTABLE)
            continue;
        for (k = 0; k < count && bodies[k] != body; k++)
            ;
        if (k == count && count < GAME_CAMERAS)
            bodies[count++] = body;
    }
    return count;
}

/* Where the quad's shadow picture is: its effects object holds a record at +188,
 * whose first word points to a record holding the picture's address at +4. */
static uint32_t picture_of(uint32_t effects)
{
    uint32_t record, texture;

    if (effects < 0x10000u || effects > 0x03F00000u)
        return 0;
    record = G32(effects + 0x188);
    if (record < 0x10000u || record > 0x03F00000u)
        return 0;
    texture = G32(record);
    if (texture < 0x10000u || texture > 0x03F00000u)
        return 0;
    return G32(texture + 4);
}

/* The quad's own lights: the record at +EE0 has where its headlights are, left at +78 and right at +84, taken from the
 * model's points (fllightcentre, frlightcentre) and measured from the quad's place along its own axes. */
static void lamp_of(uint32_t body, float *lamp)
{
    uint32_t setup = G32(body + 0xEE0);
    int side, k, found = 0;

    lamp[0] = lamp[1] = lamp[2] = 0;
    if (setup < 0x10000u || setup > 0x03F00000u)
        return;
    for (side = 0; side < 2; side++) {
        float at[3];

        for (k = 0; k < 3; k++)
            at[k] = GFLOAT(setup + 0x78 + 12 * side + 4 * k);
        if (!(fabsf(at[0]) < 3 && fabsf(at[1]) < 3 && fabsf(at[2]) < 3) || (!at[0] && !at[1] && !at[2]))
            continue;                   /* a model with one light leaves the other at 0 */
        for (k = 0; k < 3; k++)
            lamp[k] += at[k];
        found++;
    }
    for (k = 0; k < 3 && found; k++)
        lamp[k] /= (float)found;
}

/* The game draws a glow on each quad's lights, at full strength in broad daylight too. AD890 readies them (its object
 * holds the left at +8 and the right at +118, each with its glow from +24 on: the glow's streaks are +30 of that and its
 * disc +34, from AD580). By day they are made smaller; at night they are the game's own. */
#define GLOW_BY_DAY 0.4f

static void headlight_glow(uint32_t lights)
{
    float much = GLOW_BY_DAY + (1 - GLOW_BY_DAY) * Track_Dark();
    int side;

    if (lights < 0x10000u || lights > 0x03F00000u)
        return;
    for (side = 0; side < 2; side++) {
        uint32_t glow = lights + 8 + 0x110 * side + 0x24;

        GFLOAT(glow + 0x30) = 0.1f * much;
        GFLOAT(glow + 0x34) = 0.35f * much;
    }
}

static int quad_at(QuadPlace *out, uint32_t body, uint32_t effects, int player)
{
    uint32_t place = G32(body + 0x18);
    int k;

    if (place < 0x10000u || place > 0x03F00000u)
        return 0;
    for (k = 0; k < 3; k++) {
        out->at[k] = out->drawn[k] = GFLOAT(place + 8 + 4 * k);
        out->up[k] = GFLOAT(body + 0x94 + 4 * k);
        out->ahead[k] = GFLOAT(body + 0xA0 + 4 * k);
    }
    out->player = player;
    out->picture = picture_of(effects);
    out->body = body;
    lamp_of(body, out->lamp);
    return 1;
}

int Quads_Read(QuadPlace *out)
{
    uint32_t players[GAME_CAMERAS];
    int count = 0, i, k, followed = camera_quads(players);

    for (i = 0; i < followed && count < GAME_QUADS; i++) {
        uint32_t effects = 0;

        /* asked about for another player's view, now or earlier: then its picture is known */
        for (k = 0; k < GAME_QUADS; k++)
            if (s_quads[k].body == players[i] && G32(s_quads[k].effects + 4) == players[i])
                effects = s_quads[k].effects;
        count += quad_at(&out[count], players[i], effects, 1);
    }
    for (i = 0; i < GAME_QUADS && count < GAME_QUADS; i++) {
        uint32_t body = s_quads[i].body;

        /* no longer asked about, or the memory is something else by now */
        if (!body || body < 0x10000u || body > 0x03F00000u || s_quad_frame - s_quads[i].frame > 2
            || G32(body) != QUAD_VTABLE)
            continue;
        for (k = 0; k < followed && players[k] != body; k++)
            ;
        if (k == followed)
            count += quad_at(&out[count], body, s_quads[i].effects, 0);
    }
    return count;
}

/* Each racer owns an impostor: a picture of 256 x 256 of rider and quad, shown on a flat card in place of the real models
 * from 16 m on. The console needed that; one picture is made anew per frame, so the riders ahead moved in steps, and a card
 * has no shape to cast a shadow. FD000 decides for one impostor and one view (its argument), by the mode at +74: 0 the
 * models, 1 the card, 2 by distance, 3 hidden. A mode of 2 becomes 0; the others, set for riders who are
 * see-through or not there, stay. QPR2_RIDER_CARDS=1 leaves it all as it was. */
static void whole_riders(void)
{
    static int cards = -1;
    uint32_t modes, view = G32(g_esp + 8);

    if (cards < 0)
        cards = getenv("QPR2_RIDER_CARDS") && *getenv("QPR2_RIDER_CARDS") == '1';
    if (cards || g_ecx < 0x10000u || g_ecx > 0x03F00000u || view > 3)
        return;
    modes = G32(g_ecx + 0x74);
    if (modes >= 0x10000u && modes < 0x03F00000u && G32(modes + 4 * view) == 2)
        G32(modes + 4 * view) = 0;
}

void qpr2_trace_enter(uint32_t va)
{
    if (va == 0x000B1690u) {
        AudioGame_EngineEnter();
        return;
    }
    if (va == 0x000B1940u) {
        AudioGame_TyreEnter();
        return;
    }
    if (va == 0x0001C150u) {
        Moves_QuadStep();
        Challenges_Enter(va);
    }
    if (Moves_Enter(va) || ObjectRoom_Enter(va) || BoostPads_Enter(va) || DryGround_Enter(va))
        return;
    if (va == 0x000FD000u) {
        whole_riders();
        return;                 /* called for every racer and view: not for the log */
    }
    if (va == 0x000AD890u) {
        headlight_glow(g_ecx);
        return;                 /* the same */
    }
    if (va == 0x0007EC80u)
        note_camera(g_ecx);
    if (va == 0x0001C5A0u && g_ecx >= 0x10000u && g_ecx < 0x03F00000u)
        note_quad(G32(g_ecx + 0xEF4));
    Riders_BorrowSlot(va);
    if (!tracing())
        return;
    if ((va == 0x000A1340u || va == 0x0007EC80u) && s_racer_count)
        qpr2_trace_racers(va == 0x000A1340u ? "sim-start" : "camera-step", s_racers, s_racer_count);
    fprintf(stderr, "[TRACE] #%u frame %u enter %08X this %08X:", ++s_seq, s_frame, va, g_ecx);
    if (va == 0x0007EC80u && g_ecx >= 0x10000u && g_ecx <= 0x03F00000u) {
        unsigned i;

        s_object = g_ecx;
        for (i = 0; i < 64; i++)
            s_before[i] = G32(s_object + 4 * i);
    }
    words(g_ecx);
}

/* The camera step's object before and after: which of its words the step writes. */

void qpr2_trace_leave(uint32_t va)
{
    unsigned i;

    if (va == 0x000B1690u) {
        AudioGame_EngineLeave();
        return;
    }
    if (va == 0x000B1940u) {
        AudioGame_TyreLeave();
        return;
    }
    if (Moves_Leave(va) || ObjectRoom_Leave(va) || BoostPads_Leave(va) || DryGround_Leave(va))
        return;
    Riders_ReturnSlot(va);
    if (!tracing() || va != 0x0007EC80u || s_object < 0x10000u || s_object > 0x03F00000u)
        return;
    fprintf(stderr, "[TRACE] #%u frame %u leave %08X changed:", ++s_seq, s_frame, va);
    for (i = 0; i < 64; i++) {
        uint32_t w = G32(s_object + 4 * i);
        float was, now;

        if (w == s_before[i])
            continue;
        memcpy(&was, &s_before[i], sizeof was);
        memcpy(&now, &w, sizeof now);
        fprintf(stderr, " +%x %.4f>%.4f", 4 * i, was, now);
    }
    fprintf(stderr, "\n");
}

int qpr2_tracing(void)
{
    return tracing();
}

void qpr2_trace_position(const char *what, uint32_t object, const float *at)
{
    unsigned i;

    for (i = 0; i < s_racer_count && s_racers[i] != object; i++)
        ;
    if (i == s_racer_count && s_racer_count < 3)
        s_racers[s_racer_count++] = object;       /* the first racers seen: the ones followed */
    if (tracing())
        fprintf(stderr, "[TRACE] #%u frame %u note %s %08X at %.3f %.3f %.3f\n", ++s_seq, s_frame, what, object,
                at[0], at[1], at[2]);
}

void qpr2_trace_note(const char *what, uint32_t object)
{
    if (!tracing())
        return;
    fprintf(stderr, "[TRACE] #%u frame %u note %s %08X\n", ++s_seq, s_frame, what, object);
}
