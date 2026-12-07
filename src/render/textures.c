/* Saves the images the game loads, to find the ones to replace (see
 * hd_textures.c).
 *
 *   QPR2_TEXTURE_DUMP=dir  save each image the game loads, plus a list
 *                          (game art: never commit it)
 *
 * The game's images are compressed DDS files. Each is named by the number of
 * its largest level, which is what the renderer later recognises it by. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#define RECOMP_GENERATED_CODE
#include "recomp/gen/recomp_types.h"
#include "textures.h"
#include "texture_key.h"

#define ARGUMENT(n)  MEM32(g_esp + 4u + 4u * (n))

static uint32_t word(const uint8_t *data, int at)
{
    uint32_t value;
    memcpy(&value, data + at, 4);
    return value;
}

/* Bytes of the largest level of a compressed DDS file, or 0 for anything else. */
static uint32_t level0_bytes(const uint8_t *data, uint32_t bytes)
{
    uint32_t block, length;

    if (bytes <= 128 || memcmp(data, "DDS ", 4) || !(word(data, 80) & 4u))
        return 0;
    if (!memcmp(data + 84, "DXT1", 4))
        block = 8;
    else if (!memcmp(data + 84, "DXT3", 4) || !memcmp(data + 84, "DXT5", 4))
        block = 16;
    else
        return 0;
    length = (word(data, 16) + 3) / 4 * ((word(data, 12) + 3) / 4) * block;
    return length <= bytes - 128 ? length : 0;
}

void Textures_Load(void)
{
    static const char *folder;
    static int started, count;
    static uint32_t saved[2048];
    const uint8_t *data;
    uint32_t address, bytes, length, key;
    const char *kind;
    char path[600];
    FILE *f;
    int i;

    if (!started) {
        started = 1;
        folder = getenv("QPR2_TEXTURE_DUMP");
    }
    if (!folder || !*folder)
        return;
    address = ARGUMENT(1);
    bytes = ARGUMENT(2);
    if (!address || !bytes || bytes > 0x1000000u)
        return;
    data = (const uint8_t *)XBOX_PTR(address);
    length = level0_bytes(data, bytes);
    key = length ? Texture_Key(data + 128, length) : Texture_Key(data, bytes);
    for (i = 0; i < count; i++)
        if (saved[i] == key)
            return;
    if (count < 2048)
        saved[count++] = key;

    kind = length ? "dds" : "bin";          /* .bin cannot be replaced */
    snprintf(path, sizeof path, "%s/tex_%08X.%s", folder, key, kind);
    f = fopen(path, "wb");
    if (!f)
        return;
    fwrite(data, 1, bytes, f);
    fclose(f);

    snprintf(path, sizeof path, "%s/list.txt", folder);
    f = fopen(path, "a");
    if (!f)
        return;
    fprintf(f, "tex_%08X.%s bytes=%u asked=%dx%d mips=%d\n",
            key, kind, bytes, (int)ARGUMENT(3), (int)ARGUMENT(4), (int)ARGUMENT(5));
    fclose(f);
}
