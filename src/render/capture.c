/* Records one frame as the game asks for it: every draw with its shader
 * constants, vertex data and the little state a first replay needs.
 *
 *   QPR2_CAPTURE=file   record the first frame after the race has been busy for
 *                       a while (game data: keep the file under logs\)
 *
 * Library addresses used here, read at the moment of each draw:
 *   001A5398  copy of the 192 vertex shader constants the library keeps
 *   001A60B8  per stream: stride, unused, vertex buffer (12 bytes each)
 *   001A5F98  address of the current indices
 *   001A50E8  device object; +0x1C is the base vertex
 *   001A2EA0  texture stage settings, 32 words a stage
 *   001A51E0  render settings the game writes without calling anything
 *             (alpha test and blending among them, see src\decomp\gfx.h)
 *
 * A resource's data field holds the address the graphics card uses; the
 * processor sees the same bytes at that address plus 0x80000000. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <windows.h>
#define RECOMP_GENERATED_CODE
#include "recomp/gen/recomp_types.h"
#include "capture.h"
#include "capture_format.h"
#include "texture_format.h"

#define GAME_END       0x00171B00u      /* library code starts above this */
#define LIB_CONSTANTS  0x001A5398u
#define LIB_STREAMS    0x001A60B8u
#define LIB_INDEX_DATA 0x001A5F98u
#define LIB_DEVICE     0x001A50E8u
#define LIB_STAGES     0x001A2EA0u
#define LIB_ALPHAFUNC       0x001A51E0u
#define LIB_ALPHABLEND      0x001A51E4u
#define LIB_ALPHATEST       0x001A51E8u
#define LIB_ALPHAREF        0x001A51ECu
#define LIB_SRCBLEND        0x001A51F0u
#define LIB_DESTBLEND       0x001A51F4u
#define LIB_ZWRITE          0x001A51F8u
#define LIB_COLORWRITE      0x001A5204u
#define LIB_BLENDOP         0x001A5220u

#define CARD_MEMORY(a) (0x80000000u | ((a) & 0x0FFFFFFFu))

#define BUSY_DRAWS     500              /* a frame with this many is a race */
#define BUSY_FRAMES    600              /* record after this many in a row */

#define ARG(n) MEM32(g_esp + 4u + 4u * (n))

static const char *s_path;
static int s_state;                     /* 0 waiting, 1 recording, 2 done */
static unsigned s_draws, s_busy, s_recorded;
static double s_record_ms;

/* What the game has set, as far as a draw needs it. */
static CaptureDraw s_current;

/* The game frees or reuses a shader's memory once the library has it, so both
 * parts are copied when it is created. The handle appears when that call
 * returns: it is picked up at the next library call. */
static struct {
    uint32_t handle, words, length;     /* length counts the end marker */
    uint32_t program[544], declaration[64];
    int saved;
} s_shaders[64];
static int s_shader_count;
static uint32_t s_pending_handle_at;

static uint32_t s_locked[1024];         /* vertex buffers the game rewrites */
static int s_locked_count;

/* Pixel shader definitions, kept the same way as the vertex shaders. */
static CapturePixelShader s_pixel_shaders[64];
static int s_pixel_shader_count, s_pixel_saved[64];
static uint32_t s_pending_pixel_at;

static uint32_t s_texture[4], s_palette[4];     /* resources the game bound */
static CaptureTexture s_textures[1024];
static uint32_t s_texture_count, s_palette_of[1024];

static uint8_t *s_out;                  /* the file, built in memory */
static size_t s_used, s_room;

static struct { uint64_t hash; uint32_t bytes, id; } s_blobs[16384];
static uint32_t s_blob_count;

static double now_ms(void)
{
    LARGE_INTEGER t, f;
    QueryPerformanceCounter(&t);
    QueryPerformanceFrequency(&f);
    return 1000.0 * (double)t.QuadPart / (double)f.QuadPart;
}

static void put(const void *data, size_t bytes)
{
    if (s_used + bytes > s_room) {
        s_room = (s_used + bytes) * 2 + (16u << 20);
        s_out = realloc(s_out, s_room);
        if (!s_out)
            exit(1);
    }
    memcpy(s_out + s_used, data, bytes);
    s_used += bytes;
}

static void record(uint32_t type, const void *head, size_t head_bytes,
                   const void *data, size_t data_bytes)
{
    CaptureRecord r = { type, (uint32_t)(head_bytes + data_bytes) };
    put(&r, sizeof r);
    put(head, head_bytes);
    if (data_bytes)
        put(data, data_bytes);
}

/* Store a block once, however many draws use it. */
static uint32_t blob(const void *data, uint32_t bytes, int dynamic)
{
    const uint8_t *p = data;
    uint64_t hash = 14695981039346656037ull;
    CaptureBlob head;
    uint32_t i;

    if (!bytes)
        return 0;
    for (i = 0; i < bytes; i++)
        hash = (hash ^ p[i]) * 1099511628211ull;
    for (i = 0; i < s_blob_count; i++)
        if (s_blobs[i].hash == hash && s_blobs[i].bytes == bytes)
            return s_blobs[i].id;
    if (s_blob_count == 16384)
        return 0;
    s_blobs[s_blob_count].hash = hash;
    s_blobs[s_blob_count].bytes = bytes;
    s_blobs[s_blob_count].id = head.id = s_blob_count + 1;
    s_blob_count++;
    head.dynamic = (uint32_t)dynamic;
    record(CAPTURE_BLOB, &head, sizeof head, data, bytes);
    return head.id;
}

static int rewritten(uint32_t buffer)
{
    int i;
    for (i = 0; i < s_locked_count; i++)
        if (s_locked[i] == buffer)
            return 1;
    return 0;
}

static void surface_size(uint32_t surface, uint32_t *width, uint32_t *height)
{
    uint32_t format, size;

    if (!surface)
        return;
    format = MEM32(surface + 12);
    size = MEM32(surface + 16);
    if (size) {                                 /* linear */
        *width = (size & 0xFFF) + 1;
        *height = ((size >> 12) & 0xFFF) + 1;
    } else {                                    /* swizzled: powers of two */
        *width = 1u << ((format >> 20) & 15);
        *height = 1u << ((format >> 24) & 15);
    }
}

/* Which streams a vertex declaration reads, as a bit mask. */
static uint32_t streams_of(const uint32_t *declaration)
{
    uint32_t mask = 0, stream = 0, i;

    for (i = 0; i < 64 && declaration[i] != 0xFFFFFFFFu; i++) {
        uint32_t token = declaration[i];
        if (token >> 29 == 1)                   /* stream selector */
            stream = token & 15;
        else if (token >> 29 == 2 && stream < CAPTURE_STREAMS)
            mask |= 1u << stream;
    }
    return mask;
}

static void create_shader(uint32_t declaration, uint32_t program, uint32_t handle_at)
{
    uint32_t words, i;

    if (!program || s_shader_count == 64)
        return;
    words = 4 * (MEM32(program) >> 16);         /* header: type, instructions */
    if (!words || words > 544)
        return;
    for (i = 0; i < words; i++)
        s_shaders[s_shader_count].program[i] = MEM32(program + 4 + 4 * i);
    for (i = 0; i < 63 && MEM32(declaration + 4 * i) != 0xFFFFFFFFu; i++)
        s_shaders[s_shader_count].declaration[i] = MEM32(declaration + 4 * i);
    s_shaders[s_shader_count].declaration[i] = 0xFFFFFFFFu;
    s_shaders[s_shader_count].words = words;
    s_shaders[s_shader_count].length = i + 1;
    s_pending_handle_at = handle_at;
}

static void resolve_shader(void)
{
    uint32_t handle = MEM32(s_pending_handle_at);
    int i;

    s_pending_handle_at = 0;
    for (i = 0; i < s_shader_count; i++)        /* a handle may be reused */
        if (s_shaders[i].handle == handle)
            s_shaders[i].handle = 0;
    s_shaders[s_shader_count++].handle = handle;
}

static int shader_of(uint32_t handle)
{
    int i;
    for (i = 0; i < s_shader_count; i++)
        if (s_shaders[i].handle == handle)
            return i;
    return -1;
}

static void save_shader_once(int index)
{
    uint32_t data[544 + 64];
    CaptureShader head;
    uint32_t words = s_shaders[index].words, length = s_shaders[index].length;

    if (s_shaders[index].saved)
        return;
    s_shaders[index].saved = 1;
    memcpy(data, s_shaders[index].program, 4 * words);
    memcpy(data + words, s_shaders[index].declaration, 4 * length);
    head.handle = s_shaders[index].handle;
    head.program_words = words;
    head.declaration_words = length;
    record(CAPTURE_SHADER, &head, sizeof head, data, 4 * (words + length));
}

/* The id of a bound texture, storing its pixels the first time it is seen.
 * Textures are looked up before they are read: a frame binds the same ones
 * hundreds of times. */
static uint32_t texture_id(uint32_t resource, uint32_t palette)
{
    CaptureTexture t = { 0 };
    TextureInfo info;
    uint32_t bytes, colours = 0, i;

    if (!resource || !MEM32(resource + 4))
        return 0;
    t.data = MEM32(resource + 4);
    t.format_word = MEM32(resource + 12);
    t.size_word = MEM32(resource + 16);
    info = Texture_Describe(t.format_word, t.size_word);
    if (info.format == 0x0B && palette)         /* palette texture */
        colours = MEM32(palette + 4);
    for (i = 0; i < s_texture_count; i++)
        if (s_textures[i].data == t.data && s_textures[i].format_word == t.format_word
            && s_textures[i].size_word == t.size_word && s_palette_of[i] == colours)
            return s_textures[i].id;
    bytes = Texture_Bytes(&info);
    if (!bytes || bytes > (16u << 20) || s_texture_count == 1024)
        return 0;
    t.pixel_blob = blob((const void *)XBOX_PTR(CARD_MEMORY(t.data)), bytes, 0);
    if (colours)
        t.palette_blob = blob((const void *)XBOX_PTR(CARD_MEMORY(colours)), 1024, 0);
    t.id = s_texture_count + 1;
    s_palette_of[s_texture_count] = colours;
    s_textures[s_texture_count++] = t;
    record(CAPTURE_TEXTURE, &t, sizeof t, NULL, 0);
    return t.id;
}

static void create_pixel_shader(uint32_t definition, uint32_t handle_at)
{
    uint32_t i;

    if (!definition || s_pixel_shader_count == 64)
        return;
    for (i = 0; i < 60; i++)
        s_pixel_shaders[s_pixel_shader_count].definition[i] = MEM32(definition + 4 * i);
    s_pending_pixel_at = handle_at;
}

static void save_pixel_shader_once(uint32_t handle)
{
    int i;
    for (i = 0; i < s_pixel_shader_count; i++)
        if (s_pixel_shaders[i].handle == handle && !s_pixel_saved[i]) {
            s_pixel_saved[i] = 1;
            record(CAPTURE_PIXEL_SHADER, &s_pixel_shaders[i], sizeof s_pixel_shaders[i], NULL, 0);
        }
}

static void draw(int indexed)
{
    static uint16_t rebased[65536];
    CaptureDraw d = s_current;
    uint32_t primitive = ARG(0), low = 0, high = 0, count, base = 0, mask, i;
    int shader = shader_of(d.vertex_shader);
    double start = now_ms();

    if (shader < 0)
        return;
    save_shader_once(shader);
    save_pixel_shader_once(d.pixel_shader);
    d.primitive = primitive;
    if (indexed) {
        const uint16_t *in = (const uint16_t *)XBOX_PTR(ARG(2));
        count = ARG(1);
        if (!count || count > 65536)
            return;
        low = 0xFFFF;
        for (i = 0; i < count; i++) {
            if (in[i] < low)  low = in[i];
            if (in[i] > high) high = in[i];
        }
        for (i = 0; i < count; i++)
            rebased[i] = (uint16_t)(in[i] - low);
        base = MEM32(MEM32(LIB_DEVICE) + 0x1C);
        d.index_blob = blob(rebased, count * 2, 0);
    } else {
        low = ARG(1);
        count = ARG(2);
        if (!count || count > 65536)
            return;
        high = low + count - 1;
        d.index_blob = 0;
    }
    for (i = 0; i < 4; i++)
        d.texture[i] = texture_id(s_texture[i], s_palette[i]);
    d.stage_state_blob = blob((const void *)XBOX_PTR(LIB_STAGES), 4 * 32 * 4, 0);
    d.alpha_func = MEM32(LIB_ALPHAFUNC);
    d.blend = MEM32(LIB_ALPHABLEND);
    d.alpha_test = MEM32(LIB_ALPHATEST);
    d.alpha_ref = MEM32(LIB_ALPHAREF);
    d.blend_source = MEM32(LIB_SRCBLEND);
    d.blend_dest = MEM32(LIB_DESTBLEND);
    d.depth_write = MEM32(LIB_ZWRITE);
    d.color_write = MEM32(LIB_COLORWRITE);
    d.blend_op = MEM32(LIB_BLENDOP);
    d.count = count;
    d.vertices = high - low + 1;
    d.constants_blob = blob((const void *)XBOX_PTR(LIB_CONSTANTS), CAPTURE_CONSTANTS, 0);

    mask = streams_of(s_shaders[shader].declaration);
    for (i = 0; i < CAPTURE_STREAMS; i++) {
        uint32_t stride = MEM32(LIB_STREAMS + 12 * i);
        uint32_t buffer = MEM32(LIB_STREAMS + 12 * i + 8);
        d.stream_blob[i] = d.stream_stride[i] = 0;
        if (!(mask & (1u << i)) || !buffer || !stride)
            continue;
        d.stream_stride[i] = stride;
        d.stream_blob[i] = blob((const void *)XBOX_PTR(CARD_MEMORY(MEM32(buffer + 4)) + (base + low) * stride),
                                d.vertices * stride, rewritten(buffer));
    }
    record(CAPTURE_DRAW, &d, sizeof d, NULL, 0);
    s_recorded++;
    s_record_ms += now_ms() - start;
}

static void finish(void)
{
    uint32_t magic = CAPTURE_MAGIC;
    FILE *f = fopen(s_path, "wb");

    if (f) {
        fwrite(&magic, sizeof magic, 1, f);
        fwrite(s_out, 1, s_used, f);
        fclose(f);
    }
    fprintf(stderr, "[CAPTURE] %s: %u draws, %u blocks, %.1f MB, %.1f ms to record (with hashing)\n",
            f ? "saved" : "could not write", s_recorded, s_blob_count,
            s_used / 1048576.0, s_record_ms);
    free(s_out);
    s_out = NULL;
}

static void set_target(void)
{
    uint32_t color = ARG(0), depth = ARG(1);

    s_current.target.color = color ? MEM32(color + 4) : 0;
    s_current.target.depth = depth ? MEM32(depth + 4) : 0;
    surface_size(color ? color : depth, &s_current.target.width, &s_current.target.height);
    s_current.viewport[0] = s_current.viewport[1] = 0;
    s_current.viewport[2] = s_current.target.width;
    s_current.viewport[3] = s_current.target.height;
}

void Capture_Call(const char *function)
{
    static int started;
    int from_game;
    const char *name;

    if (!started) {
        started = 1;
        s_path = getenv("QPR2_CAPTURE");
        if (s_path && !*s_path)
            s_path = NULL;
        s_current.target.width = 640;
        s_current.target.height = 480;
        s_current.viewport[2] = 640;
        s_current.viewport[3] = 480;
        s_current.depth_test = 1;
        s_current.depth_func = 0x203;
    }
    if (!s_path || s_state == 2 || strncmp(function, "D3D", 3))
        return;
    from_game = MEM32(g_esp) < GAME_END;
    name = strchr(function, '_');
    if (!name)
        return;
    name++;

    if (s_pending_handle_at)
        resolve_shader();
    if (s_pending_pixel_at) {
        s_pixel_shaders[s_pixel_shader_count++].handle = MEM32(s_pending_pixel_at);
        s_pending_pixel_at = 0;
    }

    if (!strcmp(name, "CreateVertexShader")) {
        create_shader(ARG(0), ARG(1), ARG(2));
    } else if (!strcmp(name, "CreatePixelShader")) {
        create_pixel_shader(ARG(0), ARG(1));
    } else if (!strcmp(name, "SetVertexShader")) {
        s_current.vertex_shader = ARG(0);
    } else if (!strcmp(name, "SetPixelShader")) {
        s_current.pixel_shader = ARG(0);
    } else if (!strcmp(name, "SetTexture")) {
        if (ARG(0) < 4)
            s_texture[ARG(0)] = ARG(1);
    } else if (!strcmp(name, "SetPalette")) {
        if (ARG(0) < 4)
            s_palette[ARG(0)] = ARG(1);
    } else if (!strcmp(name, "SetRenderTarget")) {
        set_target();
    } else if (!strcmp(name, "SetViewport")) {
        uint32_t viewport = ARG(0), i;
        if (viewport)
            for (i = 0; i < 4; i++)
                s_current.viewport[i] = MEM32(viewport + 4 * i);
    } else if (!strcmp(name, "SetRenderState_ZEnable")) {
        s_current.depth_test = ARG(0);
    } else if (!strcmp(name, "SetRenderState_CullMode")) {
        s_current.cull = ARG(0);
    } else if (!strcmp(name, "SetRenderState_Simple")) {
        uint32_t method = g_ecx & 0x1FFF, value = g_edx;
        if (method == 0x0354)
            s_current.depth_func = value;
    } else if (!strcmp(name, "Lock2") && !strncmp(function, "D3DVertexBuffer", 15)) {
        uint32_t buffer = ARG(0);
        if (!rewritten(buffer) && s_locked_count < 1024)
            s_locked[s_locked_count++] = buffer;
    } else if (!strcmp(name, "DrawIndexedVertices") && from_game) {
        s_draws++;
        if (s_state == 1)
            draw(1);
    } else if (!strcmp(name, "DrawVertices") && from_game) {
        s_draws++;
        if (s_state == 1)
            draw(0);
    } else if (!strcmp(name, "Clear") && s_state == 1) {
        CaptureClear c;
        c.target = s_current.target;
        c.flags = ARG(2);
        c.colour = ARG(3);
        record(CAPTURE_CLEAR, &c, sizeof c, NULL, 0);
    } else if (!strcmp(name, "Swap") && from_game) {
        if (s_state == 1) {
            finish();
            s_state = 2;
        } else {
            s_busy = s_draws >= BUSY_DRAWS ? s_busy + 1 : 0;
            if (s_busy >= BUSY_FRAMES)
                s_state = 1;
        }
        s_draws = 0;
    }
}
