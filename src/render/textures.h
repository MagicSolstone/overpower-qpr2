/* Saving and replacing the images the game loads. */
#ifndef QPR2_TEXTURES_H
#define QPR2_TEXTURES_H

/* Call on entry to D3DXCreateTextureFromFileInMemoryEx, before it reads its
 * arguments: may save the image, and may point the call at a replacement. */
void Textures_Load(void);

#endif
