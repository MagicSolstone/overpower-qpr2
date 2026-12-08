/* The part of drawing that does not depend on the graphics interface: the
 * shader source built from the game's shaders, and the values each draw hands
 * them. renderer.c (Direct3D 11) uses it, and a Vulkan renderer is to use the
 * same, so both draw alike. Nothing here may need Windows. */
#ifndef QPR2_DRAW_COMMON_H
#define QPR2_DRAW_COMMON_H

#include <stddef.h>
#include "capture_format.h"

/* Per-draw values, as the shaders declare them (constant buffer b1). */
typedef struct {
    uint32_t stream_at[8], stream_stride[8];
    float screen[4], alpha[4], uv[4][4];
    float fog_setup[4], fog_color[4];   /* setup: 0 off, else 1 + mode */
} DrawConstants;

/* HLSL for one of the game's vertex shaders, with the reading of its vertex
 * data that its declaration describes. Entry "main". */
void Draw_VertexShaderSource(char *code, size_t room, const uint32_t *program,
                             unsigned program_words, const uint32_t *declaration);
/* HLSL for one of its pixel shader setups; NULL where none was recorded. */
void Draw_PixelShaderSource(char *code, size_t room, const uint32_t *definition);

/* The part of the target the game is drawing to. */
void Draw_Area(const CaptureTarget *t, const uint32_t viewport[4], uint32_t area[4]);
/* The game's 0xAARRGGBB as red, green, blue, alpha. */
void Draw_Colour(uint32_t argb, float out[4]);
/* The vertex shader constants (b0) of a draw, CAPTURE_CONSTANTS bytes. */
void Draw_VertexConstants(void *out, const void *recorded, const uint32_t viewport[4]);
/* `stream_at`: where the renderer put each stream's data. */
void Draw_Constants(DrawConstants *out, const CaptureDraw *d,
                    const uint32_t stream_at[CAPTURE_STREAMS], const uint32_t area[4],
                    const float uv[4][4]);

#endif
