/* Access to the game's global data at its original Xbox addresses. */
#ifndef QPR2_GUEST_H
#define QPR2_GUEST_H

#include <stddef.h>
#include <stdint.h>

/* Where Xbox address 0 lives in this process. The recomp provides it; the
 * comparison test maps the game at its real addresses and sets it to 0. */
extern ptrdiff_t g_xbox_mem_offset;

#define G32(address) \
    (*(volatile uint32_t *)((uintptr_t)(uint32_t)(address) + g_xbox_mem_offset))
#define GFLOAT(address) \
    (*(volatile float *)((uintptr_t)(uint32_t)(address) + g_xbox_mem_offset))

#endif
