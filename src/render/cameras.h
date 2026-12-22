/* The game's own camera objects and quads, and where they are (src\\decomp\\trace.c). */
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

/* The race's ambient and sun colour (red, green, blue), as the game keeps them; 0 if they make no sense. Set
 * once as a race is made ready, so any thread may ask. */
int Track_Light(float *ambient, float *sun);

#define GAME_QUADS 16

typedef struct {
    float at[3], ahead[3], up[3];       /* the quad's middle, and its forward and up */
    int player;                         /* a camera follows it; they come first */
    uint32_t picture;                   /* where the game keeps its shadow's picture; 0 if unknown */
    uint32_t body;                      /* the game's object: the same quad from frame to frame */
    float drawn[3];                     /* `at` as the game's frame has it, also in pictures between two frames */
} QuadPlace;

/* Fills up to GAME_QUADS, the quads the game is shadowing; returns how many. On the game's
 * thread only: the game moves them while the renderer draws the frame before. */
int Quads_Read(QuadPlace *out);
/* A game frame is over. */
void Quads_NewFrame(void);

#endif
