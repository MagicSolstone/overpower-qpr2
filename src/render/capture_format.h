/* A recorded frame: written by capture.c in the game, read by tools\replay.c.
 * The file is a header, then records, each starting with a CaptureRecord.
 * It holds game data, so it stays under logs\. */
#ifndef QPR2_CAPTURE_FORMAT_H
#define QPR2_CAPTURE_FORMAT_H

#include <stdint.h>

#define CAPTURE_MAGIC     0x37505251u     /* "QRP7" */
#define CAPTURE_STREAMS   8
#define CAPTURE_CONSTANTS (192 * 16)      /* bytes */

enum { CAPTURE_SHADER = 1, CAPTURE_BLOB, CAPTURE_DRAW, CAPTURE_CLEAR, CAPTURE_TEXTURE,
       CAPTURE_PIXEL_SHADER };

typedef struct {
    uint32_t type, bytes;                 /* bytes of what follows */
} CaptureRecord;

/* CAPTURE_SHADER: this, then the program's words, then the declaration's. */
typedef struct {
    uint32_t handle, program_words, declaration_words;
} CaptureShader;

/* CAPTURE_PIXEL_SHADER: this alone. */
typedef struct {
    uint32_t handle, definition[60];
} CapturePixelShader;

/* CAPTURE_BLOB: this, then the data. Draws refer to blobs by `id`. */
typedef struct {
    uint32_t id, dynamic;                 /* dynamic: the game rewrites it */
} CaptureBlob;

/* CAPTURE_TEXTURE: one texture as the game stores it. Draws refer to it by
 * `id`. The pixels and palette are blobs; `data` is where the game keeps the
 * pixels, which tells when it is a picture drawn earlier in the frame. */
typedef struct {
    uint32_t id, data, format_word, size_word;
    uint32_t pixel_blob, palette_blob;
} CaptureTexture;

typedef struct {
    uint32_t color, depth, width, height; /* data addresses and size */
} CaptureTarget;

typedef struct {
    CaptureTarget target;
    uint32_t viewport[4];                 /* x, y, width, height */
    uint32_t vertex_shader, pixel_shader, texture[4];  /* CaptureTexture ids */
    uint32_t primitive, count;            /* indices, or vertices if not indexed */
    uint32_t vertices;                    /* vertices in the stream blobs */
    uint32_t index_blob;                  /* 0: not indexed; indices start at 0 */
    uint32_t constants_blob;
    uint32_t stream_blob[CAPTURE_STREAMS], stream_stride[CAPTURE_STREAMS];
    uint32_t depth_test, depth_write, depth_func, cull, blend, blend_source, blend_dest;
    uint32_t alpha_test, alpha_func, alpha_ref;
    uint32_t color_write;                 /* bits: B 0, G 8, R 16, A 24 */
    uint32_t blend_op;                    /* add, subtract, ... */
    uint32_t stage_state_blob;            /* 4 stages of 32 words (gfx.h) */
} CaptureDraw;

typedef struct {
    CaptureTarget target;
    uint32_t flags, colour;
} CaptureClear;

#endif
