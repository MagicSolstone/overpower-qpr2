/* Reports how fast the running race simulation is compared with real time.
 *
 *   game_speed.exe <seconds> [rate] [after]
 *
 * The race advances in steps of 1/rate seconds (rate at 0x001DA024, steps run
 * counted at 0x001DA02C), so speed = steps per second / rate. With "rate", that
 * value is written into the game "after" seconds from the start, to try a
 * different step rate. Needs the PDB beside the game exe. */
#include <windows.h>
#include <tlhelp32.h>
#include <dbghelp.h>
#include <stdio.h>
#include <stdlib.h>

#define RATE  0x001DA024u
#define STEPS 0x001DA02Cu

static HANDLE s_process;
static DWORD64 s_guest;

static int guest_read(unsigned address, int *value)
{
    SIZE_T got = 0;
    return ReadProcessMemory(s_process, (void *)(s_guest + address), value, 4, &got) && got == 4;
}

int main(int argc, char **argv)
{
    char buffer[sizeof(SYMBOL_INFO) + 256];
    SYMBOL_INFO *symbol = (SYMBOL_INFO *)buffer;
    PROCESSENTRY32 pe;
    HANDLE snapshot;
    DWORD pid = 0;
    LARGE_INTEGER frequency, last, now;
    int seconds, new_rate, after, second, previous = 0;

    if (argc < 2) { fprintf(stderr, "usage: game_speed <seconds> [rate] [after]\n"); return 1; }
    seconds = atoi(argv[1]);
    new_rate = argc > 2 ? atoi(argv[2]) : 0;
    after = argc > 3 ? atoi(argv[3]) : 0;

    snapshot = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
    pe.dwSize = sizeof pe;
    if (Process32First(snapshot, &pe))
        do { if (!_stricmp(pe.szExeFile, "qpr2_recomp.exe")) pid = pe.th32ProcessID; }
        while (Process32Next(snapshot, &pe));
    CloseHandle(snapshot);
    s_process = pid ? OpenProcess(PROCESS_QUERY_INFORMATION | PROCESS_VM_READ |
                                  PROCESS_VM_WRITE | PROCESS_VM_OPERATION, FALSE, pid) : NULL;
    if (!s_process) { fprintf(stderr, "the game is not running\n"); return 1; }

    SymSetOptions(SYMOPT_UNDNAME);
    symbol->SizeOfStruct = sizeof(SYMBOL_INFO);
    symbol->MaxNameLen = 255;
    if (!SymInitialize(s_process, NULL, TRUE) || !SymFromName(s_process, "g_xbox_mem_offset", symbol)) {
        fprintf(stderr, "cannot find the game's memory\n");
        return 1;
    }
    {
        SIZE_T got = 0;
        if (!ReadProcessMemory(s_process, (void *)symbol->Address, &s_guest, sizeof s_guest, &got)) return 1;
    }

    QueryPerformanceFrequency(&frequency);
    QueryPerformanceCounter(&last);
    guest_read(STEPS, &previous);
    for (second = 1; second <= seconds; second++) {
        int rate = 0, steps = 0;
        double elapsed, per_second;
        Sleep(1000);
        QueryPerformanceCounter(&now);
        if (!guest_read(RATE, &rate) || !guest_read(STEPS, &steps)) break;
        elapsed = (double)(now.QuadPart - last.QuadPart) / frequency.QuadPart;
        per_second = (steps - previous) / elapsed;
        if (rate > 0 && steps != previous)
            printf("t=%-3d rate=%-3d steps/s=%6.1f speed=%.2fx\n", second, rate, per_second, per_second / rate);
        previous = steps;
        last = now;
        if (new_rate && second == after && rate > 0) {
            SIZE_T put = 0;
            WriteProcessMemory(s_process, (void *)(s_guest + RATE), &new_rate, 4, &put);
            printf("t=%-3d wrote rate=%d\n", second, new_rate);
        }
        fflush(stdout);
    }
    return 0;
}
