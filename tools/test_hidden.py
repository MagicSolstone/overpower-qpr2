"""What hills hide is left out and nothing else is: hidden_test.c with the real renderer and scenery code, as test_quad_shadows.py
builds and runs it (needs the same; QPR2_TEST_PICTURES keeps the pictures). Also says what a picture costs.
python3 tools/test_hidden.py"""
import json
import math
import subprocess
import tempfile
import unittest
from pathlib import Path

from test_ground_tiles import write
from test_quad_shadows import READY, build


def hill(c, r):
    """The mountain hidden_test.c expects, 2 m between heights."""
    x, z = c * 2 - 1024, r * 2 - 1024
    away = math.hypot(x, z) / 300
    return (150 * (0.5 + 0.5 * math.cos(math.pi * away)) if away < 1 else 0) + 6 * math.sin(x / 37) * math.cos(z / 53) + 6


@unittest.skipUnless(READY, "no compiler or development files")
class Hidden(unittest.TestCase):
    def test_only_what_cannot_be_seen_is_left_out(self):
        with tempfile.TemporaryDirectory() as folder:
            program = build(folder, "hidden_test.c")
            ground = Path(folder) / "ground.tiles"
            write(ground, 16, 16, -1024.0, -1024.0, 2.0, hill, lambda c, r: 10 if (c // 9 + r // 7) % 3 else 9, n=64)
            files = Path(folder) / "small" / "files"
            files.mkdir(parents=True)
            heights = [round(hill(256 + 4 * c, 256 + 4 * r), 3) for r in range(129) for c in range(129)]
            (files.parent / "terrain.json").write_text(json.dumps({"size": 1024, "x": -512.0, "z": -512.0, "heights": heights}))
            ran = subprocess.run([program, folder + "/cache", str(ground), str(files)], cwd=folder, capture_output=True, text=True, timeout=300)
            print(ran.stdout, ran.stderr[-1500:] if ran.returncode else "")
            self.assertEqual(ran.returncode, 0)


if __name__ == "__main__":
    unittest.main()
