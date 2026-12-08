/* Draws the game live on our own thread from the records capture.c hands
 * over (live.h): into a window of our own beside the game's, or, when ours is
 * the only renderer, into textures the game's window shows. There it can draw
 * with Vulkan (QPR2_RENDERER=vulkan, where the program was built with it) and
 * falls back to Direct3D 11 when Vulkan will not start. */
#define COBJMACROS
#include <setjmp.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <windows.h>
#include <d3d11.h>
#include <d3dcompiler.h>
#include "live.h"
#include "nv2a_gpu_raster.h"
#include "renderer.h"
#ifdef QPR2_HAS_VULKAN
#include "vulkan/vk_renderer.h"
#endif

#pragma comment(lib, "user32.lib")
#pragma comment(lib, "ole32.lib")

/* The game window's side of the hand-over (patched fb_present.c). */
int xbox_FramebufferWindowShowOther(void *handle, uint32_t width, uint32_t height);

#define FRAMES  3                       /* one drawing, one waiting, one filling */
#define SHARED  3                       /* one shown, one being shown, one free */
#define SAMPLES 4096

enum { EMPTY, FILLING, FULL };

static CaptureFrame s_frames[FRAMES];
static volatile LONG s_state[FRAMES];
static unsigned s_fill, s_draw;         /* next to fill (game), to draw (ours) */
static HANDLE s_ready;
static volatile LONG s_gone;            /* window closed or the card failed */

static ID3D11Device *s_device;
static ID3D11DeviceContext *s_context;
static IDXGISwapChain *s_swap;
static ID3D11RenderTargetView *s_back;
static ID3D11VertexShader *s_copy_vs;
static ID3D11PixelShader *s_copy_ps;
static ID3D11SamplerState *s_sampler;
static HWND s_window;                   /* NULL: the game's window shows us */

static struct {
    ID3D11RenderTargetView *target;
    IDXGIKeyedMutex *mutex;
    HANDLE handle;
    UINT64 key;
} s_shared[SHARED];
static unsigned s_width, s_height;      /* of what we draw into */
static volatile LONG s_vulkan;          /* it draws, not Direct3D */

static int set(const char *name)
{
    const char *v = getenv(name);
    return v && *v && strcmp(v, "0");
}

int Live_Wanted(void)
{
    return set("QPR2_LIVE") || set("QPR2_LIVE_ONLY");
}

static volatile LONG s_alone;           /* the old renderer has stopped */

int Live_Alone(void)
{
    return s_alone;
}

long Live_Visibility(unsigned test)
{
#ifdef QPR2_HAS_VULKAN
    if (s_vulkan)
        return VkRenderer_Visibility(test);
#endif
    return Renderer_Visibility(test);
}

/* We are gone: the old renderer draws again. */
static void give_up(void)
{
    InterlockedExchange(&s_gone, 1);
    InterlockedExchange(&s_alone, 0);
    xbox_FramebufferWindowShowOther(NULL, 0, 0);
    nv_gpu_set_draw_skip(0);
}

static void fail(void)
{
    fprintf(stderr, "[LIVE] stopped; the game goes on\n");
    give_up();
    ExitThread(1);
}

#define CHECK(call) do { HRESULT hr_ = (call); if (FAILED(hr_)) { \
    fprintf(stderr, "[LIVE] failed %08lX at line %d\n", (unsigned long)hr_, __LINE__); fail(); } } while (0)

static double now_ms(void)
{
    LARGE_INTEGER t, f;
    QueryPerformanceCounter(&t);
    QueryPerformanceFrequency(&f);
    return 1000.0 * (double)t.QuadPart / (double)f.QuadPart;
}

static LRESULT CALLBACK window_proc(HWND window, UINT message, WPARAM wparam, LPARAM lparam)
{
    if (message == WM_CLOSE) {
        ShowWindow(window, SW_HIDE);
        give_up();
        return 0;
    }
    return DefWindowProcA(window, message, wparam, lparam);
}

/* The copy from the renderer's picture to wherever it is shown. */
static void make_copier(void)
{
    static const char *const copy_code =
        "Texture2D image : register(t0); SamplerState sampling : register(s0);\n"
        "struct Out { float4 pos : SV_Position; float2 at : TEXCOORD0; };\n"
        "Out vs(uint id : SV_VertexID) { Out o; o.at = float2((id << 1) & 2, id & 2);\n"
        "    o.pos = float4(o.at * float2(2, -2) + float2(-1, 1), 0, 1); return o; }\n"
        "float4 ps(Out i) : SV_Target { return float4(image.Sample(sampling, i.at).rgb, 1); }\n";
    D3D11_SAMPLER_DESC sampler = { 0 };
    ID3DBlob *vs = NULL, *ps = NULL;

    CHECK(D3DCompile(copy_code, strlen(copy_code), NULL, NULL, NULL, "vs", "vs_5_0", 0, 0, &vs, NULL));
    CHECK(D3DCompile(copy_code, strlen(copy_code), NULL, NULL, NULL, "ps", "ps_5_0", 0, 0, &ps, NULL));
    CHECK(ID3D11Device_CreateVertexShader(s_device, ID3D10Blob_GetBufferPointer(vs),
                                          ID3D10Blob_GetBufferSize(vs), NULL, &s_copy_vs));
    CHECK(ID3D11Device_CreatePixelShader(s_device, ID3D10Blob_GetBufferPointer(ps),
                                         ID3D10Blob_GetBufferSize(ps), NULL, &s_copy_ps));
    ID3D10Blob_Release(vs);
    ID3D10Blob_Release(ps);
    sampler.Filter = D3D11_FILTER_MIN_MAG_MIP_LINEAR;
    sampler.AddressU = sampler.AddressV = sampler.AddressW = D3D11_TEXTURE_ADDRESS_CLAMP;
    sampler.MaxLOD = D3D11_FLOAT32_MAX;
    CHECK(ID3D11Device_CreateSamplerState(s_device, &sampler, &s_sampler));
}

static void open_window(void)
{
    WNDCLASSA type = { 0 };
    RECT size = { 0, 0, 960, 720 };
    DXGI_SWAP_CHAIN_DESC chain = { 0 };
    D3D_FEATURE_LEVEL level = D3D_FEATURE_LEVEL_11_0, got;
    ID3D11Texture2D *back;

    type.lpfnWndProc = window_proc;
    type.hInstance = GetModuleHandleA(NULL);
    type.lpszClassName = "qpr2-live";
    type.hCursor = LoadCursorA(NULL, (LPCSTR)IDC_ARROW);
    RegisterClassA(&type);
    AdjustWindowRect(&size, WS_OVERLAPPEDWINDOW, FALSE);
    s_window = CreateWindowExA(0, type.lpszClassName, "QPR2 - our renderer", WS_OVERLAPPEDWINDOW,
                               40, 40, size.right - size.left, size.bottom - size.top,
                               NULL, NULL, type.hInstance, NULL);
    if (!s_window)
        fail();
    ShowWindow(s_window, SW_SHOWNOACTIVATE);    /* the game keeps the keyboard */

    chain.BufferDesc.Width = 960;
    chain.BufferDesc.Height = 720;
    chain.BufferDesc.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
    chain.SampleDesc.Count = 1;
    chain.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
    chain.BufferCount = 2;
    chain.OutputWindow = s_window;
    chain.Windowed = TRUE;
    chain.SwapEffect = DXGI_SWAP_EFFECT_FLIP_DISCARD;
    CHECK(D3D11CreateDeviceAndSwapChain(NULL, D3D_DRIVER_TYPE_HARDWARE, NULL, 0, &level, 1,
                                        D3D11_SDK_VERSION, &chain, &s_swap, &s_device, &got, &s_context));
    CHECK(IDXGISwapChain_GetBuffer(s_swap, 0, &IID_ID3D11Texture2D, (void **)&back));
    CHECK(ID3D11Device_CreateRenderTargetView(s_device, (ID3D11Resource *)back, NULL, &s_back));
    ID3D11Texture2D_Release(back);
    s_width = 960;
    s_height = 720;
}

/* No window of ours: a device, and textures the game's window can open. */
static void open_shared(unsigned scale)
{
    D3D_FEATURE_LEVEL level = D3D_FEATURE_LEVEL_11_0, got;
    D3D11_TEXTURE2D_DESC d = { 0 };
    unsigned i;

    CHECK(D3D11CreateDevice(NULL, D3D_DRIVER_TYPE_HARDWARE, NULL, 0, &level, 1,
                            D3D11_SDK_VERSION, &s_device, &got, &s_context));
    d.Width = s_width = 640 * scale;
    d.Height = s_height = 480 * scale;
    d.MipLevels = d.ArraySize = d.SampleDesc.Count = 1;
    d.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
    d.BindFlags = D3D11_BIND_RENDER_TARGET | D3D11_BIND_SHADER_RESOURCE;
    d.MiscFlags = D3D11_RESOURCE_MISC_SHARED_KEYEDMUTEX;
    for (i = 0; i < SHARED; i++) {
        ID3D11Texture2D *texture;
        IDXGIResource *resource;
        CHECK(ID3D11Device_CreateTexture2D(s_device, &d, NULL, &texture));
        CHECK(ID3D11Device_CreateRenderTargetView(s_device, (ID3D11Resource *)texture, NULL,
                                                  &s_shared[i].target));
        CHECK(ID3D11Texture2D_QueryInterface(texture, &IID_IDXGIKeyedMutex, (void **)&s_shared[i].mutex));
        CHECK(ID3D11Texture2D_QueryInterface(texture, &IID_IDXGIResource, (void **)&resource));
        CHECK(IDXGIResource_GetSharedHandle(resource, &s_shared[i].handle));
        IDXGIResource_Release(resource);
        ID3D11Texture2D_Release(texture);
    }
}

static void copy_to(ID3D11RenderTargetView *target, ID3D11ShaderResourceView *screen)
{
    ID3D11ShaderResourceView *none = NULL;
    D3D11_VIEWPORT whole = { 0, 0, 0, 0, 0, 1 };

    whole.Width = (float)s_width;
    whole.Height = (float)s_height;
    ID3D11DeviceContext_OMSetRenderTargets(s_context, 1, &target, NULL);
    ID3D11DeviceContext_RSSetViewports(s_context, 1, &whole);
    ID3D11DeviceContext_RSSetState(s_context, NULL);
    ID3D11DeviceContext_OMSetBlendState(s_context, NULL, NULL, 0xFFFFFFFFu);
    ID3D11DeviceContext_OMSetDepthStencilState(s_context, NULL, 0);
    ID3D11DeviceContext_IASetPrimitiveTopology(s_context, D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    ID3D11DeviceContext_VSSetShader(s_context, s_copy_vs, NULL, 0);
    ID3D11DeviceContext_PSSetShader(s_context, s_copy_ps, NULL, 0);
    ID3D11DeviceContext_PSSetShaderResources(s_context, 0, 1, &screen);
    ID3D11DeviceContext_PSSetSamplers(s_context, 0, 1, &s_sampler);
    ID3D11DeviceContext_Draw(s_context, 3, 0);
    ID3D11DeviceContext_PSSetShaderResources(s_context, 0, 1, &none);
}

static unsigned s_last;                 /* the texture named last */

/* Names a filled texture to the game's window. The old renderer stops drawing
 * once the window has taken our first one. */
static void name_texture(unsigned i)
{
    static int taken;
    static ULONGLONG refused_since;

    s_last = i;
    if (!xbox_FramebufferWindowShowOther(s_shared[i].handle, s_width, s_height)) {
        /* Not ready at startup, or resizing (minimized, restored, fullscreen):
         * only a refusal that lasts means it never will. */
        if (!refused_since)
            refused_since = GetTickCount64();
        if (GetTickCount64() - refused_since < 10000)
            return;
        fprintf(stderr, "[LIVE] the game window cannot show our picture\n");
        fail();
    }
    refused_since = 0;
    if (!taken) {
        taken = 1;
        nv_gpu_set_draw_skip(1);
        InterlockedExchange(&s_alone, 1);
        fprintf(stderr, "[LIVE] only our renderer draws the game now, %ux%u in its window\n",
                s_width, s_height);
    }
}

/* Into a texture the game's window is not reading. */
static void hand_over(ID3D11ShaderResourceView *screen)
{
    unsigned tries, i;

    for (tries = 1; tries < SHARED; tries++) {  /* never the one just named */
        i = (s_last + tries) % SHARED;
        if (IDXGIKeyedMutex_AcquireSync(s_shared[i].mutex, s_shared[i].key, 0) == S_OK)
            break;
    }
    if (tries == SHARED)
        return;                         /* the window holds them: skip */
    copy_to(s_shared[i].target, screen);
    s_shared[i].key = 1;
    IDXGIKeyedMutex_ReleaseSync(s_shared[i].mutex, 1);
    ID3D11DeviceContext_Flush(s_context);
    name_texture(i);
}

static void present(void)
{
    unsigned width, height;
    ID3D11ShaderResourceView *screen = Renderer_Screen(&width, &height);

    if (!screen)
        return;
    if (!s_window) {
        hand_over(screen);
        return;
    }
    copy_to(s_back, screen);
    IDXGISwapChain_Present(s_swap, 0, 0);
}

#ifdef QPR2_HAS_VULKAN
static jmp_buf s_no_vulkan;

static void vulkan_would_not_start(void)
{
    longjmp(s_no_vulkan, 1);
}

/* Vulkan on the card of our Direct3D device, drawing into the same shared
 * textures. Returns 0 if any part of that is refused. */
static int open_vulkan(unsigned scale)
{
    static char folder[MAX_PATH];
    IDXGIDevice *dxgi = NULL;
    IDXGIAdapter *adapter = NULL;
    DXGI_ADAPTER_DESC card;
    void *handles[SHARED];
    char *slash;
    unsigned i;

    CHECK(ID3D11Device_QueryInterface(s_device, &IID_IDXGIDevice, (void **)&dxgi));
    CHECK(IDXGIDevice_GetAdapter(dxgi, &adapter));
    CHECK(IDXGIAdapter_GetDesc(adapter, &card));
    IDXGIAdapter_Release(adapter);
    IDXGIDevice_Release(dxgi);
    GetModuleFileNameA(NULL, folder, sizeof folder - 32);
    slash = strrchr(folder, '\\');
    strcpy(slash ? slash + 1 : folder, "qpr2-vulkan");
    for (i = 0; i < SHARED; i++)
        handles[i] = s_shared[i].handle;
    if (setjmp(s_no_vulkan))
        return 0;
    VkRenderer_Create(scale, folder, (const uint8_t *)&card.AdapterLuid, vulkan_would_not_start);
    VkRenderer_ShareWith(handles, SHARED, s_width, s_height);
    return 1;
}

/* A failure once the game is being drawn ends like Direct3D's: the old renderer
 * takes over. */
static void vulkan_failed(void)
{
    fail();
}
#endif

/* Returns the milliseconds spent drawing, not counting the wait to show it. */
static double draw_frame(const CaptureFrame *frame)
{
    double start = now_ms(), spent;
    size_t at = 0;
    const char *shot = NULL;

#ifdef QPR2_HAS_VULKAN
    if (s_vulkan) {
        unsigned tries;

        if (setjmp(s_no_vulkan))
            vulkan_failed();
        VkRenderer_BeginFrame();
        while (at + sizeof(CaptureRecord) <= frame->used) {
            const CaptureRecord *r = (const CaptureRecord *)(frame->data + at);
            if (r->type == CAPTURE_SHOT)
                shot = (const char *)(r + 1);
            else
                VkRenderer_Record(r->type, r + 1, r->bytes);
            at += sizeof *r + r->bytes;
        }
        VkRenderer_EndFrame();
        if (shot)
            fprintf(stderr, VkRenderer_Save(shot) ? "[LIVE] saved %s\n" : "[LIVE] cannot write %s\n", shot);
        spent = now_ms() - start;
        for (tries = 1; tries < SHARED; tries++) {  /* never the one just named */
            unsigned i = (s_last + tries) % SHARED;

            if (VkRenderer_Show(i, s_shared[i].key, 1)) {
                s_shared[i].key = 1;
                name_texture(i);
                break;
            }
        }                                   /* the window holds them: skip */
        return spent;
    }
#endif
    Renderer_BeginFrame();
    while (at + sizeof(CaptureRecord) <= frame->used) {
        const CaptureRecord *r = (const CaptureRecord *)(frame->data + at);
        const uint8_t *body = frame->data + at + sizeof *r;
        if (r->type == CAPTURE_SHOT)
            shot = (const char *)body;
        else
            Renderer_Record(r->type, body, r->bytes);
        at += sizeof *r + r->bytes;
    }
    if (shot)
        fprintf(stderr, Renderer_Save(shot) ? "[LIVE] saved %s\n" : "[LIVE] cannot write %s\n", shot);
    spent = now_ms() - start;
    present();
    return spent;
}

static int compare(const void *a, const void *b)
{
    double d = *(const double *)a - *(const double *)b;
    return d < 0 ? -1 : d > 0;
}

static DWORD WINAPI draw_thread(LPVOID unused)
{
    static double ms[SAMPLES];
    const char *asked = getenv("QPR2_LIVE_SCALE");
    unsigned scale, samples = 0, shown = 0, skipped = 0;
    double since, showing = 0;
    MSG message;

    (void)unused;
    CoInitializeEx(NULL, COINIT_MULTITHREADED);
    /* In the game's window, the launcher's resolution setting counts too. */
    if (!asked && set("QPR2_LIVE_ONLY"))
        asked = getenv("RECOMP_RENDER_SCALE");
    scale = asked && atoi(asked) >= 1 && atoi(asked) <= 8 ? (unsigned)atoi(asked) : 2;
    if (set("QPR2_LIVE_ONLY"))
        open_shared(scale);
    else
        open_window();
#ifdef QPR2_HAS_VULKAN
    if (set("QPR2_LIVE_ONLY") && getenv("QPR2_RENDERER") && !strcmp(getenv("QPR2_RENDERER"), "vulkan")) {
        if (open_vulkan(scale))
            InterlockedExchange(&s_vulkan, 1);
        else
            fprintf(stderr, "[LIVE] Vulkan would not start; drawing with Direct3D 11\n");
    }
#endif
    if (!s_vulkan) {
        make_copier();
        Renderer_Create(s_device, s_context, scale, fail);
    }
    fprintf(stderr, "[LIVE] drawing with %s\n", s_vulkan ? "Vulkan" : "Direct3D 11");
    since = now_ms();
    for (;;) {
        MsgWaitForMultipleObjects(1, &s_ready, FALSE, 100, QS_ALLINPUT);
        while (PeekMessageA(&message, NULL, 0, 0, PM_REMOVE)) {
            TranslateMessage(&message);
            DispatchMessageA(&message);
        }
        while (InterlockedCompareExchange(&s_state[s_draw], FULL, FULL) == FULL) {
            double start = now_ms(), spent = draw_frame(&s_frames[s_draw]);
            showing += now_ms() - start - spent;
            if (samples < SAMPLES)
                ms[samples++] = spent;
            shown++;
#ifdef QPR2_HAS_VULKAN
            skipped += (s_vulkan ? VkRenderer_Stats() : Renderer_Stats())->skipped;
#else
            skipped += Renderer_Stats()->skipped;
#endif
            InterlockedExchange(&s_state[s_draw], EMPTY);
            s_draw = (s_draw + 1) % FRAMES;
        }
        if (now_ms() - since >= 5000 && samples) {
            char title[200];
            qsort(ms, samples, sizeof *ms, compare);
            snprintf(title, sizeof title, "QPR2 - our renderer: %.0f frames a second, %.2f ms each",
                     shown * 1000.0 / (now_ms() - since), ms[samples / 2]);
            if (s_window)
                SetWindowTextA(s_window, title);
            fprintf(stderr, "[LIVE] drew %u frames in %.1f s; drawing median %.2f ms, 95th %.2f ms,"
                    " worst %.2f ms, showing %.2f ms on average; %u draws skipped\n", shown, (now_ms() - since) / 1000.0,
                    ms[samples / 2], ms[samples * 95 / 100], ms[samples - 1], showing / shown, skipped);
            samples = shown = skipped = 0;
            showing = 0;
            since = now_ms();
        }
    }
}

CaptureFrame *Live_Acquire(void)
{
    static int started;
    CaptureFrame *frame;

    if (!started) {
        HANDLE thread;
        started = 1;
        s_ready = CreateEventA(NULL, FALSE, FALSE, NULL);
        thread = CreateThread(NULL, 0, draw_thread, NULL, 0, NULL);
        if (thread)
            CloseHandle(thread);
        else
            s_gone = 1;
    }
    if (s_gone || InterlockedCompareExchange(&s_state[s_fill], FILLING, EMPTY) != EMPTY)
        return NULL;
    frame = &s_frames[s_fill];
    frame->used = 0;
    return frame;
}

void Live_Submit(CaptureFrame *frame)
{
    InterlockedExchange(&s_state[frame - s_frames], FULL);
    s_fill = (s_fill + 1) % FRAMES;
    SetEvent(s_ready);
}
