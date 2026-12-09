/* The in-game options screen (options_menu.c). */
#ifndef QPR2_OPTIONS_MENU_H
#define QPR2_OPTIONS_MENU_H

#include <stdint.h>

/* Called with each pad report before the game sees it: opens and closes the
 * screen and, while it is open, takes the buttons. */
void Options_WatchPad(int pad, uint8_t *report);

/* The screen as pixels (B8G8R8A8) and where it goes, as fractions of the
 * picture: left, top, width, height. Returns 0 while it is closed. */
int Options_Panel(uint32_t *pixels, uint32_t room, uint32_t *width, uint32_t *height,
                  float *place);

#endif
