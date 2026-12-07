/* Vector and bounding-box helpers.
 *
 * The original uses the x87 FPU: sums are kept in higher precision and rounded
 * once on store, so intermediates here are double and the order of additions
 * follows the original. */
#include "game.h"

static float dot3(float a2, float b2, float a1, float b1, float a0, float b0)
{
    return (float)(((double)a2 * b2 + (double)a1 * b1) + (double)a0 * b0);
}

void Vec3_Rotate(Vec3 *out, const Vec3 *v, const Mat3 *m)
{
    const Vec3 *b = m->basis;
    /* All three results are computed before any store: out may alias v. */
    float z = dot3(b[2].z, v->z, b[1].z, v->y, b[0].z, v->x);
    float y = dot3(b[2].y, v->z, b[1].y, v->y, b[0].y, v->x);
    float x = dot3(b[2].x, v->z, b[1].x, v->y, b[0].x, v->x);
    out->x = x;
    out->y = y;
    out->z = z;
}

void Vec3_InverseRotate(Vec3 *out, const Mat3 *m, const Vec3 *v)
{
    const Vec3 *b = m->basis;
    float z = dot3(b[2].z, v->z, b[2].y, v->y, b[2].x, v->x);
    float y = dot3(b[1].z, v->z, b[1].y, v->y, b[1].x, v->x);
    float x = dot3(b[0].z, v->z, b[0].y, v->y, b[0].x, v->x);
    out->x = x;
    out->y = y;
    out->z = z;
}

void Box_Merge(Box *box, const Box *other)
{
    if (other->min.x < box->min.x) box->min.x = other->min.x;
    if (other->max.x > box->max.x) box->max.x = other->max.x;
    if (other->min.y < box->min.y) box->min.y = other->min.y;
    if (other->max.y > box->max.y) box->max.y = other->max.y;
    if (other->min.z < box->min.z) box->min.z = other->min.z;
    if (other->max.z > box->max.z) box->max.z = other->max.z;
}

static void grow(float *min, float *max, const float *centre, float radius)
{
    /* The comparison uses the unrounded value, as the original does. */
    double low = (double)*centre - radius;
    double high;
    if (low < *min) *min = (float)low;
    high = (double)radius + *centre;
    if (high > *max) *max = (float)high;
}

void Box_AddSphere(Box *box, const Vec3 *centre, float radius)
{
    grow(&box->min.x, &box->max.x, &centre->x, radius);
    grow(&box->min.y, &box->max.y, &centre->y, radius);
    grow(&box->min.z, &box->max.z, &centre->z, radius);
}

/* Moves value into [low, high) by whole range widths. */
void Float_Wrap(float *value, const float *low, const float *high)
{
    while (*value < *low)
        *value = (float)(((double)*high - *low) + *value);
    while (*value >= *high)
        *value = (float)(*value - ((double)*high - *low));
}
