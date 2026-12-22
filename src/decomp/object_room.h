/* Room for more objects on a map than the game made (object_room.c). */
#ifndef QPR2_OBJECT_ROOM_H
#define QPR2_OBJECT_ROOM_H

#include <stdint.h>

/* The Studio stops at 4000 (tools\course.js MOST_OBJECTS); the rest is for what else the game draws and moves. */
#define DRAWN_ROOM 4200         /* the game: 1000 */
#define GRID_ROOM  4400         /* the game: 1024, and it must never be the first to run out */
/* Triangles of solid shape all placed objects may have together (tools\course.js MOST_SOLID). */
#define SOLID_ROOM 130000

/* From qpr2_trace_enter and qpr2_trace_leave, for every function they are called for. 1: it was one of these. */
int ObjectRoom_Enter(uint32_t va);
int ObjectRoom_Leave(uint32_t va);

#endif
