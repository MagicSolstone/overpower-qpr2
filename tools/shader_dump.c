/* Writes the source of every shader in recorded frames, one file for each
 * distinct one, so that tools\spirv.ps1 can build them for Vulkan:
 *
 *     shader_dump folder frame.qpr2 ...
 *
 * The files come from the game's shaders, so the folder belongs under logs\. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "draw_common.h"
#include "psh_hlsl.h"

#define MAX_SEEN 4096

static uint64_t seen[MAX_SEEN];
static int seen_count, written[2];

static void save(const char *folder, int pixel, const char *code)
{
    uint64_t hash = 14695981039346656037ull;    /* FNV-1a */
    char path[1024];
    const char *c;
    FILE *f;
    int i;

    for (c = code; *c; c++)
        hash = (hash ^ (uint8_t)*c) * 1099511628211ull;
    for (i = 0; i < seen_count; i++)
        if (seen[i] == hash)
            return;
    if (seen_count < MAX_SEEN)
        seen[seen_count++] = hash;
    snprintf(path, sizeof path, "%s/%016llx.%s.hlsl", folder, (unsigned long long)hash,
             pixel ? "frag" : "vert");
    f = fopen(path, "wb");
    if (!f) {
        fprintf(stderr, "cannot write %s\n", path);
        exit(1);
    }
    fwrite(code, 1, strlen(code), f);
    fclose(f);
    written[pixel]++;
}

static void read_recording(const char *folder, const char *name)
{
    static char code[256 * 1024];
    FILE *f = fopen(name, "rb");
    uint8_t *data;
    size_t size, at = 4;

    if (!f) {
        fprintf(stderr, "cannot read %s\n", name);
        exit(1);
    }
    fseek(f, 0, SEEK_END);
    size = (size_t)ftell(f);
    fseek(f, 0, SEEK_SET);
    data = malloc(size + 1);
    if (!data || fread(data, 1, size, f) != size || size < 4
        || *(const uint32_t *)data != CAPTURE_MAGIC) {
        fprintf(stderr, "%s is not a recording of this version\n", name);
        exit(1);
    }
    fclose(f);
    while (at + sizeof(CaptureRecord) <= size) {
        const CaptureRecord *r = (const CaptureRecord *)(data + at);
        const uint8_t *body = data + at + sizeof *r;

        if (r->type == CAPTURE_SHADER) {
            const CaptureShader *s = (const CaptureShader *)body;
            const uint32_t *program = (const uint32_t *)(s + 1);
            if (s->program_words <= 544 && s->declaration_words <= 64) {
                Draw_VertexShaderSource(code, sizeof code, program, s->program_words,
                                        program + s->program_words);
                save(folder, 0, code);
            }
        } else if (r->type == CAPTURE_PIXEL_SHADER) {
            Draw_PixelShaderSource(code, sizeof code,
                                   ((const CapturePixelShader *)body)->definition);
            save(folder, 1, code);
        }
        at += sizeof *r + r->bytes;
    }
    free(data);
}

int main(int argc, char **argv)
{
    static char code[64 * 1024];
    int i;

    if (argc < 3) {
        fprintf(stderr, "usage: shader_dump folder frame.qpr2 ...\n");
        return 2;
    }
    Draw_PixelShaderSource(code, sizeof code, NULL);    /* where none is set */
    save(argv[1], 1, code);
    for (i = 2; i < argc; i++)
        read_recording(argv[1], argv[i]);
    printf("%d vertex and %d pixel shaders from %d recordings\n", written[0], written[1],
           argc - 2);
    return 0;
}
