/* Call log for the functions listed in traces.def (the lifter wraps them; see apply_function_traces in
 * recomp/tools/qpr2_pipeline.py). With QPR2_TRACE=1 every call to one is written to the game's log,
 * in order with notes from our own hooks (qpr2_trace_note), together with the object it is called on:
 *   [TRACE] #n frame f enter 0007EC80 this 01234567: 16 words
 * Used to find out in what order the game moves the camera and the racers inside one game frame. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#define RECOMP_GENERATED_CODE
#include "recomp/gen/recomp_types.h"
#include "guest.h"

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

void qpr2_trace_enter(uint32_t va)
{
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
