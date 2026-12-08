/* Xbox (NV2A) vertex program to HLSL.
 *
 * Instruction layout and behaviour follow the runtime's interpreter
 * (xboxrecomp, nv2a_vsh_interp.c), which draws this game correctly and which
 * tools/shader_test.c compares this against. Each instruction is four words;
 * word 0 is unused. It runs a multiply-add unit (MAC) and a scalar unit (ILU)
 * side by side: both read their sources before either writes. */
#include <stdarg.h>
#include <stdio.h>
#include "vsh_hlsl.h"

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

static uint32_t bits(uint32_t word, int low, int width)
{
    return (word >> low) & ((1u << width) - 1u);
}

/* "float4 name = <source A, B or C>;" */
static void source(Text *t, const uint32_t *ins, int which, char name)
{
    uint32_t negate, swizzle, mux, reg;
    const char *xyzw = "xyzw";

    if (which == 0) {
        negate = bits(ins[1], 8, 1);   swizzle = bits(ins[1], 0, 8);
        mux = bits(ins[2], 26, 2);     reg = bits(ins[2], 28, 4);
    } else if (which == 1) {
        negate = bits(ins[2], 25, 1);  swizzle = bits(ins[2], 17, 8);
        mux = bits(ins[2], 11, 2);     reg = bits(ins[2], 13, 4);
    } else {
        negate = bits(ins[2], 10, 1);  swizzle = bits(ins[2], 2, 8);
        mux = bits(ins[3], 28, 2);
        reg = (bits(ins[2], 0, 2) << 2) | bits(ins[3], 30, 2);
    }

    emit(t, "        float4 %c = %s", name, negate ? "-" : "");
    if (mux == 1) {                                     /* temporary */
        if (reg == 12)
            emit(t, "o[0]");
        else
            emit(t, "r[%u]", reg < 12 ? reg : 0);
    } else if (mux == 2) {                              /* vertex input */
        emit(t, "v[%u]", bits(ins[1], 9, 4));
    } else {                                            /* constant */
        uint32_t index = bits(ins[1], 13, 8);
        if (bits(ins[3], 1, 1))
            emit(t, "relative(%u + a0)", index);
        else
            emit(t, "k[%u]", index < 192 ? index : 0);
    }
    emit(t, ".%c%c%c%c;\n", xyzw[(swizzle >> 6) & 3], xyzw[(swizzle >> 4) & 3],
         xyzw[(swizzle >> 2) & 3], xyzw[swizzle & 3]);
}

/* Write the chosen components (x=8 y=4 z=2 w=1) of `from` into `to`. */
static void write(Text *t, const char *to, uint32_t index, const char *from, uint32_t mask)
{
    char parts[5];
    int n = 0, i;

    for (i = 0; i < 4; i++)
        if (mask & (8u >> i))
            parts[n++] = "xyzw"[i];
    parts[n] = 0;
    if (n)
        emit(t, "        %s[%u].%s = %s.%s;\n", to, index, parts, from, parts);
}

static const char *const mac_text[16] = {
    "0", "a", "a * b", "a + c", "a * b + c",
    "(a.x * b.x + a.y * b.y + a.z * b.z).xxxx",
    "(a.x * b.x + a.y * b.y + a.z * b.z + b.w).xxxx",
    "(a.x * b.x + a.y * b.y + a.z * b.z + a.w * b.w).xxxx",
    "float4(1, a.y * b.y, a.z, b.w)",
    "(a < b ? a : b)", "(a >= b ? a : b)",
    "float4(a < b)", "float4(a >= b)",
    "a",                                                /* load address */
    "a", "a"
};

static const char *const ilu_text[8] = {
    "0", "c", "reciprocal(c.x)", "clamped_reciprocal(c.x)",
    "(1.0 / sqrt(abs(c.x))).xxxx", "exponent(c.x)", "logarithm(c.x)", "lighting(c)"
};

static const char *const preamble =
    "cbuffer VshConstants : register(b0) { float4 k[192]; };\n"
    "struct VshOutput { float4 pos, d0, d1, fog, t0, t1, t2, t3; };\n"
    "float4 relative(int i) { return k[(i < 0 || i >= 192) ? 0 : i]; }\n"
    "float4 reciprocal(float x) { return (x == 0 ? asfloat(0x7F800000u) : 1.0 / x).xxxx; }\n"
    "float4 clamped_reciprocal(float x) {\n"
    "    float f = 1.0 / x;\n"
    "    if (abs(f) < 5.42101e-20) f = f < 0 ? -5.42101e-20 : 5.42101e-20;\n"
    "    if (abs(f) > 1.884467e19) f = f < 0 ? -1.884467e19 : 1.884467e19;\n"
    "    return f.xxxx; }\n"
    "float4 exponent(float x) { return float4(exp2(floor(x)), x - floor(x), exp2(x), 1); }\n"
    "float4 logarithm(float x) {\n"
    "    float ax = abs(x), minus = asfloat(0xFF800000u);\n"
    "    if (ax == 0) return float4(minus, 1, minus, 1);\n"
    "    float e = floor(log2(ax));\n"
    "    return float4(e, ax / exp2(e), log2(ax), 1); }\n"
    "float4 lighting(float4 s) {\n"
    "    float p = clamp(s.w, -127.9961, 127.9961);\n"
    "    return float4(1, max(s.x, 0), s.x > 0 ? pow(max(s.y, 0), p) : 0, 1); }\n";

int Vsh_ToHlsl(const uint32_t (*program)[4], int count, char *out, size_t size)
{
    Text t;
    int i, n;

    t.out = out;
    t.size = size;
    t.used = 0;
    t.failed = size == 0;

    emit(&t, "%s", preamble);
    emit(&t, "VshOutput vsh(float4 v[16])\n{\n"
             "    float4 r[12], o[13];\n"
             "    int a0 = 0;\n");
    for (n = 0; n < 12; n++)
        emit(&t, "    r[%d] = 0;\n", n);
    /* Colours and texture coordinates start with w = 1; o[0] is position. */
    for (n = 0; n < 13; n++)
        emit(&t, "    o[%d] = float4(0, 0, 0, %d);\n", n, n == 3 || n == 4 || n >= 9);

    for (i = 0; i < count; i++) {
        const uint32_t *ins = program[i];
        uint32_t mac = bits(ins[1], 21, 4), ilu = bits(ins[1], 25, 3);
        uint32_t mac_mask = bits(ins[3], 24, 4), ilu_mask = bits(ins[3], 16, 4);
        uint32_t temp = bits(ins[3], 20, 4);
        uint32_t out_mask = bits(ins[3], 12, 4), out_address = bits(ins[3], 3, 8);

        emit(&t, "    {\n");
        source(&t, ins, 0, 'a');
        source(&t, ins, 1, 'b');
        source(&t, ins, 2, 'c');
        emit(&t, "        float4 m[1], s[1];\n");
        emit(&t, "        m[0] = %s;\n", mac_text[mac]);
        emit(&t, "        s[0] = %s;\n", ilu_text[ilu]);
        if (mac == 13)
            emit(&t, "        a0 = (int)floor(a.x + 0.001);\n");
        if (mac && mac != 13 && temp <= 12)
            write(&t, temp == 12 ? "o" : "r", temp == 12 ? 0 : temp, "m[0]", mac_mask);
        if (ilu) {
            /* Beside a MAC operation the scalar unit can only write r1. */
            uint32_t to = mac ? 1 : temp;
            if (to <= 12)
                write(&t, to == 12 ? "o" : "r", to == 12 ? 0 : to, "s[0]", ilu_mask);
        }
        if (out_mask) {
            const char *from = bits(ins[3], 2, 1) ? "s[0]" : "m[0]";
            if (!bits(ins[3], 11, 1))
                return -1;                      /* writes a constant */
            if (out_address < 13)
                write(&t, "o", out_address, from, out_mask);
        }
        emit(&t, "    }\n");
        if (bits(ins[3], 0, 1))
            break;
    }

    emit(&t, "    VshOutput result = { o[0], o[3], o[4], o[5], o[9], o[10], o[11], o[12] };\n"
             "    return result;\n}\n");
    return t.failed ? -1 : (int)t.used;
}
