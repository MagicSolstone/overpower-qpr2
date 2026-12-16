/* Our renderer drawing the game as it runs (live.c).
 *
 *   QPR2_LIVE=1         in a second window, beside the game's own
 *   QPR2_LIVE_ONLY=1    in the game's window, with the old renderer no longer
 *                       drawing
 *   QPR2_LIVE_SCALE=n   draw at n times the game's size (default 2; with
 *                       LIVE_ONLY, the launcher's resolution setting if set)
 *
 * The game's thread never waits for it. It asks for a frame to fill; while the
 * renderer is still busy there is none, and that frame is simply not shown. */
#ifndef QPR2_LIVE_H
#define QPR2_LIVE_H

#include "capture_format.h"

/* Call once at start, before the game runs. */
void Live_Prepare(void);

int Live_Wanted(void);
CaptureFrame *Live_Acquire(void);       /* empty frame, or NULL */
void Live_Submit(CaptureFrame *frame);

int Live_Alone(void);                   /* the old renderer is not drawing */
int Live_GroundUnseen(void);            /* Direct3D 11 draws, which shows no ground of our own */
long Live_Visibility(unsigned test);    /* as Renderer_Visibility */

#endif
