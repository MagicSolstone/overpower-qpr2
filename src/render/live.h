/* The second window: our renderer drawing the game as it runs (live.c).
 *
 *   QPR2_LIVE=1         open it
 *   QPR2_LIVE_SCALE=n   draw at n times the game's size (default 2)
 *
 * The game's thread never waits for it. It asks for a frame to fill; while the
 * renderer is still busy there is none, and that frame is simply not shown. */
#ifndef QPR2_LIVE_H
#define QPR2_LIVE_H

#include "capture_format.h"

int Live_Wanted(void);
CaptureFrame *Live_Acquire(void);       /* empty frame, or NULL */
void Live_Submit(CaptureFrame *frame);

#endif
