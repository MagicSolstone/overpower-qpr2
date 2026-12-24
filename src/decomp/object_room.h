/* Room for more objects on a map than the game made (object_room.c). */
#ifndef QPR2_OBJECT_ROOM_H
#define QPR2_OBJECT_ROOM_H

#include <stdint.h>

/* The Studio stops at 4000 (tools\course.js MOST_OBJECTS); the rest is for what else the game draws and moves. */
#define DRAWN_ROOM 4200         /* the game: 1000 */
#define GRID_ROOM  4400         /* the game: 1024, and it must never be the first to run out */
/* Triangles of solid shape all placed objects may have together (tools\course.js MOST_SOLID). */
#define SOLID_ROOM 130000
/* Bytes the game must still find in one piece after them: loading the riders and their quads it asks for 16 MB at once, and
 * does not look whether it got it. */
#define LEFT_FOR_THE_GAME (18u << 20)
/* That block stays the game's from the first race on. On later maps it is not asked for again, and only the rest is kept. */
#define RIDERS_BLOCK (12u << 20)
#define LEFT_LATER   (3u << 20)

/* From qpr2_trace_enter and qpr2_trace_leave, for every function they are called for. 1: it was one of these. */
int ObjectRoom_Enter(uint32_t va);
int ObjectRoom_Leave(uint32_t va);

#endif
