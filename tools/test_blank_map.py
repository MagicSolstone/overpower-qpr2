"""blank_map: the layout of a blank race map, and track_data's reading of layered
world pieces (the sea and beach a blank map must be rid of). No game files
needed: py -3 tools\\test_blank_map.py"""
import math
import struct
import unittest

import blank_map
import terrain
import track_data


def box(name, at, x=0.0, z=0.0, forward=(0.0, 1.0)):
    return {"name": name, "at": at, "position": [x, 5.0, z], "size": [20.0, 30.0, 0.5],
            "rotation": blank_map.heading(forward)}


BOXES = [box("Startpoint 1", 1, 100, 100, (1.0, 0.0)),
         box("Start1", 2, 94, 102),                             # 6 behind, 2 beside
         box("Checkpoint 3 Arcade 5", 3), box("Checkpoint 2 Arcade 5", 4),
         box("Respot", 5), box("waterbox", 6), box("TBOX1", 7)]


class Layout(unittest.TestCase):
    def test_water_and_trick_boxes_go(self):
        moved, removed = blank_map.layout(BOXES, 512)
        self.assertEqual(sorted(removed), [6, 7])
        self.assertEqual(len(moved), 5)

    def test_checkpoints_follow_the_start_in_order(self):
        moved = {b["name"]: b for b in blank_map.layout(BOXES, 512)[0]}
        loop = blank_map.loop_for(512)

        def along(b):
            p = b["position"]
            return min(range(0, int(loop.length)), key=lambda d: math.dist(loop.at(d)[0], (p[0], p[2])))

        order = [along(moved[n]) for n in ("Startpoint 1", "Checkpoint 2 Arcade 5", "Checkpoint 3 Arcade 5")]
        self.assertEqual(order, sorted(order))
        for b in moved.values():
            self.assertTrue(all(abs(b["position"][a]) < 256 for a in (0, 2)))

    def test_the_grid_stays_behind_the_line(self):
        moved = {b["name"]: b for b in blank_map.layout(BOXES, 512)[0]}
        start, grid = moved["Startpoint 1"], moved["Start1"]
        forward = start["rotation"][6], start["rotation"][8]
        d = [grid["position"][a] - start["position"][a] for a in (0, 2)]
        self.assertAlmostEqual(d[0] * forward[0] + d[1] * forward[1], -6.0, places=3)
        self.assertAlmostEqual(math.hypot(*d), math.hypot(6, 2), places=3)

    def test_driving_line_is_a_loop(self):
        for size in terrain.SIZES:
            points = blank_map.driving_line(size)
            aid = track_data.make_driving_line(points)
            self.assertEqual(len(track_data.driving_line(aid)), len(points))

    def test_ground_is_accepted(self):
        spec = terrain.check(blank_map.ground(1024))
        self.assertIn(1, spec["paint"])
        self.assertIsNone(spec["mountains"])


class Layers(unittest.TestCase):
    def test_a_layered_piece_is_found(self):
        head = bytearray(0x38 + 140 * 3)
        struct.pack_into("<I", head, 0x10, 3)                   # three materials

        def chunk(layers):
            return (struct.pack("<11i", 0x2c04, 1, -1, -1, 1, 3, 0, 0, *layers)
                    + struct.pack("<3I", 0, 1, 2) + bytes(52 * 3))

        data = bytes(head) + chunk((-1, -1, -1)) + chunk((2, 0, -1))
        self.assertEqual([c["material"] for c in track_data.chunks(data)], [1, 1])


if __name__ == "__main__":
    unittest.main()
