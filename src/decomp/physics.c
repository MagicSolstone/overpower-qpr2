#include "physics.h"

#define METRES_A_SECOND_TO_MPH 0x001AF358u  /* float, 2.2374 */
#define PER_100                0x001AEB2Cu  /* float, 0.01 */
#define JUMP_GRAVITY_TIME      0x001BAE78u  /* float, 0.5 s */

float Physics_OneStepScale(uint32_t rate)
{
    return rate ? (float)rate / CONSOLE_STEP_RATE : 1.0f;
}

/* A setting given for 0 mph and 100 mph, at the quad's present speed. */
static double at_speed(uint32_t atv, uint32_t at_0, uint32_t at_100)
{
    double of_100 = (double)GFLOAT(atv + 0x78) * GFLOAT(METRES_A_SECOND_TO_MPH) * GFLOAT(PER_100);

    return ((double)GFLOAT(atv + at_100) - GFLOAT(atv + at_0)) * of_100 + GFLOAT(atv + at_0);
}

void Atv_JumpPush(uint32_t atv, float charge, float scale)
{
    if (!G32(atv + 0x768))
        return;
    /* upwards: PRELOAD0MPH and PRELOAD100MPH of the quad's .params file */
    GFLOAT(atv + 0xE4) = (float)(at_speed(atv, 0x848, 0x84C) * charge * scale + GFLOAT(atv + 0xE4));
    /* PRELOADGRAVSCALE0MPH and 100MPH */
    GFLOAT(atv + 0x7CC) = (float)(1.0 - (1.0 - at_speed(atv, 0x850, 0x854)) * charge);
    G32(atv + 0x7D0) = G32(JUMP_GRAVITY_TIME);
}

void Body_AddTurning(uint32_t body, uint32_t turning, float scale)
{
    unsigned i;

    for (i = 0; i < 12; i += 4)
        GFLOAT(body + 0xEC + i) = (float)((double)GFLOAT(turning + i) * scale
                                          + GFLOAT(body + 0xEC + i));
}
