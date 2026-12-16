"""Sound banks (tools/wavebank.py) and the Studio's changes to them, with made-up sounds only."""
import base64
import math
import os
import struct
import tempfile
import unittest
from pathlib import Path

os.environ.setdefault("QPR2_MODS_HOME", tempfile.mkdtemp())
import track_editor
import wavebank

ADPCM_44100 = 1 | 1 << 1 | 44100 << 4


def tone(count, size=8000):
    return [int(size * math.sin(i / 9)) for i in range(count)]


def bank(*lengths):
    header = b"WBND" + struct.pack("<III", 1, 0, len(lengths)) + b"test".ljust(64, b"\0")
    return wavebank.build(header, [{"format": ADPCM_44100, "data": wavebank.encode(tone(n)), "loop": (0, 0)}
                                   for n in lengths])


class Banks(unittest.TestCase):
    def test_a_bank_rebuilds_as_it_was(self):
        data = bank(640, 128)
        self.assertEqual(wavebank.build(*wavebank.read(data)), data)

    def test_encoding_stays_close_to_the_sound(self):
        was = tone(1000)
        now = wavebank.decode(wavebank.encode(was), 1)
        self.assertEqual(len(now), 1024)                 # whole blocks
        signal, noise = sum(x * x for x in was), sum((a - b) ** 2 for a, b in zip(was, now))
        self.assertGreater(10 * math.log10(signal / noise), 25)


class Studio(unittest.TestCase):
    def setUp(self):
        self.was = track_editor.DISC, track_editor.MODS, track_editor.MODS_HOME, track_editor.use_loose_files
        root = Path(tempfile.mkdtemp())
        track_editor.DISC, track_editor.MODS_HOME, track_editor.MODS = root / "disc", root / "mods", root / "mods/files"
        track_editor.use_loose_files = lambda: None
        where = track_editor.DISC / "Sound" / "Riders"
        where.mkdir(parents=True)
        (where / "SampleBank.xwb").write_bytes(bank(640, 640, 640))

    def tearDown(self):
        track_editor.DISC, track_editor.MODS, track_editor.MODS_HOME, track_editor.use_loose_files = self.was

    def test_replace_one_sound_then_put_it_back(self):
        pcm = base64.b64encode(struct.pack("<3000h", *tone(3000))).decode()
        info = track_editor.set_sound({"bank": "Riders", "n": 1, "pcm": pcm, "from": "ouch.wav"})
        clips = info["banks"][0]["clips"]
        self.assertEqual([c["changed"] for c in clips], [False, True, False])
        self.assertEqual(clips[1]["from"], "ouch.wav")
        own = track_editor.MODS / "Sound" / "Riders" / "SampleBank.xwb"
        sounds = wavebank.read(own.read_bytes())[1]
        self.assertEqual(sounds[0], wavebank.read(bank(640, 640, 640))[1][0])     # the others are untouched
        self.assertGreater(len(sounds[1]["data"]), len(sounds[0]["data"]))        # longer is allowed
        track_editor.set_sound({"bank": "Riders", "n": 1, "label": "hit"})
        info = track_editor.set_sound({"bank": "Riders", "n": 1, "reset": True})
        self.assertFalse(own.exists())
        self.assertEqual(info["banks"][0]["clips"][1]["label"], "hit")            # what you called it stays

    def test_bad_requests_are_refused(self):
        for sent in ({"bank": "..", "n": 0}, {"bank": "Riders", "n": 3}, {"bank": "Riders", "n": 0, "pcm": ""}):
            with self.assertRaises(ValueError):
                track_editor.set_sound(sent)


if __name__ == "__main__":
    unittest.main()
