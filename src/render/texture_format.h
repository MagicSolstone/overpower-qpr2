/* The Xbox texture formats this game's textures come in: their sizes and how to
 * turn level 0 into ordinary pixels. */
#ifndef QPR2_TEXTURE_FORMAT_H
#define QPR2_TEXTURE_FORMAT_H

#include <stdint.h>

typedef struct {
    uint32_t format;                    /* Xbox colour format number */
    uint32_t width, height;
    uint32_t pitch;                     /* bytes a row, linear textures only */
    int linear;                         /* coordinates then count in texels */
} TextureInfo;

/* Reads the format and size words of a texture resource header. */
TextureInfo Texture_Describe(uint32_t format_word, uint32_t size_word);

/* Bytes that level 0 takes in memory, or 0 for a format not handled. */
uint32_t Texture_Bytes(const TextureInfo *info);

/* Writes width * height pixels as R, G, B, A bytes. `palette` holds 256
 * colours and is only read for palette textures. Returns 0 if not handled. */
int Texture_Decode(const TextureInfo *info, const uint8_t *data,
                   const uint32_t *palette, uint32_t *out);

#endif
