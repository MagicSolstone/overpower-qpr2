/* Xbox pixel shader (register combiner) setup to HLSL. */
#ifndef QPR2_PSH_HLSL_H
#define QPR2_PSH_HLSL_H

#include <stddef.h>
#include <stdint.h>

#define PSH_WORDS 60                    /* size of the library's definition */

/* How texture stage `stage` is read: 0 not at all, 1 flat picture, ... */
int Psh_TextureMode(const uint32_t *definition, int stage);

/* Writes "float4 psh(float4 v0, float4 v1, float4 fog, float4 t[4])" into
 * `out`. Returns the length, or -1 if it does not fit. */
int Psh_ToHlsl(const uint32_t *definition, char *out, size_t size);

#endif
