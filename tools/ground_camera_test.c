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

/* Views at 150 mph with the game's camera known: what is drawn first after the sky is `thing`, standing unturned where
 * it stands, and in every third view a draw with the camera itself follows. */
static void things(void)
{
    GroundCamera memory;
    SceneryCamera camera;
    GameCamera game[2] = { { 0x200, { 9000, 0, 9000 } }, { 0x100, { 0, 0, 0 } } };
    static const double place[3][3] = { { 700, 12, -350 }, { 8, 0, 3 }, { -90, 2, 2500 } };
    double eye[3] = { -3000, 60, 1200 }, got[3];
    float sky[16], rows[16];
    int believed = 0, view;

    memset(&memory, 0, sizeof memory);
    memset(&camera, 0, sizeof camera);
    for (view = 0; view < 900; view++) {
        const double *thing = place[view / 200 % 3];
        double from[3], turned = 0.4 + 0.3 * sin(view * 0.01);
        int cut = view == 500;

        eye[2] += 1.12;
        if (cut) { eye[0] += 1500; eye[2] -= 800; }         /* the view cuts to another place, and so does the game's camera */
        for (int k = 0; k < 3; k++) {
            from[k] = eye[k] - thing[k];
            game[1].at[k] = eye[k] + (k ? 0 : 0.2 * sin(view * 1.7));       /* pictures between two frames are not exact */
        }
        camera_rows(sky, eye, turned - TURN, -0.2, 1000);
        memcpy(camera.sky_rows, sky, sizeof sky);
        memset(camera.rows, 0, sizeof camera.rows);
        camera_rows(rows, from, turned, -0.2, 1);
        if (view > 60)
            CHECK(!GroundCamera_Accepts(&memory, sky, rows, 1, game, 2) && !GroundCamera_Accepts(&memory, sky, rows, 0, game, 2));
        if (view <= 60 || view % 3 == 0) {
            camera_rows(camera.rows, eye, turned, -0.2, 1);
            CHECK(GroundCamera_Accepts(&memory, sky, camera.rows, 1, game, 2));
            GroundCamera_Note(&memory, &camera, game, 2);
        } else
            CHECK(GroundCamera_Guess(&memory, &camera, game, 2) == 1);
        GroundCamera_Eye(camera.rows, got);
        for (int k = 0; k < 3; k++)
            CHECK(fabs(got[k] - eye[k]) < 0.5);
    }
    /* a view through a camera of its own, the game's standing still: believed within half a second */
    for (view = 0; view < 60 && !believed; view++) {
        eye[0] = 400 + 0.3 * view; eye[1] = 90; eye[2] = -200;
        camera_rows(sky, eye, 1 - TURN, -0.3, 1000);
        camera_rows(rows, eye, 1, -0.3, 1);
        memcpy(camera.sky_rows, sky, sizeof sky);
        believed = GroundCamera_Accepts(&memory, sky, rows, 1, game, 2);
        if (!believed)
            GroundCamera_Guess(&memory, &camera, game, 2);
    }
    CHECK(believed && view < 30);
}

/* What travels with the vehicle (its smoke, its trail) and is not turned either, drawn first in every view of a long jump
 * with nothing else to go by. Its place on the map changes as the camera's does: that does not make it a camera. */
static void companions(void)
{
    static const double beside[4][3] = { { 0, -2, 7 }, { 1, 3, -4 }, { 40, -90, 60 }, { -6, 1, 9 } };
    int kind;

    for (kind = 0; kind < 4; kind++) {
        GroundCamera memory;
        SceneryCamera camera;
        GameCamera game = { 0x100, { 0, 0, 0 } };
        double eye[3] = { -3000, 60, 1200 }, got[3], from[3];
        int view, k;

        memset(&memory, 0, sizeof memory);
        for (view = 0; view < 900; view++) {
            float rows[16];
            memset(&camera, 0, sizeof camera);
            if (kind != 3 || view < 60 || view > 400) {         /* the last: the camera stays and watches it go */
                eye[2] += 0.7;
                eye[1] += view > 60 ? 0.3 - 0.0007 * (view - 60) : 0;
            }
            for (k = 0; k < 3; k++) {
                game.at[k] = eye[k];
                from[k] = -(beside[kind][k] + (kind == 3 && view >= 60 && view <= 400 && k == 2 ? 0.5 * (view - 60) : 0));
            }
            camera_rows(camera.sky_rows, eye, 0.4 - TURN, -0.2, 1000);
            if (view < 60) {
                camera_rows(camera.rows, eye, 0.4, -0.2, 1);
                CHECK(GroundCamera_Accepts(&memory, camera.sky_rows, camera.rows, 1, &game, 1));
                GroundCamera_Note(&memory, &camera, &game, 1);
                continue;
            }
            camera_rows(rows, from, 0.4, -0.2, 1);
            CHECK(!GroundCamera_Accepts(&memory, camera.sky_rows, rows, 1, &game, 1));
            CHECK(GroundCamera_Guess(&memory, &camera, &game, 1) == 1);
            GroundCamera_Eye(camera.rows, got);
            for (k = 0; k < 3; k++)
                CHECK(fabs(got[k] - eye[k]) < 0.5);
        }
    }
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
        CHECK(GroundCamera_Accepts(&memory, camera.sky_rows, camera.rows, 1, cameras, 0));
        cameras[1].at[0] = eye[0];
        cameras[1].at[1] = eye[1];
        cameras[1].at[2] = eye[2] + 0.75;                   /* the game is a frame ahead */
        GroundCamera_Note(&memory, &camera, cameras, 2);
    }
    /* a model's matrix faces its own way; one facing the right way by chance is in the wrong place */
    camera_rows(model, origin, 1.3, -0.2, 1);
    camera_rows(sky, eye, 0.4 - TURN, -0.2, 1000);
    CHECK(!GroundCamera_Accepts(&memory, sky, model, 0, cameras, 0));
    CHECK(!GroundCamera_Accepts(&memory, sky, model, 1, cameras, 0));
    camera_rows(model, origin, 0.4, -0.2, 1);
    CHECK(!GroundCamera_Accepts(&memory, sky, model, 0, cameras, 0));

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
        CHECK(GroundCamera_Accepts(&memory, sky, camera.rows, 1, cameras, 0));
    }
    CHECK(GroundCamera_Accepts(&memory, sky, model, 1, cameras, 0));
    things();
    companions();
    return failed;
}
