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

void qpr2_trace_enter(uint32_t va)
{
    if (!tracing())
        return;
    fprintf(stderr, "[TRACE] #%u frame %u enter %08X this %08X:", ++s_seq, s_frame, va, g_ecx);
    words(g_ecx);
}

void qpr2_trace_leave(uint32_t va)
{
    (void)va;
}

void qpr2_trace_note(const char *what, uint32_t object)
{
    if (!tracing())
        return;
    fprintf(stderr, "[TRACE] #%u frame %u note %s %08X\n", ++s_seq, s_frame, what, object);
}
