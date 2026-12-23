"""What the game draws after a custom map's own ground is there: after_ground_test.c with the real renderer and scenery code,
as test_quad_shadows.py builds and runs it (needs the same; QPR2_TEST_PICTURES keeps the pictures).
python3 tools/test_after_ground.py"""
import subprocess
import tempfile
import unittest
from pathlib import Path

from test_ground_tiles import write
from test_hidden import hill
from test_quad_shadows import READY, build


@unittest.skipUnless(READY, "no compiler or development files")
class AfterGround(unittest.TestCase):
    def test_leaves_riders_and_display_are_drawn(self):
        with tempfile.TemporaryDirectory() as folder:
            program = build(folder, "after_ground_test.c")
            ground = Path(folder) / "ground.tiles"
            write(ground, 16, 16, -1024.0, -1024.0, 2.0, hill, lambda c, r: 10, n=64)
            ran = subprocess.run([program, folder + "/cache", str(ground)], cwd=folder, capture_output=True, text=True, timeout=300)
            print(ran.stdout, ran.stderr[-3000:] if ran.returncode else "")
            self.assertEqual(ran.returncode, 0)


if __name__ == "__main__":
    unittest.main()
