"""Light and shadow on maps of our own: quad_shadow_test.c draws made-up frames with the real renderer and
scenery code and holds every pixel against the sun's rays. Set QPR2_TEST_PICTURES to a folder to keep the
pictures, QPR2_VK_VALIDATE=1 to have Vulkan's own checks listen. Needs a C compiler and the Vulkan, glslang and SDL2 development files
(Linux or WSL; a software Vulkan such as llvmpipe will do), else it is skipped.
python3 tools/test_quad_shadows.py"""
import os
import shutil
import subprocess
import tempfile
import unittest
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path

from test_ground_tiles import write

ROOT = Path(__file__).resolve().parent.parent
CC, CXX = shutil.which("gcc"), shutil.which("g++")
NEEDED = ("vulkan/vulkan.h", "glslang/Include/glslang_c_interface.h", "SDL2/SDL.h")
READY = CC and CXX and all((Path("/usr/include") / n).is_file() for n in NEEDED)

# the few Windows calls scenery.c makes, for a build without the game's runtime
THREADS = """
#include <pthread.h>
#include <stdint.h>
#include <stdlib.h>
typedef unsigned DWORD; typedef void *HANDLE, *LPVOID; typedef long LONG;
#define WINAPI
#define FALSE 0
#define INFINITE 0xFFFFFFFFu
#define WAIT_OBJECT_0 0
typedef struct { pthread_mutex_t lock; pthread_cond_t set; int on; } Event;
static inline HANDLE CreateEventA(void *a, int b, int c, const char *d) {
    Event *e = calloc(1, sizeof *e); (void)a; (void)b; (void)c; (void)d;
    pthread_mutex_init(&e->lock, 0); pthread_cond_init(&e->set, 0); return e; }
static inline int SetEvent(HANDLE h) { Event *e = h;
    pthread_mutex_lock(&e->lock); e->on = 1; pthread_cond_signal(&e->set); pthread_mutex_unlock(&e->lock); return 1; }
static inline DWORD WaitForSingleObject(HANDLE h, DWORD ms) { Event *e = h; int on;
    pthread_mutex_lock(&e->lock); while (ms && !e->on) pthread_cond_wait(&e->set, &e->lock);
    on = e->on; e->on = 0; pthread_mutex_unlock(&e->lock); return on ? 0 : 0x102; }
static inline HANDLE CreateThread(void *a, size_t b, DWORD (*run)(void *), void *with, DWORD c, void *d) {
    static pthread_t t; (void)a; (void)b; (void)c; (void)d;
    return pthread_create(&t, 0, (void *(*)(void *))run, with) ? 0 : &t; }
static inline int CloseHandle(HANDLE h) { (void)h; return 1; }
"""


def build(folder, test):
    """tools/<test> with the real renderer and scenery code, as a program in `folder`."""
    render = ROOT / "src" / "render"
    (Path(folder) / "platform").mkdir()
    (Path(folder) / "platform" / "win32_compat.h").write_text(THREADS)
    include = ["-I", folder, "-I", str(render), "-I", "/usr/include/SDL2"]
    objects, commands = [], []
    for source in (ROOT / "tools" / test, render / "vulkan" / "vk_shaders.c", render / "vulkan" / "vk_entry_point.cpp",
                   render / "scenery.c", render / "ground_camera.c", render / "ground_mesh.c", render / "ground_grid.c",
                   render / "roads.c", render / "water.c", render / "smooth.c", render / "motion.c", render / "draw_common.c", render / "texture_format.c", render / "vsh_hlsl.c", render / "psh_hlsl.c"):
        objects.append(str(Path(folder) / (source.name + ".o")))
        tool = [CXX] if source.suffix == ".cpp" else [CC, "-std=gnu11"]
        commands.append(tool + ["-O1", "-w", "-c", *include, str(source), "-o", objects[-1]])
    with ThreadPoolExecutor(max(1, (os.cpu_count() or 2) // 2)) as several:
        list(several.map(lambda command: subprocess.run(command, check=True), commands))
    program = str(Path(folder) / "test")
    subprocess.run([CXX, *objects, "-o", program, "-lvulkan", "-lSDL2", "-Wl,--start-group", "-lglslang", "-lMachineIndependent",
                    "-lGenericCodeGen", "-lOSDependent", "-lSPIRV", "-lSPIRV-Tools-opt", "-lSPIRV-Tools",
                    "-lglslang-default-resource-limits", "-Wl,--end-group", "-lm", "-lpthread"], check=True)
    return program


@unittest.skipUnless(READY, "no compiler or development files")
class QuadShadows(unittest.TestCase):
    def test_they_fall_where_the_light_puts_them(self):
        with tempfile.TemporaryDirectory() as folder:
            program = build(folder, "quad_shadow_test.c")
            # 8 km of flat ground, its heights 8 m apart
            ground = Path(folder) / "ground.tiles"
            write(ground, 32, 32, -4096.0, -4096.0, 8.0, lambda c, r: 0, lambda c, r: 10 if (c // 9 + r // 7) % 3 else 9, n=32)
            ran = subprocess.run([program, folder + "/cache", str(ground)], cwd=folder, capture_output=True, text=True, timeout=300)
            print(ran.stdout, ran.stderr[-1500:] if ran.returncode else "")
            print("\n".join(x for x in ran.stderr.splitlines() if x.startswith("[WORLD] v") or x.startswith("[Q") or "rror" in x)[:3000])
            self.assertEqual(ran.returncode, 0)


if __name__ == "__main__":
    unittest.main()
