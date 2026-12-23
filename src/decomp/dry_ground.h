/* Where a rider is put back on a free-roam map of your own (dry_ground.c). A PC addition, not game code. */
#ifndef QPR2_DRY_GROUND_H
#define QPR2_DRY_GROUND_H

#include <stdint.h>

/* From the step of each quad: remembers where it stood. wheels: moves_ext.c's wheels_down. */
void DryGround_Step(uint32_t quad, float step, int wheels);

/* From qpr2_trace_enter and qpr2_trace_leave. 1: it was the function that says where a rider is put back. */
int DryGround_Enter(uint32_t va);
int DryGround_Leave(uint32_t va);

#endif
