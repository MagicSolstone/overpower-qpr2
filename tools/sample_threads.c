/* Sampling profiler for a running 64-bit process that has a PDB.
 *
 *   sample_threads.exe <exe name> <seconds> [threads]
 *
 * Picks the busiest threads, then records each one's call stack every few
 * milliseconds. Samples are by wall clock. A sample caught inside a Windows
 * wait or yield call is counted as waiting; the function tables cover the other,
 * working, samples. The target runs unmodified, but is paused at every sample,
 * which slows it: treat shares as approximate. */
#include <windows.h>
#include <tlhelp32.h>
#include <dbghelp.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define MAX_THREADS 512
#define MAX_PICK 4
#define MAX_DEPTH 48
#define MAX_SAMPLES 120000

typedef struct { DWORD64 pc[MAX_DEPTH]; int depth; } Sample;
typedef struct { DWORD id; HANDLE handle; ULONGLONG cpu; Sample *samples; int count; } Thread;
typedef struct { char name[300]; int hits; } Row;

static ULONGLONG cpu_time(HANDLE thread)
{
    FILETIME a, b, k, u;
    if (!GetThreadTimes(thread, &a, &b, &k, &u)) return 0;
    return (((ULONGLONG)k.dwHighDateTime << 32) | k.dwLowDateTime) +
           (((ULONGLONG)u.dwHighDateTime << 32) | u.dwLowDateTime);
}

static int by_cpu(const void *a, const void *b)
{
    ULONGLONG x = ((const Thread *)a)->cpu, y = ((const Thread *)b)->cpu;
    return x < y ? 1 : x > y ? -1 : 0;
}

static int by_hits(const void *a, const void *b)
{
    return ((const Row *)b)->hits - ((const Row *)a)->hits;
}

static void add(Row *rows, int *n, int max, const char *name)
{
    int i;
    for (i = 0; i < *n; i++)
        if (!strcmp(rows[i].name, name)) { rows[i].hits++; return; }
    if (*n < max) {
        strncpy_s(rows[*n].name, sizeof rows[*n].name, name, _TRUNCATE);
        rows[(*n)++].hits = 1;
    }
}

static void print(const char *title, Row *rows, int n, int total, int top)
{
    int i;
    qsort(rows, n, sizeof *rows, by_hits);
    printf("\n  %s\n", title);
    for (i = 0; i < n && i < top; i++)
        printf("    %5.1f%%  %s\n", 100.0 * rows[i].hits / total, rows[i].name);
}

/* "module!function", and whether the module is the target's own exe. */
static int describe(HANDLE process, DWORD64 pc, const char *exe, char *out, size_t size)
{
    char buffer[sizeof(SYMBOL_INFO) + 256];
    SYMBOL_INFO *symbol = (SYMBOL_INFO *)buffer;
    IMAGEHLP_MODULE64 module;
    DWORD64 offset = 0;
    memset(&module, 0, sizeof module);
    module.SizeOfStruct = sizeof module;
    symbol->SizeOfStruct = sizeof(SYMBOL_INFO);
    symbol->MaxNameLen = 255;
    if (!SymGetModuleInfo64(process, pc, &module)) {
        strncpy_s(out, size, "?!?", _TRUNCATE);
        return 0;
    }
    if (SymFromAddr(process, pc, &offset, symbol))
        _snprintf_s(out, size, _TRUNCATE, "%s!%s", module.ModuleName, symbol->Name);
    else
        _snprintf_s(out, size, _TRUNCATE, "%s!?", module.ModuleName);
    return !_stricmp(module.ModuleName, exe);
}

static void report(HANDLE process, const Thread *t, const char *exe)
{
    enum { MAX_ROWS = 8000 };
    Row *self = calloc(MAX_ROWS, sizeof *self), *owner = calloc(MAX_ROWS, sizeof *owner);
    Row *inclusive = calloc(MAX_ROWS, sizeof *inclusive), *lines = calloc(MAX_ROWS, sizeof *lines);
    Row modules[64];
    Row *waits = calloc(MAX_ROWS, sizeof *waits);
    int ns = 0, no = 0, ni = 0, nl = 0, nm = 0, nw = 0, working = 0, waiting = 0, s, d;
    for (s = 0; s < t->count; s++) {
        const Sample *sample = &t->samples[s];
        char name[300], seen[MAX_DEPTH][300];
        int owned = 0, nseen = 0, i;
        if (sample->depth) {
            describe(process, sample->pc[0], exe, name, sizeof name);
            if (strstr(name, "ntdll!") && (strstr(name, "Wait") || strstr(name, "DelayExecution") ||
                                           strstr(name, "YieldExecution"))) {
                waiting++;
                for (d = 1; d < sample->depth; d++)
                    if (describe(process, sample->pc[d] - 1, exe, name, sizeof name)) {
                        add(waits, &nw, MAX_ROWS, name);
                        break;
                    }
                continue;
            }
        }
        working++;
        for (d = 0; d < sample->depth; d++) {
            /* Return addresses point after the call. */
            DWORD64 pc = sample->pc[d] - (d ? 1 : 0);
            int mine = describe(process, pc, exe, name, sizeof name);
            if (!d) {
                char module[300];
                add(self, &ns, MAX_ROWS, name);
                strncpy_s(module, sizeof module, name, _TRUNCATE);
                if (strchr(module, '!')) *strchr(module, '!') = 0;
                add(modules, &nm, 64, module);
            }
            if (mine && !owned) {
                IMAGEHLP_LINE64 line;
                DWORD column = 0;
                owned = 1;
                add(owner, &no, MAX_ROWS, name);
                memset(&line, 0, sizeof line);
                line.SizeOfStruct = sizeof line;
                if (SymGetLineFromAddr64(process, pc, &column, &line)) {
                    const char *file = strrchr(line.FileName, '\\');
                    char at[300];
                    _snprintf_s(at, sizeof at, _TRUNCATE, "%s:%lu  (%s)",
                                file ? file + 1 : line.FileName, line.LineNumber, name);
                    add(lines, &nl, MAX_ROWS, at);
                }
            }
            for (i = 0; i < nseen && strcmp(seen[i], name); i++) {}
            if (i == nseen) {
                strncpy_s(seen[nseen++], sizeof seen[0], name, _TRUNCATE);
                add(inclusive, &ni, MAX_ROWS, name);
            }
        }
    }
    printf("\n  working %.1f%% of samples, waiting %.1f%%\n",
           100.0 * working / t->count, 100.0 * waiting / t->count);
    print("waiting, by nearest function in the game exe (share of all samples)", waits, nw, t->count, 12);
    if (!working)
        working = 1;
    printf("\n  The tables below are shares of the working samples only.\n");
    print("where the instruction pointer was, by module", modules, nm, working, 8);
    print("function running (self)", self, ns, working, 25);
    print("nearest function in the game exe (includes its library and driver calls)", owner, no, working, 30);
    print("function anywhere on the stack (inclusive)", inclusive, ni, working, 140);
    print("hottest source lines in the game exe", lines, nl, working, 40);
    free(self); free(owner); free(inclusive); free(lines); free(waits);
}

int main(int argc, char **argv)
{
    static Thread threads[MAX_THREADS];
    HANDLE snapshot, process = NULL;
    PROCESSENTRY32 pe;
    THREADENTRY32 te;
    DWORD pid = 0, end;
    int count = 0, pick, i, seconds;
    char exe[MAX_PATH];

    if (argc < 3) { fprintf(stderr, "usage: sample_threads <exe name> <seconds> [threads]\n"); return 1; }
    seconds = atoi(argv[2]);
    pick = argc > 3 ? atoi(argv[3]) : 1;
    if (pick < 1 || pick > MAX_PICK) pick = 1;
    strncpy_s(exe, sizeof exe, argv[1], _TRUNCATE);
    if (strrchr(exe, '.')) *strrchr(exe, '.') = 0;

    snapshot = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
    pe.dwSize = sizeof pe;
    if (Process32First(snapshot, &pe))
        do {
            char name[MAX_PATH];
            strncpy_s(name, sizeof name, pe.szExeFile, _TRUNCATE);
            if (strrchr(name, '.')) *strrchr(name, '.') = 0;
            if (!_stricmp(name, exe)) pid = pe.th32ProcessID;
        } while (Process32Next(snapshot, &pe));
    CloseHandle(snapshot);
    if (!pid || !(process = OpenProcess(PROCESS_QUERY_INFORMATION | PROCESS_VM_READ, FALSE, pid))) {
        fprintf(stderr, "process %s not found or not readable\n", exe);
        return 1;
    }

    snapshot = CreateToolhelp32Snapshot(TH32CS_SNAPTHREAD, 0);
    te.dwSize = sizeof te;
    if (Thread32First(snapshot, &te))
        do {
            HANDLE h;
            if (te.th32OwnerProcessID != pid || count == MAX_THREADS) continue;
            h = OpenThread(THREAD_SUSPEND_RESUME | THREAD_GET_CONTEXT | THREAD_QUERY_INFORMATION,
                           FALSE, te.th32ThreadID);
            if (!h) continue;
            threads[count].id = te.th32ThreadID;
            threads[count].handle = h;
            threads[count].cpu = cpu_time(h);
            count++;
        } while (Thread32Next(snapshot, &te));
    CloseHandle(snapshot);

    Sleep(2000);
    for (i = 0; i < count; i++) threads[i].cpu = cpu_time(threads[i].handle) - threads[i].cpu;
    qsort(threads, count, sizeof *threads, by_cpu);
    if (pick > count) pick = count;

    SymSetOptions(SYMOPT_UNDNAME | SYMOPT_LOAD_LINES);
    if (!SymInitialize(process, NULL, TRUE)) { fprintf(stderr, "SymInitialize failed\n"); return 1; }
    for (i = 0; i < pick; i++) threads[i].samples = calloc(MAX_SAMPLES, sizeof(Sample));

    timeBeginPeriod(1);
    end = GetTickCount() + seconds * 1000;
    while ((int)(end - GetTickCount()) > 0) {
        for (i = 0; i < pick; i++) {
            Thread *t = &threads[i];
            CONTEXT context;
            STACKFRAME64 frame;
            Sample *sample;
            if (t->count >= MAX_SAMPLES || SuspendThread(t->handle) == (DWORD)-1) continue;
            memset(&context, 0, sizeof context);
            context.ContextFlags = CONTEXT_FULL;
            if (GetThreadContext(t->handle, &context)) {
                sample = &t->samples[t->count++];
                memset(&frame, 0, sizeof frame);
                frame.AddrPC.Offset = context.Rip;
                frame.AddrStack.Offset = context.Rsp;
                frame.AddrFrame.Offset = context.Rbp;
                frame.AddrPC.Mode = frame.AddrStack.Mode = frame.AddrFrame.Mode = AddrModeFlat;
                while (sample->depth < MAX_DEPTH &&
                       StackWalk64(IMAGE_FILE_MACHINE_AMD64, process, t->handle, &frame, &context,
                                   NULL, SymFunctionTableAccess64, SymGetModuleBase64, NULL) &&
                       frame.AddrPC.Offset)
                    sample->pc[sample->depth++] = frame.AddrPC.Offset;
            }
            ResumeThread(t->handle);
        }
        Sleep(4);
    }
    timeEndPeriod(1);

    for (i = 0; i < pick; i++) {
        printf("\n=== thread %lu: %.0f%% of one core before sampling, %d samples\n",
               threads[i].id, threads[i].cpu / 200000.0, threads[i].count);
        if (threads[i].count) report(process, &threads[i], exe);
    }
    return 0;
}
