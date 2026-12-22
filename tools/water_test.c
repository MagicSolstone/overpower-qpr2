/* The water of a custom map, drawn by the real renderer: a lake in a hollow, held pixel by pixel against the line of
 * sight worked out here: water where it meets the sheet before the ground or a box, and nothing changed anywhere else.
 * No game data. Run by test_water.py. */
#define main shadows_main
#include "quad_shadow_test.c"
#undef main

static double land(double x, double z)  /* as test_water.py makes it: a hollow in hills */
{
    double r = hypot(x, z) / 90;
    return r < 1 ? -8 * (0.5 + 0.5 * cos(3.14159265 * r)) + 2 * r * r : 2 + 0.06 * (r * 90 - 90) + 9 * sin(x / 41) * sin(z / 33) * fmin(1, r - 1);
}

typedef struct { double x, z, tall, wide; } Post;
static const Post posts[] = { { 12, 20, 14, 5 }, { -30, 45, 22, 7 }, { 5, -12, 3, 2 } };
#define POSTS 3

static void put_lake(const View *v, const uint32_t area[4], int sky, int again)
{
    Place dome = { { 20, 0, 0, v->eye[0], 0, 20, 0, v->eye[1], 0, 0, 20, v->eye[2] } };
    CaptureDraw d;
    int i;

    if (sky) {
        d = put_draw(v, area, PLACED, BOX, 3, &dome, green);
        d.depth_write = d.count = 0;
        put(CAPTURE_DRAW, &d, sizeof d, NULL, 0);
    }
    for (i = 0; i < 40; i++) {
        d = put_draw(v, area, PLACED, PLANE, 0, &no_place, green);
        put(CAPTURE_DRAW, &d, sizeof d, NULL, 0);
    }
    for (i = 0; i < POSTS; i++) {
        const Post *p = &posts[i];
        double low = land(p->x, p->z) - 1;
        Place at = { { p->wide, 0, 0, p->x, 0, p->tall, 0, low + p->tall / 2, 0, 0, p->wide, p->z } };
        d = put_draw(v, area, LIT, BOX, 36, &at, red);
        put(CAPTURE_DRAW, &d, sizeof d, NULL, 0);
    }
    (void)again;
}

static double how_far;                          /* to the ground or a post, along the line */
static void meet(const double from[3], const double way[3])
{
    double t, step = 0.05;
    int i, k;

    how_far = 1e9;
    for (t = 0.1; t < 900; t += step, step = fmax(0.05, t * 0.001))
        if (from[1] + way[1] * t < land(from[0] + way[0] * t, from[2] + way[2] * t)) { how_far = t; break; }
    for (i = 0; i < POSTS; i++) {
        const Post *p = &posts[i];
        double low = land(p->x, p->z) - 1, a = 0, b = 1e9;
        double lo[3] = { p->x - p->wide / 2, low, p->z - p->wide / 2 }, hi[3] = { p->x + p->wide / 2, low + p->tall, p->z + p->wide / 2 };
        for (k = 0; k < 3; k++) {
            double u = (lo[k] - from[k]) / way[k], w = (hi[k] - from[k]) / way[k];
            a = fmax(a, fmin(u, w));
            b = fmin(b, fmax(u, w));
        }
        if (a < b && a < how_far) how_far = a;
    }
}

static const Water lake = { { { 0, 0, 0, 0.8f, 0.6f, 100, 70, 0.10f, 0.30f, 0.36f, 0.4f } }, 1 };

static void draw(const View *v, const uint32_t area[4], const Water *w, int sky, uint8_t *into)
{
    int i;

    memcpy(eye_now, v->eye, sizeof eye_now);
    VkRenderer_SetTrackWater(w);
    for (i = 0; i < 8; i++) {
        begin_records(0);
        put_lake(v, area, sky, i);
        play(NULL, 0);
    }
    read_back(into);
}

static int brightness(const uint8_t *p) { return p[0] + p[1] + p[2]; }

int main(int argc, char **argv)
{
    static const double eyes[][6] = {           /* from, to */
        { 0, 9, -95, 0, 0, 0 }, { -70, 3, -40, 10, 0, 20 }, { 30, 40, -60, 0, -4, 0 }, { 60, 2, 60, 0, 1, 0 }, { 0, 1, 40, 4, 0.4, -40 } };
    static const uint32_t left[4] = { 0, 0, WIDE / 2, HIGH }, right[4] = { WIDE / 2, 0, WIDE / 2, HIGH };
    int turn, wrong = 0, i, x, y;

    (void)argc;
    records = malloc(16 << 20);
    picture_back = malloc(54 + WIDE * HIGH * 4);
    plain_back = malloc(54 + WIDE * HIGH * 4);
    VkRenderer_Create(1, argv[1], failed);
    VkRenderer_SetScenery(Scenery_Open());
    make_shaders();
    map_file = argv[2];
    water_clock = 12.5;
    begin_records(1);
    play(NULL, 0);
    for (turn = 0; turn < 7; turn++) {
        const double *e = eyes[turn < 5 ? turn : 0];
        const uint32_t *area = turn == 5 ? left : turn == 6 ? right : whole;
        View v = look_at(e[0], e[1], e[2], e[3], e[4], e[5], (double)area[2] / area[3]);
        long in = 0, missing = 0, extra_ones = 0, outside = 0;
        char name[40];

        draw(&v, area, NULL, 1, plain_back);
        draw(&v, area, &lake, 1, picture_back);
        for (y = 0; y < HIGH; y += 3)
            for (x = 0; x < WIDE; x += 3) {
                const uint8_t *a = picture_back + 54 + (y * WIDE + x) * 4, *b = plain_back + (a - picture_back);
                double sx = ((x + 0.5 - area[0]) / area[2] * 2 - 1) / v.wide, sy = (1 - (y + 0.5) / HIGH * 2) / v.high, way[3], t, long_ago;
                int changed = memcmp(a, b, 3) != 0, wet = 0, k;

                if (x < (int)area[0] || x >= (int)(area[0] + area[2])) { outside += changed; continue; }
                for (k = 0; k < 3; k++)
                    way[k] = v.ahead[k] + sx * v.right[k] + sy * v.up[k];
                long_ago = sqrt(dot3(way, way));
                for (k = 0; k < 3; k++) way[k] /= long_ago;
                meet(v.eye, way);
                t = way[1] < 0 ? -v.eye[1] / way[1] : 1e9;
                if (t < 900) {
                    double px = v.eye[0] + way[0] * t, pz = v.eye[2] + way[2] * t, a1 = px * 0.8 + pz * 0.6, b1 = pz * 0.8 - px * 0.6;
                    wet = fabs(a1) < 100 && fabs(b1) < 70;
                    if (fabs(fabs(a1) - 100) < 0.02 * t || fabs(fabs(b1) - 70) < 0.02 * t) continue;
                }
                if (t < 900 && fabs(how_far - t) < 0.4 + 0.02 * t) continue;     /* at the shore either will do */
                wet = wet && how_far > t;
                in += wet;
                missing += wet && !changed;
                extra_ones += !wet && changed;
            }
        printf("view %d: water in %ld points, missing in %ld, %ld where there is none, %ld in the other half\n", turn, in, missing, extra_ones, outside);
        if (in < 500 || missing > in / 100 || extra_ones > 25 || outside) { printf("WRONG\n"); wrong++; }
        snprintf(name, sizeof name, "water %d", turn);
        keep(name);
    }
    /* the post beyond the lake is seen in it upside down: red below its foot */
    {
        View v = look_at(-25, 2.5, -45, -30, 1, 45, 640.0 / 480);
        long seen = 0;
        draw(&v, whole, NULL, 1, plain_back);
        draw(&v, whole, &lake, 1, picture_back);
        for (i = 54; i < 54 + WIDE * HIGH * 4; i += 4)
            seen += memcmp(picture_back + i, plain_back + i, 3) && picture_back[i + 2] > picture_back[i + 1] + 25 && plain_back[i + 2] < plain_back[i + 1] + 60;
        printf("mirrored red in %ld points\n", seen);
        if (seen < 1500) { printf("the lake mirrors nothing  WRONG\n"); wrong++; }
        keep("water mirror");
    }
    /* deeper is darker, looking straight down */
    {
        View v = look_at(0.1, 60, 0, 0, 0, 0.1, 640.0 / 480);
        int middle, side;
        draw(&v, whole, &lake, 1, picture_back);
        middle = brightness(picture_back + 54 + (HIGH / 2 * WIDE + WIDE / 2 - 40) * 4);
        side = brightness(picture_back + 54 + (HIGH / 2 * WIDE + 4) * 4);
        printf("from above: %d in the middle, %d near the shore\n", middle, side);
        if (middle + 40 > side) { printf("the depth does not show  WRONG\n"); wrong++; }
        keep("water above");
    }
    /* the eye under it, and one lower than the sheet but beside it */
    for (turn = 0; turn < 2; turn++) {
        View v = turn ? look_at(300, land(300, 0) < 0 ? -1 : -1, 0, 0, -1, 0, 640.0 / 480) : look_at(-20, -2.5, 0, 20, -2, 5, 640.0 / 480);
        long differ = 0;
        draw(&v, whole, NULL, 1, plain_back);
        draw(&v, whole, &lake, 1, picture_back);
        for (i = 54; i < 54 + WIDE * HIGH * 4; i += 4)
            differ += memcmp(picture_back + i, plain_back + i, 3) != 0;
        printf("%s: %ld points changed\n", turn ? "beside it" : "under it", differ);
        if (turn ? differ : differ < WIDE * HIGH * 9 / 10) { printf("WRONG\n"); wrong++; }
        if (!turn) keep("water under");
    }
    /* the menus' models have no sky, and no water; and the waves move */
    {
        View v = look_at(0, 9, -95, 0, 0, 0, 640.0 / 480);
        long differ = 0, moved = 0;
        map_file = "";
        draw(&v, whole, NULL, 0, plain_back);
        draw(&v, whole, &lake, 0, picture_back);
        for (i = 54; i < 54 + WIDE * HIGH * 4; i += 4) differ += memcmp(picture_back + i, plain_back + i, 3) != 0;
        map_file = argv[2];
        draw(&v, whole, &lake, 1, plain_back);
        water_clock = 12.6;
        draw(&v, whole, &lake, 1, picture_back);
        for (i = 54; i < 54 + WIDE * HIGH * 4; i += 4) moved += memcmp(picture_back + i, plain_back + i, 3) != 0;
        printf("without a sky %ld points changed; a tenth of a second later %ld\n", differ, moved);
        if (differ || moved < 3000) { printf("WRONG\n"); wrong++; }
    }
    VkRenderer_Close();
    printf("complaints from Vulkan's checks: %u\n", VkRenderer_Complaints());
    return wrong || VkRenderer_Complaints() ? 1 : 0;
}
