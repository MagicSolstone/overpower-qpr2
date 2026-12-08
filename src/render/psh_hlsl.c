/* The Xbox pixel shader is a setup of up to eight "register combiner" stages and
 * a final one, as in NVIDIA's published NV_register_combiners. Each stage forms
 * two products, A*B and C*D, in colour and again in alpha, and stores them or
 * their sum. The library takes the setup as 60 words:
 *
 *   0 alpha inputs[8]    8 final ABCD    9 final EFG    10 constant0[8]
 *   18 constant1[8]      26 alpha outputs[8]            34 colour inputs[8]
 *   43 final constant0   44 final constant1             45 colour outputs[8]
 *   53 stage count and flags             54 texture modes */
#include <stdarg.h>
#include <stdio.h>
#include "psh_hlsl.h"

typedef struct {
    char *out;
    size_t size, used;
    int failed;
} Text;

static void emit(Text *t, const char *format, ...)
{
    va_list args;
    int n;

    if (t->failed)
        return;
    va_start(args, format);
    n = vsnprintf(t->out + t->used, t->size - t->used, format, args);
    va_end(args);
    if (n < 0 || (size_t)n >= t->size - t->used)
        t->failed = 1;
    else
        t->used += (size_t)n;
}

int Psh_TextureMode(const uint32_t *definition, int stage)
{
    return (int)((definition[54] >> (5 * stage)) & 31);
}

static void colour_constant(Text *t, int reg, uint32_t argb)
{
    emit(t, "    r[%d] = float4(%u, %u, %u, %u) / 255.0;\n", reg,
         argb >> 16 & 255, argb >> 8 & 255, argb & 255, argb >> 24);
}

/* The scale and shift a stage can apply to its results. */
static const char *scaled(uint32_t output)
{
    switch (output >> 15 & 7) {
    case 1:  return "clamp(%s - 0.5, -1, 1)";
    case 2:  return "clamp(%s * 2, -1, 1)";
    case 3:  return "clamp((%s - 0.5) * 2, -1, 1)";
    case 4:  return "clamp(%s * 4, -1, 1)";
    case 6:  return "clamp(%s * 0.5, -1, 1)";
    default: return "clamp(%s, -1, 1)";
    }
}

static void results(Text *t, const char *suffix, uint32_t output, int alpha, int mux_msb)
{
    const char *type = alpha ? "float" : "float3";
    char text[96];
    char product[2][64];
    int i;

    for (i = 0; i < 2; i++) {               /* CD is bit 12, AB bit 13 */
        const char *a = i ? "c" : "a", *b = i ? "d" : "b";
        int dot = !alpha && (output >> (i ? 12 : 13) & 1);
        snprintf(product[i], sizeof product[i], dot ? "dot(%s%s, %s%s).xxx" : "(%s%s * %s%s)",
                 a, suffix, b, suffix);
    }
    snprintf(text, sizeof text, scaled(output), product[0]);
    emit(t, "        %s ab%s = %s;\n", type, suffix, text);
    snprintf(text, sizeof text, scaled(output), product[1]);
    emit(t, "        %s cd%s = %s;\n", type, suffix, text);
    if (output & 0x4000) {                  /* choose by r0's alpha */
        char choice[160];
        snprintf(choice, sizeof choice, "(%s ? %s : %s)",
                 mux_msb ? "r[12].a < 0.5" : "fmod(floor(r[12].a * 255 + 0.5), 2) == 0",
                 product[0], product[1]);
        emit(t, "        %s sum%s = clamp(%s, -1, 1);\n", type, suffix, choice);
    } else {
        char both[160];
        snprintf(both, sizeof both, "(%s + %s)", product[0], product[1]);
        emit(t, "        %s sum%s = ", type, suffix);
        emit(t, scaled(output), both);
        emit(t, ";\n");
    }
}

static void stores(Text *t, uint32_t output, int alpha)
{
    const char *part = alpha ? "a" : "rgb", *suffix = alpha ? "_a" : "_c";
    uint32_t cd = output & 15, ab = output >> 4 & 15, sum = output >> 8 & 15;

    if (ab)  emit(t, "        r[%u].%s = ab%s;\n", ab, part, suffix);
    if (cd)  emit(t, "        r[%u].%s = cd%s;\n", cd, part, suffix);
    if (sum) emit(t, "        r[%u].%s = sum%s;\n", sum, part, suffix);
    if (!alpha && ab && (output & 0x80000))     /* blue also goes to alpha */
        emit(t, "        r[%u].a = ab_c.b;\n", ab);
    if (!alpha && cd && (output & 0x40000))
        emit(t, "        r[%u].a = cd_c.b;\n", cd);
}

/* An input byte holds a register (bits 0-3), whether to take its alpha (bit 4)
 * and one of eight mappings of the value (bits 5-7). */
static const char *const mappings =
    "#define MAP0(x) max(x, 0)\n"
    "#define MAP1(x) (1 - saturate(x))\n"
    "#define MAP2(x) (2 * max(x, 0) - 1)\n"
    "#define MAP3(x) (1 - 2 * max(x, 0))\n"
    "#define MAP4(x) (max(x, 0) - 0.5)\n"
    "#define MAP5(x) (0.5 - max(x, 0))\n"
    "#define MAP6(x) (x)\n"
    "#define MAP7(x) (-(x))\n";

int Psh_ToHlsl(const uint32_t *definition, char *out, size_t size)
{
    Text t;
    uint32_t count = definition[53] & 0xFF, flags = definition[53] >> 8, stage, i;
    int mux_msb = flags & 1, unique_c0 = flags >> 4 & 1, unique_c1 = flags >> 8 & 1;

    t.out = out;
    t.size = size;
    t.used = 0;
    t.failed = size == 0;
    if (count > 8)
        count = 8;

    emit(&t, "%s", mappings);
    emit(&t, "float4 psh(float4 v0, float4 v1, float4 fog, float4 t[4])\n{\n"
             "    float4 r[16];\n"
             "    [unroll] for (int i = 0; i < 16; i++) r[i] = 0;\n"
             "    r[3] = fog; r[4] = v0; r[5] = v1;\n"
             "    r[8] = t[0]; r[9] = t[1]; r[10] = t[2]; r[11] = t[3];\n");
    emit(&t, "    r[12].a = %s;\n", Psh_TextureMode(definition, 0) ? "t[0].a" : "1");

    for (stage = 0; stage < count; stage++) {
        uint32_t colour_in = definition[34 + stage], alpha_in = definition[stage];
        uint32_t colour_out = definition[45 + stage], alpha_out = definition[26 + stage];

        colour_constant(&t, 1, definition[10 + (unique_c0 ? stage : 0)]);
        colour_constant(&t, 2, definition[18 + (unique_c1 ? stage : 0)]);
        emit(&t, "    {\n");
        for (i = 0; i < 4; i++) {
            char name[8] = { (char)('a' + i), 0 };
            /* inputs are named a_c..d_c and a_a..d_a */
            emit(&t, "        float3 %s_c; { float3 x = r[%u].%s; ", name,
                 colour_in >> (24 - 8 * i) & 15, (colour_in >> (24 - 8 * i) & 16) ? "aaa" : "rgb");
            emit(&t, "%s_c = MAP%u(x); }\n", name, colour_in >> (24 - 8 * i + 5) & 7);
            emit(&t, "        float %s_a; { float x = r[%u].%s; ", name,
                 alpha_in >> (24 - 8 * i) & 15, (alpha_in >> (24 - 8 * i) & 16) ? "a" : "b");
            emit(&t, "%s_a = MAP%u(x); }\n", name, alpha_in >> (24 - 8 * i + 5) & 7);
        }
        results(&t, "_c", colour_out, 0, mux_msb);
        results(&t, "_a", alpha_out, 1, mux_msb);
        stores(&t, colour_out, 0);
        stores(&t, alpha_out, 1);
        emit(&t, "    }\n");
    }

    if (definition[8] || definition[9]) {
        uint32_t abcd = definition[8], efg = definition[9];
        static const char names[7] = "ABCDEF";

        colour_constant(&t, 1, definition[43]);
        colour_constant(&t, 2, definition[44]);
        emit(&t, "    {\n        float3 first = r[12].rgb, second = r[5].rgb;\n");
        if (efg & 0x80) emit(&t, "        first = 1 - saturate(first);\n");
        if (efg & 0x40) emit(&t, "        second = 1 - saturate(second);\n");
        emit(&t, "        r[14] = float4(%s(first + second), 0);\n", (efg & 0x20) ? "saturate" : "");
        for (i = 4; i < 6; i++) {
            uint32_t byte = efg >> (24 - 8 * (i - 4)) & 0xFF;
            emit(&t, "        float3 %c; { float3 x = r[%u].%s; %c = MAP%u(x); }\n", names[i],
                 byte & 15, (byte & 16) ? "aaa" : "rgb", names[i], byte >> 5);
        }
        emit(&t, "        r[15] = float4(E * F, 0);\n");
        for (i = 0; i < 4; i++) {
            uint32_t byte = abcd >> (24 - 8 * i) & 0xFF;
            emit(&t, "        float3 %c; { float3 x = r[%u].%s; %c = MAP%u(x); }\n", names[i],
                 byte & 15, (byte & 16) ? "aaa" : "rgb", names[i], byte >> 5);
        }
        {
            uint32_t g = efg >> 8 & 0xFF;
            emit(&t, "        float G; { float x = r[%u].%s; G = MAP%u(x); }\n",
                 g & 15, (g & 16) ? "a" : "b", g >> 5);
        }
        emit(&t, "        return saturate(float4(A * B + (1 - A) * C + D, G));\n    }\n}\n");
    } else {
        /* No final stage of its own: the library supplies one that adds
         * the fog. */
        emit(&t, "    return saturate(float4(lerp(fog.rgb, r[12].rgb, saturate(fog.a)), r[12].a));\n}\n");
    }
    return t.failed ? -1 : (int)t.used;
}
