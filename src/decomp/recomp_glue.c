/* Connects the decompiled C to the running recomp.
 *
 * Recompiled callers pass arguments on the emulated Xbox stack and in emulated
 * registers. Each adapter reads them, calls the plain C function, sets the
 * return value and pops the stack exactly as the original `ret` did. */
#include <stdio.h>
#define RECOMP_GENERATED_CODE
#include "recomp/gen/recomp_types.h"
#include "game.h"
#include "gfx.h"
#include "recomp/gen/recomp_funcs.h"
#include "rates.h"
#include "timing.h"
#include "custom_tracks.h"

int xbox_overlay_has(const char *relative);     /* runtime: kernel_path.c */

#define GUEST(type, address) ((type *)XBOX_PTR(address))
#define ARG(n) MEM32(g_esp + 4u + 4u * (n))     /* n-th stack argument */
#define RETURN(arg_bytes) (g_esp += 4u + (arg_bytes))

/* One line per function the first time the game calls it: proof it is in use. */
#define FIRST_CALL(name) do { \
    static int seen; \
    if (!seen) { seen = 1; fprintf(stderr, "[DECOMP] first call: %s\n", name); } \
} while (0)

void decomp_000CE420(void)
{
    uint32_t out = ARG(0);
    FIRST_CALL("Vec3_Rotate");
    Vec3_Rotate(GUEST(Vec3, out), GUEST(const Vec3, ARG(1)), GUEST(const Mat3, ARG(2)));
    g_eax = out;
    RETURN(0);
}

void decomp_000CE480(void)
{
    uint32_t out = ARG(0);
    FIRST_CALL("Vec3_InverseRotate");
    Vec3_InverseRotate(GUEST(Vec3, out), GUEST(const Mat3, ARG(1)), GUEST(const Vec3, ARG(2)));
    g_eax = out;
    RETURN(0);
}

void decomp_00019480(void)
{
    FIRST_CALL("Box_Merge");
    Box_Merge(GUEST(Box, g_ecx), GUEST(const Box, ARG(0)));
    RETURN(4);
}

void decomp_00019580(void)
{
    FIRST_CALL("Box_AddSphere");
    Box_AddSphere(GUEST(Box, g_ecx), GUEST(const Vec3, ARG(0)), MEMF(g_esp + 8u));
    RETURN(8);
}

void decomp_0003FAA0(void)
{
    uint32_t value = ARG(0);
    FIRST_CALL("Float_Wrap");
    Float_Wrap(GUEST(float, value), GUEST(const float, ARG(1)), GUEST(const float, ARG(2)));
    g_eax = value;
    RETURN(0);
}

void decomp_000E12E0(void)
{
    FIRST_CALL("Str_Compare");
    g_eax = (uint32_t)Str_Compare(GUEST(const char, ARG(0)), GUEST(const char, ARG(1)));
    RETURN(0);
}

void decomp_000E1310(void)
{
    uint32_t dst = ARG(0);
    FIRST_CALL("Str_Copy");
    Str_Copy(GUEST(char, dst), GUEST(const char, ARG(1)));
    g_eax = dst;
    RETURN(0);
}

/* Graphics layer. All are cdecl: the caller removes the arguments. */
#define ADAPTER(address, name, expression) \
    void decomp_##address(void) { FIRST_CALL(#name); expression; RETURN(0); }

ADAPTER(000E3BD0, Gfx_OnSwap,
        Gfx_OnSwap(GUEST(const SwapData, ARG(0))))
ADAPTER(000E3C00, Gfx_GetSwapTimeLeft,
        g_eax = Gfx_GetSwapTimeLeft())
ADAPTER(000E3C20, Gfx_SetState526C,
        Gfx_SetState526C(ARG(0)))
ADAPTER(000E3C50, Gfx_SetTextureColorOp,
        Gfx_SetTextureColorOp(ARG(0), ARG(1)))
ADAPTER(000E3C80, Gfx_SetStencilEnable,
        Gfx_SetStencilEnable(ARG(0)))
ADAPTER(000E3CA0, Gfx_SetStencilFunc,
        Gfx_SetStencilFunc(ARG(0)))
ADAPTER(000E3CD0, Gfx_SetStencilRef,
        Gfx_SetStencilRef(ARG(0)))
ADAPTER(000E3D00, Gfx_SetStencilOps,
        Gfx_SetStencilOps(ARG(0), ARG(1), ARG(2)))
ADAPTER(000E3F20, Gfx_Clear,
        Gfx_Clear(ARG(0)))
ADAPTER(000E3F60, Gfx_SetViewportInset,
        Gfx_SetViewportInset(ARG(0)))
ADAPTER(000E48A0, Gfx_SetPalette,
        Gfx_SetPalette(ARG(0), ARG(1)))
ADAPTER(000E4C60, Gfx_EnableState5268,
        Gfx_EnableState5268(ARG(0)))
ADAPTER(000E4CA0, Gfx_DisableState5268,
        Gfx_DisableState5268(ARG(0)))
ADAPTER(000E4D80, Gfx_InstallSwapCallback,
        Gfx_InstallSwapCallback())
ADAPTER(000E6A00, Gfx_SetTexture,
        Gfx_SetTexture(ARG(0), ARG(1)))
ADAPTER(000E73E0, Gfx_Blend_One_One,
        Gfx_Blend_One_One())
ADAPTER(000E74D0, Gfx_Blend_Zero_SrcAlpha,
        Gfx_Blend_Zero_SrcAlpha())
ADAPTER(000E75D0, Gfx_Blend_One_One_RevSubtract,
        Gfx_Blend_One_One_RevSubtract())
ADAPTER(000E76C0, Gfx_Blend_SrcAlpha_One_RevSubtract,
        Gfx_Blend_SrcAlpha_One_RevSubtract())
ADAPTER(000E77B0, Gfx_Blend_One_SrcAlpha,
        Gfx_Blend_One_SrcAlpha())
ADAPTER(000E78A0, Gfx_Blend_Zero_One,
        Gfx_Blend_Zero_One())
ADAPTER(000E7990, Gfx_Blend_Constant_InvConstant,
        Gfx_Blend_Constant_InvConstant())
ADAPTER(000E7A90, Gfx_Blend_Constant_One,
        Gfx_Blend_Constant_One())
ADAPTER(000E7B80, Gfx_Blend_DstAlpha_One,
        Gfx_Blend_DstAlpha_One())
ADAPTER(000E7C70, Gfx_Blend_InvDstAlpha_One,
        Gfx_Blend_InvDstAlpha_One())
ADAPTER(000E7D60, Gfx_Blend_SrcAlpha_One_AddSigned,
        Gfx_Blend_SrcAlpha_One_AddSigned())

void Timer_Update(uint32_t timer)
{
    g_ecx = timer;
    g_esp -= 4;                 /* placeholder return address */
    MEM32(g_esp) = 0;
    sub_000F5980();
}

/* Does a file exist? The game looks in its archive, then lists the disc folder.
 * A file only a mod has (a new model or texture) is in neither, so the mod
 * folders are asked first. */
void decomp_000F67C0(void)
{
    uint32_t path = ARG(0);
    uint32_t found;
    FIRST_CALL("File_Exists");

    found = (uint32_t)xbox_overlay_has(GUEST(const char, path));
    if (!found) {
        g_esp -= 8;             /* argument, placeholder return address */
        MEM32(g_esp + 4) = path;
        MEM32(g_esp) = 0;
        sub_000F5D60();         /* in the archive? */
        g_esp += 4;
        found = g_eax != 0;
    }
    if (!found && MEM32(0x001CF180) != 2) {
        g_esp -= 12;            /* drive letter (0: D:), path, return address */
        MEM32(g_esp + 8) = 0;
        MEM32(g_esp + 4) = path;
        MEM32(g_esp) = 0;
        sub_00115BB0();         /* on the disc itself? */
        g_esp += 8;
        found = g_eax != 0;
    }
    g_eax = found;
    RETURN(0);
}

void decomp_000188B0(void)
{
    float seconds;
    FIRST_CALL("Game_WaitFrame");
    CustomTracks_Frame();

    /* PC settings (rates.c). Both are off unless chosen. */
    if (Rates_Physics() && MEM32(RACE_STEP_RATE))
        MEM32(RACE_STEP_RATE) = Rates_Physics();
    if (Rates_Frame()) {
        /* Never shorter than 1/rate: the race counts a shorter frame as a
         * whole step and drops its leftover, which changes the game speed. */
        Rates_Sleep();
        seconds = Game_WaitFrame(1.0f / Rates_Frame());
        Rates_FrameStarted();
    } else {
        seconds = Game_WaitFrame(MEMF(SHORTEST_FRAME));
    }

    g_fp_top = (g_fp_top + 7) & 7;      /* returned in x87 ST0 */
    g_fp_stack[g_fp_top] = seconds;
    RETURN(0);
}
