/* What hills hide is not drawn (vulkan\vk_hidden.inc), and nothing that can be seen is missing: a wood of objects before, on
 * and behind a mountain, drawn from many places with and without it, must give the same pictures. Says what each part of a
 * picture costs the processor. No game data. Run by test_hidden.py. */
#define main shadows_main
#include "quad_shadow_test.c"
#undef main
#include <time.h>

#ifndef MODELS
#define MODELS 12
#endif
#ifndef WOOD
#define WOOD   600
#endif
#define FACES  60                      /* boxes to a model */

static double hill(double x, double z)  /* as test_hidden.py makes it */
{
    double r = hypot(x, z) / 300, side = 6 * sin(x / 37) * cos(z / 53);
    return (r < 1 ? 150 * (0.5 + 0.5 * cos(3.14159265 * r)) : 0) + side + 6;
}

static double now_is(void)
{
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return t.tv_sec * 1e3 + t.tv_nsec / 1e6;
}

static float random_to(float most)
{
    static uint32_t seed = 7;
    seed = seed * 1664525u + 1013904223u;
    return (seed >> 8) / 16777216.0f * most;
}

static void put_models(void)
{
    static float points[FACES * 108];
    int m, f, i;

    for (m = 0; m < MODELS; m++) {
        for (f = 0; f < FACES; f++) {
            float at[3] = { random_to(3) - 1.5f, random_to(6), random_to(3) - 1.5f };
            for (i = 0; i < 108; i++)
                points[f * 108 + i] = box_points[i] * 0.3f + at[i % 3];
        }
        put_blob(100 + m, BLOB_VERTICES, points, sizeof points);
    }
}

#define SMALL_GROUND 200                /* the ground of a small map, which the game draws */
static void put_small_ground(void)
{
    static const int corner[6][2] = { { 0, 0 }, { 0, 1 }, { 1, 1 }, { 0, 0 }, { 1, 1 }, { 1, 0 } };
    static float points[128 * 128 * 18];
    int i, k;

    for (i = 0; i < 128 * 128; i++)
        for (k = 0; k < 6; k++) {
            float *p = points + i * 18 + k * 3;
            p[0] = (float)((i % 128 + corner[k][0]) * 8 - 512);
            p[2] = (float)((i / 128 + corner[k][1]) * 8 - 512);
            p[1] = (float)hill(p[0], p[2]);
        }
    put_blob(SMALL_GROUND, BLOB_VERTICES, points, sizeof points);
}

static int small;
static void put_wood(const View *v, const Place *wood, int count, int first)
{
    Place sky = { { 20, 0, 0, v->eye[0], 0, 20, 0, v->eye[1], 0, 0, 20, v->eye[2] } };
    CaptureDraw d;
    int i;

    begin_records(first);
    if (first)
        put_models();
    d = put_draw(v, whole, PLACED, BOX, 3, &sky, green);
    d.depth_write = d.count = 0;
    put(CAPTURE_DRAW, &d, sizeof d, NULL, 0);
    for (i = 0; i < 40; i++) {          /* bring the camera, as pieces of a track do */
        d = put_draw(v, whole, PLACED, PLANE, 0, &no_place, green);
        put(CAPTURE_DRAW, &d, sizeof d, NULL, 0);
    }
    for (i = 0; i < count; i++) {
        d = put_draw(v, whole, i & 1 ? LIT : PLACED, 100 + i % MODELS, FACES * 36, &wood[i], i & 1 ? red : green);
        put(CAPTURE_DRAW, &d, sizeof d, NULL, 0);
    }
    if (small) {
        d = put_draw(v, whole, PLACED, SMALL_GROUND, 128 * 128 * 6, &no_place, sand);
        put(CAPTURE_DRAW, &d, sizeof d, NULL, 0);
    }
}

/* One instruction, as the console's chip reads them: MAC `mac` of a, b (and the scalar unit's `ilu` of c), into a register. */
typedef struct { int kind, reg; } From;         /* 1 a register, 2 the vertex, 3 a constant */
static void ins(Shader *s, int mac, From a, From b, int to, int mask)
{
    uint32_t *w = &s->program[s->words];
    int constant = a.kind == 3 ? a.reg : b.kind == 3 ? b.reg : 0, vertex = a.kind == 2 ? a.reg : b.kind == 2 ? b.reg : 0;

    w[0] = 0;
    w[1] = mac << 21 | constant << 13 | vertex << 9 | 0x1B;
    w[2] = (uint32_t)(a.kind == 1 ? a.reg : 0) << 28 | a.kind << 26 | 0x1B << 17 | (b.kind == 1 ? b.reg : 0) << 13 | b.kind << 11;
    w[3] = mask << 24 | to << 20;
    s->words += 4;
}

/* Programs that place a point and nothing more, and others: only the first may be judged by the box round their points. */
static int programs(void)
{
    enum { MOVE = 1, TIMES, PLUS, DOT = 7 };
    const From point = { 2, 0 }, other = { 2, 3 }, r0 = { 1, 0 }, wind = { 3, 120 }, none = { 0, 0 };
    static Shader s;
    int kind, i, wrong = 0;

    for (kind = 0; kind < 6; kind++) {
        memset(&s, 0, sizeof s);
        s.world = 1;
        s.length = 3;
        s.declaration[0] = 1u << 29;
        s.declaration[1] = 2u << 29 | 0x32 << 16;
        s.declaration[2] = 0xFFFFFFFFu;
        if (kind == 1) ins(&s, MOVE, point, none, 0, 15);           /* a copy of it */
        if (kind == 2) ins(&s, PLUS, point, none, 0, 15);           /* moved by the wind */
        if (kind == 3) { ins(&s, MOVE, point, none, 0, 15); ins(&s, TIMES, r0, wind, 0, 15); }
        for (i = 0; i < 4; i++) {
            const From row = { 3, 96 + i };
            ins(&s, kind == 5 ? TIMES : DOT, kind == 0 || kind == 5 ? point : kind == 4 ? other : r0, row, 12, 8 >> i);
        }
        s.program[s.words - 1] |= 1;
        if (only_places(&s) != (kind < 2)) { printf("program %d judged wrongly  WRONG\n", kind); wrong++; }
    }
    return wrong;
}

static double middle_of_9(double *t)
{
    int i, j;
    for (i = 0; i < 9; i++)
        for (j = i + 1; j < 9; j++)
            if (t[j] < t[i]) { double k = t[i]; t[i] = t[j]; t[j] = k; }
    return t[4];
}

#ifndef NOT_THE_WHOLE_TEST
int main(int argc, char **argv)
{
    static Place wood[WOOD];
    CaptureFrame frame = { 0 };
    int i, turn, off, places = 0, wrong_places = 0, most_hidden = 0, most_small = 0;

    (void)argc;
    records = malloc(64 << 20);
    picture_back = malloc(54 + WIDE * HIGH * 4);
    plain_back = malloc(54 + WIDE * HIGH * 4);
    for (i = 0; i < WOOD; i++) {
        double x = random_to(1400) - 700, z = random_to(1400) - 700;
        if (i > WOOD / 3) { x = random_to(400) - 200; z = 350 + random_to(300); }      /* most of it behind */
        wood[i] = place_at(x, hill(x, z) - 0.3, z, random_to(6), 0, 0.7 + random_to(1));
    }
    VkRenderer_Create(1, argv[1], failed);
    VkRenderer_SetScenery(Scenery_Open());
    make_shaders();
    wrong_places = programs();
    map_file = argv[2];
    begin_records(1);
    put_models();
    put_small_ground();
    play(NULL, 0);
    for (turn = 0; turn < 44; turn++) {
        /* the last few on a small map: terrain.json has its heights */
        small = turn >= 30;
        map_file = small ? "" : argv[2];
        map_folder = small ? argv[3] : NULL;
        double round = turn * 0.31, far = turn % 5 ? 330 + turn * 7 : 60 + turn * 5, x = far * sin(round), z = -far * cos(round);
        double y = hill(x, z) + 2 + turn % 4 * turn;
        View v = look_at(x, y, z, turn % 3 * 60, hill(0, 0) * (turn % 2), turn % 7 * 40, 640.0 / 480);
        long differ = 0;

        memcpy(eye_now, v.eye, sizeof eye_now);
        for (off = 1; off >= 0; off--) {
            for (i = 0; i < (off ? 8 : 2); i++) {   /* the ground made round a place comes some pictures late */
                put_wood(&v, wood, WOOD, 0);
                hills.off = off;
                play(NULL, 0);
            }
            read_back(off ? plain_back : picture_back);
        }
        for (i = 54; i < 54 + WIDE * HIGH * 4; i += 4)
            differ += memcmp(picture_back + i, plain_back + i, 3) != 0;
        places++;
        wrong_places += differ != 0;
        if (differ)
            printf("place %d: %ld pixels differ  WRONG\n", turn, differ);
        i = WOOD + 41 + small - (int)s_stats.draws;
        if (i > most_hidden) most_hidden = i;
        if (small && i > most_small) most_small = i;
        { char name[40]; snprintf(name, sizeof name, "hidden %d", turn); keep(name); }
    }
    printf("%d places, %d of them wrong; up to %d of %d objects left out, on a small map %d\n", places, wrong_places, most_hidden, WOOD, most_small);
    if (most_small < WOOD / 3) { printf("too few on a small map  WRONG\n"); wrong_places++; }
    small = 0;
    map_file = argv[2];
    map_folder = NULL;

    /* a centimetre to each side of a tile's edge the ground is made round another tile, and looks the same */
    for (turn = 0; turn < 3; turn++) {
        long seen = 0;
        int most = 0;

        for (off = 1; off >= 0; off--) {
            double x = (turn == 1 ? 256 : 128) + (off ? -0.01 : 0.01), z = turn == 2 ? -384 + (off ? -0.01 : 0.01) : -420;
            View v = look_at(x, hill(x, z) + 12, z, 0, 60, 0, 640.0 / 480);

            memcpy(eye_now, v.eye, sizeof eye_now);
            for (i = 0; i < 10; i++) {
                put_wood(&v, wood, 0, 0);
                play(NULL, 0);
            }
            read_back(off ? plain_back : picture_back);
            { char name[40]; snprintf(name, sizeof name, "edge %d %d", turn, off); keep(name); }
        }
        for (i = 54; i < 54 + WIDE * HIGH * 4; i++) {
            int apart = abs(picture_back[i] - plain_back[i]);
            if (i % 4 == 1) continue;                   /* the fourth of each: no colour */
            most = apart > most ? apart : most;
            seen += apart > 8;
        }
        printf("over a tile's edge: %ld of %d values differ by more than 8, the most by %d\n", seen, WIDE * HIGH * 3, most);
        if (seen > WIDE * HIGH * 3 / 2000) { printf("the ground is seen to change  WRONG\n"); wrong_places++; }
    }

    /* what it costs: the mountain between the eye and most of them */
    {
        double take[9], blend[9], all[2][9], card[2] = { 0, 0 };
        unsigned drawn[2];

        for (off = 1; off >= 0; off--) {
            Smooth_Forget();
            for (i = 0; i < 12; i++) {
                double x = 0, z = -380 + i * 0.4, t;
                View v = look_at(x, hill(x, z) + 3, z, 0, 60, 0, 640.0 / 480);
                const CaptureFrame *f;
                size_t at = 0;

                memcpy(eye_now, v.eye, sizeof eye_now);
                put_wood(&v, wood, WOOD, 0);
                frame.data = records; frame.used = used;
                t = now_is();
                Smooth_Take(&frame);
                if (i > 2) take[i - 3] = now_is() - t;
                t = now_is();
                f = Smooth_Picture(0.5f);
                if (i > 2) blend[i - 3] = now_is() - t;
                hills.off = off;
                VkRenderer_BeginFrame();
                card[off] = VkRenderer_GpuMs();
                t = now_is();
                VkRenderer_TakeQuads(f->data, f->used);
                while (at < f->used) {
                    const CaptureRecord *r = (const CaptureRecord *)(f->data + at);
                    VkRenderer_Record(r->type, r + 1, r->bytes);
                    at += sizeof *r + r->bytes;
                }
                VkRenderer_EndFrame();
                if (i > 2) all[off][i - 3] = now_is() - t;
                drawn[off] = s_stats.draws;
            }
            printf("%s: a game frame taken in %.2f ms, a picture blended in %.2f, recorded in %.2f (%u draws), the card %.1f ms\n",
                   off ? "all drawn" : "hidden left out", middle_of_9(take), middle_of_9(blend), middle_of_9(all[off]), drawn[off], card[off]);
        }
        if (drawn[0] * 2 > drawn[1]) { printf("too few left out  WRONG\n"); wrong_places++; }
    }
    VkRenderer_Close();
    printf("complaints from Vulkan's checks: %u\n", VkRenderer_Complaints());
    return wrong_places || VkRenderer_Complaints() ? 1 : 0;
}
#endif
