#include "timing.h"

/* 0x000188B0. Wait until `shortest` seconds have passed since the last frame
 * and return the time that passed, at most 0.1 s. The original always waits for
 * the value at SHORTEST_FRAME; it is a parameter so the PC port can choose. */
float Game_WaitFrame(float shortest)
{
    float total = 0.0f;
    double sum;

    do {
        Timer_Update(G32(TIMER_POINTER));
        sum = (double)GFLOAT(G32(TIMER_POINTER) + 8) + total;
        total = (float)sum;
    } while (sum < shortest);

    return total > GFLOAT(LONGEST_FRAME) ? 0.1f : total;
}
