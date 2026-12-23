/* Keeping hold of the camera our own objects are drawn with (scenery.c).
 *
 * The camera is read off the game's draws, and a view does not promise a draw
 * that carries it: far from the course, facing open country or in the air,
 * there may be none, or the first likely one may hold a quad's own placement.
 * The sky is drawn every time, centred on the camera and scaled up, and turned
 * about the vertical by an angle of its own: once that angle has been learnt it
 * says exactly which way the camera looks, but not where the camera is. That
 * comes from the game's camera object (cameras.h). So a draw is checked against
 * the sky and that object, and a view with no good draw is placed from the sky's directions and
 * from how far the game's camera has moved since the last good one.
 * Nothing here touches the game or a graphics interface
 * (tools\\ground_camera_test.c). */
#ifndef QPR2_GROUND_CAMERA_H
#define QPR2_GROUND_CAMERA_H

#include "cameras.h"
#include "scenery.h"

/* What is remembered of one part of the screen (split screen has its own). Start with zeros. */
typedef struct {
    SceneryCamera last;
    double eye[3];              /* where it was */
    double game[3];             /* where the game's camera `object` was at that moment */
    uint32_t object;            /* 0: none of the game's cameras was near it */
    double depth_a, depth_b;    /* clip z = a * w + b */
    int have, missed;           /* missed: views since a draw gave the camera */
    double turn;                /* the sky's angle about the vertical, against the camera */
    int agreed;                 /* how often running a draw has shown that angle */
    int placed;                 /* and that the draws' camera is where the game's is */
    double off[3], first[3];    /* how far off a draw from elsewhere was: the last, and the first of a row of them */
    double stood[3];            /* where the game's camera was at that first */
    int odd, others;            /* there was one in this view; there is a row of them */
} GroundCamera;

/* Where the camera of `rows` (c96..c99) is. */
void GroundCamera_Eye(const float *rows, double eye[3]);

/* Whether `rows`, from a draw after the sky `sky` (its c96..c99), can be the
 * camera. `world`: the draw's own shader places points with them. `cameras`: the game's own, in this frame. */
int GroundCamera_Accepts(GroundCamera *memory, const float *sky, const float *rows, int world,
                         const GameCamera *cameras, int count);

/* A draw gave this view's camera. `cameras`: the game's own, as they are now. */
void GroundCamera_Note(GroundCamera *memory, const SceneryCamera *camera, const GameCamera *cameras, int count);

/* This view gave none: fills camera->rows (and fog) from camera->sky_rows and
 * what is remembered. 0 if there is not enough to go on. */
/* Returns 0 if it cannot, 1 if it followed the game's camera, 2 if it could only hold the last place. */
int GroundCamera_Guess(GroundCamera *memory, SceneryCamera *camera, const GameCamera *cameras, int count);

#endif
