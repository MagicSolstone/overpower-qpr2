/* Our own objects drawn into the game's 3D scene, from PC memory. They cost no
 * console memory and no draw calls of the game's. The quads pass through the
 * objects; the ground (own_ground.h) they can ride on.
 *
 *   QPR2_SCENERY=dir   draw dir\<track>.scenery (tools\make_scenery.py) and
 *                      dir\<track>.ground (tools\make_ground.py)
 *
 * The renderer shows us each depth-tested draw on screen (scene_draw) and lets us
 * draw once per view into the same colour and depth buffers.
 *
 * A frame can hold several views, each starting with a clear of the screen.
 *
 * The camera. A draw's vertex constants c96..c99 turn its own coordinates into
 * clip space. Screen position is clip.xyz / clip.w * c58 + c59. The game draws a
 * frame in this order: shadows (off screen), quads and riders, sky, ground and
 * scenery, see-through effects, HUD. The ground is stored in world coordinates,
 * so the first draw after the sky carries the camera itself; quads and objects
 * have matrices of their own. The sky is the one solid draw that does not write
 * depth and whose matrix is scaled up. The renderer then draws us just before
 * the first see-through effect, so that dust goes over our objects.
 *
 * A view with no sky draw shows nothing of ours, and a custom track whose ground
 * is made of placed models may give a wrong camera: not tried. */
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
#include "own_ground.h"
#include "world_layer.h"

#pragma comment(lib, "d3dcompiler.lib")

static struct { float rows[16], scale[3], offset[3]; } s_camera;
static int s_sky, s_have_camera;    /* this view */

typedef struct { float position[3], height, yaw, colour[3]; } Instance;
typedef struct { float position[3], pad0, normal[3], pad1, colour[3], tinted; } Vertex;

static const char *s_folder;
static char s_track[32];            /* whose objects are loaded */
static Instance *s_instances;
static unsigned s_count, s_vertices;
static unsigned s_ground_vertices, s_ground_version;
static unsigned long long s_frames;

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
"  o.colour = (m.tinted > 0 ? at.colour : m.colour) * light;\n"
"  return o;\n"
"}\n"
"float4 ps_main(Out i) : SV_Target { return float4(i.colour, 1); }\n";

/* ---- the shape ------------------------------------------------------------ */

#define SIDES 7
#define MOST_VERTICES (SIDES * 3 * 5)
static Vertex s_shape[MOST_VERTICES];

static void corner(const float *p, const float *n, const float *colour, float tinted)
{
    Vertex *v = &s_shape[s_vertices++];
    memcpy(v->position, p, 12);
    memcpy(v->normal, n, 12);
    memcpy(v->colour, colour, 12);
    v->tinted = tinted;
}

/* A cone (top radius 0) or tube, one unit of height being the whole tree. */
static void ring(float y0, float r0, float y1, float r1, const float *colour, float tinted)
{
    for (int i = 0; i < SIDES; i++) {
        float a = 6.2831853f * i / SIDES, b = 6.2831853f * (i + 1) / SIDES, m = (a + b) / 2;
        float lean = (r0 - r1) / (y1 - y0);
        float n[3] = { cosf(m), lean, sinf(m) };
        float length = sqrtf(n[0] * n[0] + n[1] * n[1] + n[2] * n[2]);
        for (int k = 0; k < 3; k++)
            n[k] /= length;
        float low_a[3] = { r0 * cosf(a), y0, r0 * sinf(a) }, low_b[3] = { r0 * cosf(b), y0, r0 * sinf(b) };
        float top_a[3] = { r1 * cosf(a), y1, r1 * sinf(a) }, top_b[3] = { r1 * cosf(b), y1, r1 * sinf(b) };
        corner(low_a, n, colour, tinted);
        corner(top_a, n, colour, tinted);
        corner(low_b, n, colour, tinted);
        if (r1 > 0) {
            corner(low_b, n, colour, tinted);
            corner(top_a, n, colour, tinted);
            corner(top_b, n, colour, tinted);
        }
    }
}

static void make_shape(void)
{
    static const float trunk[3] = { 0.36f, 0.24f, 0.14f }, leaves[3] = { 0.2f, 0.45f, 0.18f };
    s_vertices = 0;
    ring(0.0f, 0.05f, 0.35f, 0.04f, trunk, 0);
    ring(0.28f, 0.30f, 0.72f, 0.0f, leaves, 1);
    ring(0.54f, 0.22f, 1.0f, 0.0f, leaves, 1);
}

/* ---- the objects ---------------------------------------------------------- */

/* Reads <folder>\<track>.scenery when the track changes. */
static void load(const char *track)
{
    char path[MAX_PATH];
    uint32_t header[2] = { 0, 0 };
    FILE *f;

    snprintf(s_track, sizeof s_track, "%s", track);
    free(s_instances);
    s_instances = NULL;
    s_count = 0;
    if (d.instance_view) { ID3D11ShaderResourceView_Release(d.instance_view); d.instance_view = NULL; }
    if (d.instances) { ID3D11Buffer_Release(d.instances); d.instances = NULL; }
    snprintf(path, sizeof path, "%s\\%s.scenery", s_folder, s_track);
    if (fopen_s(&f, path, "rb"))
        return;
    if (fread(header, 4, 2, f) == 2 && header[0] == 0x31435351u /* "QSC1" */ &&
        header[1] > 0 && header[1] <= 1000000u) {
        s_instances = malloc((size_t)header[1] * sizeof *s_instances);
        if (s_instances && fread(s_instances, sizeof *s_instances, header[1], f) == header[1])
            s_count = header[1];
    }
    fclose(f);
    fprintf(stderr, "[WORLD] track %s: %u objects from %s\n", s_track, s_count, path);
}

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
    make_shape();
    if (SUCCEEDED(D3DCompile(SHADER, sizeof SHADER - 1, "world", NULL, NULL, "vs_main", "vs_5_0", 0, 0, &vs, &errors)) &&
        SUCCEEDED(D3DCompile(SHADER, sizeof SHADER - 1, "world", NULL, NULL, "ps_main", "ps_5_0", 0, 0, &ps, &errors)) &&
        SUCCEEDED(ID3D11Device_CreateVertexShader(device, ID3D10Blob_GetBufferPointer(vs),
                                                  ID3D10Blob_GetBufferSize(vs), NULL, &d.vs)) &&
        SUCCEEDED(ID3D11Device_CreatePixelShader(device, ID3D10Blob_GetBufferPointer(ps),
                                                 ID3D10Blob_GetBufferSize(ps), NULL, &d.ps)) &&
        SUCCEEDED(ID3D11Device_CreateBuffer(device, &constants, NULL, &d.constants)) &&
        SUCCEEDED(ID3D11Device_CreateRasterizerState(device, &raster, &d.rasterizer)) &&
        SUCCEEDED(ID3D11Device_CreateDepthStencilState(device, &depth, &d.depth)))
        ok = (d.mesh = buffer(s_shape, s_vertices, sizeof *s_shape, &d.mesh_view)) != NULL;
    if (errors)
        fprintf(stderr, "[WORLD] %s\n", (const char *)ID3D10Blob_GetBufferPointer(errors));
    if (vs) ID3D10Blob_Release(vs);
    if (ps) ID3D10Blob_Release(ps);
    if (errors) ID3D10Blob_Release(errors);
    return ok;
}

/* The ground's triangles, rebuilt when another file has been loaded. */
static void make_ground(const OwnGround *g)
{
    static const Instance identity = { { 0, 0, 0 }, 1.0f, 0, { 0, 0, 0 } };
    static const float colours[2][3] = { { 0.90f, 0.50f, 0.15f }, { 0.65f, 0.32f, 0.08f } };
    size_t most = g->columns ? (size_t)(g->columns - 1) * (g->rows - 1) * 6 : 0;
    Vertex *mesh;
    unsigned count = 0;

    s_ground_version = g->version;
    s_ground_vertices = 0;
    if (d.ground_view) { ID3D11ShaderResourceView_Release(d.ground_view); d.ground_view = NULL; }
    if (d.ground) { ID3D11Buffer_Release(d.ground); d.ground = NULL; }
    if (!most || most > 4000000 || !(mesh = calloc(most, sizeof *mesh)))
        return;
    for (unsigned r = 0; r + 1 < g->rows; r++)
        for (unsigned c = 0; c + 1 < g->columns; c++) {
            float corner[2][3][3];
            if (!OwnGround_Cell(g, c, r, corner))
                continue;
            for (int t = 0; t < 2; t++) {
                float a[3], b[3], n[3], length;
                for (int k = 0; k < 3; k++) {
                    a[k] = corner[t][1][k] - corner[t][0][k];
                    b[k] = corner[t][2][k] - corner[t][0][k];
                }
                n[0] = a[1] * b[2] - a[2] * b[1];
                n[1] = a[2] * b[0] - a[0] * b[2];
                n[2] = a[0] * b[1] - a[1] * b[0];
                length = sqrtf(n[0] * n[0] + n[1] * n[1] + n[2] * n[2]) * (n[1] < 0 ? -1.0f : 1.0f);
                for (int i = 0; i < 3; i++) {
                    Vertex *v = &mesh[count++];
                    memcpy(v->position, corner[t][i], 12);
                    for (int k = 0; k < 3; k++)
                        v->normal[k] = n[k] / length;
                    memcpy(v->colour, colours[(r + c) & 1], 12);
                }
            }
        }
    if (count && (d.ground = buffer(mesh, count, sizeof *mesh, &d.ground_view)) != NULL)
        s_ground_vertices = count;
    free(mesh);
    if (!d.one)
        d.one = buffer(&identity, 1, sizeof identity, &d.one_view);
}

/* Where the camera is: the point that clip x, y and w all send to zero. */
static void eye_of(const float *rows, double eye[3])
{
    const float *a = rows, *b = rows + 4, *c = rows + 12;
    double bc[3] = { (double)b[1] * c[2] - (double)b[2] * c[1], (double)b[2] * c[0] - (double)b[0] * c[2],
                     (double)b[0] * c[1] - (double)b[1] * c[0] };
    double ca[3] = { (double)c[1] * a[2] - (double)c[2] * a[1], (double)c[2] * a[0] - (double)c[0] * a[2],
                     (double)c[0] * a[1] - (double)c[1] * a[0] };
    double ab[3] = { (double)a[1] * b[2] - (double)a[2] * b[1], (double)a[2] * b[0] - (double)a[0] * b[2],
                     (double)a[0] * b[1] - (double)a[1] * b[0] };
    double det = a[0] * bc[0] + a[1] * bc[1] + a[2] * bc[2];
    for (int k = 0; k < 3; k++)
        eye[k] = fabs(det) > 1e-12 ? -(a[3] * bc[k] + b[3] * ca[k] + c[3] * ab[k]) / det : 0;
}

/* ---- called by the renderer ----------------------------------------------- */

static int ready(void)
{
    const char *track;

    if (d.failed || !s_have_camera)
        return 0;
    track = OwnGround_Track();
    if (!track)
        return 0;
    if (strncmp(track, s_track, sizeof s_track - 1))
        load(track);
    return s_count != 0 || OwnGround_Get()->columns != 0;
}

static void scene_draw(const float (*constants)[4], int position_kind, int writes_depth, int blended)
{
    const float *w = constants[99];
    float length = w[0] * w[0] + w[1] * w[1] + w[2] * w[2];

    if (position_kind != 1)
        return;
    if (!writes_depth && !blended && length > 100.0f)
        s_sky = 1;
    else if (s_sky && !s_have_camera && fabsf(length - 1.0f) < 0.02f) {
        memcpy(s_camera.rows, constants[96], sizeof s_camera.rows);
        memcpy(s_camera.scale, constants[58], 12);
        memcpy(s_camera.offset, constants[59], 12);
        s_have_camera = 1;
    }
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
    if (!d.failed && OwnGround_Get()->version != s_ground_version)
        make_ground(OwnGround_Get());
    if (!d.failed && s_count && !d.instances) {
        d.instances = buffer(s_instances, s_count, sizeof *s_instances, &d.instance_view);
        d.failed = !d.instances;
    }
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
    if (s_count) {
        views[0] = d.instance_view;
        views[1] = d.mesh_view;
        ID3D11DeviceContext_VSSetShaderResources(context, 0, 2, views);
        ID3D11DeviceContext_DrawInstanced(context, s_vertices, s_count, 0, 0);
    }
    if (s_ground_vertices && d.one) {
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

    if (s_frames++ % 600 == 0) {
        double eye[3];
        eye_of(s_camera.rows, eye);
        fprintf(stderr, "[WORLD] drawing, camera at %.1f %.1f %.1f\n", eye[0], eye[1], eye[2]);
    }
}

static void view_end(void)
{
    s_sky = s_have_camera = 0;
}

void WorldLayer_Init(void)
{
    static const NvGpuLayer layer = { scene_draw, ready, draw, view_end };

    s_folder = getenv("QPR2_SCENERY");
    if (!s_folder || !*s_folder)
        return;
    nv_gpu_set_layer(&layer);
    fprintf(stderr, "[WORLD] scenery folder %s\n", s_folder);
}
