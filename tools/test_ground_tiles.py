"""The tiled ground: make_tiles.py writes a file, ground_test.c reads it with the
game's own code and checks the queries. Needs a C compiler on PATH (cc or gcc;
on Windows run it in WSL), else it is skipped. py -3 tools\\test_ground_tiles.py"""
import math
import shutil
import subprocess
import tempfile
import unittest
from pathlib import Path

import make_tiles

ROOT = Path(__file__).resolve().parent.parent
CC = shutil.which("cc") or shutil.which("gcc")


class Tiles(unittest.TestCase):
    @unittest.skipUnless(CC, "no C compiler")
    def test_queries(self):
        with tempfile.TemporaryDirectory() as folder:
            ground = Path(folder) / "ground.tiles"
            make_tiles.write(ground, 3, 2, -24.0, -16.0, 2.0, lambda c, r: c / 4 + r / 8,
                             lambda c, r: r // 8 * 3 + c // 8 + 1, n=8)
            data = bytearray(ground.read_bytes())
            data[40 + 4 * 5:40 + 4 * 6] = bytes(4)          # no last tile
            ground.write_bytes(data)
            program = Path(folder) / "ground_test"
            render = ROOT / "src" / "render"
            subprocess.run([CC, "-std=c11", "-O2", "-Wall", "-Wextra", "-Werror", "-I", str(render),
                            str(ROOT / "tools" / "ground_test.c"), str(render / "ground_grid.c"),
                            str(render / "ground_mesh.c"),
                            "-lm", "-o", str(program)], check=True)
            # hills of mixed surfaces, big enough for every level of detail
            big = Path(folder) / "big.tiles"
            make_tiles.write(big, 16, 16, -128.0, -128.0, 1.0,
                             lambda c, r: 6 * math.sin(c / 5) * math.cos(r / 7) + c / 16,
                             lambda c, r: (5, 9, 10)[(c // 11 + r // 13) % 3], n=8)
            done = subprocess.run([str(program), str(ground), str(big)], capture_output=True, text=True)
            self.assertEqual(done.returncode, 0, done.stdout)


if __name__ == "__main__":
    unittest.main()
