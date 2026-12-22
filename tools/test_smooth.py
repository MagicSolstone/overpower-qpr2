"""Motion between the game's frames: smooth_test.c rides made-up races whose every position is known and
measures how far the pictures in between are from the truth. Needs a C compiler, else it is skipped.
python3 tools/test_smooth.py"""
import shutil
import subprocess
import tempfile
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
CC = shutil.which("gcc") or shutil.which("clang")


@unittest.skipUnless(CC, "no compiler")
class Smooth(unittest.TestCase):
    def build(self, folder, name, *sources):
        program = str(Path(folder) / name)
        subprocess.run([CC, "-O2", "-w", "-o", program, str(ROOT / "tools" / (name + ".c")),
                        *(str(ROOT / "src" / "render" / s) for s in sources), "-lm"], check=True)
        return program

    def test_everything_is_where_it_was(self):
        with tempfile.TemporaryDirectory() as folder:
            done = subprocess.run([self.build(folder, "smooth_test", "smooth.c", "motion.c")], capture_output=True, text=True)
            self.assertEqual(done.returncode, 0, done.stdout)

    def test_it_runs_evenly_on_any_screen(self):
        with tempfile.TemporaryDirectory() as folder:
            done = subprocess.run([self.build(folder, "pace_test", "pace.c")], capture_output=True, text=True)
            self.assertEqual(done.returncode, 0, done.stdout)


if __name__ == "__main__":
    unittest.main()
