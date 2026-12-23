/* Draws are paired with those of the frame before by what they draw (shaders,
 * textures, model data) and by where they are. Then what places them is blended,
 * and the positions in vertex data the game rebuilds every frame.
 *
 * What places a draw is one matrix: the camera's times the model's own place on the
 * track. The camera is found first: the matrix many draws share, that of the ground
 * and scenery. Dividing it out leaves where the model is and which way it is turned.
 * Those, and the camera's own place and turn, are blended separately (motion.h),
 * as if the game had drawn a frame at that moment.
 *
 * Many things look alike (every quad has the same four tyres, a metre apart, and at
 * speed they go further than that in a frame), so a draw is not paired with the
 * nearest alike one but with the one that would be here had it kept its speed.
 *
 * Nothing is guessed forward, so the picture is up to one game frame late. */
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "cameras.h"
#include "motion.h"
#include "smooth.h"

#define MOVE_REGISTER 96        /* four rows place a model on the screen */
#define MOST_DRAWS    16384
#define BUCKETS       4096      /* a power of two */
#define MOST_VIEWS    32
#define CAMERA_SHARED 30        /* draws that must share it to be the camera */
#define STEP          2.5f      /* metres anything goes in a frame, at most (a quad boosting goes over 1 m) */
#define MOST_PUFFS    8192      /* of smoke, dust and the like in a frame */
#define ALWAYS        0x207     /* the depth test that lets everything through */
#define AT_THE_EYE    3.0f      /* metres: the game hangs the sun's cards this close before the camera */

#define IDENTITY (17 + 2)       /* words: see identity() */

typedef struct {
    const CaptureDraw *d;
    uint32_t hash, words[IDENTITY];
    int next;                   /* in the same bucket */
    int view;                   /* the camera of its pass, -1: none */
    int tracked;                /* `at` is its middle on the track; it may move */
    float at[3], step[3];       /* `step`: how far it went in the last frame, if `stepped` */
    int stepped;
    Turn turn;                  /* and how far it turned, if `turned` */
    int turned;
    float off;                  /* how well it fits its partner, less is better (keep_together) */
    int flat;                   /* its points are on the screen already: no camera moves it */
    int whole_picture;          /* part of the picture of a rider that is shown on a card */
} Seen;

typedef struct {
    uint32_t viewport[4], width;
    float rows[16];             /* the camera: ground and scenery use it */
    float solve[9];             /* from a model's place on screen to the track */
    Lens lens;                  /* the camera's place, turn and field of view */
    int has_lens;
} View;

typedef struct {
    CaptureFrame copy;
    uint32_t at[BLOB_IDS];          /* where each per-frame blob's data is */
    uint32_t size[BLOB_IDS];        /* 0: none */
    Seen draws[MOST_DRAWS];
    int count, first[BUCKETS], last[BUCKETS];
    int reset;
    View views[MOST_VIEWS];
    int view_count;
    uint32_t quads_at;                  /* where the quads' places are */
    int quad_count;
    uint32_t cameras_at;                /* where the game's cameras' places are */
    int camera_count;
    uint32_t riders_at;                 /* the same on any track, also where the game draws the shadows */
    int rider_count;
    uint32_t race_at[GAME_CAMERAS];     /* where each CaptureRaceView is */
    int race_count;
    int puffs_from[MOST_DRAWS];         /* 1 + where the steps of its puffs are, 0: none (follow_puffs) */
    float puff_step[MOST_PUFFS][4];     /* how far each went in the last frame, and whether that is known */
    int puff_count;
} Held;

enum { WHOLE, SPINNING };       /* how a constants blob without a camera is blended */
#define NOT_PAIRED 0xFFFFFFFFu  /* `from`: only the camera is blended */

/* What is done with the four rows that place a draw. AS_NUMBERS: there is no camera to
 * divide out (menus, small pictures). THE_CAMERA: it stands still on the track. MOVES: the
 * model goes from `was` to `now`. STAYS: it could not be paired, so it stays where the game
 * put it, but is seen from the camera of the moment; left alone, it would move
 * against the smoothly moving ground sixty times a second. */
enum { AS_NUMBERS, THE_CAMERA, MOVES, STAYS };
typedef struct { uint32_t at, from, how; int place, view, draw, own_shape; Pose was, now; Turn turn; } Constants;
typedef struct { uint32_t at, from, vertices, stride; } Positions;
/* A see-through decal (a shadow on the ground) whose number of vertices changed since the last frame, so there is
 * nothing to blend it with: it is moved by how far its middle went. */
typedef struct { uint32_t at, vertices, stride; float delta[3]; } Shifts;
/* One puff of smoke: four corners. `from` NOT_PAIRED: it is new, and grows. */
typedef struct { uint32_t at, from; } Puff;
/* A net over the whole screen that shows the screen again, each point pulled a little aside (warp_the_screen). */
typedef struct { uint32_t at, from, vertices, stride; float now[2], was[2]; } Warp;     /* the means of both pulls */

/* A quad's shadow is a picture of it, 256 x 256, laid on the track by two rows of numbers (across and down the picture)
 * as the ground under it is drawn again, for up to four quads at once. Which of the four a quad is changes as they near
 * and part, so each shadow's rows are found by its picture. */
#define SHADOW_ROWS 122
#define SHADOWS     64
typedef struct { uint32_t picture; const float *rows; } Laid;
#define SHADOW_STRENGTHS 130    /* how dark each of the four is, and the ground they lie on */
typedef struct { uint32_t at; const float *was; } Relaid;       /* eight numbers of the picture being made, and what they were */

static Held s_held[2];
static uint32_t s_texture_data[TEXTURE_IDS];   /* where the game keeps each texture's pixels */
static uint32_t s_shadow_pictures[SHADOWS];      /* where it keeps the pictures of quads */
static int s_shadow_picture_count, s_relaid_count;
static Relaid s_relaid[MOST_DRAWS];
static int s_now = -1, s_first;
static CaptureFrame s_picture;
static Constants s_constants[MOST_DRAWS];
static Positions s_positions[MOST_DRAWS];
static Shifts s_shifts[256];
static Puff s_puffs[MOST_PUFFS];
static int s_puff_count;
static Warp s_warps[16];
static int s_warp_count;
static int s_constants_count, s_positions_count, s_shift_count;
static int s_old_view[MOST_VIEWS];       /* the same view a frame before, -1: none, or it jumped */
static double s_camera[MOST_VIEWS][16]; /* of the picture being made */
/* A quad the game has told us about, from the frame before to this one: what is on it goes the same way. That is known
 * even when its parts cannot be told apart, or are drawn quite differently from one frame to the next: a lamp or another rider's
 * flame near by, or another level of detail, changes the shaders or the shapes of a whole quad and its rider at once. */
#define ON_A_QUAD 1.8f          /* metres from its middle */
typedef struct { float at[3], step[3]; double move[12]; uint32_t picture; } Ride;
static Ride s_rides[GAME_QUADS];
static int s_ride_count;
static int s_loose[MOST_DRAWS];         /* a draw of the frame before of the same shape, drawn another way; -1: none */
static int s_ride_of[MOST_DRAWS];       /* the quad a draw without any partner is on; -1: none */
static float s_laid_was[MOST_DRAWS][8];

static int s_blending;                  /* the last two frames go together */

static int room_for(CaptureFrame *f, size_t bytes)
{
    uint8_t *data;

    if (bytes <= f->room)
        return 1;
    data = realloc(f->data, bytes + bytes / 2);
    if (!data)
        return 0;
    f->data = data;
    f->room = bytes + bytes / 2;
    return 1;
}

static uint32_t stable(uint32_t id)     /* per-frame ids differ every time */
{
    return id & BLOB_PASSING ? 1 : id;
}

/* What must be equal for two draws to be the same thing. */
static void identity(const CaptureDraw *d, uint32_t *out)
{
    int i, n = 0;

    out[n++] = d->target.width;
    out[n++] = d->target.height;
    for (i = 0; i < 4; i++) {
        out[n++] = d->viewport[i];
        out[n++] = d->texture[i];
    }
    out[n++] = d->vertex_shader;
    out[n++] = d->pixel_shader;
    out[n++] = d->primitive;
    out[n++] = d->count;
    out[n++] = d->vertices;
    out[n++] = stable(d->index_blob);
    out[n++] = d->blend;
    /* A model is known by these. The game rewrites some later streams every
     * few frames, which gives them new ids. */
    for (i = 0; i < 2; i++)
        out[n++] = stable(d->stream_blob[i]);
}

/* Where the data of a per-frame blob is in `held`'s copy; 0 if not there. */
static uint32_t data_of(const Held *held, uint32_t id, uint32_t bytes)
{
    uint32_t n = id & ~BLOB_PASSING;

    if (!(id & BLOB_PASSING) || n >= BLOB_IDS || held->size[n] < bytes)
        return 0;
    return held->at[n];
}

static void find_cameras(Held *held);
static void locate(Held *held);

static int is_quad_picture(const CaptureDraw *d)
{
    return d->target.width == 256 && d->target.height == 256 && d->viewport[0] == 1 && d->viewport[1] == 1
           && d->viewport[2] == 254 && d->viewport[3] == 254;
}

static void note_quad_picture(uint32_t data)
{
    int i;

    for (i = 0; i < s_shadow_picture_count; i++)
        if (s_shadow_pictures[i] == data)
            return;
    if (s_shadow_picture_count < SHADOWS)
        s_shadow_pictures[s_shadow_picture_count++] = data;
}

/* The quad's picture a draw lays down in place `k`, 0 if it does not. */
static uint32_t laid_picture(const CaptureDraw *d, int k)
{
    uint32_t data = d->texture[k] && d->texture[k] < TEXTURE_IDS ? s_texture_data[d->texture[k]] : 0;
    int i;

    for (i = 0; data && i < s_shadow_picture_count; i++)
        if (s_shadow_pictures[i] == data)
            return data;
    return 0;
}

/* The game's vertex programs, by handle: whether they place their points with the four rows, as all that is on the
 * track does. The others (the display, what goes over the whole screen) take points that are on the screen already, and
 * the rows are then whatever the draw before left there. */
static struct { uint32_t handle; int places; } s_programs[1024];
static int s_program_count;

static void note_program(const CaptureShader *r)
{
    const uint32_t *ins = (const uint32_t *)(r + 1);
    uint32_t i, first = 0, last = 0;
    int at;

    for (i = 0; i + 4 <= r->program_words; i += 4) {
        uint32_t constant = ins[i + 1] >> 13 & 255;     /* as vsh_hlsl.c reads them */
        int reads = (ins[i + 2] >> 26 & 3) == 3 || (ins[i + 2] >> 11 & 3) == 3 || (ins[i + 3] >> 28 & 3) == 3;

        first |= reads && constant == MOVE_REGISTER;
        last |= reads && constant == MOVE_REGISTER + 3;
    }
    for (at = 0; at < s_program_count && s_programs[at].handle != r->handle; at++)
        ;
    if (at == s_program_count && s_program_count < (int)(sizeof s_programs / sizeof *s_programs))
        s_program_count++;
    if (at < s_program_count) {
        s_programs[at].handle = r->handle;
        s_programs[at].places = first && last;
    }
}

static int on_the_screen(uint32_t shader)
{
    static int last;
    int i;

    if (last < s_program_count && s_programs[last].handle == shader)
        return !s_programs[last].places;
    for (i = 0; i < s_program_count; i++)
        if (s_programs[i].handle == shader) {
            last = i;
            return !s_programs[i].places;
        }
    return 0;                           /* not known: taken to be on the track */
}

/* The nets that shake the screen in a boost: see warp_the_screen. */
#define SCREEN_STRIDE 0x34      /* the game's vertex: a place, ..., and at 1C the place in the picture */
#define SCREEN_UV     0x1C
#define MOST_PULL     0.03f

static int pulls(const uint8_t *points, uint32_t vertices, uint32_t stride, float mean[2])
{
    double sum[2] = { 0, 0 };
    uint32_t v;
    int k;

    for (v = 0; v < vertices; v++) {
        const float *p = (const float *)(points + v * stride), *uv = (const float *)(points + v * stride + SCREEN_UV);

        for (k = 0; k < 2; k++) {
            float pull = uv[k] - (k ? 0.5f - 0.5f * p[1] : 0.5f + 0.5f * p[0]);

            if (!(fabsf(pull) < MOST_PULL))
                return 0;
            sum[k] += pull;
        }
    }
    for (k = 0; k < 2; k++)
        mean[k] = (float)(sum[k] / vertices);
    return 1;
}

static uint32_t data_of(const Held *held, uint32_t id, uint32_t bytes);
static const float *rows_of(const Held *held, const CaptureDraw *d);

/* Whether a draw is such a net. Known by its points, whatever its program is. */
static int is_a_net(const Held *held, const CaptureDraw *d)
{
    uint32_t at, bytes = d->vertices * d->stream_stride[0];
    float mean[2];

    return d->stream_stride[0] == SCREEN_STRIDE && d->vertices >= 16 && d->blend && !d->depth_write
           && (at = data_of(held, d->stream_blob[0], bytes)) && pulls(held->copy.data + at, d->vertices, SCREEN_STRIDE, mean);
}

/* Whether a draw is placed on the screen by a matrix without perspective: the display, and the sheet laid over it all in
 * a boost. That has a depth like things of the track, so it was taken for one near a quad, and slid with it. */
static int is_flat(const Held *held, const CaptureDraw *d)
{
    const float *rows = d->target.width == 640 && d->target.height == 480 ? rows_of(held, d) : NULL;

    return rows && rows[12] * rows[12] + rows[13] * rows[13] + rows[14] * rows[14] < 1e-6f && rows[15] != 0;
}

static void read_frame(Held *held)
{
    const CaptureFrame *f = &held->copy;
    size_t at = 0;
    int i, seen = 0;                    /* the picture being drawn is one a rider is shown by */

    held->count = 0;
    held->reset = 0;
    held->quad_count = held->rider_count = held->camera_count = held->race_count = 0;
    memset(held->size, 0, sizeof held->size);
    for (i = 0; i < BUCKETS; i++)
        held->first[i] = held->last[i] = -1;
    while (at + sizeof(CaptureRecord) <= f->used) {
        const CaptureRecord *r = (const CaptureRecord *)(f->data + at);
        const uint8_t *body = f->data + at + sizeof *r;

        if (r->type == CAPTURE_RESET) {
            held->reset = 1;
            memset(s_texture_data, 0, sizeof s_texture_data);
            s_shadow_picture_count = 0;
        } else if (r->type == CAPTURE_SHADER) {
            note_program((const CaptureShader *)body);
        } else if (r->type == CAPTURE_VIEW) {
            const float *rows = (const float *)body;
            seen = CAPTURE_IS_SEEN(rows);
        } else if (r->type == CAPTURE_TEXTURE) {
            const CaptureTexture *t = (const CaptureTexture *)body;
            if (t->id < TEXTURE_IDS)
                s_texture_data[t->id] = t->data;
        } else if ((r->type == CAPTURE_QUADS || r->type == CAPTURE_RIDERS) && r->bytes / sizeof(QuadPlace) <= GAME_QUADS) {
            held->riders_at = (uint32_t)(body - f->data);
            held->rider_count = (int)(r->bytes / sizeof(QuadPlace));
            if (r->type == CAPTURE_QUADS) {
                held->quads_at = held->riders_at;
                held->quad_count = held->rider_count;
            }
        } else if (r->type == CAPTURE_CAMERAS && r->bytes / sizeof(GameCamera) <= GAME_CAMERAS) {
            held->cameras_at = (uint32_t)(body - f->data);
            held->camera_count = (int)(r->bytes / sizeof(GameCamera));
        } else if (r->type == CAPTURE_RACE_VIEW && r->bytes >= sizeof(CaptureRaceView) && held->race_count < GAME_CAMERAS) {
            held->race_at[held->race_count++] = (uint32_t)(body - f->data);
        } else if (r->type == CAPTURE_BLOB) {
            const CaptureBlob *b = (const CaptureBlob *)body;
            uint32_t n = b->id & ~BLOB_PASSING;
            if (b->id & BLOB_PASSING && n < BLOB_IDS) {
                held->at[n] = (uint32_t)(body + sizeof *b - f->data);
                held->size[n] = r->bytes - sizeof *b;
            }
        } else if (r->type == CAPTURE_DRAW && held->count < MOST_DRAWS) {
            Seen *s = &held->draws[held->count];
            uint32_t *words = s->words, hash = 2166136261u, bucket;

            s->d = (const CaptureDraw *)body;
            s->flat = on_the_screen(s->d->vertex_shader) || is_a_net(held, s->d) || is_flat(held, s->d);
            s->whole_picture = seen;
            if (is_quad_picture(s->d))
                note_quad_picture(s->d->target.color);
            identity(s->d, words);
            for (i = 0; i < IDENTITY; i++)
                hash = (hash ^ words[i]) * 16777619u;
            s->hash = hash ^= (uint32_t)seen;   /* never the partner of the rider's own parts */
            s->next = -1;
            bucket = hash & (BUCKETS - 1);
            if (held->first[bucket] < 0)
                held->first[bucket] = held->count;
            else
                held->draws[held->last[bucket]].next = held->count;
            held->last[bucket] = held->count++;
        }
        at += sizeof *r + r->bytes;
    }
    find_cameras(held);
    locate(held);
}

static const float *rows_of(const Held *held, const CaptureDraw *d)
{
    uint32_t at = data_of(held, d->constants_blob, CAPTURE_CONSTANTS);
    return at ? (const float *)(held->copy.data + at) + MOVE_REGISTER * 4 : NULL;
}

static int same_view(const View *v, const CaptureDraw *d)
{
    return v->width == d->target.width && !memcmp(v->viewport, d->viewport, sizeof v->viewport);
}

static const View *view_of(const Held *held, const Seen *s)
{
    return s->view < 0 ? NULL : &held->views[s->view];
}

/* Depth is left out: some passes use another range. */
static int make_solve(View *v)
{
    const float *r = v->rows;
    float a = r[0], b = r[1], c = r[2], d = r[4], e = r[5], f = r[6], g = r[12], h = r[13], i = r[14];
    float det = a * (e * i - f * h) - b * (d * i - f * g) + c * (d * h - e * g);
    float *o = v->solve;

    if (fabsf(det) < 1e-9f || fabsf(g * g + h * h + i * i - 1.0f) > 0.05f)
        return 0;               /* not a camera looking somewhere */
    o[0] = (e * i - f * h) / det;
    o[1] = (c * h - b * i) / det;
    o[2] = (b * f - c * e) / det;
    o[3] = (f * g - d * i) / det;
    o[4] = (a * i - c * g) / det;
    o[5] = (c * d - a * f) / det;
    o[6] = (d * h - e * g) / det;
    o[7] = (b * g - a * h) / det;
    o[8] = (a * e - b * d) / det;
    return 1;
}

static void find_cameras(Held *held)
{
    static struct { const float *rows; const CaptureDraw *d; int count; } slot[BUCKETS];
    int i, k, told;

    memset(slot, 0, sizeof slot);
    held->view_count = 0;
    for (i = 0; i < held->count; i++) {
        const CaptureDraw *d = held->draws[i].d;
        const float *rows = rows_of(held, d);
        uint32_t hash = 2166136261u, at, tries;

        if (!rows || held->draws[i].flat || held->draws[i].whole_picture)
            continue;
        for (k = 0; k < 16; k++)
            hash = (hash ^ ((const uint32_t *)rows)[k]) * 16777619u;
        hash ^= d->viewport[1] * 31 + d->viewport[0] + d->target.width * 131;
        for (tries = 0; tries < 8; tries++) {
            at = (hash + tries) & (BUCKETS - 1);
            if (!slot[at].rows) {
                slot[at].rows = rows;
                slot[at].d = d;
            }
            if (!memcmp(slot[at].rows, rows, 64) && slot[at].d->target.width == d->target.width &&
                !memcmp(slot[at].d->viewport, d->viewport, sizeof d->viewport)) {
                slot[at].count++;
                break;
            }
        }
    }
    /* Of the race the game tells it. Without that, on a large map of ours, whose ground is not among the draws, a quad that
     * filled the view was taken for the camera: ground, sky and sun were then moved as if they hung on that quad. */
    for (i = 0; i < held->race_count; i++) {
        const CaptureRaceView *race = (const CaptureRaceView *)(held->copy.data + held->race_at[i]);
        View *v = &held->views[held->view_count];

        memcpy(v->viewport, race->viewport, sizeof v->viewport);
        v->width = race->width;
        memcpy(v->rows, race->rows, sizeof v->rows);
        v->has_lens = Lens_Of(v->rows, &v->lens);
        if (v->has_lens && make_solve(v))
            held->view_count++;
    }
    told = held->view_count;
    for (i = 0; i < BUCKETS && held->view_count < MOST_VIEWS; i++) {
        View *v = &held->views[held->view_count];

        if (slot[i].count < CAMERA_SHARED)
            continue;
        for (k = 0; k < told && !same_view(&held->views[k], slot[i].d); k++)
            ;
        if (k < told)
            continue;
        /* A rider or a quad is drawn in many parts that share one matrix too, and looks like a camera. The
         * camera of a picture is the one most draws share: a lesser matrix in the same picture is not one.
         * (Riders in view made the frame seem to have three cameras, and the sky took the wrong one.) */
        {
            int j, lesser = 0;

            for (j = 0; j < BUCKETS && !lesser; j++)
                if (j != i && slot[j].count > slot[i].count && slot[j].rows &&
                    slot[j].d->target.width == slot[i].d->target.width &&
                    !memcmp(slot[j].d->viewport, slot[i].d->viewport, sizeof slot[i].d->viewport))
                    lesser = 1;
            if (lesser)
                continue;
        }
        memcpy(v->viewport, slot[i].d->viewport, sizeof v->viewport);
        v->width = slot[i].d->target.width;
        memcpy(v->rows, slot[i].rows, sizeof v->rows);
        v->has_lens = Lens_Of(v->rows, &v->lens);
        if (make_solve(v))
            held->view_count++;
    }
    /* Passes are runs of draws: each has the camera last used in its view, or,
     * before the first, the one used next. */
    for (i = 0; i < held->count; i++) {
        Seen *s = &held->draws[i];
        const float *rows = rows_of(held, s->d);

        s->view = -1;
        for (k = 0; rows && k < held->view_count; k++)
            if (same_view(&held->views[k], s->d) && !memcmp(held->views[k].rows, rows, 64))
                s->view = k;
    }
    for (k = 0; k < 2; k++) {
        int last[MOST_VIEWS], j;

        for (j = 0; j < MOST_VIEWS; j++)
            last[j] = -1;
        for (i = 0; i < held->count; i++) {
            Seen *s = &held->draws[k ? held->count - 1 - i : i];

            for (j = 0; j < held->view_count && !same_view(&held->views[j], s->d); j++)
                ;                       /* the first entry of this view */
            if (j == held->view_count || s->whole_picture)
                continue;
            if (s->view >= 0)
                last[j] = s->view;
            else
                s->view = last[j];
        }
    }
}

/* The camera of the frame before that `mine` is: the nearest in the same view. */
static const View *old_view(const Held *before, const View *mine)
{
    const View *best = NULL;
    float nearest = 0;
    int i, k;

    for (i = 0; mine && i < before->view_count; i++) {
        const View *v = &before->views[i];
        float far = 0;

        if (v->width != mine->width || memcmp(v->viewport, mine->viewport, sizeof v->viewport))
            continue;
        for (k = 0; k < 16; k++)
            far += fabsf(v->rows[k] - mine->rows[k]) / (1.0f + fabsf(mine->rows[k]));
        if (!best || far < nearest) {
            best = v;
            nearest = far;
        }
    }
    return best;
}

/* Where on the track a model's own middle is. */
static void place(const View *v, const float *rows, float *out)
{
    float x = rows[3] - v->rows[3], y = rows[7] - v->rows[7], w = rows[15] - v->rows[15];
    int i;

    for (i = 0; i < 3; i++)
        out[i] = v->solve[i * 3] * x + v->solve[i * 3 + 1] * y + v->solve[i * 3 + 2] * w;
}

/* 0 if it jumped (a new view, or put back on the track): show it where it is.
 * 1 and *how otherwise. */
static int judge(const float *now, const float *before, uint32_t *how)    /* placing rows */
{
    int row;

    *how = WHOLE;
    for (row = 0; row < 4; row++) {
        const float *n = now + row * 4, *b = before + row * 4;
        float turned = 0, turn = 0, moved = fabsf(n[3] - b[3]), size;
        int i;

        for (i = 0; i < 3; i++) {
            turned += (n[i] - b[i]) * (n[i] - b[i]);
            turn += n[i] * n[i];
        }
        size = sqrtf(turn + n[3] * n[3]);
        if (moved > 0.25f * size + 30.0f)
            return 0;
        /* A spinning wheel turns too far in a frame to blend straight, which
         * would shrink it. Only its position is blended. */
        if (turned > 0.09f * turn)
            *how = SPINNING;
    }
    return 1;
}

/* The draw of the frame before that `now` is, or -1. `nth` counts the alike
 * draws ahead of it. With a camera, it must have been within a step of here;
 * the one at the same place in line is taken first. Without (menus, small
 * pictures), the place in line is all there is. */
static int s_reason;     /* why the last partner() found none: 1 nothing alike before, 2 all too far */

static int partner(const Held *before, const Held *held, const Seen *now, int nth)
{
    const uint32_t *words = now->words, *theirs;
    const View *mine = view_of(held, now), *old = old_view(before, mine);
    const float *rows = rows_of(held, now->d);
    float here[3], there[3], nearest = STEP * STEP;
    int i, k, line = 0, best = -1;

    int candidates = 0, only = -1, same_number = -1;
    float same_far = 0;

    s_reason = 0;
    if (!rows)
        return -1;
    if (mine && old)
        place(mine, rows, here);
    for (i = before->first[now->hash & (BUCKETS - 1)]; i >= 0; i = before->draws[i].next) {
        const float *other;
        float far = 0;

        if (before->draws[i].hash != now->hash)
            continue;
        if (memcmp(words, before->draws[i].words, sizeof now->words))
            continue;
        other = rows_of(before, before->draws[i].d);
        if (!other)
            continue;
        candidates++;
        only = i;
        if (!mine || !old) {
            if (line++ == nth)
                return i;
            continue;
        }
        place(old, other, there);
        for (k = 0; k < 3; k++)
            far += (here[k] - there[k]) * (here[k] - there[k]);
        if (line++ == nth) {            /* the draw in the same place in the list */
            same_number = i;
            same_far = far;
        }
        if (far < nearest) {
            nearest = far;
            best = i;
        }
    }
    /* Draws that are alike (every rider has the same parts) are told apart by place: the nearest wins. The one in
     * the same place in the list is taken only when it is as near (draws that lie on each other). A rider close
     * to another one used to be paired with the other's parts whenever the list changed order. */
    if (same_number >= 0 && same_far < STEP * STEP && same_far <= nearest + 0.02f)
        return same_number;
    /* The sky dome is one draw, centred on the camera, drawn first with the depth test always passing
     * and no depth write. Its placing swings by metres when the camera turns, so the distance test would
     * refuse it in many frames and it would jump once per game frame: with one alike draw, take it. */
    if (best < 0 && candidates == 1 && !now->d->depth_write && now->d->depth_func == 519 && now->d->vertices >= 100)
        best = only;
    if (best < 0)
        s_reason = candidates ? 2 : 1;
    if (best < 0 && !candidates && ((!now->d->depth_write && now->d->depth_func == 519 && now->d->vertices >= 100) ||
                                    (now->d->depth_write && now->d->vertices >= 20 && now->d->vertices <= 64))) {
        static int shown;      /* QPR2_SMOOTH_LOG=5: why the sky (or an opaque small shape: a rider's part) had no alike
                                * draw: which of its words changed against a draw of the same vertex count */
        int j;

        if (getenv("QPR2_SMOOTH_LOG") && shown < 40)
            for (i = 0; i < before->count; i++) {
                const CaptureDraw *o = before->draws[i].d;

                if (o->vertices != now->d->vertices || o->vertex_shader != now->d->vertex_shader ||
                    o->depth_write != now->d->depth_write)
                    continue;
                theirs = before->draws[i].words;
                fprintf(stderr, "[SKY] no alike (%u verts, write %u): now/before words that differ:", now->d->vertices,
                        now->d->depth_write);
                for (j = 0; j < IDENTITY; j++)
                    if (words[j] != theirs[j])
                        fprintf(stderr, " #%d %08X/%08X", j, words[j], theirs[j]);
                fprintf(stderr, "\n");
                shown++;
                break;
            }
    }
    return best;
}

/* The sky: one large draw round the camera that nothing is tested against. */
static int is_sky(const CaptureDraw *d)
{
    return !d->depth_write && d->depth_func == ALWAYS && d->vertices >= 100;
}

/* Where each draw that may move is on the track: the middle of its vertices when the
 * game made them for this frame (they may be on the track already), else its own middle. */
static void locate(Held *held)
{
    int i, k;

    for (i = 0; i < held->count; i++) {
        Seen *s = &held->draws[i];
        const CaptureDraw *d = s->d;
        const View *v = view_of(held, s);
        const float *rows = rows_of(held, d);
        uint32_t stride = d->stream_stride[0], at = 0, n;
        double middle[3] = { 0, 0, 0 };
        Pose pose;

        s->tracked = s->stepped = s->turned = 0;
        if (!v || !rows || s->flat || is_sky(d))
            continue;
        if (stride >= 12 && !(stride & 3) && d->vertices)
            at = data_of(held, d->stream_blob[0], d->vertices * stride);
        if (!at && !memcmp(rows, v->rows, 64))
            continue;                   /* stands still */
        for (n = 0; at && n < d->vertices; n++)
            for (k = 0; k < 3; k++)
                middle[k] += ((const float *)(held->copy.data + at + n * stride))[k] / (double)d->vertices;
        Pose_Of(v->rows, v->solve, rows, &pose);
        for (k = 0; k < 3; k++)
            s->at[k] = (float)(pose.m[k * 4] * middle[0] + pose.m[k * 4 + 1] * middle[1] + pose.m[k * 4 + 2] * middle[2]
                               + pose.m[k * 4 + 3]);
        s->tracked = isfinite(s->at[0]) && isfinite(s->at[1]) && isfinite(s->at[2]);
    }
}

#define GROUP  128              /* alike draws told apart by their motion; more is dust and the like */
#define STRAYS 1.0f             /* metres a thing may be from where its speed would have it (30 m/s of change is 0.5) */
#define BESIDE 1.5f             /* parts this close go the same way */
#define AGREES 0.2f

static float gap(const float *a, const float *b, const float *step)     /* squared */
{
    float x = a[0] - b[0] - step[0], y = a[1] - b[1] - step[1], z = a[2] - b[2] - step[2];
    return x * x + y * y + z * z;
}

static int alike(const Seen *a, const Seen *b)
{
    return a->hash == b->hash && a->tracked == b->tracked && !memcmp(a->words, b->words, sizeof a->words);
}

/* Whether something alike is still in just the place `b` was: then that is what `b` was. */
static int still_there(const Held *held, const Seen *b, int which)
{
    static const float still[3];
    int i;

    for (i = held->first[b->hash & (BUCKETS - 1)]; i >= 0; i = held->draws[i].next)
        if (i != which && held->draws[i].hash == b->hash && held->draws[i].tracked
            && gap(held->draws[i].at, b->at, still) < 0.01f * 0.01f)
            return 1;
    return 0;
}

/* How far something that was not followed until now went in the last frame. Its alike
 * draws of the frame before give the possible steps; the parts round it, which are on
 * the same quad, have to agree with the right one (a step from the front tyre to the rear one
 * does not fit the other tyres). Two whole quads can still be mistaken for each other: then the step
 * nearest the camera's own wins, or none: it follows one of the racers. */
static void first_step(const Held *held, const Held *before, int which, float *out)
{
    const Seen *s = &held->draws[which];
    int round[12], count = 0, i, j, k, best = -1, view = s->view;
    float eye[3] = { 0, 0, 0 }, still[3] = { 0, 0, 0 }, best_off = 0;

    if (view >= 0 && s_old_view[view] >= 0)
        for (k = 0; k < 3; k++)
            eye[k] = (float)(held->views[view].lens.eye[k] - before->views[s_old_view[view]].lens.eye[k]);
    for (i = which - 40 < 0 ? 0 : which - 40; i < held->count && i < which + 40 && count < 12; i++)
        if (i != which && held->draws[i].tracked && held->draws[i].hash != s->hash && held->draws[i].view == view
            && gap(held->draws[i].at, s->at, still) < BESIDE * BESIDE)
            round[count++] = i;                 /* parts of one thing are drawn one after another */
    for (i = which - 40 < 0 ? 0 : which - 40; i < held->count && i < which + 40 && count < 12; i++)
        if (i != which && held->draws[i].tracked && held->draws[i].hash == s->hash && held->draws[i].view == view
            && gap(held->draws[i].at, s->at, still) < BESIDE * BESIDE)
            round[count++] = i;
    memcpy(out, still, sizeof still);
    for (i = before->first[s->hash & (BUCKETS - 1)]; i >= 0; i = before->draws[i].next) {
        const Seen *b = &before->draws[i];
        float step[3], off, from_eye;
        int agree = 0;

        if (!alike(s, b) || !b->tracked || gap(s->at, b->at, still) > STEP * STEP
            || still_there(held, b, which))
            continue;
        for (k = 0; k < 3; k++)
            step[k] = s->at[k] - b->at[k];
        for (j = 0; j < count; j++) {
            const Seen *n = &held->draws[round[j]];

            for (k = before->first[n->hash & (BUCKETS - 1)]; k >= 0; k = before->draws[k].next)
                if (before->draws[k].hash == n->hash && before->draws[k].tracked
                    && gap(n->at, before->draws[k].at, step) < AGREES * AGREES) {
                    agree++;
                    break;
                }
        }
        if (agree * 2 <= count)             /* a post beside passing riders is not one of them */
            agree = 0;
        off = gap(step, still, still);
        from_eye = gap(step, eye, still);
        if (from_eye < off)
            off = from_eye;
        if (agree > best || (agree == best && off < best_off)) {
            best = agree;
            best_off = off;
            /* with nothing round it to agree, it is only taken to stand still or go along */
            memcpy(out, agree ? step : from_eye == off ? eye : still, sizeof step);
        }
    }
}

typedef struct { float off; int now, was; } Match;

static int by_off(const void *a, const void *b)
{
    float d = ((const Match *)a)->off - ((const Match *)b)->off;
    return d < 0 ? -1 : d > 0;
}

/* The ways a quad's own axes point, as columns. */
static int quad_axes(const QuadPlace *q, double *o)
{
    double up[3], side[3], ahead[3], n = 0, along = 0;
    int k;

    for (k = 0; k < 3; k++)
        n += (double)q->up[k] * q->up[k];
    if (!(n > 1e-6))
        return 0;
    for (k = 0; k < 3; k++) {
        up[k] = q->up[k] / sqrt(n);
        along += up[k] * q->ahead[k];
    }
    for (n = 0, k = 0; k < 3; k++) {
        ahead[k] = q->ahead[k] - along * up[k];
        n += ahead[k] * ahead[k];
    }
    if (!(n > 1e-6))
        return 0;
    for (k = 0; k < 3; k++)
        ahead[k] /= sqrt(n);
    side[0] = up[1] * ahead[2] - up[2] * ahead[1];
    side[1] = up[2] * ahead[0] - up[0] * ahead[2];
    side[2] = up[0] * ahead[1] - up[1] * ahead[0];
    for (k = 0; k < 3; k++) {
        o[k * 3] = side[k];
        o[k * 3 + 1] = up[k];
        o[k * 3 + 2] = ahead[k];
    }
    return 1;
}

static void find_rides(const Held *held, const Held *before)
{
    const QuadPlace *now = (const QuadPlace *)(held->copy.data + held->riders_at);
    const QuadPlace *old = (const QuadPlace *)(before->copy.data + before->riders_at);
    int i, j, k, n;

    s_ride_count = 0;
    for (i = 0; i < held->rider_count; i++)
        for (j = 0; j < before->rider_count; j++) {
            Ride *r = &s_rides[s_ride_count];
            double a[9], b[9], far = 0;

            if (old[j].body != now[i].body)
                continue;
            r->picture = now[i].picture;
            for (k = 0; k < 3; k++) {
                r->at[k] = now[i].at[k];
                r->step[k] = now[i].at[k] - old[j].at[k];
                far += (double)r->step[k] * r->step[k];
            }
            if (!(far < STEP * STEP) || !quad_axes(&now[i], a) || !quad_axes(&old[j], b))
                break;                  /* put back on the track */
            for (k = 0; k < 3; k++) {
                for (n = 0; n < 3; n++)
                    r->move[k * 4 + n] = a[k * 3] * b[n * 3] + a[k * 3 + 1] * b[n * 3 + 1] + a[k * 3 + 2] * b[n * 3 + 2];
                r->move[k * 4 + 3] = now[i].at[k] - r->move[k * 4] * old[j].at[0] - r->move[k * 4 + 1] * old[j].at[1]
                                     - r->move[k * 4 + 2] * old[j].at[2];
            }
            s_ride_count++;
            break;
        }
}

/* Where something on the quad was a frame ago (`back`), or is now if it was at `p`. */
static void ride_along(const Ride *r, const float *p, int back, float *out)
{
    const double *m = r->move;
    int k;

    for (k = 0; k < 3; k++)
        out[k] = (float)(back ? m[k] * (p[0] - m[3]) + m[4 + k] * (p[1] - m[7]) + m[8 + k] * (p[2] - m[11])
                              : m[k * 4] * p[0] + m[k * 4 + 1] * p[1] + m[k * 4 + 2] * p[2] + m[k * 4 + 3]);
}

/* How far `n` is from where `w` would be now had it kept its speed, or kept its place on a quad near by: squared. The
 * first is taken when both fit: a post in a row beside the track may be where the quad would have carried the last one. */
static float strayed(const Seen *n, const Seen *w, const float *step)
{
    static const float still[3];
    float off = gap(n->at, w->at, step);
    int i;

    for (i = 0; i < s_ride_count; i++)
        if (gap(n->at, s_rides[i].at, still) < ON_A_QUAD * ON_A_QUAD) {
            float there[3], ride;

            ride_along(&s_rides[i], w->at, 0, there);
            ride = gap(n->at, there, still) + 0.03f * 0.03f;
            if (ride < off)
                off = ride;
        }
    return off;
}

static int on_a_quad(const Seen *s)
{
    static const float still[3];
    int i;

    for (i = 0; i < s_ride_count; i++)
        if (gap(s->at, s_rides[i].at, still) < ON_A_QUAD * ON_A_QUAD)
            return 1;
    return 0;
}

/* The limbs of a rider, whose shape is made anew for each frame. What else is on a quad keeps its place there but for
 * its springs, so it may not stray as far: side by side, one quad's tyre is a hand's breadth from the next one's. */
static int of_its_own_shape(const Seen *s)
{
    return (s->d->stream_blob[0] & BLOB_PASSING) != 0;
}

static int same_shape(const CaptureDraw *a, const CaptureDraw *b)
{
    return a->target.width == b->target.width && a->target.height == b->target.height && a->primitive == b->primitive
           && a->count == b->count && a->vertices == b->vertices && !memcmp(a->viewport, b->viewport, sizeof a->viewport)
           && stable(a->index_blob) == stable(b->index_blob) && stable(a->stream_blob[0]) == stable(b->stream_blob[0])
           && a->stream_stride[0] == b->stream_stride[0];
}

/* A see-through shape on a quad, made for this frame, that nothing of the frame before looks like. The flame of an exhaust
 * is another picture and size each frame: left where it was drawn, it ran half a metre ahead of a boosting quad and
 * back, sixty times a second. Dust stays behind instead, where it was. It comes in numbers, and most of it was there before. */
static int is_a_flame(const Held *held, const Held *before, int which)
{
    static const float still[3];
    const Seen *s = &held->draws[which];
    int i, others = 0;

    if (!s->d->blend || !s->d->depth_test || !of_its_own_shape(s) || s->d->vertices > 64)
        return 0;
    for (i = held->first[s->hash & (BUCKETS - 1)]; i >= 0; i = held->draws[i].next)
        others += held->draws[i].hash == s->hash;
    if (others > 8)
        return 0;
    for (i = 0; i < before->count; i++) {
        const Seen *w = &before->draws[i];

        if (w->tracked && !w->d->depth_write && of_its_own_shape(w) && gap(w->at, s->at, still) < 0.05f * 0.05f)
            return 0;
    }
    return 1;
}

/* What has no partner drawn just the same: the same shape drawn another way, or else the quad it is on. */
static void follow_loosely(Held *held, const Held *before, const int *found, uint8_t *taken)
{
    static const float still[3];
    int i, j, k;

    for (i = 0; i < held->count; i++) {
        Seen *n = &held->draws[i];
        float best = of_its_own_shape(n) ? 0.3f * 0.3f : 0.15f * 0.15f, nearest = ON_A_QUAD * ON_A_QUAD, there[3];

        s_loose[i] = s_ride_of[i] = -1;
        if (!n->tracked || found[i] >= 0 || n->view < 0 || s_old_view[n->view] < 0 || is_quad_picture(n->d))
            continue;
        for (j = 0; j < before->count; j++) {
            const Seen *w = &before->draws[j];
            float off;

            if (!w->tracked || taken[j] || w->view != s_old_view[n->view] || !same_shape(n->d, w->d))
                continue;
            off = strayed(n, w, w->stepped ? w->step : still);
            if (off < best) {
                best = off;
                s_loose[i] = j;
            }
        }
        if (s_loose[i] >= 0) {
            taken[s_loose[i]] = 1;
            memcpy(there, before->draws[s_loose[i]].at, sizeof there);
            n->off = best;
        } else if (!n->d->depth_write) {
            if (!is_a_flame(held, before, i))
                continue;
            for (j = 0; j < s_ride_count; j++) {
                float far = gap(n->at, s_rides[j].at, still);

                if (far < nearest) {
                    nearest = far;
                    s_ride_of[i] = j;
                }
            }
            if (s_ride_of[i] < 0)
                continue;
            ride_along(&s_rides[s_ride_of[i]], n->at, 1, there);
            n->off = 1;
        } else {
            for (j = 0; j < s_ride_count; j++) {
                float far = gap(n->at, s_rides[j].at, still);
                int others = 0;

                /* a quad is drawn part after part; a post that comes into view beside it is alone */
                for (k = i < 6 ? 0 : i - 6; k < held->count && k <= i + 6; k++)
                    others += k != i && held->draws[k].tracked && held->draws[k].view == n->view
                              && gap(held->draws[k].at, s_rides[j].at, still) < ON_A_QUAD * ON_A_QUAD;
                if (others < 3 || far >= ON_A_QUAD * ON_A_QUAD)
                    continue;
                /* side by side, a tyre may be nearer the next quad's middle: something was in its place on its own */
                ride_along(&s_rides[j], n->at, 1, there);
                for (k = 0; k < before->count; k++)
                    if (before->draws[k].tracked && before->draws[k].view == s_old_view[n->view]
                        && gap(before->draws[k].at, there, still) < 0.05f * 0.05f)
                        break;
                if (k < before->count)
                    far -= 100;
                if (far < nearest) {
                    nearest = far;
                    s_ride_of[i] = j;
                }
            }
            if (s_ride_of[i] < 0)
                continue;
            ride_along(&s_rides[s_ride_of[i]], n->at, 1, there);
            n->off = 1;
        }
        for (k = 0; k < 3; k++)
            n->step[k] = n->at[k] - there[k];
        n->stepped = 1;
    }
}

/* A wood is many draws all alike. Each that stands where one stood before is that one: found by its place, as holding each
 * against every other took longer than drawing them. Few alike are left to follow(), which weighs them all. */
#define A_WOOD 32
#define STOOD  0.02f            /* metres: what the arithmetic makes of standing still, far out on a large map */

static const Seen *s_wood_of;
static int by_x(const void *a, const void *b)
{
    float d = s_wood_of[*(const int *)a].at[0] - s_wood_of[*(const int *)b].at[0];
    return d < 0 ? -1 : d > 0;
}

static void find_standing(Held *held, const Held *before, int first, int *found, uint8_t *taken)
{
    static const float still[3];
    static int stood[MOST_DRAWS];
    const Seen *one = &held->draws[first];
    int count = 0, nows = 0, j, k;

    for (j = first; j >= 0; j = held->draws[j].next)
        nows += held->draws[j].hash == one->hash;
    if (nows <= A_WOOD)
        return;
    for (j = before->first[one->hash & (BUCKETS - 1)]; j >= 0; j = before->draws[j].next)
        if (before->draws[j].tracked && alike(one, &before->draws[j]))
            stood[count++] = j;
    s_wood_of = before->draws;
    qsort(stood, count, sizeof *stood, by_x);
    for (j = first; j >= 0; j = held->draws[j].next) {
        Seen *n = &held->draws[j];
        float nearest = STOOD * STOOD;
        int low = 0, high = count, best = -1;

        if (!n->tracked || n->view < 0 || !alike(one, n))
            continue;
        while (low < high) {
            int middle = (low + high) / 2;
            if (before->draws[stood[middle]].at[0] < n->at[0] - STOOD)
                low = middle + 1;
            else
                high = middle;
        }
        for (; low < count && before->draws[stood[low]].at[0] <= n->at[0] + STOOD; low++) {
            const Seen *w = &before->draws[stood[low]];
            float off = gap(n->at, w->at, still);

            if (off < nearest && !taken[stood[low]] && s_old_view[n->view] == w->view) {
                nearest = off;
                best = stood[low];
            }
        }
        if (best < 0)
            continue;
        found[j] = best;
        taken[best] = 1;
        n->off = nearest;
        for (k = 0; k < 3; k++)
            n->step[k] = n->at[k] - before->draws[best].at[k];
        n->stepped = 1;
    }
}

/* Pairs everything that may move: found[i] is its draw of the frame before, -1 if none fits, -2 if none is even alike. */
static void follow(Held *held, const Held *before, int *found)
{
    static uint8_t seen[MOST_DRAWS], taken[MOST_DRAWS];
    static Match match[GROUP * GROUP];
    int i, j, k, m;

    memset(seen, 0, sizeof seen);
    memset(taken, 0, sizeof taken);
    for (i = 0; i < held->count; i++)
        found[i] = -1;
    for (i = 0; i < held->count; i++) {
        int now[GROUP], was[GROUP], nows = 0, wases = 0, matches = 0, new_ones = 0, none = 1;

        if (seen[i] || !held->draws[i].tracked)
            continue;
        find_standing(held, before, i, found, taken);
        for (j = i; j >= 0; j = held->draws[j].next)
            if (!seen[j] && alike(&held->draws[i], &held->draws[j])) {
                seen[j] = 1;
                if (nows < GROUP && found[j] < 0)
                    now[nows++] = j;
            }
        for (j = before->first[held->draws[i].hash & (BUCKETS - 1)]; j >= 0; j = before->draws[j].next)
            if (nows && wases < GROUP && alike(&held->draws[i], &before->draws[j])) {
                none = 0;
                if (taken[j])
                    continue;
                was[wases++] = j;
                new_ones += !before->draws[j].stepped;
            }
        for (j = 0; j < nows; j++) {
            const Seen *n = &held->draws[now[j]];
            float guess[3] = { 0, 0, 0 }, most = !on_a_quad(n) ? STRAYS : of_its_own_shape(n) ? 0.4f : 0.15f;

            if (new_ones && n->view >= 0)
                first_step(held, before, now[j], guess);
            for (k = 0; k < wases; k++) {
                const Seen *w = &before->draws[was[k]];
                float off = strayed(n, w, w->stepped ? w->step : guess);

                if (off < most * most && s_old_view[n->view] == w->view) {
                    match[matches].off = off;
                    match[matches].now = now[j];
                    match[matches++].was = was[k];
                }
            }
        }
        for (j = 0; j < nows && none; j++)
            found[now[j]] = -2;
        qsort(match, matches, sizeof *match, by_off);
        for (m = 0; m < matches; m++) {
            Seen *n = &held->draws[match[m].now];
            const Seen *w = &before->draws[match[m].was];

            if (found[match[m].now] >= 0 || taken[match[m].was])
                continue;
            found[match[m].now] = match[m].was;
            n->off = match[m].off;
            taken[match[m].was] = 1;
            for (k = 0; k < 3; k++)
                n->step[k] = n->at[k] - w->at[k];
            n->stepped = 1;
        }
    }
    follow_loosely(held, before, found, taken);
}

/* Whether every vertex is close to where it was: otherwise it is not the same
 * piece of geometry, or it jumped. */
/* Test aid (QPR2_SMOOTH_LOG=2): how far the vertices of a shape that moved too far went. */
static void far_report(const uint8_t *now, const uint8_t *was, uint32_t vertices, uint32_t stride)
{
    static int shown;
    float biggest = 0, mean[3] = { 0, 0, 0 };
    uint32_t v, k, over = 0;

    if (!getenv("QPR2_SMOOTH_LOG") || strcmp(getenv("QPR2_SMOOTH_LOG"), "2") || shown >= 120)
        return;
    for (v = 0; v < vertices; v++)
        for (k = 0; k < 3; k++) {
            float d = ((const float *)(now + v * stride))[k] - ((const float *)(was + v * stride))[k];

            mean[k] += d / vertices;
            if (fabsf(d) > biggest)
                biggest = fabsf(d);
            if (fabsf(d) >= 0.8f)
                over++;
        }
    shown++;
    fprintf(stderr, "[FAR] vertices %u stride %u biggest %.2f over %u mean %.2f %.2f %.2f\n", vertices, stride, biggest, over,
            mean[0], mean[1], mean[2]);
}

/* How far a vertex may move in one game frame and still be blended (metres). A
 * bigger move is taken for a different piece or a jump and drawn as the game
 * drew it. QPR2_SMOOTH_REACH raises it, to try whether shapes that are dropped
 * now and then (and so flicker) look better blended. */
static float reach(void)
{
    static float metres;

    if (metres == 0) {
        const char *set = getenv("QPR2_SMOOTH_REACH");

        metres = set && atof(set) > 0 ? (float)atof(set) : 2.0f;
    }
    return metres;
}

static int near_by(const uint8_t *now, const uint8_t *was, uint32_t vertices, uint32_t stride)
{
    uint32_t v, k;
    const float limit = reach();

    for (v = 0; v < vertices; v++, now += stride, was += stride)
        for (k = 0; k < 3; k++)
            if (!(fabsf(((const float *)now)[k] - ((const float *)was)[k]) < limit))
                return 0;
    return 1;
}

/* Ground and scenery also carry where the shadows fall, which must move with the
 * rest of the picture. Paired draws tell what each such value was, so draws with
 * no partner (new in view) can have the same. Rows are remembered by what they
 * hold now. */
#define NOTES 8192              /* a power of two */

typedef struct { const float *now, *was; int reg; } Note;

static Note *note_for(Note *notes, const float *now, int reg)
{
    uint32_t hash = 2166136261u ^ (uint32_t)reg, k, at;

    for (k = 0; k < 4; k++)
        hash = (hash ^ ((const uint32_t *)now)[k]) * 16777619u;
    for (k = 0; k < 8; k++) {
        at = (hash + k) & (NOTES - 1);
        if (!notes[at].now || (notes[at].reg == reg && !memcmp(notes[at].now, now, 16)))
            return &notes[at];
    }
    return NULL;
}

typedef struct { uint32_t at; int view; } Alone;

static Note s_notes[NOTES];
static Alone s_alone[MOST_DRAWS];

static void take_notes(const float *now, const float *was)
{
    int reg;

    for (reg = 0; reg < CAPTURE_CONSTANTS / 16; reg++)
        if (memcmp(now + reg * 4, was + reg * 4, 16)) {
            Note *n = note_for(s_notes, now + reg * 4, reg);
            if (n && !n->now) {
                n->now = now + reg * 4;
                n->was = was + reg * 4;
                n->reg = reg;
            }
        }
}

/* QPR2_SMOOTH_LOG=1: what happened to the draws, by the size of the picture they
 * go to (the main view is the largest; shadows go to small ones). */
enum { PAIRED, JUMPED, ALONE, NO_CAMERA, DISPLAY, KINDS };
static const char *const KIND_NAME[KINDS] = { "paired", "jumped", "alone", "no-constants", "display" };
static unsigned s_tally[8][KINDS], s_size[8][2], s_logged;
static unsigned s_still, s_moving;      /* paired draws whose constants did not / did change */
static unsigned s_spinning, s_whole;    /* paired draws blended by position only (turning fast) / fully */
static unsigned s_same, s_each[4];   /* test aid, see QPR2_SMOOTH_LOG=2 */
static unsigned s_shapes[3];     /* shapes blended, too far apart, no data */

static int s_window;     /* inside a logged window of game frames (QPR2_SMOOTH_LOG=5) */
static int s_sky_seen, s_sky_bad;      /* this frame: the sky was drawn, and was not paired */

static void tally(const CaptureDraw *d, int kind)
{
    int i;

    if (d->target.width >= 600 && !d->depth_write && d->depth_func == 519 && d->vertices >= 100 && !s_sky_seen) {
        s_sky_seen = 1;
        s_sky_bad = kind != PAIRED;
    }
    if (s_window && d->target.width >= 600 && !d->depth_write && d->depth_func == 519 && d->vertices >= 100)
        fprintf(stderr, "[SKY] outcome %s (verts %u) reason %d\n", KIND_NAME[kind], d->vertices, s_reason);

    for (i = 0; i < 8; i++)
        if (!s_size[i][0] || (s_size[i][0] == d->target.width && s_size[i][1] == d->target.height))
            break;
    if (i == 8)
        return;
    s_size[i][0] = d->target.width;
    s_size[i][1] = d->target.height;
    s_tally[i][kind]++;
}

/* Draws of the main picture that were not blended, by kind (QPR2_SMOOTH_LOG): what they are, and
 * why: 1 = nothing alike in the frame before, 2 = alike but all too far (more than STEP), 3 = its
 * vertices moved too far. Printed with the tally, the biggest few. */
typedef struct { uint32_t vertices, depth_test, depth_write, blend, func, reason, count; } LoneKind;
static LoneKind s_lone[48];

static void lone_note(const CaptureDraw *d, int reason)
{
    int i;

    if (d->target.width < 600)
        return;
    for (i = 0; i < 48 && s_lone[i].count; i++)
        if (s_lone[i].vertices == d->vertices && s_lone[i].depth_test == d->depth_test &&
            s_lone[i].depth_write == d->depth_write && s_lone[i].blend == d->blend &&
            s_lone[i].func == d->depth_func && s_lone[i].reason == (uint32_t)reason)
            break;
    if (i == 48)
        return;
    s_lone[i].vertices = d->vertices;
    s_lone[i].depth_test = d->depth_test;
    s_lone[i].depth_write = d->depth_write;
    s_lone[i].blend = d->blend;
    s_lone[i].func = d->depth_func;
    s_lone[i].reason = (uint32_t)reason;
    s_lone[i].count++;
}

static void lone_report(void)
{
    int shown, i, best;

    fprintf(stderr, "[SMOOTH] draws of the main picture left unblended, biggest kinds (reason 1 none alike before, "
            "2 alike but too far, 3 shape moved too far):\n");
    for (shown = 0; shown < 10; shown++) {
        best = -1;
        for (i = 0; i < 48; i++)
            if (s_lone[i].count && (best < 0 || s_lone[i].count > s_lone[best].count))
                best = i;
        if (best < 0)
            break;
        fprintf(stderr, "[SMOOTH]   %6u x  %5u vertices, depth test %u write %u func %u, blend %u, reason %u\n",
                s_lone[best].count, s_lone[best].vertices, s_lone[best].depth_test, s_lone[best].depth_write,
                s_lone[best].func, s_lone[best].blend, s_lone[best].reason);
        s_lone[best].count = 0;
    }
    memset(s_lone, 0, sizeof s_lone);
}

static void tally_report(void)
{
    static int on = -1;
    int i, k;

    if (on < 0)
        on = getenv("QPR2_SMOOTH_LOG") != NULL;
    if (!on || ++s_logged % 120)
        return;
    for (i = 0; i < 8 && s_size[i][0]; i++) {
        fprintf(stderr, "[SMOOTH] 120 frames, pictures of %ux%u:", s_size[i][0], s_size[i][1]);
        for (k = 0; k < KINDS; k++)
            fprintf(stderr, " %s %u", KIND_NAME[k], s_tally[i][k]);
        fprintf(stderr, "\n");
    }
    fprintf(stderr, "[SMOOTH] shapes (skinned vertex data): blended %u, moved too far %u, no data %u\n",
            s_shapes[0], s_shapes[1], s_shapes[2]);
    fprintf(stderr, "[SMOOTH] paired draws blended fully %u, by position only (turning fast) %u\n", s_whole, s_spinning);
    s_whole = s_spinning = 0;
    lone_report();
    memset(s_tally, 0, sizeof s_tally);
    memset(s_size, 0, sizeof s_size);
    memset(s_shapes, 0, sizeof s_shapes);
}

/* QPR2_SMOOTH_OBJECTS=0: only the camera and the track are smoothed; riders, quads
 * and anything else that moves is shown as the game drew it (60 a second). */
static int s_steady_objects = -1;

static int steady_objects(void)
{
    if (s_steady_objects < 0)
        s_steady_objects = !(getenv("QPR2_SMOOTH_OBJECTS") && !strcmp(getenv("QPR2_SMOOTH_OBJECTS"), "0"));
    return s_steady_objects;
}

/* From the in-game options screen: blend riders and quads between frames, or not. */
void Smooth_SetObjects(int on)
{
    s_steady_objects = on ? 1 : 0;
}

/* Seen from the camera of the moment, but where the game put it. */
static void stays(Constants *c, const Held *held, int view)
{
    const View *v = &held->views[view];

    c->place = STAYS;
    c->view = view;
    c->own_shape = 0;
    c->draw = -1;
    Pose_Of(v->rows, v->solve, (const float *)(held->copy.data + c->at) + MOVE_REGISTER * 4, &c->now);
}

static void add_staying(uint32_t at, const Held *held, int view)
{
    Constants *c = &s_constants[s_constants_count++];

    c->at = at;
    c->from = NOT_PAIRED;
    c->how = WHOLE;
    stays(c, held, view);
}

/* QPR2_SMOOTH_LOG=3: how objects (not the camera's own ground) were handled, by how far from the
 * camera: the w of the model origin (constants 96 to 99). Printed every 300 game frames. */
static unsigned s_depth_count[6][6];
static void depth_tally(const Held *held, uint32_t at, int what)   /* 3: paired, but did not move */
{
    static unsigned frames_seen;
    float w = ((const float *)(held->copy.data + at))[99 * 4 + 3];
    int bin = w < 10 ? 0 : w < 20 ? 1 : w < 40 ? 2 : w < 80 ? 3 : w < 160 ? 4 : 5;

    (void)frames_seen;
    if (w > 0)
        s_depth_count[what][bin]++;
}

static void depth_report(void)
{
    static unsigned frames;
    int k;

    if (++frames % 300)
        return;
    fprintf(stderr, "[SMOOTH-DEPTH] per 300 frames, objects by distance (under 10, 20, 40, 80, 160, farther):\n");
    for (k = 0; k < 6; k++) {
        fprintf(stderr, "[SMOOTH-DEPTH]  %-6s %u %u %u %u %u %u\n", k == 0 ? "paired" : k == 1 ? "alone" : k == 2 ? "jumped" : k == 3 ? "still" : k == 4 ? "verts=" : "verts~",
                s_depth_count[k][0], s_depth_count[k][1], s_depth_count[k][2], s_depth_count[k][3],
                s_depth_count[k][4], s_depth_count[k][5]);
    }
    memset(s_depth_count, 0, sizeof s_depth_count);
}

/* The middle of a draw's vertices (their first three floats). */
static int middle_of(const Held *h, const CaptureDraw *d, uint32_t stride, float out[3])
{
    uint32_t at = data_of(h, d->stream_blob[0], d->vertices * stride), v, k;

    if (!at)
        return 0;
    out[0] = out[1] = out[2] = 0;
    for (v = 0; v < d->vertices; v++)
        for (k = 0; k < 3; k++)
            out[k] += ((const float *)(h->copy.data + at + v * stride))[k];
    for (k = 0; k < 3; k++)
        out[k] /= (float)d->vertices;
    return 1;
}

/* A decal with no twin of its own size: take the nearest of the same kind (same state and textures, other number of
 * vertices) and move the decal by how far the middle went. The shadow under a quad is cut by the ground it
 * lies on, so its vertex count changes from frame to frame; left as the game drew it, it slid back and forth. */
static void try_shift(const Held *held, const Held *before, const CaptureDraw *d, uint32_t stride)
{
    float here[3], there[3], best_gap = 1.5f * 1.5f, best[3];
    int i, found = 0;

    if (!middle_of(held, d, stride, here))
        return;
    for (i = 0; i < before->count; i++) {
        const CaptureDraw *o = before->draws[i].d;
        float gap = 0;
        int k;

        if (o->target.width != d->target.width || o->target.height != d->target.height ||
            memcmp(o->viewport, d->viewport, sizeof o->viewport) || memcmp(o->texture, d->texture, sizeof o->texture) ||
            o->vertex_shader != d->vertex_shader || o->pixel_shader != d->pixel_shader || o->primitive != d->primitive ||
            o->blend != d->blend || o->depth_write || o->depth_func != d->depth_func || o->stream_stride[0] != stride ||
            o->vertices < 8 || o->vertices > 64 || o->vertices == d->vertices)
            continue;
        if (!middle_of(before, o, stride, there))
            continue;
        for (k = 0; k < 3; k++)
            gap += (here[k] - there[k]) * (here[k] - there[k]);
        if (gap < best_gap) {
            best_gap = gap;
            for (k = 0; k < 3; k++)
                best[k] = here[k] - there[k];
            found = 1;
        }
    }
    if (found) {
        Shifts *s = &s_shifts[s_shift_count++];

        s->at = data_of(held, d->stream_blob[0], d->vertices * stride);
        s->vertices = d->vertices;
        s->stride = stride;
        memcpy(s->delta, best, sizeof best);
    }
}

/* Whether the vertices the game made for this draw are just before the camera: it hangs the sun and its glow there, a
 * hand's breadth away, wherever the camera is. */
static int at_the_eye(const Held *held, const Seen *s, uint32_t stride)
{
    float middle[3], far = 0;
    int k;

    if (s->view < 0 || s->d->vertices > 8 || stride < 12 || stride & 3 || !middle_of(held, s->d, stride, middle))
        return 0;
    for (k = 0; k < 3; k++) {
        float gap = middle[k] - (float)held->views[s->view].lens.eye[k];
        far += gap * gap;
    }
    return far < AT_THE_EYE * AT_THE_EYE;
}

/* The sun's cards hang 0.54 m before the camera at places on the track, and a float there has steps: 0.25 mm at 2 to 4 km
 * from the middle of a large map, 0.5 mm beyond. That close to the eye they are a pixel or two, others in each frame, and
 * the sun trembled. But it is the same way off all race, and its cards keep their size: so what differs by no
 * more than such steps from the mean so far is taken to be the mean. The card is then hung CARD_FAR away, as large
 * to the eye, where a step does not show. The game has it tested against the depth, but nothing is nearer than it was; so it is
 * drawn without. */
#define CARD_FAR   2.5          /* metres; less than AT_THE_EYE */
#define BUT_EQUAL  0x205        /* lets all through too, but does not look like the race's display (vk_atmosphere.inc) */
#define CARD_NEAR  1.0          /* the game's own are nearer than this */
#define CARD_WAYS  8
#define CARD_MOST  8            /* corners */
#define CARD_NOTED 240          /* frames a mean is of */
typedef struct { double at[3 * CARD_MOST]; int numbers, noted; } Mean;
static Mean s_card_ways[CARD_WAYS], s_card_shapes[CARD_WAYS];
static int s_card_next[2];

/* `at` becomes the mean of those seen that are `slack` from it at most in each number; a new one is noted. */
static void to_the_mean(Mean *means, int *next, double *at, int numbers, double slack)
{
    int i, k;

    for (i = 0; i < CARD_WAYS; i++) {
        Mean *m = &means[i];

        for (k = 0; k < numbers && m->numbers == numbers && fabs(m->at[k] - at[k]) <= slack; k++)
            ;
        if (m->numbers != numbers || k < numbers)
            continue;
        if (m->noted < CARD_NOTED)
            m->noted++;
        for (k = 0; k < numbers; k++)
            at[k] = m->at[k] += (at[k] - m->at[k]) / m->noted;
        return;
    }
    means += (*next)++ % CARD_WAYS;
    means->numbers = numbers;
    means->noted = 1;
    memcpy(means->at, at, numbers * sizeof *at);
}

static void steady_cards(Held *held)
{
    int i, k;
    uint32_t v;

    for (i = 0; i < held->count; i++) {
        const Seen *s = &held->draws[i];
        const CaptureDraw *d = s->d;
        uint32_t stride = d->stream_stride[0], at;
        double middle[3] = { 0 }, corner[3 * CARD_MOST], far = 0, most = 0, slack;
        const Lens *l;

        if (!d->blend || d->depth_write || !d->color_write || d->vertices > CARD_MOST || s->view < 0 ||
            !held->views[s->view].has_lens || !rows_of(held, d) || memcmp(rows_of(held, d), held->views[s->view].rows, 64) ||
            !at_the_eye(held, s, stride) || !(at = data_of(held, d->stream_blob[0], d->vertices * stride)))
            continue;
        l = &held->views[s->view].lens;
        for (v = 0; v < d->vertices; v++)
            for (k = 0; k < 3; k++) {
                corner[v * 3 + k] = ((const float *)(held->copy.data + at + v * stride))[k] - l->eye[k];
                middle[k] += corner[v * 3 + k] / d->vertices;
            }
        for (k = 0; k < 3; k++) {
            far += middle[k] * middle[k];
            most = fabs(l->eye[k]) > most ? fabs(l->eye[k]) : most;
        }
        far = sqrt(far);
        if (!(far > 0.05 && far < CARD_NEAR))
            continue;
        slack = 1e-5 + 4 * most * 1.2e-7 / far;     /* a step is at most 1.2e-7 of the number; the eye has them too */
        for (v = 0; v < d->vertices; v++) {         /* the corners as the camera has them: across, up, and ahead */
            double off[3];
            int j;

            for (k = 0; k < 3; k++)
                off[k] = (corner[v * 3 + k] - middle[k]) / far;
            for (j = 0; j < 3; j++)
                for (corner[v * 3 + j] = 0, k = 0; k < 3; k++)
                    corner[v * 3 + j] += off[k] * l->turn[j * 3 + k];
        }
        for (k = 0; k < 3; k++)
            middle[k] /= far;
        to_the_mean(s_card_ways, &s_card_next[0], middle, 3, slack);
        to_the_mean(s_card_shapes, &s_card_next[1], corner, 3 * d->vertices, slack);
        if (d->depth_func != ALWAYS)
            ((CaptureDraw *)d)->depth_func = BUT_EQUAL;
        for (v = 0; v < d->vertices; v++)
            for (k = 0; k < 3; k++)
                ((float *)(held->copy.data + at + v * stride))[k] = (float)(l->eye[k] + CARD_FAR * (middle[k]
                    + corner[v * 3] * l->turn[k] + corner[v * 3 + 1] * l->turn[3 + k] + corner[v * 3 + 2] * l->turn[6 + k]));
    }
}

/* Such a card with nothing to blend it with (its texture changes as the sun goes behind things) goes with the camera. */
static void go_with_the_eye(const Held *held, const Held *before, const Seen *s, uint32_t stride)
{
    Shifts *out = &s_shifts[s_shift_count++];
    int k;

    out->at = data_of(held, s->d->stream_blob[0], s->d->vertices * stride);
    out->vertices = s->d->vertices;
    out->stride = stride;
    for (k = 0; k < 3; k++)
        out->delta[k] = (float)(held->views[s->view].lens.eye[k] - before->views[s_old_view[s->view]].lens.eye[k]);
}

/* Where on the screen (-1 to 1) the middle of a draw's vertices is. */
static int on_screen(const Held *held, const CaptureDraw *d, uint32_t stride, float out[2])
{
    const float *r = rows_of(held, d);
    float m[3], w;
    int k;

    if (!r || !middle_of(held, d, stride, m))
        return 0;
    w = r[12] * m[0] + r[13] * m[1] + r[14] * m[2] + r[15];
    if (!(fabsf(w) > 1e-6f))
        return 0;
    for (k = 0; k < 2; k++)
        out[k] = (r[k * 4] * m[0] + r[k * 4 + 1] * m[1] + r[k * 4 + 2] * m[2] + r[k * 4 + 3]) / w;
    return isfinite(out[0]) && isfinite(out[1]);
}

/* A vertex on the screen: placed by the draw's rows, or, as some of the game's shaders have it, there already. */
static int screen_point(const float *r, const float *p, int placed, float out[2])
{
    float w = placed ? r[12] * p[0] + r[13] * p[1] + r[14] * p[2] + r[15] : 1;
    int k;

    for (k = 0; k < 2; k++)
        out[k] = placed ? (r[k * 4] * p[0] + r[k * 4 + 1] * p[1] + r[k * 4 + 2] * p[2] + r[k * 4 + 3]) / w : p[k];
    return fabsf(w) > 1e-6f && fabsf(out[0]) < 4 && fabsf(out[1]) < 4;
}

/* The spots of light a low sun leaves on the lens are drawn on the screen like the race's display, but lie on a line
 * through the sun and the middle and move as it does. The display does not. So: the same cards in both frames, each point
 * moved the way the sun moved (`sun`), and no more than twice as far. */
static int moves_as_the_sun(const Held *held, const Held *before, const CaptureDraw *d, const CaptureDraw *was, const float sun[2])
{
    uint32_t stride = d->stream_stride[0], v, bytes = d->vertices * stride, now_at, was_at;
    float length = sqrtf(sun[0] * sun[0] + sun[1] * sun[1]);
    int placed;

    if (d->vertices > 256 || stride < 12 || stride & 3 || was->stream_stride[0] != stride || !(length > 1e-5f)
        || !(now_at = data_of(held, d->stream_blob[0], bytes)) || !(was_at = data_of(before, was->stream_blob[0], bytes)))
        return 0;
    for (placed = 0; placed < 2; placed++) {
        float most = 0;

        for (v = 0; v < d->vertices; v++) {
            float n[2], w[2], x, y, along;

            if (!screen_point(rows_of(held, d), (const float *)(held->copy.data + now_at + v * stride), placed, n)
                || !screen_point(rows_of(before, was), (const float *)(before->copy.data + was_at + v * stride), placed, w))
                break;
            x = n[0] - w[0];
            y = n[1] - w[1];
            along = (x * sun[0] + y * sun[1]) / (length * length);
            if (!(fabsf(along) < 2) || fabsf(x * sun[1] - y * sun[0]) / length > 0.0007f + 0.05f * sqrtf(x * x + y * y))
                break;
            most = fabsf(along) > most ? fabsf(along) : most;
        }
        if (v == d->vertices && most > 0.02f)
            return 1;
    }
    return 0;
}

static void add_positions(uint32_t at, uint32_t from, const CaptureDraw *d)
{
    Positions *p = &s_positions[s_positions_count++];

    p->at = at;
    p->from = from;
    p->vertices = d->vertices;
    p->stride = d->stream_stride[0];
}

/* The sun's own cards and its spots on the lens, once everything else is paired. */
static void smooth_the_sun(const Held *held, const Held *before, const int *nth)
{
    float sun[2] = { 0, 0 };
    int i, j, k, found = 0;

    for (i = 0; i < held->count && !found; i++) {
        const Seen *s = &held->draws[i];
        const CaptureDraw *d = s->d;
        const View *old;
        float now_at[2], was_at[2], m[3], w;

        if (!d->blend || !d->color_write || s->view < 0 || s_old_view[s->view] < 0 || !rows_of(held, d) ||
            memcmp(rows_of(held, d), held->views[s->view].rows, 64) || !at_the_eye(held, s, d->stream_stride[0]))
            continue;
        if (!on_screen(held, d, d->stream_stride[0], now_at) || !middle_of(held, d, d->stream_stride[0], m))
            continue;
        old = &before->views[s_old_view[s->view]];      /* it hangs as far off, the same way, from wherever the camera is */
        for (k = 0; k < 3; k++)
            m[k] += (float)(old->lens.eye[k] - held->views[s->view].lens.eye[k]);
        w = old->rows[12] * m[0] + old->rows[13] * m[1] + old->rows[14] * m[2] + old->rows[15];
        if (!(w > 1e-6f))
            continue;
        for (k = 0; k < 2; k++)
            was_at[k] = (old->rows[k * 4] * m[0] + old->rows[k * 4 + 1] * m[1] + old->rows[k * 4 + 2] * m[2] + old->rows[k * 4 + 3]) / w;
        sun[0] = now_at[0] - was_at[0];
        sun[1] = now_at[1] - was_at[1];
        found = fabsf(sun[0]) < 0.5f && fabsf(sun[1]) < 0.5f;
    }
    if (!found)
        return;
    for (i = 0; i < held->count && s_positions_count < MOST_DRAWS; i++) {
        const Seen *s = &held->draws[i];
        const CaptureDraw *d = s->d;
        uint32_t at, from;
        int line = 0;

        if (d->depth_func != ALWAYS || !d->blend || d->depth_write || !rows_of(held, d) ||
            at_the_eye(held, s, d->stream_stride[0]))
            continue;
        for (j = before->first[s->hash & (BUCKETS - 1)]; j >= 0; j = before->draws[j].next)
            if (before->draws[j].hash == s->hash && line++ == nth[i])
                break;
        if (j < 0 || !alike(s, &before->draws[j]) || !moves_as_the_sun(held, before, d, before->draws[j].d, sun))
            continue;
        at = data_of(held, d->stream_blob[0], d->vertices * d->stream_stride[0]);
        from = data_of(before, before->draws[j].d->stream_blob[0], d->vertices * d->stream_stride[0]);
        if (at && from)
            add_positions(at, from, d);
    }
}

/* How far a draw's motion is to be trusted, less is better. */
static float doubt(const Held *held, const Constants *c)
{
    if (c->place != MOVES || c->draw < 0)
        return 1e9f;
    /* what was not seen turning may be taken to turn the short way round */
    return held->draws[c->draw].off + (c->from == NOT_PAIRED ? 0.01f : 0);
}

/* Draws that lie on each other (a tyre and the mud on it) are placed by the very same numbers, and must go on being so.
 * Paired each for itself, one could be turned the other way round, or left where it was: the mud then covers half the
 * tyre, or flickers. So all that share a place now take the motion of the one that fits best: were it
 * simply the first, one part taken for another quad's would drag its whole quad and rider along. */
static void keep_together(Held *held)
{
    static int slot[BUCKETS], group[MOST_DRAWS];
    int i, k;

    for (i = 0; i < BUCKETS; i++)
        slot[i] = -1;
    for (i = 0; i < s_constants_count; i++) {
        const Constants *c = &s_constants[i];
        const float *rows = (const float *)(held->copy.data + c->at) + MOVE_REGISTER * 4;
        uint32_t hash = 2166136261u, tries;

        group[i] = -1;
        if ((c->place != MOVES && c->place != STAYS) || c->own_shape)
            continue;
        for (k = 0; k < 16; k++)
            hash = (hash ^ ((const uint32_t *)rows)[k]) * 16777619u;
        hash ^= (uint32_t)c->view;
        for (tries = 0; tries < 8; tries++) {
            int at = (int)((hash + tries) & (BUCKETS - 1));
            const Constants *best = slot[at] < 0 ? NULL : &s_constants[slot[at]];

            if (best && (best->view != c->view ||
                         memcmp((const float *)(held->copy.data + best->at) + MOVE_REGISTER * 4, rows, 64)))
                continue;
            if (!best || doubt(held, c) < doubt(held, best) - 1e-4f)
                slot[at] = i;
            group[i] = at;
            break;
        }
    }
    for (i = 0; i < s_constants_count; i++) {
        Constants *c = &s_constants[i];
        const Constants *best = group[i] < 0 ? c : &s_constants[slot[group[i]]];

        if (best == c || best->place != MOVES)
            continue;
        c->place = MOVES;
        c->was = best->was;
        c->now = best->now;
        c->turn = best->turn;
        if (c->draw >= 0) {
            held->draws[c->draw].turn = c->turn;
            held->draws[c->draw].turned = c->turn.known;
        }
    }
}

/* A point near the middle of a shadow, as high as the camera. */
static void shadow_middle(const float *rows, const double *eye, float *p)
{
    int j, n;

    for (n = 0; n < 3; n++)
        p[n] = (float)eye[n];
    for (j = 0; j < 2; j++) {
        const float *r = rows + j * 4;
        float size = r[0] * r[0] + r[1] * r[1] + r[2] * r[2], by = 0.5f - (r[0] * p[0] + r[1] * p[1] + r[2] * p[2] + r[3]);

        for (n = 0; size > 1e-9f && n < 3; n++)
            p[n] += r[n] * by / size;
    }
}

/* How far apart two ways to lay a picture put the point `p`, in widths of the picture. */
static float shadow_off(const float *a, const float *b, const float *p)
{
    float off = 0;
    int j;

    for (j = 0; j < 2; j++, a += 4, b += 4)
        off += fabsf((a[0] - b[0]) * p[0] + (a[1] - b[1]) * p[1] + (a[2] - b[2]) * p[2] + a[3] - b[3]);
    return off;
}

/* Whether two ways to lay a picture turn and size it nearly alike. The game lines each picture up with the way its quad
 * points, square to the sun (000A6880). When a quad goes over nose down, or is knocked about, that turns half round from one
 * frame to the next, picture and rows together. Halfway between two such ways there is none that lays a picture whole: for a
 * moment the shadow grew, or was squashed and twisted. */
static int laid_alike(const float *a, const float *b)
{
    int j, n;

    for (j = 0; j < 2; j++, a += 4, b += 4) {
        float gap = 0, size = 0;

        for (n = 0; n < 3; n++) {
            gap += (a[n] - b[n]) * (a[n] - b[n]);
            size += a[n] * a[n];
        }
        if (!(gap < .12f * .12f * size))
            return 0;
    }
    return 1;
}

/* The shadows of quads on the track: each one's rows a frame before, by its picture. */
static void lay_shadows(const Held *held, const Held *before)
{
    Laid old[SHADOWS];
    int count = 0, i, j, k, n;

    s_relaid_count = 0;
    if (!s_shadow_picture_count)
        return;
    for (i = 0; i < before->count; i++) {
        const CaptureDraw *d = before->draws[i].d;
        const float *rows = d->depth_write ? NULL : rows_of(before, d);

        for (k = 0; rows && k < 4; k++) {
            uint32_t picture = laid_picture(d, k);

            for (j = 0; picture && j < count && old[j].picture != picture; j++)
                ;
            if (picture && j == count && count < SHADOWS) {
                old[count].picture = picture;
                old[count++].rows = rows + (SHADOW_ROWS - MOVE_REGISTER + 2 * k) * 4;
            }
        }
    }
    for (i = 0; i < held->count; i++) {
        const Seen *s = &held->draws[i];
        const CaptureDraw *d = s->d;
        const float *rows = d->depth_write ? NULL : rows_of(held, d);
        int laid = 0;

        if (!rows || s->view < 0 || memcmp(rows, held->views[s->view].rows, 64))
            continue;
        for (k = 0; k < 4 && s_relaid_count < MOST_DRAWS; k++) {
            uint32_t picture = laid_picture(d, k);
            const float *now = rows + (SHADOW_ROWS - MOVE_REGISTER + 2 * k) * 4, *was = now;
            float p[3], near = 3.5f * 3.5f;     /* a slanting sun lays it beside the quad */
            int ride = -1;

            if (!picture)
                continue;
            laid++;
            for (j = 0; j < count; j++)
                if (old[j].picture == picture)
                    was = old[j].rows;
            shadow_middle(now, held->views[s->view].lens.eye, p);
            /* Whose is it? The game hands the pictures out anew as riders near and part, and then the one before was of
             * another quad. Where this quad was tells. */
            for (j = 0; j < s_ride_count; j++) {
                float x = p[0] - s_rides[j].at[0], z = p[2] - s_rides[j].at[2];

                if (x * x + z * z < near) {
                    near = x * x + z * z;
                    ride = j;
                }
            }
            for (j = 0; j < s_ride_count; j++) {        /* or the game says so: side by side, the next one may be nearer */
                float x = p[0] - s_rides[j].at[0], z = p[2] - s_rides[j].at[2];

                if (s_rides[j].picture == picture && x * x + z * z < 6.0f * 6.0f)
                    ride = j;
            }
            if (ride >= 0) {
                float *made = s_laid_was[s_relaid_count];

                memcpy(made, now, 32);
                for (j = 0; j < 2; j++)
                    for (n = 0; n < 3; n++)
                        made[j * 4 + 3] += now[j * 4 + n] * s_rides[ride].step[n];
                if (was == now || !laid_alike(now, was) || !(shadow_off(was, made, p) < 0.1f))
                    was = made;
            } else if (!laid_alike(now, was)) {         /* from where it was, but turned and sized as it is */
                float *made = s_laid_was[s_relaid_count], q[3];

                shadow_middle(was, held->views[s->view].lens.eye, q);
                memcpy(made, now, 32);
                for (j = 0; j < 2; j++)
                    for (n = 0; n < 3; n++)
                        made[j * 4 + 3] += now[j * 4 + n] * (p[n] - q[n]);
                was = made;
            }
            if (!(shadow_off(now, was, p) < 1.0f))      /* the quad was put back on the track */
                was = now;
            s_relaid[s_relaid_count].at = (uint32_t)((const uint8_t *)now - held->copy.data);
            s_relaid[s_relaid_count++].was = was;
        }
        /* the strengths are of the quads that are there now, not of those that had these places */
        if (laid && s_relaid_count < MOST_DRAWS) {
            s_relaid[s_relaid_count].was = rows + (SHADOW_STRENGTHS - MOVE_REGISTER) * 4;
            s_relaid[s_relaid_count].at = (uint32_t)((const uint8_t *)s_relaid[s_relaid_count].was - held->copy.data);
            s_relaid_count++;
        }
    }
}

/* A wheel also turns by itself. What was in its place on the quad a frame ago, drawn with fewer or more points, was turned as
 * it was: of several such, the one turned most like the quad would have it. */
static const Turn *another_shape(const Held *before, const Seen *s, const Ride *ride, Pose *was)
{
    static const float still[3];
    const View *old = &before->views[s_old_view[s->view]];
    const Turn *turn = NULL;
    double least = 1e9;
    Pose best = *was;
    float there[3];
    int i;

    if (s->d->stream_blob[0] & BLOB_PASSING)
        return NULL;
    ride_along(ride, s->at, 1, there);
    for (i = 0; i < before->count; i++) {
        const Seen *w = &before->draws[i];
        Pose pose;
        Turn t;

        if (!w->tracked || w->view != s_old_view[s->view] || w->d->stream_blob[0] & BLOB_PASSING || !w->d->depth_write
            || gap(w->at, there, still) > 0.05f * 0.05f)
            continue;
        Pose_Of(old->rows, old->solve, rows_of(before, w->d), &pose);
        Turn_Of(was, &pose, NULL, &t);
        if (t.known && t.angle < least) {
            least = t.angle;
            best = pose;
            turn = w->turned ? &w->turn : NULL;
        }
    }
    *was = best;
    return turn;
}

/* A draw that moves, but has only a loose partner or the quad it is on: where it was is known, but not what the
 * rest of its constants were. */
static void go_along(Held *held, const Held *before, int which, uint32_t at)
{
    Constants *c = &s_constants[s_constants_count++];
    Seen *s = &held->draws[which];
    const View *mine = &held->views[s->view], *old = &before->views[s_old_view[s->view]];
    const Turn *before_that = NULL;
    int i, j;

    c->at = at;
    c->from = NOT_PAIRED;
    c->how = WHOLE;
    c->place = MOVES;
    c->view = s->view;
    c->draw = which;
    c->own_shape = 0;
    Pose_Of(mine->rows, mine->solve, rows_of(held, s->d), &c->now);
    if (s_loose[which] >= 0) {
        const Seen *b = &before->draws[s_loose[which]];

        Pose_Of(old->rows, old->solve, rows_of(before, b->d), &c->was);
        if (b->turned)
            before_that = &b->turn;
    } else {
        const double *m = s_rides[s_ride_of[which]].move;

        c->was = c->now;
        for (i = 0; i < 3; i++)
            for (j = 0; j < 4; j++) {
                double x = c->now.m[j] - (j == 3 ? m[3] : 0), y = c->now.m[4 + j] - (j == 3 ? m[7] : 0),
                       z = c->now.m[8 + j] - (j == 3 ? m[11] : 0);

                c->was.m[i * 4 + j] = m[i] * x + m[4 + i] * y + m[8 + i] * z;
            }
        before_that = another_shape(before, s, &s_rides[s_ride_of[which]], &c->was);
    }
    Turn_Of(&c->was, &c->now, before_that, &c->turn);
    s->turn = c->turn;
    s->turned = c->turn.known;
}

/* The same for the vertices the game made for it, if it did. */
static void shape_along(const Held *held, const Held *before, int which, int still, Constants *c)
{
    const CaptureDraw *d = held->draws[which].d, *was = s_loose[which] >= 0 ? before->draws[s_loose[which]].d : NULL;
    uint32_t stride = d->stream_stride[0], bytes = d->vertices * stride, at, from;

    if (stride < 12 || stride & 3 || !(at = data_of(held, d->stream_blob[0], bytes)))
        return;
    from = was ? data_of(before, was->stream_blob[0], bytes) : 0;
    if (from && s_positions_count < MOST_DRAWS && near_by(held->copy.data + at, before->copy.data + from, d->vertices, stride))
        add_positions(at, from, d);
    else if (still && s_shift_count < 256) {
        Shifts *s = &s_shifts[s_shift_count++];

        s->at = at;
        s->vertices = d->vertices;
        s->stride = stride;
        memcpy(s->delta, held->draws[which].step, sizeof s->delta);
    } else if (from && c) {
        stays(c, held, held->draws[which].view);
        c->own_shape = 1;
    }
}

/* While a racer boosts, the game lays the screen over itself three times, half see-through, on nets that cover it all. Each
 * point's place in the picture is pulled aside by up to 0.005 at random, anew in each frame (00117210). Shown as it is, the
 * trembling is that of 60 pictures a second over a track that moves at 144; halfway between two frames the pulls would
 * be smaller, and it would throb. So the one pull is turned into the other: as strong at every moment. */
static void warp_the_screen(const Held *held, const Held *before, const CaptureDraw *d)
{
    uint32_t stride = d->stream_stride[0], bytes = d->vertices * stride, at, from, v;
    Warp *w = &s_warps[s_warp_count];
    int i;

    if (s_warp_count == (int)(sizeof s_warps / sizeof *s_warps) || stride != SCREEN_STRIDE || d->vertices < 16
        || !(at = data_of(held, d->stream_blob[0], bytes)) || !pulls(held->copy.data + at, d->vertices, stride, w->now))
        return;
    for (i = 0; i < before->count; i++) {
        const CaptureDraw *o = before->draws[i].d;

        if (!before->draws[i].flat || o->vertices != d->vertices || o->stream_stride[0] != stride || o->count != d->count
            || memcmp(o->viewport, d->viewport, sizeof o->viewport) || !(from = data_of(before, o->stream_blob[0], bytes)))
            continue;
        for (v = 0; v < d->vertices; v++)       /* the three lie at three depths */
            if (memcmp(held->copy.data + at + v * stride, before->copy.data + from + v * stride, 12))
                break;
        if (v < d->vertices || !pulls(before->copy.data + from, d->vertices, stride, w->was))
            continue;
        w->at = at;
        w->from = from;
        w->vertices = d->vertices;
        w->stride = stride;
        s_warp_count++;
        return;
    }
}

static void warp(const Held *held, const Held *before, float part)
{
    float first = cosf(part * 1.5707963f), last = sinf(part * 1.5707963f);
    uint32_t v;
    int i, k;

    for (i = 0; i < s_warp_count && part < 1; i++) {
        const Warp *w = &s_warps[i];

        for (v = 0; v < w->vertices; v++) {
            const float *p = (const float *)(held->copy.data + w->at + v * w->stride);
            const float *now = (const float *)(held->copy.data + w->at + v * w->stride + SCREEN_UV);
            const float *was = (const float *)(before->copy.data + w->from + v * w->stride + SCREEN_UV);
            float *out = (float *)(s_picture.data + w->at + v * w->stride + SCREEN_UV);

            for (k = 0; k < 2; k++) {
                float rest = k ? 0.5f - 0.5f * p[1] : 0.5f + 0.5f * p[0];

                out[k] = rest + w->was[k] + (w->now[k] - w->was[k]) * part + (was[k] - rest - w->was[k]) * first
                         + (now[k] - rest - w->now[k]) * last;
            }
        }
    }
}

/* ---- smoke, dust and sparks ----
 * The game draws all the puffs of one kind near each other as one draw, four corners each, the corners made for this frame.
 * Nearly every frame one is added or gone, and then nothing before was alike: the whole cloud stood still for
 * a frame and jumped in the next. So each puff is followed on its own. The game keeps them in order, and a puff keeps its picture and its
 * colour, a grey picked for it, while it grows and thins out; the least the puffs move in all, in that order, tells which is which. */
#define PUFF_VERTEX 52          /* bytes: place, direction, colour at 24, place on the picture at 28 */
#define PUFFS       512         /* in one draw */
#define PUFF_LOST   0.6f        /* square metres: what leaving one without a partner counts for */
#define PUFF_WORK   600000      /* pairs looked at in a frame */

typedef struct { float at[3], size; uint32_t colour, picture[2]; } PuffSeen;

static int s_puff_work;

static int is_smoke(const CaptureDraw *d)
{
    return d->blend && d->depth_test && !d->depth_write && d->depth_func != ALWAYS && d->primitive == 5 && d->vertices >= 4
           && !(d->vertices & 3) && d->count == d->vertices / 4 * 6 && d->vertices <= 4 * PUFFS
           && d->stream_stride[0] == PUFF_VERTEX && (d->stream_blob[0] & BLOB_PASSING) != 0;
}

static int same_smoke(const CaptureDraw *a, const CaptureDraw *b)
{
    return a->target.width == b->target.width && a->target.height == b->target.height
           && !memcmp(a->viewport, b->viewport, sizeof a->viewport) && !memcmp(a->texture, b->texture, sizeof a->texture)
           && a->vertex_shader == b->vertex_shader && a->pixel_shader == b->pixel_shader
           && a->blend_source == b->blend_source && a->blend_dest == b->blend_dest;
}

static void see_puffs(const uint8_t *data, int count, PuffSeen *out)
{
    int i, k;

    for (i = 0; i < count; i++, data += 4 * PUFF_VERTEX) {
        const float *a = (const float *)data, *b = (const float *)(data + 2 * PUFF_VERTEX);     /* across */
        float size = 0;

        for (k = 0; k < 3; k++) {
            out[i].at[k] = (a[k] + b[k]) / 2;
            size += (a[k] - b[k]) * (a[k] - b[k]);
        }
        out[i].size = sqrtf(size);
        memcpy(&out[i].colour, data + 24, 4);
        memcpy(out[i].picture, data + 28, 8);
    }
}

/* How badly `n` fits as what `w` became, or -1. `step`: how far `w` went before, if step[3]. */
static float puff_off(const PuffSeen *n, const PuffSeen *w, const float *step)
{
    float off = 0, grown = n->size - w->size, most = n->size > w->size ? n->size : w->size;
    int k;

    if (n->picture[0] != w->picture[0] || n->picture[1] != w->picture[1])
        return -1;
    for (k = 0; k < 24; k += 8)
        if (abs((int)(n->colour >> k & 255) - (int)(w->colour >> k & 255)) > 3)
            return -1;
    for (k = 0; k < 3; k++) {
        float gone = n->at[k] - w->at[k];

        if (!(fabsf(gone) < reach()))
            return -1;
        gone -= step[3] ? step[k] : 0;
        off += gone * gone;
    }
    off += most > 0 ? 0.25f * grown * grown / (most * most) : 0;
    return off < 2 * PUFF_LOST ? off : -1;
}

/* Which of the puffs before each one is, or -1; returns how many have one. */
static int match_puffs(const PuffSeen *now, int nows, const PuffSeen *was, int wases, const float (*step)[4], int *out)
{
    static uint8_t way[PUFFS + 1][PUFFS + 1];   /* 0: they are the same, 1: `now` is new, 2: `was` is gone */
    static float lines[2][PUFFS + 1];
    int i, j, found = 0;

    s_puff_work -= nows * wases;
    for (j = 0; j <= wases; j++) {
        lines[0][j] = PUFF_LOST * (float)j;
        way[0][j] = 2;
    }
    for (i = 1; i <= nows; i++) {
        float *line = lines[i & 1];
        const float *above = lines[~i & 1];

        line[0] = PUFF_LOST * (float)i;
        way[i][0] = 1;
        for (j = 1; j <= wases; j++) {
            float best = above[j] + PUFF_LOST, off = puff_off(&now[i - 1], &was[j - 1], step[j - 1]);

            way[i][j] = 1;
            if (line[j - 1] + PUFF_LOST < best) {
                best = line[j - 1] + PUFF_LOST;
                way[i][j] = 2;
            }
            if (off >= 0 && above[j - 1] + off <= best) {
                best = above[j - 1] + off;
                way[i][j] = 0;
            }
            line[j] = best;
        }
    }
    for (i = nows, j = wases; i > 0;) {
        if (way[i][j] == 2)
            j--;
        else if (way[i--][j] == 1)
            out[i] = -1;
        else {
            out[i] = --j;
            found++;
        }
    }
    return found;
}

/* Follows the puffs of draw `which`, if it is smoke and enough of it was there before. `taken`: draws of the frame before
 * whose puffs are followed already. */
static int follow_puffs(Held *held, const Held *before, int which, uint8_t *taken)
{
    static PuffSeen now[PUFFS], was[PUFFS];
    static float none[PUFFS][4];
    static int one[PUFFS], best[PUFFS];
    const Seen *s = &held->draws[which];
    int count = (int)s->d->vertices / 4, i, k, from = -1, most = 0, most_of = 0;
    uint32_t at, was_at = 0;

    if (!is_smoke(s->d) || held->puff_count + count > MOST_PUFFS || s_puff_count + count > MOST_PUFFS
        || !(at = data_of(held, s->d->stream_blob[0], s->d->vertices * PUFF_VERTEX)))
        return 0;
    see_puffs(held->copy.data + at, count, now);
    for (i = 0; i < before->count && most < count * 3 / 4 + 1; i++) {
        const Seen *w = &before->draws[i];
        int wases = (int)w->d->vertices / 4, found;
        uint32_t there;

        if (taken[i] || w->view != s_old_view[s->view] || !is_smoke(w->d) || !same_smoke(s->d, w->d)
            || count * wases > s_puff_work || !(there = data_of(before, w->d->stream_blob[0], w->d->vertices * PUFF_VERTEX)))
            continue;
        see_puffs(before->copy.data + there, wases, was);
        found = match_puffs(now, count, was, wases, before->puffs_from[i] ? &before->puff_step[before->puffs_from[i] - 1] : none, one);
        if (found > most) {
            most = found;
            most_of = wases;
            from = i;
            was_at = there;
            memcpy(best, one, (size_t)count * sizeof *best);
        }
    }
    if (from < 0 || most * 3 < (count < most_of ? count : most_of))
        return 0;
    taken[from] = 1;
    see_puffs(before->copy.data + was_at, most_of, was);
    held->puffs_from[which] = held->puff_count + 1;
    for (i = 0; i < count; i++) {
        Puff *p = &s_puffs[s_puff_count++];
        float *step = held->puff_step[held->puff_count++];

        p->at = at + (uint32_t)i * 4 * PUFF_VERTEX;
        p->from = best[i] < 0 ? NOT_PAIRED : was_at + (uint32_t)best[i] * 4 * PUFF_VERTEX;
        step[3] = best[i] >= 0;
        for (k = 0; k < 3; k++)
            step[k] = best[i] < 0 ? 0 : now[i].at[k] - was[best[i]].at[k];
    }
    return 1;
}

static void pair_up(Held *held, const Held *before)
{
    static uint8_t done[BLOB_IDS];
    static int made[BLOB_IDS];      /* 1 + where its constants went in s_constants */
    static int nth[MOST_DRAWS], followed[MOST_DRAWS];
    static uint8_t puffs_taken[MOST_DRAWS];
    int i, j, jumped = 0, alone = 0;

    memset(puffs_taken, 0, sizeof puffs_taken);
    memset(held->puffs_from, 0, sizeof held->puffs_from);
    held->puff_count = s_puff_count = 0;
    s_puff_work = PUFF_WORK;
    s_constants_count = s_positions_count = s_shift_count = s_blending = s_relaid_count = s_warp_count = 0;
    if (before->reset || held->reset)
        return;                         /* model data ids mean other things now */
    memset(done, 0, sizeof done);
    memset(made, 0, sizeof made);
    memset(s_notes, 0, sizeof s_notes);
    for (i = 0; i < held->count; i++)
        nth[i] = -1;
    for (i = 0; i < held->count; i++) {         /* which of the alike it is */
        int line = 0;
        for (j = i; j >= 0 && nth[i] < 0; j = held->draws[j].next)
            if (held->draws[j].hash == held->draws[i].hash && j != i)
                nth[j] = ++line;
        if (nth[i] < 0)
            nth[i] = 0;
    }
    for (i = 0; i < held->view_count; i++) {
        const View *v = &held->views[i], *old = old_view(before, v);

        s_old_view[i] = old && v->has_lens && old->has_lens && Lens_Near(&old->lens, &v->lens) ? (int)(old - before->views) : -1;
    }
    find_rides(held, before);
    follow(held, before, followed);
    for (i = 0; i < held->count; i++) {
        const CaptureDraw *d = held->draws[i].d, *was;
        int found;
        uint32_t at, from, how, blob = d->constants_blob & ~BLOB_PASSING;
        uint32_t stride = d->stream_stride[0];
        int seen_from = -1, still = 0;          /* the view it is seen from, if that is blended */

        /* The pictures our quads' shadows are made from stay as drawn: they take turns, so
         * the one before is another quad's, and all quads have the same parts. The shadow is
         * laid down where its quad is at the moment (blend_quads, lay_shadows). */
        if (is_quad_picture(d))
            continue;
        /* A rider shown on a card is drawn into a picture first, not in every frame. It is used as it is; the card
         * moves. */
        if (held->draws[i].whole_picture)
            continue;
        /* What has its points on the screen already is not moved by any camera, and has no place on the track: taken
         * to have one, from rows it does not use, its pieces were paired by where some other draw had last been. */
        if (held->draws[i].flat) {
            tally(d, DISPLAY);
            warp_the_screen(held, before, d);
            continue;
        }
        /* The display over the race is left as the game drew it: its pieces look alike, and a wrong
         * pair stretches them. What hangs in the world (the sun, seen by the camera of the race) is not of it. */
        if (d->depth_func == ALWAYS && d->blend && !d->depth_write &&
            !(held->draws[i].tracked && s_old_view[held->draws[i].view] >= 0 &&
              !memcmp(rows_of(held, d), view_of(held, &held->draws[i])->rows, 64) &&
              at_the_eye(held, &held->draws[i], stride))) {
            tally(d, DISPLAY);
            continue;
        }
        {
            const View *mine = view_of(held, &held->draws[i]);
            const float *rows = rows_of(held, d);
            Constants *c;

            if (!rows) {
                tally(d, NO_CAMERA);
                continue;
            }
            if (mine && s_old_view[held->draws[i].view] >= 0) {
                seen_from = held->draws[i].view;
                still = !memcmp(rows, mine->rows, 64);
            }
            if (still && is_smoke(d) && !at_the_eye(held, &held->draws[i], stride) && follow_puffs(held, before, i, puffs_taken)) {
                tally(d, PAIRED);
                if (!done[blob]) {
                    done[blob] = 1;
                    s_alone[alone].at = data_of(held, d->constants_blob, CAPTURE_CONSTANTS);
                    s_alone[alone++].view = seen_from;
                }
                continue;
            }
            if (held->draws[i].tracked) {
                found = followed[i];
                s_reason = found == -2 ? 1 : 2;
            } else
                found = partner(before, held, &held->draws[i], nth[i]);
            if (!still && !steady_objects())
                found = -1;             /* QPR2_SMOOTH_OBJECTS=0: things that move are left as drawn */
            at = data_of(held, d->constants_blob, CAPTURE_CONSTANTS);
            from = NOT_PAIRED;
            how = WHOLE;
            was = NULL;
            if (found >= 0) {
                was = before->draws[found].d;
                from = data_of(before, was->constants_blob, CAPTURE_CONSTANTS);
                if (mine ? seen_from < 0 : !judge(rows, rows_of(before, was), &how)) {
                    jumped++;
                    tally(d, JUMPED);
                    if (!still)
                        depth_tally(held, at, 2);
                    if (seen_from >= 0 && !done[blob]) {
                        done[blob] = 1;
                        add_staying(at, held, seen_from);
                    }
                    continue;
                }
                tally(d, PAIRED);
                if (how == SPINNING)
                    s_spinning++;
                else
                    s_whole++;
                if (!still) {
                    depth_tally(held, at, 0);
                    if (!memcmp(held->copy.data + at + 96 * 16, before->copy.data + from + 96 * 16, 64))
                        depth_tally(held, at, 3);
                }
            } else {
                if (seen_from >= 0 && steady_objects() && (s_loose[i] >= 0 || s_ride_of[i] >= 0)) {
                    int one = !done[blob];

                    tally(d, PAIRED);
                    if (still && one) {
                        s_alone[alone].at = at;
                        s_alone[alone++].view = seen_from;
                    } else if (one)
                        go_along(held, before, i, at);
                    done[blob] = 1;
                    shape_along(held, before, i, still, !still && one ? &s_constants[s_constants_count - 1] : NULL);
                    continue;
                }
                tally(d, ALONE);
                lone_note(d, s_reason);
                if (s_reason == 1 && d->blend && !d->depth_write && d->vertices >= 8 && d->vertices <= 64 &&
                    stride >= 12 && !(stride & 3) && s_shift_count < 256)
                    try_shift(held, before, d, stride);
                if (still && s_shift_count < 256 && at_the_eye(held, &held->draws[i], stride))
                    go_with_the_eye(held, before, &held->draws[i], stride);
                if (!still)
                    depth_tally(held, at, 1);
                if (still && !done[blob]) {    /* once the notes are all taken */
                    Alone *a = &s_alone[alone++];
                    done[blob] = 1;
                    a->at = at;
                    a->view = seen_from;
                } else if (!still && seen_from >= 0 && !done[blob]) {
                    done[blob] = 1;
                    add_staying(at, held, seen_from);
                }
                continue;
            }
            if (still)
                take_notes((const float *)(held->copy.data + at), (const float *)(before->copy.data + from));
            if (!done[blob]) {          /* draws in a row share their constants */
                if (!memcmp(held->copy.data + at, before->copy.data + from, CAPTURE_CONSTANTS))
                    s_still++;
                else
                    s_moving++;
                c = &s_constants[s_constants_count++];
                done[blob] = 1;
                c->at = at;
                c->from = from;
                c->how = how;
                c->place = AS_NUMBERS;
                c->view = seen_from;
                c->draw = i;
                c->own_shape = 0;
                if (still)
                    c->place = THE_CAMERA;
                else if (seen_from >= 0) {
                    const View *old = &before->views[s_old_view[seen_from]];
                    const Seen *b = &before->draws[found];

                    c->place = MOVES;
                    Pose_Of(old->rows, old->solve, rows_of(before, was), &c->was);
                    Pose_Of(mine->rows, mine->solve, rows, &c->now);
                    Turn_Of(&c->was, &c->now, b->turned ? &b->turn : NULL, &c->turn);
                    held->draws[i].turn = c->turn;
                    held->draws[i].turned = c->turn.known;
                }
                made[blob] = s_constants_count;
            }
        }
        if (stride >= 12 && !(stride & 3) && was->stream_stride[0] == stride) {
            at = data_of(held, d->stream_blob[0], d->vertices * stride);
            from = data_of(before, was->stream_blob[0], d->vertices * stride);
            if (at && from && !memcmp(held->copy.data + at, before->copy.data + from, d->vertices * stride)) {
                s_same++;
                if (!still)
                    depth_tally(held, data_of(held, d->constants_blob, CAPTURE_CONSTANTS), 4);
            } else if (at && from && !still)
                depth_tally(held, data_of(held, d->constants_blob, CAPTURE_CONSTANTS), 5);
            if (at && from && near_by(held->copy.data + at, before->copy.data + from, d->vertices, stride)) {
                Positions *p = &s_positions[s_positions_count++];
                p->at = at;
                p->from = from;
                p->vertices = d->vertices;
                p->stride = stride;
                s_shapes[0]++;
            } else {
                s_shapes[at && from ? 1 : 2]++;
                if (at && from)
                    lone_note(d, 3);
                if (at && from)
                    far_report(held->copy.data + at, before->copy.data + from, d->vertices, stride);
                /* The shape stays as the game drew it, so its placing must not
                 * move on without it. */
                if (at && from && made[blob] && s_constants[made[blob] - 1].place == MOVES) {
                    stays(&s_constants[made[blob] - 1], held, seen_from);
                    s_constants[made[blob] - 1].own_shape = 1;
                }
            }
        }
    }
    keep_together(held);
    lay_shadows(held, before);
    smooth_the_sun(held, before, nth);
    for (i = 0; i < alone; i++) {
        Constants *c = &s_constants[s_constants_count++];
        c->at = s_alone[i].at;
        c->from = NOT_PAIRED;
        c->how = WHOLE;
        c->place = THE_CAMERA;
        c->view = s_alone[i].view;
    }
    if (jumped * 3 > held->count)       /* the view changed: blend nothing */
        s_constants_count = s_positions_count = s_shift_count = s_relaid_count = s_warp_count = s_puff_count = 0;
    else
        s_blending = 1;
    tally_report();
    if (getenv("QPR2_SMOOTH_LOG") && !strcmp(getenv("QPR2_SMOOTH_LOG"), "3"))
        depth_report();
    if (getenv("QPR2_SMOOTH_LOG") && (!strcmp(getenv("QPR2_SMOOTH_LOG"), "2") || !strcmp(getenv("QPR2_SMOOTH_LOG"), "5")) &&
        held->count > 300 && ++s_each[0] % 1800 >= 600 && s_each[0] % 1800 < 660)
        fprintf(stderr, "[SHAPES] draws %d alone %d jumped %d | still %u moving %u | blended %u same %u far %u none %u\n", held->count, alone, jumped,
                s_still, s_moving, s_shapes[0], s_same, s_shapes[1], s_shapes[2]);
    s_same = s_still = s_moving = 0;
    if (getenv("QPR2_SMOOTH_LOG") && !strcmp(getenv("QPR2_SMOOTH_LOG"), "2"))
        memset(s_shapes, 0, sizeof s_shapes);
}

void qpr2_trace_frame(void);

void Smooth_Take(const CaptureFrame *frame)
{
    qpr2_trace_frame();
    int next = s_now == 0 ? 1 : 0;
    Held *held = &s_held[next];

    if (!room_for(&held->copy, frame->used))
        return;
    memcpy(held->copy.data, frame->data, frame->used);
    held->copy.used = frame->used;
    read_frame(held);
    steady_cards(held);
    {   /* QPR2_SMOOTH_LOG=5: for 60 game frames of every 1800 (30 s), where the first draws of the main picture and the camera are, game frame by game frame */
        static int on = -1;
        static unsigned number;
        if (on < 0)
            on = getenv("QPR2_SMOOTH_LOG") && !strcmp(getenv("QPR2_SMOOTH_LOG"), "5");
        s_window = on && number >= 599 && (number + 1) % 1800 >= 600 && (number + 1) % 1800 < 660;
        if (on && ++number >= 600 && number % 1800 >= 600 && number % 1800 < 660) {
            int i, shown = 0, v;
            fprintf(stderr, "[GAMEFRAME] #%u draws %d views %d\n", number, held->count, held->view_count);
            for (v = 0; v < held->view_count; v++)
                if (held->views[v].width >= 600)
                    fprintf(stderr, "[GAMEFRAME]   camera %.3f %.3f %.3f %.3f\n", held->views[v].rows[3],
                            held->views[v].rows[7], held->views[v].rows[11], held->views[v].rows[15]);
            for (i = 0; i < held->count && shown < 3; i++) {
                const CaptureDraw *d = held->draws[i].d;
                const float *r = rows_of(held, d);
                if (d->target.width < 600 || !r)
                    continue;
                if (shown < 1)
                    fprintf(stderr, "[GAMEFRAME]   draw %d verts %u at %.3f %.3f %.3f %.3f\n", i, d->vertices,
                            r[3], r[7], r[11], r[15]);
                shown++;
            }
            {   /* QPR2_SMOOTH_LOG=5: the see-through draws of the main picture that write no depth, by vertex count */
                unsigned count[64];
                char line[600];
                int n = 0, v;

                memset(count, 0, sizeof count);
                for (i = 0; i < held->count; i++) {
                    const CaptureDraw *d = held->draws[i].d;

                    if (d->target.width >= 600 && d->blend && !d->depth_write && d->depth_func == 515 && d->vertices < 64)
                        count[d->vertices]++;
                }
                for (v = 0; v < 64 && n < 540; v++)
                    if (count[v])
                        n += snprintf(line + n, sizeof line - n, " %dx%u", v, count[v]);
                if (n)
                    line[n] = 0;
                else
                    line[0] = 0;
                fprintf(stderr, "[DECALS] frame %u vertices x draws:%s\n", number, line);
            }
            {   /* which cameras the frame was found to have, how many draws use each, and the sky's */
                unsigned uses[MOST_VIEWS];
                int sky_view = -2;

                memset(uses, 0, sizeof uses);
                for (i = 0; i < held->count; i++) {
                    const CaptureDraw *d = held->draws[i].d;

                    if (held->draws[i].view >= 0)
                        uses[held->draws[i].view]++;
                    if (sky_view == -2 && d->target.width >= 600 && !d->depth_write && d->depth_func == 519 && d->vertices >= 100)
                        sky_view = held->draws[i].view;
                }
                fprintf(stderr, "[VIEWS] frame %u: sky uses view %d;", number, sky_view);
                for (v = 0; v < held->view_count; v++)
                    fprintf(stderr, " [%d w%d y%u rows %.2f %.2f %.2f uses %u]", v, held->views[v].width,
                            held->views[v].viewport[1], held->views[v].rows[3], held->views[v].rows[7],
                            held->views[v].rows[11], uses[v]);
                fprintf(stderr, "\n");
            }
            /* the sky: a big draw that tests nothing against depth (function ALWAYS) and writes none */
            for (i = 0; i < held->count; i++) {
                const CaptureDraw *d = held->draws[i].d;
                const float *r = rows_of(held, d);
                if (d->target.width < 600 || !r || d->depth_write || d->depth_func != 519 || d->vertices < 100)
                    continue;
                fprintf(stderr, "[SKY] frame %u draw %d verts %u blend %u rows %.3f %.3f %.3f %.3f | %.3f %.3f %.3f %.3f | "
                        "%.3f %.3f %.3f %.3f | %.3f %.3f %.3f %.3f\n", number, i, d->vertices, d->blend,
                        r[0], r[1], r[2], r[3], r[4], r[5], r[6], r[7], r[8], r[9], r[10], r[11], r[12], r[13], r[14], r[15]);
                break;
            }
        }
    }
    {
        unsigned before_shapes = s_shapes[0];
        s_sky_seen = s_sky_bad = 0;
        if (s_now >= 0)
            pair_up(held, &s_held[s_now]);
        /* QPR2_SMOOTH_LOG=5: every 120 game frames, how the sky fared with and without riders in view
         * (riders = many skinned shapes blended this frame) and whether the frame had one camera. */
        if (getenv("QPR2_SMOOTH_LOG") && !strcmp(getenv("QPR2_SMOOTH_LOG"), "5")) {
            static unsigned frames, with[2], bad[2], many_views;
            int riders = s_shapes[0] - before_shapes > 100;

            if (s_sky_seen) {
                with[riders]++;
                bad[riders] += s_sky_bad;
            }
            {
                int main_views = 0, v;

                for (v = 0; v < held->view_count; v++)
                    main_views += held->views[v].width >= 600;
                if (main_views != 1)
                    many_views++;
            }
            if (++frames % 120 == 0) {
                fprintf(stderr, "[SKY] 120 frames: no riders %u frames, sky unblended in %u; riders in view %u frames, "
                        "sky unblended in %u; frames with other than one camera %u\n", with[0], bad[0], with[1], bad[1],
                        many_views);
                with[0] = with[1] = bad[0] = bad[1] = many_views = 0;
            }
        }
    }
    s_now = next;
    s_first = 1;
}

/* The quads' places go the same part of the way as the quads themselves. */
static void blend_quads(const Held *held, const Held *before, float part)
{
    const QuadPlace *now = (const QuadPlace *)(held->copy.data + held->quads_at);
    const QuadPlace *old = (const QuadPlace *)(before->copy.data + before->quads_at);
    QuadPlace *out = (QuadPlace *)(s_picture.data + held->quads_at);
    int i, j, k;

    if (!s_blending || !steady_objects())       /* quads are shown where the game's frame has them */
        return;
    for (i = 0; i < held->quad_count; i++)
        for (j = 0; j < before->quad_count; j++) {
            float far = 0;

            if (old[j].body != now[i].body)
                continue;
            for (k = 0; k < 3; k++)
                far += (now[i].at[k] - old[j].at[k]) * (now[i].at[k] - old[j].at[k]);
            if (!(far < STEP * STEP))           /* put back on the track */
                break;
            for (k = 0; k < 3; k++) {
                out[i].at[k] = old[j].at[k] + (now[i].at[k] - old[j].at[k]) * part;
                out[i].ahead[k] = old[j].ahead[k] + (now[i].ahead[k] - old[j].ahead[k]) * part;
                out[i].up[k] = old[j].up[k] + (now[i].up[k] - old[j].up[k]) * part;
            }
            break;
        }
}

/* And the game's cameras: what is placed by them goes along with the picture's. */
static void blend_cameras(const Held *held, const Held *before, float part)
{
    int i, j, k;

    if (!s_blending)
        return;
    for (i = 0; i < held->camera_count; i++)
        for (j = 0; j < before->camera_count; j++) {
            GameCamera now, old;            /* the records are not laid out for doubles */
            double far = 0;

            memcpy(&now, held->copy.data + held->cameras_at + i * sizeof now, sizeof now);
            memcpy(&old, before->copy.data + before->cameras_at + j * sizeof old, sizeof old);
            if (old.object != now.object)
                continue;
            for (k = 0; k < 3; k++)
                far += (now.at[k] - old.at[k]) * (now.at[k] - old.at[k]);
            if (far < STEP * STEP) {        /* else it cut to another place */
                for (k = 0; k < 3; k++)
                    now.at[k] = old.at[k] + (now.at[k] - old.at[k]) * part;
                memcpy(s_picture.data + held->cameras_at + i * sizeof now, &now, sizeof now);
            }
            break;
        }
}

void Smooth_Forget(void)
{
    s_now = -1;
    memset(s_card_ways, 0, sizeof s_card_ways);
    memset(s_card_shapes, 0, sizeof s_card_shapes);
    s_constants_count = s_positions_count = s_shift_count = s_blending = s_relaid_count = s_warp_count = 0;
}

/* What the game works out in the model's own axes for each draw (001001C0): the way the camera looks (100), the sun's way
 * (103), the way between the two (104), the way to the eye (105), the shine's picture (106, 107), the model's turn (108
 * to 110), and up to four lamps' ways, three rows each (122 on). */
static int is_direction(int row)
{
    return row == 100 || (row >= 103 && row <= 110) || (row >= 122 && row < 134 && (row - 122) % 3 < 2);
}

static void blend_directions(const Constants *c, const float *was, const float *now, float part, float *out)
{
    double first[9], last[9], between[9];
    int row;

    if (!Pose_Turned(&c->was, &c->now, &c->turn, part, first, last, between))
        return;
    for (row = 100; row < 134; row++) {
        if (!is_direction(row))
            continue;
        if (c->from == NOT_PAIRED) {    /* what it was is not known: on the track it stays the same */
            if (row <= 110)
                Direction_Between(last, last, between, now + row * 4, now + row * 4, 1, out + row * 4);
        } else if (memcmp(was + row * 4, now + row * 4, 12))
            Direction_Between(first, last, between, was + row * 4, now + row * 4, part, out + row * 4);
    }
}

const CaptureFrame *Smooth_Picture(float part)
{
    const Held *held, *before;
    int i, k;

    if (s_now < 0)
        return NULL;
    held = &s_held[s_now];
    before = &s_held[!s_now];
    if (!room_for(&s_picture, held->copy.used))
        return NULL;
    memcpy(s_picture.data, held->copy.data, held->copy.used);
    s_picture.used = held->copy.used;
    blend_quads(held, before, part);
    blend_cameras(held, before, part);
    warp(held, before, part);
    for (i = 0; s_constants_count && i < held->view_count; i++)
        if (s_old_view[i] >= 0)
            Lens_Between(&before->views[s_old_view[i]].lens, before->views[s_old_view[i]].rows, &held->views[i].lens,
                         held->views[i].rows, part, s_camera[i]);

    for (i = 0; i < s_constants_count; i++) {
        const Constants *c = &s_constants[i];
        const float *now = (const float *)(held->copy.data + c->at);
        const float *was = c->from == NOT_PAIRED ? now : (const float *)(before->copy.data + c->from);
        float *out = (float *)(s_picture.data + c->at);

        if (c->place == STAYS && c->from == NOT_PAIRED) {
            Pose_Seen(s_camera[c->view], &c->now, &c->now, NULL, 1.0f, out + MOVE_REGISTER * 4);
            continue;
        }
        for (k = 0; k < CAPTURE_CONSTANTS / 4 && now != was; k++) {
            if (!(k & 15) && !memcmp(&now[k], &was[k], 64)) {      /* most are as they were, all along */
                k += 15;
                continue;
            }
            if (memcmp(&now[k], &was[k], 4) == 0)
                continue;
            if (c->place != AS_NUMBERS && k >= MOVE_REGISTER * 4 && k < MOVE_REGISTER * 4 + 16)
                continue;
            if (c->how == SPINNING && k >= MOVE_REGISTER * 4 && k < MOVE_REGISTER * 4 + 16 && (k & 3) != 3)
                continue;
            if (isfinite(now[k]) && isfinite(was[k]))
                out[k] = was[k] + (now[k] - was[k]) * part;
        }
        if (c->from == NOT_PAIRED)
            for (k = 0; k < CAPTURE_CONSTANTS / 16; k++) {
                const Note *n = note_for(s_notes, now + k * 4, k);
                int j;
                if (n && n->now)
                    for (j = 0; j < 4; j++)
                        out[k * 4 + j] = n->was[j] + (now[k * 4 + j] - n->was[j]) * part;
            }
        if (c->place == THE_CAMERA)     /* exactly the camera, whatever it was paired with */
            for (k = 0; k < 16; k++)
                out[MOVE_REGISTER * 4 + k] = (float)s_camera[c->view][k];
        else if (c->place == STAYS)
            Pose_Seen(s_camera[c->view], &c->now, &c->now, NULL, 1.0f, out + MOVE_REGISTER * 4);
        else if (c->place == MOVES) {
            Pose_Seen(s_camera[c->view], &c->was, &c->now, &c->turn, part, out + MOVE_REGISTER * 4);
            blend_directions(c, was, now, part, out);
        }
    }
    for (i = 0; i < s_relaid_count; i++) {
        const float *now = (const float *)(held->copy.data + s_relaid[i].at);
        float *out = (float *)(s_picture.data + s_relaid[i].at);

        for (k = 0; k < 8; k++)
            out[k] = s_relaid[i].was[k] + (now[k] - s_relaid[i].was[k]) * part;
    }
    for (i = 0; i < s_shift_count; i++) {
        const Shifts *p = &s_shifts[i];
        uint32_t v;

        for (v = 0; v < p->vertices; v++) {
            const float *now = (const float *)(held->copy.data + p->at + v * p->stride);
            float *out = (float *)(s_picture.data + p->at + v * p->stride);

            for (k = 0; k < 3; k++)     /* back by what is left of the game frame's step */
                out[k] = now[k] - p->delta[k] * (1.0f - part);
        }
    }
    for (i = 0; i < s_positions_count; i++) {
        const Positions *p = &s_positions[i];
        uint32_t v;

        for (v = 0; v < p->vertices; v++) {
            const float *now = (const float *)(held->copy.data + p->at + v * p->stride);
            const float *was = (const float *)(before->copy.data + p->from + v * p->stride);
            float *out = (float *)(s_picture.data + p->at + v * p->stride);

            for (k = 0; k < 3; k++)     /* a position leads each vertex */
                out[k] = was[k] + (now[k] - was[k]) * part;
        }
    }
    for (i = 0; i < s_puff_count; i++) {
        const uint8_t *now = held->copy.data + s_puffs[i].at;
        const uint8_t *was = s_puffs[i].from == NOT_PAIRED ? NULL : before->copy.data + s_puffs[i].from;
        uint8_t *to = s_picture.data + s_puffs[i].at;
        int v;

        for (v = 0; v < 4; v++) {
            const float *a = (const float *)(now + v * PUFF_VERTEX), *across = (const float *)(now + (v ^ 2) * PUFF_VERTEX);
            float *out = (float *)(to + v * PUFF_VERTEX);

            for (k = 0; k < 3; k++) {
                float b = was ? ((const float *)(was + v * PUFF_VERTEX))[k] : (a[k] + across[k]) / 2;
                out[k] = b + (a[k] - b) * part;
            }
            /* how thick it is, a byte */
            if (was)
                to[v * PUFF_VERTEX + 27] = (uint8_t)(was[v * PUFF_VERTEX + 27] + (now[v * PUFF_VERTEX + 27] - was[v * PUFF_VERTEX + 27]) * part + .5f);
        }
    }
    if (!s_first) {                     /* what must happen once has happened */
        size_t at = 0;
        while (at + sizeof(CaptureRecord) <= s_picture.used) {
            CaptureRecord *r = (CaptureRecord *)(s_picture.data + at);
            if (r->type == CAPTURE_RESET || r->type == CAPTURE_SHOT)
                r->type = 0;
            at += sizeof *r + r->bytes;
        }
    }
    s_first = 0;
    return &s_picture;
}
