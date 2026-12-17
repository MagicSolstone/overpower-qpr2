"""The Studio's large maps (tiled.py): a new ground, its tiles read and written
back, the far view and the walls; and, where the game's files are (QPR2_GAME), a
large map made, copied and shared as the Studio does it. py -3 tools\\test_tiled.py"""
import os
import struct
import tempfile
import unittest
from array import array
from pathlib import Path

import blank_map
import modpack
import tiled

N = tiled.N


def heights(tile):
    values = array("h")
    values.frombytes(tile[:2 * (N + 1) ** 2])
    return values


class LargeMap(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.folder = tempfile.TemporaryDirectory()
        cls.path = Path(cls.folder.name) / "ground.tiles"
        loop = blank_map.loop_for(tiled.LOOP_SIZE)
        cls.loop = loop
        tiled.create(cls.path, 2048, max(abs(p[0]) for p in loop.points),
                     max(abs(p[1]) for p in loop.points), blank_map.HEIGHT)

    @classmethod
    def tearDownClass(cls):
        cls.folder.cleanup()

    def tile_and_index(self, x, z):
        spec = tiled.spec(2048)
        c, r = int((x - spec["x"]) / spec["spacing"]), int((z - spec["z"]) / spec["spacing"])
        return (c // N, r // N), c % N, r % N

    def test_race_is_flat_dirt(self):
        for x, z in self.loop.points[::64]:
            at, c, r = self.tile_and_index(x, z)
            tile = tiled.read(self.path, [at])
            self.assertEqual(heights(tile)[r * (N + 1) + c], blank_map.HEIGHT * 64, (x, z))
            self.assertEqual(tile[2 * (N + 1) ** 2 + r * N + c], tiled.DIRT, (x, z))

    def test_hills_and_seams(self):
        left, right = (heights(tiled.read(self.path, [(tx, 0)])) for tx in (0, 1))
        self.assertGreater(len(set(left)), 100)         # not flat far out
        for r in range(N + 1):
            self.assertEqual(left[r * (N + 1) + N], right[r * (N + 1)])
        below = heights(tiled.read(self.path, [(0, 1)]))
        self.assertEqual(left[-(N + 1):], below[:N + 1])

    def test_write_changes_only_that_tile(self):
        before = self.path.read_bytes()
        tile = bytearray(tiled.read(self.path, [(3, 4)]))
        was = bytes(tile)
        struct.pack_into("<h", tile, 0, 1234)
        tiled.write(self.path, {(3, 4): bytes(tile)})
        self.assertEqual(tiled.read(self.path, [(3, 4)]), bytes(tile))
        self.assertEqual(sum(a != b for a, b in zip(before, self.path.read_bytes())),
                         sum(a != b for a, b in zip(was, tile)))
        tiled.write(self.path, {(3, 4): was})
        self.assertEqual(self.path.read_bytes(), before)

    def test_refuses_what_is_not_there(self):
        before = self.path.read_bytes()
        with self.assertRaises(ValueError):
            tiled.read(self.path, [(16, 0)])
        with self.assertRaises(ValueError):
            tiled.write(self.path, {(0, 0): bytes(tiled.TILE_BYTES), (1, 0): b"short"})
        self.assertEqual(self.path.read_bytes(), before)

    def test_overview(self):
        data = tiled.overview(self.path)
        wide = 16 * N // tiled.OVERVIEW_EVERY + 1
        self.assertEqual(len(data), 2 * wide * wide + (wide - 1) ** 2)
        far = array("h")
        far.frombytes(data[:2 * wide * wide])
        tile = heights(tiled.read(self.path, [(2, 5)]))
        per = N // tiled.OVERVIEW_EVERY
        self.assertEqual(far[(5 * per + 1) * wide + 2 * per + 1], tile[8 * (N + 1) + 8])
        self.assertEqual(far[6 * per * wide + 3 * per], tile[-1])

    def test_sizes(self):
        for size in tiled.SIZES:
            self.assertEqual(tiled.spec(size)["size"], size)
        with self.assertRaises(ValueError):
            tiled.create(self.path, 3000, 300, 200, 20)


class InTheStudio(unittest.TestCase):
    def test_made_copied_and_shared(self):
        with tempfile.TemporaryDirectory() as folder:
            os.environ["QPR2_MODS_HOME"] = folder
            import track_data
            import track_editor as studio
            if not studio.DISC.is_dir():
                self.skipTest("no game files (QPR2_GAME)")
            sky = studio.setting_choices()["pick"]["mSkyFilename"][0]
            key = studio.blank_track("Big", "race", 2048, sky)
            ground = studio.TRACKS / key[1:] / "files" / "ground.tiles"
            loaded = studio.load(key)
            self.assertEqual(loaded["terrain"]["size"], 2048)
            self.assertEqual(loaded["triangles"], [])
            self.assertFalse([b for b in loaded["boxes"] if b["kind"] == "object"])
            self.assertEqual(len([b for b in loaded["boxes"] if b["kind"] == "grid"]), 8)
            # the walls round the edge are all the game's collision holds, and give it the world's size
            target = studio.Target(key)
            kdt = target.find(studio.kdt_path(target.base)).read_bytes()
            self.assertLess(len(kdt), 1 << 20)
            start = 4 + 92 * struct.unpack_from("<I", kdt)[0]
            box = struct.unpack_from("<6f", kdt, start + 4 + 24)
            self.assertEqual((box[0], box[2], box[3], box[5]), (-1024, -1024, 1024, 1024))

            tile = bytearray(tiled.read(ground, [(1, 1)]))
            struct.pack_into("<h", tile, 0, 3000)
            import base64
            studio.write_tiles(key, {"tiles": [{"x": 1, "z": 1, "data": base64.b64encode(tile).decode()}]})
            with self.assertRaises(ValueError):         # its ground is not replaced
                studio.save(key, {"terrain": None})
            studio.save(key, {})
            self.assertEqual(tiled.read(ground, [(1, 1)]), bytes(tile))
            # a map made with low edge walls gets the tall ones at its next save
            target = studio.Target(key)
            tall = target.find(studio.kdt_path(target.base)).read_bytes()
            target.write(studio.kdt_path(target.base), tiled.walls(-1024, -1024, 2048, -80, 120))
            studio.save(key, {})
            self.assertEqual(target.find(studio.kdt_path(target.base)).read_bytes(), tall)
            self.assertNotIn(str(studio.kdt_path(target.base)), studio.save(key, {}))

            copy = studio.new_track("Big copy", "race", key)
            self.assertEqual((studio.TRACKS / copy[1:] / "files" / "ground.tiles").read_bytes(), ground.read_bytes())

            pack = modpack.pack(str(studio.TRACKS / key[1:]), str(Path(folder) / "big"))
            there = Path(folder) / "elsewhere"
            name = modpack.install(pack, str(there))
            self.assertEqual((there / name / "files" / "ground.tiles").read_bytes(), ground.read_bytes())


if __name__ == "__main__":
    unittest.main()
