"""Making a passable model solid on one map (models.py): which models qualify,
the shape's winding, and that it appears and goes. Made-up data only.

    py -3 tools\\test_solid.py
"""
import struct
import tempfile
import unittest
from pathlib import Path

import models


def rom(corners, normal):
    """A model of one part and one triangle, every corner with the same normal."""
    head = bytearray(0x48)
    head[:4] = b"ROM "
    struct.pack_into("<I", head, 0x20, 1)
    part = bytearray(models.PART)
    struct.pack_into("<12i", part, 0, 0, 0, 0, 0, 0, 1, 0, 0, 3, -1, 0, 0)
    body = bytearray(3 * models.VERTEX)
    for i, point in enumerate(corners):
        struct.pack_into("<6f", body, i * models.VERTEX, *point, *normal)
    return bytes(head + part + struct.pack("<3I", 0, 1, 2) + body)


UP = [(0, 0, 0), (1, 0, 0), (0, 0, 1)]         # as given, its front faces down


class Solid(unittest.TestCase):
    def test_front_follows_the_normals(self):
        (a, b, c), = models.solid_triangles(rom(UP, (0, 1, 0)))
        self.assertEqual((b, c), ((0, 0, 1), (1, 0, 0)))
        (a, b, c), = models.solid_triangles(rom(UP, (0, -1, 0)))
        self.assertEqual((b, c), ((1, 0, 0), (0, 0, 1)))

    def test_a_wall_blocks_from_both_sides(self):
        wall = [(0, 0, 0), (1, 0, 0), (0, 1, 0)]
        front, back = models.solid_triangles(rom(wall, (0, 0, 1)))
        self.assertEqual(back, (front[0], front[2], front[1]))

    def test_added_and_taken_away(self):
        with tempfile.TemporaryDirectory() as folder:
            disc, files = Path(folder) / "disc", Path(folder) / "files"
            here = disc / "Levels" / "Dunes" / "Models"
            here.mkdir(parents=True)
            for name in ("hut", "cone", "log"):
                (here / f"{name}.rom").write_bytes(rom(UP, (0, 1, 0)))
            (here / "cone_collision.hsc").write_bytes(b"x")
            (here / "log.ink").write_bytes(b"the game's")
            self.assertEqual(list(models.passable(disc)), ["hut"])
            ink = files / "Levels" / "Dunes" / "Models" / "hut.ink"
            models.make_solid(disc, files, "Dunes", {"hut", "log"}, ["HUT", "log"])
            self.assertEqual(struct.unpack_from("<II", ink.read_bytes()), (models.INK_TAG, 1))
            self.assertFalse((ink.parent / "log.ink").exists())
            models.make_solid(disc, files, "Dunes", {"hut"}, [])
            self.assertFalse(ink.exists())


if __name__ == "__main__":
    unittest.main()
