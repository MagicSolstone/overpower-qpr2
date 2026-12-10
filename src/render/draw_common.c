/* See draw_common.h. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "draw_common.h"
#include "psh_hlsl.h"
#include "vsh_hlsl.h"

/* What the vertex shader hands to the pixel shader. */
#define STAGE_STRUCT \
    "struct Out { float4 pos : SV_Position; float4 d0 : COLOR0; float4 d1 : COLOR1;" \
    " float4 t[4] : TEXCOORD0; float fog : FOG; };\n"

/* Per-draw values, read by both shaders. */
#define DRAW_BUFFER \
    "cbuffer Draw : register(b1) { uint4 stream_at[2]; uint4 stream_stride[2];" \
    " float4 screen; float4 alpha; float4 uv[4]; float4 fog_setup; float4 fog_color; };\n"

static const char *const fetch_code =
    "ByteAddressBuffer vertex_data : register(t0);\n"
    DRAW_BUFFER
    "uint load32(uint a) { uint s = (a & 3) * 8; uint w = vertex_data.Load(a & ~3u);\n"
    "    return s ? (w >> s) | (vertex_data.Load((a & ~3u) + 4) << (32 - s)) : w; }\n"
    "uint load16(uint a) { return load32(a) & 0xFFFF; }\n"
    "float unpack_signed(uint u, uint bits) { int s = (int)(u << (32 - bits)) >> (32 - bits);\n"
    "    return max((float)s / (float)((1u << (bits - 1)) - 1), -1.0); }\n"
    "float sint16(uint u) { return (float)((int)(u << 16) >> 16); }\n";

/* Code reading one attribute, `type` being the Xbox format byte. */
static int attribute(char *out, int room, int reg, unsigned type, int stream, unsigned offset)
{
    unsigned kind = type & 15, count = type >> 4, c;
    int n;

    n = snprintf(out, room, "    { uint a = stream_at[%d][%d] + id * stream_stride[%d][%d] + %u;\n",
                 stream / 4, stream % 4, stream / 4, stream % 4, offset);
    if (type == 0x40) {
        n += snprintf(out + n, room - n, "      uint u = load32(a); v[%d] = float4((u >> 16) & 255, "
                      "(u >> 8) & 255, u & 255, u >> 24) / 255.0; }\n", reg);
        return n;
    }
    if (kind == 6) {
        n += snprintf(out + n, room - n, "      uint u = load32(a); v[%d] = float4(unpack_signed(u, 11), "
                      "unpack_signed(u >> 11, 11), unpack_signed(u >> 22, 10), 1); }\n", reg);
        return n;
    }
    for (c = 0; c < count && c < 4; c++) {
        const char *part = c == 0 ? "x" : c == 1 ? "y" : c == 2 ? "z" : "w";
        if (kind == 2)
            n += snprintf(out + n, room - n, "      v[%d].%s = asfloat(load32(a + %u));\n", reg, part, 4 * c);
        else if (kind == 1)
            n += snprintf(out + n, room - n, "      v[%d].%s = unpack_signed(load16(a + %u), 16);\n", reg, part, 2 * c);
        else if (kind == 5)
            n += snprintf(out + n, room - n, "      v[%d].%s = sint16(load16(a + %u));\n", reg, part, 2 * c);
        else
            n += snprintf(out + n, room - n, "      v[%d].%s = (load32(a + %u) & 255) / 255.0;\n", reg, part, c);
    }
    n += snprintf(out + n, room - n, "    }\n");
    return n;
}

static unsigned attribute_bytes(unsigned type)
{
    unsigned kind = type & 15, count = type >> 4;
    if (type == 0x40 || kind == 6) return 4;
    if (kind == 2) return 4 * count;
    if (kind == 1 || kind == 5) return 2 * count;
    return count;
}

void Draw_VertexShaderSource(char *code, size_t room, const uint32_t *program,
                             unsigned program_words, const uint32_t *declaration)
{
    unsigned offset[CAPTURE_STREAMS] = { 0 }, i;
    int n, stream = 0;

    n = (int)strlen(strcpy(code, fetch_code));
    n += Vsh_ToHlsl((const uint32_t (*)[4])program, (int)program_words / 4, code + n, room - n - 16384);
    n += snprintf(code + n, room - n,
                  STAGE_STRUCT
                  "Out main(uint id : SV_VertexID)\n{\n    float4 v[16];\n"
                  "    [unroll] for (int i = 0; i < 16; i++) v[i] = float4(0, 0, 0, 1);\n");
    for (i = 0; declaration[i] != 0xFFFFFFFFu; i++) {
        uint32_t token = declaration[i];
        if (token >> 29 == 1) {
            stream = token & 15;
        } else if (token >> 29 == 2) {
            if (token & 0x10000000u) {                  /* skip dwords */
                offset[stream] += 4 * ((token >> 16) & 15);
            } else {
                unsigned type = (token >> 16) & 255, reg = token & 31;
                if (type != 0x02 && reg < 16 && stream < CAPTURE_STREAMS) {
                    n += attribute(code + n, (int)(room - n), (int)reg, type, stream, offset[stream]);
                    offset[stream] += attribute_bytes(type);
                }
            }
        }
    }
    snprintf(code + n, room - n,
             "    VshOutput r = vsh(v);\n    Out o;\n    float4 p = r.pos;\n"
             "    o.pos = float4(((p.x - screen.x) / screen.z * 2 - 1) * p.w,\n"
             "                   (1 - (p.y - screen.y) / screen.w * 2) * p.w,\n"
             "                   p.z / 16777215.0 * p.w, p.w);\n"
             "    o.d0 = saturate(r.d0);\n    o.d1 = saturate(r.d1);\n"
             "    o.t[0] = r.t0; o.t[1] = r.t1; o.t[2] = r.t2; o.t[3] = r.t3;\n"
             "    o.fog = r.fog.x;\n    return o;\n}\n");
}

/* alpha: x is the test (0 off, else 1 + the comparison), y the reference.
 * uv[stage]: xy scales the coordinates, z says there is a texture. */
void Draw_PixelShaderSource(char *code, size_t room, const uint32_t *def)
{
    int n, stage;

    n = snprintf(code, room, "%s%s", DRAW_BUFFER STAGE_STRUCT,
                 "Texture2D image[4] : register(t0);\nSamplerState sampling[4] : register(s0);\n");
    if (def)
        n += Psh_ToHlsl(def, code + n, room - n);
    else                                    /* no setup recorded */
        n += snprintf(code + n, room - n,
                      "float4 psh(float4 v0, float4 v1, float4 fog, float4 t[4]) { return v0 * t[0]; }\n");
    n += snprintf(code + n, room - n, "float4 main(Out i) : SV_Target {\n    float4 t[4];\n");
    for (stage = 0; stage < 4; stage++) {
        int mode = def ? Psh_TextureMode(def, stage) : stage == 0;
        if (mode)
            n += snprintf(code + n, room - n,
                          "    { float2 at = i.t[%d].xy / (i.t[%d].w != 0 ? i.t[%d].w : 1) * uv[%d].xy;\n"
                          "      t[%d] = uv[%d].z == 0 ? float4(1, 1, 1, 1) : image[%d].Sample(sampling[%d], at); }\n",
                          stage, stage, stage, stage, stage, stage, stage, stage);
        else
            n += snprintf(code + n, room - n, "    t[%d] = float4(0, 0, 0, 1);\n", stage);
    }
    snprintf(code + n, room - n,
             "    float4 fog = float4(fog_color.rgb, 1);\n"
             "    if (fog_setup.x > 0) {\n"
             "        float d = i.fog, mode = fog_setup.x - 1;\n"
             "        fog.a = saturate(mode == 1 ? exp(-d * fog_setup.w)\n"
             "              : mode == 2 ? exp(-d * d * fog_setup.w * fog_setup.w)\n"
             "              : mode == 3 ? (fog_setup.z - d) / (fog_setup.z - fog_setup.y) : d);\n"
             "    }\n"
             "    float4 c = psh(i.d0, i.d1, fog, t);\n"
             "    if (alpha.x > 0) {\n"
             "        int test = (int)alpha.x - 1;\n"
             "        float a = floor(c.a * 255 + 0.5);\n"
             "        bool keep = (a < alpha.y && (test & 1)) || (a == alpha.y && (test & 2))\n"
             "            || (a > alpha.y && (test & 4));\n"
             "        if (!keep) discard;\n    }\n    return alpha.z > 0 ? float4(c.rgb, 1) : c;\n}\n");
}

/* The part of the target the game is drawing to: its viewport, kept inside the
 * target (the library asks for a huge one meaning "all of it"). Split screen
 * gives each player a quarter. */
void Draw_Area(const CaptureTarget *t, const uint32_t viewport[4], uint32_t area[4])
{
    area[0] = viewport[0] < t->width ? viewport[0] : 0;
    area[1] = viewport[1] < t->height ? viewport[1] : 0;
    area[2] = viewport[2] && viewport[2] < t->width - area[0] ? viewport[2] : t->width - area[0];
    area[3] = viewport[3] && viewport[3] < t->height - area[1] ? viewport[3] : t->height - area[1];
}

void Draw_Colour(uint32_t argb, float out[4])
{
    out[0] = ((argb >> 16) & 255) / 255.0f;
    out[1] = ((argb >> 8) & 255) / 255.0f;
    out[2] = (argb & 255) / 255.0f;
    out[3] = (argb >> 24) / 255.0f;
}

void Draw_VertexConstants(void *out, const void *recorded, const uint32_t viewport[4])
{
    /* The library sets the screen conversion itself, in 58 and 59. */
    float *k4 = (float *)out + 58 * 4;

    memcpy(out, recorded, CAPTURE_CONSTANTS);
    k4[0] = viewport[2] * 0.5f;  k4[1] = viewport[3] * -0.5f;
    k4[2] = 16777215.0f;         k4[3] = 0;
    k4[4] = viewport[0] + viewport[2] * 0.5f;
    k4[5] = viewport[1] + viewport[3] * 0.5f;
    k4[6] = 0;                   k4[7] = 0;
}

void Draw_Constants(DrawConstants *out, const CaptureDraw *d,
                    const uint32_t stream_at[CAPTURE_STREAMS], const uint32_t area[4],
                    const float uv[4][4])
{
    int k;

    for (k = 0; k < CAPTURE_STREAMS; k++) {
        out->stream_at[k] = stream_at[k];
        out->stream_stride[k] = d->stream_stride[k];
    }
    for (k = 0; k < 4; k++)
        out->screen[k] = (float)area[k];
    memcpy(out->uv, uv, sizeof out->uv);
    out->fog_setup[0] = d->fog_enable ? (float)(1 + d->fog_mode) : 0;
    memcpy(&out->fog_setup[1], &d->fog_start, 4);
    memcpy(&out->fog_setup[2], &d->fog_end, 4);
    memcpy(&out->fog_setup[3], &d->fog_density, 4);
    Draw_Colour(d->fog_color, out->fog_color);
    out->fog_color[3] = 1;
    out->alpha[0] = d->alpha_test ? (float)(1 + (d->alpha_func & 7)) : 0;
    out->alpha[1] = (float)(d->alpha_ref & 255);
    out->alpha[2] = out->alpha[3] = 0;
    /* QPR2_FULL_ALPHA (testing): 1 = solid draws that are alpha tested (leaves),
     * 2 = every draw that is not blended write alpha 1 into the picture. Draws that
     * add light by the picture's alpha (one minus destination alpha) then add
     * nothing over them. */
    {
        static int mode = -1;
        if (mode < 0) {
            const char *text = getenv("QPR2_FULL_ALPHA");
            mode = text ? atoi(text) : 0;
        }
        if (!d->blend && ((mode == 1 && d->alpha_test) || mode == 2))
            out->alpha[2] = 1;
    }
}
