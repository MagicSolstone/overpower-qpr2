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

    def test_a_course_fits_together(self):
        script = (ROOT / "tools/map_maker.js").read_text("utf-8")
        page = {label: ([float(v) for v in to.split(",")], int(tris)) for label, to, tris in re.findall(r'"(Course [\w ]+)": \{to: \[([^]]+)\], tris: (\d+)', script)}
        self.assertEqual(set(page), set(world_pieces.COURSE))
        for label, (shape, _, leads) in world_pieces.COURSE.items():
            faces = shape()
            self.assertEqual(page[label], ([float(v) for v in leads], sum(len(f) - 2 for f in faces)), label)
            (part, (x, z)), = world_pieces.centred(faces)
            self.assertLess(max((p[0] ** 2 + p[2] ** 2) ** .5 for f in part for p in f), world_pieces.REACH, label)
            # its deck begins at the origin and ends where it says, so that the next one meets it
            points = [p for f in faces for p in f]
            for ax, ay, az in ((0, 0, 0), (leads[0], leads[2], leads[1])):
                if label == "Course ramp" and not az:
                    continue                    # that begins in the ground
                near = [p for p in points if abs(p[1] - ay) < .02 and ((p[0] - ax) ** 2 + (p[2] - az) ** 2) ** .5 < 8.2]
                self.assertGreaterEqual(len(near), 2, label)
                self.assertLess(min(abs(p[2] - az) + abs(p[0] - ax) for p in near), 8.2, label)

    def test_ways_up(self):
        for z0, y0, z1, y1 in ((-world_pieces.TOWER["side"] + world_pieces.TOWER["half"], 0, world_pieces.TOWER["side"] - world_pieces.TOWER["half"], world_pieces.TOWER["rise"]),):
            self.assertLess((y1 - y0) / (z1 - z0), 0.25)


if __name__ == "__main__":
    unittest.main()
