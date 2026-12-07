/* Turns an Xbox vertex shader program into a PC (HLSL) shader function. */
#ifndef QPR2_VSH_HLSL_H
#define QPR2_VSH_HLSL_H

#include <stddef.h>
#include <stdint.h>

/* Writes HLSL for `count` instructions of 4 words each. The text declares
 *
 *     cbuffer VshConstants { float4 k[192]; };
 *     struct VshOutput { float4 pos, d0, d1, fog, t0, t1, t2, t3; };
 *     VshOutput vsh(float4 v[16]);
 *
 * pos is what the program wrote: Xbox programs end by converting to screen
 * pixels themselves. Returns the length written, or -1 if the text does not
 * fit or the program writes constants, which is not supported. */
int Vsh_ToHlsl(const uint32_t (*program)[4], int count, char *out, size_t size);

#endif
