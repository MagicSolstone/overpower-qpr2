"""Boost pads: src/decomp/boost_pads.c against made-up memory (boost_pads_test.c), fed with the file tools\\water.py
writes. python3 tools/test_boost_pads.py"""
import math
import re
import shutil
import struct
import subprocess
import tempfile
import unittest
from pathlib import Path

import track_data
import water
from test_object_room import CC, ROOT, TYPES


def row(boxes=(), things=()):
    """A map's file with only its two tables."""
    data = bytearray(b"\1" * 0x40)
    struct.pack_into("<I", data, 0x18, 1)
    struct.pack_into("<I", data, 0x24, 1)
    data += b"Start1".ljust(64, b"\0") + struct.pack("<15f", 0, 5, 0, 1, 1, 1, 1, 0, 0, 0, 1, 0, 0, 0, 1)
    data += bytes(4) + track_data.new_object("hut")
    track_data.restructure(data, [dict(b, kind=k) for k, found in (("water", boxes), ("object", things)) for b in found], [])
    return data


def thing(name, position, rotation=(1, 0, 0, 0, 1, 0, 0, 0, 1), size=(1, 1, 1)):
    return {"name": name, "model": True, "position": list(position), "rotation": list(rotation), "size": list(size)}


class Pads(unittest.TestCase):
    @unittest.skipUnless(CC, "no C compiler")
    def test_the_game_boosts(self):
        with tempfile.TemporaryDirectory() as folder:
            folder = Path(folder)
            c, s = math.cos(math.pi / 6), math.sin(math.pi / 6)
            # up a slope of 30 degrees along x: its forward axis is (c, s, 0)
            water.write(folder, row(things=[thing("mod_Boost_pad.clm", (0, 0, 0)),
                                            thing("mod_Strong_boost_pad.clm", (100, 7, 0), (0, 0, -1, -s, c, 0, c, s, 0))]), None)
            lines = (folder / "boost.txt").read_text().splitlines()
            self.assertEqual(len(lines), 2)
            self.assertTrue(all(len(line.split()) == 15 for line in lines))
            types = folder / "recomp" / "gen" / "recomp_types.h"
            types.parent.mkdir(parents=True)
            types.write_text(TYPES)
            program = folder / "boost_pads_test"
            decomp = ROOT / "src" / "decomp"
            subprocess.run([CC, "-std=c11", "-O2", "-Wall", "-Wextra", "-Werror", "-I", str(folder), "-I", str(decomp),
                            str(ROOT / "tools" / "boost_pads_test.c"), str(decomp / "boost_pads.c"), "-lm",
                            "-o", str(program)], check=True)
            done = subprocess.run([str(program), str(folder)], capture_output=True, text=True)
            self.assertEqual(done.returncode, 0, done.stdout)

    def test_the_two_agree(self):
        game = (ROOT / "src/decomp/boost_pads.h").read_text("utf-8")
        studio = (ROOT / "tools/water.js").read_text("utf-8")
        self.assertEqual(int(re.search(r"PADS_MOST\s+(\d+)", game)[1]), water.PADS_MOST)
        self.assertIn(f"MOST_PADS = {water.PADS_MOST};", studio)
        self.assertIn(f"PAD_WIDE = {water.PAD_SIZE[0]:g}, PAD_LONG = {water.PAD_SIZE[1]:g};", studio)
        self.assertIn("TRACE(0001C150,", (ROOT / "src/decomp/traces.def").read_text("utf-8"))


if __name__ == "__main__":
    unittest.main()
