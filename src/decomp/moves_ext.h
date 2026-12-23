/* Your own animations: riding moves and tricks (moves_ext.c). */
#ifndef QPR2_MOVES_EXT_H
#define QPR2_MOVES_EXT_H

#include <stddef.h>
#include <stdint.h>

struct MoveKeys { int keys, bones; float *q, *p; };     /* q[key][bone][4], p[key][3]: the first bone's place */

int Moves_Parse(const uint8_t *data, size_t size, int bones, struct MoveKeys *out);
int Moves_Enter(uint32_t va);
int Moves_Leave(uint32_t va);
void Moves_QuadStep(void);
const char *Moves_TrickTitle(const char *name, int *number);

/* vehicles_ext.c */
uint32_t Vehicles_GuestCall(void (*function)(void), uint32_t self, int count, const uint32_t *args);
int Vehicles_Count(void);
const char *Vehicles_NameOf(int index);

#endif
