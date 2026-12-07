/* Runs the original machine code from your default.xbe next to the decompiled C
 * on the same random inputs and compares every output bit. 32-bit build only,
 * so the original x86 can run directly on the CPU. */
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <windows.h>
#include "game.h"

static unsigned char *xbe;

static void *original(unsigned va, unsigned size)
{
    unsigned base = *(unsigned *)(xbe + 0x104);
    unsigned count = *(unsigned *)(xbe + 0x11C);
    unsigned char *headers = xbe + (*(unsigned *)(xbe + 0x120) - base);
    unsigned i;
    for (i = 0; i < count; ++i) {
        unsigned char *s = headers + i * 0x38;
        unsigned start = *(unsigned *)(s + 4), raw = *(unsigned *)(s + 12), len = *(unsigned *)(s + 16);
        if (va >= start && va < start + len) {
            void *code = VirtualAlloc(NULL, size, MEM_COMMIT | MEM_RESERVE, PAGE_EXECUTE_READWRITE);
            memcpy(code, xbe + raw + (va - start), size);
            return code;
        }
    }
    printf("address %08X not in XBE\n", va);
    exit(2);
}

/* __fastcall puts the first argument in ecx and the callee pops the stack,
 * which is how the original thiscall functions behave. */
typedef void (__cdecl *RotateFn)(Vec3 *, const Vec3 *, const Mat3 *);
typedef void (__cdecl *InverseFn)(Vec3 *, const Mat3 *, const Vec3 *);
typedef void (__fastcall *MergeFn)(Box *, int, const Box *);
typedef void (__fastcall *SphereFn)(Box *, int, const Vec3 *, float);
typedef float *(__cdecl *WrapFn)(float *, const float *, const float *);
typedef int (__cdecl *CompareFn)(const char *, const char *);
typedef char *(__cdecl *CopyFn)(char *, const char *);

static unsigned rnd(void) { return ((unsigned)rand() << 17) ^ ((unsigned)rand() << 2) ^ (unsigned)rand(); }

static float random_float(void)
{
    static const float special[] = {0.0f, -0.0f, 1.0f, -1.0f, 1e-40f, 3e38f, -3e38f};
    unsigned pick = rnd() % 20;
    union { unsigned u; float f; } bits;
    if (pick == 0) return special[rnd() % 7];
    if (pick == 1) return INFINITY * ((rnd() & 1) ? 1.0f : -1.0f);
    if (pick == 2) return NAN;
    if (pick < 6) { bits.u = rnd(); return bits.f; }
    return ((int)(rnd() % 200001) - 100000) / 97.0f;
}

static void fill(void *p, size_t bytes)
{
    float *f = p;
    size_t i;
    for (i = 0; i < bytes / 4; ++i) f[i] = random_float();
}

/* Bit-exact, except that any NaN matches any NaN. */
static int same(const void *a, const void *b, size_t bytes)
{
    const float *x = a, *y = b;
    size_t i;
    for (i = 0; i < bytes / 4; ++i)
        if (memcmp(&x[i], &y[i], 4) && !(isnan(x[i]) && isnan(y[i])))
            return 0;
    return 1;
}

static int failures;
static void report(const char *name, int bad, int total)
{
    printf("%-20s %7d cases  %s\n", name, total, bad ? "MISMATCH" : "match");
    if (bad) { printf("    %d differing cases\n", bad); ++failures; }
}

int main(int argc, char **argv)
{
    enum { N = 200000 };
    FILE *file = argc > 1 ? fopen(argv[1], "rb") : NULL;
    int i, bad;
    RotateFn rotate;
    InverseFn inverse;
    MergeFn merge;
    SphereFn sphere;
    WrapFn wrap;
    CompareFn compare;
    CopyFn copy;

    if (!file) { printf("usage: decomp_oracle path\\to\\default.xbe\n"); return 2; }
    xbe = malloc(1904640);
    if (fread(xbe, 1, 1904640, file) != 1904640) return 2;
    fclose(file);
    srand(1);

    rotate = (RotateFn)original(0x000CE420, 0x53);
    inverse = (InverseFn)original(0x000CE480, 0x53);
    merge = (MergeFn)original(0x00019480, 0x75);
    sphere = (SphereFn)original(0x00019580, 0x94);
    wrap = (WrapFn)original(0x0003FAA0, 0x4D);
    compare = (CompareFn)original(0x000E12E0, 0x2D);
    copy = (CopyFn)original(0x000E1310, 0x23);

    for (i = 0, bad = 0; i < N; ++i) {
        Vec3 v, a, b; Mat3 m;
        fill(&v, sizeof v); fill(&m, sizeof m);
        rotate(&a, &v, &m); Vec3_Rotate(&b, &v, &m);
        bad += !same(&a, &b, sizeof a);
        if (i & 1) { a = v; b = v; rotate(&a, &a, &m); Vec3_Rotate(&b, &b, &m); bad += !same(&a, &b, sizeof a); }
    }
    report("Vec3_Rotate", bad, N);

    for (i = 0, bad = 0; i < N; ++i) {
        Vec3 v, a, b; Mat3 m;
        fill(&v, sizeof v); fill(&m, sizeof m);
        inverse(&a, &m, &v); Vec3_InverseRotate(&b, &m, &v);
        bad += !same(&a, &b, sizeof a);
    }
    report("Vec3_InverseRotate", bad, N);

    for (i = 0, bad = 0; i < N; ++i) {
        Box a, b, o;
        fill(&a, sizeof a); fill(&o, sizeof o); b = a;
        merge(&a, 0, &o); Box_Merge(&b, &o);
        bad += !same(&a, &b, sizeof a);
    }
    report("Box_Merge", bad, N);

    for (i = 0, bad = 0; i < N; ++i) {
        Box a, b; Vec3 c; float r = random_float();
        fill(&a, sizeof a); fill(&c, sizeof c); b = a;
        sphere(&a, 0, &c, r); Box_AddSphere(&b, &c, r);
        bad += !same(&a, &b, sizeof a);
    }
    report("Box_AddSphere", bad, N);

    for (i = 0, bad = 0; i < N; ++i) {
        /* Finite values and a positive range: the original loops forever otherwise. */
        float low = ((int)(rnd() % 2001) - 1000) / 7.0f;
        float high = low + (1 + rnd() % 5000) / 11.0f;
        float a = low + ((int)(rnd() % 40001) - 20000) / 13.0f, b = a;
        wrap(&a, &low, &high); Float_Wrap(&b, &low, &high);
        bad += !same(&a, &b, sizeof a);
    }
    report("Float_Wrap", bad, N);

    for (i = 0, bad = 0; i < N; ++i) {
        char a[12], b[12]; int k;
        for (k = 0; k < 11; ++k) { a[k] = (char)(rnd() % 4 ? 'A' + rnd() % 3 : rnd() % 256); b[k] = rnd() % 3 ? a[k] : (char)(rnd() % 256); }
        a[11] = b[11] = 0;
        bad += compare(a, b) != Str_Compare(a, b);
    }
    report("Str_Compare", bad, N);

    for (i = 0, bad = 0; i < N; ++i) {
        char src[16], a[24], b[24]; int k, len = rnd() % 16;
        for (k = 0; k < len; ++k) src[k] = (char)(1 + rnd() % 255);
        src[len < 16 ? len : 15] = 0;
        memset(a, 0x5A, sizeof a); memset(b, 0x5A, sizeof b);
        copy(a, src); Str_Copy(b, src);
        bad += memcmp(a, b, sizeof a) != 0;
    }
    report("Str_Copy", bad, N);

    printf(failures ? "\n%d function(s) differ from the original\n" : "\nall match the original\n", failures);
    return failures ? 1 : 0;
}
