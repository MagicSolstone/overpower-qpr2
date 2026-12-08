/* Your own pictures for the game's textures (docs\textures.md), for whichever
 * renderer is drawing. */
#ifndef QPR2_REPLACEMENTS_H
#define QPR2_REPLACEMENTS_H

#include <stddef.h>
#include <stdint.h>

/* Looks in the QPR2_TEXTURES folder. Returns how many replacements are there. */
int Replacements_Open(void);

/* The replacement for the texture whose largest level is `level0`, as
 * width * height B8G8R8A8 pixels that stay valid. Returns 0 if there is none.
 * Only the game's compressed textures can be replaced. */
int Replacements_Find(const uint8_t *level0, size_t bytes,
                      unsigned *width, unsigned *height, const uint32_t **pixels);

#endif
