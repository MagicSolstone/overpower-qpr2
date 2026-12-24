/* Draws the game live on our own thread from the records capture.c hands
 * over (live.h): into a window of our own beside the game's, or, when ours is
 * the only renderer, in the game's window. There it draws with Vulkan
 * (QPR2_RENDERER=vulkan, where the program was built with it), which takes over
 * the window itself, and falls back to Direct3D 11, which hands the window
 * textures to show, when Vulkan will not start. */
#define COBJMACROS
#include <math.h>
#include <setjmp.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#ifdef _WIN32
#include <windows.h>
#include <d3d11.h>
#include <d3dcompiler.h>
#else
#include <time.h>
#include <unistd.h>
#include <sys/stat.h>
#include "host.h"
#include "world_layer.h"
#endif
#include "live.h"
#include "options_menu.h"
#include "custom_tracks.h"
#include "nv2a_gpu_raster.h"
#include "renderer.h"
#include "smooth.h"
#include "pace.h"
#ifdef QPR2_HAS_VULKAN
#include "video/present_layout.h"
#include "vulkan/vk_renderer.h"
#endif

#ifdef _WIN32
#pragma comment(lib, "user32.lib")
#pragma comment(lib, "ole32.lib")
#else
/* The older renderer's scenery is Direct3D; ours draws it itself. */
void WorldLayer_Init(void)
{
}
#endif

/* The game window's side of the hand-over (patched fb_present.c). */
int xbox_FramebufferWindowShowOther(void *handle, uint32_t width, uint32_t height);
void *xbox_FramebufferWindowTake(void);
void xbox_FramebufferWindowGiveBack(void);
void xbox_FramebufferWindowTakenFrame(void);
int xbox_FramebufferWindowPanel(uint32_t *pixels, uint32_t room, uint32_t *width,
                                uint32_t *height, float *place);

int Rates_Output(void);                 /* pictures a second to smooth up to (rates.c) */
int Rates_Frame(void);

#define FRAMES  3                       /* one drawing, one waiting, one filling */
#define SHARED  3                       /* one shown, one being shown, one free */
#define SAMPLES 4096

enum { EMPTY, FILLING, FULL };

static CaptureFrame s_frames[FRAMES];
static volatile LONG s_state[FRAMES];
static unsigned s_fill, s_draw;         /* next to fill (game), to draw (ours) */
static double s_sent[FRAMES];           /* when the game handed it over */
static HANDLE s_ready;
static volatile LONG s_gone;            /* window closed or the card failed */

static unsigned s_width, s_height;      /* of what we draw into */
static volatile LONG s_vulkan;          /* it draws, not Direct3D */
static volatile LONG s_direct3d;        /* Direct3D 11 draws the game's window */

#ifdef _WIN32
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
#endif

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

int Live_GroundUnseen(void)
{
    return s_direct3d;
}

/* The old renderer builds dozens of shaders ahead of time on many threads, which
 * slowed a first start to a crawl. When ours is to draw it needs none of them;
 * should ours fail, it builds what it needs as it goes. */
void Live_Prepare(void)
{
    const char *alone = getenv("QPR2_LIVE_ONLY");

    if (alone && *alone && strcmp(alone, "0") && !getenv("RECOMP_GPU_SHADER_THREADS"))
#ifdef _WIN32
        _putenv("RECOMP_GPU_SHADER_THREADS=0");
#else
        setenv("RECOMP_GPU_SHADER_THREADS", "0", 1);
#endif
}

long Live_Visibility(unsigned test)
{
#ifdef QPR2_HAS_VULKAN
    if (s_vulkan)
        return VkRenderer_Visibility(test);
#endif
#ifdef _WIN32
    return Renderer_Visibility(test);
#else
    (void)test;
    return -1;
#endif
}

/* We are gone: the old renderer draws again. */
static void give_up(void)
{
    InterlockedExchange(&s_gone, 1);
    InterlockedExchange(&s_alone, 0);
    xbox_FramebufferWindowShowOther(NULL, 0, 0);
    xbox_FramebufferWindowGiveBack();
    nv_gpu_set_draw_skip(0);
}

static void fail(void)
{
    fprintf(stderr, "[LIVE] stopped; the game goes on\n");
    give_up();
    ExitThread(1);
}

#ifdef _WIN32
#define CHECK(call) do { HRESULT hr_ = (call); if (FAILED(hr_)) { \
    fprintf(stderr, "[LIVE] failed %08lX at line %d\n", (unsigned long)hr_, __LINE__); fail(); } } while (0)

#endif

static double now_ms(void)
{
    LARGE_INTEGER t, f;
    QueryPerformanceCounter(&t);
    QueryPerformanceFrequency(&f);
    return 1000.0 * (double)t.QuadPart / (double)f.QuadPart;
}

#ifdef _WIN32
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

#endif

/* The window has our first picture: the old renderer stops drawing. */
static void took_over(void)
{
    static int taken;

    if (taken)
        return;
    taken = 1;
    nv_gpu_set_draw_skip(1);
    InterlockedExchange(&s_alone, 1);
    fprintf(stderr, "[LIVE] only our renderer draws the game now, %ux%u\n", s_width, s_height);
}

#ifdef _WIN32
static unsigned s_last;                 /* the texture named last */

/* Names a filled texture to the game's window. */
static void name_texture(unsigned i)
{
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
    took_over();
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
#endif

#ifdef QPR2_HAS_VULKAN
static jmp_buf s_no_vulkan;

static void vulkan_would_not_start(void)
{
    longjmp(s_no_vulkan, 1);
}

/* Where the recomp's own window code would put the picture. */
static XboxPresentFilter s_window_filter;
static int s_widescreen;

static void place(unsigned window_width, unsigned window_height, unsigned width,
                  unsigned height, int *rect)
{
    XboxPresentRect p = xbox_present_rect((int)window_width, (int)window_height, (int)width,
                                          (int)height, s_widescreen, s_window_filter);
    rect[0] = p.x;
    rect[1] = p.y;
    rect[2] = p.width;
    rect[3] = p.height;
}

#define PANEL_ROOM (320 * 214)     /* the largest is the list of maps (custom_tracks.c) */
static void show_vulkan(void)
{
    static uint32_t panel[PANEL_ROOM];
    VkWindowPicture picture = { 0 };
    uint32_t width, height;

    picture.place = place;
    picture.sharp = s_window_filter != XBOX_PRESENT_LINEAR;
    /* The options screen (options_menu.c) first, then the F2 frame graph. */
    if (Options_Panel(panel, PANEL_ROOM, &width, &height, picture.panel_place) ||
        CustomTracks_Panel(panel, PANEL_ROOM, &width, &height, picture.panel_place) ||
        xbox_FramebufferWindowPanel(panel, PANEL_ROOM, &width, &height, picture.panel_place)) {
        picture.panel = panel;
        picture.panel_width = width;
        picture.panel_height = height;
    }
    if (VkRenderer_Present(&picture)) {
        xbox_FramebufferWindowTakenFrame();
        took_over();
    }
}

/* Vulkan, with the game's window to itself. Returns 0, with the window given
 * back, if any part of that is refused. */
static int open_vulkan(unsigned scale)
{
    static char folder[MAX_PATH];
    const char *vsync = getenv("RECOMP_PRESENT_VSYNC");
    void *window = NULL;
    char *slash;
    unsigned tries;

#ifdef _WIN32
    GetModuleFileNameA(NULL, folder, sizeof folder - 32);
    slash = strrchr(folder, '\\');
#else
    if (readlink("/proc/self/exe", folder, sizeof folder - 32) < 0)
        strcpy(folder, "./");
    slash = strrchr(folder, '/');
#endif
    strcpy(slash ? slash + 1 : folder, "qpr2-vulkan");
    s_window_filter = xbox_present_filter(XBOX_PRESENT_LINEAR);
    s_widescreen = xbox_video_widescreen();
    s_width = 640 * scale;
    s_height = 480 * scale;
#ifdef _WIN32
    if (!LoadLibraryA("vulkan-1.dll")) {    /* the graphics driver's */
        fprintf(stderr, "[LIVE] this PC has no Vulkan\n");
        return 0;
    }
#endif
    if (setjmp(s_no_vulkan)) {
        VkRenderer_CloseWindow();
        xbox_FramebufferWindowGiveBack();
        return 0;
    }
    VkRenderer_Create(scale, folder, vulkan_would_not_start);
    /* our first frame can be ready before the window is */
    for (tries = 0; tries < 1000 && !(window = xbox_FramebufferWindowTake()); tries++)
        Sleep(10);
    if (!window) {
        fprintf(stderr, "[LIVE] the game's window cannot be taken over\n");
        vulkan_would_not_start();
    }
    VkRenderer_OpenWindow(window, !vsync || strcmp(vsync, "0"));
    VkRenderer_SetScenery(Scenery_Open());
    return 1;
}

/* A failure once the game is being drawn ends like Direct3D's: the old renderer
 * takes over. */
static void vulkan_failed(void)
{
    static int closing;

    if (!closing++)             /* closing can itself be refused */
        VkRenderer_CloseWindow();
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
        if (setjmp(s_no_vulkan))
            vulkan_failed();
        VkRenderer_BeginFrame();
        VkRenderer_TakeQuads(frame->data, frame->used);
        while (at + sizeof(CaptureRecord) <= frame->used) {
            const CaptureRecord *r = (const CaptureRecord *)(frame->data + at);
            if (r->type == CAPTURE_SHOT)
                shot = (const char *)(r + 1);
            else
                VkRenderer_Record(r->type, r + 1, r->bytes);
            at += sizeof *r + r->bytes;
        }
        VkRenderer_EndFrame();
        {   /* QPR2_LOAD_SHOT=folder (a test aid): save the first few frames of just four draws */
            static int saved, seen;
            const char *folder = getenv("QPR2_LOAD_SHOT");
            if (folder && VkRenderer_Stats()->draws == 4 && ++seen > 70 && seen % 12 == 0) {
                char path[600];
                snprintf(path, sizeof path, "%s/load%d.bmp", folder, saved++ % 8);
                VkRenderer_Save(path);
            }
        }
        if (shot)
            fprintf(stderr, VkRenderer_Save(shot) ? "[LIVE] saved %s\n" : "[LIVE] cannot write %s\n", shot);
        spent = now_ms() - start;
        show_vulkan();
        return spent;
    }
#endif
#ifdef _WIN32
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
#else
    (void)at;
    (void)shot;
    (void)frame;
    spent = now_ms() - start;
#endif
    return spent;
}

static int compare(const void *a, const void *b)
{
    double d = *(const double *)a - *(const double *)b;
    return d < 0 ? -1 : d > 0;
}

/* ---- smooth motion (smooth.h) ----------------------------------------- */

static double s_due;                    /* when the next picture may be begun */
static Pace s_pace;                     /* which moment it shows */
static int s_moving;                    /* that frame has pictures to come */

static int frame_waiting(void)
{
    return InterlockedCompareExchange(&s_state[s_draw], FULL, FULL) == FULL;
}

static int frames_waiting(void)
{
    unsigned next = (s_draw + 1) % FRAMES;

    return frame_waiting() ? 1 + (InterlockedCompareExchange(&s_state[next], FULL, FULL) == FULL) : 0;
}

static void wait_until(double due)
{
    double left = due - now_ms();
#ifdef _WIN32
    static HANDLE timer;
    LARGE_INTEGER wait;

    if (!timer)
        timer = CreateWaitableTimerExW(NULL, NULL,
            0x00000002 /* CREATE_WAITABLE_TIMER_HIGH_RESOLUTION */, TIMER_ALL_ACCESS);
    wait.QuadPart = -(LONGLONG)(left * 10000.0);
    if (left > 0.1 && timer && SetWaitableTimer(timer, &wait, 0, NULL, NULL, FALSE))
        WaitForSingleObject(timer, 100);
#else
    if (left > 0.1) {
        struct timespec wait = { 0, (long)((left < 100 ? left : 100) * 1e6) };
        nanosleep(&wait, NULL);
    }
#endif
}

/* QPR2_SMOOTH_DUMP=folder (a test aid): when a file named "go" appears there, save
 * five pictures of each of the next 16 game frames, at 0, 1/4, 1/2, 3/4 and all of
 * the way to it, as fNN_K.bmp, so the blending can be looked at. Needs Vulkan. */
static void dump_pictures(void)
{
#ifdef QPR2_HAS_VULKAN
    static int left = -1, total = 16;
    static const char *folder;
    char path[600];
    int k;
    FILE *go;

    if (left < 0) {
        folder = getenv("QPR2_SMOOTH_DUMP");
        left = folder && *folder ? 0 : -2;
    }
    if (left == -2 || !s_vulkan)
        return;
    if (!left) {        /* waits for a file named "go" in the folder, or for QPR2_SMOOTH_DUMP_AFTER seconds */
        static double began;
        const char *after = getenv("QPR2_SMOOTH_DUMP_AFTER");

        if (!began) {
            began = now_ms();
#ifdef _WIN32
            CreateDirectoryA(folder, NULL);
#else
            mkdir(folder, 0755);
#endif
        }
        snprintf(path, sizeof path, "%s/go", folder);
        go = fopen(path, "rb");
        if (go) {
            fclose(go);
            remove(path);
        } else if (!after || atoi(after) <= 0 || now_ms() - began < 1000.0 * atoi(after)) {
            return;
        }
        total = getenv("QPR2_SMOOTH_DUMP_FRAMES") ? atoi(getenv("QPR2_SMOOTH_DUMP_FRAMES")) : 16;
        left = total;
    }
    left--;
    for (k = 0; k < 4; k++) {
        const CaptureFrame *picture = Smooth_Picture(k / 4.0f);
        if (picture && draw_frame(picture) >= 0) {
            snprintf(path, sizeof path, "%s/f%03d_%d.bmp", folder, total - 1 - left, k);
            VkRenderer_Save(path);
        }
    }
    if (!left)
        left = -2;
#endif
}

/* Draws the picture that is due, if any: -1 if none, else as draw_frame. */
static double smooth_picture(unsigned rate)
{
    double now = now_ms(), gap = 1000.0 / rate, part, moment;
    const CaptureFrame *picture;
    int fresh = frame_waiting();

    if ((!fresh && !s_moving) || now < s_due - 0.3)
        return -1;
    moment = Pace_Moment(&s_pace, now);
    fresh = Pace_Next(&s_pace, moment, frames_waiting());
    if (fresh) {
        Pace_Took(&s_pace, s_sent[s_draw]);
        Smooth_Take(&s_frames[s_draw]);
        dump_pictures();
        InterlockedExchange(&s_state[s_draw], EMPTY);
        s_draw = (s_draw + 1) % FRAMES;
    }
    part = Pace_Part(&s_pace, moment);
    s_moving = part < 1.0;
    {   /* QPR2_SMOOTH_LOG=1: how evenly the pictures follow the game's frames. */
        static int on = -1, frames, pictures, held, early, late, total;
        static double last = 0, worst_gap, drawn_at;
        static int bucket[4];
        if (on < 0)
            on = getenv("QPR2_SMOOTH_LOG") != NULL;
        if (on) {
            if (fresh) {                /* how far the last frame had got when this came */
                bucket[last < 0.5 ? 0 : last < 0.8 ? 1 : last < 1.0 ? 2 : 3]++;
                frames++;
            }
            if (part >= 1.0)
                held++;                 /* nothing new to show yet: the same again */
            if (drawn_at && now - drawn_at > worst_gap)
                worst_gap = now - drawn_at;
            drawn_at = now;
            last = part;
            pictures++;
            if (++total % 600 == 0) {
                fprintf(stderr, "[PACE] %d game frames, %d pictures; the last frame had got to <.5: %d, "
                        ".5-.8: %d, .8-1: %d, over 1: %d; %d pictures repeated; longest gap %.1f ms\n",
                        frames, pictures, bucket[0], bucket[1], bucket[2], bucket[3], held, worst_gap);
                frames = pictures = held = early = late = 0;
                bucket[0] = bucket[1] = bucket[2] = bucket[3] = 0;
                worst_gap = 0;
            }
        }
    }
    {   /* QPR2_SMOOTH_LOG=5: every picture of a stretch: was a new game frame taken, how far on it
         * is, and the time since the last picture. Motion that goes back shows as a part that falls
         * inside one game frame, or a frame taken when the last one was far from done. */
        static int on = -1, number;
        static double before_ms;
        if (on < 0)
            on = getenv("QPR2_SMOOTH_LOG") && !strcmp(getenv("QPR2_SMOOTH_LOG"), "5");
        if (on && ++number > 1200 && number <= 1500)
            fprintf(stderr, "[SEQ] #%d %s part %.2f after %.1f ms\n", number, fresh ? "NEW" : "   ", part, now - before_ms);
        before_ms = now;
    }
    s_due += gap;
    if (s_due < now)
        s_due = now + gap;
    picture = Smooth_Picture((float)part);
    return picture ? draw_frame(picture) : -1;
}

static volatile LONG s_made;             /* frames of the game's since the log last said */

static DWORD WINAPI draw_thread(LPVOID unused)
{
    static double ms[SAMPLES];
    const char *asked = getenv("QPR2_LIVE_SCALE");
    unsigned scale, samples = 0, shown = 0, skipped = 0, output, title_shown = 0;
    int smoothing;
    double since, showing = 0, title_since = now_ms();
#ifdef _WIN32
    MSG message;
#endif

    (void)unused;
#ifdef _WIN32
    CoInitializeEx(NULL, COINIT_MULTITHREADED);
#endif
    /* In the game's window, the launcher's resolution setting counts too. */
    if (!asked && set("QPR2_LIVE_ONLY"))
        asked = getenv("RECOMP_RENDER_SCALE");
    scale = asked && atoi(asked) >= 1 && atoi(asked) <= 8 ? (unsigned)atoi(asked) : 2;
#ifdef QPR2_HAS_VULKAN
#ifdef _WIN32
    if (set("QPR2_LIVE_ONLY") && getenv("QPR2_RENDERER") && !strcmp(getenv("QPR2_RENDERER"), "vulkan")) {
#else
    if (set("QPR2_LIVE_ONLY")) {        /* Vulkan is the only one here */
#endif
        if (open_vulkan(scale))
            InterlockedExchange(&s_vulkan, 1);
        else
            fprintf(stderr, "[LIVE] Vulkan would not start\n");
    }
#endif
    if (!s_vulkan) {
#ifdef _WIN32
        if (set("QPR2_LIVE_ONLY"))
            open_shared(scale);
        else
            open_window();
        make_copier();
        Renderer_Create(s_device, s_context, scale, fail);
#else
        (void)scale;
        fail();
#endif
    }
    fprintf(stderr, "[LIVE] drawing with %s\n", s_vulkan ? "Vulkan" : "Direct3D 11");
    InterlockedExchange(&s_direct3d, !s_vulkan && set("QPR2_LIVE_ONLY"));
    /* Only Vulkan puts a picture on screen without the game's own flip. */
    output = s_vulkan ? (unsigned)Rates_Output() : 0;
    if (output)
        fprintf(stderr, "[LIVE] smooth motion up to %u pictures a second\n", output);
    Pace_Start(&s_pace);
    since = now_ms();
    for (;;) {
        if (s_vulkan && Rates_Output() && output != (unsigned)Rates_Output()) {     /* the options screen can change it */
            output = (unsigned)Rates_Output();
            Smooth_Forget();
            Pace_Start(&s_pace);
            s_moving = 0;
        }
        smoothing = output > 60;            /* at 60 the game's own frames are shown as they come */
        if (smoothing && (s_moving || frame_waiting()))
            wait_until(s_due);
#ifdef _WIN32
        else
            MsgWaitForMultipleObjects(1, &s_ready, FALSE, 100, QS_ALLINPUT);
        while (PeekMessageA(&message, NULL, 0, 0, PM_REMOVE)) {
            TranslateMessage(&message);
            DispatchMessageA(&message);
        }
#else
        else
            WaitForSingleObject(s_ready, 100);
#endif
        for (;;) {
            double start = now_ms(), spent;
            if (smoothing) {
                if ((spent = smooth_picture(output)) < 0)
                    break;
            } else {
                if (!frame_waiting())
                    break;
                spent = draw_frame(&s_frames[s_draw]);
            }
            showing += now_ms() - start - spent;
            if (samples < SAMPLES)
                ms[samples++] = spent;
            shown++;
            title_shown++;
#if defined(QPR2_HAS_VULKAN) && defined(_WIN32)
            skipped += (s_vulkan ? VkRenderer_Stats() : Renderer_Stats())->skipped;
#elif defined(QPR2_HAS_VULKAN)
            skipped += VkRenderer_Stats()->skipped;
#else
            skipped += Renderer_Stats()->skipped;
#endif
            if (smoothing)
                break;                  /* one picture, then wait again */
            InterlockedExchange(&s_state[s_draw], EMPTY);
            s_draw = (s_draw + 1) % FRAMES;
        }
        if (now_ms() - title_since >= 1000) {
            /* The window's own title counts the game's frames, which stay at 60
             * when the pictures are smoothed; this counts the ones shown. */
            char title[200];
            snprintf(title, sizeof title, "ATV Quad Power Racing 2 | FPS: %.0f | game: %d",
                     title_shown * 1000.0 / (now_ms() - title_since),
                     Rates_Output() ? 60 : Rates_Frame() ? Rates_Frame() : 60);
#ifdef QPR2_HAS_VULKAN
            if (s_vulkan)
                VkRenderer_SetTitle(title);
#endif
#ifdef _WIN32
            if (s_window)
                SetWindowTextA(s_window, title);
#endif
            title_shown = 0;
            title_since = now_ms();
        }
        if (now_ms() - since >= 5000 && samples) {
            qsort(ms, samples, sizeof *ms, compare);
            fprintf(stderr, "[LIVE] drew %u frames in %.1f s; drawing median %.2f ms, 95th %.2f ms,"
                    " worst %.2f ms, showing %.2f ms on average; %u draws skipped\n", shown, (now_ms() - since) / 1000.0,
                    ms[samples / 2], ms[samples * 95 / 100], ms[samples - 1], showing / shown, skipped);
#ifdef QPR2_HAS_VULKAN
            if (s_vulkan)       /* which of the three is the slow one: the picture above, the card, or the game itself */
                fprintf(stderr, "[LIVE] the graphics card took %.2f ms for the last picture; the game made %.0f frames a second\n",
                        VkRenderer_GpuMs(), InterlockedExchange(&s_made, 0) * 1000.0 / (now_ms() - since));
#endif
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
    s_sent[frame - s_frames] = now_ms();
    InterlockedIncrement(&s_made);
    InterlockedExchange(&s_state[frame - s_frames], FULL);
    s_fill = (s_fill + 1) % FRAMES;
    SetEvent(s_ready);
}
