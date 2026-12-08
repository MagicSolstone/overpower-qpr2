/* Our renderer: draws what the game asked for with Direct3D 11. The game's
 * vertex shaders are translated by vsh_hlsl.c and read vertex data as the game
 * stores it; pixels are coloured by its pixel shader setups, translated by
 * psh_hlsl.c. */
#define COBJMACROS
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <windows.h>
#include <d3d11_1.h>
#include <d3dcompiler.h>
#include "psh_hlsl.h"
#include "renderer.h"
#include "replacements.h"
#include "texture_format.h"
#include "vsh_hlsl.h"

#pragma comment(lib, "dxguid.lib")      /* IID_ID3D11DeviceContext1 */

#define MAX_REFS    1024
#define MAX_SHADERS 256

#define CHECK(call) do { HRESULT hr_ = (call); if (FAILED(hr_)) { \
    fprintf(stderr, "[RENDER] failed %08lX at line %d\n", (unsigned long)hr_, __LINE__); \
    s_fail(); } } while (0)

static ID3D11Device *device;
static ID3D11DeviceContext *context;
static void (*s_fail)(void);
static unsigned scale, s_frame;
static RendererStats s_stats;

typedef struct {
    uint32_t handle, words, length;
    uint32_t program[544], declaration[64];
    ID3D11VertexShader *shader;
    int broken;
} Shader;
static Shader shaders[MAX_SHADERS];
static int shader_count;

typedef struct {
    uint32_t handle, definition[PSH_WORDS];
    ID3D11PixelShader *shader;
} Pixel;
static Pixel pixels_of[MAX_SHADERS];
static int pixel_count;
static ID3D11PixelShader *plain_pixel_shader;

/* ---- vertex shaders --------------------------------------------------- */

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

/* Building a shader takes long enough to be seen as a pause, so each one is
 * kept in a folder beside the program and read back the next time. The files
 * come from the game's own shaders: they are not ours to pass on. */
static void cache_name(char *path, size_t room, const char *code, const char *entry,
                       const char *target)
{
    const char *part[3];
    uint64_t hash = 14695981039346656037ull;    /* FNV-1a */
    char *slash;
    int i;

    part[0] = code;
    part[1] = entry;
    part[2] = target;
    for (i = 0; i < 3; i++) {
        const char *c = part[i];
        do
            hash = (hash ^ (uint8_t)*c) * 1099511628211ull;
        while (*c++);
    }
    GetModuleFileNameA(NULL, path, (DWORD)room);
    slash = strrchr(path, '\\');
    snprintf(slash ? slash + 1 : path, room - (slash ? slash + 1 - path : 0),
             "qpr2-shaders");
    CreateDirectoryA(path, NULL);
    snprintf(path + strlen(path), room - strlen(path), "\\%016llx.cso",
             (unsigned long long)hash);
}

/* A saved shader, or NULL. A compiled shader states its own length, which a
 * half-written file does not match. */
static ID3DBlob *cache_read(const char *path)
{
    FILE *f = fopen(path, "rb");
    uint8_t head[28];
    ID3DBlob *out = NULL;
    uint32_t bytes;
    long length;

    if (!f)
        return NULL;
    fseek(f, 0, SEEK_END);
    length = ftell(f);
    fseek(f, 0, SEEK_SET);
    if (fread(head, 1, sizeof head, f) == sizeof head && !memcmp(head, "DXBC", 4)) {
        memcpy(&bytes, head + 24, 4);
        if (bytes == (uint32_t)length && SUCCEEDED(D3DCreateBlob(bytes, &out))) {
            fseek(f, 0, SEEK_SET);
            if (fread(ID3D10Blob_GetBufferPointer(out), 1, bytes, f) != bytes) {
                ID3D10Blob_Release(out);
                out = NULL;
            }
        }
    }
    fclose(f);
    return out;
}

static ID3DBlob *compile(const char *code, const char *entry, const char *target)
{
    ID3DBlob *out, *errors = NULL;
    char path[MAX_PATH];
    LARGE_INTEGER before, after, rate;
    HRESULT hr;
    FILE *f;

    cache_name(path, sizeof path, code, entry, target);
    out = cache_read(path);
    if (out)
        return out;
    QueryPerformanceCounter(&before);
    hr = D3DCompile(code, strlen(code), NULL, NULL, NULL, entry, target,
                    D3DCOMPILE_OPTIMIZATION_LEVEL3, 0, &out, &errors);
    if (FAILED(hr)) {
        fprintf(stderr, "[RENDER] shader error:\n%s\n",
                errors ? (const char *)ID3D10Blob_GetBufferPointer(errors) : "?");
        return NULL;
    }
    QueryPerformanceCounter(&after);
    QueryPerformanceFrequency(&rate);
    fprintf(stderr, "[RENDER] built a %s shader in %.0f ms\n", target,
            1000.0 * (double)(after.QuadPart - before.QuadPart) / (double)rate.QuadPart);
    f = fopen(path, "wb");
    if (f) {
        fwrite(ID3D10Blob_GetBufferPointer(out), 1, ID3D10Blob_GetBufferSize(out), f);
        fclose(f);
    }
    return out;
}

static void build_vertex_shader(Shader *s)
{
    static char code[256 * 1024];
    unsigned offset[CAPTURE_STREAMS] = { 0 }, i;
    int n, stream = 0;
    ID3DBlob *binary;

    n = (int)strlen(strcpy(code, fetch_code));
    n += Vsh_ToHlsl((const uint32_t (*)[4])s->program, (int)s->words / 4, code + n, sizeof code - n - 16384);
    n += snprintf(code + n, sizeof code - n,
                  STAGE_STRUCT
                  "Out main(uint id : SV_VertexID)\n{\n    float4 v[16];\n"
                  "    [unroll] for (int i = 0; i < 16; i++) v[i] = float4(0, 0, 0, 1);\n");
    for (i = 0; s->declaration[i] != 0xFFFFFFFFu; i++) {
        uint32_t token = s->declaration[i];
        if (token >> 29 == 1) {
            stream = token & 15;
        } else if (token >> 29 == 2) {
            if (token & 0x10000000u) {                  /* skip dwords */
                offset[stream] += 4 * ((token >> 16) & 15);
            } else {
                unsigned type = (token >> 16) & 255, reg = token & 31;
                if (type != 0x02 && reg < 16 && stream < CAPTURE_STREAMS) {
                    n += attribute(code + n, (int)(sizeof code - n), (int)reg, type, stream, offset[stream]);
                    offset[stream] += attribute_bytes(type);
                }
            }
        }
    }
    snprintf(code + n, sizeof code - n,
             "    VshOutput r = vsh(v);\n    Out o;\n    float4 p = r.pos;\n"
             "    o.pos = float4(((p.x - screen.x) / screen.z * 2 - 1) * p.w,\n"
             "                   (1 - (p.y - screen.y) / screen.w * 2) * p.w,\n"
             "                   p.z / 16777215.0 * p.w, p.w);\n"
             "    o.d0 = saturate(r.d0);\n    o.d1 = saturate(r.d1);\n"
             "    o.t[0] = r.t0; o.t[1] = r.t1; o.t[2] = r.t2; o.t[3] = r.t3;\n"
             "    o.fog = r.fog.x;\n    return o;\n}\n");
    binary = compile(code, "main", "vs_5_0");
    if (!binary) {
        s->broken = 1;
        return;
    }
    CHECK(ID3D11Device_CreateVertexShader(device, ID3D10Blob_GetBufferPointer(binary),
                                          ID3D10Blob_GetBufferSize(binary), NULL, &s->shader));
    ID3D10Blob_Release(binary);
}


/* ---- things made once per distinct value ------------------------------ */

typedef struct {
    uint64_t key;
    void *object, *second;
    ID3D11ShaderResourceView *view;     /* targets: to draw with the picture */
    uint32_t width, height, data;       /* scaled size */
    uint32_t base_width, base_height;   /* the game's */
    uint32_t frame, order;              /* when a target was last used */
} Ref;
typedef struct { Ref ref[MAX_REFS]; int count; } Refs;
static Refs targets, depth_states, raster_states, blend_states, samplers;

static Ref *find(Refs *refs, uint64_t key, int *made)
{
    int i;
    for (i = 0; i < refs->count; i++)
        if (refs->ref[i].key == key) { *made = 0; return &refs->ref[i]; }
    if (refs->count == MAX_REFS) { fprintf(stderr, "[RENDER] too many objects\n"); s_fail(); }
    memset(&refs->ref[refs->count], 0, sizeof refs->ref[0]);
    refs->ref[refs->count].key = key;
    *made = 1;
    return &refs->ref[refs->count++];
}


static unsigned s_order;

static Ref *target_of(const CaptureTarget *t)
{
    int made;
    Ref *r = find(&targets, (uint64_t)t->color << 32 | t->depth, &made);

    if (!made && (r->base_width != t->width || r->base_height != t->height)) {
        ID3D11RenderTargetView_Release((ID3D11RenderTargetView *)r->object);
        ID3D11DepthStencilView_Release((ID3D11DepthStencilView *)r->second);
        ID3D11ShaderResourceView_Release(r->view);
        made = 1;
    }
    if (made) {
        D3D11_TEXTURE2D_DESC d = { 0 };
        ID3D11Texture2D *color, *depth;
        r->base_width = t->width;
        r->base_height = t->height;
        d.Width = r->width = t->width * scale;
        d.Height = r->height = t->height * scale;
        d.MipLevels = d.ArraySize = d.SampleDesc.Count = 1;
        d.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
        d.BindFlags = D3D11_BIND_RENDER_TARGET | D3D11_BIND_SHADER_RESOURCE;
        CHECK(ID3D11Device_CreateTexture2D(device, &d, NULL, &color));
        CHECK(ID3D11Device_CreateRenderTargetView(device, (ID3D11Resource *)color, NULL,
                                                  (ID3D11RenderTargetView **)&r->object));
        CHECK(ID3D11Device_CreateShaderResourceView(device, (ID3D11Resource *)color, NULL, &r->view));
        r->data = t->color;
        d.Format = DXGI_FORMAT_D32_FLOAT;
        d.BindFlags = D3D11_BIND_DEPTH_STENCIL;
        CHECK(ID3D11Device_CreateTexture2D(device, &d, NULL, &depth));
        CHECK(ID3D11Device_CreateDepthStencilView(device, (ID3D11Resource *)depth, NULL,
                                                  (ID3D11DepthStencilView **)&r->second));
        ID3D11DeviceContext_ClearDepthStencilView(context, r->second, D3D11_CLEAR_DEPTH, 1.0f, 0);
        ID3D11Texture2D_Release(color);
        ID3D11Texture2D_Release(depth);
    }
    return r;
}

static ID3D11DepthStencilState *depth_state(const CaptureDraw *d)
{
    int made;
    unsigned func = d->depth_func >= 0x200 && d->depth_func <= 0x207 ? d->depth_func - 0x200 + 1 : 4;
    Ref *r = find(&depth_states, (uint64_t)!!d->depth_test << 8 | (uint64_t)!!d->depth_write << 4 | func, &made);
    if (made) {
        D3D11_DEPTH_STENCIL_DESC desc = { 0 };
        desc.DepthEnable = !!d->depth_test;
        desc.DepthWriteMask = d->depth_write ? D3D11_DEPTH_WRITE_MASK_ALL : D3D11_DEPTH_WRITE_MASK_ZERO;
        desc.DepthFunc = (D3D11_COMPARISON_FUNC)func;
        CHECK(ID3D11Device_CreateDepthStencilState(device, &desc, (ID3D11DepthStencilState **)&r->object));
    }
    return r->object;
}

static ID3D11RasterizerState *raster_state(const CaptureDraw *d)
{
    int made;
    Ref *r = find(&raster_states, d->cull, &made);
    if (made) {
        D3D11_RASTERIZER_DESC desc = { 0 };
        desc.FillMode = D3D11_FILL_SOLID;
        desc.CullMode = d->cull == 0x901 ? D3D11_CULL_BACK : d->cull == 0x900 ? D3D11_CULL_FRONT : D3D11_CULL_NONE;
        desc.DepthClipEnable = TRUE;
        CHECK(ID3D11Device_CreateRasterizerState(device, &desc, (ID3D11RasterizerState **)&r->object));
    }
    return r->object;
}

static D3D11_BLEND blend_factor(uint32_t xbox, int alpha)
{
    switch (xbox) {
    case 0:     return D3D11_BLEND_ZERO;
    case 0x300: return alpha ? D3D11_BLEND_SRC_ALPHA : D3D11_BLEND_SRC_COLOR;
    case 0x301: return alpha ? D3D11_BLEND_INV_SRC_ALPHA : D3D11_BLEND_INV_SRC_COLOR;
    case 0x302: return D3D11_BLEND_SRC_ALPHA;
    case 0x303: return D3D11_BLEND_INV_SRC_ALPHA;
    case 0x304: return D3D11_BLEND_DEST_ALPHA;
    case 0x305: return D3D11_BLEND_INV_DEST_ALPHA;
    case 0x306: return alpha ? D3D11_BLEND_DEST_ALPHA : D3D11_BLEND_DEST_COLOR;
    case 0x307: return alpha ? D3D11_BLEND_INV_DEST_ALPHA : D3D11_BLEND_INV_DEST_COLOR;
    default:    return D3D11_BLEND_ONE;
    }
}

static ID3D11BlendState *blend_state(const CaptureDraw *d)
{
    int made;
    uint64_t factors = d->blend ? 1 + ((uint64_t)d->blend_source << 16 | d->blend_dest) : 0;
    UINT8 write = (UINT8)((d->color_write & 0x00010000 ? D3D11_COLOR_WRITE_ENABLE_RED : 0)
                        | (d->color_write & 0x00000100 ? D3D11_COLOR_WRITE_ENABLE_GREEN : 0)
                        | (d->color_write & 0x00000001 ? D3D11_COLOR_WRITE_ENABLE_BLUE : 0)
                        | (d->color_write & 0x01000000 ? D3D11_COLOR_WRITE_ENABLE_ALPHA : 0));
    D3D11_BLEND_OP op = d->blend_op == 0x800A ? D3D11_BLEND_OP_SUBTRACT
                      : d->blend_op == 0x800B ? D3D11_BLEND_OP_REV_SUBTRACT
                      : d->blend_op == 0x8007 ? D3D11_BLEND_OP_MIN
                      : d->blend_op == 0x8008 ? D3D11_BLEND_OP_MAX : D3D11_BLEND_OP_ADD;
    Ref *r = find(&blend_states, factors | (uint64_t)write << 40 | (uint64_t)op << 48, &made);
    if (made) {
        D3D11_BLEND_DESC desc = { 0 };
        desc.RenderTarget[0].BlendEnable = !!d->blend;
        desc.RenderTarget[0].SrcBlend = blend_factor(d->blend_source, 0);
        desc.RenderTarget[0].DestBlend = blend_factor(d->blend_dest, 0);
        desc.RenderTarget[0].SrcBlendAlpha = blend_factor(d->blend_source, 1);
        desc.RenderTarget[0].DestBlendAlpha = blend_factor(d->blend_dest, 1);
        desc.RenderTarget[0].BlendOp = desc.RenderTarget[0].BlendOpAlpha = op;
        desc.RenderTarget[0].RenderTargetWriteMask = write;
        CHECK(ID3D11Device_CreateBlendState(device, &desc, (ID3D11BlendState **)&r->object));
    }
    return r->object;
}


/* alpha: x is the test (0 off, else 1 + the comparison), y the reference.
 * uv[stage]: xy scales the coordinates, z says there is a texture. */
static ID3D11PixelShader *pixel_shader(uint32_t handle)
{
    static char code[64 * 1024];
    int i, n, stage;
    ID3D11PixelShader **out = &plain_pixel_shader;
    const uint32_t *def = NULL;
    ID3DBlob *binary;

    for (i = 0; i < pixel_count; i++)
        if (pixels_of[i].handle == handle) {
            def = pixels_of[i].definition;
            out = &pixels_of[i].shader;
            break;
        }
    if (*out)
        return *out;
    n = snprintf(code, sizeof code, "%s%s", DRAW_BUFFER STAGE_STRUCT,
                 "Texture2D image[4] : register(t0);\nSamplerState sampling[4] : register(s0);\n");
    if (def)
        n += Psh_ToHlsl(def, code + n, sizeof code - n);
    else                                    /* no setup recorded */
        n += snprintf(code + n, sizeof code - n,
                      "float4 psh(float4 v0, float4 v1, float4 fog, float4 t[4]) { return v0 * t[0]; }\n");
    n += snprintf(code + n, sizeof code - n, "float4 main(Out i) : SV_Target {\n    float4 t[4];\n");
    for (stage = 0; stage < 4; stage++) {
        int mode = def ? Psh_TextureMode(def, stage) : stage == 0;
        if (mode)
            n += snprintf(code + n, sizeof code - n,
                          "    { float2 at = i.t[%d].xy / (i.t[%d].w != 0 ? i.t[%d].w : 1) * uv[%d].xy;\n"
                          "      t[%d] = uv[%d].z == 0 ? float4(1, 1, 1, 1) : image[%d].Sample(sampling[%d], at); }\n",
                          stage, stage, stage, stage, stage, stage, stage, stage);
        else
            n += snprintf(code + n, sizeof code - n, "    t[%d] = float4(0, 0, 0, 1);\n", stage);
    }
    snprintf(code + n, sizeof code - n,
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
             "        if (!keep) discard;\n    }\n    return c;\n}\n");
    binary = compile(code, "main", "ps_5_0");
    if (!binary)
        return NULL;
    CHECK(ID3D11Device_CreatePixelShader(device, ID3D10Blob_GetBufferPointer(binary),
                                         ID3D10Blob_GetBufferSize(binary), NULL, out));
    ID3D10Blob_Release(binary);
    return *out;
}

/* Whether a texture repeats past its edge, from the stage's settings: words 0
 * and 1 are the two directions (1 repeat, 2 mirror, else hold the edge). */
static D3D11_TEXTURE_ADDRESS_MODE address_mode(uint32_t xbox)
{
    return xbox == 1 ? D3D11_TEXTURE_ADDRESS_WRAP
         : xbox == 2 ? D3D11_TEXTURE_ADDRESS_MIRROR : D3D11_TEXTURE_ADDRESS_CLAMP;
}

static ID3D11SamplerState *sampler_of(const uint32_t *stage_state)
{
    int made;
    Ref *r = find(&samplers, (uint64_t)stage_state[0] << 32 | stage_state[1], &made);
    if (made) {
        D3D11_SAMPLER_DESC s = { 0 };
        s.Filter = D3D11_FILTER_MIN_MAG_MIP_LINEAR;
        s.AddressU = address_mode(stage_state[0]);
        s.AddressV = address_mode(stage_state[1]);
        s.AddressW = D3D11_TEXTURE_ADDRESS_CLAMP;
        s.MaxLOD = D3D11_FLOAT32_MAX;
        CHECK(ID3D11Device_CreateSamplerState(device, &s, (ID3D11SamplerState **)&r->object));
    }
    return r->object;
}


/* ---- model data and textures ------------------------------------------ */

typedef struct { const uint8_t *data; uint32_t at, bytes, placed; } Blob;
static Blob kept[BLOB_IDS], passing[BLOB_IDS], missing;

typedef struct {
    uint32_t have, version, data, format_word, size_word;
    uint32_t width, height;
    DXGI_FORMAT format;
    ID3D11Texture2D *texture;
    ID3D11ShaderResourceView *view;
} Texture;
static Texture textures[TEXTURE_IDS];

typedef struct {
    uint32_t stream_at[8], stream_stride[8];
    float screen[4], alpha[4], uv[4][4];
    float fog_setup[4], fog_color[4];   /* setup: 0 off, else 1 + mode */
} DrawConstants;

static ID3D11Buffer *vertex_buffer, *index_buffer, *vertex_constants, *draw_constants;
static ID3D11ShaderResourceView *vertex_view;
static uint32_t vertex_kept, vertex_passing, index_kept, index_passing;

/* What is bound now, so it is not bound again. */
static struct {
    const void *target, *vs, *ps, *depth, *raster, *blend;
    ID3D11ShaderResourceView *textures[4];
    ID3D11SamplerState *samplers[4];
    uint32_t constants, viewport[4], area[4];
    int topology;
} bound;

static Blob *blob_of(uint32_t id)
{
    uint32_t n = id & ~BLOB_PASSING;
    if (!id || n >= BLOB_IDS)
        return &missing;
    return id & BLOB_PASSING ? &passing[n] : &kept[n];
}

static void upload(ID3D11Buffer *buffer, uint32_t at, const uint8_t *data, uint32_t bytes)
{
    D3D11_BOX box = { at, 0, 0, at + ((bytes + 3) & ~3u), 1, 1 };
    ID3D11DeviceContext_UpdateSubresource(context, (ID3D11Resource *)buffer, 0, &box, data, 0, 0);
    s_stats.uploads++;
    s_stats.upload_bytes += bytes;
}

static void take_blob(const CaptureBlob *head, uint32_t bytes)
{
    Blob *b = blob_of(head->id);
    int passes = !!(head->id & BLOB_PASSING);
    uint32_t room, *used, start;
    ID3D11Buffer *buffer;

    if (b == &missing)
        return;
    b->data = (const uint8_t *)(head + 1);
    b->bytes = bytes;
    if (head->kind == BLOB_DATA) {
        b->placed = 1;
        return;
    }
    if (!passes && b->placed)           /* the card has it already */
        return;
    if (head->kind == BLOB_VERTICES) {
        buffer = vertex_buffer;
        used = passes ? &vertex_passing : &vertex_kept;
        room = passes ? VERTEX_PASSING : VERTEX_KEPT;
        start = passes ? 0 : VERTEX_PASSING;
    } else {
        buffer = index_buffer;
        used = passes ? &index_passing : &index_kept;
        room = passes ? INDEX_PASSING : INDEX_KEPT;
        start = passes ? 0 : INDEX_PASSING;
    }
    b->placed = 0;
    if (*used + ((bytes + 15) & ~15u) > room)
        return;                         /* draws using it are skipped */
    b->at = start + *used;
    *used += (bytes + 15) & ~15u;
    upload(buffer, b->at, b->data, bytes);
    b->placed = 1;
}

/* A texture with all its smaller sizes, which distant surfaces are drawn
 * from. They are made from the largest one. */
static void set_texture(Texture *t, unsigned width, unsigned height, DXGI_FORMAT format,
                        const uint32_t *pixels)
{
    if (!t->texture || t->width != width || t->height != height || t->format != format) {
        D3D11_TEXTURE2D_DESC d = { 0 };
        if (t->texture) {
            ID3D11ShaderResourceView_Release(t->view);
            ID3D11Texture2D_Release(t->texture);
        }
        d.Width = t->width = width;
        d.Height = t->height = height;
        d.ArraySize = d.SampleDesc.Count = 1;
        d.Format = t->format = format;
        d.BindFlags = D3D11_BIND_SHADER_RESOURCE | D3D11_BIND_RENDER_TARGET;
        d.MiscFlags = D3D11_RESOURCE_MISC_GENERATE_MIPS;
        CHECK(ID3D11Device_CreateTexture2D(device, &d, NULL, &t->texture));
        CHECK(ID3D11Device_CreateShaderResourceView(device, (ID3D11Resource *)t->texture, NULL, &t->view));
    }
    ID3D11DeviceContext_UpdateSubresource(context, (ID3D11Resource *)t->texture, 0, NULL, pixels, width * 4, 0);
    ID3D11DeviceContext_GenerateMips(context, t->view);
}

static void take_texture(const CaptureTexture *r)
{
    static uint32_t *decoded;
    static size_t decoded_room;
    Texture *t;
    TextureInfo info;
    const Blob *source, *palette;
    const uint32_t *own;
    unsigned width, height;
    size_t need;

    if (r->id >= TEXTURE_IDS)
        return;
    t = &textures[r->id];
    if (t->have && t->version == r->version && t->data == r->data
        && t->format_word == r->format_word && t->size_word == r->size_word)
        return;
    t->have = 0;
    source = blob_of(r->pixel_blob);
    if (!source->data)
        return;
    info = Texture_Describe(r->format_word, r->size_word);
    if ((info.format == 0x0C || info.format == 0x0E || info.format == 0x0F)
        && Replacements_Find(source->data, source->bytes, &width, &height, &own)) {
        set_texture(t, width, height, DXGI_FORMAT_B8G8R8A8_UNORM, own);
    } else {
        need = (size_t)info.width * info.height * 4;
        if (need > decoded_room) {
            free(decoded);
            decoded = malloc(need);
            decoded_room = decoded ? need : 0;
        }
        palette = r->palette_blob ? blob_of(r->palette_blob) : NULL;
        if (!decoded || !Texture_Decode(&info, source->data,
                                        palette ? (const uint32_t *)palette->data : NULL, decoded)) {
            fprintf(stderr, "[RENDER] texture format %02X %ux%u not handled\n",
                    info.format, info.width, info.height);
            return;
        }
        set_texture(t, info.width, info.height, DXGI_FORMAT_R8G8B8A8_UNORM, decoded);
    }
    t->have = 1;
    t->version = r->version;
    t->data = r->data;
    t->format_word = r->format_word;
    t->size_word = r->size_word;
    s_stats.textures_made++;
}

/* The last finished picture of the screen. The game samples it for effects such
 * as drops of water, by the address of the console's other screen buffer. */
static struct {
    ID3D11Texture2D *texture;
    ID3D11ShaderResourceView *view;
    uint32_t width, height, base_width, base_height;
} previous;

static Ref *screen_target(void);

static void keep_screen(void)
{
    Ref *r = screen_target();
    ID3D11Resource *picture;

    if (!r)
        return;
    if (previous.width != r->width || previous.height != r->height) {
        D3D11_TEXTURE2D_DESC d = { 0 };
        if (previous.texture) {
            ID3D11ShaderResourceView_Release(previous.view);
            ID3D11Texture2D_Release(previous.texture);
        }
        d.Width = previous.width = r->width;
        d.Height = previous.height = r->height;
        d.MipLevels = d.ArraySize = d.SampleDesc.Count = 1;
        d.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
        d.BindFlags = D3D11_BIND_SHADER_RESOURCE;
        CHECK(ID3D11Device_CreateTexture2D(device, &d, NULL, &previous.texture));
        CHECK(ID3D11Device_CreateShaderResourceView(device, (ID3D11Resource *)previous.texture,
                                                    NULL, &previous.view));
    }
    previous.base_width = r->base_width;
    previous.base_height = r->base_height;
    ID3D11RenderTargetView_GetResource((ID3D11RenderTargetView *)r->object, &picture);
    ID3D11DeviceContext_CopyResource(context, (ID3D11Resource *)previous.texture, picture);
    ID3D11Resource_Release(picture);
}

/* What a draw samples: a picture drawn earlier if the texture lives where a
 * render target of its size does, the last screen if it is the size of the
 * screen, otherwise the decoded texture. */
static ID3D11ShaderResourceView *texture_of(uint32_t id, const Ref *drawing_into, float *uv)
{
    const Texture *t = id && id < TEXTURE_IDS ? &textures[id] : NULL;
    TextureInfo info;
    int i, screen;

    uv[0] = uv[1] = 1;
    uv[2] = uv[3] = 0;
    if (!t || !t->have)
        return NULL;
    info = Texture_Describe(t->format_word, t->size_word);
    if (info.linear) {                          /* coordinates count texels */
        uv[0] = 1.0f / info.width;
        uv[1] = 1.0f / info.height;
    }
    uv[2] = 1;
    screen = info.linear && previous.view && info.width == previous.base_width
                 && info.height == previous.base_height;
    for (i = 0; i < targets.count; i++)
        if (targets.ref[i].data == t->data && &targets.ref[i] != drawing_into
            && targets.ref[i].base_width == info.width && targets.ref[i].base_height == info.height
            && (!screen || targets.ref[i].frame == s_frame))
            return targets.ref[i].view;
    return screen ? previous.view : t->view;
}

static void take_shader(const CaptureShader *r)
{
    const uint32_t *program = (const uint32_t *)(r + 1), *declaration = program + r->program_words;
    Shader *s;
    int i;

    if (r->program_words > 544 || r->declaration_words > 64)
        return;
    for (i = 0; i < shader_count; i++)
        if (shaders[i].handle == r->handle)
            break;
    if (i == MAX_SHADERS)
        return;
    s = &shaders[i];
    if (i == shader_count) {
        shader_count++;
    } else {
        if (s->words == r->program_words && s->length == r->declaration_words
            && !memcmp(s->program, program, 4 * s->words)
            && !memcmp(s->declaration, declaration, 4 * s->length))
            return;
        if (s->shader)
            ID3D11VertexShader_Release(s->shader);
    }
    s->handle = r->handle;
    s->words = r->program_words;
    s->length = r->declaration_words;
    memcpy(s->program, program, 4 * s->words);
    memcpy(s->declaration, declaration, 4 * s->length);
    s->shader = NULL;
    s->broken = 0;
}

static void take_pixel_shader(const CapturePixelShader *r)
{
    int i;

    for (i = 0; i < pixel_count; i++)
        if (pixels_of[i].handle == r->handle)
            break;
    if (i == MAX_SHADERS)
        return;
    if (i == pixel_count) {
        pixel_count++;
    } else {
        if (!memcmp(pixels_of[i].definition, r->definition, sizeof r->definition))
            return;
        if (pixels_of[i].shader)
            ID3D11PixelShader_Release(pixels_of[i].shader);
    }
    pixels_of[i].handle = r->handle;
    memcpy(pixels_of[i].definition, r->definition, sizeof r->definition);
    pixels_of[i].shader = NULL;
}

/* ---- clears and draws ------------------------------------------------- */

static Ref *use_target(const CaptureTarget *t)
{
    Ref *target;

    if (!t->width || !t->height || t->width > 4096 || t->height > 4096)
        return NULL;
    target = target_of(t);
    target->frame = s_frame;
    target->order = ++s_order;
    if (target != bound.target) {
        D3D11_VIEWPORT vp = { 0, 0, (float)target->width, (float)target->height, 0, 1 };
        ID3D11ShaderResourceView *none[4] = { 0 };
        ID3D11DeviceContext_PSSetShaderResources(context, 0, 4, none);
        memset(bound.textures, 0, sizeof bound.textures);
        ID3D11DeviceContext_OMSetRenderTargets(context, 1, (ID3D11RenderTargetView **)&target->object,
                                               target->second);
        ID3D11DeviceContext_RSSetViewports(context, 1, &vp);
        bound.target = target;
        memset(bound.area, 0, sizeof bound.area);   /* set again by the draw */
    }
    return target;
}

/* The part of the target the game is drawing to: its viewport, kept inside the
 * target (the library asks for a huge one meaning "all of it"). Split screen
 * gives each player a quarter. */
static void area_of(const CaptureTarget *t, const uint32_t viewport[4], uint32_t area[4])
{
    area[0] = viewport[0] < t->width ? viewport[0] : 0;
    area[1] = viewport[1] < t->height ? viewport[1] : 0;
    area[2] = viewport[2] && viewport[2] < t->width - area[0] ? viewport[2] : t->width - area[0];
    area[3] = viewport[3] && viewport[3] < t->height - area[1] ? viewport[3] : t->height - area[1];
}

/* A clear reaches only the viewport, so one player's clear leaves the others'
 * pictures. Depth is cleared whole: the other parts are finished by then. */
static void clear(const CaptureClear *c, int has_viewport)
{
    Ref *target = use_target(&c->target);
    uint32_t area[4];
    float colour[4];

    if (!target)
        return;
    colour[0] = ((c->colour >> 16) & 255) / 255.0f;
    colour[1] = ((c->colour >> 8) & 255) / 255.0f;
    colour[2] = (c->colour & 255) / 255.0f;
    colour[3] = (c->colour >> 24) / 255.0f;
    if (has_viewport)
        area_of(&c->target, c->viewport, area);
    if (c->flags & 0xF0) {
        ID3D11DeviceContext1 *newer = NULL;
        if (has_viewport && (area[2] < c->target.width || area[3] < c->target.height))
            ID3D11DeviceContext_QueryInterface(context, &IID_ID3D11DeviceContext1, (void **)&newer);
        if (newer) {
            float x = (float)target->width / c->target.width, y = (float)target->height / c->target.height;
            D3D11_RECT part;
            part.left = (LONG)(area[0] * x);
            part.top = (LONG)(area[1] * y);
            part.right = (LONG)((area[0] + area[2]) * x);
            part.bottom = (LONG)((area[1] + area[3]) * y);
            ID3D11DeviceContext1_ClearView(newer, (ID3D11View *)target->object, colour, &part, 1);
            ID3D11DeviceContext1_Release(newer);
        } else {
            ID3D11DeviceContext_ClearRenderTargetView(context, target->object, colour);
        }
    }
    if (c->flags & 1)
        ID3D11DeviceContext_ClearDepthStencilView(context, target->second, D3D11_CLEAR_DEPTH, 1.0f, 0);
}

static void draw(const CaptureDraw *d)
{
    Ref *target = use_target(&d->target);
    const Blob *constants = blob_of(d->constants_blob), *state = blob_of(d->stage_state_blob);
    const Blob *indices = d->index_blob ? blob_of(d->index_blob) : NULL;
    Shader *vs = NULL;
    D3D11_MAPPED_SUBRESOURCE map;
    DrawConstants *dc;
    ID3D11DepthStencilState *ds;
    ID3D11RasterizerState *rs;
    ID3D11BlendState *bs;
    ID3D11PixelShader *ps;
    float uv[4][4];
    uint32_t area[4];
    int wanted, k;

    for (k = 0; k < shader_count; k++)
        if (shaders[k].handle == d->vertex_shader)
            vs = &shaders[k];
    if (vs && !vs->shader && !vs->broken)
        build_vertex_shader(vs);
    if (!target || !vs || !vs->shader || d->primitive < 5 || !constants->data || !state->data
        || constants->bytes < CAPTURE_CONSTANTS || (indices && !indices->placed))
        goto skip;
    for (k = 0; k < CAPTURE_STREAMS; k++)
        if (d->stream_blob[k] && !blob_of(d->stream_blob[k])->placed)
            goto skip;
    ps = pixel_shader(d->pixel_shader);
    if (!ps)
        goto skip;

    if (vs->shader != bound.vs) {
        ID3D11DeviceContext_VSSetShader(context, vs->shader, NULL, 0);
        bound.vs = vs->shader;
    }
    if (ps != bound.ps) {
        ID3D11DeviceContext_PSSetShader(context, ps, NULL, 0);
        bound.ps = ps;
    }
    for (k = 0; k < 4; k++) {
        ID3D11ShaderResourceView *view = texture_of(d->texture[k], target, uv[k]);
        ID3D11SamplerState *sampler = sampler_of((const uint32_t *)state->data + 32 * k);
        if (view != bound.textures[k]) {
            ID3D11DeviceContext_PSSetShaderResources(context, k, 1, &view);
            bound.textures[k] = view;
        }
        if (sampler != bound.samplers[k]) {
            ID3D11DeviceContext_PSSetSamplers(context, k, 1, &sampler);
            bound.samplers[k] = sampler;
        }
    }
    ds = depth_state(d);
    if (ds != bound.depth) {
        ID3D11DeviceContext_OMSetDepthStencilState(context, ds, 0);
        bound.depth = ds;
    }
    rs = raster_state(d);
    if (rs != bound.raster) {
        ID3D11DeviceContext_RSSetState(context, rs);
        bound.raster = rs;
    }
    bs = blend_state(d);
    if (bs != bound.blend) {
        ID3D11DeviceContext_OMSetBlendState(context, bs, NULL, 0xFFFFFFFFu);
        bound.blend = bs;
    }
    if (d->constants_blob != bound.constants
        || memcmp(bound.viewport, d->viewport, sizeof bound.viewport)) {
        float *k4;
        bound.constants = d->constants_blob;
        memcpy(bound.viewport, d->viewport, sizeof bound.viewport);
        CHECK(ID3D11DeviceContext_Map(context, (ID3D11Resource *)vertex_constants, 0,
                                      D3D11_MAP_WRITE_DISCARD, 0, &map));
        memcpy(map.pData, constants->data, CAPTURE_CONSTANTS);
        /* The library sets the screen conversion itself, in 58 and 59. */
        k4 = (float *)map.pData + 58 * 4;
        k4[0] = d->viewport[2] * 0.5f;  k4[1] = d->viewport[3] * -0.5f;
        k4[2] = 16777215.0f;            k4[3] = 0;
        k4[4] = d->viewport[0] + d->viewport[2] * 0.5f;
        k4[5] = d->viewport[1] + d->viewport[3] * 0.5f;
        k4[6] = 0;                      k4[7] = 0;
        ID3D11DeviceContext_Unmap(context, (ID3D11Resource *)vertex_constants, 0);
        s_stats.constant_updates++;
    }
    /* nothing may spill outside the viewport */
    area_of(&d->target, d->viewport, area);
    if (memcmp(bound.area, area, sizeof area)) {
        float x = (float)target->width / d->target.width, y = (float)target->height / d->target.height;
        D3D11_VIEWPORT vp = { area[0] * x, area[1] * y, area[2] * x, area[3] * y, 0, 1 };
        ID3D11DeviceContext_RSSetViewports(context, 1, &vp);
        memcpy(bound.area, area, sizeof area);
    }
    CHECK(ID3D11DeviceContext_Map(context, (ID3D11Resource *)draw_constants, 0,
                                  D3D11_MAP_WRITE_DISCARD, 0, &map));
    dc = map.pData;
    for (k = 0; k < CAPTURE_STREAMS; k++) {
        dc->stream_at[k] = d->stream_blob[k] ? blob_of(d->stream_blob[k])->at : 0;
        dc->stream_stride[k] = d->stream_stride[k];
    }
    for (k = 0; k < 4; k++)
        dc->screen[k] = (float)area[k];
    memcpy(dc->uv, uv, sizeof uv);
    dc->fog_setup[0] = d->fog_enable ? (float)(1 + d->fog_mode) : 0;
    memcpy(&dc->fog_setup[1], &d->fog_start, 4);
    memcpy(&dc->fog_setup[2], &d->fog_end, 4);
    memcpy(&dc->fog_setup[3], &d->fog_density, 4);
    dc->fog_color[0] = ((d->fog_color >> 16) & 255) / 255.0f;
    dc->fog_color[1] = ((d->fog_color >> 8) & 255) / 255.0f;
    dc->fog_color[2] = (d->fog_color & 255) / 255.0f;
    dc->fog_color[3] = 1;
    dc->alpha[0] = d->alpha_test ? (float)(1 + (d->alpha_func & 7)) : 0;
    dc->alpha[1] = (float)(d->alpha_ref & 255);
    ID3D11DeviceContext_Unmap(context, (ID3D11Resource *)draw_constants, 0);

    wanted = d->primitive == 6 || d->primitive == 9 ? D3D11_PRIMITIVE_TOPOLOGY_TRIANGLESTRIP
                                                   : D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST;
    if (wanted != bound.topology) {
        ID3D11DeviceContext_IASetPrimitiveTopology(context, (D3D11_PRIMITIVE_TOPOLOGY)wanted);
        bound.topology = wanted;
    }
    if (indices)
        ID3D11DeviceContext_DrawIndexed(context, d->count, indices->at / 2, 0);
    else
        ID3D11DeviceContext_Draw(context, d->count, 0);
    s_stats.draws++;
    s_stats.triangles += d->primitive == 5 ? d->count / 3 : d->count > 2 ? d->count - 2 : 0;
    return;
skip:
    s_stats.skipped++;
}

/* ---- visibility tests -------------------------------------------------- */

/* The card answers a few frames late; the game is given the latest answer. */
#define QUERIES 64
static struct { ID3D11Query *query; uint32_t test; int waiting; } queries[QUERIES];
static int open_query = -1;
static volatile LONG answers[CAPTURE_TESTS];    /* pixels + 1; 0: none yet */

static void collect_answers(void)
{
    int i;

    for (i = 0; i < QUERIES; i++) {
        UINT64 pixels;
        if (queries[i].waiting
            && ID3D11DeviceContext_GetData(context, (ID3D11Asynchronous *)queries[i].query, &pixels,
                                           sizeof pixels, D3D11_ASYNC_GETDATA_DONOTFLUSH) == S_OK) {
            queries[i].waiting = 0;
            answers[queries[i].test] = (LONG)((pixels + scale * scale / 2) / (scale * scale)) + 1;
        }
    }
}

static void visibility(const CaptureVisibility *v)
{
    if (v->begins) {
        int i;
        if (open_query >= 0)
            return;
        for (i = 0; i < QUERIES && queries[i].waiting; i++)
            ;
        if (i == QUERIES)
            return;
        if (!queries[i].query) {
            D3D11_QUERY_DESC d = { D3D11_QUERY_OCCLUSION, 0 };
            CHECK(ID3D11Device_CreateQuery(device, &d, &queries[i].query));
        }
        ID3D11DeviceContext_Begin(context, (ID3D11Asynchronous *)queries[i].query);
        open_query = i;
    } else if (open_query >= 0) {
        ID3D11DeviceContext_End(context, (ID3D11Asynchronous *)queries[open_query].query);
        queries[open_query].test = v->test % CAPTURE_TESTS;
        queries[open_query].waiting = 1;
        open_query = -1;
    }
}

long Renderer_Visibility(unsigned test)
{
    return answers[test % CAPTURE_TESTS] - 1;
}

/* ---- the interface ---------------------------------------------------- */

void Renderer_Create(ID3D11Device *dev, ID3D11DeviceContext *ctx, unsigned size, void (*fail)(void))
{
    D3D11_BUFFER_DESC d = { 0 };
    D3D11_SHADER_RESOURCE_VIEW_DESC view = { 0 };

    device = dev;
    context = ctx;
    scale = size ? size : 1;
    s_fail = fail;
    Replacements_Open();

    d.ByteWidth = VERTEX_PASSING + VERTEX_KEPT;
    d.Usage = D3D11_USAGE_DEFAULT;
    d.BindFlags = D3D11_BIND_SHADER_RESOURCE;
    d.MiscFlags = D3D11_RESOURCE_MISC_BUFFER_ALLOW_RAW_VIEWS;
    CHECK(ID3D11Device_CreateBuffer(device, &d, NULL, &vertex_buffer));
    view.Format = DXGI_FORMAT_R32_TYPELESS;
    view.ViewDimension = D3D11_SRV_DIMENSION_BUFFEREX;
    view.BufferEx.NumElements = d.ByteWidth / 4;
    view.BufferEx.Flags = D3D11_BUFFEREX_SRV_FLAG_RAW;
    CHECK(ID3D11Device_CreateShaderResourceView(device, (ID3D11Resource *)vertex_buffer, &view, &vertex_view));

    d.ByteWidth = INDEX_PASSING + INDEX_KEPT;
    d.BindFlags = D3D11_BIND_INDEX_BUFFER;
    d.MiscFlags = 0;
    CHECK(ID3D11Device_CreateBuffer(device, &d, NULL, &index_buffer));

    d.Usage = D3D11_USAGE_DYNAMIC;
    d.CPUAccessFlags = D3D11_CPU_ACCESS_WRITE;
    d.BindFlags = D3D11_BIND_CONSTANT_BUFFER;
    d.ByteWidth = CAPTURE_CONSTANTS;
    CHECK(ID3D11Device_CreateBuffer(device, &d, NULL, &vertex_constants));
    d.ByteWidth = sizeof(DrawConstants);
    CHECK(ID3D11Device_CreateBuffer(device, &d, NULL, &draw_constants));
}

/* The caller may use the context between frames, so everything is bound again. */
void Renderer_BeginFrame(void)
{
    ID3D11Buffer *buffers[2];

    if (open_query >= 0) {              /* a test the last frame never ended */
        ID3D11DeviceContext_End(context, (ID3D11Asynchronous *)queries[open_query].query);
        open_query = -1;
    }
    collect_answers();
    keep_screen();
    s_frame++;
    memset(&s_stats, 0, sizeof s_stats);
    memset(&bound, 0, sizeof bound);
    vertex_passing = index_passing = 0;

    buffers[0] = vertex_constants;
    buffers[1] = draw_constants;
    ID3D11DeviceContext_VSSetConstantBuffers(context, 0, 2, buffers);
    ID3D11DeviceContext_PSSetConstantBuffers(context, 1, 1, &draw_constants);
    ID3D11DeviceContext_VSSetShaderResources(context, 0, 1, &vertex_view);
    ID3D11DeviceContext_IASetInputLayout(context, NULL);
    ID3D11DeviceContext_IASetIndexBuffer(context, index_buffer, DXGI_FORMAT_R16_UINT, 0);
}

void Renderer_Record(uint32_t type, const void *body, uint32_t bytes)
{
    uint32_t i;

    switch (type) {
    case CAPTURE_BLOB:
        take_blob(body, bytes - sizeof(CaptureBlob));
        break;
    case CAPTURE_DRAW:
        draw(body);
        break;
    case CAPTURE_CLEAR:
        clear(body, bytes >= sizeof(CaptureClear));
        break;
    case CAPTURE_VISIBILITY:
        visibility(body);
        break;
    case CAPTURE_TEXTURE:
        take_texture(body);
        break;
    case CAPTURE_SHADER:
        take_shader(body);
        break;
    case CAPTURE_PIXEL_SHADER:
        take_pixel_shader(body);
        break;
    case CAPTURE_RESET:
        for (i = 0; i < BLOB_IDS; i++)
            kept[i].placed = 0;
        for (i = 0; i < TEXTURE_IDS; i++)
            textures[i].have = 0;
        vertex_kept = index_kept = 0;
        break;
    }
}

static Ref *screen_target(void)
{
    static Ref *last;
    Ref *best = NULL;
    int i;

    for (i = 0; i < targets.count; i++) {
        Ref *r = &targets.ref[i];
        if (r->frame != s_frame)
            continue;
        if (!best || r->width * r->height > best->width * best->height
            || (r->width * r->height == best->width * best->height && r->order > best->order))
            best = r;
    }
    if (best)
        last = best;
    return last;
}

ID3D11ShaderResourceView *Renderer_Screen(unsigned *width, unsigned *height)
{
    Ref *r = screen_target();

    if (!r)
        return NULL;
    *width = r->width;
    *height = r->height;
    return r->view;
}

int Renderer_Save(const char *path)
{
    Ref *best = screen_target();
    ID3D11Resource *resource;
    ID3D11Texture2D *staging;
    D3D11_TEXTURE2D_DESC d;
    D3D11_MAPPED_SUBRESOURCE map;
    BITMAPFILEHEADER file = { 0 };
    BITMAPINFOHEADER info = { 0 };
    uint8_t *row;
    FILE *f;
    unsigned x, y;

    if (!best)
        return 0;
    ID3D11RenderTargetView_GetResource((ID3D11RenderTargetView *)best->object, &resource);
    ID3D11Texture2D_GetDesc((ID3D11Texture2D *)resource, &d);
    d.Usage = D3D11_USAGE_STAGING;
    d.BindFlags = 0;
    d.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
    CHECK(ID3D11Device_CreateTexture2D(device, &d, NULL, &staging));
    ID3D11DeviceContext_CopyResource(context, (ID3D11Resource *)staging, resource);
    ID3D11Resource_Release(resource);
    CHECK(ID3D11DeviceContext_Map(context, (ID3D11Resource *)staging, 0, D3D11_MAP_READ, 0, &map));
    f = fopen(path, "wb");
    row = malloc(d.Width * 4);
    if (f && row) {
        file.bfType = 0x4D42;
        file.bfOffBits = sizeof file + sizeof info;
        file.bfSize = file.bfOffBits + d.Width * d.Height * 4;
        info.biSize = sizeof info;
        info.biWidth = (LONG)d.Width;
        info.biHeight = -(LONG)d.Height;
        info.biPlanes = 1;
        info.biBitCount = 32;
        fwrite(&file, sizeof file, 1, f);
        fwrite(&info, sizeof info, 1, f);
        for (y = 0; y < d.Height; y++) {
            const uint8_t *in = (const uint8_t *)map.pData + (size_t)y * map.RowPitch;
            for (x = 0; x < d.Width; x++) {
                row[4 * x] = in[4 * x + 2];
                row[4 * x + 1] = in[4 * x + 1];
                row[4 * x + 2] = in[4 * x];
                row[4 * x + 3] = 255;
            }
            fwrite(row, 4, d.Width, f);
        }
    }
    if (f)
        fclose(f);
    free(row);
    ID3D11DeviceContext_Unmap(context, (ID3D11Resource *)staging, 0);
    ID3D11Texture2D_Release(staging);
    return f != NULL;
}

const RendererStats *Renderer_Stats(void)
{
    return &s_stats;
}
