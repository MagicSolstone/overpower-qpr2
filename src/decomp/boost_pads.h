/* Boost pads on custom maps (boost_pads.c). A PC addition, not game code. */
#ifndef QPR2_BOOST_PADS_H
#define QPR2_BOOST_PADS_H

#include <stdint.h>

#define PADS_MOST 128

/* From qpr2_trace_enter and qpr2_trace_leave. 1: it was the function these pads are on. */
int BoostPads_Enter(uint32_t va);
int BoostPads_Leave(uint32_t va);

#endif
