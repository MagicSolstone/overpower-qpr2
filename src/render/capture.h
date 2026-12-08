/* Records one race frame as the game asks for it (docs\native-renderer.md). */
#ifndef QPR2_CAPTURE_H
#define QPR2_CAPTURE_H

/* Called on entry to every graphics library function, by name. Does nothing
 * unless QPR2_CAPTURE names a file to record into. */
void Capture_Call(const char *function);

#endif
