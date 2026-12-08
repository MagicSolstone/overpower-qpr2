/* Frame rate and physics rate settings. A PC addition, not game code.
 *
 *   QPR2_FRAME_RATE    20 to 360. Holds menus and races to this rate and turns
 *                      the runtime's own 60 fps limit off.
 *   QPR2_PHYSICS_RATE  60 to 360. Race steps per second.
 *
 * Unset, nothing changes. A race frame shorter than one step counts as a whole
 * step, so the physics rate is raised to the frame rate when that is higher. */
#include <stdio.h>
#include <stdlib.h>
#ifdef _WIN32
#include <windows.h>
#include <mmsystem.h>   /* timeBeginPeriod */
#endif
#include "rates.h"

static int s_frame, s_physics;

static int setting(const char *name, int low, int high)
{
    const char *text = getenv(name);
    int value = text ? atoi(text) : 0;
    return value >= low && value <= high ? value : 0;
}

void Rates_Init(void)
{
#ifdef _WIN32
    /* Windows rounds short waits up to about 15.6 ms unless a program asks for
     * 1 ms. The runtime's polling and timer loops are written for 1 ms, and
     * without this only the profiling builds happened to get it. */
    timeBeginPeriod(1);
    s_frame = setting("QPR2_FRAME_RATE", 20, 360);
    s_physics = setting("QPR2_PHYSICS_RATE", 60, 360);
    if (s_frame || s_physics) {
        if (!s_physics)
            s_physics = 60;
        if (s_physics < s_frame)
            s_physics = s_frame;
    }
    if (s_frame)
        _putenv_s("RECOMP_FRAME_LIMIT", "0");
    fprintf(stderr, "[RATES] frame=%d physics=%d (0: the game's own)\n", s_frame, s_physics);
#endif                  /* other systems: not written yet, so ignored */
}

int Rates_Frame(void)   { return s_frame; }
int Rates_Physics(void) { return s_physics; }

#ifdef _WIN32
static LONGLONG s_started;      /* when the current frame began */
#endif

void Rates_Sleep(void)
{
#ifdef _WIN32
    static HANDLE timer;
    LARGE_INTEGER frequency, now, wait;
    LONGLONG left_us;

    if (!timer)
        timer = CreateWaitableTimerExW(NULL, NULL,
            0x00000002 /* CREATE_WAITABLE_TIMER_HIGH_RESOLUTION */, TIMER_ALL_ACCESS);
    QueryPerformanceFrequency(&frequency);
    QueryPerformanceCounter(&now);
    left_us = 1000000 / s_frame - (now.QuadPart - s_started) * 1000000 / frequency.QuadPart;
    wait.QuadPart = -(left_us - 1000) * 10;     /* wake 1 ms early */
    if (left_us > 1500 && left_us <= 1000000 / s_frame && timer &&
        SetWaitableTimer(timer, &wait, 0, NULL, NULL, FALSE))
        WaitForSingleObject(timer, 100);
#endif
}

void Rates_FrameStarted(void)
{
#ifdef _WIN32
    LARGE_INTEGER now;
    QueryPerformanceCounter(&now);
    s_started = now.QuadPart;
#endif
}
