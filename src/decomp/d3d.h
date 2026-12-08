/* The Microsoft graphics functions that decompiled game code calls.
 * Names and addresses: symbols/graphics.csv. The recomp implements these by
 * calling the recompiled library (recomp_d3d.c); a native renderer would
 * implement the same list. */
#ifndef QPR2_D3D_H
#define QPR2_D3D_H

#include <stdint.h>

typedef struct {
    uint32_t x, y, width, height;
    uint32_t min_z, max_z;          /* float bit patterns */
} Viewport;

/* `command` is a GPU command word, not a Direct3D state number. */
void D3DDevice_SetRenderState_Simple(uint32_t command, uint32_t value);
void D3DDevice_SetRenderState_StencilEnable(uint32_t enable);
void D3DDevice_SetRenderState_StencilFail(uint32_t operation);
void D3DDevice_SetTexture(uint32_t stage, uint32_t texture);
void D3DDevice_SetPalette(uint32_t stage, uint32_t palette);
void D3DDevice_SetViewport(const Viewport *viewport);
void D3DDevice_Clear(uint32_t count, uint32_t rects, uint32_t flags,
                     uint32_t colour, uint32_t z_bits, uint32_t stencil);
void D3DDevice_SetSwapCallback(uint32_t callback);
void D3DDevice_SetIndices(uint32_t index_buffer, uint32_t base_vertex);
/* `indices` is the Xbox address of the first 16-bit index. */
void D3DDevice_DrawIndexedVertices(uint32_t primitive, uint32_t count, uint32_t indices);

#endif
