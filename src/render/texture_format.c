/* Xbox texture formats. Textures without a size word are "swizzled": the bits
 * of the column and row numbers are interleaved to give a pixel's position. */
#include "texture_format.h"

enum {
    FMT_L8 = 0x00, FMT_AL8 = 0x01, FMT_A1R5G5B5 = 0x02, FMT_X1R5G5B5 = 0x03,
    FMT_A4R4G4B4 = 0x04, FMT_R5G6B5 = 0x05, FMT_A8R8G8B8 = 0x06, FMT_X8R8G8B8 = 0x07,
    FMT_P8 = 0x0B, FMT_DXT1 = 0x0C, FMT_DXT3 = 0x0E, FMT_DXT5 = 0x0F,
    FMT_LIN_A1R5G5B5 = 0x10, FMT_LIN_R5G6B5 = 0x11, FMT_LIN_A8R8G8B8 = 0x12,
    FMT_LIN_L8 = 0x13, FMT_A8 = 0x19, FMT_A8L8 = 0x1A, FMT_LIN_X1R5G5B5 = 0x1C,
    FMT_LIN_A4R4G4B4 = 0x1D, FMT_LIN_X8R8G8B8 = 0x1E,
    FMT_YUY2 = 0x24, FMT_UYVY = 0x25            /* video frames */
};

TextureInfo Texture_Describe(uint32_t format_word, uint32_t size_word)
{
    TextureInfo info;

    info.format = (format_word >> 8) & 0xFF;
    info.linear = size_word != 0;
    if (info.linear) {
        info.width = (size_word & 0xFFF) + 1;
        info.height = ((size_word >> 12) & 0xFFF) + 1;
        info.pitch = ((size_word >> 24) + 1) * 64;
    } else {
        info.width = 1u << ((format_word >> 20) & 15);
        info.height = 1u << ((format_word >> 24) & 15);
        info.pitch = 0;
    }
    return info;
}

/* The same layout stored the other way, so one switch decodes both. */
static uint32_t plain_format(uint32_t format)
{
    switch (format) {
    case FMT_LIN_A1R5G5B5: return FMT_A1R5G5B5;
    case FMT_LIN_R5G6B5:   return FMT_R5G6B5;
    case FMT_LIN_A8R8G8B8: return FMT_A8R8G8B8;
    case FMT_LIN_L8:       return FMT_L8;
    case FMT_LIN_X1R5G5B5: return FMT_X1R5G5B5;
    case FMT_LIN_A4R4G4B4: return FMT_A4R4G4B4;
    case FMT_LIN_X8R8G8B8: return FMT_X8R8G8B8;
    default:               return format;
    }
}

static uint32_t pixel_bytes(uint32_t format)
{
    switch (plain_format(format)) {
    case FMT_L8: case FMT_AL8: case FMT_P8: case FMT_A8:
        return 1;
    case FMT_A1R5G5B5: case FMT_X1R5G5B5: case FMT_A4R4G4B4: case FMT_R5G6B5:
    case FMT_A8L8: case FMT_YUY2: case FMT_UYVY:
        return 2;
    case FMT_A8R8G8B8: case FMT_X8R8G8B8:
        return 4;
    default:
        return 0;
    }
}

static uint32_t block_bytes(uint32_t format)
{
    return format == FMT_DXT1 ? 8 : format == FMT_DXT3 || format == FMT_DXT5 ? 16 : 0;
}

uint32_t Texture_Bytes(const TextureInfo *info)
{
    uint32_t block = block_bytes(info->format);

    if (block)
        return ((info->width + 3) / 4) * ((info->height + 3) / 4) * block;
    if (info->linear)
        return pixel_bytes(info->format) ? info->pitch * info->height : 0;
    return info->width * info->height * pixel_bytes(info->format);
}

static uint32_t rgba(uint32_t r, uint32_t g, uint32_t b, uint32_t a)
{
    return r | g << 8 | b << 16 | a << 24;
}

static uint32_t from_565(uint32_t c)
{
    uint32_t r = c >> 11 & 31, g = c >> 5 & 63, b = c & 31;
    return rgba(r << 3 | r >> 2, g << 2 | g >> 4, b << 3 | b >> 2, 255);
}

static uint32_t mix(uint32_t a, uint32_t b, uint32_t wa, uint32_t wb)
{
    uint32_t out = 0xFF000000u, shift;
    for (shift = 0; shift < 24; shift += 8)
        out |= (((a >> shift & 255) * wa + (b >> shift & 255) * wb) / (wa + wb)) << shift;
    return out;
}

/* One 4x4 compressed block into `out`, 16 pixels. */
static void decode_block(uint32_t format, const uint8_t *in, uint32_t *out)
{
    const uint8_t *colour = format == FMT_DXT1 ? in : in + 8;
    uint32_t c0 = colour[0] | colour[1] << 8, c1 = colour[2] | colour[3] << 8;
    uint32_t pick = colour[4] | colour[5] << 8 | colour[6] << 16 | (uint32_t)colour[7] << 24;
    uint32_t table[4], i;

    table[0] = from_565(c0);
    table[1] = from_565(c1);
    if (c0 > c1 || format != FMT_DXT1) {
        table[2] = mix(table[0], table[1], 2, 1);
        table[3] = mix(table[0], table[1], 1, 2);
    } else {
        table[2] = mix(table[0], table[1], 1, 1);
        table[3] = 0;                           /* see-through */
    }
    for (i = 0; i < 16; i++)
        out[i] = table[pick >> (2 * i) & 3];

    if (format == FMT_DXT3) {
        for (i = 0; i < 16; i++) {
            uint32_t a = in[i / 2] >> (4 * (i & 1)) & 15;
            out[i] = (out[i] & 0xFFFFFFu) | (a * 17) << 24;
        }
    } else if (format == FMT_DXT5) {
        uint32_t alpha[8];
        uint64_t picks = 0;

        alpha[0] = in[0];
        alpha[1] = in[1];
        for (i = 2; i < 8; i++)
            alpha[i] = alpha[0] > alpha[1] ? ((8 - i) * alpha[0] + (i - 1) * alpha[1]) / 7
                     : i < 6 ? ((6 - i) * alpha[0] + (i - 1) * alpha[1]) / 5
                     : i == 6 ? 0 : 255;
        for (i = 0; i < 6; i++)
            picks |= (uint64_t)in[2 + i] << (8 * i);
        for (i = 0; i < 16; i++)
            out[i] = (out[i] & 0xFFFFFFu) | alpha[picks >> (3 * i) & 7] << 24;
    }
}

static uint32_t decode_pixel(uint32_t format, uint32_t v, const uint32_t *palette)
{
    switch (format) {
    case FMT_L8:       return rgba(v, v, v, 255);
    case FMT_AL8:      return rgba(v, v, v, v);
    case FMT_A8:       return rgba(255, 255, 255, v);
    case FMT_A8L8:     return rgba(v & 255, v & 255, v & 255, v >> 8);
    case FMT_R5G6B5:   return from_565(v);
    case FMT_A1R5G5B5:
    case FMT_X1R5G5B5: {
        uint32_t r = v >> 10 & 31, g = v >> 5 & 31, b = v & 31;
        return rgba(r << 3 | r >> 2, g << 3 | g >> 2, b << 3 | b >> 2,
                    format == FMT_X1R5G5B5 || v >> 15 ? 255 : 0);
    }
    case FMT_A4R4G4B4:
        return rgba((v >> 8 & 15) * 17, (v >> 4 & 15) * 17, (v & 15) * 17, (v >> 12) * 17);
    case FMT_P8:
        v = palette[v];                         /* fall through: stored as BGRA */
    case FMT_A8R8G8B8:
    case FMT_X8R8G8B8:
        return rgba(v >> 16 & 255, v >> 8 & 255, v & 255,
                    format == FMT_X8R8G8B8 ? 255 : v >> 24);
    default:
        return 0;
    }
}

static uint32_t clamped(int v)
{
    return v < 0 ? 0 : v > 255 ? 255 : (uint32_t)v;
}

/* Video frames store brightness for each pixel and colour for each pair, in
 * the usual television scaling. */
static void decode_video(const TextureInfo *info, const uint8_t *data, uint32_t *out)
{
    int first = info->format == FMT_YUY2 ? 0 : 1;      /* where brightness sits */
    uint32_t x, y;

    for (y = 0; y < info->height; y++)
        for (x = 0; x < info->width; x++) {
            const uint8_t *pair = data + y * info->pitch + (x & ~1u) * 2;
            int luma = 298 * (pair[first + 2 * (x & 1)] - 16);
            int u = pair[1 - first] - 128, v = pair[3 - first] - 128;
            out[y * info->width + x] = rgba(clamped((luma + 409 * v + 128) >> 8),
                                            clamped((luma - 100 * u - 208 * v + 128) >> 8),
                                            clamped((luma + 516 * u + 128) >> 8), 255);
        }
}

/* Position of column x, row y in a swizzled texture. Bits alternate x, y until
 * the shorter side runs out; the rest of the longer side follows. */
static uint32_t swizzled(uint32_t x, uint32_t y, uint32_t width, uint32_t height)
{
    uint32_t out = 0, bit = 1, mask;

    for (mask = 1; mask < width || mask < height; mask <<= 1) {
        if (mask < width) {
            if (x & mask) out |= bit;
            bit <<= 1;
        }
        if (mask < height) {
            if (y & mask) out |= bit;
            bit <<= 1;
        }
    }
    return out;
}

int Texture_Decode(const TextureInfo *info, const uint8_t *data,
                   const uint32_t *palette, uint32_t *out)
{
    uint32_t format = plain_format(info->format), size = pixel_bytes(info->format);
    uint32_t block = block_bytes(info->format), x, y, i;

    if (block) {
        for (y = 0; y < info->height; y += 4)
            for (x = 0; x < info->width; x += 4, data += block) {
                uint32_t pixels[16];
                decode_block(info->format, data, pixels);
                for (i = 0; i < 16; i++)
                    if (x + (i & 3) < info->width && y + i / 4 < info->height)
                        out[(y + i / 4) * info->width + x + (i & 3)] = pixels[i];
            }
        return 1;
    }
    if (!size || (format == FMT_P8 && !palette))
        return 0;
    if (format == FMT_YUY2 || format == FMT_UYVY) {
        if (!info->linear)
            return 0;
        decode_video(info, data, out);
        return 1;
    }
    for (y = 0; y < info->height; y++)
        for (x = 0; x < info->width; x++) {
            const uint8_t *p = data + (info->linear
                ? y * info->pitch + x * size
                : swizzled(x, y, info->width, info->height) * size);
            uint32_t v = p[0];
            if (size > 1) v |= p[1] << 8;
            if (size > 2) v |= p[2] << 16 | (uint32_t)p[3] << 24;
            out[y * info->width + x] = decode_pixel(format, v, palette);
        }
    return 1;
}
