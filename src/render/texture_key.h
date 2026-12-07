/* The number a texture is known by: a checksum (FNV-1a) of its bytes. Saving
 * and replacing must agree on it. */
#ifndef QPR2_TEXTURE_KEY_H
#define QPR2_TEXTURE_KEY_H

#include <stddef.h>
#include <stdint.h>

static inline uint32_t Texture_Key(const uint8_t *data, size_t bytes)
{
    uint32_t key = 2166136261u;
    size_t i;

    for (i = 0; i < bytes; i++)
        key = (key ^ data[i]) * 16777619u;
    return key;
}

#endif
