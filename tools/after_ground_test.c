/* What the game draws after the ground of a custom map must be there: leaves, a rider just put back, the display and the
 * menus. The game draws nearly all of it by index, and the ground of a large map has indices of its own, which it once left
 * bound (tests 11 to 16): the rest of the picture was gone. The same view is drawn by index and without, which must give the
 * same picture, with each of the things that go in with the ground turned on in turn. No game data. Run by
 * test_after_ground.py. */
#define NOT_THE_WHOLE_TEST
#include "hidden_test.c"

#define TREES 60
static const float yellow[3] = { 1, 1, 0 }, blue[3] = { 0, 0, 1 }, pink[3] = { 1, 0, 1 };
static int by_index;

/* the draw as it is, or by index: 0, 1, 2 ... */
static void put_late(CaptureDraw d, int kept)
{
    static uint16_t order[FACES * 36];
    uint32_t i;

    if (by_index) {
        for (i = 0; i < FACES * 36; i++)
            order[i] = (uint16_t)i;
        d.index_blob = kept ? 300 : put_blob(0, BLOB_INDICES, order, d.count * 2);
    }
    put(CAPTURE_DRAW, &d, sizeof d, NULL, 0);
}

static void put_indices(void)           /* kept from one picture to the next, as a model's are */
{
    static uint16_t order[FACES * 36];
    int i;

    for (i = 0; i < FACES * 36; i++)
        order[i] = (uint16_t)i;
    put_blob(300, BLOB_INDICES, order, sizeof order);
}

/* a piece of the display, placed without perspective */
static void put_display(const View *v, float x, float y, int depth)
{
    CaptureDraw d = put_draw(v, whole, PLACED, BOX, 36, &no_place, yellow);
    float (*k)[4] = (float (*)[4])(records + used - 128 * 4 - sizeof(CaptureBlob) - sizeof(CaptureRecord) - CAPTURE_CONSTANTS);

    memset(k + 96, 0, 64);
    k[96][0] = 60 / 320.0f;
    k[96][3] = x / 320 - 1;
    k[97][1] = 40 / 240.0f;
    k[97][3] = 1 - y / 240;
    k[98][3] = 0.01f;
    k[99][3] = 1;
    d.depth_test = depth;
    d.depth_write = 0;
    d.blend = 1;
    d.blend_source = 0x302;
    d.blend_dest = 0x303;
    d.fog_enable = 0;
    put_late(d, 1);
}

static void put_scene(const View *v, const Place *wood)
{
    float card[12];
    CaptureDraw d;
    int i;

    put_wood(v, wood, TREES, 0);
    for (i = 0; i < TREES; i++) {       /* leaves */
        Place p = wood[i];
        p.m[7] += 3;
        d = put_draw(v, whole, PLACED, 100 + i % MODELS, FACES * 36, &p, pink);
        d.blend = 1;
        d.blend_source = 0x302;
        d.blend_dest = 0x303;
        d.depth_write = 0;
        put_late(d, 1);
    }
    for (i = 0; i < 12; i++) {          /* a card in front of the eye, its points and indices sent anew */
        double a = i / 3 == 1 || i / 3 == 2 ? 0.7 : -0.7, b = i / 3 > 1 ? 0.7 : -0.7;
        card[i] = (float)(v->eye[i % 3] + 5 * v->ahead[i % 3] + a * v->right[i % 3] + b * v->up[i % 3]);
    }
    d = put_draw(v, whole, PLACED, put_blob(0, BLOB_VERTICES, card, sizeof card), 4, &no_place, blue);
    d.primitive = 6;
    d.fog_enable = 0;
    put_late(d, 0);
    put_display(v, 100, 60, 1);
    put_display(v, 540, 60, 0);
}

static int count_of(const uint8_t *p, int b, int g, int r)
{
    int i, n = 0;

    for (i = 54; i < 54 + WIDE * HIGH * 4; i += 4)
        n += abs(p[i] - b) < 12 && abs(p[i + 1] - g) < 12 && abs(p[i + 2] - r) < 12;
    return n;
}

int main(int argc, char **argv)
{
    static const char *const with[] = { "the ground alone", "water", "lamps", "a light of the map's own", "all of these", "and the effects" };
    static const Water lake = { { { 0, 0, -350, 0.8f, 0.6f, 100, 70, 0.10f, 0.30f, 0.36f, 0.4f } }, 1 };
    static const float lamp[1][8] = { { 0, 14, -390, 30, 1, 0.8f, 0.5f, 1.5f } };
    static const float scene[3] = { 0.5f, 0.5f, 0.6f }, sky[3] = { 0.4f, 0.4f, 0.6f }, as_it_is[3] = { 1, 1, 1 };
    static Place wood[TREES];
    int i, k, wrong = 0;

    (void)argc;
    records = malloc(64 << 20);
    picture_back = malloc(54 + WIDE * HIGH * 4);
    plain_back = malloc(54 + WIDE * HIGH * 4);
    for (i = 0; i < TREES; i++) {
        double x = random_to(120) - 60, z = -330 + random_to(80);
        wood[i] = place_at(x, hill(x, z), z, random_to(6), 0, 1);
    }
    VkRenderer_Create(1, argv[1], failed);
    VkRenderer_SetScenery(Scenery_Open());
    make_shaders();
    map_file = argv[2];
    begin_records(1);
    put_blob(BOX, BLOB_VERTICES, box_points, sizeof box_points);
    put_models();
    put_indices();
    play(NULL, 0);
    for (k = 0; k < 6; k++) {
        View v = look_at(0, hill(0, -400) + 6, -400, 0, hill(0, -330) + 6, -330, 640.0 / 480);
        long differ = 0;
        int shown;

        VkRenderer_SetTrackWater(k == 1 || k > 3 ? &lake : NULL);
        VkRenderer_SetTrackLamps(lamp, k == 2 || k > 3 ? 1 : 0);
        VkRenderer_SetTrackLight(k > 2 ? scene : as_it_is, k > 2 ? sky : as_it_is);
        VkRenderer_SetLook("atmosphere", k == 5 ? 2 : 0);
        VkRenderer_SetLook("bloom", k == 5 ? 2 : 0);
        water_clock = 1;                /* the waves stand still */
        memcpy(eye_now, v.eye, sizeof eye_now);
        for (by_index = 0; by_index < 2; by_index++) {
            for (i = 0; i < 6; i++) {
                put_scene(&v, wood);
                play(NULL, 0);
            }
            read_back(by_index ? picture_back : plain_back);
        }
        for (i = 54; i < 54 + WIDE * HIGH * 4; i += 4)
            differ += memcmp(picture_back + i, plain_back + i, 3) != 0;
        shown = count_of(picture_back, 0, 255, 255);
        printf("%s: display %d pixels, %ld pixels not as without indices%s\n", with[k], shown, differ,
               differ || !shown ? "  WRONG" : "");
        wrong += differ || !shown;
        { char name[40]; snprintf(name, sizeof name, "after ground %d", k); keep(name); }
    }
    VkRenderer_Close();
    printf("complaints from Vulkan's checks: %u\n", VkRenderer_Complaints());
    return wrong || VkRenderer_Complaints() ? 1 : 0;
}
