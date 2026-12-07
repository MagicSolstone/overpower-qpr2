/* State, texture, clear, viewport and swap functions of the graphics layer. */
#include "d3d.h"
#include "gfx.h"
#include "guest.h"

/* 0x000E3BD0: called by the library at every frame swap. */
void Gfx_OnSwap(const SwapData *data)
{
    G32(GFX_SWAP_TIME_LEFT) = data->time_until_swap_vblank;
    G32(GFX_SWAP_MISSED_VBLANKS) = data->missed_vblanks;
    if (G32(GFX_MISSED_VBLANK_TOTAL) != 0xFFFFFFFFu)
        G32(GFX_MISSED_VBLANK_TOTAL) += data->missed_vblanks;
}

/* 0x000E3C00 */
uint32_t Gfx_GetSwapTimeLeft(void)
{
    return G32(GFX_SWAP_CALLBACK_SET) ? G32(GFX_SWAP_TIME_LEFT) : 0xFFFFFFFFu;
}

/* 0x000E4D80 */
void Gfx_InstallSwapCallback(void)
{
    if (!G32(GFX_SWAP_CALLBACK_SET)) {
        G32(GFX_SWAP_CALLBACK_SET) = 1;
        G32(GFX_MISSED_VBLANK_TOTAL) = 0;
        D3DDevice_SetSwapCallback(0x000E3BD0);          /* Gfx_OnSwap */
    }
}

/* 0x000E3C80 */
void Gfx_SetStencilEnable(uint32_t enable)
{
    if (G32(GFX_STENCILENABLE) != enable) {
        G32(GFX_STENCILENABLE) = enable;
        D3DDevice_SetRenderState_StencilEnable(enable);
    }
}

/* 0x000E3CA0 */
void Gfx_SetStencilFunc(uint32_t func)
{
    if (G32(GFX_STENCILFUNC) != func) {
        G32(GFX_STENCILFUNC) = func;
        D3DDevice_SetRenderState_Simple(0x40364, func);
        G32(LIB_RS_STENCILFUNC) = func;
    }
}

/* 0x000E3CD0 */
void Gfx_SetStencilRef(uint32_t ref)
{
    if (G32(GFX_STENCILREF) != ref) {
        G32(GFX_STENCILREF) = ref;
        D3DDevice_SetRenderState_Simple(0x40368, ref);
        G32(LIB_RS_STENCILREF) = ref;
    }
}

/* 0x000E3D00: not cached by the original. */
void Gfx_SetStencilOps(uint32_t fail, uint32_t zfail, uint32_t pass)
{
    D3DDevice_SetRenderState_StencilFail(fail);
    D3DDevice_SetRenderState_Simple(0x40374, zfail);
    G32(LIB_RS_STENCILZFAIL) = zfail;
    D3DDevice_SetRenderState_Simple(0x40378, pass);
    G32(LIB_RS_STENCILPASS) = pass;
}

/* 0x000E3C50 */
void Gfx_SetTextureColorOp(uint32_t stage, uint32_t op)
{
    if (G32(GFX_TEXTURE_COLOROP + stage * 4) != op) {
        G32(LIB_DIRTY_FLAGS) |= LIB_DIRTY_TEXTURE_STAGES;
        G32(LIB_TEXTURE_STATE(stage, LIB_TSS_COLOROP)) = op;
        G32(GFX_TEXTURE_COLOROP + stage * 4) = op;
    }
}

/* 0x000E48A0: `palette` points to the game's palette object; +4 is the
 * library palette. */
void Gfx_SetPalette(uint32_t stage, uint32_t palette)
{
    if (!palette) {
        G32(GFX_PALETTE + stage * 4) = 0;
    } else if (G32(GFX_PALETTE + stage * 4) != palette) {
        G32(GFX_PALETTE + stage * 4) = palette;
        D3DDevice_SetPalette(stage, G32(palette + 4));
    }
}

/* 0x000E6A00. Game texture object: +0x00 and +0x04 library textures (+0x04
 * wins), +0x14 palette object, +0x28 non-zero when usable. */
void Gfx_SetTexture(uint32_t stage, uint32_t texture)
{
    uint32_t library, palette;

    if (!texture || !G32(texture + 0x28)) {
        G32(GFX_TEXTURE + stage * 4) = 0;
        D3DDevice_SetTexture(stage, 0);
        G32(GFX_PALETTE + stage * 4) = 0;
        return;
    }
    if (G32(GFX_TEXTURE + stage * 4) == texture) {
        palette = G32(texture + 0x14);
        if (palette)
            Gfx_SetPalette(stage, palette);
        return;
    }
    G32(GFX_TEXTURE + stage * 4) = texture;
    library = G32(texture + 4);
    if (!library)
        library = G32(texture);
    D3DDevice_SetTexture(stage, library);
    palette = G32(texture + 0x14);
    if (palette)
        Gfx_SetPalette(stage, palette);
    else
        G32(GFX_PALETTE + stage * 4) = 0;
}

/* 0x000E3C20 */
void Gfx_SetState526C(uint32_t value)
{
    G32(GFX_STATE_526C) = value;
    G32(LIB_DIRTY_FLAGS) |= LIB_DIRTY_STATE_2000;
    G32(LIB_RS_UNKNOWN_526C) = value;
}

static void set_state_5268(uint32_t value)
{
    G32(GFX_STATE_5268) = value;
    G32(LIB_DIRTY_FLAGS) |= LIB_DIRTY_STATE_2000;
    G32(LIB_RS_UNKNOWN_5268) = value;
}

/* 0x000E4C60: does nothing when `skip` is non-zero. */
void Gfx_EnableState5268(uint32_t skip)
{
    if (!skip && !G32(GFX_STATE_5268))
        set_state_5268(1);
}

/* 0x000E4CA0 */
void Gfx_DisableState5268(uint32_t skip)
{
    if (!skip && G32(GFX_STATE_5268))
        set_state_5268(0);
}

/* 0x000E3F20: mask bit 0 colour, bit 1 depth, bit 2 stencil. */
void Gfx_Clear(uint32_t mask)
{
    uint32_t flags = 0;

    if (!mask)
        return;
    if (mask & 1)
        flags = 0xF0;
    if (mask & 2)
        flags |= 1;
    if (mask & 4)
        flags |= 2;
    D3DDevice_Clear(1, GFX_CLEAR_RECT, flags, G32(GFX_CLEAR_COLOUR),
                    0x3F800000u /* 1.0f */, 0);
}

/* 0x000E3F60: viewport is the clear rectangle shrunk by `inset` pixels. */
void Gfx_SetViewportInset(uint32_t inset)
{
    Viewport view;

    view.x = G32(GFX_CLEAR_RECT) + inset;
    view.y = G32(GFX_CLEAR_RECT + 4) + inset;
    view.width = G32(GFX_CLEAR_RECT + 8) - view.x - inset;
    view.height = G32(GFX_CLEAR_RECT + 12) - view.y - inset;
    view.min_z = 0;
    view.max_z = 0x3F800000u;                          /* 1.0f */
    D3DDevice_SetViewport(&view);
}
