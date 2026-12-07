/* Blend presets. The original has eleven near-identical copies (0x000E73E0 to
 * 0x000E7D60) that differ only in the three values passed to set_blend. */
#include "d3d.h"
#include "gfx.h"
#include "guest.h"

/* Send a state to the GPU only when it differs from the game's copy. */
static void apply(uint32_t cache, uint32_t library, uint32_t command, uint32_t value)
{
    if (G32(cache) != value) {
        G32(cache) = value;
        D3DDevice_SetRenderState_Simple(command, value);
        G32(library) = value;
    }
}

static void set_blend(uint32_t source, uint32_t destination, uint32_t operation)
{
    uint32_t alpha_ref = G32(GFX_ALPHAREF_WANTED);

    apply(GFX_ALPHAREF, LIB_RS_ALPHAREF, 0x40340, alpha_ref);

    if (!G32(GFX_ALPHABLENDENABLE)) {
        G32(GFX_ALPHABLENDENABLE) = 1;
        D3DDevice_SetRenderState_Simple(0x40304, 1);
        G32(LIB_RS_ALPHABLENDENABLE) = 1;

        if (!G32(GFX_STAGE0_ALPHA_READY)) {
            if (G32(GFX_STAGE0_ALPHAOP) != 4) {         /* 4 = modulate */
                G32(LIB_DIRTY_FLAGS) |= LIB_DIRTY_TEXTURE_STAGES;
                G32(LIB_TEXTURE_STATE(0, LIB_TSS_ALPHAOP)) = 4;
                G32(GFX_STAGE0_ALPHAOP) = 4;
            }
            G32(GFX_STAGE0_ALPHA_READY) = 1;
        }
    }

    apply(GFX_SRCBLEND, LIB_RS_SRCBLEND, 0x40344, source);
    apply(GFX_DESTBLEND, LIB_RS_DESTBLEND, 0x40348, destination);
    apply(GFX_BLENDOP, LIB_RS_BLENDOP, 0x40350, operation);
}

void Gfx_Blend_One_One(void)               { set_blend(BLEND_ONE, BLEND_ONE, BLENDOP_ADD); }
void Gfx_Blend_Zero_SrcAlpha(void)         { set_blend(BLEND_ZERO, BLEND_SRC_ALPHA, BLENDOP_ADD); }
void Gfx_Blend_One_One_RevSubtract(void)   { set_blend(BLEND_ONE, BLEND_ONE, BLENDOP_REVERSE_SUBTRACT); }
void Gfx_Blend_SrcAlpha_One_RevSubtract(void) { set_blend(BLEND_SRC_ALPHA, BLEND_ONE, BLENDOP_REVERSE_SUBTRACT); }
void Gfx_Blend_One_SrcAlpha(void)          { set_blend(BLEND_ONE, BLEND_SRC_ALPHA, BLENDOP_ADD); }
void Gfx_Blend_Zero_One(void)              { set_blend(BLEND_ZERO, BLEND_ONE, BLENDOP_ADD); }
void Gfx_Blend_Constant_InvConstant(void)  { set_blend(BLEND_CONSTANT, BLEND_INV_CONSTANT, BLENDOP_ADD); }
void Gfx_Blend_Constant_One(void)          { set_blend(BLEND_CONSTANT, BLEND_ONE, BLENDOP_ADD); }
void Gfx_Blend_DstAlpha_One(void)          { set_blend(BLEND_DST_ALPHA, BLEND_ONE, BLENDOP_ADD); }
void Gfx_Blend_InvDstAlpha_One(void)       { set_blend(BLEND_INV_DST_ALPHA, BLEND_ONE, BLENDOP_ADD); }
void Gfx_Blend_SrcAlpha_One_AddSigned(void) { set_blend(BLEND_SRC_ALPHA, BLEND_ONE, BLENDOP_ADD_SIGNED); }
