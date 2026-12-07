/* Saves and replaces the images the game loads from memory.
 *
 *   QPR2_TEXTURE_DUMP=dir  save each image the game loads, plus a list
 *                          (game art: never commit it)
 *   QPR2_TEXTURES=dir      use tex_XXXXXXXX.dds/.png/.tga/.bmp from there
 *                          in place of the image with the same number
 *
 * XXXXXXXX is a checksum of the original file's bytes, so a replacement keeps
 * matching however often or wherever the game loads that image. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#define RECOMP_GENERATED_CODE
#include "recomp/gen/recomp_types.h"
#include "textures.h"

uint32_t xbox_HeapAlloc(uint32_t size, uint32_t alignment);

#define D3DX_DEFAULT 0xFFFFFFFFu
#define LARGEST      (12u * 1024u * 1024u)  /* the console heap is only 48 MB */
#define ARGUMENT(n)  MEM32(g_esp + 4u + 4u * (n))

static const char *s_dump, *s_replacements;
static const char *const s_extensions[] = { "dds", "png", "tga", "bmp" };

static const char *folder(const char *variable)
{
    const char *value = getenv(variable);
    return value && *value ? value : NULL;
}

static const char *kind_of(const uint8_t *data, uint32_t bytes)
{
    if (bytes > 128 && !memcmp(data, "DDS ", 4))
        return "dds";
    if (bytes > 24 && !memcmp(data, "\x89PNG", 4))
        return "png";
    if (bytes > 54 && !memcmp(data, "BM", 2))
        return "bmp";
    if (bytes > 3 && !memcmp(data, "\xFF\xD8\xFF", 3))
        return "jpg";
    /* TGA has no signature: no or one colour map, and a known image type */
    if (bytes > 18 && data[1] <= 1 && (data[2] & 7u) >= 1 && (data[2] & 7u) <= 3 && data[2] <= 11)
        return "tga";
    return "bin";
}

static void save(const uint8_t *data, uint32_t bytes, uint32_t name)
{
    static uint32_t saved[2048];
    static int count;
    const char *kind = kind_of(data, bytes);
    char path[600];
    FILE *f;
    int i;

    for (i = 0; i < count; i++)
        if (saved[i] == name)
            return;
    if (count < 2048)
        saved[count++] = name;

    snprintf(path, sizeof path, "%s/tex_%08X.%s", s_dump, name, kind);
    f = fopen(path, "wb");
    if (!f)
        return;
    fwrite(data, 1, bytes, f);
    fclose(f);

    snprintf(path, sizeof path, "%s/list.txt", s_dump);
    f = fopen(path, "a");
    if (!f)
        return;
    fprintf(f, "tex_%08X.%s bytes=%u asked=%dx%d mips=%d filter=%X colorkey=%08X info=%08X\n",
            name, kind, bytes, (int)ARGUMENT(3), (int)ARGUMENT(4), (int)ARGUMENT(5),
            ARGUMENT(9), ARGUMENT(11), ARGUMENT(12));
    fclose(f);
}

/* Point this call at a replacement file, if there is one. The library decodes
 * the image before returning, so one block of console memory is reused. */
static void replace(uint32_t name)
{
    static uint32_t block, room;
    char path[600];
    FILE *f = NULL;
    long length;
    int i;

    for (i = 0; i < 4 && !f; i++) {
        snprintf(path, sizeof path, "%s/tex_%08X.%s", s_replacements, name, s_extensions[i]);
        f = fopen(path, "rb");
    }
    if (!f)
        return;
    fseek(f, 0, SEEK_END);
    length = ftell(f);
    fseek(f, 0, SEEK_SET);
    if (length <= 0 || (uint32_t)length > LARGEST) {
        fprintf(stderr, "[TEXTURES] %s: empty or over %u MB, not used\n", path, LARGEST >> 20);
        fclose(f);
        return;
    }
    if ((uint32_t)length > room) {
        /* The heap cannot give blocks back, so take room for most files once. */
        uint32_t wanted = (uint32_t)length > 0x600000u ? (uint32_t)length : 0x600000u;
        uint32_t fresh = xbox_HeapAlloc(wanted, 16);
        if (!fresh) {
            fprintf(stderr, "[TEXTURES] %s: no console memory left, not used\n", path);
            fclose(f);
            return;
        }
        block = fresh;
        room = wanted;
    }
    if (fread((void *)XBOX_PTR(block), 1, (size_t)length, f) == (size_t)length) {
        ARGUMENT(1) = block;
        ARGUMENT(2) = (uint32_t)length;
        ARGUMENT(3) = D3DX_DEFAULT;     /* take the size from the new file */
        ARGUMENT(4) = D3DX_DEFAULT;
        if (ARGUMENT(5) != 1u)
            ARGUMENT(5) = D3DX_DEFAULT; /* a full set of smaller copies */
        fprintf(stderr, "[TEXTURES] replaced with %s\n", path);
    }
    fclose(f);
}

void Textures_Load(void)
{
    static int started;
    const uint8_t *data;
    uint32_t address, bytes, name, i;

    if (!started) {
        started = 1;
        s_dump = folder("QPR2_TEXTURE_DUMP");
        s_replacements = folder("QPR2_TEXTURES");
    }
    if (!s_dump && !s_replacements)
        return;
    address = ARGUMENT(1);
    bytes = ARGUMENT(2);
    if (!address || !bytes || bytes > 0x1000000u)
        return;
    data = (const uint8_t *)XBOX_PTR(address);
    for (name = 2166136261u, i = 0; i < bytes; i++)
        name = (name ^ data[i]) * 16777619u;
    if (s_dump)
        save(data, bytes, name);
    if (s_replacements)
        replace(name);
}
