/* replay.c for the Vulkan renderer: draws a recorded frame, times it and saves
 * the picture (docs\vulkan.md).
 *
 *     replay_vk frame.qpr2 picture.bmp [scale]
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <windows.h>
#include "vulkan/vk_renderer.h"

#define FRAMES 600

static double now_ms(void)
{
    LARGE_INTEGER t, f;
    QueryPerformanceCounter(&t);
    QueryPerformanceFrequency(&f);
    return 1000.0 * (double)t.QuadPart / (double)f.QuadPart;
}

static uint8_t *load(const char *path, size_t *size)
{
    FILE *f = fopen(path, "rb");
    uint8_t *data;
    if (!f) { printf("cannot read %s\n", path); exit(1); }
    fseek(f, 0, SEEK_END);
    *size = (size_t)ftell(f);
    fseek(f, 0, SEEK_SET);
    data = calloc(1, *size + 16);
    if (!data || fread(data, 1, *size, f) != *size) exit(1);
    fclose(f);
    if (*size < 4 || *(const uint32_t *)data != CAPTURE_MAGIC) { printf("not a recording\n"); exit(1); }
    return data;
}

static void records(const uint8_t *data, size_t size)
{
    size_t at = 4;

    VkRenderer_TakeQuads(data + 4, size - 4);
    while (at + sizeof(CaptureRecord) <= size) {
        const CaptureRecord *r = (const CaptureRecord *)(data + at);
        VkRenderer_Record(r->type, data + at + sizeof *r, r->bytes);
        at += sizeof *r + r->bytes;
    }
}

static void failed(void)
{
    exit(1);
}

static int compare(const void *a, const void *b)
{
    double d = *(const double *)a - *(const double *)b;
    return d < 0 ? -1 : d > 0;
}

int main(int argc, char **argv)
{
    static double cpu[FRAMES], gpu[FRAMES];
    static char folder[MAX_PATH];
    const RendererStats *stats;
    RendererStats first;
    unsigned width, height;
    uint8_t *data;
    size_t size;
    char *slash;
    double start;
    int i, measured = 0;

    if (argc < 3) { printf("usage: replay_vk frame.qpr2 picture.bmp [scale]\n"); return 2; }
    data = load(argv[1], &size);
    GetModuleFileNameA(NULL, folder, sizeof folder - 32);
    slash = strrchr(folder, '\\');
    strcpy(slash ? slash + 1 : folder, "qpr2-vulkan");
    VkRenderer_Create(argc > 3 ? (unsigned)atoi(argv[3]) : 3, folder, failed);

    start = now_ms();
    VkRenderer_BeginFrame();                    /* makes the objects */
    records(data, size);
    first = *VkRenderer_Stats();
    VkRenderer_EndFrame();
    printf("first frame, with shaders and pipelines: %.0f ms\n", now_ms() - start);
    for (i = 0; i < FRAMES; i++) {
        VkRenderer_BeginFrame();                /* waiting for the card is not counted */
        if (VkRenderer_GpuMs() >= 0 && i > 2)
            gpu[measured++] = VkRenderer_GpuMs();
        start = now_ms();
        records(data, size);
        VkRenderer_EndFrame();
        cpu[i] = now_ms() - start;
    }
    qsort(cpu, FRAMES, sizeof *cpu, compare);
    qsort(gpu, measured, sizeof *gpu, compare);
    stats = VkRenderer_Stats();
    printf("draws %u (skipped %u), triangles %u, %u textures\n",
           stats->draws, stats->skipped, stats->triangles, first.textures_made);
    printf("processor time to submit a frame: median %.3f ms, 95th percentile %.3f ms\n",
           cpu[FRAMES / 2], cpu[FRAMES * 95 / 100]);
    if (measured)
        printf("graphics card time: median %.3f ms\n", gpu[measured / 2]);
    for (i = 0; i < CAPTURE_TESTS; i++)
        if (VkRenderer_Visibility((unsigned)i) >= 0)
            printf("visibility test %d: %ld pixels\n", i, VkRenderer_Visibility((unsigned)i));
    if (!VkRenderer_Save(argv[2])) { printf("cannot write %s\n", argv[2]); return 1; }
    VkRenderer_ScreenSize(&width, &height);
    printf("picture: %ux%u\n", width, height);
    VkRenderer_Close();
    if (getenv("QPR2_VK_VALIDATE"))
        printf("complaints from Vulkan's checks: %u\n", VkRenderer_Complaints());
    return 0;
}
