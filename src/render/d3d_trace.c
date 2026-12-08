/* Records what the game asks of the Xbox graphics library: how often each
 * function is called and which argument values it gets. This is the list of
 * things a PC renderer has to handle.
 *
 *   QPR2_D3D_TRACE=path   write a report there every 300 frames
 *   QPR2_D3D_SHADERS=dir  save each shader the game creates into that folder
 *                         (game data: never commit it)
 *
 * Calls made by the library to itself are counted but their values are not
 * kept: only the game's own calls are what a replacement must answer. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#define RECOMP_GENERATED_CODE
#include "recomp/gen/recomp_types.h"
#include "capture.h"
#include "d3d_trace.h"
#include "textures.h"

#define FUNCTIONS   64
#define SLOTS       11          /* ecx, edx, then up to 9 stack arguments */
#define VALUES      256         /* different values kept per slot */
#define GAME_END    0x00171B00u /* library code starts above this */

typedef struct {
    uint32_t value[VALUES];
    uint64_t count[VALUES];
    int used, overflow;
} Seen;

static struct {
    uint64_t game_calls, library_calls;
    Seen slot[SLOTS];
} s_stats[FUNCTIONS];

static const char *s_path;
static uint64_t s_frames;

static void see(Seen *seen, uint32_t value)
{
    int i;
    for (i = 0; i < seen->used; i++)
        if (seen->value[i] == value) {
            seen->count[i]++;
            return;
        }
    if (seen->used == VALUES) {
        seen->overflow = 1;
        return;
    }
    seen->value[seen->used] = value;
    seen->count[seen->used++] = 1;
}

static void report(void)
{
    FILE *f = fopen(s_path, "w");
    int i, s, v;

    if (!f)
        return;
    fprintf(f, "frames=%llu\n", (unsigned long long)s_frames);
    for (i = 0; i < d3d_function_count && i < FUNCTIONS; i++) {
        if (!s_stats[i].game_calls && !s_stats[i].library_calls)
            continue;
        fprintf(f, "\n%s game=%llu library=%llu per_frame=%.1f\n", d3d_functions[i].name,
                (unsigned long long)s_stats[i].game_calls,
                (unsigned long long)s_stats[i].library_calls,
                s_frames ? (double)s_stats[i].game_calls / s_frames : 0.0);
        for (s = 0; s < SLOTS; s++) {
            const Seen *seen = &s_stats[i].slot[s];
            if (!seen->used)
                continue;
            if (s < 2)
                fprintf(f, "  %s", s ? "edx" : "ecx");
            else
                fprintf(f, "  arg%d", s - 2);
            fprintf(f, " %d%s values:", seen->used, seen->overflow ? "+" : "");
            for (v = 0; v < seen->used && v < 24; v++)
                fprintf(f, " %X(%llu)", seen->value[v], (unsigned long long)seen->count[v]);
            fprintf(f, "%s\n", seen->used > 24 ? " ..." : "");
        }
    }
    fclose(f);
}

static const char *s_shaders;

/* Save a block of game memory, named by its content so repeats are skipped. */
static uint32_t save(const char *kind, uint32_t name, uint32_t address, uint32_t bytes)
{
    const uint8_t *data = (const uint8_t *)XBOX_PTR(address);
    char path[600];
    uint32_t i;
    FILE *f;

    if (!name)
        for (name = 2166136261u, i = 0; i < bytes; i++)
            name = (name ^ data[i]) * 16777619u;
    snprintf(path, sizeof path, "%s/%s_%08X.bin", s_shaders, kind, name);
    f = fopen(path, "wb");
    if (f) {
        fwrite(data, 1, bytes, f);
        fclose(f);
    }
    return name;
}

/* D3DDevice_CreateVertexShader(declaration, function, handle, usage) and
 * D3DDevice_CreatePixelShader(definition, handle). */
static void save_shader(const char *function)
{
    if (!strcmp(function, "D3DDevice_CreatePixelShader")) {
        save("ps", 0, MEM32(g_esp + 4u), 240u);
    } else if (!strcmp(function, "D3DDevice_CreateVertexShader")) {
        uint32_t declaration = MEM32(g_esp + 4u), program = MEM32(g_esp + 8u);
        uint32_t header, name, length;
        if (!program)
            return;
        header = MEM32(program);        /* type, instruction count */
        if ((header & 0xFFFFu) != 0x2078u || (header >> 16) > 136u)
            return;
        name = save("vs", 0, program, 4u + 16u * (header >> 16));
        for (length = 0; length < 64u && MEM32(declaration + 4u * length) != 0xFFFFFFFFu; length++)
            ;
        save("vd", name, declaration, 4u * (length + 1u));
    }
}

void D3DTrace_Call(int index)
{
    static int started;
    const D3DFunction *function;
    int n;

    if (!started) {
        started = 1;
        s_path = getenv("QPR2_D3D_TRACE");
        if (s_path && !*s_path)
            s_path = NULL;
        if (s_path) {
            fprintf(stderr, "[D3D-TRACE] recording to %s\n", s_path);
            atexit(report);
        }
        s_shaders = getenv("QPR2_D3D_SHADERS");
        if (s_shaders && !*s_shaders)
            s_shaders = NULL;
    }
    if (index < FUNCTIONS && !strcmp(d3d_functions[index].name, "D3DXCreateTextureFromFileInMemoryEx"))
        Textures_Load();
    if (index < FUNCTIONS)
        Capture_Call(d3d_functions[index].name);
    if (s_shaders && index < FUNCTIONS)
        save_shader(d3d_functions[index].name);
    if (!s_path || index >= FUNCTIONS)
        return;

    function = &d3d_functions[index];
    if (MEM32(g_esp) >= GAME_END) {         /* return address */
        s_stats[index].library_calls++;
    } else {
        s_stats[index].game_calls++;
        if (function->uses_ecx)
            see(&s_stats[index].slot[0], g_ecx);
        if (function->uses_edx)
            see(&s_stats[index].slot[1], g_edx);
        for (n = 0; n < function->stack_args && n < SLOTS - 2; n++)
            see(&s_stats[index].slot[2 + n], MEM32(g_esp + 4u + 4u * n));
    }
    if (!strcmp(function->name, "D3DDevice_Swap") && ++s_frames % 300 == 0)
        report();
}
