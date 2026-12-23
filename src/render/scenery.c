/* See scenery.h.
 *
 * The quads pass through the objects; the ground (own_ground.h) they can ride
 * on. A tiled ground (QGT1) is drawn only around the camera, in less detail
 * farther away, textured (ground_mesh.h); one of a single grid (QGR1) is drawn
 * whole in flat colours. The light and fog are read off the game's own draws.
 *
 * The camera. A draw's vertex constants c96..c99 turn its own coordinates into
 * clip space. Screen position is clip.xyz / clip.w * c58 + c59. The game draws a
 * view in this order: shadows (off screen), quads and riders, sky, ground and
 * scenery, see-through effects, HUD. The ground is stored in world coordinates,
 * so the first draw after the sky carries the camera itself; quads and objects
 * have matrices of their own. The sky is the one solid draw that does not write
 * depth and whose matrix is scaled up.
 *
 * A view with no sky draw shows nothing of ours, and a custom track whose ground
 * is made of placed models may give a wrong camera: not tried. */
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include "host.h"
#undef near                     /* windows.h makes nothing of these words */
#undef far
#include "ground_camera.h"
#include "ground_mesh.h"
#include "own_ground.h"
#include "scenery.h"
#include "custom_tracks.h"

static const char *s_folder;
static char s_track[32];            /* whose objects are loaded */
static SceneryInstance *s_instances;
static unsigned s_count, s_vertices;
/* The ground each part of the screen is drawn with. One for all did not do:
 * players apart need different tiles, and rebuilding it for every view left all
 * but the first with none and cost each frame several rebuilds. */
static struct View {
    void *ground;                       /* as SceneryData has it */
    unsigned vertices, indices, own, stamp;     /* built from this ground; changed at */
    int near_x, near_z, far;            /* the camera's tile, tiles drawn out */
    GroundMeshCache cache;
} s_view[4];
static unsigned s_stamp, s_shared, s_shared_own;    /* one count of changes */
static uint8_t *s_shadow;
static unsigned s_shadow_side, s_shadow_version;
static OwnGround s_own;             /* the renderer's copy of the ground */
static GameCamera s_frame_cameras[GAME_CAMERAS];
static int s_frame_camera_count;

void Scenery_FrameCameras(const GameCamera *cameras, int count)
{
    s_frame_camera_count = count > GAME_CAMERAS ? GAME_CAMERAS : count;
    if (count > 0)
        memcpy(s_frame_cameras, cameras, (size_t)s_frame_camera_count * sizeof *cameras);
}

static int cameras_now(GameCamera *out)
{
    if (!s_frame_camera_count)
        return Cameras_Read(out);
    memcpy(out, s_frame_cameras, sizeof s_frame_cameras);
    return s_frame_camera_count;
}

static GroundCamera s_memory[4];    /* one for each part of the screen */
static unsigned s_refused;

/* ---- the shape ------------------------------------------------------------ */

#define SIDES 7
#define MOST_VERTICES (SIDES * 3 * 5)
static SceneryVertex s_shape[MOST_VERTICES];

static void corner(const float *p, const float *n, const float *colour, float tinted)
{
    SceneryVertex *v = &s_shape[s_vertices++];
    memcpy(v->position, p, 12);
    memcpy(v->normal, n, 12);
    memcpy(v->colour, colour, 12);
    v->tinted = tinted;
}

/* A cone (top radius 0) or tube, one unit of height being the whole tree. */
static void ring(float y0, float r0, float y1, float r1, const float *colour, float tinted)
{
    for (int i = 0; i < SIDES; i++) {
        float a = 6.2831853f * i / SIDES, b = 6.2831853f * (i + 1) / SIDES, m = (a + b) / 2;
        float lean = (r0 - r1) / (y1 - y0);
        float n[3] = { cosf(m), lean, sinf(m) };
        float length = sqrtf(n[0] * n[0] + n[1] * n[1] + n[2] * n[2]);
        for (int k = 0; k < 3; k++)
            n[k] /= length;
        float low_a[3] = { r0 * cosf(a), y0, r0 * sinf(a) }, low_b[3] = { r0 * cosf(b), y0, r0 * sinf(b) };
        float top_a[3] = { r1 * cosf(a), y1, r1 * sinf(a) }, top_b[3] = { r1 * cosf(b), y1, r1 * sinf(b) };
        corner(low_a, n, colour, tinted);
        corner(top_a, n, colour, tinted);
        corner(low_b, n, colour, tinted);
        if (r1 > 0) {
            corner(low_b, n, colour, tinted);
            corner(top_a, n, colour, tinted);
            corner(top_b, n, colour, tinted);
        }
    }
}

static void make_shape(void)
{
    static const float trunk[3] = { 0.36f, 0.24f, 0.14f }, leaves[3] = { 0.2f, 0.45f, 0.18f };
    s_vertices = 0;
    ring(0.0f, 0.05f, 0.35f, 0.04f, trunk, 0);
    ring(0.28f, 0.30f, 0.72f, 0.0f, leaves, 1);
    ring(0.54f, 0.22f, 1.0f, 0.0f, leaves, 1);
}

/* ---- the objects ---------------------------------------------------------- */

/* Reads <folder>\<track>.scenery when the track changes. */
static void load(const char *track)
{
    char path[512];
    uint32_t header[2] = { 0, 0 };
    FILE *f;

    snprintf(s_track, sizeof s_track, "%s", track);
    free(s_instances);
    s_instances = NULL;
    s_count = 0;
    s_shared = ++s_stamp;
    snprintf(path, sizeof path, "%s/%s.scenery", s_folder, s_track);
    f = fopen(path, "rb");
    if (!f)
        return;
    if (fread(header, 4, 2, f) == 2 && header[0] == 0x31435351u /* "QSC1" */ &&
        header[1] > 0 && header[1] <= 1000000u) {
        s_instances = malloc((size_t)header[1] * sizeof *s_instances);
        if (s_instances && fread(s_instances, sizeof *s_instances, header[1], f) == header[1])
            s_count = header[1];
    }
    fclose(f);
    fprintf(stderr, "[WORLD] track %s: %u objects from %s\n", s_track, s_count, path);
}

static void add_triangle(SceneryVertex *mesh, unsigned *count, float corner[3][3], const float *colour)
{
    float a[3], b[3], n[3], length;
    for (int k = 0; k < 3; k++) {
        a[k] = corner[1][k] - corner[0][k];
        b[k] = corner[2][k] - corner[0][k];
    }
    n[0] = a[1] * b[2] - a[2] * b[1];
    n[1] = a[2] * b[0] - a[0] * b[2];
    n[2] = a[0] * b[1] - a[1] * b[0];
    length = sqrtf(n[0] * n[0] + n[1] * n[1] + n[2] * n[2]) * (n[1] < 0 ? -1.0f : 1.0f);
    for (int i = 0; i < 3; i++) {
        SceneryVertex *v = &mesh[(*count)++];
        memcpy(v->position, corner[i], 12);
        for (int k = 0; k < 3; k++)
            v->normal[k] = n[k] / length;
        memcpy(v->colour, colour, 12);
    }
}

/* How many tiles to each side the fog of a view reaches. The game's fog is
 * linear in the distance along the view; the corners of the screen are a quarter
 * farther off than that. A part of a split screen keeps the usual reach: four
 * long views would be four large meshes to keep up. */
static int tiles_in_sight(const SceneryCamera *camera, const struct View *view)
{
    const GroundGrid *g = &s_own.grid;
    double side = g->n * g->spacing, end;
    int tiles;

    if (camera->split || side <= 0)
        return GROUND_FAR_TILES;
    if (camera->fog[0] >= 0)
        return view->far ? view->far : GROUND_FAR_TILES;
    end = -camera->fog[1] / camera->fog[0];
    tiles = (int)ceil(1.25 * end / side);
    return tiles < GROUND_FAR_TILES ? GROUND_FAR_TILES : tiles > GROUND_MOST_TILES ? GROUND_MOST_TILES : tiles;
}

/* A view's ground is made on a thread of its own: with far hills in sight it takes
 * longer than a picture may, and the camera enters another tile every few seconds.
 * The one there is reaches a tile farther than the camera's in full detail, so it
 * does until then. While it works the grid is the maker's: it reads tiles in from
 * the file as it meets them. */
static struct {
    HANDLE start, done;
    int busy;                           /* from being asked until its work is taken */
    struct View *view;
    int near_x, near_z, far;
    GroundMesh mesh;
} s_maker;

static void make_now(void)
{
    GroundMesh_Build(&s_own.grid, s_maker.near_x, s_maker.near_z, s_maker.far, &s_maker.view->cache, &s_maker.mesh);
}

static DWORD WINAPI maker(LPVOID unused)
{
    (void)unused;
    for (;;) {
        WaitForSingleObject(s_maker.start, INFINITE);
        make_now();
        SetEvent(s_maker.done);
    }
}

static void take_made(void)
{
    struct View *view = s_maker.view;
    static unsigned told;

    free(view->ground);
    view->ground = s_maker.mesh.vertex;
    view->vertices = (unsigned)s_maker.mesh.vertices;
    view->indices = (unsigned)s_maker.mesh.indices;
    view->near_x = s_maker.near_x;
    view->near_z = s_maker.near_z;
    view->far = s_maker.far;
    view->own = s_own.version;
    view->stamp = ++s_stamp;
    s_maker.busy = 0;
    if (told++ < 40)
        fprintf(stderr, "[WORLD] view %d ground built %d tiles out: %u triangles\n", (int)(view - s_view), view->far,
                view->indices / 3);
}

/* Takes what the maker has finished; `wait`: whatever it is doing, to the end. */
static void look_at_maker(int wait)
{
    if (s_maker.busy && WaitForSingleObject(s_maker.done, wait ? INFINITE : 0) == WAIT_OBJECT_0)
        take_made();
}

static void make_tiles(struct View *view, int near_x, int near_z, int far)
{
    int new_map = view->own != s_own.version;
    int at_once = new_map || !view->ground || abs(near_x - view->near_x) > 1 || abs(near_z - view->near_z) > 1;
    static int alone = -1;              /* no thread to be had */

    if (s_maker.busy && !at_once)
        return;                         /* asked again next picture */
    look_at_maker(1);
    if (!new_map && view->ground && near_x == view->near_x && near_z == view->near_z && far == view->far)
        return;                         /* that was it */
    if (alone < 0) {
        HANDLE thread = NULL;
        s_maker.start = CreateEventA(NULL, FALSE, FALSE, NULL);
        s_maker.done = CreateEventA(NULL, FALSE, FALSE, NULL);
        if (s_maker.start && s_maker.done)
            thread = CreateThread(NULL, 0, maker, NULL, 0, NULL);
        alone = !thread;
        if (thread)
            CloseHandle(thread);
    }
    if (new_map)
        GroundMesh_Forget(&view->cache);
    s_maker.view = view;
    s_maker.near_x = near_x;
    s_maker.near_z = near_z;
    s_maker.far = far;
    if (at_once || alone) {
        make_now();
        take_made();
    } else {
        s_maker.busy = 1;
        SetEvent(s_maker.start);
    }
}

/* A single grid's triangles, rebuilt when another file has been loaded. */
static void make_ground(struct View *view)
{
    static const float colours[2][3] = { { 0.90f, 0.50f, 0.15f }, { 0.65f, 0.32f, 0.08f } };
    GroundGrid *g = &s_own.grid;
    size_t most = g->columns ? (size_t)(g->columns - 1) * (g->rows - 1) * 6 : 0;
    SceneryVertex *mesh;
    unsigned count = 0;

    view->own = s_own.version;
    view->vertices = view->indices = 0;
    free(view->ground);
    view->ground = NULL;
    view->stamp = ++s_stamp;
    if (!most || most > 4000000 || !(mesh = calloc(most, sizeof *mesh)))
        return;
    for (unsigned r = 0; r + 1 < g->rows; r++)
        for (unsigned c = 0; c + 1 < g->columns; c++) {
            float corner[2][3][3];
            if (!Ground_Cell(g, c, r, corner, NULL))
                continue;
            add_triangle(mesh, &count, corner[0], colours[(r + c) & 1]);
            add_triangle(mesh, &count, corner[1], colours[(r + c) & 1]);
        }
    view->ground = mesh;
    view->vertices = count;
}

/* ---- for the renderers ----------------------------------------------------- */

/* The track's sun and ambient colour. The values here are the ones most of the disc's tracks have. Until 1.0.14
 * test 5 they followed the constants of the game's lit draws; those hold the colour of what is drawn as well, and
 * white where it is not lit, so the ground grew brighter and darker with what was in view. */
static float s_ambient[3] = { 0.4f, 0.4f, 0.5f }, s_sun[3] = { 0.8f, 0.8f, 0.7f };

/* What a player's log needs when the ground doubles, jumps or vanishes: where each view's camera came from, and
 * every sudden move of it. Cameras cut at a race's start and end, so a few of these lines are normal. */
static unsigned s_from_draw, s_followed, s_held, s_none, s_jumps;
static double s_last_eye[4][3], s_worst;            /* s_worst: how far a draw's camera was from the game's, at most, since the last line */
static int s_had_eye[4];

static double game_camera_distance(const double *eye)
{
    GameCamera cameras[GAME_CAMERAS];
    int count = cameras_now(cameras);
    double nearest = -1;

    for (int i = 0; i < count; i++) {
        double far = 0;
        for (int k = 0; k < 3; k++)
            far += (cameras[i].at[k] - eye[k]) * (cameras[i].at[k] - eye[k]);
        if (nearest < 0 || far < nearest)
            nearest = far;
    }
    return nearest < 0 ? -1 : sqrt(nearest);
}

/* source: 0 a draw, 1 followed the game's camera, 2 held still */
static void note_view(const SceneryCamera *camera, int source)
{
    static const char *const from[] = { "a draw", "the game's camera", "the last place" };
    double eye[3], moved = 0, *last = s_last_eye[camera->place & 3];
    unsigned total;

    GroundCamera_Eye(camera->rows, eye);
    for (int k = 0; k < 3; k++)
        moved += (eye[k] - last[k]) * (eye[k] - last[k]);
    if (s_had_eye[camera->place & 3] && moved > 15.0 * 15.0 && s_jumps++ < 400)
        fprintf(stderr, "[WORLD] the ground's camera jumped %.0f m to %.1f %.1f %.1f, taken from %s; "
                "%.0f m from the game's camera\n", sqrt(moved), eye[0], eye[1], eye[2], from[source],
                game_camera_distance(eye));
    memcpy(last, eye, sizeof eye);
    s_had_eye[camera->place & 3] = 1;
    s_from_draw += source == 0;
    s_followed += source == 1;
    s_held += source == 2;
    total = s_from_draw + s_followed + s_held;
    if (!source && game_camera_distance(eye) > s_worst)
        s_worst = game_camera_distance(eye);
    if (total % 600 == 0) {
        fprintf(stderr, "[WORLD] views so far: %u from a draw, %u from the game's camera, %u held still, "
                "%u tries without a camera; now at %.1f %.1f %.1f, %.0f m from the game's camera; draws at most %.3f m from it\n",
                s_from_draw, s_followed, s_held, s_none, eye[0], eye[1], eye[2], game_camera_distance(eye), s_worst);
        s_worst = 0;
    }
}

static void look(SceneryCamera *camera, const float (*constants)[4], int world, int lit,
                 int writes_depth, int blended, const uint32_t *fog)
{
    const float *w = constants[99];
    float length = w[0] * w[0] + w[1] * w[1] + w[2] * w[2];

    if (world && !writes_depth && !blended && length > 100.0f) {
        if (!camera->sky)
            memcpy(camera->sky_rows, constants[96], sizeof camera->sky_rows);
        camera->sky = 1;
    } else if (!lit && camera->sky && !camera->known && fabsf(length - 1.0f) < 0.02f) {
        /* Not a lit draw: those are riders and quads, placed by their own
         * model's matrix. Far from a track's objects the rider is the first
         * thing after the sky, and ground drawn from that matrix turns with
         * the quad, even upside down. Any other draw will do, whether or not
         * its shader reads c96: out there, facing away from the course, only
         * see-through effects are left, and the game holds the camera in c96
         * for those too. Some hold a model's matrix left from before, so
         * each is checked against the sky. A thing that stands unturned looks
         * the camera's way all the same, from as far off as it stands from the
         * middle of the map: hence where the game's camera is, too. */
        GameCamera cameras[GAME_CAMERAS];
        int count = cameras_now(cameras);
        if (!GroundCamera_Accepts(&s_memory[camera->place], camera->sky_rows, &constants[96][0], world, cameras, count)) {
            if (s_refused++ % 600 == 0) {
                double eye[3];
                GroundCamera_Eye(&constants[96][0], eye);
                fprintf(stderr, "[WORLD] a draw that does not look the way the sky does, or not from the camera's place: "
                        "not the camera (%u so far; %.0f m from the game's)\n", s_refused, game_camera_distance(eye));
            }
            return;
        }
        memcpy(camera->rows, constants[96], sizeof camera->rows);
        memcpy(camera->scale, constants[58], 12);
        memcpy(camera->offset, constants[59], 12);
        camera->fog[0] = 0;
        camera->fog[1] = 1;                 /* none */
        if (fog) {
            memcpy(camera->fog, constants[186], sizeof camera->fog);
            camera->fog_colour[0] = ((*fog >> 16) & 255) / 255.0f;
            camera->fog_colour[1] = ((*fog >> 8) & 255) / 255.0f;
            camera->fog_colour[2] = (*fog & 255) / 255.0f;
        }
        camera->known = 1;
        GroundCamera_Note(&s_memory[camera->place], camera, cameras, count);
    }
}

/* ---- what hills hide ---- */

static struct { float *low; unsigned columns, rows, version; float x0, z0, cell; } s_low, s_low_small;
static char s_low_folder[1024];

/* From the lowest of each square to the lowest of it and those round it: far ground is drawn coarsely, and so may lie lower
 * than the peaks it has. */
static float *lowest_around(float *own, unsigned columns, unsigned rows)
{
    float *out = malloc((size_t)columns * rows * sizeof *out);

    for (unsigned r = 0; out && r < rows; r++)
        for (unsigned c = 0; c < columns; c++) {
            float least = own[(size_t)r * columns + c];
            for (int i = 0; i < 9; i++) {
                int x = (int)c + i % 3 - 1, z = (int)r + i / 3 - 1;
                float y = x < 0 || z < 0 || x >= (int)columns || z >= (int)rows ? -1e9f : own[(size_t)z * columns + x];
                if (y < least)
                    least = y;
            }
            out[(size_t)r * columns + c] = least - 0.3f;
        }
    free(own);
    return out;
}

/* Of a large map's tiles. The grid must be ours to read (look_at_maker). */
static void make_low(GroundGrid *g)
{
    unsigned step = 1, c, r;
    float *own;

    free(s_low.low);
    s_low.low = NULL;
    if (!g->columns || g->columns < 3 || g->rows < 3)
        return;
    while (step * g->spacing < 8 || (g->columns - 1) / step > 1024 || (g->rows - 1) / step > 1024)
        step *= 2;
    s_low.columns = (g->columns - 1) / step;
    s_low.rows = (g->rows - 1) / step;
    s_low.cell = step * g->spacing;
    s_low.x0 = g->x0;
    s_low.z0 = g->z0;
    if (!s_low.columns || !s_low.rows || !(own = malloc((size_t)s_low.columns * s_low.rows * sizeof *own)))
        return;
    for (r = 0; r < s_low.rows * s_low.columns; r++)
        own[r] = 1e9f;
    for (r = 0; r <= s_low.rows * step; r++)
        for (c = 0; c <= s_low.columns * step; c++) {
            float y;
            unsigned a = c / step, b = r / step;

            if (!Ground_Point(g, c, r, &y))
                y = -1e9f;
            for (int i = 0; i < 4; i++) {               /* a height on an edge is of the squares to both sides */
                unsigned x = a - (i & 1), z = b - (i >> 1);
                if ((i & 1 && c % step) || (i >> 1 && r % step) || x >= s_low.columns || z >= s_low.rows)
                    continue;
                if (y < own[(size_t)z * s_low.columns + x])
                    own[(size_t)z * s_low.columns + x] = y;
            }
        }
    s_low.low = lowest_around(own, s_low.columns, s_low.rows);
    s_low.version = ++s_stamp;
}

/* Of a map up to 1024 m, whose ground is models the game draws: tools\terrain.py keeps the heights they were made from
 * in terrain.json, 129 x 129 of them. */
static void read_low(const char *folder)
{
    char path[1100], *text = NULL, *at;
    float *height = NULL, *own = NULL;
    double size = 0, x = 0, z = 0;
    long bytes;
    FILE *f;
    int i;

    free(s_low_small.low);
    s_low_small.low = NULL;
    snprintf(path, sizeof path, "%s/../terrain.json", folder);
    if (!(f = fopen(path, "rb")))
        return;
    fseek(f, 0, SEEK_END);
    bytes = ftell(f);
    rewind(f);
    if (bytes > 0 && bytes < 16 << 20 && (text = malloc((size_t)bytes + 1)) && fread(text, 1, (size_t)bytes, f) == (size_t)bytes) {
        text[bytes] = 0;
        if ((at = strstr(text, "\"size\":"))) size = strtod(at + 7, NULL);
        if ((at = strstr(text, "\"x\":"))) x = strtod(at + 4, NULL);
        if ((at = strstr(text, "\"z\":"))) z = strtod(at + 4, NULL);
        at = strstr(text, "\"heights\":");
        at = at ? strchr(at, '[') : NULL;
        height = malloc(129 * 129 * sizeof *height);
        own = malloc(128 * 128 * sizeof *own);
        for (i = 0; at && height && i < 129 * 129; i++) {
            char *end;
            height[i] = (float)strtod(at + 1, &end);
            if (end == at + 1)
                break;
            at = end + strspn(end, " \r\n\t");
            if (*at != ',')
                at = i == 129 * 129 - 1 && *at == ']' ? at : NULL;
        }
        if (at && own && i == 129 * 129 && size >= 64 && size <= 4096) {
            for (i = 0; i < 128 * 128; i++) {
                const float *h = height + i / 128 * 129 + i % 128;
                float least = h[0] < h[1] ? h[0] : h[1], next = h[129] < h[130] ? h[129] : h[130];
                own[i] = least < next ? least : next;
            }
            s_low_small.low = lowest_around(own, 128, 128);
            own = NULL;
            s_low_small.columns = s_low_small.rows = 128;
            s_low_small.cell = (float)(size / 128);
            s_low_small.x0 = (float)x;
            s_low_small.z0 = (float)z;
            s_low_small.version = ++s_stamp;
        }
    }
    fclose(f);
    free(text);
    free(height);
    free(own);
}

/* The map can be changed in the Studio while the game runs. */
static int changed(const char *folder)
{
    static unsigned asked;
    static struct stat before;
    struct stat now = { 0 };
    char path[1100];
    int differs = strcmp(folder, s_low_folder);

    if (!differs && ++asked % 60)
        return 0;
    snprintf(path, sizeof path, "%s/../terrain.json", folder);
    if (!*folder || stat(path, &now))
        memset(&now, 0, sizeof now);
    differs = differs || now.st_mtime != before.st_mtime || now.st_size != before.st_size;
    before = now;
    return differs;
}

static int low_ground(const SceneryCamera *camera, LowGround *out)
{
    const char *folder = CustomTracks_Files();
    const struct View *view = &s_view[camera->place & 3];
    int tiled = s_low.low && !OwnGround_Behind(&s_own), count, i;
    GameCamera cameras[GAME_CAMERAS];
    double eye[3], nearest = 1e9;

    /* A camera taken from some model's own matrix (above) would hide the wrong things: it must be where one of the game's
     * is, give or take the frames that one is ahead. */
    GroundCamera_Eye(camera->rows, eye);
    count = cameras_now(cameras);
    for (i = 0; i < count; i++) {
        double far = 0;
        for (int k = 0; k < 3; k++)
            far += (cameras[i].at[k] - eye[k]) * (cameras[i].at[k] - eye[k]);
        if (far < nearest)
            nearest = far;
    }
    if (!(nearest < 8.0 * 8.0))
        return 0;

    if (!tiled && changed(folder ? folder : "")) {
        snprintf(s_low_folder, sizeof s_low_folder, "%s", folder ? folder : "");
        read_low(s_low_folder);
    }
    if (tiled) {
        if (!view->vertices || view->own != s_own.version)      /* not drawn yet: it hides nothing */
            return 0;
        out->low = s_low.low; out->columns = s_low.columns; out->rows = s_low.rows; out->version = s_low.version;
        out->x0 = s_low.x0; out->z0 = s_low.z0; out->cell = s_low.cell;
        out->reach = s_own.grid.tile ? view->far * s_own.grid.n * s_own.grid.spacing : 1e6f;
        return 1;
    }
    if (!s_low_small.low)
        return 0;
    out->low = s_low_small.low; out->columns = s_low_small.columns; out->rows = s_low_small.rows; out->version = s_low_small.version;
    out->x0 = s_low_small.x0; out->z0 = s_low_small.z0; out->cell = s_low_small.cell;
    out->reach = 1500;
    return 1;
}

static int data(SceneryCamera *camera, SceneryData *out, int last)
{
    static const SceneryInstance identity = { { 0, 0, 0 }, 1.0f, 0, { 0, 0, 0 } };
    const char *track;
    struct View *view;
    int source = 0;

    {
        float ambient[3], sun[3];
        if (Track_Light(ambient, sun)) {
            memcpy(s_ambient, ambient, sizeof s_ambient);
            memcpy(s_sun, sun, sizeof s_sun);
        }
    }
    memcpy(camera->ambient, s_ambient, sizeof s_ambient);
    memcpy(camera->sun, s_sun, sizeof s_sun);
    if (!camera->known && !(last && camera->sky))
        return 0;
    track = OwnGround_Track();
    if (!track)
        return 0;
    if (!camera->known) {
        GameCamera cameras[GAME_CAMERAS];
        source = GroundCamera_Guess(&s_memory[camera->place], camera, cameras, cameras_now(cameras));
        if (!source) {
            if (s_none++ % 300 == 0)
                fprintf(stderr, "[WORLD] ground not placed: no camera for it (%u tries so far)\n", s_none);
            return 0;
        }
    }
    if (s_folder && strncmp(track, s_track, sizeof s_track - 1))
        load(track);
    look_at_maker(OwnGround_Behind(&s_own));    /* it must be done with the grid that goes */
    OwnGround_Follow(&s_own);
    if (s_shared_own != s_own.version) {       /* the trails came with it */
        s_shared_own = s_own.version;
        free(s_shadow);
        s_shadow_side = 0;
        s_shadow = GroundShadow_Make(&s_own.grid, s_own.shadow, &s_shadow_side);
        s_shadow_version++;
        if (s_shadow)
            fprintf(stderr, "[GROUND] shadows, %u x %u\n", s_shadow_side, s_shadow_side);
        make_low(&s_own.grid);
        s_shared = ++s_stamp;
    }
    view = &s_view[camera->place & 3];
    if (s_own.grid.tile) {
        double eye[3];
        int tx, tz, far;
        GroundCamera_Eye(camera->rows, eye);
        tx = (int)floor((eye[0] - s_own.grid.x0) / (s_own.grid.n * s_own.grid.spacing));
        tz = (int)floor((eye[2] - s_own.grid.z0) / (s_own.grid.n * s_own.grid.spacing));
        far = tiles_in_sight(camera, view);
        if (s_own.version != view->own || tx != view->near_x || tz != view->near_z || far != view->far)
            make_tiles(view, tx, tz, far);
    } else if (s_own.version != view->own)
        make_ground(view);
    if (!s_count && !view->vertices)
        return 0;
    out->instances = s_instances;
    out->count = s_count;
    out->shape = s_shape;
    out->shape_vertices = s_vertices;
    out->ground = view->ground;
    out->ground_vertices = view->vertices;
    out->ground_indices = view->indices;
    out->tile_side = s_own.grid.tile ? s_own.grid.n * s_own.grid.spacing : 0;
    out->identity = &identity;
    out->shadow = s_shadow;
    out->shadow_side = s_shadow ? s_shadow_side : 0;
    out->shadow_version = s_shadow_version;
    out->shadow_x0 = s_own.grid.x0;
    out->shadow_z0 = s_own.grid.z0;
    out->shadow_per = s_shadow ? 1.0f / ((s_own.grid.columns - 1) * s_own.grid.spacing) : 0;
    {
        /* with no trails, one empty piece and a grid of no squares */
        static const RoadSegment no_segment;
        static const uint32_t no_cells[6];
        const Roads *roads = &s_own.grid.roads;
        out->road_segments = roads->cells ? (const void *)roads->segment : &no_segment;
        out->road_segment_bytes = roads->cells ? (size_t)roads->segments * sizeof *roads->segment : sizeof no_segment;
        out->road_cells = roads->cells ? roads->cells : no_cells;
        out->road_cell_bytes = roads->cells ? roads->words * sizeof *roads->cells : sizeof no_cells;
    }
    out->shared = s_shared;
    out->ground_version = view->stamp;
    out->near_x = view->near_x;
    out->near_z = view->near_z;
    out->map = view->own;
    out->version = s_shared > view->stamp ? s_shared : view->stamp;
    out->view = camera->place & 3;
    note_view(camera, source);
    return 1;
}

/* A custom map with ground of its own keeps terrain.json beside its files. The
 * game shadows a quad by drawing the track's surfaces under it again, and such a
 * map has none: ours are drawn instead. */
int Scenery_Quads(QuadPlace *out)
{
    static char asked[1024];
    static int ours;
    const char *folder = CustomTracks_Files();

    if (!folder)
        return 0;
    if (strcmp(folder, asked)) {
        char path[1100];
        FILE *f;
        snprintf(asked, sizeof asked, "%s", folder);
        snprintf(path, sizeof path, "%s/../terrain.json", folder);
        f = fopen(path, "rb");
        ours = f != NULL;
        if (f)
            fclose(f);
    }
    return ours ? Quads_Read(out) : 0;
}

const Scenery *Scenery_Open(void)
{
    static const Scenery scenery = { look, data, low_ground };

    if (!s_folder) {
        const char *folder = getenv("QPR2_SCENERY");
        if (folder && *folder) {
            s_folder = folder;
            make_shape();
            fprintf(stderr, "[WORLD] scenery folder %s\n", s_folder);
        }
    }
    return &scenery;
}
