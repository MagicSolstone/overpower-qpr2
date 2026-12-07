/* Compare the decompiled graphics layer with the original machine code.
 *
 * Usage: gfx_oracle path\to\default.xbe      (32-bit build)
 *
 * The game is mapped at its real Xbox addresses, so its global variables work.
 * Every library function it can reach is replaced by a recorder. For each
 * random case the original and the C version start from the same memory, and
 * both the resulting memory and the list of library calls must match. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <windows.h>
#include "d3d.h"
#include "gfx.h"

ptrdiff_t g_xbox_mem_offset = 0;

#define IMAGE_LOW  0x00010000u
#define IMAGE_HIGH 0x00210000u
#define CASES 20000

/* The game needs the addresses from 0x11000 up; gfx_space.asm reserves them. */
extern uint8_t game_space[];
#define GAME_SPACE_SIZE 0x200000u

/* ---- recorders ------------------------------------------------------- */

static uint32_t calls[256];
static int used;

static void record(int id, int count, const uint32_t *args)
{
    if (used + count + 1 > 256)
        exit(3);
    calls[used++] = (uint32_t)id;
    memcpy(calls + used, args, count * sizeof *args);
    used += count;
}

#define RECORD(id, ...) do { \
    const uint32_t a_[] = { __VA_ARGS__ }; \
    record(id, (int)(sizeof a_ / sizeof a_[0]), a_); \
} while (0)

/* Called by the decompiled C. */
void D3DDevice_SetRenderState_Simple(uint32_t c, uint32_t v) { RECORD(1, c, v); }
void D3DDevice_SetRenderState_StencilEnable(uint32_t v) { RECORD(2, v); }
void D3DDevice_SetRenderState_StencilFail(uint32_t v) { RECORD(3, v); }
void D3DDevice_SetTexture(uint32_t s, uint32_t t) { RECORD(4, s, t); }
void D3DDevice_SetPalette(uint32_t s, uint32_t p) { RECORD(5, s, p); }
void D3DDevice_SetViewport(const Viewport *v)
{
    RECORD(6, v->x, v->y, v->width, v->height, v->min_z, v->max_z);
}
void D3DDevice_Clear(uint32_t n, uint32_t r, uint32_t f, uint32_t c, uint32_t z, uint32_t s)
{
    RECORD(7, n, r, f, c, z, s);
}
void D3DDevice_SetSwapCallback(uint32_t f) { RECORD(8, f); }

/* Called by the original code, with the original calling conventions. */
static void __fastcall x_simple(uint32_t c, uint32_t v) { D3DDevice_SetRenderState_Simple(c, v); }
static void __stdcall x_stencil_enable(uint32_t v) { D3DDevice_SetRenderState_StencilEnable(v); }
static void __stdcall x_stencil_fail(uint32_t v) { D3DDevice_SetRenderState_StencilFail(v); }
static void __stdcall x_texture(uint32_t s, uint32_t t) { D3DDevice_SetTexture(s, t); }
static void __stdcall x_palette(uint32_t s, uint32_t p) { D3DDevice_SetPalette(s, p); }
static void __stdcall x_viewport(const Viewport *v) { D3DDevice_SetViewport(v); }
static void __stdcall x_clear(uint32_t n, uint32_t r, uint32_t f, uint32_t c, uint32_t z, uint32_t s)
{
    D3DDevice_Clear(n, r, f, c, z, s);
}
static void __stdcall x_swap_callback(uint32_t f) { D3DDevice_SetSwapCallback(f); }

static void redirect(uint32_t address, void *target)
{
    uint8_t *code = (uint8_t *)(uintptr_t)address;
    code[0] = 0xE9;                                     /* jmp rel32 */
    *(uint32_t *)(code + 1) = (uint32_t)(uintptr_t)target - (address + 5);
}

/* ---- the image ------------------------------------------------------- */

static void load(const char *path)
{
    static uint8_t file[4 * 1024 * 1024];
    FILE *f = fopen(path, "rb");
    size_t size = f ? fread(file, 1, sizeof file, f) : 0;
    uint32_t base, count, headers, i;

    if (!f || size < 0x1000) {
        fprintf(stderr, "cannot read %s\n", path);
        exit(2);
    }
    fclose(f);
    base = *(uint32_t *)(file + 0x104);
    count = *(uint32_t *)(file + 0x11C);
    headers = *(uint32_t *)(file + 0x120) - base;
    for (i = 0; i < count; i++) {
        const uint32_t *h = (const uint32_t *)(file + headers + i * 56);
        uint32_t va = h[1], raw = h[3], raw_size = h[4];
        if (va >= IMAGE_LOW && va + raw_size <= IMAGE_HIGH)
            memcpy((void *)(uintptr_t)va, file + raw, raw_size);
    }
    redirect(0x00193BC0, (void *)x_simple);
    redirect(0x00193370, (void *)x_stencil_enable);
    redirect(0x00193400, (void *)x_stencil_fail);
    redirect(0x00195F00, (void *)x_texture);
    redirect(0x001960C0, (void *)x_palette);
    redirect(0x00195D90, (void *)x_viewport);
    redirect(0x001985B0, (void *)x_clear);
    redirect(0x001963F0, (void *)x_swap_callback);
    FlushInstructionCache(GetCurrentProcess(), NULL, 0);
}

/* ---- cases ----------------------------------------------------------- */

/* Memory the functions may change. */
static const struct { uint32_t low, high; } ranges[] = {
    { 0x001A2E00, 0x001A5400 }, { 0x001CF100, 0x001CF200 }, { 0x001DC000, 0x001DF000 }
};
#define RANGE_COUNT 3
#define STATE_SIZE (0x2600 + 0x100 + 0x3000)

static void copy_state(uint8_t *to, const uint8_t *from)
{
    int r;
    for (r = 0; r < RANGE_COUNT; r++) {
        size_t n = ranges[r].high - ranges[r].low;
        uint8_t *live = (uint8_t *)(uintptr_t)ranges[r].low;
        if (to) { memcpy(to, live, n); to += n; }
        else    { memcpy(live, from, n); from += n; }
    }
}

static uint32_t random32(void)
{
    static uint32_t s = 0x9E3779B9u;
    s ^= s << 13;
    s ^= s >> 17;
    s ^= s << 5;
    return s;
}

/* Mostly values the code compares against, so both branches are taken. */
static uint32_t pick(void)
{
    static const uint32_t common[] = { 0, 0, 0, 1, 1, 4, 0x302, 0x304, 0x305,
        0x8001, 0x8002, 0x8006, 0x800B, 0xF006, 0xFFFFFFFFu };
    uint32_t i = random32() % 18;
    return i < 15 ? common[i] : random32();
}

static uint32_t textures[4][16], palettes[4][4];

static uint32_t pick_texture(void)
{
    uint32_t i = random32() % 5;
    return i < 4 ? (uint32_t)(uintptr_t)textures[i] : 0;
}

static uint32_t pick_palette(void)
{
    uint32_t i = random32() % 5;
    return i < 4 ? (uint32_t)(uintptr_t)palettes[i] : 0;
}

static void scramble(void)
{
    static const uint32_t globals[] = {
        LIB_DIRTY_FLAGS, GFX_MISSED_VBLANK_TOTAL, GFX_ALPHABLENDENABLE,
        GFX_STENCILFUNC, GFX_BLENDOP, GFX_STENCILENABLE, GFX_STATE_526C,
        GFX_STENCILREF, GFX_ALPHAREF_WANTED, GFX_ALPHAREF, GFX_SRCBLEND,
        GFX_CLEAR_RECT, GFX_CLEAR_RECT + 4, GFX_CLEAR_RECT + 8, GFX_CLEAR_RECT + 12,
        GFX_STAGE0_ALPHA_READY, GFX_STAGE0_ALPHAOP, GFX_DESTBLEND, GFX_STATE_5268,
        GFX_SWAP_TIME_LEFT, GFX_SWAP_MISSED_VBLANKS, GFX_SWAP_CALLBACK_SET,
        GFX_CLEAR_COLOUR, LIB_RS_ALPHABLENDENABLE, LIB_RS_ALPHAREF, LIB_RS_SRCBLEND,
        LIB_RS_DESTBLEND, LIB_RS_BLENDOP
    };
    int i, j;

    for (i = 0; i < (int)(sizeof globals / sizeof globals[0]); i++)
        *(uint32_t *)(uintptr_t)globals[i] = pick();
    for (i = 0; i < 4; i++) {
        *(uint32_t *)(uintptr_t)(GFX_TEXTURE_COLOROP + i * 4) = pick();
        *(uint32_t *)(uintptr_t)(GFX_TEXTURE + i * 4) = pick_texture();
        *(uint32_t *)(uintptr_t)(GFX_PALETTE + i * 4) = pick_palette();
        for (j = 0; j < 16; j++)
            textures[i][j] = pick();
        textures[i][5] = pick_palette();                /* +0x14 */
        for (j = 0; j < 4; j++)
            palettes[i][j] = pick();
    }
}

typedef void (*any_fn)(void);
typedef uint32_t (*call3_fn)(uint32_t, uint32_t, uint32_t);

enum kind { PLAIN, THREE_VALUES, STAGE_VALUE, STAGE_PALETTE, STAGE_TEXTURE,
            SWAP_DATA, RETURNS };

static const struct test {
    const char *name;
    uint32_t address;
    any_fn ours;
    enum kind kind;
} tests[] = {
#define T(address, name, kind) { #name, address, (any_fn)name, kind }
    T(0x000E3BD0, Gfx_OnSwap, SWAP_DATA),
    T(0x000E3C00, Gfx_GetSwapTimeLeft, RETURNS),
    T(0x000E3C20, Gfx_SetState526C, THREE_VALUES),
    T(0x000E3C50, Gfx_SetTextureColorOp, STAGE_VALUE),
    T(0x000E3C80, Gfx_SetStencilEnable, THREE_VALUES),
    T(0x000E3CA0, Gfx_SetStencilFunc, THREE_VALUES),
    T(0x000E3CD0, Gfx_SetStencilRef, THREE_VALUES),
    T(0x000E3D00, Gfx_SetStencilOps, THREE_VALUES),
    T(0x000E3F20, Gfx_Clear, THREE_VALUES),
    T(0x000E3F60, Gfx_SetViewportInset, THREE_VALUES),
    T(0x000E48A0, Gfx_SetPalette, STAGE_PALETTE),
    T(0x000E4C60, Gfx_EnableState5268, THREE_VALUES),
    T(0x000E4CA0, Gfx_DisableState5268, THREE_VALUES),
    T(0x000E4D80, Gfx_InstallSwapCallback, PLAIN),
    T(0x000E6A00, Gfx_SetTexture, STAGE_TEXTURE),
    T(0x000E73E0, Gfx_Blend_One_One, PLAIN),
    T(0x000E74D0, Gfx_Blend_Zero_SrcAlpha, PLAIN),
    T(0x000E75D0, Gfx_Blend_One_One_RevSubtract, PLAIN),
    T(0x000E76C0, Gfx_Blend_SrcAlpha_One_RevSubtract, PLAIN),
    T(0x000E77B0, Gfx_Blend_One_SrcAlpha, PLAIN),
    T(0x000E78A0, Gfx_Blend_Zero_One, PLAIN),
    T(0x000E7990, Gfx_Blend_Constant_InvConstant, PLAIN),
    T(0x000E7A90, Gfx_Blend_Constant_One, PLAIN),
    T(0x000E7B80, Gfx_Blend_DstAlpha_One, PLAIN),
    T(0x000E7C70, Gfx_Blend_InvDstAlpha_One, PLAIN),
    T(0x000E7D60, Gfx_Blend_SrcAlpha_One_AddSigned, PLAIN),
};

/* All are cdecl, so passing more arguments than a function reads is harmless. */
static uint32_t run(any_fn fn, enum kind kind, const uint32_t *a)
{
    if (kind == RETURNS)
        return ((uint32_t (*)(void))fn)();
    ((call3_fn)fn)(a[0], a[1], a[2]);
    return 0;
}

static int test_all(void)
{
    static uint8_t before[STATE_SIZE], theirs[STATE_SIZE], ours[STATE_SIZE];
    static uint32_t their_calls[256], swap[4];
    int t, n, i, failed = 0;

    for (t = 0; t < (int)(sizeof tests / sizeof tests[0]); t++) {
        const struct test *test = &tests[t];
        for (n = 0; n < CASES; n++) {
            uint32_t a[3], their_result, our_result;
            int their_used;

            scramble();
            for (i = 0; i < 3; i++)
                a[i] = pick();
            if (test->kind == STAGE_VALUE || test->kind == STAGE_PALETTE ||
                test->kind == STAGE_TEXTURE)
                a[0] = random32() % 4;
            if (test->kind == STAGE_PALETTE)
                a[1] = pick_palette();
            if (test->kind == STAGE_TEXTURE)
                a[1] = pick_texture();
            if (test->kind == SWAP_DATA) {
                for (i = 0; i < 4; i++)
                    swap[i] = pick();
                a[0] = (uint32_t)(uintptr_t)swap;
            }

            copy_state(before, NULL);
            used = 0;
            their_result = run((any_fn)(uintptr_t)test->address, test->kind, a);
            copy_state(theirs, NULL);
            their_used = used;
            memcpy(their_calls, calls, sizeof calls);

            copy_state(NULL, before);
            used = 0;
            our_result = run(test->ours, test->kind, a);
            copy_state(ours, NULL);

            if (their_result != our_result || their_used != used ||
                memcmp(their_calls, calls, used * sizeof *calls) ||
                memcmp(theirs, ours, STATE_SIZE)) {
                printf("MISMATCH %-36s case %d\n", test->name, n);
                failed++;
                break;
            }
        }
        if (n == CASES)
            printf("match    %-36s %d cases\n", test->name, CASES);
    }
    printf("%d of %d graphics functions match\n", t - failed, t);
    return failed ? 1 : 0;
}

int main(int argc, char **argv)
{
    if (argc != 2) {
        fprintf(stderr, "usage: gfx_oracle default.xbe\n");
        return 2;
    }
    setvbuf(stdout, NULL, _IONBF, 0);
    if ((uintptr_t)game_space > 0x00011000u ||
        (uintptr_t)game_space + GAME_SPACE_SIZE < IMAGE_HIGH) {
        fprintf(stderr, "test is not linked over the game's addresses\n");
        return 2;
    }
    {
        DWORD old;
        if (!VirtualProtect(game_space, GAME_SPACE_SIZE, PAGE_EXECUTE_READWRITE, &old))
            return 2;
    }
    load(argv[1]);
    return test_all();
}
