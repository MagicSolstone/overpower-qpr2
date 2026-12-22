/* Frame rate and physics rate settings. A PC addition, not game code.
 *
 *   QPR2_FRAME_RATE    20 to 360. Holds menus and races to this rate and turns
 *                      the runtime's own 60 fps limit off. "screen": a picture each
 *                      time the screen takes one, whatever its rate and however it varies.
 *   QPR2_PHYSICS_RATE  60 to 360. Race steps per second.
 *
 * Unset, nothing changes. Above 60 fps, our Vulkan renderer smooths the motion
 * itself (render/smooth.c): the game keeps 60 frames and 60 steps a second, as
 * on the console, whose physics depend on it.
 *
 * Without that (another renderer, or QPR2_SMOOTH=0) the game draws every frame.
 * A race frame shorter than one step counts as a whole step, so the physics
 * rate is then raised to the frame rate. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#ifdef _WIN32
#include <windows.h>
#include <mmsystem.h>   /* timeBeginPeriod */
#else
#include <time.h>
#endif
#include "rates.h"

static int s_frame, s_physics, s_output;

static int can_smooth(void)
{
    const char *ours = getenv("QPR2_LIVE_ONLY"), *off = getenv("QPR2_SMOOTH");
#ifdef _WIN32
    const char *renderer = getenv("QPR2_RENDERER");
    if (!renderer || strcmp(renderer, "vulkan"))
        return 0;
#endif
    return ours && *ours && strcmp(ours, "0") && !(off && !strcmp(off, "0"));
}

static int setting(const char *name, int low, int high)
{
    const char *text = getenv(name);
    int value = text ? !strcmp(text, "screen") ? RATES_SCREEN : atoi(text) : 0;
    return value >= low && value <= high ? value : 0;
}

void Rates_Init(void)
{
#ifdef _WIN32
    /* Windows rounds short waits up to about 15.6 ms unless a program asks for
     * 1 ms. The runtime's polling and timer loops are written for 1 ms, and
     * without this only the profiling builds happened to get it. */
    timeBeginPeriod(1);
#endif
    s_frame = setting("QPR2_FRAME_RATE", 20, 360);
    s_physics = setting("QPR2_PHYSICS_RATE", 60, 360);
    if (s_frame > 60 && can_smooth()) {
        s_output = s_frame;
        s_frame = s_physics = 60;
    } else if (s_frame > 60 || s_physics > 60) {
        /* Without the smoothing, faster steps change how the game plays. */
        fprintf(stderr, "[RATES] above 60 needs the Vulkan renderer; using 60\n");
        s_frame = s_physics = 60;
    }
    if (s_frame || s_physics) {
        if (!s_physics)
            s_physics = 60;
        if (s_physics < s_frame)
            s_physics = s_frame;
    }
    if (s_frame)
#ifdef _WIN32
        _putenv_s("RECOMP_FRAME_LIMIT", "0");
#else
        setenv("RECOMP_FRAME_LIMIT", "0", 1);
#endif
    fprintf(stderr, "[RATES] frame=%d physics=%d (0: the game's own) smoothed to=%d\n",
            s_frame, s_physics, s_output);
}

int Rates_Frame(void)   { return s_frame; }
int Rates_Physics(void) { return s_physics; }
int Rates_Output(void)  { return s_output; }

/* Changes the smoothing rate while the game runs; at 60 its frames are shown as they are. Only where smoothing is
 * already on: the game's own steps stay at 60. */
void Rates_SetOutput(int rate)
{
    if (s_output && rate >= 60 && rate <= 360)
        s_output = rate;
}

#ifdef _WIN32
static LONGLONG s_started;      /* when the current frame began */
#else
static long long s_started;     /* when the current frame began, in microseconds */

static long long now_us(void)
{
    struct timespec now;
    clock_gettime(CLOCK_MONOTONIC, &now);
    return (long long)now.tv_sec * 1000000 + now.tv_nsec / 1000;
}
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
#else
    long long left_us = 1000000 / s_frame - (now_us() - s_started);
    if (left_us > 1500 && left_us <= 1000000 / s_frame) {
        struct timespec wait = { 0, (long)(left_us - 1000) * 1000 };    /* wake 1 ms early */
        nanosleep(&wait, NULL);
    }
#endif
}

void Rates_FrameStarted(void)
{
#ifdef _WIN32
    LARGE_INTEGER now;
    QueryPerformanceCounter(&now);
    s_started = now.QuadPart;
#else
    s_started = now_us();
#endif
}
