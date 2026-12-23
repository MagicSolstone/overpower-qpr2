/* smooth.c against a made-up race whose every position is known: draws the game's 60
 * frames a second, asks for the pictures between them, and measures how far each part is
 * from where it truly was at that moment. No game and no graphics card needed.
 * Built and run by tools/test_smooth.py. */
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "../src/render/smooth.h"
#include "../src/render/cameras.h"

void qpr2_trace_frame(void) {}

#define QUADS   6
#define SCENERY 60
#define PARTS   (1 + 4 + 1)         /* body, four tyres, rider */
#define SKIN    24
#define PICTURES 4
#define POSTS   40

typedef struct { double m[16]; } Mat;       /* rows */

static double s_speed, s_origin, s_turning, s_side;
static int s_views = 1, s_hiding, s_cut;
static int s_restyled;     /* riders are drawn with other shaders and shapes from time to time, and knock into each other */

static Mat mul(Mat a, Mat b)
{
    Mat o;
    int i, j, k;
    for (i = 0; i < 4; i++)
        for (j = 0; j < 4; j++)
            for (o.m[i * 4 + j] = 0, k = 0; k < 4; k++)
                o.m[i * 4 + j] += a.m[i * 4 + k] * b.m[k * 4 + j];
    return o;
}

static Mat model(double heading, double lean, double spin, const double *at, double size)
{
    double c = cos(heading), s = sin(heading), cl = cos(lean), sl = sin(lean), cs = cos(spin), ss = sin(spin);
    Mat y = { { c, 0, s, at[0],  0, 1, 0, at[1],  -s, 0, c, at[2],  0, 0, 0, 1 } };
    Mat z = { { cl, -sl, 0, 0,  sl, cl, 0, 0,  0, 0, 1, 0,  0, 0, 0, 1 } };
    Mat x = { { size, 0, 0, 0,  0, cs * size, -ss * size, 0,  0, ss * size, cs * size, 0,  0, 0, 0, 1 } };
    return mul(mul(y, z), x);
}

/* how far they have gone: picking up speed for three seconds */
static double gone(double t)
{
    double v = 15, a = (s_speed - v) / 3;
    if (s_speed <= v) return s_speed * t;
    return t < 3 ? v * t + a * t * t / 2 : v * 3 + a * 4.5 + s_speed * (t - 3);
}

/* a course of bends, the quads nose to tail and side by side */
static void quad_place(int q, double t, double *at, double *heading, double *lean)
{
    double along = gone(t) - (q / 2) * 2.1, r = 60.0 / (s_turning > 0 ? s_turning : 1e-6), a = along / r;
    double side = (q & 1 ? s_side : 0) + 0.1 * sin(t * 2 + q);
    if (s_restyled) {           /* knocked about, straight within a frame */
        double f = floor(t * 60 + 1e-7), part = t * 60 - f, a0 = sin(f * 12.9 + q * 78.2) * 43758.5, a1 = sin((f + 1) * 12.9 + q * 78.2) * 43758.5;
        a0 -= floor(a0); a1 -= floor(a1);
        side += .3 * (a0 + (a1 - a0) * part);
    }
    at[0] = s_origin + (s_turning > 0 ? (r + side) * cos(a) : side);
    at[2] = s_origin + (s_turning > 0 ? (r + side) * sin(a) : along);
    at[1] = 1.0 + 0.4 * sin(t * 3 + q);
    *heading = (s_turning > 0 ? a : 0) + 0.2 * sin(t * 1.7 + q);
    *lean = 0.25 * sin(t * 2.3 + q * 2);
}

static Mat part_place(int q, int part, double t)
{
    static const double OFF[PARTS][3] = { { 0, 0, 0 }, { -.5, -.3, .65 }, { .5, -.3, .65 }, { -.5, -.3, -.65 }, { .5, -.3, -.65 }, { 0, .5, 0 } };
    double at[3], heading, lean, none[3] = { 0, 0, 0 };
    Mat body, off = model(0, 0, 0, OFF[part], 1);
    quad_place(q, t, at, &heading, &lean);
    body = mul(model(heading, lean, 0, at, 1), off);
    return part >= 1 && part <= 4 ? mul(body, model(0, 0, gone(t) / .3, none, 0.9)) : body;
}

static void eye_of(int view, double t, double *eye)
{
    double at[3], heading, lean;
    if (s_cut && t > 119.001 / 60) view = 5;
    quad_place(view, t, at, &heading, &lean);
    eye[0] = at[0] + 5 * sin(t * 1.3); eye[1] = at[1] + 2; eye[2] = at[2] - 5 * cos(t * 1.3);
}

static Mat camera(int view, double t)
{
    double at[3], heading, lean, eye[3], f[3], r[3], u[3], n;
    int i;
    Mat c;
    if (s_cut && t > 119.001 / 60) view = 5;
    quad_place(view, t, at, &heading, &lean);
    eye_of(view, t, eye);       /* behind the quad's path, swinging out in the bends */
    for (n = 0, i = 0; i < 3; i++) { f[i] = at[i] - eye[i]; n += f[i] * f[i]; }
    for (i = 0; i < 3; i++) f[i] /= sqrt(n);
    n = sqrt(f[0] * f[0] + f[2] * f[2]);
    r[0] = f[2] / n; r[1] = 0; r[2] = -f[0] / n;
    u[0] = f[1] * r[2] - f[2] * r[1]; u[1] = f[2] * r[0] - f[0] * r[2]; u[2] = f[0] * r[1] - f[1] * r[0];
    memset(&c, 0, sizeof c);
    for (i = 0; i < 3; i++) {
        c.m[i] = 1.2 * r[i]; c.m[4 + i] = 1.6 * u[i]; c.m[8 + i] = 1.0002 * f[i]; c.m[12 + i] = f[i];
        c.m[3] -= 1.2 * r[i] * eye[i]; c.m[7] -= 1.6 * u[i] * eye[i];
        c.m[11] -= 1.0002 * f[i] * eye[i]; c.m[15] -= f[i] * eye[i];
    }
    c.m[11] -= 0.2;
    return c;
}

/* ---- the frames ---- */

static CaptureFrame s_frame;
static uint32_t s_ids;

static void put(uint32_t type, const void *a, size_t an, const void *b, size_t bn)
{
    CaptureRecord r = { type, (uint32_t)((an + bn + 3) & ~3u) };
    size_t need = s_frame.used + sizeof r + r.bytes;
    if (need > s_frame.room)
        s_frame.data = realloc(s_frame.data, s_frame.room = need * 2);
    memcpy(s_frame.data + s_frame.used, &r, sizeof r);
    memcpy(s_frame.data + s_frame.used + sizeof r, a, an);
    if (bn) memcpy(s_frame.data + s_frame.used + sizeof r + an, b, bn);
    s_frame.used = need;
}

static uint32_t blob(const void *data, uint32_t bytes)
{
    CaptureBlob b = { BLOB_PASSING | s_ids++, BLOB_DATA };
    put(CAPTURE_BLOB, &b, sizeof b, data, bytes);
    return b.id;
}

typedef struct { int view, quad, part; Mat place; } What;     /* what each draw is */
static What s_what[4096];
static double s_time;
static int s_own_ground;     /* a large map of ours: the game draws none of the ground, and a quad has more parts than all else */
#define FITTINGS 40
static int s_draws;

static void add(int view, int quad, int part, Mat cam, Mat place, uint32_t kept, const float *skin)
{
    static float constants[192][4];
    CaptureDraw d;
    Mat rows = quad < 0 && part < 0 ? cam : mul(cam, place);
    int i;

    memset(&d, 0, sizeof d);
    for (i = 0; i < 16; i++) constants[96 + i / 4][i % 4] = (float)rows.m[i];
    d.target.width = 640; d.target.height = 480;
    d.viewport[1] = view * 240; d.viewport[2] = 640; d.viewport[3] = 480 / s_views;
    d.vertex_shader = 1; d.primitive = 5; d.count = 3 * SKIN; d.vertices = SKIN;
    d.depth_test = d.depth_write = 1; d.depth_func = 515;
    d.constants_blob = blob(constants, sizeof constants);
    d.stream_stride[0] = 16;
    d.stream_blob[0] = skin ? blob(skin, SKIN * 16) : kept;
    put(CAPTURE_DRAW, &d, sizeof d, NULL, 0);
    if (s_restyled && quad >= 0 && quad < 100) {
        int frame = (int)(s_time * 60 + .5);
        CaptureDraw *c = (CaptureDraw *)(s_frame.data + s_frame.used - sizeof *c);
        c->vertex_shader = 1 + (frame + quad * 3) / 4 % 3;              /* a lamp comes and goes */
        if (!skin && (frame + quad * 5) % 20 < 10) c->stream_blob[0] += 20;     /* another level of detail */
    }
    s_what[s_draws].view = view; s_what[s_draws].quad = quad; s_what[s_draws].part = part;
    s_what[s_draws++].place = place;
}

/* The rider's skin, in the track's own space (as the game's shapes built on the
 * processor may be) or in the model's. */
static void skin_at(int q, double t, int in_world, float *out)
{
    Mat p = part_place(q, PARTS - 1, t);
    int v, k;
    for (v = 0; v < SKIN; v++) {
        double a = v * 6.283 / SKIN, at[3] = { .3 * cos(a), .5 * sin(a) + .1 * sin(t * 9 + v), .2 * sin(a * 3) };
        for (k = 0; k < 3; k++)
            out[v * 4 + k] = (float)(in_world ? p.m[k * 4] * at[0] + p.m[k * 4 + 1] * at[1] + p.m[k * 4 + 2] * at[2] + p.m[k * 4 + 3] : at[k]);
        out[v * 4 + 3] = 1;
    }
}

static int s_world_skin;

/* riders the game leaves out for a while */
static int hidden(int q, int number)
{
    return s_hiding && q >= s_views && (number + q * 11) % 50 < 9;
}

static Mat post(int view, int i, double t)      /* a row of the same post, standing still beside the riders */
{
    double at[3], h, l;
    quad_place(view, t, at, &h, &l);
    at[2] = (floor(at[2] / 1.5) + i - POSTS / 2) * 1.5; at[1] = 0;
    at[0] = s_origin + (s_turning > 0 ? 60 / s_turning + 4 : 2);
    return model(0, 0, 0, at, 1);
}

static void put_riders(double t)
{
    QuadPlace places[QUADS];
    int q, k;
    memset(places, 0, sizeof places);
    for (q = 0; q < QUADS; q++) {
        Mat m = part_place(q, 0, t);
        places[q].body = 0x1000 + q;
        for (k = 0; k < 3; k++) {
            places[q].at[k] = (float)m.m[k * 4 + 3];
            places[q].up[k] = (float)m.m[k * 4 + 1];
            places[q].ahead[k] = (float)m.m[k * 4 + 2];
        }
    }
    put(CAPTURE_RIDERS, places, sizeof places, NULL, 0);
}

static void make_frame(int number)
{
    double t = number / 60.0;
    int i, q, p, v;
    Mat unit = { { 1,0,0,0, 0,1,0,0, 0,0,1,0, 0,0,0,1 } };

    s_frame.used = 0; s_ids = 1; s_draws = 0;
    s_time = t;
    if (s_restyled) put_riders(t);
    {   /* where the game's cameras are; their order changes too */
        GameCamera cameras[GAME_CAMERAS];
        memset(cameras, 0, sizeof cameras);
        for (v = 0; v < s_views; v++) {
            GameCamera *c = &cameras[(v + number) % s_views];
            c->object = 0x2000 + v;
            eye_of(v, t, c->at);
        }
        put(CAPTURE_CAMERAS, cameras, s_views * sizeof *cameras, NULL, 0);
    }
    for (v = 0; v < s_views; v++) {
        Mat cam = camera(v, t);
        if (s_own_ground) {
            CaptureRaceView view = { 640, { 0, (uint32_t)v * 240, 640, 480u / s_views } };
            for (i = 0; i < 16; i++) view.rows[i] = (float)cam.m[i];
            put(CAPTURE_RACE_VIEW, &view, sizeof view, NULL, 0);
        }
        for (i = 0; i < (s_own_ground ? 1 : SCENERY); i++)
            add(v, -1, -1, cam, unit, 1000 + i, NULL);
        for (i = 0; s_own_ground && i < FITTINGS; i++)
            add(v, v, 0, cam, part_place(v, 0, t), 100 + i, NULL);
        {   /* the sky: a dome round the camera, drawn against no depth */
            double eye[3];
            CaptureDraw *d;
            eye_of(v, t, eye);
            add(v, 200, 0, cam, model(0.7, 0, 0, eye, 900), 11, NULL);
            d = (CaptureDraw *)(s_frame.data + s_frame.used - sizeof *d);
            d->vertices = 165; d->depth_write = 0; d->depth_func = 519;
        }
        for (i = 0; i < POSTS && s_hiding; i++)
            add(v, 100, 0, cam, post(v, i, t), 9, NULL);
        for (i = 0; i < QUADS; i++) {
            q = (i + number * 5 / 3) % QUADS;           /* the order keeps changing */
            if (hidden(q, number)) continue;
            for (p = 0; p < PARTS; p++) {
                float skin[SKIN * 4];
                if (p == PARTS - 1) {
                    skin_at(q, t, s_world_skin, skin);
                    add(v, q, p, cam, s_world_skin ? unit : part_place(q, p, t), 0, skin);
                } else
                    add(v, q, p, cam, part_place(q, p, t), p ? 7 : 5, NULL);
            }
        }
    }
}

static const CaptureDraw *nth_draw(const CaptureFrame *f, int n);
static const uint8_t *data_of(const CaptureFrame *f, uint32_t id);
static void project(const Mat *m, const double *p, double *out);

/* ---- what lies on things, and hangs in the sky ---- */

/* The light on a wheel is given in the wheel's own axes. The mud on it is drawn over it, by the same numbers. The shadows
 * of quads are pictures laid on the ground, up to four at once. The sun is a card before the camera, and the spots it
 * leaves on the lens are cards on the screen. All of it, at a moment between two frames, as it truly was. */
static const double SUN[3] = { -.17509, .82666, -.53477 };

static void put_texture(uint32_t id, uint32_t data)
{
    CaptureTexture t = { id, 1, data, 0, 0, 0, 0 };
    put(CAPTURE_TEXTURE, &t, sizeof t, NULL, 0);
}

static CaptureDraw *last_draw(void) { return (CaptureDraw *)(s_frame.data + s_frame.used - sizeof(CaptureDraw)); }
static float *constants_of(const CaptureDraw *d) { return (float *)((uint8_t *)d - sizeof(CaptureRecord) - 192 * 16); }

static void light_on(Mat place, float *k, const double *eye)
{
    int i, j;
    for (i = 0; i < 3; i++)
        for (k[103 * 4 + i] = k[105 * 4 + i] = 0, j = 0; j < 3; j++) {
            k[103 * 4 + i] += (float)(place.m[j * 4 + i] / .9 * SUN[j]);
            k[105 * 4 + i] += (float)(place.m[j * 4 + i] / .9 * (eye[j] - place.m[j * 4 + 3]));
        }
}

/* across and down the picture: the quad's own right and ahead, 5 m of it */
static void laid(int q, double t, float *rows)
{
    double at[3], h, l;
    quad_place(q, t, at, &h, &l);
    if (((int)(t * 60 + .5) + q * 7) % 50 > 25) h += 2.9;       /* the quad stands on its nose: its picture turns half round at once */
    rows[0] = (float)(cos(h) / 5); rows[1] = 0; rows[2] = (float)(-sin(h) / 5); rows[3] = (float)(.5 - rows[0] * at[0] - rows[2] * at[2]);
    rows[4] = (float)(sin(h) / 5); rows[5] = 0; rows[6] = (float)(cos(h) / 5); rows[7] = (float)(.5 - rows[4] * at[0] - rows[6] * at[2]);
}

static void sun_card(double t, float *out)         /* 0.3 m before the eye, where the sun is seen */
{
    static const double way[3] = { .1, -.1, .99 };
    Mat cam = camera(0, t);
    double eye[3];
    int v, k;
    eye_of(0, t, eye);
    for (v = 0; v < 4; v++)
        for (k = 0; k < 3; k++)
            out[v * 4 + k] = (float)(eye[k] + .3 * way[k] + .02 * ((v & 1 ? 1 : -1) * cam.m[k] / 1.2 + (v & 2 ? 1 : -1) * cam.m[4 + k] / 1.6));
}

static int sun_on_screen(double t, double *out)
{
    static const double way[4] = { .1, -.1, .99, 0 };
    Mat cam = camera(0, t);
    double w = 0;
    int i, k;
    for (k = 0; k < 3; k++) w += cam.m[12 + k] * way[k];
    for (i = 0; i < 2; i++)
        for (out[i] = 0, k = 0; k < 3; k++) out[i] += cam.m[i * 4 + k] * way[k] / w;
    return w > .3 && fabs(out[0]) < 1.1 && fabs(out[1]) < 1.1;
}

enum { WHEEL, MUD, GROUND_SHADOWS, SUN_CARD, SPOTS, DISPLAY_CARD, EXTRAS };
static int s_at[EXTRAS];
static Mat s_wheel;

/* which quads' shadows one piece of ground has: they change places */
static int shadow_in(int number, int k) { return (number / 3 + k) % QUADS; }

static void make_extras(int number)
{
    static const Mat unit = { { 1,0,0,0, 0,1,0,0, 0,0,1,0, 0,0,0,1 } };
    double t = number / 60.0, eye[3], sun[2];
    float card[SKIN * 4];
    CaptureDraw *d;
    Mat cam;
    int i, k;

    s_views = 1;
    cam = camera(0, t);
    eye_of(0, t, eye);
    s_frame.used = 0; s_ids = 1; s_draws = 0;
    if (!number) put(CAPTURE_RESET, "", 0, NULL, 0);
    for (i = 0; !number && i < QUADS; i++) put_texture(50 + i, 0x10000 * (i + 1));
    for (i = 0; i < QUADS; i++) {               /* the quads' pictures */
        add(0, 0, 0, unit, unit, 5, NULL);
        d = last_draw();
        d->target.width = d->target.height = 256; d->target.color = 0x10000 * (i + 1);
        d->viewport[0] = d->viewport[1] = 1; d->viewport[2] = d->viewport[3] = 254;
    }
    for (i = 0; i < SCENERY; i++) add(0, -1, -1, cam, unit, 1000 + i, NULL);
    s_wheel = part_place(0, 1, t);
    s_at[WHEEL] = s_draws;
    add(0, 0, 1, cam, s_wheel, 7, NULL);
    light_on(s_wheel, constants_of(last_draw()), eye);
    s_at[MUD] = s_draws;                        /* its picture is another every other frame */
    if (number > 30) {
        add(0, 0, 1, cam, s_wheel, 7, NULL);
        d = last_draw();
        d->blend = 1; d->texture[1] = 30 + number / 2 % 2;
        light_on(s_wheel, constants_of(d), eye);
    }
    s_at[GROUND_SHADOWS] = s_draws;
    add(0, -1, -1, cam, unit, 1000, NULL);
    d = last_draw();
    d->blend = 1; d->depth_write = 0;
    for (k = 0; k < 4; k++) {
        d->texture[k] = 50 + shadow_in(number, k);
        laid(shadow_in(number, k), t, constants_of(d) + (122 + 2 * k) * 4);
    }
    add(0, -1, -1, cam, unit, 1001, NULL);      /* the next piece of ground has the others' */
    d = last_draw();
    d->blend = 1; d->depth_write = 0;
    for (k = 0; k < 2; k++) {
        d->texture[k] = 50 + shadow_in(number, k + 4);
        laid(shadow_in(number, k + 4), t, constants_of(d) + (122 + 2 * k) * 4);
    }
    s_at[SUN_CARD] = s_draws;
    memset(card, 0, sizeof card);
    sun_card(t, card);
    add(0, -1, -1, cam, unit, 0, card);
    d = last_draw();
    d->vertices = 4; d->blend = 1; d->depth_write = 0; d->color_write = 1;
    d->texture[0] = 40 + number / 5 % 2;
    s_at[SPOTS] = s_draws;
    sun_on_screen(t, sun);
    memset(card, 0, sizeof card);
    for (i = 0; i < 8; i++) {                   /* two of them */
        double by = i < 4 ? .5 : -.7;
        card[i * 4] = (float)(sun[0] * by + (i & 1 ? .05 : -.05));
        card[i * 4 + 1] = (float)(sun[1] * by + (i & 2 ? .05 : -.05));
    }
    for (k = 0; k < 2; k++) {                   /* and a needle of the display, that turns by itself */
        if (k) {
            s_at[DISPLAY_CARD] = s_draws;
            for (i = 0; i < 8; i++) {
                card[i * 4] = (float)(.7 + .1 * cos(t * 6 + i));
                card[i * 4 + 1] = (float)(-.7 + .1 * sin(t * 6 + i));
            }
        }
        add(0, -1, -1, unit, unit, 0, card);
        d = last_draw();
        d->vertices = 8; d->blend = 1; d->depth_write = 0; d->depth_func = 519; d->color_write = 1; d->texture[0] = 44 + k;
    }
}

static const float *shown(const CaptureFrame *f, int what, int row);

static int extras(double speed, double origin)
{
    double wrong[8] = { 0 };
    int n, k, i, j, x, bad = 0, looked = 0;
    static const char *const NAME[8] = { "sun on a wheel", "way to the eye", "mud off its tyre", "shadows on the ground (m)", "the sun (rad)",
                                         "spots on the lens", "the display moved", "a shadow's size" };
    /* the shine is blended along a straight line, which a bend at 150 mph is less like */
    const double MOST[8] = { .01, speed > 60 ? .06 : .03, 0, .02, .001, .004, 0, .01 };

    s_speed = speed; s_turning = 1; s_side = 1.3; s_origin = origin; s_hiding = s_cut = s_world_skin = s_restyled = 0;
    Smooth_Forget();
    for (n = 0; n < 160; n++) {
        make_extras(n);
        Smooth_Take(&s_frame);
        for (k = 1; k < 8; k++) {
            double part = k / 8.0, t = (n - 1 + part) / 60.0, eye[3], sun[2], e;
            const CaptureFrame *f = Smooth_Picture((float)part);
            const float *r, *v;
            Mat wheel = part_place(0, 1, t);

            if (n < 12) continue;
            eye_of(0, t, eye);
            for (x = 0; x < (n > 30 ? 2 : 1); x++) {
                r = shown(f, s_at[WHEEL + x], 103);
                for (e = 0, i = 0; i < 3; i++) {
                    double got = 0;
                    for (j = 0; j < 3; j++) got += wheel.m[i * 4 + j] / .9 * r[j];
                    e += (got - SUN[i]) * (got - SUN[i]);
                }
                /* new mud has no frame before it: its light is that of the later frame */
                if (sqrt(e) > wrong[0]) wrong[0] = sqrt(e);
                if (x) continue;
                r = shown(f, s_at[WHEEL], 105);
                for (e = 0, i = 0; i < 3; i++) {
                    double got = 0;
                    for (j = 0; j < 3; j++) got += wheel.m[i * 4 + j] / .9 * r[j];
                    e += pow(got - (eye[i] - wheel.m[i * 4 + 3]), 2);
                }
                if (sqrt(e) > wrong[1]) wrong[1] = sqrt(e);
            }
            if (n > 30 && memcmp(shown(f, s_at[WHEEL], 96), shown(f, s_at[MUD], 96), 64)) wrong[2]++;
            for (i = 0; i < 4; i++) {
                double at[3], h, l;
                quad_place(shadow_in(n, i), t, at, &h, &l);
                r = shown(f, s_at[GROUND_SHADOWS], 122 + 2 * i);
                e = 5 * hypot(r[0] * at[0] + r[1] * at[1] + r[2] * at[2] + r[3] - .5, r[4] * at[0] + r[5] * at[1] + r[6] * at[2] + r[7] - .5);
                if (e > wrong[3]) wrong[3] = e;
                for (j = 0; j < 8; j += 4) {            /* laid 5 m wide, both ways, and square */
                    double size = fabs(5 * sqrt(r[j] * r[j] + r[j + 1] * r[j + 1] + r[j + 2] * r[j + 2]) - 1);
                    if (size > wrong[7]) wrong[7] = size;
                }
            }
            if (memcmp(data_of(f, nth_draw(f, s_at[DISPLAY_CARD])->stream_blob[0]),
                       data_of(&s_frame, nth_draw(&s_frame, s_at[DISPLAY_CARD])->stream_blob[0]), 8 * 16)) wrong[6]++;
            if (!sun_on_screen((n - 1) / 60.0, sun) || !sun_on_screen(n / 60.0, sun) || !sun_on_screen(t, sun)) continue;
            looked++;
            r = shown(f, s_at[SUN_CARD], 96);
            v = (const float *)data_of(f, nth_draw(f, s_at[SUN_CARD])->stream_blob[0]);
            {
                double m[3] = { 0 }, o[4];
                Mat got;
                for (i = 0; i < 16; i++) got.m[i] = r[i];
                for (i = 0; i < 12; i++) m[i % 3] += v[i / 3 * 4 + i % 3] / 4.0;
                project(&got, m, o);
                e = hypot(o[0] / o[3] - sun[0], o[1] / o[3] - sun[1]);
                if (e > wrong[4]) wrong[4] = e;
            }
            v = (const float *)data_of(f, nth_draw(f, s_at[SPOTS])->stream_blob[0]);
            for (i = 0; i < 8; i++) {
                double by = i < 4 ? .5 : -.7;
                e = hypot(v[i * 4] - sun[0] * by - (i & 1 ? .05 : -.05), v[i * 4 + 1] - sun[1] * by - (i & 2 ? .05 : -.05));
                if (e > wrong[5]) wrong[5] = e;
            }
        }
    }
    printf("at %.0f m/s, %.0f m out:", speed, origin);
    for (i = 0; i < 8; i++) {
        printf(" %s %.4f%s;", NAME[i], wrong[i], wrong[i] > MOST[i] ? " TOO FAR" : "");
        bad |= wrong[i] > MOST[i];
    }
    printf(" the sun was in view in %d pictures\n", looked);
    return bad || looked < 100;
}

/* ---- a boost ---- */

/* The screen laid over itself on three nets whose points are pulled aside at random, a flame that is another picture and
 * another size in each frame, and a piece of the display that is tested against depth; the rows left in the constants of the
 * nets and the display are those of whatever was drawn before them. */
#define ACROSS 9
static double some(int a, int b) { double x = sin(a * 12.9898 + b * 78.233) * 43758.5453; return x - floor(x); }

static void net(int number, int layer, float *out)
{
    int i, k;
    memset(out, 0, ACROSS * ACROSS * 0x34);
    for (i = 0; i < ACROSS * ACROSS; i++, out += 13) {
        double u = i / ACROSS / (ACROSS - 1.0), v = i % ACROSS / (ACROSS - 1.0);
        out[0] = (float)(2 * u - 1); out[1] = (float)(1 - 2 * v); out[2] = (float)(.975 + layer * .00833);
        for (k = 0; k < 2; k++)
            out[7 + k] = (float)((k ? v : u) + .005 * some(number * 7 + layer, i * 2 + k));
    }
}

static const double FLAME[3] = { 0, .1, -1.1 };

static void flame_at(double t, double *out)
{
    Mat body = part_place(0, 0, t);
    int i, k;
    for (i = 0; i < 3; i++)
        for (out[i] = body.m[i * 4 + 3], k = 0; k < 3; k++) out[i] += body.m[i * 4 + k] * FLAME[k];
}

static int boost(void)
{
    static const Mat unit = { { 1,0,0,0, 0,1,0,0, 0,0,1,0, 0,0,0,1 } };
    static float points[ACROSS * ACROSS * 13];
    double wrong_flame = 0, thin = 1e9, thick = 0, jump = 0, aside = 0;
    int n, k, i, layer, moved = 0, slid = 0, bad, flame_draw = 0, sheet = 0, net_draw = 0, needle = 0;
    static float last[3][ACROSS * ACROSS][2];

    s_speed = 45; s_turning = .3; s_side = 1.3; s_origin = 0; s_hiding = s_cut = s_world_skin = s_restyled = 0; s_views = 1;
    Smooth_Forget();
    for (n = 0; n < 160; n++) {
        double t = n / 60.0, at[3];
        Mat cam = camera(0, t), left = mul(cam, part_place(n % 3, n % 5, t));
        float card[SKIN * 4];
        CaptureDraw *d;

        s_frame.used = 0; s_ids = 1; s_draws = 0; s_time = t;
        if (!n) put(CAPTURE_RESET, "", 0, NULL, 0);
        put_riders(t);
        for (i = 0; i < SCENERY; i++) add(0, -1, -1, cam, unit, 1000 + i, NULL);
        for (i = 0; i < QUADS * PARTS - QUADS; i++)
            add(0, i / (PARTS - 1), i % (PARTS - 1), cam, part_place(i / (PARTS - 1), i % (PARTS - 1), t), i % (PARTS - 1) ? 7 : 5, NULL);
        flame_at(t, at);
        memset(card, 0, sizeof card);
        for (i = 0; i < 4 + n % 3 * 2; i++) {
            card[i * 4] = (float)(at[0] + (i & 1 ? .1 : -.1) * (1 + n % 4));
            card[i * 4 + 1] = (float)at[1];
            card[i * 4 + 2] = (float)(at[2]);
        }
        flame_draw = s_draws;
        add(0, -1, -1, cam, unit, 0, card);
        d = last_draw();
        d->blend = 1; d->depth_write = 0; d->texture[0] = 60 + n % 4; d->vertices = 4 + n % 3 * 2;
        needle = s_draws;
        for (i = 0; i < 2; i++) {               /* two alike pieces, that change places */
            memset(card, 0, sizeof card);
            for (k = 0; k < 8; k++) { card[k * 4] = (float)(.6 + .1 * (k & 1) + .15 * ((i + n) & 1)); card[k * 4 + 1] = (float)(.1 * (k >> 1)); }
            add(0, 0, 0, left, unit, 0, card);
            d = last_draw();
            d->blend = 1; d->depth_write = 0; d->vertices = 8; d->vertex_shader = 9;
        }
        net_draw = s_draws;
        for (layer = 0; layer < 3; layer++) {
            net(n, layer, points);
            i = blob(points, sizeof points);
            add(0, 0, 0, left, unit, i, NULL);
            d = last_draw();
            d->stream_stride[0] = 0x34; d->vertices = ACROSS * ACROSS; d->blend = 1; d->depth_write = 0; d->vertex_shader = 9;
            d->texture[0] = 70 + n % 2;         /* its memory is another every frame */
        }
        sheet = s_draws;                /* the last picture laid over this one, in eight strips: there, then not */
        for (layer = 0; layer < 8 && n % 23 > 7; layer++) {
            float strip[18 * 13] = { 0 };
            for (i = 0; i < 18; i++) { strip[i * 13] = i / 2 / 4.f - 1; strip[i * 13 + 1] = 1 - (layer + (i & 1)) / 4.f; }
            i = blob(strip, sizeof strip);
            add(0, 0, 0, unit, unit, i, NULL);
            d = last_draw();
            d->stream_stride[0] = 0x34; d->count = d->vertices = 18; d->primitive = 6; d->blend = 1; d->texture[0] = 80 + n % 2;
        }
        {   /* a program that takes its points as they are: one instruction, no constants */
            struct { CaptureShader head; uint32_t words[4]; } s = { { 9, 4, 0 }, { 0, 0x0020001B, 0x0836106C, 0x2070F800 } };
            if (!n) put(CAPTURE_SHADER, &s, sizeof s, NULL, 0);
        }
        Smooth_Take(&s_frame);
        for (k = 0; k <= 8; k++) {
            double part = k / 8.0, m[3] = { 0 }, want[3], sum = 0;
            const CaptureFrame *f = Smooth_Picture((float)part);
            const float *v;

            if (n < 12) continue;
            flame_at((n - 1 + part) / 60.0, want);
            v = (const float *)data_of(f, nth_draw(f, flame_draw)->stream_blob[0]);
            for (i = 0; i < 3 * (4 + n % 3 * 2); i++) m[i % 3] += v[i / 3 * 4 + i % 3] / (4.0 + n % 3 * 2);
            for (i = 0; i < 3; i++) sum += (m[i] - want[i]) * (m[i] - want[i]);
            if (sqrt(sum) > wrong_flame) wrong_flame = sqrt(sum);
            for (i = 0; i < 2; i++)
                moved += memcmp(data_of(f, nth_draw(f, needle + i)->stream_blob[0]),
                                data_of(&s_frame, nth_draw(&s_frame, needle + i)->stream_blob[0]), 8 * 16) != 0;
            for (layer = 0; layer < 8 && n % 23 > 7; layer++) {
                const CaptureDraw *o = nth_draw(f, sheet + layer), *g = nth_draw(&s_frame, sheet + layer);
                const float *a = (const float *)data_of(f, o->constants_blob) + 384, *b = (const float *)data_of(&s_frame, g->constants_blob) + 384;
                double off = 0;
                for (i = 0; i < 16; i++) off = fmax(off, fabs(a[i] - b[i]));
                slid += off > 1e-4 || memcmp(data_of(f, o->stream_blob[0]), data_of(&s_frame, g->stream_blob[0]), 18 * 0x34);
            }
            for (layer = 0; layer < 3; layer++) {
                double mean = 0, spread = 0;
                v = (const float *)data_of(f, nth_draw(f, net_draw + layer)->stream_blob[0]);
                for (i = 0; i < ACROSS * ACROSS; i++) mean += (v[i * 13 + 7] - .5 - .5 * v[i * 13]) / (ACROSS * ACROSS);
                for (i = 0; i < ACROSS * ACROSS; i++) {
                    double pull = v[i * 13 + 7] - .5 - .5 * v[i * 13], step = fabs(v[i * 13 + 7] - last[layer][i][0]);
                    spread += (pull - mean) * (pull - mean) / (ACROSS * ACROSS);
                    if (fabs(pull) > aside) aside = fabs(pull);
                    if (n > 12 && step > jump) jump = step;
                    last[layer][i][0] = v[i * 13 + 7];
                }
                spread = sqrt(spread);
                if (spread < thin) thin = spread;
                if (spread > thick) thick = spread;
            }
        }
    }
    bad = wrong_flame > .08 || moved || slid || thin < .0008 || jump > .0013 || aside > .008;
    printf("a boost: its flame %.3f m off; the display moved %d times, the sheet over it %d; the screen trembles by %.5f to %.5f, in steps of up to %.5f, never past %.4f%s\n",
           wrong_flame, moved, slid, thin, thick, jump, aside, bad ? "  TOO FAR" : "");
    return bad;
}

/* ---- smoke ----
 * Two clouds of puffs in one kind of draw, new ones and spent ones in nearly every frame, each with a grey of its own. */
#define LIVES .7
static int puff_lives(int id, double t) { double born = id * .013 + .009 * some(id, 1); return t >= born && t < born + LIVES * (.6 + .4 * some(id, 2)); }

static void puff_at(int id, double t, double *at, double *size)
{
    double age = t - id * .013;
    int cloud = id % 3 == 0;
    at[0] = cloud * 9 + 4 * (some(id, 3) - .5) * age + (some(id, 6) - .5);
    at[1] = 1 + 3 * some(id, 4) * age;
    at[2] = 12 + 6 * (some(id, 5) - .5) * age + (some(id, 7) - .5);
    *size = .3 + 1.5 * age;
}

static int smoke(void)
{
    static uint8_t points[400 * 4 * 52];
    static const Mat unit = { { 1,0,0,0, 0,1,0,0, 0,0,1,0, 0,0,0,1 } };
    static int who[2][400];
    double worst = 0, total = 0, stay = 0;
    long seen = 0, off_far = 0, sized = 0;
    int n, i, k, v, cloud, count[2], draw[2], last = -1, bad;

    s_speed = 20; s_turning = 1; s_side = 1.3; s_origin = 0; s_hiding = s_cut = s_world_skin = s_restyled = 0; s_views = 1;
    Smooth_Forget();
    for (n = 0; n < 160; n++) {
        double t = n / 60.0;
        Mat cam = camera(0, t);

        s_frame.used = 0; s_ids = 1; s_draws = 0; s_time = t;
        if (!n) put(CAPTURE_RESET, "", 0, NULL, 0);
        put_riders(t);
        for (i = 0; i < SCENERY; i++) add(0, -1, -1, cam, unit, 1000 + i, NULL);
        for (k = 0; k < 2; k++) {
            CaptureDraw *d;
            cloud = (k + n / 20) & 1;           /* now one is drawn first, now the other */
            count[cloud] = 0;
            memset(points, 0, sizeof points);
            for (i = 0; i < 400; i++) {
                double at[3], size;
                uint32_t grey = 0x60 + (uint32_t)(some(i, 8) * 8) * 4, colour;
                if ((i % 3 == 0) != cloud || !puff_lives(i, t)) continue;
                puff_at(i, t, at, &size);
                colour = (uint32_t)(200 - 150 * (t - i * .013)) << 24 | grey << 16 | grey << 8 | grey;
                for (v = 0; v < 4; v++) {
                    uint8_t *p = points + (count[cloud] * 4 + v) * 52;
                    float f[3] = { (float)(at[0] + (v == 1 || v == 2 ? .5 : -.5) * size), (float)(at[1] + (v > 1 ? .5 : -.5) * size), (float)at[2] };
                    memcpy(p, f, 12); memcpy(p + 24, &colour, 4);
                }
                who[cloud][count[cloud]++] = i;
            }
            draw[cloud] = s_draws;
            i = blob(points, (uint32_t)count[cloud] * 4 * 52);
            add(0, -1, -1, cam, unit, i, NULL);
            d = last_draw();
            d->stream_stride[0] = 52; d->vertices = count[cloud] * 4; d->count = count[cloud] * 6; d->primitive = 5;
            d->blend = 1; d->depth_write = 0; d->texture[0] = 60;
        }
        Smooth_Take(&s_frame);
        for (k = 1; k < 8; k++) {
            const CaptureFrame *f = Smooth_Picture(k / 8.0f);
            double when = (n - 1 + k / 8.0) / 60.0;
            if (n < 60) continue;
            for (cloud = 0; cloud < 2; cloud++) {
                const uint8_t *p = data_of(f, nth_draw(f, draw[cloud])->stream_blob[0]);
                for (i = 0; i < count[cloud]; i++, p += 4 * 52) {
                    double at[3], now[3], size, e = 0, still = 0;
                    const float *a = (const float *)p, *b = (const float *)(p + 104);
                    int j;
                    if (!puff_lives(who[cloud][i], (n - 1) / 60.0)) continue;
                    puff_at(who[cloud][i], t, now, &size);
                    puff_at(who[cloud][i], when, at, &size);
                    for (j = 0; j < 3; j++) { e += pow((a[j] + b[j]) / 2 - at[j], 2); still += pow(now[j] - at[j], 2); }
                    e = sqrt(e); total += e; stay += sqrt(still); seen++;
                    if (e > worst) worst = e;
                    off_far += e > .01;
                    sized += fabs(b[0] - a[0] - size) > .01;
                }
            }
        }
    }
    (void)last;
    bad = seen < 20000 || off_far > seen / 200 || sized > seen / 200;
    printf("smoke: %ld puffs seen, %.4f m off on average (%.4f if they stood still), %.3f at worst, %ld wrong, %ld of another size%s\n", seen, total / seen, stay / seen, worst,
           off_far, sized, bad ? "  TOO FAR" : "");
    return bad;
}

/* ---- the measure ---- */

typedef struct { double body, tyre, rider, ground, ripple, post, sky, camera; } Worst;

static const CaptureDraw *nth_draw(const CaptureFrame *f, int n)
{
    size_t at = 0;
    while (at < f->used) {
        const CaptureRecord *r = (const CaptureRecord *)(f->data + at);
        if (r->type == CAPTURE_DRAW && !n--) return (const CaptureDraw *)(r + 1);
        at += sizeof *r + r->bytes;
    }
    return NULL;
}

static const uint8_t *data_of(const CaptureFrame *f, uint32_t id)
{
    size_t at = 0;
    while (at < f->used) {
        const CaptureRecord *r = (const CaptureRecord *)(f->data + at);
        if (r->type == CAPTURE_BLOB && ((const CaptureBlob *)(r + 1))->id == id) return (const uint8_t *)(r + 1) + sizeof(CaptureBlob);
        at += sizeof *r + r->bytes;
    }
    return NULL;
}

static void project(const Mat *m, const double *p, double *out)
{
    int i;
    for (i = 0; i < 4; i++)
        out[i] = m->m[i * 4] * p[0] + m->m[i * 4 + 1] * p[1] + m->m[i * 4 + 2] * p[2] + m->m[i * 4 + 3];
}

static const float *shown(const CaptureFrame *f, int what, int row)
{
    return (const float *)data_of(f, nth_draw(f, what)->constants_blob) + row * 4;
}

static Worst run(const char *name, int frames)
{
    Worst w = { 0 };
    int n, k, i, j, p, cameras = 0;

    for (n = 0; n < frames; n++) {
        make_frame(n);
        Smooth_Take(&s_frame);
        for (k = 0; k <= PICTURES; k++) {
            double part = k / (double)PICTURES, t = (n - 1 + part) / 60.0;
            const CaptureFrame *f = Smooth_Picture((float)part);
            if (n < 12) continue;                       /* the riders have just come into view */
            for (size_t at = 0; at < f->used && !(s_cut && n == 120);) {    /* the cameras the ground goes by */
                const CaptureRecord *r = (const CaptureRecord *)(f->data + at);
                for (i = 0; r->type == CAPTURE_CAMERAS && i < s_views; i++) {
                    GameCamera c;
                    double eye[3], e = 0;
                    memcpy(&c, (const char *)(r + 1) + i * sizeof c, sizeof c);
                    eye_of((int)c.object - 0x2000, t, eye);
                    for (j = 0; j < 3; j++) e += (c.at[j] - eye[j]) * (c.at[j] - eye[j]);
                    w.camera = fmax(w.camera, sqrt(e));
                    cameras++;
                }
                at += sizeof *r + r->bytes;
            }
            for (i = 0; i < s_draws; i++) {
                const What *what = &s_what[i];
                const CaptureDraw *d;
                Mat got, cam = camera(what->view, t);
                const float *rows;
                double far = 0;
                if (what->quad < 0 && i % 60 && !s_own_ground) continue;
                if (s_cut && n == 120) continue;        /* shown as the game drew it: nothing to compare with */
                if (what->quad >= 0 && what->quad < 100 && hidden(what->quad, n - 1)) continue;    /* just come into view */
                d = nth_draw(f, i);
                rows = (const float *)data_of(f, d->constants_blob) + 96 * 4;
                for (j = 0; j < 16; j++) got.m[j] = rows[j];
                for (p = 0; p < 8; p++) {
                    double at[3] = { (p & 1) - .5, ((p >> 1) & 1) - .5, ((p >> 2) & 1) - .5 }, a[4], b[4], e;
                    Mat truth;
                    if (what->quad < 0) {       /* a point of the ground near the quads */
                        double h, l, c[3];
                        quad_place(what->view, t, c, &h, &l);
                        for (j = 0; j < 3; j++) at[j] = at[j] * 20 + c[j];
                        truth = cam;
                    } else if (what->quad == 200) {
                        double eye[3];
                        eye_of(what->view, t, eye);
                        truth = mul(cam, model(0.7, 0, 0, eye, 900));
                    } else if (what->quad == 100) {
                        truth = mul(cam, what->place);
                    } else if (what->part == PARTS - 1) {
                        const float *skin = (const float *)data_of(f, d->stream_blob[0]) + p * 12;
                        float right[SKIN * 4];
                        double r[3];
                        skin_at(what->quad, t, s_world_skin, right);
                        for (j = 0; j < 3; j++) { at[j] = skin[j]; r[j] = right[p * 12 + j]; }
                        truth = s_world_skin ? cam : mul(cam, part_place(what->quad, what->part, t));
                        project(&truth, r, b);
                    } else
                        truth = mul(cam, part_place(what->quad, what->part, t));
                    project(&got, at, a);
                    if (what->part != PARTS - 1) project(&truth, at, b);
                    /* metres across the view at that depth */
                    e = sqrt(pow((a[0] - b[0]) / 1.2, 2) + pow((a[1] - b[1]) / 1.6, 2) + pow(a[3] - b[3], 2));
                    if (e > far) far = e;
                }
                if (what->quad < 0) { if (far > w.ground) w.ground = far; }
                else if (what->quad == 200) { if (far / 900 > w.sky) w.sky = far / 900; }     /* in radians */
                else if (what->quad == 100) { if (far > w.post) w.post = far; }
                else if (!what->part) { if (far > w.body) w.body = far; if (what->quad == what->view && far > w.ripple) w.ripple = far; }
                else if (what->part <= 4) { if (far > w.tyre) w.tyre = far; }
                else if (far > w.rider) w.rider = far;
            }
        }
    }
    printf("%-46s ground %6.1f  own quad %6.1f  quads %7.1f  tyres %7.1f  riders %7.1f  posts %5.1f mm  sky %.2f mrad  camera %.1f mm\n", name,
           w.ground * 1e3, w.ripple * 1e3, w.body * 1e3, w.tyre * 1e3, w.rider * 1e3, w.post * 1e3, w.sky * 1e3, w.camera * 1e3);
    if (!cameras) w.camera = 1;
    return w;
}

static int s_failed;
static void hold(const char *name, Worst w, double own, double body, double tyre, double rider)
{
    if (w.camera > .002 || w.ground > .002 || w.post > .005 || w.sky > .0002 || w.ripple > own || w.body > body || w.tyre > tyre || w.rider > rider) {
        printf("  TOO FAR: %s\n", name);
        s_failed = 1;
    }
}

int main(int argc, char **argv)
{
    static const struct { const char *name; double speed, turning, side, origin; int world, views, hiding, cut, restyled, own_ground; } RIDE[] = {
        { "slow, bends", 10, 1, 1.3, 0, 0, 1, 0, 0 },
        { "60 mph, bends", 27, 1, 1.3, 0, 0, 1, 0, 0 },
        { "100 mph, wide bends", 45, .3, 1.3, 0, 0, 1, 0, 0 },
        { "150 mph, straight", 67, 0, 1.3, 0, 0, 1, 0, 0 },
        { "150 mph, riders' skin on the track itself", 67, 0, 1.3, 0, 1, 1, 0, 0 },
        { "100 mph, 4 km out on a large map", 45, .3, 1.3, 2800, 1, 1, 0, 0 },
        { "100 mph, two players", 45, .3, 1.3, 0, 0, 2, 0, 0 },
        { "120 mph, riders and posts come and go", 54, 0, 1.3, 0, 0, 1, 1, 0 },
        { "100 mph, the same, on bends, two players", 45, .4, 1.3, 0, 1, 2, 1, 0 },
        { "60 mph, the view cuts to another rider", 27, 1, 9, 0, 0, 1, 0, 1 },
        { "100 mph, side by side, drawn differently", 45, .3, 1.3, 0, 0, 1, 0, 0, 1 },
        { "100 mph, the same, skin on the track itself", 45, .3, 1.3, 0, 1, 1, 0, 0, 1 },
        { "120 mph, the same, and posts come and go", 54, 0, 1.3, 0, 0, 1, 1, 0, 1 },
        { "100 mph, on ground of ours", 45, .3, 1.3, 0, 0, 1, 0, 0, 0, 1 },
        { "150 mph, on ground of ours, 4 km out", 67, .3, 1.3, 2800, 0, 1, 0, 0, 0, 1 },
        { "150 mph, the same, two players", 67, 0, 1.3, 2800, 0, 2, 0, 0, 0, 1 },
    };
    int i, only = argc > 1 ? atoi(argv[1]) : -1;

    for (i = 0; i < (int)(sizeof RIDE / sizeof *RIDE); i++) {
        Worst w;
        if (only >= 0 && only != i) continue;
        s_speed = RIDE[i].speed; s_turning = RIDE[i].turning; s_side = RIDE[i].side; s_origin = RIDE[i].origin;
        s_world_skin = RIDE[i].world; s_views = RIDE[i].views; s_hiding = RIDE[i].hiding; s_cut = RIDE[i].cut; s_restyled = RIDE[i].restyled; s_own_ground = RIDE[i].own_ground;
        s_frame.used = 0; put(CAPTURE_RESET, "", 0, NULL, 0); Smooth_Take(&s_frame);
        w = run(RIDE[i].name, RIDE[i].speed > 50 ? 260 : 220);
        hold(RIDE[i].name, w, .002, .002, .01, .002);
    }
    s_own_ground = 0;
    if (only < 0 || only == 100) {
        s_failed |= extras(10, 0);
        s_failed |= extras(27, 0);
        s_failed |= extras(45, 0);
        s_failed |= extras(67, 0);
        s_failed |= extras(10, 3000);
        s_failed |= extras(67, 3000);
        s_failed |= extras(67, 5000);
        s_failed |= boost();
        s_failed |= smoke();
    }
    printf(s_failed ? "FAILED\n" : "ok\n");
    return s_failed;
}
