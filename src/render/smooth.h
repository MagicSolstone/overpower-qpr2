/* More pictures than the game draws. The game stays at its own 60 frames and 60
 * physics steps a second; between two of its frames ours are drawn with every
 * object part of the way from where it was to where it is. A PC addition. */
#ifndef QPR2_SMOOTH_H
#define QPR2_SMOOTH_H

#include "capture_format.h"

/* A new frame from the game. It is copied. */
void Smooth_Take(const CaptureFrame *frame);
/* Frames were shown without this: the next has nothing to be blended with. */
void Smooth_Forget(void);
/* From the in-game options screen: blend riders and quads between frames (1) or show them as drawn (0). */
void Smooth_SetObjects(int on);

/* The records to draw for the picture `part` of the way (0 to 1) from the frame
 * before to the last one taken. Draw the first picture of each frame taken, as
 * only that one carries what must happen once. NULL if out of memory. */
const CaptureFrame *Smooth_Picture(float part);

#endif
