"""track_data.cover: the collision tree's outer box grows to hold every object.
No game files needed: py -3 tools\\test_track_cover.py"""
import struct
import unittest

import track_data

BOX = (-10.0, 0.0, -20.0, 10.0, 5.0, 20.0)


def kdt():
    """No triangles and one empty node, with the box above."""
    return bytearray(struct.pack("<2I6i6f", 0, 1, -1, -1, -1, -1, 0, -1, *BOX))


def box(data):
    return struct.unpack_from("<6f", data, 8 + 24)


class Cover(unittest.TestCase):
    def test_inside_is_left_alone(self):
        data = kdt()
        self.assertFalse(track_data.cover(data, [(0, 100, 0), (10, 0, -20)]))
        self.assertEqual(data, kdt())

    def test_grows_sideways_only(self):
        data = kdt()
        self.assertTrue(track_data.cover(data, [(-50, 100, 0), (0, -100, 45)]))
        self.assertEqual(box(data), (-80.0, 0.0, -20.0, 10.0, 5.0, 75.0))
        self.assertFalse(track_data.cover(data, [(-50, 100, 0), (0, -100, 45)]))


if __name__ == "__main__":
    unittest.main()
