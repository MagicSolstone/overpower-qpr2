/* See motion.h. */
#include <math.h>
#include <string.h>
#include "motion.h"

#define PI 3.14159265358979323846

static double dot(const double *a, const double *b)
{
    return a[0] * b[0] + a[1] * b[1] + a[2] * b[2];
}

/* out = a turn of `angle` round `axis`, applied to the columns of m (3x3 rows). */
static void turned(const double *axis, double angle, const double *m, double *out)
{
    double c = cos(angle), s = sin(angle), t = 1 - c, x = axis[0], y = axis[1], z = axis[2];
    double r[9] = { t * x * x + c, t * x * y - s * z, t * x * z + s * y,
                    t * x * y + s * z, t * y * y + c, t * y * z - s * x,
                    t * x * z - s * y, t * y * z + s * x, t * z * z + c };
    int i, j;

    for (i = 0; i < 3; i++)
        for (j = 0; j < 3; j++)
            out[i * 3 + j] = r[i * 3] * m[j] + r[i * 3 + 1] * m[3 + j] + r[i * 3 + 2] * m[6 + j];
}

/* The turn that takes `was` to `now`; both hold unit columns at right angles. */
static void turn_between(const double *was, const double *now, double *axis, double *angle)
{
    double r[9], n, sum = 0;
    int i, j;

    for (i = 0; i < 3; i++)
        for (j = 0; j < 3; j++)
            r[i * 3 + j] = dot(&now[i * 3], &was[j * 3]);
    axis[0] = r[7] - r[5];
    axis[1] = r[2] - r[6];
    axis[2] = r[3] - r[1];
    n = sqrt(dot(axis, axis));
    *angle = atan2(n, r[0] + r[4] + r[8] - 1);
    if (n < 1e-3 && *angle > 1) {       /* half way round: the axis is in what is left */
        int big = r[0] > r[4] ? (r[0] > r[8] ? 0 : 2) : r[4] > r[8] ? 1 : 2;

        for (i = 0; i < 3; i++) {
            axis[i] = (r[i * 3 + big] + r[big * 3 + i]) / 2 + (i == big ? 1 : 0);
            sum += axis[i] * axis[i];
        }
        n = sqrt(sum);
    }
    if (n < 1e-12) {
        axis[0] = 1;
        axis[1] = axis[2] = 0;
        *angle = 0;
        return;
    }
    for (i = 0; i < 3; i++)
        axis[i] /= n;
}

int Lens_Of(const float *rows, Lens *o)
{
    double r[3][4], depth[4], cross[3], det;
    int i, k;

    for (k = 0; k < 4; k++) {
        r[0][k] = rows[k];
        r[1][k] = rows[4 + k];
        depth[k] = rows[8 + k];
        r[2][k] = rows[12 + k];
    }
    o->wide = sqrt(dot(r[0], r[0]));
    o->high = sqrt(dot(r[1], r[1]));
    o->long_ = sqrt(dot(r[2], r[2]));
    if (!(o->wide > 1e-6 && o->high > 1e-6 && o->long_ > 1e-6))
        return 0;
    for (k = 0; k < 3; k++) {
        o->turn[k] = r[0][k] / o->wide;
        o->turn[3 + k] = r[1][k] / o->high;
        o->turn[6 + k] = r[2][k] / o->long_;
    }
    if (fabs(dot(o->turn, o->turn + 3)) > 0.01 || fabs(dot(o->turn, o->turn + 6)) > 0.01 ||
        fabs(dot(o->turn + 3, o->turn + 6)) > 0.01)
        return 0;
    o->a = dot(depth, r[2]) / (o->long_ * o->long_);
    o->b = depth[3] - o->a * r[2][3];
    /* the eye is where x, y and w are all 0: the inverse, as the ways are nearly at right angles */
    cross[0] = o->turn[4] * o->turn[8] - o->turn[5] * o->turn[7];
    cross[1] = o->turn[5] * o->turn[6] - o->turn[3] * o->turn[8];
    cross[2] = o->turn[3] * o->turn[7] - o->turn[4] * o->turn[6];
    det = dot(o->turn, cross);
    for (i = 0; i < 3; i++) {
        double q[3] = { -r[0][3] / o->wide, -r[1][3] / o->high, -r[2][3] / o->long_ };
        const double *t = o->turn;
        double inverse[3];

        inverse[0] = cross[i];
        inverse[1] = i == 0 ? t[2] * t[7] - t[1] * t[8] : i == 1 ? t[0] * t[8] - t[2] * t[6] : t[1] * t[6] - t[0] * t[7];
        inverse[2] = i == 0 ? t[1] * t[5] - t[2] * t[4] : i == 1 ? t[2] * t[3] - t[0] * t[5] : t[0] * t[4] - t[1] * t[3];
        o->eye[i] = dot(inverse, q) / det;
    }
    return isfinite(o->eye[0] + o->eye[1] + o->eye[2]);
}

int Lens_Near(const Lens *was, const Lens *now)
{
    double far = 0;
    int k;

    for (k = 0; k < 3; k++)
        far += (was->eye[k] - now->eye[k]) * (was->eye[k] - now->eye[k]);
    return far < 5 * 5 && dot(was->turn + 6, now->turn + 6) > 0.7 && dot(was->turn + 3, now->turn + 3) > 0.7
           && fabs(was->wide - now->wide) < 0.3 * now->wide;
}

static void lens_rows(const Lens *l, double *out)
{
    int k;

    for (k = 0; k < 3; k++) {
        out[k] = l->wide * l->turn[k];
        out[4 + k] = l->high * l->turn[3 + k];
        out[12 + k] = l->long_ * l->turn[6 + k];
        out[8 + k] = l->a * out[12 + k];
    }
    out[3] = -dot(out, l->eye);
    out[7] = -dot(out + 4, l->eye);
    out[15] = -dot(out + 12, l->eye);
    out[11] = l->a * out[15] + l->b;
}

#define MIX(field) (was->field + (now->field - was->field) * part)

void Lens_Between(const Lens *was, const float *was_rows, const Lens *now, const float *now_rows, double part, double *out)
{
    double axis[3], angle, first[9], second[9], third[9], old[16], new_[16];
    Lens l;
    int i, j;

    /* the ways it looks are rows; the turn is of columns */
    for (i = 0; i < 3; i++)
        for (j = 0; j < 3; j++) {
            first[i * 3 + j] = was->turn[j * 3 + i];
            second[i * 3 + j] = now->turn[j * 3 + i];
        }
    turn_between(first, second, axis, &angle);
    turned(axis, angle * part, first, third);
    for (i = 0; i < 3; i++) {
        for (j = 0; j < 3; j++)
            l.turn[j * 3 + i] = third[i * 3 + j];
        l.eye[i] = MIX(eye[i]);
    }
    l.wide = MIX(wide);
    l.high = MIX(high);
    l.long_ = MIX(long_);
    l.a = MIX(a);
    l.b = MIX(b);
    lens_rows(&l, out);
    lens_rows(was, old);
    lens_rows(now, new_);
    for (i = 0; i < 16; i++)
        out[i] += (was_rows[i] - old[i]) * (1 - part) + (now_rows[i] - new_[i]) * part;
}

static void seen(const double *camera, const double *m, double *out)
{
    int i, j;

    for (i = 0; i < 4; i++)
        for (j = 0; j < 4; j++)
            out[i * 4 + j] = camera[i * 4] * m[j] + camera[i * 4 + 1] * m[4 + j] + camera[i * 4 + 2] * m[8 + j]
                             + (j == 3 ? camera[i * 4 + 3] : 0);
}

void Pose_Of(const float *camera, const float *solve, const float *rows, Pose *o)
{
    double exact[16], back[16];
    int i, j;

    for (j = 0; j < 4; j++) {
        double x = rows[j], y = rows[4 + j], w = rows[12 + j];

        if (j == 3) {
            x -= camera[3];
            y -= camera[7];
            w -= camera[15];
        }
        for (i = 0; i < 3; i++)
            o->m[i * 4 + j] = solve[i * 3] * x + solve[i * 3 + 1] * y + solve[i * 3 + 2] * w;
    }
    for (i = 0; i < 16; i++)
        exact[i] = camera[i];
    seen(exact, o->m, back);
    for (i = 0; i < 16; i++)
        o->rest[i] = rows[i] - back[i];
}

/* A model's place as unit columns and their lengths; 0 if it is slanted. */
static int unit_columns(const double *m, double *unit, double *size)
{
    int i, j;

    for (j = 0; j < 3; j++) {
        size[j] = sqrt(m[j] * m[j] + m[4 + j] * m[4 + j] + m[8 + j] * m[8 + j]);
        if (!(size[j] > 1e-9))
            return 0;
        for (i = 0; i < 3; i++)
            unit[i * 3 + j] = m[i * 4 + j] / size[j];
    }
    for (j = 0; j < 3; j++) {
        int k = (j + 1) % 3;

        if (fabs(unit[j] * unit[k] + unit[3 + j] * unit[3 + k] + unit[6 + j] * unit[6 + k]) > 0.02)
            return 0;
    }
    return 1;
}

void Turn_Of(const Pose *was, const Pose *now, const Turn *before, Turn *o)
{
    double first[9], second[9], size[3];
    int k;

    o->known = unit_columns(was->m, first, size) && unit_columns(now->m, second, size);
    if (!o->known)
        return;
    turn_between(first, second, o->axis, &o->angle);
    if (before && before->known && before->angle > PI * 0.6 && o->angle > PI * 0.2 && dot(o->axis, before->axis) < -0.7) {
        for (k = 0; k < 3; k++)
            o->axis[k] = -o->axis[k];
        o->angle = 2 * PI - o->angle;
    }
}

void Pose_Seen(const double *camera, const Pose *was, const Pose *now, const Turn *turn, double part, float *out)
{
    double m[12], back[16], first[9], third[9], old_size[3], size[3];
    int i, j;

    for (i = 0; i < 12; i++)
        m[i] = was->m[i] + (now->m[i] - was->m[i]) * part;
    if (turn && turn->known && part < 1 && unit_columns(was->m, first, old_size) && unit_columns(now->m, third, size)) {
        turned(turn->axis, turn->angle * part, first, third);
        for (i = 0; i < 3; i++)
            for (j = 0; j < 3; j++)
                m[i * 4 + j] = third[i * 3 + j] * (old_size[j] + (size[j] - old_size[j]) * part);
    }
    seen(camera, m, back);
    for (i = 0; i < 16; i++) {
        double v = back[i] + was->rest[i] + (now->rest[i] - was->rest[i]) * part;

        if (isfinite(v))
            out[i] = (float)v;
    }
}

int Pose_Turned(const Pose *was, const Pose *now, const Turn *turn, double part, double *first, double *last, double *between)
{
    double size[3];

    if (!turn || !turn->known || !unit_columns(was->m, first, size) || !unit_columns(now->m, last, size))
        return 0;
    turned(turn->axis, turn->angle * part, first, between);
    return 1;
}

void Direction_Between(const double *first, const double *last, const double *between, const float *was, const float *now,
                       double part, float *out)
{
    double w[3], n[3], plain = 0, on_track = 0;
    int i;

    for (i = 0; i < 3; i++) {
        w[i] = first[i * 3] * was[0] + first[i * 3 + 1] * was[1] + first[i * 3 + 2] * was[2];
        n[i] = last[i * 3] * now[0] + last[i * 3 + 1] * now[1] + last[i * 3 + 2] * now[2];
        plain += (now[i] - (double)was[i]) * (now[i] - (double)was[i]);
        on_track += (n[i] - w[i]) * (n[i] - w[i]);
    }
    for (i = 0; i < 3; i++) {
        double v = 0;
        int k;

        if (plain <= on_track && was != now)
            v = was[i] + (now[i] - (double)was[i]) * part;
        else
            for (k = 0; k < 3; k++)
                v += between[k * 3 + i] * (w[k] + (n[k] - w[k]) * part);
        if (isfinite(v))
            out[i] = (float)v;
    }
}
