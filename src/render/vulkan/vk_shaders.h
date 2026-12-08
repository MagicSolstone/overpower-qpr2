/* Our HLSL shader source to SPIR-V, with glslang, keeping what was built. */
#ifndef QPR2_VK_SHADERS_H
#define QPR2_VK_SHADERS_H

#include <stddef.h>
#include <stdint.h>

/* The slots every shader's resources are put in, all in one set. */
enum { SLOT_VERTEX_CONSTANTS = 0, SLOT_DRAW = 1, SLOT_VERTEX_DATA = 2,
       SLOT_TEXTURES = 3, SLOT_SAMPLERS = 7 };

void VkShaders_Open(const char *folder);
/* SPIR-V for the entry "main" of `code`, to be freed by the caller; NULL after
 * printing why. */
uint32_t *VkShaders_Build(const char *code, int pixel, size_t *bytes);

#endif
