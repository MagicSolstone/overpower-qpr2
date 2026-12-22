/* Included before everything when Windows is built with MinGW (tools\make_windows_test.py): its C library has no timespec_get. */
#ifndef QPR2_MINGW_COMPAT_H
#define QPR2_MINGW_COMPAT_H
#include <time.h>
#ifndef TIME_UTC
#define TIME_UTC 1
#define timespec_get(at, base) (clock_gettime(CLOCK_REALTIME, (at)) ? 0 : (base))
#endif
#endif
