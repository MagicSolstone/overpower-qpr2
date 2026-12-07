/* Records what the game asks of the Xbox graphics library: how often each
 * function is called and which argument values it gets. This is the list of
 * things a PC renderer has to handle.
 *
 *   QPR2_D3D_TRACE=path   write a report there every 300 frames
 *
 * Calls made by the library to itself are counted but their values are not
 * kept: only the game's own calls are what a replacement must answer. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#define RECOMP_GENERATED_CODE
#include "recomp/gen/recomp_types.h"
#include "d3d_trace.h"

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
    }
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
