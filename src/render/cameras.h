/* The game's own camera objects and where they are (src\\decomp\\trace.c). */
#ifndef QPR2_CAMERAS_H
#define QPR2_CAMERAS_H

#include <stdint.h>

#define GAME_CAMERAS 4

typedef struct {
    uint32_t object;            /* its address in the game's memory */
    double at[3];               /* the camera's place in the world */
} GameCamera;

/* Fills up to GAME_CAMERAS, the ones the game has stepped; returns how many. */
int Cameras_Read(GameCamera *out);

#endif
