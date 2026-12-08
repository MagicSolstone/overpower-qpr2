/* Draws the game live in a window of our own, on our own thread, from the
 * records capture.c hands over (live.h). */
#define COBJMACROS
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <windows.h>
#include <d3d11.h>
#include <d3dcompiler.h>
#include "live.h"
#include "renderer.h"

#pragma comment(lib, "user32.lib")
#pragma comment(lib, "ole32.lib")

#define FRAMES  3                       /* one drawing, one waiting, one filling */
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
static HWND s_window;

int Live_Wanted(void)
{
    const char *v = getenv("QPR2_LIVE");
    return v && *v && strcmp(v, "0");
}

static void fail(void)
{
    fprintf(stderr, "[LIVE] stopped; the game goes on\n");
    InterlockedExchange(&s_gone, 1);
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
        InterlockedExchange(&s_gone, 1);
        return 0;
    }
    return DefWindowProcA(window, message, wparam, lparam);
}

static void open_window(void)
{
    static const char *const copy_code =
        "Texture2D image : register(t0); SamplerState sampling : register(s0);\n"
        "struct Out { float4 pos : SV_Position; float2 at : TEXCOORD0; };\n"
        "Out vs(uint id : SV_VertexID) { Out o; o.at = float2((id << 1) & 2, id & 2);\n"
        "    o.pos = float4(o.at * float2(2, -2) + float2(-1, 1), 0, 1); return o; }\n"
        "float4 ps(Out i) : SV_Target { return float4(image.Sample(sampling, i.at).rgb, 1); }\n";
    WNDCLASSA type = { 0 };
    RECT size = { 0, 0, 960, 720 };
    DXGI_SWAP_CHAIN_DESC chain = { 0 };
    D3D_FEATURE_LEVEL level = D3D_FEATURE_LEVEL_11_0, got;
    D3D11_SAMPLER_DESC sampler = { 0 };
    ID3D11Texture2D *back;
    ID3DBlob *vs = NULL, *ps = NULL;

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

/* The renderer's picture into the window, which stays 960x720 inside. */
static void present(void)
{
    unsigned width, height;
    ID3D11ShaderResourceView *screen = Renderer_Screen(&width, &height), *none = NULL;
    D3D11_VIEWPORT whole = { 0, 0, 960, 720, 0, 1 };

    if (!screen)
        return;
    ID3D11DeviceContext_OMSetRenderTargets(s_context, 1, &s_back, NULL);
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
    IDXGISwapChain_Present(s_swap, 0, 0);
}

/* Returns the milliseconds spent drawing, not counting the wait to show it. */
static double draw_frame(const CaptureFrame *frame)
{
    double start = now_ms(), spent;
    size_t at = 0;
    const char *shot = NULL;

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
    const char *scale = getenv("QPR2_LIVE_SCALE");
    unsigned samples = 0, shown = 0, skipped = 0;
    double since, showing = 0;
    MSG message;

    (void)unused;
    CoInitializeEx(NULL, COINIT_MULTITHREADED);
    open_window();
    Renderer_Create(s_device, s_context, scale ? (unsigned)atoi(scale) : 2, fail);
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
            skipped += Renderer_Stats()->skipped;
            InterlockedExchange(&s_state[s_draw], EMPTY);
            s_draw = (s_draw + 1) % FRAMES;
        }
        if (now_ms() - since >= 5000 && samples) {
            char title[200];
            qsort(ms, samples, sizeof *ms, compare);
            snprintf(title, sizeof title, "QPR2 - our renderer: %.0f frames a second, %.2f ms each",
                     shown * 1000.0 / (now_ms() - since), ms[samples / 2]);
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
