/* What our renderer is told: written by capture.c in the game, read by
 * renderer.c, either live or from a file by tools\replay.c. A file is a magic
 * number, then records, each starting with a CaptureRecord. It holds game data,
 * so it stays under logs\. */
#ifndef QPR2_CAPTURE_FORMAT_H
#define QPR2_CAPTURE_FORMAT_H

#include <stddef.h>
#include <stdint.h>

#define CAPTURE_MAGIC     0x42505251u     /* "QRPB" */
#define CAPTURE_STREAMS   8
#define CAPTURE_CONSTANTS (192 * 16)      /* bytes */

/* Room the renderer has for model data. The recorder counts what it has sent
 * and starts over (CAPTURE_RESET) before this runs out. "Passing" room holds
 * what is sent again every frame. */
#define VERTEX_PASSING (16u << 20)
#define VERTEX_KEPT    (112u << 20)
#define INDEX_PASSING  (4u << 20)
#define INDEX_KEPT     (16u << 20)
#define BLOB_IDS       65536u
#define TEXTURE_IDS    4096u
#define MAX_SHADERS    1024             /* programs of either kind, those made up for corners included */

enum { CAPTURE_SHADER = 1, CAPTURE_BLOB, CAPTURE_DRAW, CAPTURE_CLEAR, CAPTURE_TEXTURE,
       CAPTURE_PIXEL_SHADER,
       CAPTURE_RESET,                     /* forget every blob and texture */
       CAPTURE_SHOT,                      /* save this frame: a file path */
       CAPTURE_VISIBILITY,                /* a visibility test starts or ends */
       CAPTURE_QUADS,                     /* QuadPlace[] (cameras.h): where the quads were in this
                                             frame, at its end; only on ground of our own */
       CAPTURE_RIDERS,                    /* the same on the game's own tracks, for smooth.c alone */
       CAPTURE_VIEW,                      /* 16 floats, four rows as in constants 96 to 99: the draws that follow
                                             make a picture of one rider, seen by this camera. All 0: no more. */
       CAPTURE_CAMERAS,                   /* GameCamera[] (cameras.h): where the game's cameras were in this frame,
                                             at its end */
       CAPTURE_RACE_VIEW };               /* CaptureRaceView: what the race is seen by in a part of the screen,
                                             before the first draw of its sky */

typedef struct {
    uint32_t width, viewport[4];          /* as of the draws in it */
    float rows[16];                       /* as in constants 96 to 99 of what stands still on the track */
} CaptureRaceView;

typedef struct {
    uint32_t type, bytes;                 /* bytes of what follows */
} CaptureRecord;

/* One frame's records, being built. */
typedef struct {
    uint8_t *data;
    size_t used, room;
} CaptureFrame;

/* CAPTURE_SHADER: this, then the program's words, then the declaration's. */
typedef struct {
    uint32_t handle, program_words, declaration_words;
} CaptureShader;

/* CAPTURE_VISIBILITY: the draws between a start and its end are one test, in
 * which the game counts the pixels that reach the screen. */
#define CAPTURE_TESTS 4096                /* test numbers the game may use */
typedef struct {
    uint32_t begins, test;                /* the number is given at the end */
} CaptureVisibility;

/* CAPTURE_PIXEL_SHADER: this alone. */
typedef struct {
    uint32_t handle, definition[60];
} CapturePixelShader;

/* CAPTURE_BLOB: this, then the data. Draws refer to blobs by `id`. An id with
 * BLOB_PASSING set lasts for this frame only; the others last until a reset. */
#define BLOB_PASSING 0x80000000u
enum { BLOB_VERTICES = 1, BLOB_INDICES, BLOB_DATA };  /* data: read by us */
typedef struct {
    uint32_t id, kind;
} CaptureBlob;

/* CAPTURE_TEXTURE: one texture as the game stores it. Draws refer to it by
 * `id`. The pixels and palette are blobs; `data` is where the game keeps the
 * pixels, which tells when it is a picture drawn earlier. The same id sent
 * with another `version` has new contents. */
typedef struct {
    uint32_t id, version, data, format_word, size_word;
    uint32_t pixel_blob, palette_blob;
} CaptureTexture;

typedef struct {
    uint32_t color, depth, width, height; /* data addresses and size */
} CaptureTarget;

typedef struct {
    CaptureTarget target;
    uint32_t viewport[4];                 /* x, y, width, height */
    uint32_t vertex_shader, pixel_shader, texture[4];  /* CaptureTexture ids */
    uint32_t primitive, count;            /* indices, or vertices if not indexed;
                                             5 triangles, 6 strip */
    uint32_t vertices;                    /* vertices in the stream blobs */
    uint32_t index_blob;                  /* 0: not indexed; indices start at 0 */
    uint32_t constants_blob;
    uint32_t stream_blob[CAPTURE_STREAMS], stream_stride[CAPTURE_STREAMS];
    uint32_t depth_test, depth_write, depth_func, cull, blend, blend_source, blend_dest;
    uint32_t alpha_test, alpha_func, alpha_ref;
    uint32_t color_write;                 /* bits: B 0, G 8, R 16, A 24 */
    uint32_t blend_op;                    /* add, subtract, ... */
    uint32_t fog_enable, fog_mode;        /* 0 none, 1 exp, 2 exp2, 3 linear */
    uint32_t fog_start, fog_end, fog_density;   /* floats */
    uint32_t fog_color;                   /* ARGB */
    uint32_t stage_state_blob;            /* 4 stages of 32 words (gfx.h) */
} CaptureDraw;

/* Whether a CAPTURE_VIEW begins such a picture. The game draws a rider so to show them on a flat card, on the screen's own
 * target and close up, clears it afterwards and starts on the frame (docs\scene-drawing.md). */
#define CAPTURE_IS_SEEN(rows) ((rows)[12] * (rows)[12] + (rows)[13] * (rows)[13] + (rows)[14] * (rows)[14] > 0.5f)

typedef struct {
    CaptureTarget target;
    uint32_t flags, colour;
    uint32_t viewport[4];                 /* a clear stays inside it; older
                                             recordings end before this */
} CaptureClear;

#endif
