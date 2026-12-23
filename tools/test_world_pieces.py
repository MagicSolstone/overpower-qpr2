"""What is built on made freestyle maps (world_pieces.py): each part near enough to its middle to be solid, nothing lost in the
cutting, and no way up steeper than a quad climbs. python3 tools/test_world_pieces.py"""
import json
import re
import unittest
from pathlib import Path

import world_pieces
from models import MAX_COLLISION

ROOT = Path(__file__).resolve().parent.parent


class Pieces(unittest.TestCase):
    def test_sections(self):
        for label, (shape, _, _) in world_pieces.PIECES.items():
            faces, parts = shape(), world_pieces.sections(shape())
            put = sorted([tuple(round(v, 3) for v in (p[0] + x, p[1], p[2] + z)) for part, (x, z) in parts for f in part for p in f])
            self.assertEqual(put, sorted(tuple(round(v, 3) for v in p) for f in faces for p in f), label)
            for part, _ in parts:
                self.assertLessEqual(max((p[0] ** 2 + p[2] ** 2) ** .5 for f in part for p in f), world_pieces.REACH, label)
                self.assertLess(sum(len(f) - 2 for f in part), MAX_COLLISION)

    def test_the_page_counts_the_same(self):
        script = (ROOT / "tools/map_maker.js").read_text("utf-8")
        for label, count in re.findall(r'model: "(World \w+)", tris: (\d+)', script):
            faces = world_pieces.PIECES[label][0]()
            self.assertLess(abs(sum(len(f) - 2 for f in faces) - int(count)), 40, label)

    def test_ways_up(self):
        for z0, y0, z1, y1 in ((-world_pieces.TOWER["side"] + world_pieces.TOWER["half"], 0, world_pieces.TOWER["side"] - world_pieces.TOWER["half"], world_pieces.TOWER["rise"]),):
            self.assertLess((y1 - y0) / (z1 - z0), 0.25)


if __name__ == "__main__":
    unittest.main()
