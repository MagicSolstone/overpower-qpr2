"""Shaping the ground under part of a trail (shape.js): only that part may change. Needs Node, else
it is skipped. No game files needed: py -3 tools\\test_trail_shape.py"""
import shutil
import subprocess
import unittest
from pathlib import Path


@unittest.skipUnless(shutil.which("node"), "no Node")
class TrailShape(unittest.TestCase):
    def test_only_the_chosen_part_changes(self):
        ran = subprocess.run(["node", str(Path(__file__).with_name("test_trail_shape.js"))], capture_output=True, text=True, timeout=60)
        self.assertEqual(ran.returncode, 0, ran.stderr)

    def test_the_height_view(self):
        ran = subprocess.run(["node", str(Path(__file__).with_name("test_trail_profile.js"))], capture_output=True, text=True, timeout=60)
        self.assertEqual(ran.returncode, 0, ran.stderr)

    def test_points_in_hand(self):
        ran = subprocess.run(["node", str(Path(__file__).with_name("test_trail_points.js"))], capture_output=True, text=True, timeout=60)
        self.assertEqual(ran.returncode, 0, ran.stderr)


if __name__ == "__main__":
    unittest.main()
