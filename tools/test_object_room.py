"""Room for more objects on a map: src/decomp/object_room.c against made-up memory (object_room_test.c), the Studio's
limits against it (test_object_room.js), and the triangle counts they rest on. py -3 tools\\test_object_room.py"""
import re
import shutil
import struct
import subprocess
import tempfile
import unittest
from pathlib import Path

import models
from test_solid import UP, rom

ROOT = Path(__file__).resolve().parent.parent
CC = shutil.which("cc") or shutil.which("gcc")
TYPES = "#include <stdint.h>\nextern uint32_t g_ecx, g_esp;\n"        # what the recomp's own header gives


class Room(unittest.TestCase):
    @unittest.skipUnless(CC, "no C compiler")
    def test_the_game_gets_the_room(self):
        with tempfile.TemporaryDirectory() as folder:
            types = Path(folder) / "recomp" / "gen" / "recomp_types.h"
            types.parent.mkdir(parents=True)
            types.write_text(TYPES)
            program = Path(folder) / "object_room_test"
            decomp = ROOT / "src" / "decomp"
            subprocess.run([CC, "-std=c11", "-O2", "-Wall", "-Wextra", "-Werror", "-I", folder, "-I", str(decomp),
                            str(ROOT / "tools" / "object_room_test.c"), str(decomp / "object_room.c"),
                            "-o", str(program)], check=True)
            done = subprocess.run([str(program)], capture_output=True, text=True)
            self.assertEqual(done.returncode, 0, done.stdout)

    @unittest.skipUnless(shutil.which("node"), "no node")
    def test_the_studio_stops_in_time(self):
        done = subprocess.run(["node", str(ROOT / "tools" / "test_object_room.js")], capture_output=True, text=True)
        self.assertEqual(done.returncode, 0, done.stdout + done.stderr)

    def test_the_two_agree(self):
        game = dict(re.findall(r"#define (\w+_ROOM)\s+(\d+)", (ROOT / "src/decomp/object_room.h").read_text("utf-8")))
        studio = dict(re.findall(r"const (MOST_\w+) = (\d+);", (ROOT / "tools/course.js").read_text("utf-8")))
        # the game's own: up to 100 for quads, riders and gates; and 64 models a small map's ground is made of
        self.assertGreaterEqual(int(game["DRAWN_ROOM"]) - int(studio["MOST_OBJECTS"]), 164)
        self.assertGreaterEqual(int(game["SOLID_ROOM"]), int(studio["MOST_SOLID"]))
        wrapped = (ROOT / "src/decomp/traces.def").read_text("utf-8")
        for address in re.findall(r"case 0x([0-9A-F]{8})u", (ROOT / "src/decomp/object_room.c").read_text("utf-8")):
            self.assertIn(f"TRACE({address},", wrapped)

    def test_counts(self):
        wall = rom([(0, 0, 0), (1, 0, 0), (0, 1, 0)], (0, 0, 1))
        for data in (wall, rom(UP, (0, 1, 0))):
            self.assertEqual(models.most_solid(data), 2)
            self.assertLessEqual(len(models.solid_triangles(data)), 2)
        self.assertEqual(models.most_solid(b"nonsense"), 0)
        with tempfile.TemporaryDirectory() as folder:
            ink = Path(folder) / "a.ink"
            ink.write_bytes(models.write_ink(models.solid_triangles(wall)))
            self.assertEqual(models.ink_triangles(ink), 2)
            ink.write_bytes(struct.pack("<II", 1, 9))
            self.assertEqual(models.ink_triangles(ink), 0)
            ink.write_bytes(b"x")
            self.assertEqual(models.ink_triangles(ink), 0)


if __name__ == "__main__":
    unittest.main()
