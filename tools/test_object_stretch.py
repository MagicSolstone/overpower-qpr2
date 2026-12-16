"""A placed object's three stretch numbers survive being written to a .row
record, at the offset the game hook reads them from (custom_tracks.c,
CustomTracks_ObjectStretch: record +0x4C, the record starting 32 bytes before
the model's name). Made-up data only.

    python tools\\test_object_stretch.py
"""
import struct
import unittest

import track_data


class Stretch(unittest.TestCase):
    def test_uneven_stretch_round_trips(self):
        record = track_data.new_object("mod_Ramp")
        turn = [0.0, 0.0, -1.0, 0.0, 1.0, 0.0, 1.0, 0.0, 0.0]
        track_data.write_box(record, {"kind": "object", "at": 0, "name": "mod_Ramp.clm",
                                      "position": [1, 2, 3], "size": [2.0, 3.5, 0.5], "rotation": turn})
        back = track_data.read_object(bytes(record), 0)
        self.assertEqual(back["size"], [2.0, 3.5, 0.5])
        self.assertEqual(back["rotation"], turn)
        self.assertEqual(struct.unpack_from("<3f", record, 0x4C - 0x20), (2.0, 3.5, 0.5))


if __name__ == "__main__":
    unittest.main()
