/* The game's frame timing. See docs/frame-timing.md. */
#ifndef QPR2_TIMING_H
#define QPR2_TIMING_H

#include "guest.h"

#define TIMER_POINTER    0x001DC340u    /* -> timer; frame seconds at +8 */
#define SHORTEST_FRAME   0x001AEEBCu    /* float, 1/120 */
#define LONGEST_FRAME    0x001AEB20u    /* float, 0.1 */
#define RACE_STEP_RATE   0x001DA024u    /* race steps per second, 0 before a race */
#define RACE_STEP_LEFTOVER 0x001DA028u  /* float, seconds not yet stepped */
#define RACE_STEPS_RUN   0x001DA02Cu    /* steps counted so far */

/* 0x000F5980, still recompiled: measures the time since its last call. */
void Timer_Update(uint32_t timer);

float Game_WaitFrame(float shortest);

#endif
