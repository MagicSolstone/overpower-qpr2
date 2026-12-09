/* See scenery.h.
 *
 * The quads pass through the objects; the ground (own_ground.h) they can ride
 * on.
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
#include "own_ground.h"
#include "scenery.h"

static const char *s_folder;
static char s_track[32];            /* whose objects are loaded */
static SceneryInstance *s_instances;
static SceneryVertex *s_ground;
static unsigned s_count, s_vertices;
static unsigned s_ground_vertices, s_ground_version, s_version = 1;
static unsigned long long s_views;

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
    s_version++;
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

/* The ground's triangles, rebuilt when another file has been loaded. */
static void make_ground(const OwnGround *g)
{
    static const float colours[2][3] = { { 0.90f, 0.50f, 0.15f }, { 0.65f, 0.32f, 0.08f } };
    size_t most = g->columns ? (size_t)(g->columns - 1) * (g->rows - 1) * 6 : 0;
    SceneryVertex *mesh;
    unsigned count = 0;

    s_ground_version = g->version;
    s_ground_vertices = 0;
    free(s_ground);
    s_ground = NULL;
    s_version++;
    if (!most || most > 4000000 || !(mesh = calloc(most, sizeof *mesh)))
        return;
    for (unsigned r = 0; r + 1 < g->rows; r++)
        for (unsigned c = 0; c + 1 < g->columns; c++) {
            float corner[2][3][3];
            if (!OwnGround_Cell(g, c, r, corner))
                continue;
            for (int t = 0; t < 2; t++) {
                float a[3], b[3], n[3], length;
                for (int k = 0; k < 3; k++) {
                    a[k] = corner[t][1][k] - corner[t][0][k];
                    b[k] = corner[t][2][k] - corner[t][0][k];
                }
                n[0] = a[1] * b[2] - a[2] * b[1];
                n[1] = a[2] * b[0] - a[0] * b[2];
                n[2] = a[0] * b[1] - a[1] * b[0];
                length = sqrtf(n[0] * n[0] + n[1] * n[1] + n[2] * n[2]) * (n[1] < 0 ? -1.0f : 1.0f);
                for (int i = 0; i < 3; i++) {
                    SceneryVertex *v = &mesh[count++];
                    memcpy(v->position, corner[t][i], 12);
                    for (int k = 0; k < 3; k++)
                        v->normal[k] = n[k] / length;
                    memcpy(v->colour, colours[(r + c) & 1], 12);
                }
            }
        }
    s_ground = mesh;
    s_ground_vertices = count;
}

/* Where the camera is: the point that clip x, y and w all send to zero. */
static void eye_of(const float *rows, double eye[3])
{
    const float *a = rows, *b = rows + 4, *c = rows + 12;
    double bc[3] = { (double)b[1] * c[2] - (double)b[2] * c[1], (double)b[2] * c[0] - (double)b[0] * c[2],
                     (double)b[0] * c[1] - (double)b[1] * c[0] };
    double ca[3] = { (double)c[1] * a[2] - (double)c[2] * a[1], (double)c[2] * a[0] - (double)c[0] * a[2],
                     (double)c[0] * a[1] - (double)c[1] * a[0] };
    double ab[3] = { (double)a[1] * b[2] - (double)a[2] * b[1], (double)a[2] * b[0] - (double)a[0] * b[2],
                     (double)a[0] * b[1] - (double)a[1] * b[0] };
    double det = a[0] * bc[0] + a[1] * bc[1] + a[2] * bc[2];
    for (int k = 0; k < 3; k++)
        eye[k] = fabs(det) > 1e-12 ? -(a[3] * bc[k] + b[3] * ca[k] + c[3] * ab[k]) / det : 0;
}

/* ---- for the renderers ----------------------------------------------------- */

static void look(SceneryCamera *camera, const float (*constants)[4], int world,
                 int writes_depth, int blended)
{
    const float *w = constants[99];
    float length = w[0] * w[0] + w[1] * w[1] + w[2] * w[2];

    if (!world)
        return;
    if (!writes_depth && !blended && length > 100.0f)
        camera->sky = 1;
    else if (camera->sky && !camera->known && fabsf(length - 1.0f) < 0.02f) {
        memcpy(camera->rows, constants[96], sizeof camera->rows);
        memcpy(camera->scale, constants[58], 12);
        memcpy(camera->offset, constants[59], 12);
        camera->known = 1;
    }
}

static int data(const SceneryCamera *camera, SceneryData *out)
{
    static const SceneryInstance identity = { { 0, 0, 0 }, 1.0f, 0, { 0, 0, 0 } };
    const char *track;

    if (!camera->known)
        return 0;
    track = OwnGround_Track();
    if (!track)
        return 0;
    if (strncmp(track, s_track, sizeof s_track - 1))
        load(track);
    if (OwnGround_Get()->version != s_ground_version)
        make_ground(OwnGround_Get());
    if (!s_count && !s_ground_vertices)
        return 0;
    out->instances = s_instances;
    out->count = s_count;
    out->shape = s_shape;
    out->shape_vertices = s_vertices;
    out->ground = s_ground;
    out->ground_vertices = s_ground_vertices;
    out->identity = &identity;
    out->version = s_version;
    if (s_views++ % 600 == 0) {
        double eye[3];
        eye_of(camera->rows, eye);
        fprintf(stderr, "[WORLD] drawing, camera at %.1f %.1f %.1f\n", eye[0], eye[1], eye[2]);
    }
    return 1;
}

const Scenery *Scenery_Open(void)
{
    static const Scenery scenery = { look, data };

    if (!s_folder) {
        s_folder = getenv("QPR2_SCENERY");
        if (!s_folder || !*s_folder) {
            s_folder = NULL;
            return NULL;
        }
        make_shape();
        fprintf(stderr, "[WORLD] scenery folder %s\n", s_folder);
    }
    return &scenery;
}
