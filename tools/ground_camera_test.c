/* ground_camera.h with made-up matrices: a camera that travels, its sky, and
 * draws that do and do not carry it. Run by test_ground_camera.py. */
#include <math.h>
#include <stdio.h>
#include <string.h>
#include "ground_camera.h"

#define TURN 3.458      /* the sky's own angle, as measured in the game */

static int failed;

#define CHECK(x) do { if (!(x)) { printf("line %d: %s\n", __LINE__, #x); failed = 1; } } while (0)

/* clip rows of a camera at `eye`, turned `yaw` and tipped `pitch`, times a uniform `scale` for the sky */
static void camera_rows(float *rows, const double *eye, double yaw, double pitch, double scale)
{
    double right[3] = { cos(yaw), 0, -sin(yaw) };
    double ahead[3] = { sin(yaw) * cos(pitch), sin(pitch), cos(yaw) * cos(pitch) };
    double up[3] = { -sin(yaw) * sin(pitch), cos(pitch), -cos(yaw) * sin(pitch) };
    for (int k = 0; k < 3; k++) {
        rows[k] = (float)(scale * 1.5 * right[k]);
        rows[4 + k] = (float)(scale * 2.0 * up[k]);
        rows[12 + k] = (float)(scale * ahead[k]);
    }
    for (int i = 0; i < 16; i += 4)
        if (i != 8)
            rows[i + 3] = scale == 1 ? (float)-(rows[i] * eye[0] + rows[i + 1] * eye[1] + rows[i + 2] * eye[2]) : 0;
    for (int k = 0; k < 4; k++)
        rows[8 + k] = 1.001f * rows[12 + k];
    rows[11] -= 0.5f;
}

int main(void)
{
    GroundCamera memory;
    SceneryCamera camera, guess;
    float model[16], sky[16];
    double eye[3] = { 2000, 40, -900 }, got[3], origin[3] = { 3, -1, 6 };
    GameCamera cameras[2] = { { 0x200, { 0, 0, 0 } }, { 0x100, { 0, 0, 0 } } };    /* the second is this view's */

    memset(&memory, 0, sizeof memory);
    memset(&camera, 0, sizeof camera);
    for (int view = 0; view < 60; view++) {
        eye[2] += 0.75;                                     /* 45 m/s */
        camera_rows(camera.sky_rows, eye, 0.4 - TURN, -0.2, 1000);
        camera_rows(camera.rows, eye, 0.4, -0.2, 1);
        CHECK(GroundCamera_Accepts(&memory, camera.sky_rows, camera.rows, 1));
        cameras[1].at[0] = eye[0];
        cameras[1].at[1] = eye[1];
        cameras[1].at[2] = eye[2] + 0.75;                   /* the game is a frame ahead */
        GroundCamera_Note(&memory, &camera, cameras, 2);
    }
    /* a model's matrix faces its own way; one facing the right way by chance is in the wrong place */
    camera_rows(model, origin, 1.3, -0.2, 1);
    camera_rows(sky, eye, 0.4 - TURN, -0.2, 1000);
    CHECK(!GroundCamera_Accepts(&memory, sky, model, 0));
    CHECK(!GroundCamera_Accepts(&memory, sky, model, 1));
    camera_rows(model, origin, 0.4, -0.2, 1);
    CHECK(!GroundCamera_Accepts(&memory, sky, model, 0));

    /* a jump with no draw at all, far longer than five seconds: the game's camera says where it is */
    for (int view = 1; view <= 600; view++) {
        float truth[16];
        double at[3] = { eye[0], eye[1] + 0.5 * view - 0.002 * view * view, eye[2] + 0.75 * view };
        cameras[1].at[0] = at[0];
        cameras[1].at[1] = at[1];
        cameras[1].at[2] = at[2] + 0.75;
        memset(&guess, 0, sizeof guess);
        camera_rows(guess.sky_rows, at, 0.4 + view * 0.001 - TURN, -0.2, 1000);
        camera_rows(truth, at, 0.4 + view * 0.001, -0.2, 1);
        CHECK(GroundCamera_Guess(&memory, &guess, cameras, 2));
        for (int i = 0; i < 16; i += 4)
            for (int k = 0; k < 3; k++)
                CHECK(fabsf(guess.rows[i + k] - truth[i + k]) < 0.05f);
        GroundCamera_Eye(guess.rows, got);
        for (int k = 0; k < 3; k++)
            CHECK(fabs(got[k] - at[k]) < 0.05);
    }
    /* without the game's camera the last place is held, and not for ever */
    for (int view = 0; view < 400; view++) {
        camera_rows(guess.sky_rows, eye, 0.4 - TURN, -0.2, 1000);
        GroundCamera_Guess(&memory, &guess, NULL, 0);
    }
    CHECK(!GroundCamera_Guess(&memory, &guess, NULL, 0));

    /* a sky that spins never earns the right to overrule a draw */
    memset(&memory, 0, sizeof memory);
    for (int view = 0; view < 90; view++) {
        camera_rows(sky, eye, view * 0.1, -0.2, 1000);
        camera_rows(camera.rows, eye, 0.4, -0.2, 1);
        CHECK(GroundCamera_Accepts(&memory, sky, camera.rows, 1));
    }
    CHECK(GroundCamera_Accepts(&memory, sky, model, 1));
    return failed;
}
