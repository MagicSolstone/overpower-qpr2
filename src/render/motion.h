/* Taking apart the matrices that place things in a picture, and putting them together
 * again part of the way between two frames (smooth.c). A matrix is four rows of four
 * numbers, x, y, depth and w, as in the game's constants 96 to 99. */
#ifndef QPR2_MOTION_H
#define QPR2_MOTION_H

/* A camera: where it is, the ways it looks (right, up, ahead, each of length 1),
 * how wide it sees, and its depth: a * w + b. */
typedef struct {
    double eye[3], turn[9], wide, high, long_, a, b;
} Lens;

/* A model's place on the track (three rows of four), and what the camera times it
 * leaves over from what the game had: rounding, which must stay as it was or things that lie on each
 * other flicker. */
typedef struct {
    double m[12], rest[16];
} Pose;

/* From one frame to the next: a turn of `angle` round `axis`. */
typedef struct {
    double axis[3], angle;
    int known;                  /* 0: the model is not just turned and moved */
} Turn;

/* 0 when the matrix is not an ordinary camera's. */
int Lens_Of(const float *rows, Lens *out);
/* 0 when the camera jumped: another camera, or the rider was put back on the track. */
int Lens_Near(const Lens *was, const Lens *now);
/* The camera's matrix `part` of the way. Exactly the game's at 0 and at 1. */
void Lens_Between(const Lens *was, const float *was_rows, const Lens *now, const float *now_rows, double part, double *out);

/* `solve`: the camera's x, y and w rows inverted (smooth.c, make_solve). */
void Pose_Of(const float *camera, const float *solve, const float *rows, Pose *out);
/* `before`: how it turned in the frame before, or NULL. A wheel at speed turns more than
 * half way round in a frame; it is taken to go on the way it was. */
void Turn_Of(const Pose *was, const Pose *now, const Turn *before, Turn *out);
/* The model `part` of the way, seen by `camera`. `turn` may be NULL when nothing moves. */
void Pose_Seen(const double *camera, const Pose *was, const Pose *now, const Turn *turn, double part, float *out);
/* Which way it is turned `part` of the way, and in both frames: unit columns, the model's own axes on
 * the track. 0: slanted, and no such thing. */
int Pose_Turned(const Pose *was, const Pose *now, const Turn *turn, double part, double *first, double *last, double *between);
/* A direction the game gives in the model's own axes (the sun's, the way to the eye), `part` of the way: it is blended on
 * the track and turned back. Turned with the model it would go round with a wheel; blended as three numbers, it shrinks
 * to nothing and turns over. When the numbers themselves change less than what they stand for, they are blended. */
void Direction_Between(const double *first, const double *last, const double *between, const float *was, const float *now,
                       double part, float *out);

#endif
