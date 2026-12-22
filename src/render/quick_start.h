/* From the Studio's Test button to the race: gets through the title and the menus by itself. */
#ifndef QPR2_QUICK_START_H
#define QPR2_QUICK_START_H

#include <stdint.h>

/* `kind` is the map's ("race", "freestyle", "challenge"), or NULL to only learn the way.
 * `file` keeps the way to each mode. */
void QuickStart_Init(const char *kind, const char *map, const char *file);
/* It is getting there by itself now, and past the choice of a mode. */
int QuickStart_Choosing(void);

/* On the game's thread: a menu page is made; a mode starts; a button of the page is
 * pressed, answered with the button to press instead or NULL; the player's quad is there. */
void QuickStart_Page(const char *page);
void QuickStart_Mode(const char *name);
const char *QuickStart_Pressed(const char *button);
void QuickStart_Racing(void);

/* The first controller's report, which it may fill in. `now` in milliseconds. */
void QuickStart_Pad(uint8_t *report, uint32_t now);
/* What to lay over the window meanwhile, as CustomTracks_Panel. */
int QuickStart_Panel(uint32_t *pixels, uint32_t room, uint32_t *width, uint32_t *height, float *place);

#endif
