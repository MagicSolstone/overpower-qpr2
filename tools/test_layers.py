"""The Studio's right panel and its Layers tab (layers.js). Needs Node, else it is skipped. No game files needed:
py -3 tools\\test_layers.py"""
import shutil
import subprocess
import unittest
from pathlib import Path


@unittest.skipUnless(shutil.which("node"), "no Node")
class Layers(unittest.TestCase):
    def test_the_tab_and_the_page(self):
        ran = subprocess.run(["node", str(Path(__file__).with_name("test_layers.js"))], capture_output=True, text=True, timeout=60)
        self.assertEqual(ran.returncode, 0, ran.stderr)


if __name__ == "__main__":
    unittest.main()
