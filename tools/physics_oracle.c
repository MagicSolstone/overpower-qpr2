/* Compare the decompiled jump push and turning force with the original machine
 * code, at the console's step rate (scale 1).
 *
 * Usage: physics_oracle path\to\default.xbe      (32-bit build) */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "oracle_image.h"
#include "physics.h"

ptrdiff_t g_xbox_mem_offset = 0;

#define CASES 200000
#define BYTES 0x900                 /* more of a quad than these touch */

static uint32_t random32(void)
{
    static uint32_t s = 0x9E3779B9u;
    s ^= s << 13;
    s ^= s >> 17;
    s ^= s << 5;
    return s;
}

static float random_value(void)
{
    return ((int)(random32() % 2000001) - 1000000) / 1000.0f;
}

int main(int argc, char **argv)
{
    /* thiscall: the object in ecx, the callee clears the stack */
    void (__fastcall *push)(void *, int, float) = (void (__fastcall *)(void *, int, float))(uintptr_t)0x0006CF00u;
    void (__fastcall *turn)(void *, int, const float *) =
        (void (__fastcall *)(void *, int, const float *))(uintptr_t)0x00023910u;
    static float theirs[BYTES / 4], ours[BYTES / 4], turning[3];
    int n, i;

    if (argc != 2) {
        fprintf(stderr, "usage: physics_oracle default.xbe\n");
        return 2;
    }
    load_image(argv[1]);
    FlushInstructionCache(GetCurrentProcess(), NULL, 0);

    for (n = 0; n < CASES; n++) {
        float charge = (random32() % 1001) / 1000.0f;

        for (i = 0; i < BYTES / 4; i++)
            theirs[i] = random_value();
        ((uint32_t *)theirs)[0x768 / 4] = random32() % 4 != 0;
        theirs[0x78 / 4] = (random32() % 100000) / 1000.0f;     /* speed */
        for (i = 0; i < 3; i++)
            turning[i] = random_value();
        memcpy(ours, theirs, BYTES);

        push(theirs, 0, charge);
        Atv_JumpPush((uint32_t)(uintptr_t)ours, charge, 1.0f);
        turn(theirs, 0, turning);
        Body_AddTurning((uint32_t)(uintptr_t)ours, (uint32_t)(uintptr_t)turning, 1.0f);

        if (memcmp(theirs, ours, BYTES)) {
            for (i = 0; i < BYTES / 4; i++)
                if (memcmp(&theirs[i], &ours[i], 4))
                    printf("MISMATCH case %d at +0x%X: %.9g against %.9g\n", n, i * 4, theirs[i], ours[i]);
            return 1;
        }
    }
    printf("match    %-36s %d cases\n", "Atv_JumpPush, Body_AddTurning", CASES);
    return 0;
}
