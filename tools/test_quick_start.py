"""Straight into a map: the way through the menus (src/render/quick_start.c, against stand-in menus), and the copy of
a map that Test from here starts."""
import os
import shutil
import struct
import subprocess
import sys
import tempfile
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
sys.path.insert(0, str(ROOT / "tools"))
import track_editor as editor  # noqa: E402


class Menus(unittest.TestCase):
    def test_the_way_through_the_menus(self):
        gcc = shutil.which("gcc") or shutil.which("clang")
        if not gcc:
            self.skipTest("no C compiler")
        with tempfile.TemporaryDirectory() as folder:
            program = os.path.join(folder, "test")
            subprocess.run([gcc, "-w", "-o", program, str(ROOT / "tools/quick_start_test.c"),
                            str(ROOT / "src/render/quick_start.c")], check=True)
            done = subprocess.run([program, os.path.join(folder, "ways.txt")], capture_output=True, text=True)
            self.assertEqual(done.returncode, 0, done.stdout)


def box(name, x, y, z):
    return name.encode().ljust(64, b"\0") + struct.pack("<15f", x, y, z, 1, 1, 1, 1, 0, 0, 0, 1, 0, 0, 0, 1)


class Copy(unittest.TestCase):
    def setUp(self):
        self.home = Path(tempfile.mkdtemp())
        self.addCleanup(shutil.rmtree, self.home)
        self.was = editor.TRACKS, editor.MODS, editor.DISC, os.environ.get("QPR2_PLAY_REQUEST")
        editor.TRACKS, editor.MODS, editor.DISC = self.home / "mods/tracks", self.home / "mods/files", self.home / "disc"
        os.environ["QPR2_PLAY_REQUEST"] = str(self.home / "play-request.json")
        self.addCleanup(self.back)
        self.row = editor.TRACKS / "hills/files" / editor.row_path("Dunes1")
        self.row.parent.mkdir(parents=True)
        self.row.write_bytes(b"\1" * 8 + b"".join(box(f"Start{i + 1}", 3 * i, 5, 0) for i in range(8))
                             + box("Checkpoint 1", 9, 9, 9))
        (editor.TRACKS / "hills/track.json").write_text('{"name": "Hills", "mode": "race", "base": "Dunes1"}')
        (editor.DISC / editor.row_path("Dunes1")).parent.mkdir(parents=True)
        (editor.DISC / editor.row_path("Dunes1")).write_bytes(self.row.read_bytes())

    def back(self):
        editor.TRACKS, editor.MODS, editor.DISC, request = self.was
        os.environ.pop("QPR2_PLAY_REQUEST")
        if request:
            os.environ["QPR2_PLAY_REQUEST"] = request

    def grid(self):
        return [b for b in editor.track_data.boxes(self.row.read_bytes()) if b["name"].startswith("Start")]

    def request(self):
        return editor.json.loads((self.home / "play-request.json").read_text())

    def test_the_whole_map(self):
        editor.request_play("@hills", None)
        self.assertEqual(self.request(), {"track": "@hills"})

    def test_from_here(self):
        before = self.row.read_bytes()
        moved = [{"at": b["at"], "position": [b["position"][0] + 100, 7, 50], "rotation": [0, 0, -1, 0, 1, 0, 1, 0, 0]}
                 for b in self.grid()]
        editor.request_play("@hills", moved)
        wanted = self.request()
        self.assertEqual(wanted["track"], "@hills")
        copy = Path(wanted["tracks"]) / "hills"
        self.assertTrue((copy / "track.json").is_file())
        new = editor.track_data.boxes((copy / "files" / editor.row_path("Dunes1")).read_bytes())
        self.assertEqual([b["position"] for b in new if b["name"].startswith("Start")],
                         [[3 * i + 100, 7, 50] for i in range(8)])
        self.assertEqual([b["position"] for b in new if b["name"].startswith("Check")], [[9, 9, 9]])
        self.assertEqual(self.row.read_bytes(), before, "the map itself is as it was")
        editor.request_play("@hills", moved)
        self.assertNotEqual(self.request()["tracks"], wanted["tracks"], "never into the copy a game may have open")

    def test_only_start_positions_move(self):
        at = next(b["at"] for b in editor.track_data.boxes(self.row.read_bytes()) if b["name"].startswith("Check"))
        with self.assertRaises(ValueError):
            editor.request_play("@hills", [{"at": at, "position": [0, 0, 0], "rotation": [1, 0, 0, 0, 1, 0, 0, 0, 1]}])
        with self.assertRaises(ValueError):
            editor.request_play("@hills", [])
        self.assertFalse((self.home / "play-request.json").exists())


if __name__ == "__main__":
    unittest.main()
