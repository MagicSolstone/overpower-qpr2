/* Checks the translated vertex shaders against the runtime's interpreter.
 *
 * Usage: shader_test <file.bin>...      (vs_*.bin saved with QPR2_D3D_SHADERS)
 *
 * Each program is translated, compiled, and run on the graphics card as a
 * compute shader over random vertices and constants. The interpreter, which
 * draws the game today, runs the same vertices; the outputs must agree. */
#define COBJMACROS
#define INITGUID
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <d3d11.h>
#include <d3dcompiler.h>
#include "nv2a_vsh_interp.h"
#include "vsh_hlsl.h"

#define VERTICES 4096
#define ROUNDS   8
#define OUTPUTS  8      /* pos, d0, d1, fog, t0..t3 */

static ID3D11Device *s_device;
static ID3D11DeviceContext *s_context;

static float random_value(void)
{
    static uint32_t s = 0x9E3779B9u;
    s ^= s << 13;
    s ^= s >> 17;
    s ^= s << 5;
    return (float)(s % 400001u) / 100000.0f - 2.0f;     /* -2 to 2 */
}

static const char *const wrapper =
    "StructuredBuffer<float4> in_vertices : register(t0);\n"
    "RWStructuredBuffer<float4> out_values : register(u0);\n"
    "[numthreads(64, 1, 1)] void main(uint3 id : SV_DispatchThreadID)\n"
    "{\n"
    "    float4 v[16];\n"
    "    for (uint i = 0; i < 16; i++) v[i] = in_vertices[id.x * 16 + i];\n"
    "    VshOutput o = vsh(v);\n"
    "    uint base = id.x * 8;\n"
    "    out_values[base] = o.pos;     out_values[base + 1] = o.d0;\n"
    "    out_values[base + 2] = o.d1;  out_values[base + 3] = o.fog;\n"
    "    out_values[base + 4] = o.t0;  out_values[base + 5] = o.t1;\n"
    "    out_values[base + 6] = o.t2;  out_values[base + 7] = o.t3;\n"
    "}\n";

static ID3D11Buffer *buffer(UINT bytes, UINT bind, UINT stride, D3D11_USAGE usage, UINT cpu)
{
    D3D11_BUFFER_DESC d = {0};
    ID3D11Buffer *b = NULL;
    d.ByteWidth = bytes;
    d.BindFlags = bind;
    d.Usage = usage;
    d.CPUAccessFlags = cpu;
    if (stride) {
        d.MiscFlags = D3D11_RESOURCE_MISC_BUFFER_STRUCTURED;
        d.StructureByteStride = stride;
    }
    if (FAILED(ID3D11Device_CreateBuffer(s_device, &d, NULL, &b))) {
        fprintf(stderr, "cannot create a buffer\n");
        exit(2);
    }
    return b;
}

static int same(float a, float b)
{
    float scale;
    if (!isfinite(a) || !isfinite(b))
        return !isfinite(a) && !isfinite(b);
    scale = fabsf(a) > fabsf(b) ? fabsf(a) : fabsf(b);
    return fabsf(a - b) <= 1e-3f * (scale > 1.0f ? scale : 1.0f);
}

/* Returns 0 on a match. */
static int check(const char *path)
{
    static uint32_t program[136][4];
    static char hlsl[256 * 1024];
    static float in[VERTICES][16][4], constants[192][4];
    uint32_t header;
    int count, length, i, k, round, vertex, bad = 0;
    FILE *f = fopen(path, "rb");
    ID3DBlob *code = NULL, *errors = NULL;
    ID3D11ComputeShader *shader = NULL;
    ID3D11Buffer *cb, *input, *output, *staging;
    ID3D11ShaderResourceView *srv = NULL;
    ID3D11UnorderedAccessView *uav = NULL;

    if (!f || fread(&header, 4, 1, f) != 1 || (header & 0xFFFF) != 0x2078 ||
        (count = (int)(header >> 16)) < 1 || count > 136 ||
        fread(program, 16, count, f) != (size_t)count) {
        printf("BAD FILE %s\n", path);
        return 1;
    }
    fclose(f);
    program[count - 1][3] |= 1;                         /* last instruction */

    length = Vsh_ToHlsl((const uint32_t (*)[4])program, count, hlsl, sizeof hlsl);
    if (length < 0 || (size_t)length + strlen(wrapper) >= sizeof hlsl) {
        printf("CANNOT TRANSLATE %s\n", path);
        return 1;
    }
    strcat(hlsl, wrapper);
    if (FAILED(D3DCompile(hlsl, strlen(hlsl), path, NULL, NULL, "main", "cs_5_0",
                          D3DCOMPILE_OPTIMIZATION_LEVEL1 | D3DCOMPILE_IEEE_STRICTNESS,
                          0, &code, &errors))) {
        printf("CANNOT COMPILE %s\n%s\n", path,
               errors ? (const char *)ID3D10Blob_GetBufferPointer(errors) : "");
        return 1;
    }
    ID3D11Device_CreateComputeShader(s_device, ID3D10Blob_GetBufferPointer(code),
                                     ID3D10Blob_GetBufferSize(code), NULL, &shader);
    cb = buffer(sizeof constants, D3D11_BIND_CONSTANT_BUFFER, 0, D3D11_USAGE_DEFAULT, 0);
    input = buffer(sizeof in, D3D11_BIND_SHADER_RESOURCE, 16, D3D11_USAGE_DEFAULT, 0);
    output = buffer(VERTICES * OUTPUTS * 16, D3D11_BIND_UNORDERED_ACCESS, 16, D3D11_USAGE_DEFAULT, 0);
    staging = buffer(VERTICES * OUTPUTS * 16, 0, 16, D3D11_USAGE_STAGING, D3D11_CPU_ACCESS_READ);
    ID3D11Device_CreateShaderResourceView(s_device, (ID3D11Resource *)input, NULL, &srv);
    ID3D11Device_CreateUnorderedAccessView(s_device, (ID3D11Resource *)output, NULL, &uav);

    for (i = 0; i < count; i++)
        nv2a_vsh_set_instruction(i, program[i]);
    nv2a_vsh_set_start_slot(0);

    for (round = 0; round < ROUNDS && !bad; round++) {
        D3D11_MAPPED_SUBRESOURCE map;
        for (i = 0; i < 192; i++) {
            for (k = 0; k < 4; k++)
                constants[i][k] = random_value();
            nv2a_vsh_set_constant(i, constants[i]);
        }
        for (vertex = 0; vertex < VERTICES; vertex++)
            for (i = 0; i < 16; i++)
                for (k = 0; k < 4; k++)
                    in[vertex][i][k] = random_value();

        ID3D11DeviceContext_UpdateSubresource(s_context, (ID3D11Resource *)cb, 0, NULL, constants, 0, 0);
        ID3D11DeviceContext_UpdateSubresource(s_context, (ID3D11Resource *)input, 0, NULL, in, 0, 0);
        ID3D11DeviceContext_CSSetShader(s_context, shader, NULL, 0);
        ID3D11DeviceContext_CSSetConstantBuffers(s_context, 0, 1, &cb);
        ID3D11DeviceContext_CSSetShaderResources(s_context, 0, 1, &srv);
        ID3D11DeviceContext_CSSetUnorderedAccessViews(s_context, 0, 1, &uav, NULL);
        ID3D11DeviceContext_Dispatch(s_context, VERTICES / 64, 1, 1);
        ID3D11DeviceContext_CopyResource(s_context, (ID3D11Resource *)staging, (ID3D11Resource *)output);
        if (FAILED(ID3D11DeviceContext_Map(s_context, (ID3D11Resource *)staging, 0, D3D11_MAP_READ, 0, &map)))
            exit(2);

        for (vertex = 0; vertex < VERTICES && !bad; vertex++) {
            Nv2aVshOutput expected;
            const float *theirs = (const float *)&expected;
            const float *ours = (const float *)map.pData + vertex * OUTPUTS * 4;
            if (!nv2a_vsh_run((const float (*)[4])in[vertex], &expected)) {
                printf("INTERPRETER REFUSED %s\n", path);
                bad = 1;
                break;
            }
            for (k = 0; k < OUTPUTS * 4; k++)
                if (!same(theirs[k], ours[k])) {
                    printf("MISMATCH %s vertex %d output %d.%c: %g against %g\n", path,
                           vertex, k / 4, "xyzw"[k % 4], theirs[k], ours[k]);
                    bad = 1;
                    break;
                }
        }
        ID3D11DeviceContext_Unmap(s_context, (ID3D11Resource *)staging, 0);
    }
    if (!bad)
        printf("match    %s  %d instructions, %d vertices\n",
               strrchr(path, '\\') ? strrchr(path, '\\') + 1 : path, count, VERTICES * ROUNDS);
    return bad;
}

int main(int argc, char **argv)
{
    int i, failed = 0;

    if (argc < 2) {
        fprintf(stderr, "usage: shader_test vs_*.bin\n");
        return 2;
    }
    if (FAILED(D3D11CreateDevice(NULL, D3D_DRIVER_TYPE_HARDWARE, NULL, 0, NULL, 0,
                                 D3D11_SDK_VERSION, &s_device, NULL, &s_context))) {
        fprintf(stderr, "no Direct3D 11 device\n");
        return 2;
    }
    for (i = 1; i < argc; i++)
        failed += check(argv[i]);
    printf("%d of %d vertex shaders match\n", argc - 1 - failed, argc - 1);
    return failed ? 1 : 0;
}
