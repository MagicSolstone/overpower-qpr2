/* The light and shadows of a map of our own (and that its light stays off the menus), drawn by the real renderer and scenery code from
 * made-up frames in the game's order, and held against what the sun's rays say pixel by pixel:
 * the shadow of each quad's parts must be where they are, as dark as the sky's light alone
 * leaves it, and never on the quad itself. No game data. Run by test_quad_shadows.py. */
#include "vulkan/vk_renderer.c"
#include "smooth.h"
#include "own_ground.h"
#include "custom_tracks.h"
#include <unistd.h>

/* ---- the game, as far as the renderer asks it ---- */

static const char *map_file = "";       /* ground.tiles, or none */
static double eye_now[3];

void qpr2_trace_frame(void) { }
int xbox_translate_path(const char *wanted, HostPath *path, uint32_t size) { (void)wanted; (void)path; (void)size; return 0; }
int Replacements_Open(void) { return 0; }
int Replacements_Find(const uint8_t *data, size_t bytes, unsigned *width, unsigned *height, const uint32_t **pixels)
{
    (void)data; (void)bytes; (void)width; (void)height; (void)pixels;
    return 0;
}
int Cameras_Read(GameCamera *out) { out->object = 0x1000; memcpy(out->at, eye_now, sizeof eye_now); return 1; }
static float dim[3] = { 0.4f, 0.4f, 0.5f }, bright[3] = { 0.8f, 0.8f, 0.7f };
int Track_Light(float *ambient, float *sun)
{
    memcpy(ambient, dim, sizeof dim); memcpy(sun, bright, sizeof bright);
    return 1;
}
int Quads_Read(QuadPlace *out) { (void)out; return 0; }
static const char *map_folder;          /* a custom map's files, or none */
const char *CustomTracks_Files(void) { return map_folder; }
const char *OwnGround_Track(void) { return *map_file ? "Test" : NULL; }
int OwnGround_Behind(const OwnGround *g) { return strcmp(g->key, map_file) != 0; }
void OwnGround_Follow(OwnGround *g)
{
    if (!OwnGround_Behind(g))
        return;
    snprintf(g->key, sizeof g->key, "%s", map_file);
    Ground_Close(&g->grid);
    g->version++;
    if (*map_file && !Ground_Open(&g->grid, map_file)) { printf("no ground\n"); exit(3); }
}

static void failed(void) { printf("Vulkan failed\n"); exit(3); }

/* ---- a frame ---- */

#define WIDE 640
#define HIGH 480
enum { PLACED = 0x51, LIT, BENT };     /* the vertex shaders */
enum { BOX = 1, PLANE, PROP, FIRST_PASSING };

static uint8_t *records;
static size_t used;
static uint32_t passing_id;

static void put(uint32_t type, const void *head, size_t head_bytes, const void *data, size_t bytes)
{
    CaptureRecord r = { type, (uint32_t)((head_bytes + bytes + 3) & ~3u) };

    memcpy(records + used, &r, sizeof r);
    memcpy(records + used + sizeof r, head, head_bytes);
    if (bytes)
        memcpy(records + used + sizeof r + head_bytes, data, bytes);
    used += sizeof r + r.bytes;
}

static uint32_t put_blob(uint32_t id, uint32_t kind, const void *data, size_t bytes)
{
    CaptureBlob b = { id ? id : ++passing_id | BLOB_PASSING, kind };

    put(CAPTURE_BLOB, &b, sizeof b, data, bytes);
    return b.id;
}

typedef struct { float rows[16]; double eye[3], ahead[3], right[3], up[3], wide, high; } View;
typedef struct { double m[12]; } Place;

static double dot3(const double *a, const double *b) { return a[0] * b[0] + a[1] * b[1] + a[2] * b[2]; }
static void unit3(double *a) { double l = sqrt(dot3(a, a)); a[0] /= l; a[1] /= l; a[2] /= l; }
static void cross3(const double *a, const double *b, double *o)
{
    o[0] = a[1] * b[2] - a[2] * b[1]; o[1] = a[2] * b[0] - a[0] * b[2]; o[2] = a[0] * b[1] - a[1] * b[0];
}

static double zoom = 1.6, soft = 2.5;   /* pixels round an edge that may be either */
static View look_at(double ex, double ey, double ez, double x, double y, double z, double shape)
{
    View v = { { 0 }, { ex, ey, ez }, { x - ex, y - ey, z - ez }, { 0 }, { 0 }, 0, 0 };
    const double above[3] = { 0, 1, 0 };
    double near = 0.3, far = 3000, a = far / (far - near), b = -near * a;
    int k;

    unit3(v.ahead);
    cross3(above, v.ahead, v.right);
    unit3(v.right);
    cross3(v.ahead, v.right, v.up);
    v.high = zoom;
    v.wide = v.high / shape;
    for (k = 0; k < 3; k++) {
        v.rows[k] = (float)(v.wide * v.right[k]);
        v.rows[4 + k] = (float)(v.high * v.up[k]);
        v.rows[8 + k] = (float)(a * v.ahead[k]);
        v.rows[12 + k] = (float)v.ahead[k];
    }
    v.rows[3] = (float)(-v.wide * dot3(v.right, v.eye));
    v.rows[7] = (float)(-v.high * dot3(v.up, v.eye));
    v.rows[11] = (float)(b - a * dot3(v.ahead, v.eye));
    v.rows[15] = (float)-dot3(v.ahead, v.eye);
    return v;
}

static Place place_at(double x, double y, double z, double heading, double pitch, double scaled)
{
    double c = cos(heading), s = sin(heading), d = cos(pitch), e = sin(pitch);
    Place p = { { scaled * c, scaled * s * e, scaled * s * d, x, 0, scaled * d, scaled * -e, y, scaled * -s, scaled * c * e, scaled * c * d, z } };
    return p;
}

static const float fog_line[2] = { -1 / 400.0f, 1.5f };        /* from 200 to 600 metres */

static float painted;                   /* not 0: its colour comes by way of c101, this bright, as a tree's does */

/* A draw of `vertices` points of a blob, at `place`, in one colour. */
static CaptureDraw put_draw(const View *v, const uint32_t area[4], uint32_t shader, uint32_t blob, uint32_t vertices,
                            const Place *place, const float colour[3])
{
    static const uint32_t no_state[128];
    float k[CAPTURE_CONSTANTS / 16][4];
    CaptureDraw d;
    int i, j, m;

    memset(k, 0, sizeof k);
    for (i = 0; i < 4; i++)
        for (j = 0; j < 4; j++) {
            double sum = j == 3 ? v->rows[i * 4 + 3] : 0;
            for (m = 0; m < 3; m++)
                sum += v->rows[i * 4 + m] * place->m[m * 4 + j];
            k[96 + i][j] = (float)sum;
        }
    memcpy(k[101], dim, 12);
    if (painted)
        k[101][0] = k[101][1] = k[101][2] = painted, k[101][3] = 1;
    memcpy(k[102], bright, 12);
    memcpy(k[110], colour, 12);
    memcpy(k[186], fog_line, 8);
    memset(&d, 0, sizeof d);
    d.target.color = 0x100;
    d.target.depth = 0x200;
    d.target.width = WIDE;
    d.target.height = HIGH;
    memcpy(d.viewport, area, 16);
    d.vertex_shader = shader;
    d.primitive = 5;
    d.count = d.vertices = vertices;
    d.stream_blob[0] = blob;
    d.stream_stride[0] = 12;
    d.constants_blob = put_blob(0, BLOB_DATA, k, sizeof k);
    d.stage_state_blob = put_blob(0, BLOB_DATA, no_state, sizeof no_state);
    d.depth_test = d.depth_write = 1;
    d.depth_func = 0x203;
    d.color_write = 0x01010101;
    d.fog_enable = 1;
    d.fog_color = 0xFF808890u;
    return d;
}

static const float box_points[108] = {
#define FACE(a, b, c, d) a, b, c, a, c, d
#define P(x, y, z) x * 0.5f, y * 0.5f, z * 0.5f
    FACE(P(-1, -1, -1), P(-1, 1, -1), P(1, 1, -1), P(1, -1, -1)), FACE(P(-1, -1, 1), P(1, -1, 1), P(1, 1, 1), P(-1, 1, 1)),
    FACE(P(-1, -1, -1), P(-1, -1, 1), P(-1, 1, 1), P(-1, 1, -1)), FACE(P(1, -1, -1), P(1, 1, -1), P(1, 1, 1), P(1, -1, 1)),
    FACE(P(-1, 1, -1), P(-1, 1, 1), P(1, 1, 1), P(1, 1, -1)), FACE(P(-1, -1, -1), P(1, -1, -1), P(1, -1, 1), P(-1, -1, 1)) };
static const float plane_points[18] = { -64, 0, -64, -64, 0, 64, 64, 0, 64, -64, 0, -64, 64, 0, 64, 64, 0, -64 };

/* The parts of a quad: a body, and a rider's arm out to one side. Each is a box of its own size. */
typedef struct { double at[3], heading, pitch; } Quad;
static const double part_size[2][3] = { { 1.0, 0.9, 1.9 }, { 1.5, 0.25, 0.3 } }, part_at[2][3] = { { 0, 0, 0 }, { 0.5, 1.0, -0.2 } };

static Place part_place(const Quad *q, int part)
{
    Place whole = place_at(q->at[0], q->at[1], q->at[2], q->heading, q->pitch, 1), p;
    int i, k;

    for (i = 0; i < 3; i++) {
        p.m[i * 4 + 3] = whole.m[i * 4 + 3];
        for (k = 0; k < 3; k++) {
            p.m[i * 4 + k] = whole.m[i * 4 + k] * part_size[part][k];
            p.m[i * 4 + 3] += whole.m[i * 4 + k] * part_at[part][k];
        }
    }
    return p;
}

static float sand[3] = { 0.8f, 0.7f, 0.5f };       /* the ground where the game draws it */
static const float red[3] = { 1, 0, 0 }, green[3] = { 0, 0.6f, 0 };

static const Place no_place = { { 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0 } };

static void put_quad(const View *v, const uint32_t area[4], const Quad *q, int bones)
{
    CaptureDraw d;
    Place p = part_place(q, 0);

    d = put_draw(v, area, LIT, BOX, 36, &p, red);
    put(CAPTURE_DRAW, &d, sizeof d, NULL, 0);
    p = part_place(q, 1);               /* its points sent again each frame, as a bent model's are */
    if (bones) {                        /* its place is in the constants its points pick, the matrix being the camera's */
        float points[108], (*k)[4];
        Place whole = place_at(q->at[0], q->at[1], q->at[2], q->heading, q->pitch, 1);
        int i;
        for (i = 0; i < 108; i++)
            points[i] = (float)(box_points[i] * part_size[1][i % 3] + part_at[1][i % 3]);
        d = put_draw(v, area, BENT, put_blob(0, BLOB_VERTICES, points, sizeof points), 36, &no_place, red);
        k = (float (*)[4])(records + used - 128 * 4 - sizeof(CaptureBlob) - sizeof(CaptureRecord) - CAPTURE_CONSTANTS);
        for (i = 0; i < 12; i++)
            k[30 + i / 4][i % 4] = (float)whole.m[i];
    } else {
        d = put_draw(v, area, PLACED, put_blob(0, BLOB_VERTICES, box_points, sizeof box_points), 36, &p, red);
    }
    put(CAPTURE_DRAW, &d, sizeof d, NULL, 0);
}

typedef struct { int quads_last, ground_of_the_games, prop, bones, sign, unseen, posts, carded, pieces, sheet; } How;
static double between[3];                /* how far the quads have gone on from where the game drew them */

/* A rider the game shows on a card: the quad is drawn close up on the screen's own target, as wide as the view, which is
 * cleared again before the frame (`carded` 1; 2: not in this frame), and the
 * card, solid, faces the camera in its place, `between` farther on. */
static void put_carded(const View *v, const uint32_t area[4], const Quad *q, int bones, int drawn)
{
    static const float none[16] = { 0 };
    double keep_zoom = zoom;
    float card[12];
    CaptureDraw d;
    View close;
    int c;

    if (drawn) {
        CaptureClear clear = { { 0x100, 0x200, WIDE, HIGH }, 0xF1, 0xFF204060u, { 0, 0, WIDE, HIGH } };
        zoom = 5;
        close = look_at(v->eye[0], v->eye[1], v->eye[2], q->at[0], q->at[1] + 0.3, q->at[2], 1);
        zoom = keep_zoom;
        put(CAPTURE_VIEW, close.rows, sizeof close.rows, NULL, 0);
        put_quad(&close, area, q, bones);
        put(CAPTURE_VIEW, none, sizeof none, NULL, 0);
        put(CAPTURE_CLEAR, &clear, sizeof clear, NULL, 0);
    }
    for (c = 0; c < 12; c++) {
        double x = c / 3 == 1 || c / 3 == 2 ? 1.2 : -1.2, y = c / 3 > 1 ? 1.2 : -1.2;
        card[c] = (float)(q->at[c % 3] + between[c % 3] + (c % 3 == 1 ? 0.3 : 0) + x * v->right[c % 3] + y * v->up[c % 3]);
    }
    d = put_draw(v, area, PLACED, put_blob(0, BLOB_VERTICES, card, sizeof card), 4, &no_place, red);
    d.primitive = 6;
    put(CAPTURE_DRAW, &d, sizeof d, NULL, 0);
}

static void put_view(const View *v, const uint32_t area[4], const Quad *q, int quads, How how)
{
    Place sky = { { 20, 0, 0, v->eye[0], 0, 20, 0, v->eye[1], 0, 0, 20, v->eye[2] } };
    CaptureDraw d;
    int i;

    if (how.carded)
        for (i = 0; i < quads; i++)
            put_carded(v, area, &q[i], how.bones, how.carded == 1);
    if (how.unseen || how.carded)
        quads = 0;
    if (!how.quads_last)
        for (i = 0; i < quads; i++) {
            Place body = part_place(&q[i], 0);
            int k, n;

            for (n = 0; n < how.pieces; n++) {          /* within it, all of them drawn before what is seen of it */
                Place p = body;
                for (k = 0; k < 3; k++) {
                    p.m[k * 4 + 3] += p.m[k * 4 + n % 3] * (n * 0.002 - 0.2);
                    p.m[k * 4] *= 0.1; p.m[k * 4 + 1] *= 0.1; p.m[k * 4 + 2] *= 0.1;
                }
                d = put_draw(v, area, LIT, BOX, 36, &p, red);
                put(CAPTURE_DRAW, &d, sizeof d, NULL, 0);
            }
            put_quad(v, area, &q[i], how.bones);
        }
    d = put_draw(v, area, PLACED, BOX, 3, &sky, green);
    d.depth_write = 0;
    d.count = 0;
    put(CAPTURE_DRAW, &d, sizeof d, NULL, 0);
    d = put_draw(v, area, PLACED, PLANE, 0, &no_place, green);     /* brings the camera */
    put(CAPTURE_DRAW, &d, sizeof d, NULL, 0);
    if (how.ground_of_the_games) {
        Place tile = { { 1, 0, 0, floor(q->at[0] / 64) * 64, 0, 1, 0, 0, 0, 0, 1, floor(q->at[2] / 64) * 64 } };
        d = put_draw(v, area, LIT, PLANE, 6, &tile, sand);
        put(CAPTURE_DRAW, &d, sizeof d, NULL, 0);
    }
    if (how.prop) {                     /* it stands beside where the quad comes by */
        Place p = place_at(500, 0.5, -298.4, 0, 0, 1);
        d = put_draw(v, area, LIT, PROP, 36, &p, green);
        put(CAPTURE_DRAW, &d, sizeof d, NULL, 0);
    }
    for (i = 0; i < how.posts; i++) {   /* a row of posts, all of one model */
        Place p = place_at(500 + 3 * i, 0.5, -298.4, 0, 0, 1);
        d = put_draw(v, area, LIT, PROP, 36, &p, green);
        put(CAPTURE_DRAW, &d, sizeof d, NULL, 0);
    }
    if (how.quads_last)
        for (i = 0; i < quads; i++)
            put_quad(v, area, &q[i], how.bones);
    if (how.sign)                       /* over a rider's head, turned to the camera; solid, and all but clear here */
        for (i = 0; i < quads; i++) {
            float card[12];
            int c;
            for (c = 0; c < 12; c++) {
                double x = c / 3 == 1 || c / 3 == 2 ? 1.5 : -1.5, y = c / 3 > 1 ? 1.5 : -1.5;
                card[c] = (float)(q[i].at[c % 3] + (c % 3 == 1 ? 2.9 : 0) + x * v->right[c % 3] + y * v->up[c % 3]);
            }
            d = put_draw(v, area, PLACED, put_blob(0, BLOB_VERTICES, card, sizeof card), 4, &no_place, green);
            d.primitive = 6;
            d.blend = 1; d.blend_source = 0; d.blend_dest = 1;
            put(CAPTURE_DRAW, &d, sizeof d, NULL, 0);
        }
    if (how.sheet) {                    /* a boost's: over the whole screen, as solid as a quad, in eight strips; all clear here */
        static const View flat = { { 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1 } };
        for (i = 0; i < 8; i++) {
            float strip[18 * 3];
            int c;
            for (c = 0; c < 18; c++) {
                strip[c * 3] = (float)(c / 2) / 4 - 1;
                strip[c * 3 + 1] = 1 - (float)(i + (c & 1)) / 4;
                strip[c * 3 + 2] = 0;
            }
            d = put_draw(&flat, area, PLACED, put_blob(0, BLOB_VERTICES, strip, sizeof strip), 18, &no_place, green);
            d.primitive = 6;
            d.blend = 1; d.blend_source = 0; d.blend_dest = 1;
            put(CAPTURE_DRAW, &d, sizeof d, NULL, 0);
        }
    }
}

static void begin_records(int first)
{
    used = 0;
    passing_id = FIRST_PASSING;
    if (first)
        put(CAPTURE_RESET, "", 0, NULL, 0);
    put_blob(BOX, BLOB_VERTICES, box_points, sizeof box_points);
    put_blob(PLANE, BLOB_VERTICES, plane_points, sizeof plane_points);
    put_blob(PROP, BLOB_VERTICES, box_points, sizeof box_points);
    {
        CaptureClear c = { { 0x100, 0x200, WIDE, HIGH }, 0xF1, 0xFF204060u, { 0, 0, WIDE, HIGH } };
        put(CAPTURE_CLEAR, &c, sizeof c, NULL, 0);
    }
}

static float lights[3];                 /* where a quad has its headlights; 0s: it has none */
static int games_track;                 /* the quads come as they do on the game's own tracks */

static void play(const Quad *q, int quads)
{
    size_t at = 0;

    if (quads) {
        QuadPlace places[GAME_QUADS];
        for (int i = 0; i < quads; i++) {
            Place p = place_at(q[i].at[0], q[i].at[1], q[i].at[2], q[i].heading, q[i].pitch, 1);
            QuadPlace one = { { (float)p.m[3], (float)p.m[7], (float)p.m[11] }, { (float)p.m[2], (float)p.m[6], (float)p.m[10] },
                              { (float)p.m[1], (float)p.m[5], (float)p.m[9] }, !i, 0, 0x5000u + 0x100u * i };
            for (int k = 0; k < 3; k++) {       /* a picture between two frames: all the game drew was there */
                one.drawn[k] = one.at[k];
                one.at[k] += (float)between[k];
                one.lamp[k] = lights[k];
            }
            places[i] = one;
        }
        put(games_track ? CAPTURE_RIDERS : CAPTURE_QUADS, places, quads * sizeof *places, NULL, 0);
    }
    VkRenderer_BeginFrame();
    VkRenderer_TakeQuads(records, used);
    while (at < used) {
        const CaptureRecord *r = (const CaptureRecord *)(records + at);
        VkRenderer_Record(r->type, r + 1, r->bytes);
        at += sizeof *r + r->bytes;
    }
    VkRenderer_EndFrame();
}

/* ---- what should be seen ---- */

static int in_box(const Place *p, const double from[3], const double way[3], double low, double *hit)
{
    double enter = -1e30, leave = 1e30;
    int k, i;

    for (k = 0; k < 3; k++) {           /* its sides, by the box's own axes */
        double size = 0, a = 0, b = 0;
        for (i = 0; i < 3; i++) {
            size += p->m[i * 4 + k] * p->m[i * 4 + k];
            a += p->m[i * 4 + k] * (from[i] - p->m[i * 4 + 3]);
            b += p->m[i * 4 + k] * way[i];
        }
        a /= size;
        b /= size;
        if (fabs(b) < 1e-12) {
            if (fabs(a) > 0.5) return 0;
            continue;
        }
        double t0 = (-0.5 - a) / b, t1 = (0.5 - a) / b;
        enter = fmax(enter, fmin(t0, t1));
        leave = fmin(leave, fmax(t0, t1));
    }
    *hit = enter;
    return leave > fmax(enter, low);
}

/* 1 on a quad, 2 the ground in a quad's shadow, 3 the ground in the light, 0 near an edge or neither. */
static int truth(const View *v, const uint32_t area[4], int px, int py, const Quad *q, int quads, double ground, double *away)
{
    int seen[5], n, i, part;
    static const double off[5][2] = { { 0, 0 }, { -1, 0 }, { 1, 0 }, { 0, -1 }, { 0, 1 } };
    const double to_sun[3] = { sun_way[0], sun_way[1], sun_way[2] };

    for (n = 0; n < 5; n++) {
        double x = ((px + 0.5 + off[n][0] * soft - area[0]) / area[2] * 2 - 1) / v->wide, y = (1 - (py + 0.5 + off[n][1] * soft - area[1]) / area[3] * 2) / v->high;
        double way[3], at[3], t, best = 1e30;
        for (i = 0; i < 3; i++)
            way[i] = v->ahead[i] + x * v->right[i] + y * v->up[i];
        seen[n] = 0;
        if (way[1] < 0) {
            best = (ground - v->eye[1]) / way[1];
            seen[n] = 3;
            if (!n) *away = best;
            for (i = 0; i < 3; i++)
                at[i] = v->eye[i] + best * way[i];
        }
        for (i = 0; i < quads; i++)
            for (part = 0; part < 2; part++) {
                Place p = part_place(&q[i], part);
                if (in_box(&p, v->eye, way, 0, &t) && t < best) {
                    best = t;
                    seen[n] = 1;
                }
            }
        for (i = 0; seen[n] == 3 && i < quads; i++)
            for (part = 0; part < 2; part++) {
                Place p = part_place(&q[i], part);
                if (in_box(&p, at, to_sun, 0, &t)) {
                    seen[n] = 2;
                }
            }
    }
    for (n = 1; n < 5; n++)
        if (seen[n] != seen[0])
            return 0;
    return seen[0];
}

static uint8_t *picture_back, *plain_back;
static int bad;

static void read_back(uint8_t *into)
{
    FILE *f;

    if (!VkRenderer_Save("shadow.bmp") || !(f = fopen("shadow.bmp", "rb"))) { printf("no picture\n"); exit(3); }
    if (fread(into, 1, 54 + WIDE * HIGH * 4, f) != 54 + WIDE * HIGH * 4) exit(3);
    fclose(f);
}

static void keep(const char *name)
{
    char path[600];

    if (getenv("QPR2_TEST_PICTURES")) {
        snprintf(path, sizeof path, "%s/%s.bmp", getenv("QPR2_TEST_PICTURES"), name);
        VkRenderer_Save(path);
    }
}

/* Holds one view against the truth, `plain_back` being the same without the quads' shadows. */
static void check(const char *what, const View *v, const uint32_t area[4], const Quad *q, int quads, double ground, double fades)
{
    long shaded = 0, lit = 0, quad = 0, wrong_shaded = 0, wrong_lit = 0, wrong_quad = 0;
    double flat = sun_way[1], worst = 0;
    int px, py, k, ok;

    for (py = (int)area[1]; py < (int)(area[1] + area[3]); py++)
        for (px = (int)area[0]; px < (int)(area[0] + area[2]); px++) {
            const uint8_t *c = picture_back + 54 + 4 * (py * WIDE + px), *b = plain_back + 54 + 4 * (py * WIDE + px);
            double away = 0, off = 0;
            int is = truth(v, area, px, py, q, quads, ground, &away);

            for (k = 0; k < 3; k++) {
                double left = is == 2 ? dim[2 - k] / (dim[2 - k] + bright[2 - k] * flat) : 1, fog = (0xFF808890u >> 8 * k & 255), clear;
                clear = fmin(1, fmax(0, away * fog_line[0] + fog_line[1]));
                left = 1 - (1 - left) * fades;
                /* the fog before it is not darkened */
                off = fmax(off, fabs(c[k] - (is == 2 ? b[k] * left + fog * (1 - clear) * (1 - left) : b[k])));
            }
            if (is == 1) { quad++; wrong_quad += c[2] < 250 || c[1] > 5; }
            if (is == 2) { shaded++; wrong_shaded += off > 6; worst = fmax(worst, off); }
            if (is == 3) { lit++; wrong_lit += off > 3; }
        }
    ok = shaded > 150 && quad > 50 && lit > 5000 && wrong_shaded <= shaded / 50 && wrong_lit <= 20 && !wrong_quad;
    printf("%s: %ld pixels in the shadow, %ld of them wrong; %ld in the light, %ld wrong; %ld on the quad, %ld wrong%s\n",
           what, shaded, wrong_shaded, lit, wrong_lit, quad, wrong_quad, ok ? "" : "  WRONG");
    bad += !ok;
}

static const uint32_t whole[4] = { 0, 0, WIDE, HIGH };

static void one(const char *what, View v, const Quad *q, int quads, double ground, How how, double fades)
{
    int turn, i;

    memcpy(eye_now, v.eye, sizeof eye_now);
    for (turn = 0; turn < 2; turn++) {
        begin_records(0);
        put_view(&v, whole, q, quads, how);
        play(q, turn ? quads : 0);
        read_back(turn ? picture_back : plain_back);
    }
    for (i = 0; what[i] && what[i] != ':'; i++)
        ;
    {   char name[80]; snprintf(name, sizeof name, "%.*s", i, what); keep(name); }
    check(what, &v, whole, q, quads, ground, fades);
}

/* A rider on a card: the shadow on the ground is that of the quad where it is now, of its own shape, and the card has none.
 * What the card covers is left out, as the quad itself is drawn smaller than it. */
static void carded(const char *what, View v, const Quad *q, int bones, int later, double farther)
{
    long shaded = 0, lit = 0, wrong_shaded = 0, wrong_lit = 0;
    Quad now_at = *q;
    int turn, x, y, k;

    between[0] = farther;
    between[2] = -farther / 2;
    now_at.at[0] += between[0];
    now_at.at[2] += between[2];
    memcpy(eye_now, v.eye, sizeof eye_now);
    for (turn = 0; turn < 3 + later; turn++) {
        How how = { 0, 1, 0, bones };
        how.carded = turn > 2 ? 2 : 1;
        if (turn > 2)
            usleep(300000);             /* longer than a quad that blinks keeps its shadow */
        begin_records(0);
        put_view(&v, whole, q, 1, how);
        play(q, turn ? 1 : 0);
        if (turn < 1) read_back(plain_back);
    }
    read_back(picture_back);
    keep(what);
    for (y = 0; y < HIGH; y++)
        for (x = 0; x < WIDE; x++) {
            const uint8_t *c = picture_back + 54 + 4 * (y * WIDE + x), *b = plain_back + 54 + 4 * (y * WIDE + x);
            double away, off = 0;
            int is = truth(&v, whole, x, y, &now_at, 1, 0, &away);

            if (b[2] > 250 && b[1] < 5)
                continue;
            for (k = 0; k < 3; k++)
                off = fmax(off, fabs(c[k] - (is == 2 ? b[k] * dim[2 - k] / (dim[2 - k] + bright[2 - k] * sun_way[1]) : b[k])));
            if (is == 2) { shaded++; wrong_shaded += off > 6; }
            if (is == 3) { lit++; wrong_lit += off > 3; }
        }
    k = shaded < 150 || lit < 5000 || wrong_shaded > shaded / 50 || wrong_lit > 20;
    printf("%s: %ld pixels in the shadow, %ld of them wrong; %ld in the light, %ld wrong%s\n", what, shaded, wrong_shaded, lit, wrong_lit,
           k ? "  WRONG" : "");
    bad += k;
    between[0] = between[2] = 0;
}

/* The game's vertex shaders are programs of its own; these two do what matters of them. */
static void make_shaders(void)
{
    static const char code[] =
        "ByteAddressBuffer vertex_data : register(t0);\n"
        "cbuffer VshConstants : register(b0) { float4 k[192]; };\n"
        "cbuffer Draw : register(b1) { uint4 stream_at[2]; uint4 stream_stride[2]; float4 screen; float4 alpha; float4 uv[4]; float4 fog_setup; float4 fog_color; };\n"
        "struct Out { float4 pos : SV_Position; float4 d0 : COLOR0; float4 d1 : COLOR1; float4 t[4] : TEXCOORD0; float fog : FOG; };\n"
        "Out main(uint id : SV_VertexID) {\n"
        "  float4 v = float4(asfloat(vertex_data.Load3(stream_at[0].x + id * stream_stride[0].x)), 1);\n"
        "  if (bent) v = float4(dot(v, k[30]), dot(v, k[31]), dot(v, k[32]), 1);\n"
        "  float4 c = float4(dot(v, k[96]), dot(v, k[97]), dot(v, k[98]), dot(v, k[99]));\n"
        "  float3 s = c.xyz / c.w * k[58].xyz + k[59].xyz;\n"
        "  Out o;\n"
        "  o.pos = float4(((s.x - screen.x) / screen.z * 2 - 1) * c.w, (1 - (s.y - screen.y) / screen.w * 2) * c.w, s.z / 16777215.0 * c.w, c.w);\n"
        "  o.d0 = float4(k[110].rgb * (k[101].w > 0 ? k[101].rgb : 1), 1); o.d1 = 0; o.t[0] = o.t[1] = o.t[2] = o.t[3] = float4(0, 0, 0, 1);\n"
        "  o.fog = k[110].g > 0.1 ? c.w * k[186].x + k[186].y : 1;\n"
        "  return o;\n}\n";
    static char whole_code[4096];
    int i;

    for (i = 0; i < 3; i++) {
        Shader *s = &shaders[shader_count++];
        s->handle = PLACED + (uint32_t)i;
        s->length = 3;
        s->declaration[0] = 1u << 29;
        s->declaration[1] = 2u << 29 | 0x32 << 16;
        s->declaration[2] = 0xFFFFFFFFu;
        snprintf(whole_code, sizeof whole_code, "static const bool bent = %s;\n%s", i == 2 ? "true" : "false", code);
        s->module = make_module(whole_code, 0);
        s->world = 1;
        s->lit = i > 0;
        s->bends = i == 2;
        s->places = i != 2;
    }
}

static void smooth_test(void)
{
    static uint32_t data[2][64];
    CaptureFrame f[2];
    const CaptureFrame *p;
    int i;

    for (i = 0; i < 2; i++) {
        CaptureRecord r = { CAPTURE_QUADS, 2 * sizeof(QuadPlace) };
        /* the other order in each frame: they are told apart by body */
        QuadPlace a = { { 100.0f + i, 5, 0 }, { 0, 0, 1 }, { 0, 1, 0 }, 1, 0, 0x5000 }, b = { { 50.0f - i * 20, 5, 0 }, { 0, 0, 1 }, { 0, 1, 0 }, 0, 7, 0x6000 };
        memcpy(data[i], &r, sizeof r);
        memcpy((char *)data[i] + sizeof r, i ? &a : &b, sizeof a);
        memcpy((char *)data[i] + sizeof r + sizeof a, i ? &b : &a, sizeof a);
        f[i].data = (uint8_t *)data[i];
        f[i].used = f[i].room = sizeof r + 2 * sizeof a;
        Smooth_Take(&f[i]);
    }
    p = Smooth_Picture(0.25f);
    VkRenderer_TakeQuads(p->data, p->used);
    printf("a quarter of the way: %.2f (100.25), and one put back on the track: %.2f (30)\n", frame_quads[0].at[0], frame_quads[1].at[0]);
    bad += frame_quad_count != 2 || fabsf(frame_quads[0].at[0] - 100.25f) > 1e-3f || fabsf(frame_quads[1].at[0] - 30) > 1e-3f;
}

/* The track's own light: on the ground, the quads and what is behind them in a race, and on nothing of the
 * display or of a picture that has no sky, as the menus' have not. */
static void track_light_test(const Quad *q)
{
    static const float scene[3] = { 0.5f, 0.75f, 1.5f }, night[3] = { 0.2f, 0.25f, 0.5f }, none[3] = { 1, 1, 1 };
    static const char *const name[3] = { "race", "race in split screen", "menu" };
    View v = look_at(503, 3.4, -306, 500, 0.2, -300, 640.0 / 480), flat;
    int kind, turn, x, y, k;

    memset(&flat, 0, sizeof flat);      /* the display: no perspective */
    flat.rows[0] = flat.rows[5] = flat.rows[15] = 1;
    flat.rows[11] = 0.5f;
    memcpy(eye_now, v.eye, sizeof eye_now);
    for (kind = 0; kind < 3; kind++) {
        long wrong[4] = { 0 }, all[4] = { 0 };
        for (turn = 0; turn < 2; turn++) {
            int half, halves = kind == 1 ? 2 : 1;
            VkRenderer_SetTrackLight(turn ? scene : none, turn ? night : none);
            begin_records(0);
            for (half = 0; half < halves; half++) {
                const uint32_t area[4] = { 0, (uint32_t)(half * HIGH / 2), WIDE, (uint32_t)(HIGH / halves) };
                /* two panels: one solid, one half see-through */
                const Place solid = { { 0.4, 0, 0, -0.6, 0, 0.4, 0, 0, 0, 0, 0, 0 } }, half_seen = { { 0.4, 0, 0, 0.6, 0, 0.4, 0, 0, 0, 0, 0, 0 } };
                CaptureDraw d;
                if (half) {
                    CaptureClear c = { { 0x100, 0x200, WIDE, HIGH }, 0x01, 0, { 0, HIGH / 2, WIDE, HIGH / 2 } };
                    put(CAPTURE_CLEAR, &c, sizeof c, NULL, 0);
                }
                if (kind < 2)
                    put_view(&v, area, q, 1, (How){ 0, 1, 0, 0 });
                else
                    put_quad(&v, area, q, 0);           /* a model turning in a menu */
                d = put_draw(&flat, area, PLACED, BOX, 36, &solid, green);
                d.depth_test = d.depth_write = d.fog_enable = 0;
                d.blend = 1; d.blend_source = 1; d.blend_dest = 0;
                put(CAPTURE_DRAW, &d, sizeof d, NULL, 0);
                d = put_draw(&flat, area, PLACED, BOX, 6, &half_seen, green);
                d.depth_test = d.depth_write = d.fog_enable = 0;
                d.blend = 1; d.blend_source = 1; d.blend_dest = 1;      /* added to what is there */
                put(CAPTURE_DRAW, &d, sizeof d, NULL, 0);
            }
            play(q, 0);
            read_back(turn ? picture_back : plain_back);
            if (turn) keep(name[kind]);
        }
        for (y = 0; y < HIGH; y++)
            for (x = 0; x < WIDE; x++) {
                const uint8_t *a = plain_back + 54 + 4 * (y * WIDE + x), *b = picture_back + 54 + 4 * (y * WIDE + x);
                int half = kind == 1 && y >= HIGH / 2, high = kind == 1 ? HIGH / 2 : HIGH, in = y - half * (HIGH / 2);
                int row = in > high * 0.42 && in < high * 0.58, edge = abs(in - (int)(high * 0.4)) <= high * 0.021 || abs(in - (int)(high * 0.6)) <= high * 0.021;
                int solid = x > 70 && x < 186, seen = x > 454 && x < 570, near_one = (x > 58 && x < 198) || (x > 442 && x < 582), is;
                double off = 0;
                if (near_one && (edge || (row && !solid && !seen))) continue;
                is = row && solid ? 0 : row && seen ? 1 : a[0] == 0x60 && a[1] == 0x40 && a[2] == 0x20 ? 3 : 2;
                for (k = 0; k < 3; k++) {
                    double under = is == 1 ? a[k] - 255 * green[2 - k] : a[k];
                    double by = kind == 2 || is == 0 ? 1 : scene[2 - k];
                    if (is == 1 && a[k] == 255) continue;
                    off = fmax(off, fabs(fmin(255, fmin(255, under * by) + (a[k] - under)) - b[k]));
                }
                all[is]++;
                wrong[is] += off > 2.5;
            }
        printf("a track's light in a %s: %ld of %ld wrong on the panel, %ld of %ld through it, %ld of %ld on the scene, %ld of %ld on the sky%s\n", name[kind],
               wrong[0], all[0], wrong[1], all[1], wrong[2], all[2], wrong[3], all[3],
               wrong[0] + wrong[1] + wrong[2] + wrong[3] > 40 || !all[0] || !all[1] || !all[2] || !all[3] ? "  WRONG" : "");
        bad += wrong[0] + wrong[1] + wrong[2] + wrong[3] > 40 || !all[0] || !all[1] || !all[2] || !all[3];
    }
    VkRenderer_SetTrackLight(NULL, NULL);
}

/* A sky, trees and dust on a map with a night of its own: the sky is dark however much is drawn over it, a fade that writes
 * depth included, a tree is as dark as the ground's light is, and dust is left as it is. */
static void night_test(void)
{
    static const float grey[3] = { 0.4f, 0.4f, 0.4f }, black[3] = { 0, 0, 0 }, sky[3] = { 0.2f, 0.25f, 0.5f }, paint[3] = { 0.3f, 0.4f, 0.6f }, none[3] = { 1, 1, 1 };
    const uint32_t whole[4] = { 0, 0, WIDE, HIGH };
    static const char *const name[3] = { "the sky", "a tree", "dust" };
    static const int px[3] = { 320, 247, 393 }, py[3] = { 60, 240, 240 };
    View v = look_at(0, 2, 0, 0, 2, 10, 640.0 / 480), flat;
    int fade, i, k;

    memset(&flat, 0, sizeof flat);
    flat.rows[0] = flat.rows[5] = flat.rows[15] = 1;
    flat.rows[11] = 0.5f;
    memcpy(eye_now, v.eye, sizeof eye_now);
    for (fade = 0; fade < 2; fade++) {
        Place dome = place_at(0, 2, 0, 0, 0, 200), tree = place_at(-1.9, 2, 10, 0, 0, 1.5), dust = place_at(1.9, 2, 10, 0, 0, 1.5);
        Place card = { { 4, 0, 0, 0, 0, 4, 0, 0, 0, 0, 0, 0 } };
        CaptureDraw d;

        VkRenderer_SetTrackLight(none, sky);
        VkRenderer_SetTrackPaint(paint);
        begin_records(0);
        painted = 1;
        d = put_draw(&v, whole, PLACED, BOX, 36, &dome, grey);
        d.depth_write = d.fog_enable = 0;
        put(CAPTURE_DRAW, &d, sizeof d, NULL, 0);
        painted = 1.99f;
        d = put_draw(&v, whole, PLACED, BOX, 36, &tree, grey);
        put(CAPTURE_DRAW, &d, sizeof d, NULL, 0);
        painted = 1;
        d = put_draw(&v, whole, PLACED, BOX, 36, &dust, grey);
        put(CAPTURE_DRAW, &d, sizeof d, NULL, 0);
        painted = 0;
        if (fade) {                     /* as the game's is when a rider is put back: it writes depth, over all of it */
            d = put_draw(&flat, whole, PLACED, BOX, 36, &card, black);
            d.fog_enable = 0;
            d.blend = 1; d.blend_source = 1; d.blend_dest = 1;
            put(CAPTURE_DRAW, &d, sizeof d, NULL, 0);
        }
        play(NULL, 0);
        read_back(picture_back);
        keep(fade ? "night fade" : "night");
        for (i = 0; i < 3; i++) {
            const uint8_t *c = picture_back + 54 + 4 * (py[i] * WIDE + px[i]);
            double off = 0;
            for (k = 0; k < 3; k++)
                off = fmax(off, fabs(c[2 - k] - 255 * 0.4 * (i == 0 ? sky[k] : i == 1 ? 1.99 * paint[k] : 1)));
            printf("%s at night%s: %d %d %d%s\n", name[i], fade ? ", in a fade" : "", c[2], c[1], c[0], off > 2.5 ? "  WRONG" : "");
            bad += off > 2.5;
        }
    }
    VkRenderer_SetTrackLight(NULL, NULL);
    VkRenderer_SetTrackPaint(NULL);
}

/* What the haze on a large map is worked out from is the same whether a rider, lying at an angle, is drawn before what shows the camera, after
 * it, or with nothing to show it at all. */
static void lost_camera_test(void)
{
    const uint32_t whole[4] = { 0, 0, WIDE, HIGH };
    View v = look_at(503, 60, -306, 560, 20, -200, 640.0 / 480), flat;
    Place sky = { { 20, 0, 0, v.eye[0], 0, 20, 0, v.eye[1], 0, 0, 20, v.eye[2] } }, rider = place_at(506, 58, -299, 0.7, 1.9, 1);
    Place panel = { { 0.4, 0, 0, -0.6, 0, 0.4, 0, 0, 0, 0, 0, 0 } };
    AtmoView first = { 0 };
    int way, n, i;

    memset(&flat, 0, sizeof flat);
    flat.rows[0] = flat.rows[5] = flat.rows[15] = 1;
    flat.rows[11] = 0.5f;
    memcpy(eye_now, v.eye, sizeof eye_now);
    VkRenderer_SetLook("atmosphere", 2);
    VkRenderer_SetLook("sky", 2);
    for (way = 0; way < 3; way++) {
        const AtmoView *got = &atmo.views[0];
        double off = 0;
        for (n = 0; n < (way ? 3 : 40); n++) {          /* it takes a while to be sure of a camera */
            CaptureDraw d, camera, body;
            begin_records(0);
            d = put_draw(&v, whole, PLACED, BOX, 3, &sky, green);
            d.depth_write = 0;
            d.count = 0;
            put(CAPTURE_DRAW, &d, sizeof d, NULL, 0);
            camera = put_draw(&v, whole, PLACED, PLANE, 0, &no_place, green);
            {
                const float from = 200, to = 600;
                camera.fog_mode = 3;
                memcpy(&camera.fog_start, &from, 4);
                memcpy(&camera.fog_end, &to, 4);
            }
            body = put_draw(&v, whole, LIT, BOX, 36, &rider, red);
            body.fog_enable = 0;
            if (way == 1 || way == 2) put(CAPTURE_DRAW, &body, sizeof body, NULL, 0);
            if (way < 2) put(CAPTURE_DRAW, &camera, sizeof camera, NULL, 0);
            if (!way) put(CAPTURE_DRAW, &body, sizeof body, NULL, 0);
            d = put_draw(&flat, whole, PLACED, BOX, 36, &panel, green);
            d.depth_test = d.depth_write = d.fog_enable = 0;
            d.blend = 1; d.blend_source = 1; d.blend_dest = 0;
            put(CAPTURE_DRAW, &d, sizeof d, NULL, 0);
            play(NULL, 0);
        }
        if (!way)
            first = *got;
        for (i = 0; i < 16; i++)        /* metres, where the camera stands: far from the middle of the map */
            off = fmax(off, fabs(got->rows[i / 4][i % 4] - v.rows[i]));
        off = fmax(off, fmax(fabs(got->fog_start - 200), fabs(got->fog_end - 600)));
        {
            int wrong = atmo.count != 1 || off > 0.02 || got->approx || memcmp(got->colour, first.colour, sizeof first.colour) || !got->fog;
            printf("the haze's camera, %s: %.4f off%s\n", way == 1 ? "with a rider drawn before it is shown" : way == 2 ? "when it is not shown" : "shown first", off, wrong ? "  WRONG" : "");
            bad += wrong;
        }
    }
    VkRenderer_SetLook("atmosphere", 0);
    VkRenderer_SetLook("sky", 0);
}

/* Headlights: at night the ground in a quad's beam is much brighter, what is outside it is as it was to the pixel, a post
 * in it throws a shadow, and by day there are none. On ground of the game's and of ours, and on the game's own tracks. */
static void headlight_test(char *ground)
{
    static const float day[2][3] = { { 0.4f, 0.4f, 0.5f }, { 0.8f, 0.8f, 0.7f } }, night[2][3] = { { 0.12f, 0.14f, 0.3f }, { 0.2f, 0.25f, 0.5f } };
    static const float at[3] = { 0, 0.4f, 0.5f };
    static const char *const name[4] = { "headlights", "headlights on our ground", "headlights on a track of the game's", "headlights by day" };
    Quad q = { { 500, 0.62, -300 }, 0, 0 };
    View v = look_at(500, 3.2, -306, 500, 0.8, -296, 640.0 / 480);
    int kind, turn, x, y, k;

    memcpy(eye_now, v.eye, sizeof eye_now);
    for (k = 0; k < 3; k++) sand[k] *= 0.35f;       /* as a map maker has it at night */
    for (kind = 0; kind < 4; kind++) {
        How how = { 0, kind != 1, 0, 0, 0, 0, 0 };
        long in = 0, dull = 0, out = 0, changed = 0, behind = 0, unshaded = 0;
        double before = 0, after = 0;

        map_file = kind == 1 ? ground : "";
        games_track = kind == 2;
        memcpy(dim, kind == 3 ? day[0] : night[0], sizeof dim);
        memcpy(bright, kind == 3 ? day[1] : night[1], sizeof bright);
        for (turn = 0; turn < 2; turn++) {
            int i;
            memcpy(lights, at, sizeof lights);
            if (!turn) memset(lights, 0, sizeof lights);
            for (i = 0; i < (kind == 1 ? 8 : 2); i++) {      /* our ground comes in the background */
                Place post = place_at(502, 0.6, -290, 0, 0, 1);
                CaptureDraw d;
                begin_records(0);
                put_view(&v, whole, &q, 1, how);
                d = put_draw(&v, whole, LIT, PROP, 36, &post, green);
                put(CAPTURE_DRAW, &d, sizeof d, NULL, 0);
                play(&q, 1);
                usleep(kind == 1 ? 60000 : 0);
            }
            read_back(turn ? picture_back : plain_back);
            if (turn) keep(name[kind]);
        }
        for (y = 0; y < HIGH; y++)
            for (x = 0; x < WIDE; x++) {
                const uint8_t *a = plain_back + 54 + 4 * (y * WIDE + x), *b = picture_back + 54 + 4 * (y * WIDE + x);
                double sx = ((x + 0.5) / WIDE * 2 - 1) / v.wide, sy = (1 - (y + 0.5) / HIGH * 2) / v.high, way[3], p[3], t, c, far;
                int differs = memcmp(a, b, 3) != 0;
                for (k = 0; k < 3; k++) way[k] = v.ahead[k] + sx * v.right[k] + sy * v.up[k];
                if (way[1] >= 0) { out++; changed += differs; continue; }       /* the sky */
                t = -v.eye[1] / way[1];
                for (k = 0; k < 3; k++) p[k] = v.eye[k] + t * way[k] - q.at[k] - at[k];
                far = sqrt(dot3(p, p));
                c = (p[2] - 0.07 * p[1]) / far / sqrt(1 + 0.07 * 0.07);
                if (kind == 3 || c < 0.835 || far > 48.5) {
                    if (fabs(p[0]) < 2.6 && p[2] < 12) continue;                /* the quad and the post may be over it */
                    out++; changed += differs;
                } else if (c > 0.95 && far > 6 && far < 24) {
                    double from = a[0] + a[1] + a[2], to = b[0] + b[1] + b[2];
                    double beside = (p[0] - 2 * p[2] / 9.5) * 9.5 / p[2];       /* where its line from the lamp passes the post */
                    if (p[2] > 14 && fabs(beside) < 0.3) { if (a[1] < 2 * a[0]) behind++, unshaded += to > from * 1.6 || to > 700; continue; }
                    if (p[2] > 8 && p[0] > 0.6) continue;
                    if (a[1] > 1.5 * a[2] || a[2] > 3 * a[1] + 20) continue;         /* the post, the quad */
                    in++; dull += to < from * 1.5 && to < 700; before += from; after += to;
                }
            }
        k = kind == 3 ? changed || !out : dull > in / 50 || in < 3000 || changed > out / 1000 || behind < 40 || unshaded > behind / 4;
        printf("%s: %ld of %ld dull in the beam (%.1f times as bright), %ld of %ld changed outside, %ld of %ld lit behind the post%s\n", name[kind],
               dull, in, before ? after / before : 0, changed, out, unshaded, behind, k ? "  WRONG" : "");
        bad += k;
    }
    games_track = 0;
    for (k = 0; k < 3; k++) sand[k] /= 0.35f;
    memset(lights, 0, sizeof lights);
    memcpy(dim, day[0], sizeof dim);
    memcpy(bright, day[1], sizeof bright);
}

/* Rides far over the map: the ground must be there in every picture, made and brought in the background. */
static void ride(void)
{
    double worst = 0, sum = 0;
    int i, holes = 0, frames_of = 400;

    for (i = 0; i < frames_of; i++) {
        double x = -900 + i * 4.5, z = -700 + i * 3.0, since;
        View v = look_at(x, 6, z, x + 9, 2, z + 6, 640.0 / 480);
        Quad q = { { x + 9, 0.6, z + 6 }, 1.0, 0 };
        const uint8_t *c;

        memcpy(eye_now, v.eye, sizeof eye_now);
        begin_records(0);
        put_view(&v, whole, &q, 1, (How){ 0 });
        since = clock_ms();
        play(&q, 1);
        since = clock_ms() - since;
        if (i > 2) {
            sum += since;
            worst = fmax(worst, since);
        }
        if (i % 5 == 0) {
            read_back(picture_back);
            c = picture_back + 54 + 4 * (470 * WIDE + 20);      /* near the bottom: blue where there is none */
            holes += c[0] > c[2];
        }
    }
    printf("a ride of %d pictures over the map: %.2f ms on the processor each, the longest %.1f ms; %d without ground\n", frames_of,
           sum / (frames_of - 3), worst, holes);
    bad += holes != 0;
}

/* The game asks how much of the sun is seen with a card far away that shows nothing and is not blended. Nothing see-through
 * has been drawn by then, and our ground must hide the card all the same. */
static void sun_behind_the_ground(const Quad *q, const char *map)
{
    View v = look_at(503, 3.4, -306, 500, 0.2, -300, 640.0 / 480);
    const Place below = { { 1, 0, 0, 500, 0, 1, 0, -6, 0, 0, 1, -300 } };
    long seen[2];
    int turn, i;

    memcpy(eye_now, v.eye, sizeof eye_now);
    for (turn = 0; turn < 2; turn++) {
        map_file = turn ? map : "";
        for (i = 0; i < 8; i++) {
            CaptureVisibility begins = { 1, 0 }, ends = { 0, 7 };
            CaptureDraw d;
            begin_records(0);
            put_view(&v, whole, q, 0, (How){ 0 });
            put(CAPTURE_VISIBILITY, &begins, sizeof begins, NULL, 0);
            d = put_draw(&v, whole, PLACED, PLANE, 6, &below, green);
            d.depth_write = d.color_write = 0;
            put(CAPTURE_DRAW, &d, sizeof d, NULL, 0);
            put(CAPTURE_VISIBILITY, &ends, sizeof ends, NULL, 0);
            play(q, 0);
        }
        seen[turn] = VkRenderer_Visibility(7);
    }
    printf("the sun's card with no ground: %ld pixels, behind our ground: %ld\n", seen[0], seen[1]);
    bad += seen[0] < 1000 || seen[1] != 0;
}

/* Parts of quads that are not lit have white for the track's light in their constants. The ground stays as it is. */
static void light_of_the_ground(const Quad *q)
{
    View v = look_at(503, 3.4, -306, 500, 0.2, -300, 640.0 / 480);
    long off = 0;
    int turn, i, k;

    memcpy(eye_now, v.eye, sizeof eye_now);
    for (turn = 0; turn < 2; turn++) {
        begin_records(0);
        for (i = 0; i < 100 * turn; i++) {
            CaptureDraw d = put_draw(&v, whole, LIT, BOX, 36, &no_place, red);
            float (*c)[4] = (float (*)[4])(records + used - 128 * 4 - sizeof(CaptureBlob) - sizeof(CaptureRecord) - CAPTURE_CONSTANTS);
            d.count = 0;
            for (k = 0; k < 3; k++)
                c[101][k] = c[102][k] = 1;
            put(CAPTURE_DRAW, &d, sizeof d, NULL, 0);
        }
        put_view(&v, whole, q, 0, (How){ 0 });
        play(q, 0);
        read_back(turn ? picture_back : plain_back);
    }
    for (i = 54; i < 54 + WIDE * HIGH * 4; i++)
        off += plain_back[i] != picture_back[i];
    printf("the ground with a hundred white parts in view: %ld values differ\n", off);
    bad += off != 0;
}

int main(int argc, char **argv)
{
    Quad q[3] = { { { 500, 0.62, -300 }, 0.9, 0 } }, far_off = { { 3700, 1.4, -3600 }, 2.4, -0.4 };
    const How usual = { 0 }, last = { 1, 0, 0, 0 }, games = { 0, 1, 0, 0 }, prop = { 0, 1, 1, 0 }, bones = { 0, 0, 0, 1 }, sign = { 0, 0, 0, 0, 1 };
    int i;

    (void)argc;
    records = malloc(32 << 20);
    picture_back = malloc(54 + WIDE * HIGH * 4);
    plain_back = malloc(54 + WIDE * HIGH * 4);
    smooth_test();
    VkRenderer_Create(1, argv[1], failed);
    VkRenderer_SetScenery(Scenery_Open());
    make_shaders();
    begin_records(1);
    play(q, 0);

    /* a small map: the game draws the ground */
    one("small map", look_at(503, 3.4, -306, 500, 0.2, -300, 640.0 / 480), q, 1, 0, games, 1);
    /* a large one, whose ground is ours */
    map_file = argv[2];
    one("large map", look_at(503, 3.4, -306, 500, 0.2, -300, 640.0 / 480), q, 1, 0, usual, 1);
    sun_behind_the_ground(q, argv[2]);
    light_of_the_ground(q);
    one("a sign over its head", look_at(503, 3.4, -306, 500, 0.2, -300, 640.0 / 480), q, 1, 0, sign, 1);
    soft = 5;                           /* the camera is within 4 m of the quad, where the sheet cast a shadow */
    one("under a boost's sheet", look_at(501.2, 2.6, -302.4, 500, 0.2, -300, 640.0 / 480), q, 1, 0, (How){ .sheet = 1 }, 1);
    soft = 2.5;
    one("quads drawn last", look_at(495, 2.4, -303, 500, 0.2, -300, 640.0 / 480), q, 1, 0, last, 1);
    carded("shown on a card", look_at(499, 5, -294, 500, 0.2, -299.5, 640.0 / 480), q, 0, 0, 0);
    carded("on a card, between two frames", look_at(499, 5, -294, 500, 0.2, -299.5, 640.0 / 480), q, 0, 0, 0.4);
    carded("on a card, a rider of bones", look_at(499, 5, -294, 500, 0.2, -299.5, 640.0 / 480), q, 1, 0, 0.4);
    carded("on a card, its picture an old one", look_at(499, 5, -294, 500, 0.2, -299.5, 640.0 / 480), q, 0, 4, 0);
    one("a rider of bones", look_at(499, 5, -294, 500, 0.2, -299.5, 640.0 / 480), q, 1, 0, bones, 1);
    q[0].at[1] = 7;
    q[0].pitch = 0.7;
    soft = 7;
    one("seven metres up and tipped", look_at(509, 9, -287, 501, 1, -297, 640.0 / 480), q, 1, 0, usual, 1);
    soft = 2.5;
    one("at the far corner of 8 km", look_at(3704, 4, -3607, 3700, 0.4, -3600, 640.0 / 480), &far_off, 1, 0, usual, 1);
    q[0].at[1] = 0.62;
    q[0].pitch = 0;
    q[1] = (Quad){ { 503, 0.62, -298 }, 2.2, 0.1 };
    q[2] = (Quad){ { 501.4, 0.62, -300.4 }, 0.7, 0 };           /* shadow upon shadow */
    one("three together", look_at(499, 5, -294, 501, 0.2, -299.5, 640.0 / 480), q, 3, 0, usual, 1);
    {   /* the start line: eight riders side by side, each of many parts */
        Quad line[8];
        How many = usual;
        many.pieces = 180;
        for (i = 0; i < 8; i++)
            line[i] = (Quad){ { 492 + 2.4 * i, 0.62, -300 + (i & 1) }, 0.1 * i, 0 };
        one("at the start line", look_at(504, 7, -287, 501, 0.2, -298.5, 640.0 / 480), line, 8, 0, many, 1);
        printf("at the start line: %d shadows (8)%s\n", room_squares, room_squares == 8 ? "" : "  WRONG");
        bad += room_squares != 8;
    }
    zoom = 60;                          /* through a long lens: far enough for half of it to be fog */
    one("three from afar in the fog", look_at(420, 160, 70, 501, 0.2, -299.5, 640.0 / 480), q, 3, 0, usual, 1);
    one("the same on a small map", look_at(420, 160, 70, 501, 0.2, -299.5, 640.0 / 480), q, 3, 0, games, 1);
    zoom = 1.6;

    {   /* split screen, one above the other */
        const uint32_t areas[2][4] = { { 0, 0, WIDE, HIGH / 2 }, { 0, HIGH / 2, WIDE, HIGH / 2 } };
        View v[2] = { look_at(503, 3.4, -294, 500, 0.2, -299, 640.0 / 240), look_at(3704, 4, -3607, 3700, 0.4, -3600, 640.0 / 240) };
        Quad two[2] = { q[0], far_off };
        for (i = 0; i < 2; i++) {
            begin_records(0);
            put_view(&v[0], areas[0], two, 2, usual);
            memcpy(eye_now, v[0].eye, sizeof eye_now);
            {   /* the second player's view is cleared for itself */
                CaptureClear c = { { 0x100, 0x200, WIDE, HIGH }, 0x01, 0, { 0, HIGH / 2, WIDE, HIGH / 2 } };
                put(CAPTURE_CLEAR, &c, sizeof c, NULL, 0);
            }
            put_view(&v[1], areas[1], two, 2, usual);
            play(two, i ? 2 : 0);
            read_back(i ? picture_back : plain_back);
        }
        keep("split screen");
        check("split screen, first", &v[0], areas[0], two, 2, 0, 1);
        check("split screen, second", &v[1], areas[1], two, 2, 0, 1);
    }

    {   /* an object of the track's has its baked shadow: a quad beside it does not give it another */
        View v = look_at(503, 3.4, -306, 500, 0.2, -300, 640.0 / 480);
        Quad away = { { 540, 0.62, -300 }, 0, 0 };
        map_file = "";
        memcpy(eye_now, v.eye, sizeof eye_now);
        for (i = 0; i < 60; i++) {      /* seen from afar first */
            begin_records(0);
            put_view(&v, whole, &away, 1, prop);
            play(&away, 1);
        }
        for (i = 0; i < 4; i++) {
            begin_records(0);
            put_view(&v, whole, q, 1, prop);
            play(q, i < 3);
            if (i == 2) read_back(picture_back);
        }
        keep("beside an object");
        i = caster_count;
        printf("beside an object: %d parts found (2)%s\n", i, i == 2 ? "" : "  WRONG");
        bad += i != 2;
    }
    {   /* a row of posts beside the way, all alike: the quad rides by and none becomes a part of it */
        How posts = { 0, 1, 0, 0, 0, 0, 14 };
        int most = 0, least = 99;
        for (i = 0; i < 60; i++) {
            Quad by = { { 500 + i * 0.4, 0.62, -300 }, 1.57, 0 };
            View v = look_at(by.at[0] - 6, 3.4, -303, by.at[0], 0.2, -300, 640.0 / 480);
            memcpy(eye_now, v.eye, sizeof eye_now);
            begin_records(0);
            put_view(&v, whole, &by, 1, posts);
            play(&by, 1);
            if (i >= 30) {
                most = caster_count > most ? caster_count : most;
                least = caster_count < least ? caster_count : least;
            }
        }
        printf("riding by a row of posts: %d to %d parts found (2)%s\n", least, most, most == 2 && least == 2 ? "" : "  WRONG");
        bad += most != 2 || least != 2;
    }
    {   /* put back on the track, the quad blinks: in the frames without it its shadow is where it would be */
        View v = look_at(503, 3.4, -306, 500, 0.2, -300, 640.0 / 480);
        How unseen = usual;
        Quad on = q[0];
        long shaded = 0, wrong = 0;
        int px, py;
        double away;
        map_file = argv[2];
        unseen.unseen = 1;
        memcpy(eye_now, v.eye, sizeof eye_now);
        begin_records(0); put_view(&v, whole, &on, 1, usual); play(&on, 0); read_back(plain_back);
        begin_records(0); put_view(&v, whole, &on, 1, usual); play(&on, 1);
        for (i = 0; i < 3; i++) {
            on.at[0] += 0.1;            /* it rolls on */
            begin_records(0); put_view(&v, whole, &on, 1, unseen); play(&on, 1);
        }
        read_back(picture_back);
        keep("blinking");
        for (py = 0; py < HIGH; py++)
            for (px = 0; px < WIDE; px++)
                if (truth(&v, whole, px, py, &on, 1, 0, &away) == 2) {
                    const uint8_t *c = picture_back + 54 + 4 * (py * WIDE + px), *b = plain_back + 54 + 4 * (py * WIDE + px);
                    shaded++;
                    wrong += c[2] > b[2] * 0.7;
                }
        printf("a quad that blinks: %ld pixels in its shadow while it is not drawn, %ld of them lit%s\n", shaded, wrong,
               shaded < 150 || wrong > shaded / 50 ? "  WRONG" : "");
        bad += shaded < 150 || wrong > shaded / 50;
        for (i = 0; i < 2; i++) {       /* gone for good, its shadow goes too */
            struct timespec wait = { 0, 700000000 };
            nanosleep(&wait, NULL);
            begin_records(0); put_view(&v, whole, &on, 1, unseen); play(&on, 1);
        }
        bad += room_squares != 0;
        printf("and when it is gone: %d shadows (0)\n", room_squares);
    }
    map_file = "";
    track_light_test(q);
    night_test();
    map_file = argv[2];
    lost_camera_test();
    map_file = "";
    headlight_test(argv[2]);
    map_file = argv[2];
    ride();
    VkRenderer_Close();
    printf("complaints from Vulkan's checks: %u\n", VkRenderer_Complaints());
    return bad || VkRenderer_Complaints() ? 1 : 0;
}
