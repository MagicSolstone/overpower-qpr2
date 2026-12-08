/* Notes down what the game draws, for our renderer (docs\native-renderer.md). */
#ifndef QPR2_CAPTURE_H
#define QPR2_CAPTURE_H

/* Called on entry to every graphics library function, by its number in
 * d3d_functions. Does nothing unless QPR2_LIVE or QPR2_CAPTURE is set. */
void Capture_Call(int index);

#endif
