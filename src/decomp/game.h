/* Decompiled QPR2 code: plain portable C, no knowledge of the recomp.
 * Names are ours; the retail executable carries none. */
#ifndef QPR2_GAME_H
#define QPR2_GAME_H

typedef struct { float x, y, z; } Vec3;

/* Three basis vectors stored one after another. */
typedef struct { Vec3 basis[3]; } Mat3;

/* Axis-aligned bounding box. */
typedef struct { Vec3 min, max; } Box;

/* math.c */
void Vec3_Rotate(Vec3 *out, const Vec3 *v, const Mat3 *m);        /* 0x000CE420 */
void Vec3_InverseRotate(Vec3 *out, const Mat3 *m, const Vec3 *v); /* 0x000CE480 */
void Box_Merge(Box *box, const Box *other);                       /* 0x00019480 */
void Box_AddSphere(Box *box, const Vec3 *centre, float radius);   /* 0x00019580 */
void Float_Wrap(float *value, const float *low, const float *high); /* 0x0003FAA0 */

/* string.c */
int  Str_Compare(const char *a, const char *b);                   /* 0x000E12E0 */
void Str_Copy(char *dst, const char *src);                        /* 0x000E1310 */

#endif
