"""Room for the models of a frame: src/render/capture.c against made-up memory (capture_room_test.c). When it ran out,
leaves, text and riders put back on the track went missing. py -3 tools\\test_capture_room.py"""
import os
import platform
import shutil
import subprocess
import tempfile
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
CC = shutil.which("cc") or shutil.which("gcc")
# what the recomp's own headers give
TYPES = """#include <stdint.h>
extern uint32_t g_eax, g_ecx, g_edx, g_esp;
extern uint8_t g_memory[];
#define XBOX_PTR(a) (g_memory + ((a) & 0x07FFFFFFu))
#define MEM32(a) (*(uint32_t *)XBOX_PTR(a))
"""
HOST = """#include <stdint.h>
#include <stddef.h>
typedef unsigned long DWORD; typedef int BOOL; typedef long LONG; typedef void *HANDLE; typedef union { long long QuadPart; } LARGE_INTEGER;
int QueryPerformanceCounter(LARGE_INTEGER *t); int QueryPerformanceFrequency(LARGE_INTEGER *t); DWORD GetTickCount(void);
LONG InterlockedCompareExchange(volatile LONG *at, LONG to, LONG was);
"""


class Room(unittest.TestCase):
    @unittest.skipUnless(CC, "no C compiler")
    def test_nothing_is_left_out(self):
        with tempfile.TemporaryDirectory() as folder:
            types = Path(folder) / "recomp" / "gen" / "recomp_types.h"
            types.parent.mkdir(parents=True)
            types.write_text(TYPES)
            (Path(folder) / "platform").mkdir()
            (Path(folder) / "platform" / "win32_compat.h").write_text(HOST)
            program = Path(folder) / "capture_room_test"
            # only the part that is tested is kept, so the rest of the game need not be there
            subprocess.run([CC, "-std=gnu11", "-O2", *(["-msse4.2"] if platform.machine().lower() in ("x86_64", "amd64") else ["-march=armv8-a+crc"]), "-w", "-ffunction-sections", "-fdata-sections", "-Wl,--gc-sections",
                            "-I", folder, "-I", str(ROOT / "src" / "render"), "-I", str(ROOT / "src"),
                            str(ROOT / "tools" / "capture_room_test.c"), "-lm", "-o", str(program)], check=True)
            (Path(folder) / "mods" / "tracks").mkdir(parents=True)
            (Path(folder) / "logs").mkdir()
            done = subprocess.run([str(program)], capture_output=True, text=True,
                                  env={**os.environ, "QPR2_TRACKS": str(Path(folder) / "mods" / "tracks")})
            self.assertEqual(done.returncode, 0, done.stdout + done.stderr)


if __name__ == "__main__":
    unittest.main()
