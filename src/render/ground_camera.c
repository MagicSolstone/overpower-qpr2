/* See ground_camera.h. */
#include <math.h>
#include <string.h>
#include "ground_camera.h"

#define TRUSTED 30          /* agreements before the sky may overrule a draw */
#define GUESSES 300         /* views in a row to carry on without a draw or a game camera: 5 s */
#define NEAR 30.0           /* metres: the game may be a frame or two ahead of the draws */
#define SLACK 1.5           /* metres a draw may be from the game's camera, and how far that went in the last view on top */
#define ANOTHER 3.0         /* metres a draw from elsewhere must move, against the game's camera, to be one of its own */
#define COMPANY 400.0       /* metres from the camera within which such a draw is a thing in the view, not another camera */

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

/* How far `eye` is from the nearest of the game's cameras, as far as those are off the draws' own (`off`: the way there
 * from the nearest). -1: there are none. */
static double from_game(const GroundCamera *memory, const double *eye, const GameCamera *cameras, int count, double *off,
                        double *slack)
{
    double nearest = -1;

    for (int i = 0; i < count; i++) {
        int mine = memory->have && cameras[i].object == memory->object;
        double way[3], far = 0, moved = 0;
        for (int k = 0; k < 3; k++) {
            double went = mine ? cameras[i].at[k] - memory->game[k] : 0;
            way[k] = eye[k] - cameras[i].at[k];
            far += way[k] * way[k];
            moved += went * went;
        }
        if (nearest < 0 || far < nearest) {
            nearest = far;
            memcpy(off, way, sizeof way);
            moved = sqrt(moved) / (memory->missed + 1);
            *slack = SLACK + 2 * (moved < 3 ? moved : 3);
        }
    }
    return nearest < 0 ? -1 : sqrt(nearest);
}

/* Whether the place of `rows` is where the game has a camera. A thing the game draws where it stands without turning it
 * has the camera's own directions, moved by its place on the map: taken for the camera, the whole ground is drawn that
 * far off, a second map. Once the two have agreed often enough, a draw from elsewhere is not believed, unless the view
 * is through a camera we do not know of: that one moves against the game's, where a thing's place stays. But what travels
 * with the vehicle, its smoke or its trail, moves too, and in a long jump over empty country it is the first thing drawn,
 * view after view: the ground went as far off as the vehicle was from the middle of the map, until it landed (1.0.15). So
 * the other camera is believed only while the game's own stand still, and if the draw's place is nowhere near them. */
static int in_place(GroundCamera *memory, const float *rows, const GameCamera *cameras, int count)
{
    double eye[3], off[3], slack = 0, far;

    GroundCamera_Eye(rows, eye);
    far = from_game(memory, eye, cameras, count, off, &slack);
    if (far < 0)
        return 1;
    if (far <= slack) {
        memory->placed++;
        memory->others = memory->odd = 0;
        return 1;
    }
    if (memory->placed < TRUSTED) {
        memory->placed = 0;
        return 1;
    }
    if (!memory->odd) {                             /* the first such of this view */
        double step = 0, gone = 0, stood = 0, thing = 0, at[3] = { 0, 0, 0 };
        for (int k = 0; k < 3; k++) {
            at[k] = eye[k] - off[k];                                    /* the game's camera */
            stood += (at[k] - memory->stood[k]) * (at[k] - memory->stood[k]);
            thing += (off[k] + at[k]) * (off[k] + at[k]);               /* a thing's place is -off */
            step += (off[k] - memory->off[k]) * (off[k] - memory->off[k]);
            gone += (off[k] - memory->first[k]) * (off[k] - memory->first[k]);
        }
        memcpy(memory->off, off, sizeof memory->off);
        if (!memory->others || step > ANOTHER * ANOTHER || stood > 1 || thing < COMPANY * COMPANY) {
            memcpy(memory->first, off, sizeof memory->first);           /* another thing, a cut, or no camera at all */
            memcpy(memory->stood, at, sizeof memory->stood);
        } else if (gone > ANOTHER * ANOTHER) {
            memory->placed = memory->others = 0;
            return 1;
        }
        memory->others = memory->odd = 1;
    }
    return 0;
}

int GroundCamera_Accepts(GroundCamera *memory, const float *sky, const float *rows, int world,
                         const GameCamera *cameras, int count)
{
    double turn = turned(sky, rows);
    int fits = alike(sky, turn, rows);              /* the same tilt, whatever the angle */

    if (fits && !in_place(memory, rows, cameras, count))
        return 0;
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
    memory->missed = memory->odd = 0;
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
    memory->odd = 0;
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
