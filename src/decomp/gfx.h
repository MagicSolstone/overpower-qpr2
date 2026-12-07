/* The game's graphics layer: thin, cached wrappers over Direct3D. */
#ifndef QPR2_GFX_H
#define QPR2_GFX_H

#include <stdint.h>

/* Library state the game writes directly instead of calling a function.
 * Slot names follow the Xbox Direct3D state order; each one that is also sent
 * as a GPU command here agrees with that command. */
#define LIB_DIRTY_FLAGS             0x001A50F0u
#define LIB_DIRTY_TEXTURE_STAGES    0x00000800u
#define LIB_DIRTY_STATE_2000        0x00002000u
#define LIB_TEXTURE_STATE(stage, slot) (0x001A2EA0u + (stage) * 128u + (slot) * 4u)
#define LIB_TSS_COLOROP             12u
#define LIB_TSS_ALPHAOP             16u
#define LIB_RS_ALPHABLENDENABLE     0x001A51E4u
#define LIB_RS_ALPHAREF             0x001A51ECu
#define LIB_RS_SRCBLEND             0x001A51F0u
#define LIB_RS_DESTBLEND            0x001A51F4u
#define LIB_RS_STENCILZFAIL         0x001A5208u
#define LIB_RS_STENCILPASS          0x001A520Cu
#define LIB_RS_STENCILFUNC          0x001A5210u
#define LIB_RS_STENCILREF           0x001A5214u
#define LIB_RS_BLENDOP              0x001A5220u
#define LIB_RS_UNKNOWN_5268         0x001A5268u
#define LIB_RS_UNKNOWN_526C         0x001A526Cu

/* The game's own copies, used to skip redundant changes. */
#define GFX_MISSED_VBLANK_TOTAL     0x001CF198u   /* -1 stops counting */
#define GFX_ALPHABLENDENABLE        0x001DC364u
#define GFX_STENCILFUNC             0x001DC384u
#define GFX_TEXTURE_COLOROP         0x001DC398u   /* per stage */
#define GFX_BLENDOP                 0x001DC3ACu
#define GFX_STENCILENABLE           0x001DC3D0u
#define GFX_STATE_526C              0x001DC400u
#define GFX_STENCILREF              0x001DC414u
#define GFX_ALPHAREF_WANTED         0x001DC418u
#define GFX_ALPHAREF                0x001DC41Cu
#define GFX_SRCBLEND                0x001DC440u
#define GFX_PALETTE                 0x001DC460u   /* per stage */
#define GFX_TEXTURE                 0x001DE3B8u   /* per stage */
#define GFX_CLEAR_RECT              0x001DE3F0u   /* left, top, right, bottom */
#define GFX_STAGE0_ALPHA_READY      0x001DE418u
#define GFX_STAGE0_ALPHAOP          0x001DE434u
#define GFX_DESTBLEND               0x001DE444u
#define GFX_STATE_5268              0x001DE448u
#define GFX_SWAP_TIME_LEFT          0x001DE488u
#define GFX_SWAP_MISSED_VBLANKS     0x001DE48Cu
#define GFX_SWAP_CALLBACK_SET       0x001DE494u
#define GFX_CLEAR_COLOUR            0x001DE61Cu

/* Blend factors and operations as the GPU numbers them. */
enum {
    BLEND_ZERO = 0, BLEND_ONE = 1, BLEND_SRC_ALPHA = 0x302,
    BLEND_DST_ALPHA = 0x304, BLEND_INV_DST_ALPHA = 0x305,
    BLEND_CONSTANT = 0x8001, BLEND_INV_CONSTANT = 0x8002,
    BLENDOP_ADD = 0x8006, BLENDOP_REVERSE_SUBTRACT = 0x800B,
    BLENDOP_ADD_SIGNED = 0xF006
};

/* What the library passes to the swap callback. */
typedef struct {
    uint32_t swap, swap_vblank, missed_vblanks, time_until_swap_vblank;
} SwapData;

/* gfx_state.c */
void Gfx_OnSwap(const SwapData *data);
uint32_t Gfx_GetSwapTimeLeft(void);
void Gfx_InstallSwapCallback(void);
void Gfx_SetStencilEnable(uint32_t enable);
void Gfx_SetStencilFunc(uint32_t func);
void Gfx_SetStencilRef(uint32_t ref);
void Gfx_SetStencilOps(uint32_t fail, uint32_t zfail, uint32_t pass);
void Gfx_SetTextureColorOp(uint32_t stage, uint32_t op);
void Gfx_SetPalette(uint32_t stage, uint32_t palette);
void Gfx_SetTexture(uint32_t stage, uint32_t texture);
void Gfx_SetState526C(uint32_t value);
void Gfx_EnableState5268(uint32_t skip);
void Gfx_DisableState5268(uint32_t skip);
void Gfx_Clear(uint32_t mask);
void Gfx_SetViewportInset(uint32_t inset);

/* gfx_blend.c: the game picks one of these per material. */
void Gfx_Blend_One_One(void);
void Gfx_Blend_Zero_SrcAlpha(void);
void Gfx_Blend_One_One_RevSubtract(void);
void Gfx_Blend_SrcAlpha_One_RevSubtract(void);
void Gfx_Blend_One_SrcAlpha(void);
void Gfx_Blend_Zero_One(void);
void Gfx_Blend_Constant_InvConstant(void);
void Gfx_Blend_Constant_One(void);
void Gfx_Blend_DstAlpha_One(void);
void Gfx_Blend_InvDstAlpha_One(void);
void Gfx_Blend_SrcAlpha_One_AddSigned(void);

#endif
