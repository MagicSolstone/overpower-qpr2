/* Compare the decompiled frame wait with the original machine code.
 *
 * Usage: timing_oracle path\to\default.xbe      (32-bit build)
 *
 * The timer it calls is replaced by one that hands out chosen frame times. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "oracle_image.h"
#include "timing.h"

ptrdiff_t g_xbox_mem_offset = 0;

#define CASES 200000

static float times[16];
static int calls;
static float timers[2][4];          /* +8 is the frame time */

/* Called by the decompiled C, and through x_timer by the original. */
void Timer_Update(uint32_t timer)
{
    float *t = (float *)(uintptr_t)timer;
    if (calls >= 16 || (t != timers[0] && t != timers[1]))
        exit(3);
    /* The caller must read the pointer again after the call. */
    t = t == timers[0] ? timers[1] : timers[0];
    t[2] = times[calls++];
    G32(TIMER_POINTER) = (uint32_t)(uintptr_t)t;
}

static void __fastcall x_timer(uint32_t timer) { Timer_Update(timer); }

static uint32_t random32(void)
{
    static uint32_t s = 0x9E3779B9u;
    s ^= s << 13;
    s ^= s >> 17;
    s ^= s << 5;
    return s;
}

/* Mostly short frames, sometimes exact limits, long frames or odd values. */
static float random_time(void)
{
    uint32_t r = random32(), bits;
    float f;
    switch (r % 16) {
    case 0: return GFLOAT(SHORTEST_FRAME);
    case 1: return GFLOAT(LONGEST_FRAME);
    case 2: return 0.0f;
    case 3: return (random32() % 1000) / 1000.0f;
    case 4: bits = random32() & 0x7FFFFFFFu; memcpy(&f, &bits, 4); return f;
    default: return (random32() % 100000) / 10000000.0f;
    }
}

int main(int argc, char **argv)
{
    float (__cdecl *original)(void) = (float (__cdecl *)(void))(uintptr_t)0x000188B0u;
    int n, i;

    if (argc != 2) {
        fprintf(stderr, "usage: timing_oracle default.xbe\n");
        return 2;
    }
    load_image(argv[1]);
    redirect(0x000F5980u, (void *)x_timer);
    FlushInstructionCache(GetCurrentProcess(), NULL, 0);

    for (n = 0; n < CASES; n++) {
        float theirs, ours;
        int their_calls;
        uint32_t their_pointer;

        for (i = 0; i < 16; i++)
            times[i] = random_time();
        times[15] = 1.0f;                       /* always long enough */

        calls = 0;
        G32(TIMER_POINTER) = (uint32_t)(uintptr_t)timers[0];
        theirs = original();
        their_calls = calls;
        their_pointer = G32(TIMER_POINTER);

        calls = 0;
        G32(TIMER_POINTER) = (uint32_t)(uintptr_t)timers[0];
        ours = Game_WaitFrame(GFLOAT(SHORTEST_FRAME));

        if (memcmp(&theirs, &ours, 4) || their_calls != calls ||
            their_pointer != G32(TIMER_POINTER)) {
            printf("MISMATCH Game_WaitFrame case %d: %g/%d against %g/%d\n",
                   n, theirs, their_calls, ours, calls);
            return 1;
        }
    }
    printf("match    %-36s %d cases\n", "Game_WaitFrame", CASES);
    return 0;
}
