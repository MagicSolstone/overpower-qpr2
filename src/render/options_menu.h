/* The in-game options screen (options_menu.c). */
#ifndef QPR2_OPTIONS_MENU_H
#define QPR2_OPTIONS_MENU_H

#include <stddef.h>
#include <stdint.h>

/* Called with each pad report before the game sees it: opens and closes the
 * screen and, while it is open, takes the buttons. */
void Options_WatchPad(int pad, uint8_t *report);

/* The screen as pixels (B8G8R8A8) and where it goes, as fractions of the
 * picture: left, top, width, height. Returns 0 while it is closed. */
int Options_Panel(uint32_t *pixels, uint32_t room, uint32_t *width, uint32_t *height,
                  float *place);

/* A line of text in the corner for a few seconds. `text` must stay. */
void Options_Notice(const char *text);

/* The settings as rows of the game's own options page. */
int Options_RowCount(void);
void Options_RowText(int row, char *out, size_t size);
void Options_RowCycle(int row);

/* The overlay font and boxes, for other overlays. */
int Overlay_Text(uint32_t *pix, int w, int h, int x, int y, const char *s, uint32_t color,
                 int scale);
void Overlay_Rect(uint32_t *pix, int w, int h, int x, int y, int rw, int rh, uint32_t color);

#endif
