"""The Studio's 3D view against the game: cast shadows and lamps. Runs test_view_light.js in Node with
Playwright; without them it is skipped. No game files needed: py -3 tools\\test_view_light.py"""
import shutil
import subprocess
import unittest
from pathlib import Path


class ViewLight(unittest.TestCase):
    @unittest.skipUnless(shutil.which("node"), "needs Node")
    def test_view_light(self):
        ran = subprocess.run(["node", str(Path(__file__).with_name("test_view_light.js"))], capture_output=True, text=True, timeout=120)
        self.assertEqual(ran.returncode, 0, ran.stdout + ran.stderr)
        if "skipped" in ran.stdout:
            self.skipTest("needs Playwright")


if __name__ == "__main__":
    unittest.main()
