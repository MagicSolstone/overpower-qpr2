/* Connects the decompiled C to the running recomp.
 *
 * Recompiled callers pass arguments on the emulated Xbox stack and in emulated
 * registers. Each adapter reads them, calls the plain C function, sets the
 * return value and pops the stack exactly as the original `ret` did. */
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "../render/host.h"
#define RECOMP_GENERATED_CODE
#include "recomp/gen/recomp_types.h"
#include "game.h"
#include "gfx.h"
#include "mesh.h"
#include "recomp/gen/recomp_funcs.h"
#include "rates.h"
#include "timing.h"
#include "custom_tracks.h"
#include "own_ground.h"
#include "../render/cameras.h"
#include "physics.h"

void qpr2_trace_position(const char *what, uint32_t object, const float *at);
void qpr2_trace_racers(const char *label, const uint32_t *objects, unsigned count);
int qpr2_tracing(void);
int xbox_overlay_has(const char *relative);     /* runtime: kernel_path.c */
uint32_t xbox_HeapAlloc(uint32_t size, uint32_t alignment);

#define GUEST(type, address) ((type *)XBOX_PTR(address))
#define ARG(n) MEM32(g_esp + 4u + 4u * (n))     /* n-th stack argument */
#define RETURN(arg_bytes) (g_esp += 4u + (arg_bytes))

/* One line per function the first time the game calls it: proof it is in use. */
#define FIRST_CALL(name) do { \
    static int seen; \
    if (!seen) { seen = 1; fprintf(stderr, "[DECOMP] first call: %s\n", name); } \
} while (0)

void decomp_0011B510(void)
{
    FIRST_CALL("MeshPart_Draw");
    MeshPart_Draw(GUEST(const MeshPart, g_ecx));
    RETURN(0);
}

void decomp_000CE420(void)
{
    uint32_t out = ARG(0);
    FIRST_CALL("Vec3_Rotate");
    Vec3_Rotate(GUEST(Vec3, out), GUEST(const Vec3, ARG(1)), GUEST(const Mat3, ARG(2)));
    g_eax = out;
    RETURN(0);
}

void decomp_000CE480(void)
{
    uint32_t out = ARG(0);
    FIRST_CALL("Vec3_InverseRotate");
    Vec3_InverseRotate(GUEST(Vec3, out), GUEST(const Mat3, ARG(1)), GUEST(const Vec3, ARG(2)));
    g_eax = out;
    RETURN(0);
}

void decomp_00019480(void)
{
    FIRST_CALL("Box_Merge");
    Box_Merge(GUEST(Box, g_ecx), GUEST(const Box, ARG(0)));
    RETURN(4);
}

void decomp_00019580(void)
{
    FIRST_CALL("Box_AddSphere");
    Box_AddSphere(GUEST(Box, g_ecx), GUEST(const Vec3, ARG(0)), MEMF(g_esp + 8u));
    RETURN(8);
}

void decomp_0003FAA0(void)
{
    uint32_t value = ARG(0);
    FIRST_CALL("Float_Wrap");
    Float_Wrap(GUEST(float, value), GUEST(const float, ARG(1)), GUEST(const float, ARG(2)));
    g_eax = value;
    RETURN(0);
}

void decomp_000E12E0(void)
{
    FIRST_CALL("Str_Compare");
    g_eax = (uint32_t)Str_Compare(GUEST(const char, ARG(0)), GUEST(const char, ARG(1)));
    RETURN(0);
}

void decomp_000E1310(void)
{
    uint32_t dst = ARG(0);
    FIRST_CALL("Str_Copy");
    Str_Copy(GUEST(char, dst), GUEST(const char, ARG(1)));
    g_eax = dst;
    RETURN(0);
}

/* Graphics layer. All are cdecl: the caller removes the arguments. */
#define ADAPTER(address, name, expression) \
    void decomp_##address(void) { FIRST_CALL(#name); expression; RETURN(0); }

ADAPTER(000E3BD0, Gfx_OnSwap,
        Gfx_OnSwap(GUEST(const SwapData, ARG(0))))
ADAPTER(000E3C00, Gfx_GetSwapTimeLeft,
        g_eax = Gfx_GetSwapTimeLeft())
ADAPTER(000E3C20, Gfx_SetState526C,
        Gfx_SetState526C(ARG(0)))
ADAPTER(000E3C50, Gfx_SetTextureColorOp,
        Gfx_SetTextureColorOp(ARG(0), ARG(1)))
ADAPTER(000E3C80, Gfx_SetStencilEnable,
        Gfx_SetStencilEnable(ARG(0)))
ADAPTER(000E3CA0, Gfx_SetStencilFunc,
        Gfx_SetStencilFunc(ARG(0)))
ADAPTER(000E3CD0, Gfx_SetStencilRef,
        Gfx_SetStencilRef(ARG(0)))
ADAPTER(000E3D00, Gfx_SetStencilOps,
        Gfx_SetStencilOps(ARG(0), ARG(1), ARG(2)))
ADAPTER(000E3F20, Gfx_Clear,
        Gfx_Clear(ARG(0)))
ADAPTER(000E3F60, Gfx_SetViewportInset,
        Gfx_SetViewportInset(ARG(0)))
ADAPTER(000E48A0, Gfx_SetPalette,
        Gfx_SetPalette(ARG(0), ARG(1)))
ADAPTER(000E4C60, Gfx_EnableState5268,
        Gfx_EnableState5268(ARG(0)))
ADAPTER(000E4CA0, Gfx_DisableState5268,
        Gfx_DisableState5268(ARG(0)))
ADAPTER(000E4D80, Gfx_InstallSwapCallback,
        Gfx_InstallSwapCallback())
ADAPTER(000E6A00, Gfx_SetTexture,
        Gfx_SetTexture(ARG(0), ARG(1)))
ADAPTER(000E73E0, Gfx_Blend_One_One,
        Gfx_Blend_One_One())
ADAPTER(000E74D0, Gfx_Blend_Zero_SrcAlpha,
        Gfx_Blend_Zero_SrcAlpha())
ADAPTER(000E75D0, Gfx_Blend_One_One_RevSubtract,
        Gfx_Blend_One_One_RevSubtract())
ADAPTER(000E76C0, Gfx_Blend_SrcAlpha_One_RevSubtract,
        Gfx_Blend_SrcAlpha_One_RevSubtract())
ADAPTER(000E77B0, Gfx_Blend_One_SrcAlpha,
        Gfx_Blend_One_SrcAlpha())
ADAPTER(000E78A0, Gfx_Blend_Zero_One,
        Gfx_Blend_Zero_One())
ADAPTER(000E7990, Gfx_Blend_Constant_InvConstant,
        Gfx_Blend_Constant_InvConstant())
ADAPTER(000E7A90, Gfx_Blend_Constant_One,
        Gfx_Blend_Constant_One())
ADAPTER(000E7B80, Gfx_Blend_DstAlpha_One,
        Gfx_Blend_DstAlpha_One())
ADAPTER(000E7C70, Gfx_Blend_InvDstAlpha_One,
        Gfx_Blend_InvDstAlpha_One())
ADAPTER(000E7D60, Gfx_Blend_SrcAlpha_One_AddSigned,
        Gfx_Blend_SrcAlpha_One_AddSigned())

void Timer_Update(uint32_t timer)
{
    g_ecx = timer;
    g_esp -= 4;                 /* placeholder return address */
    MEM32(g_esp) = 0;
    sub_000F5980();
}

/* Does a file exist? The game looks in its archive, then lists the disc folder.
 * A file only a mod has (a new model or texture) is in neither, so the mod
 * folders are asked first. */
void decomp_000F67C0(void)
{
    uint32_t path = ARG(0);
    uint32_t found;
    FIRST_CALL("File_Exists");

    found = (uint32_t)xbox_overlay_has(GUEST(const char, path));
    if (!found) {
        g_esp -= 8;             /* argument, placeholder return address */
        MEM32(g_esp + 4) = path;
        MEM32(g_esp) = 0;
        sub_000F5D60();         /* in the archive? */
        g_esp += 4;
        found = g_eax != 0;
    }
    if (!found && MEM32(0x001CF180) != 2) {
        g_esp -= 12;            /* drive letter (0: D:), path, return address */
        MEM32(g_esp + 8) = 0;
        MEM32(g_esp + 4) = path;
        MEM32(g_esp) = 0;
        sub_00115BB0();         /* on the disc itself? */
        g_esp += 8;
        found = g_eax != 0;
    }
    g_eax = found;
    RETURN(0);
}

/* A PC setting, off unless chosen: QPR2_VIEW_DISTANCE multiplies how far each
 * track is drawn (its mDrawDistance; the fog is measured in it, and moves too).
 * Set again whenever the game's copy changes, as when it reads a custom track. */
static float view_times(void)
{
    static float times = -1;

    if (times < 0) {
        const char *asked = getenv("QPR2_VIEW_DISTANCE");
        times = asked ? (float)atof(asked) : 0;
        if (times < 0.25f || times > 20.0f)
            times = 0;
    }
    return times;
}

/* Calls a game function that takes up to two stack arguments and returns in eax. */
static uint32_t call2(void (*fn)(void), uint32_t a, uint32_t b)
{
    g_esp -= 12;                /* two arguments, placeholder return address */
    MEM32(g_esp + 8) = b;
    MEM32(g_esp + 4) = a;
    MEM32(g_esp) = 0;
    fn();
    g_esp += 8;
    return g_eax;
}

static float scenery_times(void)
{
    static float times = -1;

    if (times < 0) {
        const char *asked = getenv("QPR2_SCENERY_DETAIL");
        times = asked ? (float)atof(asked) : 1.0f;
        if (times < 1.0f || times > 10.0f)
            times = 1.0f;
    }
    return times;
}

/* 0x000957A0: reads InstanceInfo.txt (the path is at 0x001CCBB4) into a list of
 * 0x68 byte entries, newest first, one per INSTANCE: +0x00 name, +0x40 name
 * length + 4, +0x44 LODMIN, +0x48 LODMAX, +0x4C one over LODRANGE, +0x50
 * ENVLODMIN, +0x54 ENVLODMAX, +0x58 OFFDIST, +0x5C BLENDOFFDIST, +0x60 flags,
 * +0x64 next. Arguments: where the list head goes, and where the count goes.
 * Written out in C so the distances can be stretched (QPR2_SCENERY_DETAIL: how
 * far each level of detail reaches and where an object stops being drawn). */
void decomp_000957A0(void)
{
    uint32_t head = ARG(0), count = ARG(1), path = G32(0x001CCBB4);
    uint32_t buf, end, cursor, token, node, len;
    float times = scenery_times();
    FIRST_CALL("InstanceInfo_Load");

    MEM32(count) = 0;
    MEM32(head) = 0;
    if (!call2(sub_000F67C0, path, 0)) {
        RETURN(0);
        return;
    }
    buf = call2(sub_000F7090, path, 1);
    end = buf + MEM32(0x001DEFB8);
    g_esp -= 8;                 /* the reading position and the current word */
    cursor = g_esp;
    token = g_esp + 4;
    MEM32(cursor) = buf;
    while (MEM32(cursor) < end) {
        const char *word;
        call2(sub_000DC7E0, cursor, token);
        word = GUEST(const char, MEM32(token));
#define IS(string_address) (call2(sub_000E1270, MEM32(token), (string_address)) == 0)
        if (IS(0x001BD928)) {                           /* INSTANCE */
            node = call2(sub_0012B267, 0x68, 0);   /* the game's own allocator: it frees them */
            MEM8(node) = 0;
            MEM32(node + 0x48) = 4;
            MEM32(node + 0x54) = 2;
            MEMF(node + 0x4C) = 0.05f;
            MEM32(node + 0x58) = 0;
            MEM32(node + 0x5C) = 0;
            MEM32(node + 0x60) = 0;
            MEM32(node + 0x44) = 1;
            MEM32(node + 0x50) = 1;
            MEM32(node + 0x64) = MEM32(head);
            MEM32(head) = node;
            MEM32(count) += 1;
            call2(sub_000DC7E0, cursor, token);
            len = call2(sub_001025F0, MEM32(token), 0);
            snprintf(GUEST(char, node), 0x40, "%s", GUEST(const char, MEM32(token)));
            MEM32(node + 0x40) = len + 4;
        } else if (IS(0x001BD918)) {                    /* LODMIN */
            call2(sub_000DC8E0, cursor, MEM32(head) + 0x44);
        } else if (IS(0x001BD910)) {                    /* LODMAX */
            call2(sub_000DC8E0, cursor, MEM32(head) + 0x48);
        } else if (IS(0x001BD904)) {                    /* ENVLODMIN */
            call2(sub_000DC8E0, cursor, MEM32(head) + 0x50);
        } else if (IS(0x001BD8F8)) {                    /* ENVLODMAX */
            call2(sub_000DC8E0, cursor, MEM32(head) + 0x54);
        } else if (IS(0x001BD8EC)) {                    /* LODRANGE */
            call2(sub_000DC8A0, cursor, MEM32(head) + 0x4C);
            MEMF(MEM32(head) + 0x4C) = 1.0f / MEMF(MEM32(head) + 0x4C) / times;
        } else if (IS(0x001BD8E4)) {                    /* OFFDIST */
            call2(sub_000DC8A0, cursor, MEM32(head) + 0x58);
            MEMF(MEM32(head) + 0x58) *= times;
        } else if (IS(0x001BD8D4)) {                    /* BLENDOFFDIST */
            call2(sub_000DC8A0, cursor, MEM32(head) + 0x5C);
            MEMF(MEM32(head) + 0x5C) *= times;
        } else if (IS(0x001BD8C4)) {                    /* TESSELATE_HIGH */
            MEM32(MEM32(head) + 0x60) |= 0x100;
        } else if (IS(0x001BD8C0)) {                    /* END */
            break;
        }
#undef IS
        (void)word;
    }
    if (times > 1.0f)
        fprintf(stderr, "[SCENERY] detail x%.1f: %u entries\n", times, MEM32(count));
    g_esp += 8;
    call2(sub_000F6CC0, buf, 0);
    RETURN(0);
}

/* Racer animation level of detail. The game's animation manager (global
 * 0x001D7528, update at 0x00072450) gives each racer a rate every frame from
 * its squared distance to the nearest player: nearer than "near" (50 m) it is
 * updated every frame, up to "far" (100 m) every other frame (the time of both
 * adding up), and beyond that not at all. On top of that the group has a
 * budget (7.0, where a full rate racer costs 1.0, half 0.5): over it, the
 * farthest racers are stepped down. QPR2_ANIM_DETAIL stretches those: a number
 * from 1 to 20 multiplies both distances and the budget; 0 means everyone is
 * updated every frame at any distance. */
static float anim_times(void)
{
    static float times = -1;

    if (times < 0) {
        const char *asked = getenv("QPR2_ANIM_DETAIL");
        times = asked ? (float)atof(asked) : 1.0f;
        if (times != 0 && (times < 1.0f || times > 20.0f))
            times = 1.0f;
        if (times != 1.0f)
            fprintf(stderr, "[ANIM] racer animation detail x%.1f%s\n", times, times == 0 ? " (all every frame)" : "");
    }
    return times;
}

static float argf(unsigned n)
{
    uint32_t bits = ARG(n);
    float f;

    memcpy(&f, &bits, sizeof f);
    return f;
}

/* 0x00071ED0: sets a racer's near and far distance (the manager is in ecx). */
void decomp_00071ED0(void)
{
    uint32_t slot = g_ecx + ARG(0) * 24u;
    float times = anim_times(), near_m = argf(1), far_m = argf(2);
    FIRST_CALL("AnimManager_SetRange");

    if (times == 0) {
        near_m = far_m = 1e18f;
    } else {
        near_m *= times;
        far_m *= times;
    }
    MEM32(slot + 0x14) = 0x3F800000u;
    MEMF(slot + 0x08) = near_m * near_m;
    MEM32(slot + 0x18) = 0;
    MEMF(slot + 0x0C) = far_m * far_m;
    RETURN(12);
}

/* 0x00020970: tells a racer how often to animate: 0 every frame, 1 every other
 * frame, 3 not at all (2 is the step before 3). QPR2_ANIM_LOG=1 counts what the
 * manager hands out, once every 1200 calls. */
void decomp_00020970(void)
{
    uint32_t self = g_ecx, mode = ARG(0), current = MEM32(self + 0x4C);
    static unsigned counts[4], calls;
    FIRST_CALL("Character_SetAnimRate");
    if (qpr2_tracing()) {
        uint32_t method = G32(G32(self) + 0x34), where;
        float at[3];

        if (method) {
            g_ecx = self;
            g_esp -= 4;
            MEM32(g_esp) = 0;
            recomp_lookup(method)();
            where = g_eax;
            at[0] = MEMF(where);
            at[1] = MEMF(where + 4);
            at[2] = MEMF(where + 8);
            qpr2_trace_position("racer-rate", self, at);
        }
        g_ecx = self;
    }

    if (mode != current && mode != 3)
        MEM32(self + 0x58) = 1;
    MEM32(self + 0x4C) = (mode == 3 && current != 3) ? 2u : mode;
    if (mode < 4)
        counts[mode]++;
    if (getenv("QPR2_ANIM_LOG")) {
        /* each racer's place (its method at +0x34 gives a pointer to it): how often it changes */
        static struct { uint32_t object; float place[3]; unsigned calls, moved, modes[4]; } racers[12];
        static unsigned used;
        uint32_t method = G32(G32(self) + 0x34), where;
        float now[3];
        unsigned i;

        for (i = 0; i < used && racers[i].object != self; i++)
            ;
        if (i == used && used < 12)
            racers[used++].object = self;
        if (i < used && method) {
            g_ecx = self;
            g_esp -= 4;
            MEM32(g_esp) = 0;
            recomp_lookup(method)();
            where = g_eax;
            now[0] = MEMF(where);
            now[1] = MEMF(where + 4);
            now[2] = MEMF(where + 8);
            if (racers[i].calls && memcmp(now, racers[i].place, sizeof now))
                racers[i].moved++;
            memcpy(racers[i].place, now, sizeof now);
            racers[i].calls++;
            if (mode < 4)
                racers[i].modes[mode]++;
            if (racers[i].calls % 600 == 0) {
                fprintf(stderr, "[ANIM] racer %u skeleton %x at %.0f %.0f %.0f: moved on %u of the last 600 frames; "
                        "rate 0:%u 1:%u 3:%u\n", i, MEM32(self + 0x44), now[0], now[1], now[2], racers[i].moved,
                        racers[i].modes[0], racers[i].modes[1], racers[i].modes[3]);
                racers[i].moved = 0;
                memset(racers[i].modes, 0, sizeof racers[i].modes);
            }
        }
    }
    if (++calls % 1200 == 0 && getenv("QPR2_ANIM_LOG"))
        fprintf(stderr, "[ANIM] last 1200 racer-frames: every frame %u, every other %u, none %u\n",
                counts[0], counts[1], counts[3]);
    if (calls % 1200 == 0)
        memset(counts, 0, sizeof counts);
    RETURN(4);
}

/* 0x000EBA30: advances a skeleton's animation by a time (the skeleton is in ecx; the
 * arguments are the time, and two values handed on to 0x000EB270 when the third is
 * above 0). Written out so QPR2_ANIM_LOG can count how often each skeleton is stepped. */
void decomp_000EBA30(void)
{
    uint32_t skeleton = g_ecx, a0 = ARG(0), a1 = ARG(1), a2 = ARG(2), kept = g_esp;
    static struct { uint32_t skeleton; unsigned steps; double time; } seen[24];
    static unsigned used, logged;
    unsigned i;
    float dt;
    FIRST_CALL("Skeleton_Advance");

    memcpy(&dt, &a0, sizeof dt);
    g_esp -= 8;                 /* one argument, placeholder return address */
    MEM32(g_esp + 4) = a0;
    MEM32(g_esp) = 0;
    recomp_lookup(MEM32(MEM32(skeleton) + 8))();     /* the skeleton's own step */
    g_esp = kept;
    if (a2 > 0) {
        g_ecx = skeleton;
        g_esp -= 12;
        MEM32(g_esp + 8) = a2;
        MEM32(g_esp + 4) = a1;
        MEM32(g_esp) = 0;
        sub_000EB270();
        g_esp = kept;
    }
    if (getenv("QPR2_ANIM_LOG")) {
        for (i = 0; i < used && seen[i].skeleton != skeleton; i++)
            ;
        if (i == used && used < 24)
            seen[used++].skeleton = skeleton;
        if (i < used) {
            seen[i].steps++;
            seen[i].time += dt;
        }
        if (getenv("QPR2_ANIM_FIELDS")) {
            /* which words of the skeleton change, how often: the animation state is among them */
            static struct { uint32_t skeleton, last[160]; unsigned changes[160]; } field[3];
            static unsigned fields_used, counted;
            unsigned f, w;

            for (f = 0; f < fields_used && field[f].skeleton != skeleton; f++)
                ;
            if (f == fields_used && fields_used < 3)
                field[fields_used++].skeleton = skeleton;
            if (f < fields_used) {
                for (w = 0; w < 160; w++) {
                    uint32_t v = MEM32(skeleton + 4 * w);
                    if (v != field[f].last[w])
                        field[f].changes[w]++;
                    field[f].last[w] = v;
                }
            }
            if (++counted % 6000 == 0)
                for (f = 0; f < fields_used; f++) {
                    fprintf(stderr, "[FIELDS] skeleton %x:", field[f].skeleton);
                    for (w = 0; w < 160; w++)
                        if (field[f].changes[w])
                            fprintf(stderr, " +%x:%u(%x)", 4 * w, field[f].changes[w], field[f].last[w]);
                    fprintf(stderr, "\n");
                    memset(field[f].changes, 0, sizeof field[f].changes);
                }
        }
        if (++logged % 2400 == 0) {
            fprintf(stderr, "[ANIM] skeleton steps in the last %u: ", logged);
            for (i = 0; i < used; i++)
                fprintf(stderr, " %x:%u(%.1fs)", seen[i].skeleton, seen[i].steps, seen[i].time);
            fprintf(stderr, "\n");
            memset(seen, 0, sizeof seen);
            used = 0;
        }
    }
    RETURN(12);
}

/* 0x000209B0: a rider's animation update (rider in ecx, the time since last call as the
 * argument). Written out because the original forgets the time of frames it skips in
 * "none" mode (it stores the latest time instead of adding to it), so far riders
 * animated at about 60% of real speed and tricks were cut short. Here the time is kept
 * (at most a quarter second) and played in the next step. QPR2_ANIM_CATCHUP=0 gives the
 * original behaviour back. */
void decomp_000209B0(void)
{
    uint32_t self = g_ecx, mode = MEM32(self + 0x4C), kept = g_esp;
    float dt = MEMF(g_esp + 4), keep = MEMF(self + 0x50);
    static int catchup = -1;
    FIRST_CALL("Character_QueryAnimUpdate");

    if (catchup < 0)
        catchup = !(getenv("QPR2_ANIM_CATCHUP") && *getenv("QPR2_ANIM_CATCHUP") == '0');
    if (mode == 3 && !catchup)
        keep = dt;
    else
        keep += dt;
    if (keep > 0.25f)
        keep = 0.25f;
    MEMF(self + 0x50) = keep;
    if (MEM32(self + 0x27C) &&
        (mode == 0 || ((mode == 1 || mode == 2) && MEM32(self + 0x58)))) {
        uint32_t skeleton = MEM32(self + 0x44);

        g_ecx = skeleton;
        g_esp -= 16;
        MEM32(g_esp + 12) = MEM32(self + 0x5C);
        MEM32(g_esp + 8) = MEM32(self + 0x60);
        MEM32(g_esp + 4) = MEM32(self + 0x50);
        MEM32(g_esp) = 0;
        sub_000EBA30();
        g_esp = kept;
        MEM32(self + 0x50) = 0;
        if (MEM32(skeleton + 8) == 0)
            MEM32(self + 0x4C) = 3;
        {
            uint32_t owner = MEM32(self + 0x2E0), obj = MEM32(owner + 0x108);

            g_ecx = obj;
            g_esp -= 4;
            MEM32(g_esp) = 0;
            recomp_lookup(MEM32(MEM32(obj) + 4))();
            g_esp = kept;
        }
    }
    MEM32(self + 0x58) = MEM32(self + 0x58) == 0;
    RETURN(4);
}

/* 0x00071F10: sets a list's size and animation budget. */
void decomp_00071F10(void)
{
    uint32_t list = g_ecx + ARG(0) * 0x2Cu, i;
    float times = anim_times(), budget = argf(2);
    FIRST_CALL("AnimManager_SetBudget");

    budget = times == 0 ? 1000.0f : budget * times;
    MEMF(list + 0xE8) = budget;
    *(volatile uint16_t *)XBOX_PTR(list + 0xEC) = 0;
    *(volatile uint16_t *)XBOX_PTR(list + 0xE4) = (uint16_t)ARG(1);
    for (i = 0; i < 8; i++)
        MEM32(list + 0xC4 + 4 * i) = 0xFFFFFFFFu;
    RETURN(12);
}

/* A scenery object's own distance (the loader gives 120 m), past which the game
 * stops drawing it; stretched with the view distance. */
void decomp_000241A0(void)
{
    float metres = MEMF(g_esp + 4u), times = view_times();
    uint32_t shape = MEM32(g_ecx + 0x3DC);

    FIRST_CALL("Object_SetFadeDistance");
    if (shape) {
        if (times && times != 1.0f)
            metres *= times;
        MEMF(shape + 0x58) = metres;
    }
    RETURN(4);
}

static void view_distance(void)
{
    enum { SETTINGS = 0x001D9BA8, SLOTS = 19, RECORD = 700, DRAW_DISTANCE = 0x0C };
    static float ours[SLOTS];
    float times = view_times();
    uint32_t settings = MEM32(SETTINGS), i;

    if (!times || !settings)
        return;
    for (i = 0; i < SLOTS; i++) {
        uint32_t at = settings + 4u + i * RECORD + DRAW_DISTANCE;
        float now = MEMF(at);
        if (now != ours[i] && now > 50.0f && now < 5000.0f) {
            ours[i] = now * times;
            MEMF(at) = ours[i];
            if (!i)
                fprintf(stderr, "[VIEW] draw distance %.0f m instead of %.0f\n", ours[i], now);
        }
    }
}

/* A PC setting: QPR2_BUTTONS=playstation or nintendo shows that console's button
 * pictures in the menus and lessons (the game carries the PlayStation 2 and
 * GameCube sets as well as the Xbox one, and names the Xbox set in its program).
 * The names are changed in memory once, before the pictures are opened. The
 * lesson texts still say the Xbox buttons. */
static void button_icons(void)
{
    static const struct { uint32_t at; const char *before, *start, *end; } names[] = {
        { 0x001AEA34, "FrontEnd\\Buttons_XBox", "FrontEnd\\Buttons_", "" },
        { 0x001AEA4C, "FrontEnd\\TrickPad_XBox", "FrontEnd\\TrickPad_", "" },
        { 0x001B47D0, "FrontEnd\\Buttons_Xbox", "FrontEnd\\Buttons_", "" },
        { 0x001B5B78, "FrontEnd\\BigPad_Xbox_Overlay", "FrontEnd\\BigPad_", "_Overlay" },
        { 0x001B5BA4, "FrontEnd\\BigPad_Xbox", "FrontEnd\\BigPad_", "" },
        { 0x001B684C, "FrontEnd\\TrickPad_Xbox", "FrontEnd\\TrickPad_", "" },
    };
    static int done;
    const char *asked, *set;
    size_t i;

    if (done)
        return;
    done = 1;
    asked = getenv("QPR2_BUTTONS");
    if (!asked)
        return;
    set = !strcmp(asked, "playstation") ? "PS2" : !strcmp(asked, "nintendo") ? "GC" : NULL;
    if (!set)
        return;
    for (i = 0; i < sizeof names / sizeof *names; i++) {
        char *where = GUEST(char, names[i].at);

        if (strcmp(where, names[i].before)) {
            fprintf(stderr, "[BUTTONS] 0x%08X holds something else; left alone\n", names[i].at);
            continue;
        }
        sprintf(where, "%s%s%s", names[i].start, set, names[i].end);
    }
    fprintf(stderr, "[BUTTONS] %s button pictures\n", set);
}

/* QPR2_STEP_LOG=1: once a second in a race, how many race steps ran against the
 * time that passed (60 steps a second is normal speed). For tracking down a race
 * that runs fast or slow. */
static void step_log(void)
{
    static DWORD last, frames, first;
    static unsigned steps_then;
    static int on = -1;
    DWORD now;

    if (on < 0)
        on = getenv("QPR2_STEP_LOG") != NULL;
    if (!on || !MEM32(RACE_STEP_RATE)) {
        last = 0;
        return;
    }
    now = GetTickCount();
    frames++;
    if (!last) {
        last = now;
        first = now;
        frames = 0;
        steps_then = MEM32(RACE_STEPS_RUN);
        return;
    }
    if (now - last >= 1000) {
        unsigned steps = MEM32(RACE_STEPS_RUN);
        fprintf(stderr, "[STEPS] t=%us rate=%u: %u steps in %u ms (%.1f a second), %u frames\n",
                (unsigned)((now - first) / 1000), MEM32(RACE_STEP_RATE), steps - steps_then,
                (unsigned)(now - last), (steps - steps_then) * 1000.0 / (now - last), frames);
        steps_then = steps;
        last = now;
        frames = 0;
    }
}

void decomp_000188B0(void)
{
    float seconds;
    FIRST_CALL("Game_WaitFrame");
    Quads_NewFrame();
    button_icons();
    step_log();
    CustomTracks_Frame();
    view_distance();

    /* Benchmark aid (tools\bench_race.ps1 -Frozen): after this many race steps,
     * hold the simulation still, so every run measures the same scene. A
     * leftover time well below zero leaves no whole step to run. */
    {
        static unsigned freeze = ~0u;
        if (freeze == ~0u)
            freeze = getenv("QPR2_BENCH_FREEZE") ? (unsigned)atoi(getenv("QPR2_BENCH_FREEZE")) : 0;
        if (freeze && MEM32(RACE_STEP_RATE) && MEM32(RACE_STEPS_RUN) >= freeze)
            MEMF(RACE_STEP_LEFTOVER) = -1.0f;
    }

    /* PC settings (rates.c). Both are off unless chosen. */
    if (Rates_Physics() && MEM32(RACE_STEP_RATE))
        MEM32(RACE_STEP_RATE) = Rates_Physics();
    if (Rates_Frame()) {
        /* Never shorter than 1/rate: the race counts a shorter frame as a
         * whole step and drops its leftover, which changes the game speed. */
        Rates_Sleep();
        seconds = Game_WaitFrame(1.0f / Rates_Frame());
        Rates_FrameStarted();
    } else {
        seconds = Game_WaitFrame(MEMF(SHORTEST_FRAME));
    }

    g_fp_top = (g_fp_top + 7) & 7;      /* returned in x87 ST0 */
    g_fp_stack[g_fp_top] = seconds;
    RETURN(0);
}

/* ---- track collision ------------------------------------------------------
 * The collision surface is a triangle list and a four-way tree over it
 * (docs\track-format.md). The game asks it two things: which leaves touch a box
 * (the quads' bodies), and what a line hits first (wheels, camera and more).
 * Both answer from the game's data first, then add ground of our own
 * (own_ground.h). Object: +0x20 triangles, +0x28 root node, +0x34 last hit. */

#define BLOCKS 32                   /* answers kept before one is reused */
#define BLOCK_TRIANGLES 256         /* a box of 16 x 8 cells */
#define NODE_BYTES 48
#define MOST_LEAVES 128

static uint32_t s_track_tree;       /* the object holding the track itself */
static uint32_t s_scratch;          /* console memory for our triangles */
static struct { unsigned rays, rays_ours, boxes, boxes_ours, left_out; } s_asked;

/* Our answer's triangles. The game finds a leaf's triangles by number from its
 * own list, so ours must sit a whole number of records away from that list. */
static uint32_t block_of(uint32_t tree, unsigned block)
{
    uint32_t at = s_scratch + block * (BLOCK_TRIANGLES + 1) * OWN_TRIANGLE_BYTES;
    int64_t apart = ((int64_t)at - (int64_t)MEM32(tree + 0x20)) % OWN_TRIANGLE_BYTES;
    return at + (uint32_t)((OWN_TRIANGLE_BYTES - apart) % OWN_TRIANGLE_BYTES);
}

static int own_ground_in(uint32_t tree)
{
    if (tree != s_track_tree || !OwnGround_Get()->grid.columns)
        return 0;
    if (!s_scratch)
        s_scratch = xbox_HeapAlloc(BLOCKS * ((BLOCK_TRIANGLES + 1) * OWN_TRIANGLE_BYTES + NODE_BYTES), 16);
    return s_scratch != 0;
}

static void report(void)
{
    static DWORD last;
    DWORD now = GetTickCount();
    const GroundGrid *g;
    if (now - last < 5000 || !(g = &OwnGround_Get()->grid)->columns)
        return;
    last = now;
    fprintf(stderr, "[GROUND] asked: %u lines (%u hit ours), %u boxes (%u touched ours, %u triangles left out); "
            "%u tiles read, %zu KB\n", s_asked.rays, s_asked.rays_ours, s_asked.boxes, s_asked.boxes_ours,
            s_asked.left_out, g->loaded, g->bytes / 1024);
}

/* QPR2_WORLD_DEBUG=1: what each track's collision holds and how far out the game
 * asks about it, for work on bigger maps (docs\bigger-maps.md). */
static int world_debug(void)
{
    static int on = -1;
    if (on < 0)
        on = getenv("QPR2_WORLD_DEBUG") != NULL;
    return on;
}

/* Where the line tests start (wheels, camera, riders), every five seconds. */
static void note_line(uint32_t start)
{
    static float low[3], high[3];
    static unsigned lines;
    static DWORD last;
    DWORD now = GetTickCount();
    for (unsigned i = 0; i < 3; i++)    /* a few callers pass an unfilled start */
        if (!(fabsf(MEMF(start + 4 * i)) < 100000.0f))
            return;
    for (unsigned i = 0; i < 3; i++) {
        float v = MEMF(start + 4 * i);
        if (!lines || v < low[i])
            low[i] = v;
        if (!lines || v > high[i])
            high[i] = v;
    }
    lines++;
    if (now - last < 5000)
        return;
    last = now;
    fprintf(stderr, "[WORLD] %u lines from x %.0f..%.0f y %.0f..%.0f z %.0f..%.0f\n",
            lines, low[0], high[0], low[1], high[1], low[2], high[2]);
    lines = 0;
}

/* Collision_Open(triangles, count, nodes, node count): the track's own file. */
void decomp_000D2710(void)
{
    uint32_t tree = g_ecx, nodes = ARG(2);
    FIRST_CALL("Collision_Open");

    if (world_debug())
        fprintf(stderr, "[WORLD] collision: %u triangles (%u KB), %u nodes, x %.0f..%.0f z %.0f..%.0f\n",
                ARG(1), ARG(1) * OWN_TRIANGLE_BYTES / 1024, ARG(3),
                MEMF(nodes + 0x18), MEMF(nodes + 0x24), MEMF(nodes + 0x20), MEMF(nodes + 0x2C));

    MEM32(tree + 0x20) = ARG(0);
    MEM32(tree + 0x24) = ARG(1);
    MEM32(tree + 0x28) = nodes;
    for (unsigned i = 0; i < 6; i++)
        MEM32(tree + 8 + 4 * i) = MEM32(nodes + 0x18 + 4 * i);
    MEM32(tree + 0x2C) = ARG(3);
    MEM32(tree + 0x30) = 0;
    s_track_tree = tree;
    g_eax = 1;
    RETURN(16);
}

/* Collision_FindLeaves(box, &list) -> number of leaves touching the box. */
void decomp_000D3790(void)
{
    uint32_t tree = g_ecx, box = ARG(0), list_out = ARG(1);
    uint32_t count = 0;
    FIRST_CALL("Collision_FindLeaves");

    for (unsigned i = 0; i < 6; i++)
        MEM32(0x001DB110 + 4 * i) = MEM32(box + 4 * i);
    MEM32(list_out) = 0x001DAF08;
    MEM32(0x001DAF00) = 0;
    if (MEM32(tree + 0x28)) {
        g_ecx = MEM32(tree + 0x28);
        g_edx = tree;
        g_esp -= 4;
        MEM32(g_esp) = 0;
        sub_000D2C80();
        count = MEM32(0x001DAF00);
    }
    if (count >= MOST_LEAVES && world_debug())
        fprintf(stderr, "[WORLD] box search full (%d leaves): some ground was left out\n", MOST_LEAVES);
    s_asked.boxes++;
    if (own_ground_in(tree) && count < MOST_LEAVES) {
        static unsigned next;
        unsigned block = next % BLOCKS;
        uint32_t triangles = block_of(tree, block);
        float query[6], bounds[6];
        int made, more;

        memcpy(query, GUEST(const float, box), sizeof query);
        made = Ground_Triangles(&OwnGround_Get()->grid, query, GUEST(uint8_t, triangles),
                                BLOCK_TRIANGLES, bounds, &more);
        s_asked.left_out += more;
        if (made > 0) {
            uint32_t leaf = s_scratch + BLOCKS * (BLOCK_TRIANGLES + 1) * OWN_TRIANGLE_BYTES + block * NODE_BYTES;
            memset(GUEST(void, leaf), 0, NODE_BYTES);
            MEM32(leaf + 0x10) = (uint32_t)made;
            MEM32(leaf + 0x14) = (uint32_t)(((int64_t)triangles - (int64_t)MEM32(tree + 0x20)) / OWN_TRIANGLE_BYTES);
            memcpy(GUEST(void, leaf + 0x18), bounds, sizeof bounds);
            MEM32(0x001DAF08 + 4 * count) = leaf;
            MEM32(0x001DAF00) = ++count;
            next++;
            s_asked.boxes_ours++;
        }
    }
    report();
    g_eax = count;
    RETURN(8);
}

/* Collision_RayCast(start, delta, types to ignore, how many) -> how far along
 * delta the first triangle is, or a huge number; the triangle goes to +0x34. */
void decomp_000D37D0(void)
{
    uint32_t tree = g_ecx, start = ARG(0), delta = ARG(1), ignore = ARG(2), ignored = ARG(3);
    uint32_t box, best, root;
    float result;
    FIRST_CALL("Collision_RayCast");

    g_esp -= 28;                    /* locals: the line's box, the best hit */
    box = g_esp;
    best = g_esp + 24;
    for (unsigned i = 0; i < 3; i++) {
        float a = MEMF(start + 4 * i), b = a + MEMF(delta + 4 * i);
        MEMF(box + 4 * i) = b < a ? b : a;
        MEMF(box + 12 + 4 * i) = b > a ? b : a;
    }
    MEM32(tree + 0x34) = 0;
    MEM32(best) = MEM32(0x001C2008);
    root = MEM32(tree + 0x28);
    if (root) {
        uint32_t args[7], n = 0;
        args[n++] = root;
        args[n++] = start;
        args[n++] = delta;
        args[n++] = box;
        if (ignored) {
            args[n++] = ignore;
            args[n++] = ignored;
        }
        args[n++] = best;
        g_esp -= 4 * n + 4;         /* arguments, placeholder return address */
        MEM32(g_esp) = 0;
        for (unsigned i = 0; i < n; i++)
            MEM32(g_esp + 4 + 4 * i) = args[i];
        g_ecx = tree;
        if (ignored)
            sub_000D3480();
        else
            sub_000D32D0();
    }
    result = MEMF(best);
    g_esp += 28;

    if (world_debug())
        note_line(start);
    s_asked.rays++;
    if (own_ground_in(tree)) {
        static unsigned next;
        {
            /* the last record of a block is the line test's */
            uint32_t record = block_of(tree, next % BLOCKS) + BLOCK_TRIANGLES * OWN_TRIANGLE_BYTES;
            float from[3], along[3];
            memcpy(from, GUEST(const float, start), sizeof from);
            memcpy(along, GUEST(const float, delta), sizeof along);
            if (Ground_Ray(&OwnGround_Get()->grid, from, along,
                           ignored ? GUEST(const uint32_t, ignore) : NULL, ignored, &result,
                           GUEST(uint8_t, record))) {
                MEM32(tree + 0x34) = record;
                next++;
                s_asked.rays_ours++;
            }
        }
    }
    report();
    g_fp_top = (g_fp_top + 7) & 7;      /* returned in x87 ST0 */
    g_fp_stack[g_fp_top] = result;
    RETURN(16);
}

/* ---- physics --------------------------------------------------------------
 * Forces that act for one step only did less when the steps got shorter (at 144
 * a charge jump had 42% of its push). At 60 steps these match the original. */

void decomp_0006CF00(void)
{
    float charge = MEMF(g_esp + 4u);
    FIRST_CALL("Atv_JumpPush");
    Atv_JumpPush(g_ecx, charge, Physics_OneStepScale(MEM32(RACE_STEP_RATE)));
    RETURN(4);
}

void decomp_00023910(void)
{
    /* The call that gives a released jump its turn; other callers act every step. */
    int one_step = MEM32(g_esp) == 0x0006DE09u;
    FIRST_CALL("Body_AddTurning");
    Body_AddTurning(g_ecx, ARG(0), one_step ? Physics_OneStepScale(MEM32(RACE_STEP_RATE)) : 1.0f);
    RETURN(4);
}

/* 0x00145E58: the sound library's read of a whole number of sample frames for a stream (arguments: the
 * stream, unused, and a request of a position and a byte count; it hands the result to 0x001421D3).
 * The original divides the byte count by the stream's frame size (the format's word at +0xC). A stream
 * whose file was not found has no frame size, and that divide by zero ended the game after some minutes
 * of play (the log shows the game asking for D:\.wav, an empty name). Here a zero frame size is an
 * ordinary failure (0x80004005) instead. */
void decomp_00145E58(void)
{
    uint32_t stream = ARG(0), request = ARG(2), kept = g_esp;
    uint32_t format = MEM32(stream + 0x4C), position = MEM32(request), bytes = MEM32(request + 4);
    uint32_t frame = format ? (MEM32(format + 0xC) & 0xFFFFu) : 0, slot, result;
    FIRST_CALL("Dsound_StreamRead");

    if (!frame) {
        static int told;
        if (!told++)
            fprintf(stderr, "[DECOMP] sound stream with no frame size: read refused (was a divide by zero)\n");
    } else {
        bytes = bytes / frame * frame;
    }
    g_esp -= 8;                                 /* one argument: the request */
    MEM32(g_esp + 4) = request;
    MEM32(g_esp) = 0;
    sub_001421B5();                             /* clears the outputs */
    g_esp = kept;
    if (!frame) {
        g_esp -= 24;
        MEM32(g_esp + 20) = 0x80004005u;
        MEM32(g_esp + 16) = 0;
        MEM32(g_esp + 12) = 0;
        MEM32(g_esp + 8) = 0;
        MEM32(g_esp + 4) = request;
        MEM32(g_esp) = 0;
        sub_001421D3();
        g_esp = kept;
        g_eax = 0x80004005u;
        RETURN(12);
        return;
    }
    g_esp -= 8;                                 /* a place in guest memory for the byte count */
    slot = g_esp;
    MEM32(slot) = bytes;
    g_esp -= 20;                                /* four arguments, return address */
    MEM32(g_esp + 16) = slot;
    MEM32(g_esp + 12) = bytes;
    MEM32(g_esp + 8) = position;
    MEM32(g_esp + 4) = MEM32(stream + 0x50);
    MEM32(g_esp) = 0;
    g_ecx = stream + 0xC;
    sub_00140910();
    result = g_eax;
    g_esp = kept;
    bytes = MEM32(slot);
    g_esp -= 24;
    MEM32(g_esp + 16) = 0;
    MEM32(g_esp + 12) = 0;
    MEM32(g_esp + 4) = request;
    MEM32(g_esp) = 0;
    if ((int32_t)result >= 0) {
        MEM32(stream + 0x50) += bytes;
        MEM32(g_esp + 8) = bytes;
        MEM32(g_esp + 20) = 0;
    } else {
        MEM32(g_esp + 8) = 0;
        MEM32(g_esp + 20) = 0x80004005u;
    }
    sub_001421D3();
    g_esp = kept;
    g_eax = result;
    RETURN(12);
}

/* QPR2_TRACE: where the followed racers are right now (their own position method, as in the rate hook). */
void qpr2_trace_racers(const char *label, const uint32_t *objects, unsigned count)
{
    uint32_t saved_ecx = g_ecx, saved_esp = g_esp;
    unsigned i;

    for (i = 0; i < count; i++) {
        uint32_t method = G32(G32(objects[i]) + 0x34), where;
        float at[3];

        if (!method)
            continue;
        g_ecx = objects[i];
        g_esp -= 4;
        MEM32(g_esp) = 0;
        recomp_lookup(method)();
        where = g_eax;
        g_esp = saved_esp;
        at[0] = MEMF(where);
        at[1] = MEMF(where + 4);
        at[2] = MEMF(where + 8);
        qpr2_trace_position(label, objects[i], at);
    }
    g_ecx = saved_ecx;
}
