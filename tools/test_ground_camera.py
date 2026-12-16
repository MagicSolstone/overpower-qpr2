"""The camera our ground is drawn with (src\\render\\ground_camera.h), tried with the game's own code by
ground_camera_test.c. Needs a C compiler on PATH (cc or gcc; on Windows run it in WSL), else it is skipped.
py -3 tools\\test_ground_camera.py"""
import shutil
import subprocess
import tempfile
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
CC = shutil.which("cc") or shutil.which("gcc")


class Camera(unittest.TestCase):
    @unittest.skipUnless(CC, "no C compiler")
    def test_camera(self):
        with tempfile.TemporaryDirectory() as folder:
            program = Path(folder) / "ground_camera_test"
            render = ROOT / "src" / "render"
            subprocess.run([CC, "-std=c11", "-O2", "-Wall", "-Wextra", "-Werror", "-I", str(render),
                            str(ROOT / "tools" / "ground_camera_test.c"), str(render / "ground_camera.c"),
                            "-lm", "-o", str(program)], check=True)
            done = subprocess.run([str(program)], capture_output=True, text=True)
            self.assertEqual(done.returncode, 0, done.stdout)


if __name__ == "__main__":
    unittest.main()
