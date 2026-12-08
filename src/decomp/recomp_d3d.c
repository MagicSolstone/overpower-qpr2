/* d3d.h for the running recomp: put the arguments where the recompiled library
 * function expects them and call it. The library functions remove their own
 * stack arguments, as the originals do. */
#define RECOMP_GENERATED_CODE
#include "recomp/gen/recomp_types.h"
#include "recomp/gen/recomp_funcs.h"
#include "d3d.h"

static void push(uint32_t value)
{
    g_esp -= 4;
    MEM32(g_esp) = value;
}

/* Arguments are pushed last first, then a placeholder return address. */
static void call(void (*function)(void), int count, const uint32_t *args)
{
    while (count--)
        push(args[count]);
    push(0);
    function();
}

#define CALL(function, ...) do { \
    const uint32_t args_[] = { __VA_ARGS__ }; \
    call(function, (int)(sizeof args_ / sizeof args_[0]), args_); \
} while (0)

void D3DDevice_SetRenderState_Simple(uint32_t command, uint32_t value)
{
    g_ecx = command;
    g_edx = value;
    call(sub_00193BC0, 0, 0);
}

void D3DDevice_SetRenderState_StencilEnable(uint32_t enable)
{
    CALL(sub_00193370, enable);
}

void D3DDevice_SetRenderState_StencilFail(uint32_t operation)
{
    CALL(sub_00193400, operation);
}

void D3DDevice_SetTexture(uint32_t stage, uint32_t texture)
{
    CALL(sub_00195F00, stage, texture);
}

void D3DDevice_SetPalette(uint32_t stage, uint32_t palette)
{
    CALL(sub_001960C0, stage, palette);
}

void D3DDevice_Clear(uint32_t count, uint32_t rects, uint32_t flags,
                     uint32_t colour, uint32_t z_bits, uint32_t stencil)
{
    CALL(sub_001985B0, count, rects, flags, colour, z_bits, stencil);
}

void D3DDevice_SetIndices(uint32_t index_buffer, uint32_t base_vertex)
{
    CALL(sub_00196160, index_buffer, base_vertex);
}

void D3DDevice_DrawIndexedVertices(uint32_t primitive, uint32_t count, uint32_t indices)
{
    CALL(sub_001A0600, primitive, count, indices);
}

void D3DDevice_SetSwapCallback(uint32_t callback)
{
    CALL(sub_001963F0, callback);
}

void D3DDevice_SetViewport(const Viewport *viewport)
{
    uint32_t copy;

    g_esp -= sizeof *viewport;          /* the library reads Xbox memory */
    copy = g_esp;
    MEM32(copy)      = viewport->x;
    MEM32(copy + 4)  = viewport->y;
    MEM32(copy + 8)  = viewport->width;
    MEM32(copy + 12) = viewport->height;
    MEM32(copy + 16) = viewport->min_z;
    MEM32(copy + 20) = viewport->max_z;
    CALL(sub_00195D90, copy);
    g_esp += sizeof *viewport;
}
