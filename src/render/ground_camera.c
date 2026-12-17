/* See ground_camera.h. */
#include <math.h>
#include <string.h>
#include "ground_camera.h"

#define TRUSTED 30          /* agreements before the sky may overrule a draw */
#define GUESSES 300         /* views in a row to carry on without a draw or a game camera: 5 s */
#define NEAR 30.0           /* metres: the game may be a frame or two ahead of the draws */

static double dot(const float *a, const float *b)
{
    return (double)a[0] * b[0] + (double)a[1] * b[1] + (double)a[2] * b[2];
}

void GroundCamera_Eye(const float *rows, double eye[3])
{
    /* the point that clip x, y and w all send to zero */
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

/* How far the sky's x row (always level) is turned from the camera's. */
static double turned(const float *sky, const float *rows)
{
    return atan2(sky[2], sky[0]) - atan2(rows[2], rows[0]);
}

static double apart(double one, double other)
{
    return fabs(remainder(one - other, 6.283185307179586));
}

/* A row of the sky's matrix turned back by the sky's angle. */
static void turn_back(const float *row, double turn, float *out)
{
    double c = cos(turn), s = sin(turn);
    out[0] = (float)(row[0] * c + row[2] * s);
    out[1] = row[1];
    out[2] = (float)(row[2] * c - row[0] * s);
}

/* Whether the x, y and w rows of a camera point the ways the sky's do, turned back. */
static int alike(const float *sky, double turn, const float *rows)
{
    static const int row[3] = { 0, 4, 12 };
    for (int i = 0; i < 3; i++) {
        float a[3];
        const float *b = rows + row[i];
        turn_back(sky + row[i], turn, a);
        double length = sqrt(dot(a, a) * dot(b, b));
        if (!(length > 0) || dot(a, b) / length < 0.999)
            return 0;
    }
    return 1;
}

int GroundCamera_Accepts(GroundCamera *memory, const float *sky, const float *rows, int world)
{
    double turn = turned(sky, rows);
    int fits = alike(sky, turn, rows);              /* the same tilt, whatever the angle */

    if (memory->agreed < TRUSTED) {                 /* still learning: any draw, as before */
        if (world && fits) {
            memory->agreed = apart(turn, memory->turn) < 0.01 ? memory->agreed + 1 : 0;
            memory->turn = turn;
        }
        return 1;
    }
    if (!fits || apart(turn, memory->turn) > 0.05)
        return 0;
    if (!world && memory->have && memory->missed < 5) {
        /* the matrix left over from some model's draw can face the right way
         * by chance, but it is not where the camera was a moment ago */
        double eye[3], far = 0;
        GroundCamera_Eye(rows, eye);
        for (int k = 0; k < 3; k++)
            far += (eye[k] - memory->eye[k]) * (eye[k] - memory->eye[k]);
        if (far > 60.0 * 60.0)
            return 0;
    }
    memory->turn = turn;                            /* it may creep */
    return 1;
}

void GroundCamera_Note(GroundCamera *memory, const SceneryCamera *camera, const GameCamera *cameras, int count)
{
    const float *z = camera->rows + 8, *w = camera->rows + 12;
    double eye[3], nearest = NEAR * NEAR;

    GroundCamera_Eye(camera->rows, eye);
    memory->object = 0;
    for (int i = 0; i < count; i++) {           /* which of the game's cameras drew this view */
        double far = 0;
        for (int k = 0; k < 3; k++)
            far += (cameras[i].at[k] - eye[k]) * (cameras[i].at[k] - eye[k]);
        if (far < nearest) {
            nearest = far;
            memory->object = cameras[i].object;
            memcpy(memory->game, cameras[i].at, sizeof memory->game);
        }
    }
    memcpy(memory->eye, eye, sizeof memory->eye);
    memory->depth_a = dot(w, w) > 0 ? dot(z, w) / dot(w, w) : 1;
    memory->depth_b = z[3] - memory->depth_a * w[3];
    memory->last = *camera;
    memory->have = 1;
    memory->missed = 0;
}

int GroundCamera_Guess(GroundCamera *memory, SceneryCamera *camera, const GameCamera *cameras, int count)
{
    static const int row[3] = { 0, 4, 12 };
    double scale = sqrt(dot(camera->sky_rows + 12, camera->sky_rows + 12)), eye[3];
    const GameCamera *game = NULL;

    if (!memory->have || memory->agreed < TRUSTED || !(scale > 0))
        return 0;
    for (int i = 0; i < count; i++)
        if (cameras[i].object == memory->object)
            game = &cameras[i];
    if (!game && memory->missed >= GUESSES) {
        memory->agreed = 0;         /* so long without a draw: the check itself may be wrong */
        return 0;
    }
    memory->missed++;
    for (int k = 0; k < 3; k++)
        eye[k] = memory->eye[k] + (game ? game->at[k] - memory->game[k] : 0);
    for (int i = 0; i < 3; i++) {
        float *out = camera->rows + row[i];
        turn_back(camera->sky_rows + row[i], memory->turn, out);
        for (int k = 0; k < 3; k++)
            out[k] = (float)(out[k] / scale);
        out[3] = (float)-(out[0] * eye[0] + out[1] * eye[1] + out[2] * eye[2]);
    }
    for (int k = 0; k < 4; k++)
        camera->rows[8 + k] = (float)(memory->depth_a * camera->rows[12 + k]);
    camera->rows[11] += (float)memory->depth_b;
    memcpy(camera->scale, memory->last.scale, sizeof camera->scale);
    memcpy(camera->offset, memory->last.offset, sizeof camera->offset);
    memcpy(camera->fog, memory->last.fog, sizeof camera->fog);
    memcpy(camera->fog_colour, memory->last.fog_colour, sizeof camera->fog_colour);
    camera->known = 1;
    return game ? 1 : 2;
}
