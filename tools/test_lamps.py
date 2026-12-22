"""Lamps in the Studio as things of the map (lamps.js): runs test_lamps.js in Node with Playwright, else it is
skipped; and what the server keeps of them. No game files needed: python tools/test_lamps.py"""
import json
import shutil
import subprocess
import sys
import tempfile
import unittest
from pathlib import Path
from types import SimpleNamespace

sys.path.insert(0, str(Path(__file__).parent))
import track_editor


class Kept(unittest.TestCase):
    def test_in_the_map(self):
        with tempfile.TemporaryDirectory() as folder:
            info = Path(folder) / "track.json"
            info.write_text('{"name": "x"}')
            target = SimpleNamespace(folder=Path(folder) / "Dunes1")
            track_editor.set_lights(target, [{"x": 1.234, "y": 2, "z": 3, "color": "#102030", "radius": 900, "intensity": 3}])
            self.assertEqual(json.loads(info.read_text())["lights"],
                             [{"x": 1.23, "y": 2.0, "z": 3.0, "color": "#102030", "radius": 200.0, "intensity": 3.0}])
            with self.assertRaises(ValueError):
                track_editor.set_lights(target, [{"x": 0, "y": 0, "z": 0}] * 65)
            track_editor.set_lights(target, [])
            self.assertNotIn("lights", json.loads(info.read_text()))

    def test_in_a_group(self):
        was = track_editor.PREFABS
        with tempfile.TemporaryDirectory() as folder:
            track_editor.PREFABS = Path(folder)
            try:
                post = {"name": "Post.clm", "offset": [0, 0, 0], "size": [1, 1, 1], "rotation": [1, 0, 0, 0, 1, 0, 0, 0, 1]}
                lamp = {"name": "Lamp 4", "offset": [0, 6, 1], "size": [30] * 3, "rotation": post["rotation"],
                        "lamp": {"color": "#ff0000", "radius": 30, "intensity": 2}}
                track_editor.save_prefab("Street light", [post, lamp])
                kept = track_editor.list_prefabs()[0]["items"]
                self.assertEqual(kept[0], post)
                self.assertEqual(kept[1], {"name": "Lamp", "offset": [0.0, 6.0, 1.0], "lamp": lamp["lamp"]})
                with self.assertRaises(ValueError):
                    track_editor.save_prefab("Bad", [{**lamp, "lamp": {"color": "red"}}])
            finally:
                track_editor.PREFABS = was


@unittest.skipUnless(shutil.which("node"), "no node")
class Studio(unittest.TestCase):
    def test_the_page(self):
        ran = subprocess.run(["node", str(Path(__file__).with_name("test_lamps.js"))], capture_output=True, text=True, timeout=120)
        print(ran.stdout)
        self.assertEqual(ran.returncode, 0, ran.stdout + ran.stderr)


if __name__ == "__main__":
    unittest.main()
