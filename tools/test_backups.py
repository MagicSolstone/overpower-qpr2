"""backups: versions of a map, going back, thinning. No game files needed:
py -3 tools\\test_backups.py"""
import json
import os
import random
import tempfile
import time
import unittest
import zlib
from pathlib import Path
from unittest import mock

import backups


class Versions(unittest.TestCase):
    def setUp(self):
        self.temp = tempfile.TemporaryDirectory()
        self.addCleanup(self.temp.cleanup)
        self.root = Path(self.temp.name)
        self.tracks = self.root / "mods" / "tracks"
        self.map = self.tracks / "hills"
        (self.map / "files" / "Setup").mkdir(parents=True)
        self.write("track.json", json.dumps({"name": "Hills"}).encode())
        self.ground = random.Random(1).randbytes(3 << 20)
        self.write("files/ground.tiles", self.ground)
        self.b = backups.Backups(self.root / "map-backups", self.tracks)

    def write(self, name, data):
        (self.map / name).write_bytes(data)

    def state(self):
        return {p.relative_to(self.map).as_posix(): p.read_bytes() for p in self.map.rglob("*") if p.is_file()}

    def stored(self):
        return sum(p.stat().st_size for p in (self.root / "map-backups").rglob("*") if p.is_file())

    def test_there_and_back(self):
        first, before = self.b.keep("hills", "Saved"), self.state()
        self.write("files/Setup/Tracks.xml", b"<new/>")
        (self.map / "files" / "ground.tiles").unlink()
        after = self.state()
        self.b.restore("hills", first)
        self.assertEqual(self.state(), before)
        kept = next(v for v in self.b.listing("hills") if v["why"].startswith("Before going back"))
        self.b.restore("hills", kept["id"])             # and that can be undone
        self.assertEqual(self.state(), after)
        self.assertEqual([p.name for p in self.tracks.iterdir()], ["hills"])

    def test_the_same_map_is_kept_once(self):
        first = self.b.keep("hills", "Saved")
        self.assertEqual(self.b.keep("hills", "Saved"), first)
        os.utime(self.map / "track.json")               # written again, the same
        self.assertEqual(self.b.keep("hills", "Saved"), first)

    def test_a_stroke_costs_a_piece(self):
        self.b.keep("hills", "Saved")
        size = self.stored()
        ground = bytearray(self.ground)
        ground[1 << 20:(1 << 20) + 50] = bytes(50)
        self.write("files/ground.tiles", ground)
        self.b.keep("hills", "Saved")
        self.assertLess(self.stored() - size, 2 * backups.PIECE)
        self.assertEqual(self.b.listing("hills")[0]["changed"], ["ground"])

    def test_a_deleted_map_comes_back(self):
        import shutil
        before = self.state()
        version = self.b.keep("hills", "Before deleting")
        shutil.rmtree(self.map)
        self.assertEqual([d["map"] for d in self.b.deleted()], ["Hills"])
        self.assertTrue(self.b.taken("hills"))
        self.b.restore("hills", version)
        self.assertEqual(self.state(), before)
        self.assertEqual(self.b.deleted(), [])

    def test_damage_leaves_the_map_alone(self):
        first = self.b.keep("hills", "Saved")
        self.write("track.json", b'{"name": "Now"}')
        now = self.state()
        piece = max((self.root / "map-backups" / "hills" / "pieces").rglob("*"), key=lambda p: p.stat().st_size if p.is_file() else 0)
        for bad in (b"rubbish", None):
            piece.write_bytes(bad) if bad else piece.unlink()
            with self.assertRaises((ValueError, OSError)):
                self.b.restore("hills", first)
            self.assertEqual(self.state(), now)
            self.assertEqual([p.name for p in self.tracks.iterdir()], ["hills"])

    def test_a_map_in_use_is_left_alone(self):
        first = self.b.keep("hills", "Saved")
        self.write("track.json", b'{"name": "Now"}')
        now, real = self.state(), os.rename

        def rename(a, b):
            if ".restoring-" in str(a):
                raise PermissionError("in use")
            real(a, b)
        with mock.patch("os.rename", rename), self.assertRaises(OSError):
            self.b.restore("hills", first)
        self.assertEqual(self.state(), now)

    def test_old_ones_are_thinned_but_not_named_ones(self):
        now, clock = time.time(), [0.0]
        with mock.patch("backups.time.time", lambda: clock[0]):
            for n in range(200):                        # five a day for forty days
                clock[0] = now - 40 * 86400 + n * 86400 / 5
                self.write("track.json", json.dumps({"name": "Hills", "n": n}).encode())
                self.b.keep("hills", "Saved", "the good one" if n == 3 else None)
        found = self.b.listing("hills")
        self.assertIn("the good one", [v["name"] for v in found])
        self.assertLess(len(found), backups.NEWEST + backups.DAYS + 12)
        self.assertGreater(len(found), backups.NEWEST + 25)
        old = found[-2]["id"]                           # one that making room could drop
        piece = self.b._read("hills", old)["files"]["track.json"]["pieces"][0]
        wanted = zlib.decompress(self.b._piece("hills", piece).read_bytes())
        self.write("track.json", b'{"name": "Hills", "n": "new"}')
        self.b.restore("hills", old)
        self.assertEqual((self.map / "track.json").read_bytes(), wanted)
        for v in self.b.listing("hills"):               # every one left is whole
            for f in self.b._read("hills", v["id"])["files"].values():
                for piece in f["pieces"]:
                    self.assertTrue(self.b._piece("hills", piece).is_file())
        self.assertEqual((self.map / "files" / "ground.tiles").read_bytes(), self.ground)

    def test_names_from_outside(self):
        for bad in ("../x", "", "..", "a/b"):
            with self.assertRaises(ValueError):
                self.b.restore(bad, "20260101-000000-000")
        with self.assertRaises(ValueError):
            self.b.restore("hills", "../../x")


if __name__ == "__main__":
    unittest.main()
