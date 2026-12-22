/* The recomp's older renderer drawing our own objects (scenery.h). It shows us
 * each depth-tested draw on screen and lets us draw once per view into the same
 * colour and depth buffers, just before the first see-through effect, so that
 * dust goes over our objects. Ours draws them itself (vulkan\vk_scenery.inc). */
#define COBJMACROS
#include <windows.h>
#include <d3d11.h>
#include <d3dcompiler.h>
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "nv2a_gpu_raster.h"
#include "ground_mesh.h"
#include "scenery.h"
#include "world_layer.h"

#pragma comment(lib, "d3dcompiler.lib")

static const Scenery *s_scenery;
static SceneryCamera s_camera;      /* this view */
static SceneryData s_data;
static unsigned s_uploaded;         /* the version in our buffers */

static struct {
    ID3D11Device *device;
    ID3D11VertexShader *vs;
    ID3D11PixelShader *ps;
    ID3D11Buffer *constants, *mesh, *instances;
    ID3D11ShaderResourceView *mesh_view, *instance_view;
    ID3D11Buffer *ground, *one;     /* our ground, and one instance to place it */
    ID3D11ShaderResourceView *ground_view, *one_view;
    ID3D11RasterizerState *rasterizer;
    ID3D11DepthStencilState *depth;
    int failed;
} d;

static const char SHADER[] =
"struct Vertex { float3 position; float pad0; float3 normal; float pad1; float3 colour; float tinted; };\n"
"struct Instance { float3 position; float height; float yaw; float3 colour; };\n"
"StructuredBuffer<Instance> instances : register(t0);\n"
"StructuredBuffer<Vertex> mesh : register(t1);\n"
"cbuffer Frame : register(b0) { float4 row[4]; float4 scale; float4 offset; float4 target; };\n"
"struct Out { float4 position : SV_Position; float3 colour : COLOR; };\n"
"Out vs_main(uint v : SV_VertexID, uint i : SV_InstanceID) {\n"
"  Vertex m = mesh[v]; Instance at = instances[i];\n"
"  float s = sin(at.yaw), c = cos(at.yaw);\n"
"  float3 p = m.position * at.height;\n"
"  p = float3(c * p.x + s * p.z, p.y, c * p.z - s * p.x) + at.position;\n"
"  float3 n = float3(c * m.normal.x + s * m.normal.z, m.normal.y, c * m.normal.z - s * m.normal.x);\n"
"  float4 q = float4(p, 1);\n"
"  float4 clip = float4(dot(row[0], q), dot(row[1], q), dot(row[2], q), dot(row[3], q));\n"
"  float3 screen = clip.xyz * scale.xyz + offset.xyz * clip.w;   /* guest pixels, times w */\n"
"  Out o;\n"
"  o.position = float4(screen.x * 2 / target.x - clip.w, clip.w - screen.y * 2 / target.y,\n"
"                      screen.z * target.z, clip.w);\n"
"  float light = 0.55 + 0.45 * saturate(dot(n, normalize(float3(0.4, 0.8, 0.3))));\n"
"  float3 own = m.colour;\n"
"  if (m.tinted > 1.5)   /* textured ground: here only its surfaces' colours */\n"
"    own = m.colour.x * float3(0.72, 0.60, 0.38) + m.colour.y * float3(0.34, 0.52, 0.22)\n"
"        + m.colour.z * float3(0.52, 0.38, 0.24)\n"
"        + saturate(1 - m.colour.x - m.colour.y - m.colour.z) * float3(0.5, 0.5, 0.5);\n"
"  o.colour = (m.tinted > 0 && m.tinted < 1.5 ? at.colour : own) * light;\n"
"  return o;\n"
"}\n"
"float4 ps_main(Out i) : SV_Target { return float4(i.colour, 1); }\n";

/* ---- Direct3D ------------------------------------------------------------- */

static ID3D11Buffer *buffer(const void *data, unsigned count, unsigned stride, ID3D11ShaderResourceView **view)
{
    D3D11_BUFFER_DESC desc = { count * stride, D3D11_USAGE_IMMUTABLE, D3D11_BIND_SHADER_RESOURCE, 0,
                               D3D11_RESOURCE_MISC_BUFFER_STRUCTURED, stride };
    D3D11_SUBRESOURCE_DATA initial = { data, 0, 0 };
    ID3D11Buffer *made = NULL;
    if (FAILED(ID3D11Device_CreateBuffer(d.device, &desc, &initial, &made)))
        return NULL;
    if (FAILED(ID3D11Device_CreateShaderResourceView(d.device, (ID3D11Resource *)made, NULL, view))) {
        ID3D11Buffer_Release(made);
        return NULL;
    }
    return made;
}

static int create(ID3D11Device *device)
{
    ID3DBlob *vs = NULL, *ps = NULL, *errors = NULL;
    D3D11_BUFFER_DESC constants = { 7 * 16, D3D11_USAGE_DEFAULT, D3D11_BIND_CONSTANT_BUFFER, 0, 0, 0 };
    D3D11_RASTERIZER_DESC raster = { 0 };
    D3D11_DEPTH_STENCIL_DESC depth = { 0 };
    int ok = 0;

    d.device = device;
    raster.FillMode = D3D11_FILL_SOLID;
    raster.CullMode = D3D11_CULL_NONE;
    raster.DepthClipEnable = TRUE;
    depth.DepthEnable = TRUE;
    depth.DepthWriteMask = D3D11_DEPTH_WRITE_MASK_ALL;
    depth.DepthFunc = D3D11_COMPARISON_LESS_EQUAL;
    if (SUCCEEDED(D3DCompile(SHADER, sizeof SHADER - 1, "world", NULL, NULL, "vs_main", "vs_5_0", 0, 0, &vs, &errors)) &&
        SUCCEEDED(D3DCompile(SHADER, sizeof SHADER - 1, "world", NULL, NULL, "ps_main", "ps_5_0", 0, 0, &ps, &errors)) &&
        SUCCEEDED(ID3D11Device_CreateVertexShader(device, ID3D10Blob_GetBufferPointer(vs),
                                                  ID3D10Blob_GetBufferSize(vs), NULL, &d.vs)) &&
        SUCCEEDED(ID3D11Device_CreatePixelShader(device, ID3D10Blob_GetBufferPointer(ps),
                                                 ID3D10Blob_GetBufferSize(ps), NULL, &d.ps)) &&
        SUCCEEDED(ID3D11Device_CreateBuffer(device, &constants, NULL, &d.constants)) &&
        SUCCEEDED(ID3D11Device_CreateRasterizerState(device, &raster, &d.rasterizer)) &&
        SUCCEEDED(ID3D11Device_CreateDepthStencilState(device, &depth, &d.depth)))
        ok = 1;
    if (errors)
        fprintf(stderr, "[WORLD] %s\n", (const char *)ID3D10Blob_GetBufferPointer(errors));
    if (vs) ID3D10Blob_Release(vs);
    if (ps) ID3D10Blob_Release(ps);
    if (errors) ID3D10Blob_Release(errors);
    return ok;
}

/* ---- called by the renderer ----------------------------------------------- */

#define RELEASE(kind, p) do { if (p) { kind##_Release(p); p = NULL; } } while (0)

static unsigned s_ground_vertices;      /* on the card */

static void upload(void)
{
    RELEASE(ID3D11ShaderResourceView, d.mesh_view);
    RELEASE(ID3D11Buffer, d.mesh);
    RELEASE(ID3D11ShaderResourceView, d.instance_view);
    RELEASE(ID3D11Buffer, d.instances);
    RELEASE(ID3D11ShaderResourceView, d.ground_view);
    RELEASE(ID3D11Buffer, d.ground);
    s_uploaded = s_data.version;
    if (s_data.count)           /* no objects, no shape */
        d.mesh = buffer(s_data.shape, s_data.shape_vertices, sizeof *s_data.shape, &d.mesh_view);
    if (s_data.count)
        d.instances = buffer(s_data.instances, s_data.count, sizeof *s_data.instances,
                             &d.instance_view);
    if (s_data.ground_vertices)
    {
        GroundMesh mesh = { (GroundVertex *)s_data.ground, NULL, s_data.ground_vertices, s_data.ground_indices };
        SceneryVertex *plain = mesh.indices ? malloc(mesh.indices * sizeof *plain) : NULL;

        s_ground_vertices = mesh.indices && !plain ? 0 : mesh.indices ? s_data.ground_indices : s_data.ground_vertices;
        if (plain) {
            mesh.index = (const uint32_t *)(mesh.vertex + mesh.vertices);
            GroundMesh_Expand(&mesh, plain);
        }
        if (s_ground_vertices)
            d.ground = buffer(plain ? plain : s_data.ground, s_ground_vertices, sizeof *plain, &d.ground_view);
        free(plain);
    }
    if (!d.one)
        d.one = buffer(s_data.identity, 1, sizeof *s_data.identity, &d.one_view);
    d.failed = s_data.count && (!d.mesh || !d.instances);
}

static int ready(void)
{
    return !d.failed && s_scenery->data(&s_camera, &s_data, 0);
}

static void scene_draw(const float (*constants)[4], int position_kind, int writes_depth, int blended)
{
    s_scenery->look(&s_camera, constants, position_kind == 1, 0, writes_depth, blended, NULL);
}

static void draw(const NvGpuLayerTarget *target)
{
    ID3D11DeviceContext *context = target->context;
    struct { float rows[16], scale[4], offset[4], target[4]; } frame = { { 0 } };
    D3D11_VIEWPORT view = { target->origin, target->origin, (float)target->width, (float)target->height, 0, 1 };
    ID3D11ShaderResourceView *views[2], *none[2] = { NULL, NULL };
    ID3D11RenderTargetView *colour = target->color;
    ID3D11Buffer *no_buffer = NULL;

    if (!d.device && !create(target->device)) {
        fprintf(stderr, "[WORLD] could not set up drawing; scenery off\n");
        d.failed = 1;
    }
    if (!d.failed && s_data.version != s_uploaded)
        upload();
    if (d.failed)
        return;
    memcpy(frame.rows, s_camera.rows, sizeof frame.rows);
    memcpy(frame.scale, s_camera.scale, 12);
    memcpy(frame.offset, s_camera.offset, 12);
    frame.target[0] = 640.0f;
    frame.target[1] = 480.0f;
    frame.target[2] = target->depth_scale;
    ID3D11DeviceContext_UpdateSubresource(context, (ID3D11Resource *)d.constants, 0, NULL, &frame, 0, 0);

    ID3D11DeviceContext_OMSetRenderTargets(context, 1, &colour, target->depth);
    ID3D11DeviceContext_OMSetBlendState(context, NULL, NULL, 0xFFFFFFFFu);
    ID3D11DeviceContext_OMSetDepthStencilState(context, d.depth, 0);
    ID3D11DeviceContext_RSSetViewports(context, 1, &view);
    ID3D11DeviceContext_RSSetState(context, d.rasterizer);
    ID3D11DeviceContext_IASetInputLayout(context, NULL);
    ID3D11DeviceContext_IASetPrimitiveTopology(context, D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    ID3D11DeviceContext_VSSetShader(context, d.vs, NULL, 0);
    ID3D11DeviceContext_VSSetConstantBuffers(context, 0, 1, &d.constants);
    ID3D11DeviceContext_PSSetShader(context, d.ps, NULL, 0);
    if (s_data.count) {
        views[0] = d.instance_view;
        views[1] = d.mesh_view;
        ID3D11DeviceContext_VSSetShaderResources(context, 0, 2, views);
        ID3D11DeviceContext_DrawInstanced(context, s_data.shape_vertices, s_data.count, 0, 0);
    }
    if (s_data.ground_vertices && d.ground && d.one) {
        views[0] = d.one_view;
        views[1] = d.ground_view;
        ID3D11DeviceContext_VSSetShaderResources(context, 0, 2, views);
        ID3D11DeviceContext_DrawInstanced(context, s_ground_vertices, 1, 0, 0);
    }

    /* leave nothing of ours bound */
    ID3D11DeviceContext_VSSetShaderResources(context, 0, 2, none);
    ID3D11DeviceContext_VSSetConstantBuffers(context, 0, 1, &no_buffer);
    ID3D11DeviceContext_OMSetRenderTargets(context, 0, NULL, NULL);
    ID3D11DeviceContext_OMSetDepthStencilState(context, NULL, 0);
}

static void view_end(void)
{
    memset(&s_camera, 0, sizeof s_camera);
}

void WorldLayer_Init(void)
{
    static const NvGpuLayer layer = { scene_draw, ready, draw, view_end };
    const char *ours = getenv("QPR2_LIVE_ONLY");

    if (ours && *ours && strcmp(ours, "0"))
        return;                     /* ours draws them, on its own thread */
    s_scenery = Scenery_Open();
    if (s_scenery)
        nv_gpu_set_layer(&layer);
}
