/* The quads' physics, so far the parts that depend on the step length. See
 * docs/frame-timing.md. A "body" holds the forces gathered for the current step
 * at +0xE0 (push) and +0xEC (turning); the step applies them times its length,
 * then clears them. */
#ifndef QPR2_PHYSICS_H
#define QPR2_PHYSICS_H

#include "guest.h"

/* The console ran 60 steps a second. */
#define CONSOLE_STEP_RATE 60

/* How much to enlarge a force that acts for one step only, so that it does as
 * much at `rate` steps a second as it did at 60. 1 at 60 and outside a race. */
float Physics_OneStepScale(uint32_t rate);

/* 0x0006CF00. The push of a released charge jump: `charge` is 0 to 1. It grows
 * with speed, and lightens gravity for half a second. `scale` is a PC addition;
 * the original is 1. */
void Atv_JumpPush(uint32_t atv, float charge, float scale);

/* 0x00023910. Adds `turning` to the body's turning force for this step. */
void Body_AddTurning(uint32_t body, uint32_t turning, float scale);

#endif
