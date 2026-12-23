/* Notes down what the game asks the graphics library to draw, as the records of
 * capture_format.h: every draw with its shader constants, model data, textures
 * and the state it needs. It runs on the game's thread, so what the renderer
 * already has is not read again.
 *
 *   QPR2_LIVE=1         every frame goes to our renderer's window (live.h)
 *   QPR2_CAPTURE=file   record the first frame after the race has been busy for
 *                       a while into a file (game data: keep it under logs\)
 *   QPR2_CAPTURE_AT=20,60,90   instead record one frame at each of these times,
 *                       in seconds, into file-020.qpr2 and so on. With
 *                       QPR2_LIVE the live renderer saves its picture of that
 *                       moment instead, as file-020.bmp
 *
 * With RECOMP_FB_DUMP_FLIPS naming a file that does not exist yet, that file is
 * created for a few frames around each recording, so the runtime saves pictures
 * of exactly the recorded moment to compare with (it also needs RECOMP_FB_DUMP).
 *
 * Library addresses used here, read at the moment of each draw:
 *   001A5398  copy of the 192 vertex shader constants the library keeps
 *   001A60B8  per stream: stride, unused, vertex buffer (12 bytes each)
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
#include <time.h>
#include "host.h"
#define RECOMP_GENERATED_CODE
#include "recomp/gen/recomp_types.h"
#include "capture.h"
#include "capture_format.h"
#include "d3d_trace.h"
#include "live.h"
#include "options_menu.h"
#include "scenery.h"
#include "texture_format.h"
#ifdef __aarch64__
#include <arm_acle.h>
#define CRC64(crc, v) __crc32cd((uint32_t)(crc), (v))
#define CRC8(crc, v) __crc32cb((uint32_t)(crc), (v))
#else
#include <nmmintrin.h>
#define CRC64 _mm_crc32_u64
#define CRC8 _mm_crc32_u8
#endif

#define GAME_END       0x00171B00u      /* library code starts above this */
#define LIB_CONSTANTS  0x001A5398u
#define LIB_STREAMS    0x001A60B8u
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
#define LIB_FOGENABLE       0x001A5268u
#define LIB_FOGMODE         0x001A526Cu
#define LIB_FOGSTART        0x001A5270u
#define LIB_FOGEND          0x001A5274u
#define LIB_FOGDENSITY      0x001A5278u
#define STAGE_BYTES         (4 * 32 * 4)

#define CARD_MEMORY(a) (0x80000000u | ((a) & 0x0FFFFFFFu))

#define BUSY_DRAWS     500              /* a frame with this many is a race */
#define BUSY_FRAMES    600              /* record after this many in a row */
#define DUMP_FRAMES    8                /* pictures kept around a recording */
#define TABLE          (1u << 17)       /* places in each lookup table */
#define SAMPLES        4096

#define ARG(n) MEM32(g_esp + 4u + 4u * (n))

/* What each hooked function means to us, worked out once from its name. */
enum { OP_NOT_GRAPHICS = 1, OP_OTHER, OP_CREATE_VS, OP_CREATE_PS, OP_SET_VS, OP_SET_PS,
       OP_SET_TEXTURE, OP_SET_PALETTE, OP_SET_TARGET, OP_SET_VIEWPORT, OP_Z_ENABLE,
       OP_FOG_COLOR, OP_CULL_MODE, OP_SIMPLE, OP_LOCK, OP_BEGIN, OP_END, OP_DATA_2F,
       OP_DATA_4F, OP_DATA_4UB, OP_DRAW_INDEXED, OP_DRAW, OP_CLEAR, OP_SWAP,
       OP_TEST_BEGIN, OP_TEST_END, OP_TEST_RESULT };

static const char *s_path;              /* of the recording file */
static const char *s_times;             /* the rest of QPR2_CAPTURE_AT */
static unsigned s_time;                 /* of the recording in progress */
static int s_live;
static int s_done;                      /* nothing left to record */
static unsigned s_dump_left, s_missed_immediate, s_missed_library;
static unsigned s_draws, s_busy, s_recorded;

uint32_t xbox_HeapRoom(uint32_t *largest);      /* patches\xboxrecomp-heap-room.patch */

static CaptureFrame *s_frame;           /* being filled, or NULL */
static CaptureFrame s_file_frame;

/* What the game has set, as far as a draw needs it. */
static CaptureDraw s_current;
static uint32_t s_texture[4], s_palette[4];     /* resources the game bound */

/* The game frees or reuses a shader's memory once the library has it, so both
 * parts are copied when it is created. The handle appears when that call
 * returns: it is picked up at the next library call. */
static struct {
    uint32_t handle, words, length;     /* length counts the end marker */
    uint32_t program[544], declaration[64];
    int sent;
} s_shaders[MAX_SHADERS];
static int s_shader_count;
static uint32_t s_pending_handle_at;

static CapturePixelShader s_pixel_shaders[MAX_SHADERS];
static int s_pixel_shader_count, s_pixel_sent[MAX_SHADERS];
static uint32_t s_pending_pixel_at;

/* Resources the game has locked, to write into them, and how often. */
static struct { uint32_t resource, count; } s_locks[TABLE];
static uint32_t s_lock_total;

/* What the renderer already holds, so it is sent once. `check` is a checksum of
 * a sample of the bytes, to notice memory reused for something else. Reading
 * the sample is the dearest part of a draw, so each block is looked at again
 * only every so many frames, a few blocks at a time. */
typedef struct {
    uint64_t key;
    uint32_t id, check, frame, passing;
    uint64_t whole;                     /* checksum of a locked one, while it is looked at */
} Held;
static Held s_held[TABLE];
static uint32_t s_held_count;

static struct {
    uint64_t key;
    uint32_t id, check, frame, locks, version;
    uint64_t whole;                     /* checksum of a locked one */
} s_textures[TABLE / 8];
static uint32_t s_texture_count;

static uint32_t s_number;               /* of the frame being recorded */
static uint32_t s_kept_ids, s_passing_ids, s_vertex_kept, s_vertex_passing,
                s_index_kept, s_index_passing;
static uint32_t s_vertex_wanted, s_vertex_before;   /* passing vertices asked for in this frame, and in the last */
static unsigned s_crowded;              /* blocks kept as passing room was out */
/* Draws the renderer never hears of, by reason: each was once left out without a word. */
enum { LOST_ROOM, LOST_PROGRAM, LOST_SHAPE, LOST_KINDS };
static const char *const LOST[LOST_KINDS] = { "for want of room", "with an unknown program", "of a shape not handled" };
static unsigned s_lost[LOST_KINDS];
static uint32_t s_lost_program;         /* the last one that was not known */
static int s_full;                      /* start over at the next frame */
static size_t s_constants_at, s_stages_at;      /* last sent in this frame */
static uint32_t s_constants_id, s_stages_id;

static double s_spent, s_samples[SAMPLES];
static unsigned s_sample_count, s_frames_seen, s_frames_sent, s_resets;

static double now_ms(void)
{
    static double per_tick;
    LARGE_INTEGER t;
    if (!per_tick) {
        LARGE_INTEGER f;
        QueryPerformanceFrequency(&f);
        per_tick = 1000.0 / (double)f.QuadPart;
    }
    QueryPerformanceCounter(&t);
    return (double)t.QuadPart * per_tick;
}

/* ---- records ---------------------------------------------------------- */

static uint8_t *reserve(size_t bytes)
{
    CaptureFrame *f = s_frame;

    /* The spare bytes let the last block be read in whole words. */
    if (f->used + bytes + 16 > f->room) {
        f->room = (f->used + bytes) * 2 + (4u << 20);
        f->data = realloc(f->data, f->room);
        if (!f->data)
            exit(1);
    }
    f->used += bytes;
    return f->data + f->used - bytes;
}

static void record(uint32_t type, const void *head, size_t head_bytes,
                   const void *data, size_t data_bytes)
{
    CaptureRecord r = { type, (uint32_t)(head_bytes + data_bytes) };
    uint8_t *out = reserve(sizeof r + head_bytes + data_bytes);

    memcpy(out, &r, sizeof r);
    memcpy(out + sizeof r, head, head_bytes);
    if (data_bytes)
        memcpy(out + sizeof r + head_bytes, data, data_bytes);
}

/* Sends a block and returns where its data now sits in the frame. */
static size_t send(uint32_t id, uint32_t kind, const void *data, uint32_t bytes)
{
    CaptureBlob head = { id, kind };
    record(CAPTURE_BLOB, &head, sizeof head, data, bytes);
    return s_frame->used - bytes;
}

/* A new id for a block that lasts one frame (passing) or until a reset, with
 * room for it in the renderer. 0 when there is none. */
static uint32_t new_id(uint32_t kind, uint32_t bytes, int passing)
{
    uint32_t round = (bytes + 15) & ~15u;
    uint32_t *used = NULL, room = 0;

    if (kind == BLOB_VERTICES) {
        used = passing ? &s_vertex_passing : &s_vertex_kept;
        room = passing ? VERTEX_PASSING : VERTEX_KEPT;
    } else if (kind == BLOB_INDICES) {
        used = passing ? &s_index_passing : &s_index_kept;
        room = passing ? INDEX_PASSING : INDEX_KEPT;
    }
    if ((used && *used + round > room) || (passing ? s_passing_ids : s_kept_ids) >= BLOB_IDS - 1) {
        if (!passing)
            s_full = 1;
        return 0;
    }
    if (used)
        *used += round;
    return passing ? BLOB_PASSING | ++s_passing_ids : ++s_kept_ids;
}

/* With no passing room left a block takes some of the other: until test 13 its draw was left out, and as what is made
 * anew each frame is mostly drawn last, a map with much in it lost leaves, riders put back on the track and all text. */
static uint32_t send_passing(uint32_t kind, const void *data, uint32_t bytes)
{
    uint32_t id = new_id(kind, bytes, 1);

    if (kind == BLOB_VERTICES)
        s_vertex_wanted += (bytes + 15) & ~15u;
    if (!id) {
        id = new_id(kind, bytes, 0);
        s_crowded += id != 0;
    }
    if (id)
        send(id, kind, data, bytes);
    return id;
}

/* ---- what has been sent ----------------------------------------------- */

static uint32_t mix(uint64_t key)
{
    return (uint32_t)((key * 0x9E3779B97F4A7C15ull) >> 40);
}

/* A checksum with the processor's own instruction, three at a time. */
static uint64_t hash_all(const uint8_t *p, uint32_t bytes)
{
    uint64_t a = 0xFFFFFFFFu, b = 0x9E3779B9u, c = 0x85EBCA6Bu, w[3];
    uint32_t i;

    for (i = 0; i + 24 <= bytes; i += 24) {
        memcpy(w, p + i, 24);
        a = CRC64(a, w[0]);
        b = CRC64(b, w[1]);
        c = CRC64(c, w[2]);
    }
    for (; i < bytes; i++)
        a = CRC8((uint32_t)a, p[i]);
    return (a << 32 | b) ^ (c + bytes) * 0x9E3779B97F4A7C15ull;
}

/* Up to 33 words spread over a block: cheap enough to look at every frame. */
static uint32_t sample(const uint8_t *p, uint32_t bytes)
{
    uint32_t h = 2166136261u, step = (bytes / 32) & ~3u, i, w;

    if (step < 4)
        step = 4;
    for (i = 0; i + 4 <= bytes; i += step) {
        memcpy(&w, p + i, 4);
        h = (h ^ w) * 16777619u;
    }
    if (bytes >= 4) {
        memcpy(&w, p + bytes - 4, 4);
        h = (h ^ w) * 16777619u;
    }
    return h;
}

/* The place for `key`, which must not be 0; NULL when the table is too full. */
static Held *held(uint64_t key)
{
    uint32_t at = mix(key) & (TABLE - 1);

    while (s_held[at].key && s_held[at].key != key)
        at = (at + 1) & (TABLE - 1);
    if (!s_held[at].key) {
        if (s_held_count >= TABLE / 2) {
            s_full = 1;
            return NULL;
        }
        s_held_count++;
        s_held[at].key = key;
    }
    return &s_held[at];
}

static uint32_t locks_of(uint32_t resource, int add)
{
    uint32_t at = mix(resource) & (TABLE - 1), tries;

    for (tries = 0; tries < 64; tries++, at = (at + 1) & (TABLE - 1)) {
        if (s_locks[at].resource == resource)
            break;
        if (!s_locks[at].resource) {
            if (!add)
                return 0;
            s_locks[at].resource = resource;
            break;
        }
    }
    if (tries == 64)
        return 0;
    if (add)
        s_locks[at].count = ++s_lock_total;
    return s_locks[at].count;
}

/* A buffer the game has ever locked: it may write into it at any time, so it is sent every frame. Many it only locked
 * to fill them, and in a map full of objects those took all the passing room. So once a frame wants much of that, each
 * is compared as a whole with the frame before, and one that has not changed is kept like the rest until it does. */
#define CROWDED (VERTEX_PASSING / 4)

static uint32_t locked_id(Held *h, const uint8_t *data, uint32_t bytes)
{
    uint64_t whole;

    if (h->frame == s_number)
        return h->passing;
    if (h->id || s_vertex_before > CROWDED) {
        whole = hash_all(data, bytes) | 1;      /* 0: not looked at yet */
        if (h->whole != whole)
            h->id = 0;
        else if (!h->id && (h->id = new_id(BLOB_VERTICES, bytes, 0)))
            send(h->id, BLOB_VERTICES, data, bytes);
        h->whole = whole;
    } else
        h->whole = 0;
    h->frame = s_number;
    h->passing = h->id ? h->id : send_passing(BLOB_VERTICES, data, bytes);
    return h->passing;
}

/* Model data: once, and again if a sample of it changes; but for what the game locks. */
static uint32_t vertices_id(uint32_t address, uint32_t bytes, uint32_t buffer)
{
    const uint8_t *data = (const uint8_t *)XBOX_PTR(address);
    Held *h = held((uint64_t)bytes << 32 | address);
    uint32_t check;

    if (!h)
        return 0;
    if (locks_of(buffer, 0)) {
        if (h->id && !h->whole)
            h->id = 0, h->frame = s_number - 1;     /* from before it was first locked */
        return locked_id(h, data, bytes);
    }
    if (h->id && (h->frame == s_number || ((s_number + h->id) & 15)))
        return h->id;
    h->frame = s_number;
    check = sample(data, bytes);
    if (!h->id || h->check != check) {
        h->id = new_id(BLOB_VERTICES, bytes, 0);
        h->check = check;
        if (h->id)
            send(h->id, BLOB_VERTICES, data, bytes);
    }
    return h->id;
}

static uint32_t indices_id(const uint16_t *indices, uint32_t count)
{
    uint64_t key = hash_all((const uint8_t *)indices, count * 2) | 1ull << 63;
    Held *h = held(key);

    if (!h)
        return 0;
    if (!h->id || h->check != count) {
        h->id = new_id(BLOB_INDICES, count * 2, 0);
        h->check = count;
        if (h->id)
            send(h->id, BLOB_INDICES, indices, count * 2);
    }
    return h->id;
}

/* The id of a bound texture, sending its pixels when they are new or changed.
 * Video frames change without a word, so they are sent every frame. The game
 * locks some textures every frame and leaves them as they were, so a lock only
 * means that all of the texture is compared. */
static uint32_t find_texture(uint32_t resource, uint32_t palette)
{
    CaptureTexture t = { 0 };
    TextureInfo info;
    const uint8_t *pixels, *colours = NULL;
    uint32_t bytes, at, locks, check;
    uint64_t key, whole;
    int video, locked;

    if (!resource || !MEM32(resource + 4))
        return 0;
    t.data = MEM32(resource + 4);
    t.format_word = MEM32(resource + 12);
    t.size_word = MEM32(resource + 16);
    info = Texture_Describe(t.format_word, t.size_word);
    if (info.format == 0x0B && palette && MEM32(palette + 4))
        colours = (const uint8_t *)XBOX_PTR(CARD_MEMORY(MEM32(palette + 4)));
    key = ((uint64_t)t.data << 32 | t.format_word) * 0x100000001B3ull ^ t.size_word
        ^ (uint64_t)(uintptr_t)colours << 16;
    key |= 1;
    for (at = mix(key) & (TABLE / 8 - 1); s_textures[at].key; at = (at + 1) & (TABLE / 8 - 1))
        if (s_textures[at].key == key)
            break;
    if (s_textures[at].key && s_textures[at].frame == s_number)
        return s_textures[at].id;
    bytes = Texture_Bytes(&info);
    if (!bytes || bytes > (16u << 20))
        return 0;
    if (!s_textures[at].key) {
        if (s_texture_count >= TEXTURE_IDS - 1) {
            s_full = 1;
            return 0;
        }
        s_textures[at].key = key;
        s_textures[at].id = ++s_texture_count;
        s_textures[at].version = 0;
        s_textures[at].locks = 0;
        s_textures[at].whole = 0;
    }
    pixels = (const uint8_t *)XBOX_PTR(CARD_MEMORY(t.data));
    video = info.format == 0x24 || info.format == 0x25;
    locks = locks_of(resource, 0) + (palette ? locks_of(palette, 0) : 0);
    locked = s_textures[at].locks != locks;
    s_textures[at].locks = locks;
    s_textures[at].frame = s_number;
    if (s_textures[at].version && !video && !locked && ((s_number + s_textures[at].id) & 7))
        return s_textures[at].id;
    check = sample(pixels, bytes) ^ (colours ? (uint32_t)hash_all(colours, 1024) : 0);
    whole = locked ? hash_all(pixels, bytes) : s_textures[at].whole;
    if (s_textures[at].version && !video && s_textures[at].check == check
        && s_textures[at].whole == whole)
        return s_textures[at].id;
    s_textures[at].check = check;
    s_textures[at].whole = whole;
    s_textures[at].version++;

    t.id = s_textures[at].id;
    t.version = s_textures[at].version;
    t.pixel_blob = send_passing(BLOB_DATA, pixels, bytes);
    if (colours)
        t.palette_blob = send_passing(BLOB_DATA, colours, 1024);
    record(CAPTURE_TEXTURE, &t, sizeof t, NULL, 0);
    return t.id;
}

/* Draws in a row mostly keep their textures: remember the last of each stage. */
static uint32_t texture_id(int stage)
{
    static struct { uint32_t resource, palette, data, frame, id; } last[4];
    uint32_t resource = s_texture[stage], palette = s_palette[stage];
    uint32_t data = resource ? MEM32(resource + 4) : 0;

    if (!data)
        return 0;
    if (last[stage].frame != s_number || last[stage].resource != resource
        || last[stage].palette != palette || last[stage].data != data) {
        last[stage].resource = resource;
        last[stage].palette = palette;
        last[stage].data = data;
        last[stage].frame = s_number;
        last[stage].id = find_texture(resource, palette);
    }
    return last[stage].id;
}

/* ---- shaders ---------------------------------------------------------- */

static void create_shader(uint32_t declaration, uint32_t program, uint32_t handle_at)
{
    uint32_t words, i;

    if (!program)
        return;
    words = 4 * (MEM32(program) >> 16);         /* header: type, instructions */
    if (!words || words > 544 || s_shader_count == MAX_SHADERS) {
        fprintf(stderr, "[LIVE] a vertex program of %u words is not taken (%d are held): what it draws will be missing\n",
                words, s_shader_count);
        return;
    }
    for (i = 0; i < words; i++)
        s_shaders[s_shader_count].program[i] = MEM32(program + 4 + 4 * i);
    for (i = 0; i < 63 && MEM32(declaration + 4 * i) != 0xFFFFFFFFu; i++)
        s_shaders[s_shader_count].declaration[i] = MEM32(declaration + 4 * i);
    s_shaders[s_shader_count].declaration[i] = 0xFFFFFFFFu;
    s_shaders[s_shader_count].words = words;
    s_shaders[s_shader_count].length = i + 1;
    s_shaders[s_shader_count].sent = 0;
    s_pending_handle_at = handle_at;
}

/* A handle may be reused: the old entry goes. */
static void resolve_shader(void)
{
    uint32_t handle = MEM32(s_pending_handle_at);
    int i;

    s_pending_handle_at = 0;
    for (i = 0; i < s_shader_count; i++)
        if (s_shaders[i].handle == handle) {
            s_shaders[i] = s_shaders[s_shader_count];
            s_shaders[i].handle = handle;
            return;
        }
    s_shaders[s_shader_count++].handle = handle;
}

static void create_pixel_shader(uint32_t definition, uint32_t handle_at)
{
    uint32_t i;

    if (!definition)
        return;
    if (s_pixel_shader_count == MAX_SHADERS) {
        fprintf(stderr, "[LIVE] no room for another pixel program: what it draws will look wrong\n");
        return;
    }
    for (i = 0; i < 60; i++)
        s_pixel_shaders[s_pixel_shader_count].definition[i] = MEM32(definition + 4 * i);
    s_pending_pixel_at = handle_at;
}

static void resolve_pixel_shader(void)
{
    uint32_t handle = MEM32(s_pending_pixel_at);
    int i;

    s_pending_pixel_at = 0;
    for (i = 0; i < s_pixel_shader_count; i++)
        if (s_pixel_shaders[i].handle == handle) {
            memcpy(s_pixel_shaders[i].definition, s_pixel_shaders[s_pixel_shader_count].definition,
                   sizeof s_pixel_shaders[i].definition);
            s_pixel_sent[i] = 0;
            return;
        }
    s_pixel_sent[s_pixel_shader_count] = 0;
    s_pixel_shaders[s_pixel_shader_count++].handle = handle;
}

static int shader_of(uint32_t handle)
{
    int i;
    for (i = 0; i < s_shader_count; i++)
        if (s_shaders[i].handle == handle)
            return i;
    return -1;
}

static void send_shaders(int vertex, uint32_t pixel)
{
    int i;

    if (!s_shaders[vertex].sent) {
        uint32_t data[544 + 64];
        CaptureShader head;
        uint32_t words = s_shaders[vertex].words, length = s_shaders[vertex].length;

        s_shaders[vertex].sent = 1;
        memcpy(data, s_shaders[vertex].program, 4 * words);
        memcpy(data + words, s_shaders[vertex].declaration, 4 * length);
        head.handle = s_shaders[vertex].handle;
        head.program_words = words;
        head.declaration_words = length;
        record(CAPTURE_SHADER, &head, sizeof head, data, 4 * (words + length));
    }
    for (i = 0; i < s_pixel_shader_count; i++)
        if (s_pixel_shaders[i].handle == pixel && !s_pixel_sent[i]) {
            s_pixel_sent[i] = 1;
            record(CAPTURE_PIXEL_SHADER, &s_pixel_shaders[i], sizeof s_pixel_shaders[i], NULL, 0);
        }
}

/* ---- draws ------------------------------------------------------------ */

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

/* Direct3D 11 has no fans or quad lists: they become lists of triangles.
 * `in` is NULL for a draw without indices. Returns how many were written. */
static uint32_t as_triangles(uint16_t *out, const uint16_t *in, uint32_t primitive, uint32_t count)
{
    static const uint32_t corner[6] = { 0, 1, 2, 0, 2, 3 };
    uint32_t n = primitive == 8 ? count / 4 * 6 : count > 2 ? (count - 2) * 3 : 0, k;

    if (n > 65536 * 3)
        return 0;
    for (k = 0; k < n; k++) {
        uint32_t at = primitive == 8 ? k / 6 * 4 + corner[k % 6]
                    : k % 3 == 0 ? 0 : k / 3 + k % 3;
        out[k] = (uint16_t)(in ? in[at] : at);
    }
    return n;
}

/* The camera things are drawn for (000E4EB0 sets it), its rows as columns. The word is 0 while 000FD150 draws a rider close
 * up, on the screen's target, for the card they are shown by, and at no other time. */
#define GAME_VIEW     0x001DE768u
#define GAME_NO_RIDER 0x001CF194u
static float s_view[16];                /* the last sent in this frame, all 0 at its start */

/* Where the camera of each race view of this frame is, taken as the view's sky is drawn: 000E4EB0 sets it together with
 * GAME_VIEW. The game's camera objects (Cameras_Read) have moved on by a step when the frame ends: 1.3 m at 180 mph, by
 * which the ground shook whenever it was placed by them in one picture and by a draw in the next. */
#define GAME_EYE 0x001DE75Cu
static GameCamera s_eyes[GAME_CAMERAS];
static int s_eye_count;

static void note_eye(const CaptureDraw *d)
{
    /* one for each part of the screen; not an address any of the game's camera objects could have */
    CaptureRaceView view;
    uint32_t part = 1u + (d->viewport[0] > 0) + 2u * (d->viewport[1] > 0);
    int i, k;

    if (d->depth_write || d->depth_func != 0x207 || d->vertices < 100 || d->target.width != 640 || d->target.height != 480
        || MEM32(GAME_NO_RIDER) == 0)
        return;
    for (i = 0; i < s_eye_count; i++)
        if (s_eyes[i].object == part)
            return;                     /* the sky comes first */
    if (i == GAME_CAMERAS)
        return;
    for (k = 0; k < 3; k++) {
        float at;
        memcpy(&at, (const void *)XBOX_PTR(GAME_EYE + 4 * k), 4);
        if (!(at > -1e6f && at < 1e6f))
            return;
        s_eyes[i].at[k] = at;
    }
    s_eyes[i].object = part;
    s_eye_count++;
    view.width = d->target.width;
    memcpy(view.viewport, d->viewport, sizeof view.viewport);
    for (k = 0; k < 16; k++)
        memcpy(&view.rows[k], (const void *)XBOX_PTR(GAME_VIEW + (k % 4 * 4 + k / 4) * 4), 4);
    record(CAPTURE_RACE_VIEW, &view, sizeof view, NULL, 0);
}

/* Textures, shader constants and render settings, then the draw itself. */
static void finish_draw(CaptureDraw *d)
{
    uint32_t i;

    {
        float view[16] = { 0 };

        for (i = 0; i < 16 && !MEM32(GAME_NO_RIDER); i++)
            memcpy(&view[i], (const void *)XBOX_PTR(GAME_VIEW + (i % 4 * 4 + i / 4) * 4), 4);
        if (memcmp(view, s_view, sizeof view)) {
            memcpy(s_view, view, sizeof view);
            record(CAPTURE_VIEW, view, sizeof view, NULL, 0);
        }
    }

    for (i = 0; i < 4; i++)
        d->texture[i] = texture_id((int)i);

    /* Most draws in a row share these, so they are sent when they differ. */
    if (!s_constants_id || memcmp(s_frame->data + s_constants_at,
                                  (const void *)XBOX_PTR(LIB_CONSTANTS), CAPTURE_CONSTANTS)) {
        s_constants_id = new_id(BLOB_DATA, CAPTURE_CONSTANTS, 1);
        if (!s_constants_id) {
            s_lost[LOST_ROOM]++;
            return;
        }
        s_constants_at = send(s_constants_id, BLOB_DATA, (const void *)XBOX_PTR(LIB_CONSTANTS),
                              CAPTURE_CONSTANTS);
    }
    if (!s_stages_id || memcmp(s_frame->data + s_stages_at,
                               (const void *)XBOX_PTR(LIB_STAGES), STAGE_BYTES)) {
        s_stages_id = new_id(BLOB_DATA, STAGE_BYTES, 1);
        if (!s_stages_id) {
            s_lost[LOST_ROOM]++;
            return;
        }
        s_stages_at = send(s_stages_id, BLOB_DATA, (const void *)XBOX_PTR(LIB_STAGES), STAGE_BYTES);
    }
    d->constants_blob = s_constants_id;
    d->stage_state_blob = s_stages_id;
    d->alpha_func = MEM32(LIB_ALPHAFUNC);
    d->blend = MEM32(LIB_ALPHABLEND);
    d->alpha_test = MEM32(LIB_ALPHATEST);
    d->alpha_ref = MEM32(LIB_ALPHAREF);
    d->blend_source = MEM32(LIB_SRCBLEND);
    d->blend_dest = MEM32(LIB_DESTBLEND);
    d->depth_write = MEM32(LIB_ZWRITE);
    d->color_write = MEM32(LIB_COLORWRITE);
    d->blend_op = MEM32(LIB_BLENDOP);
    d->fog_enable = MEM32(LIB_FOGENABLE);
    d->fog_mode = MEM32(LIB_FOGMODE);
    d->fog_start = MEM32(LIB_FOGSTART);
    d->fog_end = MEM32(LIB_FOGEND);
    d->fog_density = MEM32(LIB_FOGDENSITY);
    note_eye(d);
    record(CAPTURE_DRAW, d, sizeof *d, NULL, 0);
    s_recorded++;
}


static void draw(int indexed)
{
    static uint16_t rebased[65536], listed[65536 * 3];
    CaptureDraw d = s_current;
    uint32_t primitive = ARG(0), low = 0, high = 0, count, base = 0, mask, i;
    const uint16_t *indices = NULL;
    int shader = shader_of(d.vertex_shader);

    if (shader < 0 || primitive < 5) {
        s_lost[shader < 0 ? LOST_PROGRAM : LOST_SHAPE] += primitive != 0;
        if (shader < 0)
            s_lost_program = d.vertex_shader;
        return;
    }
    if (indexed) {
        const uint16_t *in = (const uint16_t *)XBOX_PTR(ARG(2));
        count = ARG(1);
        if (!count || count > 65536) {
            s_lost[LOST_SHAPE] += count != 0;
            return;
        }
        low = 0xFFFF;
        for (i = 0; i < count; i++) {
            if (in[i] < low)  low = in[i];
            if (in[i] > high) high = in[i];
        }
        for (i = 0; i < count; i++)
            rebased[i] = (uint16_t)(in[i] - low);
        base = MEM32(MEM32(LIB_DEVICE) + 0x1C);
        indices = rebased;
    } else {
        low = ARG(1);
        count = ARG(2);
        if (!count || count > 65536) {
            s_lost[LOST_SHAPE] += count != 0;
            return;
        }
        high = low + count - 1;
    }
    d.vertices = high - low + 1;
    if (primitive == 7 || primitive == 8 || primitive == 10) {
        count = as_triangles(listed, indices, primitive, count);
        indices = listed;
        primitive = 5;
        if (!count)
            return;
    }
    d.primitive = primitive;
    d.count = count;
    d.index_blob = 0;
    send_shaders(shader, d.pixel_shader);
    if (indices && !(d.index_blob = indices_id(indices, count))) {
        s_lost[LOST_ROOM]++;
        return;
    }
    mask = streams_of(s_shaders[shader].declaration);
    for (i = 0; i < CAPTURE_STREAMS; i++) {
        uint32_t stride = MEM32(LIB_STREAMS + 12 * i);
        uint32_t buffer = MEM32(LIB_STREAMS + 12 * i + 8);
        d.stream_blob[i] = d.stream_stride[i] = 0;
        if (!(mask & (1u << i)) || !buffer || !stride)
            continue;
        d.stream_stride[i] = stride;
        d.stream_blob[i] = vertices_id(CARD_MEMORY(MEM32(buffer + 4)) + (base + low) * stride,
                                       d.vertices * stride, buffer);
        if (!d.stream_blob[i]) {
            s_lost[LOST_ROOM]++;
            return;
        }
    }

    finish_draw(&d);
}

/* ---- drawing one corner at a time ------------------------------------- */

/* Between Begin and End the game hands over registers one by one; writing the
 * position (register 0, or -1) completes a corner. The corners become one draw
 * with the current program, under a made-up handle whose declaration reads the
 * registers in use as four numbers each. */
#define CORNERS 1024

static float s_register[16][4];
static uint32_t s_used_registers = 1;   /* ever written, as a bit mask */
static float s_corner[CORNERS][16][4];
static uint32_t s_corners, s_primitive;
static uint32_t s_made[64];             /* made-up handles already sent */
static int s_made_count;

static void corner_data(uint32_t reg, float x, float y, float z, float w)
{
    int emits = reg == 0 || reg == 0xFFFFFFFFu;

    if (emits)
        reg = 0;
    if (reg >= 16)
        return;
    s_register[reg][0] = x;
    s_register[reg][1] = y;
    s_register[reg][2] = z;
    s_register[reg][3] = w;
    s_used_registers |= 1u << reg;
    if (emits && s_primitive && s_corners < CORNERS)
        memcpy(s_corner[s_corners++], s_register, sizeof s_register);
}

static float as_float(uint32_t word)
{
    float f;
    memcpy(&f, &word, 4);
    return f;
}

static uint32_t made_up_shader(int shader)
{
    uint32_t handle = 0x80000000u | (uint32_t)shader << 16 | s_used_registers;
    uint32_t data[544 + 64], words = s_shaders[shader].words, n, reg;
    CaptureShader head;
    int i;

    for (i = 0; i < s_made_count; i++)
        if (s_made[i] == handle)
            return handle;
    if (s_made_count == 64) {
        s_full = 1;                     /* the list begins anew with the next frame */
        s_lost[LOST_ROOM]++;
        return 0;
    }
    s_made[s_made_count++] = handle;
    memcpy(data, s_shaders[shader].program, 4 * words);
    n = words;
    data[n++] = 1u << 29;                               /* stream 0 */
    for (reg = 0; reg < 16; reg++)
        if (s_used_registers & (1u << reg))
            data[n++] = 2u << 29 | 0x42u << 16 | reg;   /* four floats */
    data[n++] = 0xFFFFFFFFu;
    head.handle = handle;
    head.program_words = words;
    head.declaration_words = n - words;
    record(CAPTURE_SHADER, &head, sizeof head, data, 4 * n);
    return handle;
}

static void draw_corners(void)
{
    static float packed[CORNERS * 16 * 4];
    static uint16_t listed[CORNERS * 3];
    CaptureDraw d = s_current;
    uint32_t i, reg, stride = 0, count = s_corners, primitive = s_primitive;
    int shader = shader_of(d.vertex_shader);
    float *out = packed;

    if (shader < 0 || primitive < 5 || count < 3) {
        s_missed_immediate++;
        return;
    }
    for (i = 0; i < count; i++)
        for (reg = 0; reg < 16; reg++)
            if (s_used_registers & (1u << reg)) {
                memcpy(out, s_corner[i][reg], 16);
                out += 4;
            }
    for (reg = 0; reg < 16; reg++)
        if (s_used_registers & (1u << reg))
            stride += 16;

    send_shaders(shader, d.pixel_shader);       /* for the pixel shader */
    d.vertex_shader = made_up_shader(shader);
    if (!d.vertex_shader)
        return;
    d.vertices = count;
    d.index_blob = 0;
    if (primitive == 7 || primitive == 8 || primitive == 10) {
        count = as_triangles(listed, NULL, primitive, count);
        primitive = 5;
        if (!count || !(d.index_blob = indices_id(listed, count))) {
            s_lost[count ? LOST_ROOM : LOST_SHAPE]++;
            return;
        }
    }
    d.primitive = primitive;
    d.count = count;
    memset(d.stream_blob, 0, sizeof d.stream_blob);
    memset(d.stream_stride, 0, sizeof d.stream_stride);
    d.stream_stride[0] = stride;
    d.stream_blob[0] = send_passing(BLOB_VERTICES, packed, d.vertices * stride);
    if (d.stream_blob[0])
        finish_draw(&d);
    else
        s_lost[LOST_ROOM]++;
}

/* ---- frames ----------------------------------------------------------- */

static void forget_everything(void)
{
    int i;

    memset(s_held, 0, sizeof s_held);
    memset(s_textures, 0, sizeof s_textures);
    s_held_count = s_texture_count = 0;
    s_kept_ids = s_vertex_kept = s_index_kept = 0;
    for (i = 0; i < MAX_SHADERS; i++)
        s_shaders[i].sent = s_pixel_sent[i] = 0;
    s_made_count = 0;
    s_full = 0;
}

static void begin_frame(CaptureFrame *frame)
{
    s_frame = frame;
    if (!frame)
        return;
    s_number++;
    s_passing_ids = s_vertex_passing = s_index_passing = 0;
    s_vertex_before = s_vertex_wanted;
    s_vertex_wanted = 0;
    s_constants_id = s_stages_id = 0;
    memset(s_view, 0, sizeof s_view);
    s_eye_count = 0;
}

/* The next time in QPR2_CAPTURE_AT, or 0 when there are none left. */
static unsigned next_time(void)
{
    char *end;
    unsigned long seconds;

    if (!s_times)
        return 0;
    seconds = strtoul(s_times, &end, 10);
    s_times = *end == ',' ? end + 1 : NULL;
    return (unsigned)seconds;
}

static void picture_flag(int on)
{
    const char *flag = getenv("RECOMP_FB_DUMP_FLIPS");

    if (!flag || !strcmp(flag, "1"))
        return;
    if (on) {
        FILE *f = fopen(flag, "wb");
        if (f)
            fclose(f);
        s_dump_left = DUMP_FRAMES;
    } else {
        remove(flag);
    }
}

/* name.qpr2 -> name-020.<extension> */
static void file_name(char *path, size_t room, const char *extension)
{
    const char *dot = strrchr(s_path, '.');
    int stem = dot ? (int)(dot - s_path) : (int)strlen(s_path);

    if (s_time)
        snprintf(path, room, "%.*s-%03u.%s", stem, s_path, s_time, extension);
    else
        snprintf(path, room, "%.*s.%s", stem, s_path, extension);
}

static void write_file(void)
{
    uint32_t magic = CAPTURE_MAGIC;
    char path[512];
    FILE *f;

    file_name(path, sizeof path, "qpr2");
    f = fopen(path, "wb");
    if (f) {
        fwrite(&magic, sizeof magic, 1, f);
        fwrite(s_file_frame.data, 1, s_file_frame.used, f);
        fclose(f);
    }
    fprintf(stderr, "[CAPTURE] %s at %u s: %u draws, %.1f MB; not recorded: %u immediate, "
            "%u by the library\n", f ? "saved" : "could not write", s_time, s_recorded,
            s_file_frame.used / 1048576.0, s_missed_immediate, s_missed_library);
    free(s_file_frame.data);
    memset(&s_file_frame, 0, sizeof s_file_frame);
}

static int compare(const void *a, const void *b)
{
    double d = *(const double *)a - *(const double *)b;
    return d < 0 ? -1 : d > 0;
}

/* What handing frames over costs the game's thread. */
/* The game is about to read how many pixels a visibility test counted. The
 * library keeps 16 bytes a test, 256 tests to a block: a time, the count, and
 * all ones in the last word until the card has answered. With the old renderer
 * not drawing, its count is nothing, so ours goes in its place. */
static unsigned s_asked, s_early;
static double s_theirs, s_ours;

static void test_result(uint32_t test)
{
    uint32_t block = MEM32(MEM32(LIB_DEVICE) + 4 * (test >> 8) + 0x398);
    uint32_t at = block + 16 * (test & 255);
    long ours = Live_Visibility(test);

    if (!block || MEM32(at + 12) == 0xFFFFFFFFu) {
        s_early++;
        return;
    }
    if (ours < 0)
        return;
    s_asked++;
    s_theirs += MEM32(at + 8);
    s_ours += ours;
    if (Live_Alone())
        MEM32(at + 8) = (uint32_t)ours;
}

static void report(void)
{
    static double since;
    double now = now_ms();

    if (!since)
        since = now;
    if (now - since < 5000 || !s_sample_count)
        return;
    qsort(s_samples, s_sample_count, sizeof *s_samples, compare);
    fprintf(stderr, "[LIVE] recorded %u of %u frames; on the game's thread median %.2f ms, "
            "95th %.2f ms, worst %.2f ms; %u starts over, %u immediate not drawn\n",
            s_frames_sent, s_frames_seen, s_samples[s_sample_count / 2],
            s_samples[s_sample_count * 95 / 100], s_samples[s_sample_count - 1],
            s_resets, s_missed_immediate);
    if (s_asked || s_early)
        fprintf(stderr, "[LIVE] visibility tests: %u answers read, %u not ready; pixels on average "
                "%.0f from the old renderer, %.0f from ours\n", s_asked, s_early,
                s_asked ? s_theirs / s_asked : 0, s_asked ? s_ours / s_asked : 0);
    s_asked = s_early = 0;
    s_theirs = s_ours = 0;
    for (int i = 0; i < LOST_KINDS; i++)
        if (s_lost[i])
            fprintf(stderr, "[LIVE] %u draws left out %s (%d programs known, the last not known %08X)\n", s_lost[i], LOST[i],
                    s_shader_count, s_lost_program);
    if (s_crowded)
        fprintf(stderr, "[LIVE] %u blocks of models put elsewhere; %.1f MB of models sent in the last frame\n", s_crowded,
                s_vertex_before / 1048576.0);
    memset(s_lost, 0, sizeof s_lost);
    s_crowded = 0;
    s_sample_count = s_frames_sent = s_frames_seen = s_resets = s_missed_immediate = 0;
    since = now;
}

/* Where the quads were as this frame was drawn, for their shadows. They go with the frame:
 * by the time it is drawn, on another thread, the game has moved them on. */
static void record_quads(void)
{
    QuadPlace quads[GAME_QUADS];
    int count = Scenery_Quads(quads), type = CAPTURE_QUADS;

    if (count <= 0) {                   /* the game's own track: only for the pictures in between */
        type = CAPTURE_RIDERS;
        count = Quads_Read(quads);
    }
    if (count > 0)
        record(type, quads, (size_t)count * sizeof *quads, NULL, 0);
}

/* And the game's cameras, for the same reason: our ground is placed by them (ground_camera.h). */
static void record_cameras(void)
{
    GameCamera cameras[GAME_CAMERAS];
    int count;

    memset(cameras, 0, sizeof cameras);
    count = s_eye_count;
    memcpy(cameras, s_eyes, sizeof cameras);
    if (!count)                         /* no sky: a menu, or a place without one */
        count = Cameras_Read(cameras);
    if (count > 0)
        record(CAPTURE_CAMERAS, cameras, (size_t)count * sizeof *cameras, NULL, 0);
}

/* ---- a frame to look into (F8) ---------------------------------------------
 *
 * For a fault that shows on one map only: all the renderer is told of one frame goes into a file, with its picture, so
 * that it can be drawn again elsewhere (tools\replay_vk.c). The frame starts over, as what was sent before is not in it. */
static volatile LONG s_keep;            /* 1 asked for, 2 it is the frame being filled */
static char s_kept_name[640];

void Capture_KeepFrame(void)
{
    InterlockedCompareExchange(&s_keep, 1, 0);
}

static void describe(void)
{
    uint32_t list = MEM32(0x001D3EA4u), kinds[4] = { 0 }, largest = 0, room = xbox_HeapRoom(&largest);
    size_t at = 0;

    while (at + sizeof(CaptureRecord) <= s_frame->used) {
        const CaptureRecord *r = (const CaptureRecord *)(s_frame->data + at);
        if (r->type == CAPTURE_DRAW) {
            const CaptureDraw *d = (const CaptureDraw *)(r + 1);
            kinds[0]++;
            kinds[1] += d->blend != 0;
            kinds[2] += d->alpha_test != 0;
            kinds[3] += (d->stream_blob[0] & BLOB_PASSING) != 0;
        }
        at += sizeof *r + r->bytes;
    }
    fprintf(stderr, "[FRAME] %u draws: %u blended, %u alpha tested, %u made this frame; %u vertex and %u pixel programs; "
            "%u textures\n", kinds[0], kinds[1], kinds[2], kinds[3], s_shader_count, s_pixel_shader_count, s_texture_count);
    if (list >= 0x10000u && list < 0x03F00000u)
        fprintf(stderr, "[FRAME] the game has %u things to draw, %u of them in view, from number %u on with see-through "
                "parts\n", MEM32(list + 0x18), MEM32(list + 0x28), MEM32(list + 0x2C));
    fprintf(stderr, "[FRAME] the game's memory: %.1f MB free, %.1f in one piece\n", room / 1048576.0, largest / 1048576.0);
}

static void keep_frame(void)
{
    const char *tracks = getenv("QPR2_TRACKS");
    uint32_t magic = CAPTURE_MAGIC;
    time_t now = time(NULL);
    char when[32], path[700];
    FILE *f;

    strftime(when, sizeof when, "%Y%m%d-%H%M%S", localtime(&now));
    snprintf(s_kept_name, sizeof s_kept_name, "%s%sframe-%s", tracks ? tracks : ".", tracks ? "/../../logs/" : "/", when);
    snprintf(path, sizeof path, "%s.qpr2", s_kept_name);
    f = fopen(path, "wb");
    if (f) {
        fwrite(&magic, sizeof magic, 1, f);
        fwrite(s_frame->data, 1, s_frame->used, f);
        fclose(f);
    }
    fprintf(stderr, "[FRAME] %s %s, %.1f MB\n", f ? "saved" : "could not write", path, s_frame->used / 1048576.0);
    describe();
    snprintf(path, sizeof path, "%s.bmp", s_kept_name);
    record(CAPTURE_SHOT, path, strlen(path) + 1, NULL, 0);
    Options_Notice(f ? "FRAME SAVED. NOW PRESS SAVE A REPORT IN THE LAUNCHER." : "THE FRAME COULD NOT BE SAVED.");
}

/* The game has finished a frame. */
static void swap(void)
{
    static DWORD began;
    int due;

    if (!began)
        began = GetTickCount();
    if (s_dump_left && !--s_dump_left)
        picture_flag(0);
    due = !s_done && s_path && (s_time ? GetTickCount() - began >= 1000u * s_time : 0);

    if (s_live) {
        s_frames_seen++;
        if (s_frame) {
            record_quads();
            record_cameras();
            if (due) {
                char path[512];
                file_name(path, sizeof path, "bmp");
                record(CAPTURE_SHOT, path, strlen(path) + 1, NULL, 0);
                picture_flag(1);
                s_time = next_time();
                s_done = !s_time;
            }
            if (s_keep == 2) {
                keep_frame();
                s_keep = 0;
            }
            Live_Submit(s_frame);
            s_frames_sent++;
            if (s_sample_count < SAMPLES)
                s_samples[s_sample_count++] = s_spent;
        }
        s_spent = 0;
        report();
        begin_frame(Live_Acquire());
        if (s_frame && (s_full || s_keep == 1)) {
            forget_everything();
            record(CAPTURE_RESET, "", 0, NULL, 0);
            s_resets++;
            s_keep = s_keep ? 2 : 0;
        }
    } else if (s_frame) {                       /* the file's frame is done */
        record_quads();
        record_cameras();
        write_file();
        s_frame = NULL;
        s_time = next_time();
        s_done = !s_time;
    } else if (!s_done) {
        s_busy = s_draws >= BUSY_DRAWS ? s_busy + 1 : 0;
        if (s_time ? due : s_busy >= BUSY_FRAMES) {
            forget_everything();
            s_recorded = s_missed_immediate = s_missed_library = 0;
            begin_frame(&s_file_frame);
            picture_flag(1);
        }
    }
    s_draws = 0;
}

static void set_target(void)
{
    uint32_t color = ARG(0), depth = ARG(1), surface = color ? color : depth;

    s_current.target.color = color ? MEM32(color + 4) : 0;
    s_current.target.depth = depth ? MEM32(depth + 4) : 0;
    if (surface) {
        uint32_t format = MEM32(surface + 12), size = MEM32(surface + 16);
        if (size) {                                 /* linear */
            s_current.target.width = (size & 0xFFF) + 1;
            s_current.target.height = ((size >> 12) & 0xFFF) + 1;
        } else {                                    /* swizzled: powers of two */
            s_current.target.width = 1u << ((format >> 20) & 15);
            s_current.target.height = 1u << ((format >> 24) & 15);
        }
    }
    s_current.viewport[0] = s_current.viewport[1] = 0;
    s_current.viewport[2] = s_current.target.width;
    s_current.viewport[3] = s_current.target.height;
}

static int operation(const char *function)
{
    static const struct { const char *name; int op; } known[] = {
        { "D3DDevice_CreateVertexShader", OP_CREATE_VS },
        { "D3DDevice_CreatePixelShader", OP_CREATE_PS },
        { "D3DDevice_SetVertexShader", OP_SET_VS },
        { "D3DDevice_SetPixelShader", OP_SET_PS },
        { "D3DDevice_SetTexture", OP_SET_TEXTURE },
        { "D3DDevice_SetPalette", OP_SET_PALETTE },
        { "D3DDevice_SetRenderTarget", OP_SET_TARGET },
        { "D3DDevice_SetViewport", OP_SET_VIEWPORT },
        { "D3DDevice_SetRenderState_ZEnable", OP_Z_ENABLE },
        { "D3DDevice_SetRenderState_FogColor", OP_FOG_COLOR },
        { "D3DDevice_SetRenderState_CullMode", OP_CULL_MODE },
        { "D3DDevice_SetRenderState_Simple", OP_SIMPLE },
        { "D3DVertexBuffer_Lock2", OP_LOCK },
        { "D3DTexture_LockRect", OP_LOCK },
        { "D3DPalette_Lock2", OP_LOCK },
        { "D3DDevice_Begin", OP_BEGIN },
        { "D3DDevice_End", OP_END },
        { "D3DDevice_SetVertexData2f", OP_DATA_2F },
        { "D3DDevice_SetVertexData4f", OP_DATA_4F },
        { "D3DDevice_SetVertexData4ub", OP_DATA_4UB },
        { "D3DDevice_DrawIndexedVertices", OP_DRAW_INDEXED },
        { "D3DDevice_DrawVertices", OP_DRAW },
        { "D3DDevice_Clear", OP_CLEAR },
        { "D3DDevice_Swap", OP_SWAP },
        { "D3DDevice_BeginVisibilityTest", OP_TEST_BEGIN },
        { "D3DDevice_EndVisibilityTest", OP_TEST_END },
        { "D3DDevice_GetVisibilityTestResult", OP_TEST_RESULT },
    };
    int i;

    for (i = 0; i < (int)(sizeof known / sizeof *known); i++)
        if (!strcmp(function, known[i].name))
            return known[i].op;
    return strncmp(function, "D3D", 3) ? OP_NOT_GRAPHICS : OP_OTHER;
}

static void start(void)
{
    s_live = Live_Wanted();
    s_path = getenv("QPR2_CAPTURE");
    if (s_path && !*s_path)
        s_path = NULL;
    s_times = getenv("QPR2_CAPTURE_AT");
    if (s_times && !*s_times)
        s_times = NULL;
    s_time = next_time();
    s_done = !s_path || (s_live && !s_time);
    s_current.target.width = 640;
    s_current.target.height = 480;
    s_current.viewport[2] = 640;
    s_current.viewport[3] = 480;
    s_current.depth_test = 1;
    s_current.depth_func = 0x203;
}

void Capture_Call(int index)
{
    static unsigned char ops[256];
    static int started;
    int op, from_game;
    double begun = 0;

    if (!started) {
        started = 1;
        start();
    }
    if ((!s_live && (!s_path || (s_done && !s_dump_left))) || index >= 256)
        return;
    if (!ops[index])
        ops[index] = (unsigned char)operation(d3d_functions[index].name);
    op = ops[index];
    if (op == OP_NOT_GRAPHICS)
        return;

    if (s_pending_handle_at)
        resolve_shader();
    if (s_pending_pixel_at)
        resolve_pixel_shader();
    if (op == OP_OTHER)
        return;
    from_game = MEM32(g_esp) < GAME_END;
    if (s_live && s_frame)
        begun = now_ms();

    switch (op) {
    case OP_CREATE_VS:
        create_shader(ARG(0), ARG(1), ARG(2));
        break;
    case OP_CREATE_PS:
        create_pixel_shader(ARG(0), ARG(1));
        break;
    case OP_SET_VS:
        s_current.vertex_shader = ARG(0);
        break;
    case OP_SET_PS:
        s_current.pixel_shader = ARG(0);
        break;
    case OP_SET_TEXTURE:
        if (ARG(0) < 4)
            s_texture[ARG(0)] = ARG(1);
        break;
    case OP_SET_PALETTE:
        if (ARG(0) < 4)
            s_palette[ARG(0)] = ARG(1);
        break;
    case OP_SET_TARGET:
        set_target();
        break;
    case OP_SET_VIEWPORT:
        if (ARG(0)) {
            uint32_t viewport = ARG(0), i;
            for (i = 0; i < 4; i++)
                s_current.viewport[i] = MEM32(viewport + 4 * i);
        }
        break;
    case OP_Z_ENABLE:
        s_current.depth_test = ARG(0);
        break;
    case OP_FOG_COLOR:
        s_current.fog_color = ARG(0);
        break;
    case OP_CULL_MODE:
        s_current.cull = ARG(0);
        break;
    case OP_SIMPLE:
        if ((g_ecx & 0x1FFF) == 0x0354)
            s_current.depth_func = g_edx;
        break;
    case OP_LOCK:
        if (ARG(0))
            locks_of(ARG(0), 1);
        break;
    case OP_BEGIN:
        s_primitive = ARG(0);
        s_corners = 0;
        break;
    case OP_END:
        if (s_frame)
            draw_corners();
        s_primitive = 0;
        break;
    case OP_DATA_2F:
        corner_data(ARG(0), as_float(ARG(1)), as_float(ARG(2)), 0, 1);
        break;
    case OP_DATA_4F:
        corner_data(ARG(0), as_float(ARG(1)), as_float(ARG(2)), as_float(ARG(3)), as_float(ARG(4)));
        break;
    case OP_DATA_4UB:
        corner_data(ARG(0), (ARG(1) & 255) / 255.0f, (ARG(2) & 255) / 255.0f,
                    (ARG(3) & 255) / 255.0f, (ARG(4) & 255) / 255.0f);
        break;
    case OP_DRAW_INDEXED:
    case OP_DRAW:
        if (!from_game) {
            if (s_frame)
                s_missed_library++;
            break;
        }
        s_draws++;
        if (s_frame)
            draw(op == OP_DRAW_INDEXED);
        break;
    case OP_CLEAR:
        if (s_frame) {
            CaptureClear c;
            c.target = s_current.target;
            c.flags = ARG(2);
            c.colour = ARG(3);
            memcpy(c.viewport, s_current.viewport, sizeof c.viewport);
            record(CAPTURE_CLEAR, &c, sizeof c, NULL, 0);
        }
        break;
    case OP_TEST_BEGIN:
    case OP_TEST_END:
        if (s_frame) {
            CaptureVisibility v;
            v.begins = op == OP_TEST_BEGIN;
            v.test = v.begins ? 0 : ARG(0);
            record(CAPTURE_VISIBILITY, &v, sizeof v, NULL, 0);
        }
        break;
    case OP_TEST_RESULT:
        if (s_live)
            test_result(ARG(0));
        break;
    case OP_SWAP:
        if (from_game) {
            if (begun)
                s_spent += now_ms() - begun;
            swap();
            return;
        }
        break;
    }
    if (begun)
        s_spent += now_ms() - begun;
}
