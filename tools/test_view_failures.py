"""The Studio's view when something goes wrong: never blank, never silent. Runs test_view_failures.js in Node with
Playwright; without them it is skipped. No game files needed: py -3 tools\\test_view_failures.py"""
import shutil
import subprocess
import unittest
from pathlib import Path


class ViewFailures(unittest.TestCase):
    @unittest.skipUnless(shutil.which("node"), "needs Node")
    def test_view_failures(self):
        ran = subprocess.run(["node", str(Path(__file__).with_name("test_view_failures.js"))], capture_output=True, text=True, timeout=120)
        self.assertEqual(ran.returncode, 0, ran.stdout + ran.stderr)
        if "skipped" in ran.stdout:
            self.skipTest("needs Playwright")


if __name__ == "__main__":
    unittest.main()
