"""Shadows under quads on ground of our own: quad_shadow_test.c draws them with the real renderer and
measures where they fall. Needs a C compiler and the Vulkan, glslang and SDL2 development files
(Linux or WSL; a software Vulkan such as llvmpipe will do), else it is skipped.
python3 tools/test_quad_shadows.py"""
import shutil
import subprocess
import tempfile
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
CC, CXX = shutil.which("gcc"), shutil.which("g++")
NEEDED = ("vulkan/vulkan.h", "glslang/Include/glslang_c_interface.h", "SDL2/SDL.h")
READY = CC and CXX and all((Path("/usr/include") / n).is_file() for n in NEEDED)


@unittest.skipUnless(READY, "no compiler or development files")
class QuadShadows(unittest.TestCase):
    def test_they_fall_where_the_light_puts_them(self):
        render = ROOT / "src" / "render"
        with tempfile.TemporaryDirectory() as folder:
            include = ["-I", str(render), "-I", "/usr/include/SDL2"]
            objects = []
            for source in (ROOT / "tools" / "quad_shadow_test.c", render / "vulkan" / "vk_shaders.c", render / "vulkan" / "vk_entry_point.cpp",
                           render / "smooth.c", render / "draw_common.c", render / "texture_format.c", render / "vsh_hlsl.c", render / "psh_hlsl.c"):
                objects.append(str(Path(folder) / (source.name + ".o")))
                tool = [CXX] if source.suffix == ".cpp" else [CC, "-std=gnu11"]
                subprocess.run(tool + ["-O1", "-w", "-c", *include, str(source), "-o", objects[-1]], check=True)
            program = str(Path(folder) / "test")
            subprocess.run([CXX, *objects, "-o", program, "-lvulkan", "-lSDL2", "-Wl,--start-group", "-lglslang", "-lMachineIndependent",
                            "-lGenericCodeGen", "-lOSDependent", "-lSPIRV", "-lSPIRV-Tools-opt", "-lSPIRV-Tools",
                            "-lglslang-default-resource-limits", "-Wl,--end-group", "-lm", "-lpthread"], check=True)
            ran = subprocess.run([program, folder + "/cache"], cwd=folder, capture_output=True, text=True, timeout=300)
            print(ran.stdout, ran.stderr[-1500:])
            self.assertEqual(ran.returncode, 0)


if __name__ == "__main__":
    unittest.main()
