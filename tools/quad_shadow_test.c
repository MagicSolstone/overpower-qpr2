/* Shadows under quads, drawn by the real renderer on made-up pictures and read back:
 * each must lie where the light puts it, whatever else is in the frame. Also that a quad's
 * place is blended with its frame (smooth.c). No game data. Run by test_quad_shadows.py. */
#include "vulkan/vk_renderer.c"
#include "smooth.h"

void qpr2_trace_frame(void) { }
int xbox_translate_path(const char *wanted, HostPath *path, uint32_t size) { (void)wanted; (void)path; (void)size; return 0; }
int Replacements_Open(void) { return 0; }
int Replacements_Find(const uint8_t *data, size_t bytes, unsigned *width, unsigned *height, const uint32_t **pixels)
{
    (void)data; (void)bytes; (void)width; (void)height; (void)pixels;
    return 0;
}

static void failed(void) { printf("Vulkan failed\n"); exit(3); }

static const float light[3] = { -0.17509f, 0.82666f, -0.53477f };
static const float middle[3] = { 0, -0.65f, 0.235f };       /* the picture's origin, from the quad's */
static const CaptureTarget screen = { 0x100, 0x200, 640, 480 };
#define ACROSS 40.0f                                        /* metres across the screen */

/* The camera of a picture: 20 m up the light, 2.75 m across. */
static void picture_rows(const float frame[9], float rows[12])
{
    float l[3], r[3], u[3];
    int k;

    for (k = 0; k < 3; k++)                                 /* the light, in the quad's frame */
        l[k] = light[0] * frame[k * 3] + light[1] * frame[k * 3 + 1] + light[2] * frame[k * 3 + 2];
    r[0] = l[2]; r[1] = 0; r[2] = -l[0];
    unit(r);
    u[0] = r[1] * l[2] - r[2] * l[1]; u[1] = r[2] * l[0] - r[0] * l[2]; u[2] = r[0] * l[1] - r[1] * l[0];
    for (k = 0; k < 3; k++) {
        rows[k] = 14.5f * r[k];
        rows[4 + k] = 14.5f * u[k];
        rows[8 + k] = -l[k];
    }
    for (k = 0; k < 3; k++)
        rows[4 * k + 3] = (k == 2 ? 1.0f : 0.0f) - (rows[4 * k] * middle[0] + rows[4 * k + 1] * middle[1] + rows[4 * k + 2] * middle[2]);
}

static void fill(const CaptureTarget *t, float alpha, float depth)
{
    VkClearAttachment what[2];
    VkClearRect where;
    Target *target = use_target(t);

    memset(what, 0, sizeof what);
    memset(&where, 0, sizeof where);
    where.layerCount = 1;
    where.rect.extent.width = target->width;
    where.rect.extent.height = target->height;
    what[0].aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
    what[0].clearValue.color.float32[0] = what[0].clearValue.color.float32[1] = what[0].clearValue.color.float32[2] = 1;
    what[0].clearValue.color.float32[3] = alpha;
    what[1].aspectMask = VK_IMAGE_ASPECT_DEPTH_BIT;
    what[1].clearValue.depthStencil.depth = depth;
    begin_pass(target);
    vkCmdClearAttachments(now->cb, 2, what, 1, &where);
}

/* As if the game had just drawn the `of`th quad's picture, all of it dark, at its `n`th address. */
static void draw_picture(int n, int of)
{
    CaptureTarget t = { 0x10000u * (n + 1), 0x8000, 256, 256 };
    CaptureDraw d;
    MaskRows *rows;
    float frame[9];
    int k;

    memset(&d, 0, sizeof d);
    d.target = t;
    d.viewport[0] = d.viewport[1] = 1;
    d.viewport[2] = d.viewport[3] = 254;
    fill(&t, 1, 1);
    note_picture(&d, use_target(&t));
    rows = mask_rows_of(t.color, 1);
    rows->last = s_frame;
    rows->n = 1;
    rows->seen[0].count = 9;
    for (k = 0; k < GAME_CAMERAS; k++)
        quad_frame(picture_pose(t.color, k), rows->frame[k]);
    quad_frame(&frame_quads[of], frame);
    picture_rows(frame, rows->seen[0].rows);
    t.color |= MASK_BIT;
    t.depth |= MASK_BIT;
    fill(&t, 1, 0.5f);
}

/* Looks straight down at flat ground at height 0, `x`, `z` in the middle of part `part` of `parts`. */
static void view(float x, float z, int part, int parts, const float rows_scale)
{
    float s = 2 / ACROSS * rows_scale;
    float rows[16] = { s, 0, 0, -s * x, 0, 0, s * 640 / 480 * parts, -s * 640 / 480 * parts * z, 0, -0.01f, 0, 0.5f, 0, 0, 0, 1 };
    Target *t = use_target(&screen);
    VkViewport vp = { 0, 0, (float)t->width, 0, 0, 1 };
    VkRect2D inside = { { 0, 0 }, { t->width, 0 } };

    vp.y = (float)t->height * (part + 1) / parts;
    vp.height = -(float)t->height / parts;
    inside.offset.y = (int)(t->height * part / parts);
    inside.extent.height = t->height / parts;
    draw_under_quads(t, rows, &vp, &inside, frame_quads, frame_quad_count);
}

static uint8_t *picture_back;
static long dark_at(int part, int parts, float x, float z, float *cx, float *cz)
{
    int px, py, top = 480 * part / parts, high = 480 / parts;
    double sx = 0, sy = 0;
    long n = 0;

    for (py = top; py < top + high; py++)
        for (px = 0; px < 640; px++)
            if (picture_back[54 + 4 * (py * 640 + px)] < 200) {
                sx += px + 0.5;
                sy += py + 0.5 - top;
                n++;
            }
    *cx = n ? (float)(x + (sx / n / 640 - 0.5) * ACROSS) : 0;
    *cz = n ? (float)(z + (0.5 - sy / n / high) * ACROSS * high / 640) : 0;
    return n;
}

static void read_back(void)
{
    FILE *f;

    VkRenderer_EndFrame();
    if (!VkRenderer_Save("shadow.bmp") || !(f = fopen("shadow.bmp", "rb"))) { printf("no picture\n"); exit(3); }
    if (fread(picture_back, 1, 54 + 640 * 480 * 4, f) != 54 + 640 * 480 * 4) exit(3);
    fclose(f);
}

static QuadPlace quad_at_height(float x, float y, float z, float heading, int player, uint32_t picture, uint32_t body)
{
    QuadPlace q = { { x, y, z }, { sinf(heading), 0, cosf(heading) }, { 0, 1, 0 }, player, picture, body };
    return q;
}

static int bad;
static void expect(const char *what, float x, float y, float z, long n, float cx, float cz)
{
    float wx = x - light[0] / light[1] * y, wz = z - light[2] / light[1] * y;
    int ok = n > 100 && fabsf(cx - wx) < 0.1f && fabsf(cz - wz) < 0.1f;

    printf("%s: %ld dark pixels round %.2f, %.2f; the light says %.2f, %.2f%s\n", what, n, cx, cz, wx, wz, ok ? "" : "  WRONG");
    bad += !ok;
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
        QuadPlace a = quad_at_height(100.0f + i, 5, 0, 0, 1, 0, 0x5000), b = quad_at_height(50.0f - i * 20, 5, 0, 0, 0, 7, 0x6000);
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

int main(int argc, char **argv)
{
    static const Scenery none = { NULL, NULL };
    static const float heights[] = { 0.6f, 3, 8, 14 };
    float cx, cz;
    char what[80];
    long n;
    int i;

    (void)argc;
    picture_back = malloc(54 + 640 * 480 * 4);
    smooth_test();
    VkRenderer_Create(1, argv[1], failed);
    scenery = &none;
    for (i = 0; i < 4; i++) {
        VkRenderer_BeginFrame();
        frame_quads[0] = quad_at_height(500, heights[i], -300, 0.9f, 1, 0, 0x5000);
        frame_quad_count = 1;
        draw_picture(0, 0);
        fill(&screen, 1, 0.5f);
        view(500, -300, 0, 1, 1);
        read_back();
        n = dark_at(0, 1, 500, -300, &cx, &cz);
        snprintf(what, sizeof what, "%.1f m up", heights[i]);
        expect(what, 500, heights[i], -300, n, cx, cz);
    }
    /* two views of one picture, each with its own rider, and a third rider's picture drawn as often */
    for (i = 0; i < 6; i++) {
        VkRenderer_BeginFrame();
        frame_quads[0] = quad_at_height(0, 1, 0, 0, 1, 0x10000, 0x5000);
        frame_quads[1] = quad_at_height(900, 2, 70, 2, 1, 0, 0x6000);
        frame_quads[2] = quad_at_height(-900, 2, 70, 1, 0, 0x30000, 0x7000);
        frame_quad_count = 3;
        draw_picture(0, 0);
        draw_picture(1, 1);
        draw_picture(2, 2);
        fill(&screen, 1, 0.5f);
        view(0, 0, 0, 2, 1);
        view(900, 70, 1, 2, 1);
        read_back();
    }
    n = dark_at(0, 2, 0, 0, &cx, &cz);
    expect("split screen, first", 0, 1, 0, n, cx, cz);
    n = dark_at(1, 2, 900, 70, &cx, &cz);
    expect("split screen, second", 900, 2, 70, n, cx, cz);
    /* far more pictures than there is room to remember: later races still get theirs */
    for (i = 3; i < 90; i++) {
        VkRenderer_BeginFrame();
        frame_quads[0] = quad_at_height(0, 1, 0, 0, 0, 0x10000u * (i + 1), 0x5000);
        frame_quad_count = 1;
        draw_picture(i, 0);
        fill(&screen, 1, 0.5f);
        view(0, 0, 0, 1, 1);
        if (i < 89)
            VkRenderer_EndFrame();
    }
    read_back();
    n = dark_at(0, 1, 0, 0, &cx, &cz);
    expect("the 90th picture", 0, 1, 0, n, cx, cz);
    VkRenderer_Close();
    printf("complaints from Vulkan's checks: %u\n", VkRenderer_Complaints());
    return bad || VkRenderer_Complaints() ? 1 : 0;
}
