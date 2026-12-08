/* Replays a recorded frame with our renderer (src\render\renderer.c), times it
 * and saves the picture: docs\native-renderer.md.
 *
 *     replay frame.qpr2 picture.bmp [scale]
 */
#define COBJMACROS
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <windows.h>
#include <d3d11.h>
#include "renderer.h"

#define FRAMES 600

#define CHECK(call) do { HRESULT hr_ = (call); if (FAILED(hr_)) { \
    printf("failed %08lX at line %d\n", (unsigned long)hr_, __LINE__); exit(1); } } while (0)

static ID3D11DeviceContext *context;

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
    data = calloc(1, *size + 16);       /* uploads round up to four bytes */
    if (!data || fread(data, 1, *size, f) != *size) exit(1);
    fclose(f);
    if (*size < 4 || *(const uint32_t *)data != CAPTURE_MAGIC) { printf("not a recording\n"); exit(1); }
    return data;
}

static void frame(const uint8_t *data, size_t size)
{
    size_t at = 4;

    Renderer_BeginFrame();
    while (at + sizeof(CaptureRecord) <= size) {
        const CaptureRecord *r = (const CaptureRecord *)(data + at);
        Renderer_Record(r->type, data + at + sizeof *r, r->bytes);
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
    D3D_FEATURE_LEVEL level = D3D_FEATURE_LEVEL_11_0, got;
    D3D11_QUERY_DESC q = { 0 };
    ID3D11Device *device;
    ID3D11Query *disjoint, *begin, *end;
    const RendererStats *stats;
    RendererStats first;
    unsigned width = 0, height = 0;
    uint8_t *data;
    size_t size;
    int i, measured = 0;

    if (argc < 3) { printf("usage: replay frame.qpr2 picture.bmp [scale]\n"); return 2; }
    data = load(argv[1], &size);
    CHECK(D3D11CreateDevice(NULL, D3D_DRIVER_TYPE_HARDWARE, NULL, 0, &level, 1, D3D11_SDK_VERSION,
                            &device, &got, &context));
    Renderer_Create(device, context, argc > 3 ? (unsigned)atoi(argv[3]) : 3, failed);

    q.Query = D3D11_QUERY_TIMESTAMP_DISJOINT;
    CHECK(ID3D11Device_CreateQuery(device, &q, &disjoint));
    q.Query = D3D11_QUERY_TIMESTAMP;
    CHECK(ID3D11Device_CreateQuery(device, &q, &begin));
    CHECK(ID3D11Device_CreateQuery(device, &q, &end));

    frame(data, size);                          /* makes the objects */
    first = *Renderer_Stats();
    for (i = 0; i < FRAMES; i++) {
        D3D11_QUERY_DATA_TIMESTAMP_DISJOINT dj;
        UINT64 t0, t1;
        double start;

        ID3D11DeviceContext_Begin(context, (ID3D11Asynchronous *)disjoint);
        ID3D11DeviceContext_End(context, (ID3D11Asynchronous *)begin);
        start = now_ms();
        frame(data, size);
        ID3D11DeviceContext_Flush(context);
        cpu[i] = now_ms() - start;
        ID3D11DeviceContext_End(context, (ID3D11Asynchronous *)end);
        ID3D11DeviceContext_End(context, (ID3D11Asynchronous *)disjoint);
        /* Waiting for the card is not part of the processor time. */
        while (ID3D11DeviceContext_GetData(context, (ID3D11Asynchronous *)disjoint, &dj, sizeof dj, 0) == S_FALSE)
            ;
        while (ID3D11DeviceContext_GetData(context, (ID3D11Asynchronous *)begin, &t0, sizeof t0, 0) == S_FALSE)
            ;
        while (ID3D11DeviceContext_GetData(context, (ID3D11Asynchronous *)end, &t1, sizeof t1, 0) == S_FALSE)
            ;
        if (!dj.Disjoint)
            gpu[measured++] = 1000.0 * (double)(t1 - t0) / (double)dj.Frequency;
    }
    qsort(cpu, FRAMES, sizeof *cpu, compare);
    qsort(gpu, measured, sizeof *gpu, compare);
    stats = Renderer_Stats();
    printf("draws %u (skipped %u), triangles %u, %u textures\n",
           stats->draws, stats->skipped, stats->triangles, first.textures_made);
    printf("each frame: %u constant updates, %u data uploads (%.0f KB)\n",
           stats->constant_updates, stats->uploads, stats->upload_bytes / 1024.0);
    printf("processor time to submit a frame: median %.3f ms, 95th percentile %.3f ms\n",
           cpu[FRAMES / 2], cpu[FRAMES * 95 / 100]);
    if (measured)
        printf("graphics card time: median %.3f ms\n", gpu[measured / 2]);
    for (i = 0; i < CAPTURE_TESTS; i++)
        if (Renderer_Visibility((unsigned)i) >= 0)
            printf("visibility test %d: %ld pixels\n", i, Renderer_Visibility((unsigned)i));
    if (!Renderer_Save(argv[2])) { printf("cannot write %s\n", argv[2]); return 1; }
    Renderer_Screen(&width, &height);
    printf("picture: %ux%u\n", width, height);
    return 0;
}
