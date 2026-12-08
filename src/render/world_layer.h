/* Our own objects drawn into the game's 3D scene. */
#ifndef QPR2_WORLD_LAYER_H
#define QPR2_WORLD_LAYER_H

/* If QPR2_SCENERY names a folder, draws the objects listed in its
 * <track>.scenery file while that track is on screen. Call once, before the
 * first frame. */
void WorldLayer_Init(void);

#endif
