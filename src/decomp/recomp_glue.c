/* Connects the decompiled C to the running recomp.
 *
 * Recompiled callers pass arguments on the emulated Xbox stack and in emulated
 * registers. Each adapter reads them, calls the plain C function, sets the
 * return value and pops the stack exactly as the original `ret` did. */
#include <stdio.h>
#define RECOMP_GENERATED_CODE
#include "recomp/gen/recomp_types.h"
#include "game.h"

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
