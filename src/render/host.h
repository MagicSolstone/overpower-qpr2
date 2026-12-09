/* The Windows calls our code uses for threads, events, locks and time: from
 * Windows itself, or from the runtime's stand-in elsewhere. */
#ifndef QPR2_HOST_H
#define QPR2_HOST_H

#ifdef _WIN32
#include <windows.h>
#else
#include <string.h>
#include "platform/win32_compat.h"
#ifndef MAX_PATH
#define MAX_PATH 260
#endif
#endif

#endif
