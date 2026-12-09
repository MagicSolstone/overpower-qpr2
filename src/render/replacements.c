/* Replacement textures, held in PC memory and drawn by the renderer in place
 * of the game's. The game keeps its originals, so the size of a replacement
 * does not count against the console's memory.
 *
 *   QPR2_TEXTURES=dir   use tex_XXXXXXXX.png (.jpg, .bmp) from there
 *
 * XXXXXXXX is a checksum of the texture's largest level, the same number
 * textures.c saves it under. */
#define COBJMACROS
#ifdef _WIN32
#include <windows.h>
#include <wincodec.h>
#else
#include <dirent.h>
#include <strings.h>
#include <SDL.h>
#ifdef QPR2_HAS_SDL_IMAGE
#include <SDL_image.h>
#endif
#include "host.h"
#endif
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "replacements.h"
#include "texture_key.h"

#pragma comment(lib, "windowscodecs.lib")
#pragma comment(lib, "ole32.lib")
#pragma comment(lib, "uuid.lib")

#define MOST 4096

typedef struct {
    uint32_t key;
    char file[64];
    uint32_t *pixels;               /* loaded on first use, then kept */
    unsigned width, height;
    int failed;
} Replacement;

static Replacement s_list[MOST];
static int s_count;
static const char *s_folder;
static SRWLOCK s_lock = SRWLOCK_INIT;   /* two renderers, two threads */

#ifdef _WIN32
/* Decode any picture Windows can read into B8G8R8A8. */
static uint32_t *load(const char *path, unsigned *width, unsigned *height)
{
    static IWICImagingFactory *factory;
    IWICBitmapDecoder *decoder = NULL;
    IWICBitmapFrameDecode *frame = NULL;
    IWICFormatConverter *converter = NULL;
    uint32_t *pixels = NULL;
    wchar_t wide[600];
    UINT w = 0, h = 0;

    if (!factory) {
        CoInitializeEx(NULL, COINIT_MULTITHREADED);     /* fine if already done */
        if (FAILED(CoCreateInstance(&CLSID_WICImagingFactory, NULL, CLSCTX_INPROC_SERVER,
                                    &IID_IWICImagingFactory, (void **)&factory)))
            return NULL;
    }
    if (!MultiByteToWideChar(CP_ACP, 0, path, -1, wide, 600))
        return NULL;
    if (SUCCEEDED(IWICImagingFactory_CreateDecoderFromFilename(factory, wide, NULL, GENERIC_READ,
                  WICDecodeMetadataCacheOnDemand, &decoder)) &&
        SUCCEEDED(IWICBitmapDecoder_GetFrame(decoder, 0, &frame)) &&
        SUCCEEDED(IWICImagingFactory_CreateFormatConverter(factory, &converter)) &&
        SUCCEEDED(IWICFormatConverter_Initialize(converter, (IWICBitmapSource *)frame,
                  &GUID_WICPixelFormat32bppBGRA, WICBitmapDitherTypeNone, NULL, 0.0,
                  WICBitmapPaletteTypeCustom)) &&
        SUCCEEDED(IWICFormatConverter_GetSize(converter, &w, &h)) &&
        w && h && w <= 8192 && h <= 8192) {
        pixels = malloc((size_t)w * h * 4);
        if (pixels && FAILED(IWICFormatConverter_CopyPixels(converter, NULL, w * 4,
                             w * h * 4, (BYTE *)pixels))) {
            free(pixels);
            pixels = NULL;
        }
    }
    if (converter)
        IWICFormatConverter_Release(converter);
    if (frame)
        IWICBitmapFrameDecode_Release(frame);
    if (decoder)
        IWICBitmapDecoder_Release(decoder);
    *width = w;
    *height = h;
    return pixels;
}
#else
/* The same elsewhere, with SDL (without its image library, BMP files only). */
static uint32_t *load(const char *path, unsigned *width, unsigned *height)
{
#ifdef QPR2_HAS_SDL_IMAGE
    SDL_Surface *file = IMG_Load(path);
#else
    SDL_Surface *file = SDL_LoadBMP(path);
#endif
    SDL_Surface *bgra = file ? SDL_ConvertSurfaceFormat(file, SDL_PIXELFORMAT_ARGB8888, 0) : NULL;
    uint32_t *pixels = NULL;
    int y;

    if (bgra && bgra->w > 0 && bgra->h > 0 && bgra->w <= 8192 && bgra->h <= 8192)
        pixels = malloc((size_t)bgra->w * (size_t)bgra->h * 4);
    if (pixels) {
        *width = (unsigned)bgra->w;
        *height = (unsigned)bgra->h;
        for (y = 0; y < bgra->h; y++)
            memcpy(pixels + (size_t)y * *width,
                   (const uint8_t *)bgra->pixels + (size_t)y * (size_t)bgra->pitch, *width * 4);
    }
    SDL_FreeSurface(bgra);
    SDL_FreeSurface(file);
    return pixels;
}
#endif

static int find(const uint8_t *level0, size_t bytes,
                unsigned *width, unsigned *height, const uint32_t **pixels)
{
    uint32_t key = Texture_Key(level0, bytes);
    int i;

    for (i = 0; i < s_count; i++) {
        Replacement *r = &s_list[i];
        if (r->key != key || r->failed)
            continue;
        if (!r->pixels) {
            char path[600];
            snprintf(path, sizeof path, "%s/%s", s_folder, r->file);
            r->pixels = load(path, &r->width, &r->height);
            r->failed = !r->pixels;
            fprintf(stderr, r->failed ? "[TEXTURES] cannot read %s (over 8192 or not a picture)\n"
                                      : "[TEXTURES] drawing %s\n", path);
            if (r->failed)
                return 0;
        }
        *width = r->width;
        *height = r->height;
        *pixels = r->pixels;
        return 1;
    }
    return 0;
}

int Replacements_Find(const uint8_t *level0, size_t bytes,
                      unsigned *width, unsigned *height, const uint32_t **pixels)
{
    int found;

    AcquireSRWLockExclusive(&s_lock);
    found = find(level0, bytes, width, height, pixels);
    ReleaseSRWLockExclusive(&s_lock);
    return found;
}

/* One file of the folder: kept if it is a tex_<checksum> picture. */
static void consider(const char *name)
{
    const char *dot = strrchr(name, '.');
    unsigned key;

    if (strncmp(name, "tex_", 4) || s_count == MOST || !dot || dot != name + 12 ||
        (_stricmp(dot, ".png") && _stricmp(dot, ".jpg") && _stricmp(dot, ".bmp")) ||
        sscanf(name + 4, "%8X", &key) != 1)
        return;
    s_list[s_count].key = key;
    snprintf(s_list[s_count].file, sizeof s_list[s_count].file, "%s", name);
    s_count++;
}

static int scan(void)
{
    s_folder = getenv("QPR2_TEXTURES");
    if (!s_folder || !*s_folder)
        return 0;
#ifdef _WIN32
    {
        WIN32_FIND_DATAA entry;
        char pattern[600];
        HANDLE search;

        snprintf(pattern, sizeof pattern, "%s/tex_*", s_folder);
        search = FindFirstFileA(pattern, &entry);
        if (search == INVALID_HANDLE_VALUE)
            return 0;
        do
            consider(entry.cFileName);
        while (FindNextFileA(search, &entry));
        FindClose(search);
    }
#else
    {
        DIR *folder = opendir(s_folder);
        struct dirent *entry;

        while (folder && (entry = readdir(folder)) != NULL)
            consider(entry->d_name);
        if (folder)
            closedir(folder);
    }
#endif
    if (s_count)
        fprintf(stderr, "[TEXTURES] %d replacement(s) in %s\n", s_count, s_folder);
    return s_count;
}

int Replacements_Open(void)
{
    static int opened;

    AcquireSRWLockExclusive(&s_lock);
    if (!opened) {
        opened = 1;
        scan();
    }
    ReleaseSRWLockExclusive(&s_lock);
    return s_count;
}
