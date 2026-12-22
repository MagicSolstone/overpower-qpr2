"""The tiled ground: this writes files, ground_test.c reads them with the
game's own code and checks the queries. Needs a C compiler on PATH (cc or gcc;
on Windows run it in WSL), else it is skipped. py -3 tools\\test_ground_tiles.py"""
import math
import shutil
import struct
import subprocess
import tempfile
import unittest
from array import array
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
CC = shutil.which("cc") or shutil.which("gcc")


def write(path, tiles_x, tiles_z, x0, z0, spacing, height, surface, n):
    """A small tiled ground of any shape: height(column, row) in metres, surface(column, row) of a cell."""
    head = struct.pack("<4s3I5fI", b"QGT1", n, tiles_x, tiles_z, x0, z0, spacing, 0.0, 1 / 64, 0)
    at = len(head) + 4 * tiles_x * tiles_z
    size = 2 * (n + 1) ** 2 + n * n
    with open(path, "wb") as f:
        f.write(head)
        f.write(array("I", (at + size * i for i in range(tiles_x * tiles_z))).tobytes())
        for tz in range(tiles_z):
            for tx in range(tiles_x):
                f.write(array("h", (round(height(c, r) * 64) for r in range(tz * n, (tz + 1) * n + 1)
                                    for c in range(tx * n, (tx + 1) * n + 1))).tobytes())
                f.write(bytes(surface(c, r) for r in range(tz * n, (tz + 1) * n)
                              for c in range(tx * n, (tx + 1) * n)))


class Tiles(unittest.TestCase):
    @unittest.skipUnless(CC, "no C compiler")
    def test_queries(self):
        with tempfile.TemporaryDirectory() as folder:
            ground = Path(folder) / "ground.tiles"
            write(ground, 3, 2, -24.0, -16.0, 2.0, lambda c, r: c / 4 + r / 8,
                             lambda c, r: r // 8 * 3 + c // 8 + 1, n=8)
            data = bytearray(ground.read_bytes())
            data[40 + 4 * 5:40 + 4 * 6] = bytes(4)          # no last tile
            ground.write_bytes(data)
            program = Path(folder) / "ground_test"
            render = ROOT / "src" / "render"
            subprocess.run([CC, "-std=c11", "-O2", "-Wall", "-Wextra", "-Werror", "-I", str(render),
                            str(ROOT / "tools" / "ground_test.c"), str(render / "ground_grid.c"), str(render / "roads.c"), str(render / "water.c"),
                            str(render / "ground_mesh.c"),
                            "-lm", "-o", str(program)], check=True)
            # hills of mixed surfaces, big enough for every level of detail
            big = Path(folder) / "big.tiles"
            write(big, 16, 16, -128.0, -128.0, 1.0,
                             lambda c, r: 6 * math.sin(c / 5) * math.cos(r / 7) + c / 16,
                             lambda c, r: (5, 9, 10, 19, 64, 68)[(c // 11 + r // 13) % 6], n=8)
            distant = Path(folder) / "distant.tiles"
            write(distant, 12, 12, -192.0, -192.0, 1.0,
                             lambda c, r: 9 * math.sin(c / 23) * math.cos(r / 31), lambda c, r: 10, n=32)
            done = subprocess.run([str(program), str(ground), str(big), str(distant)], capture_output=True, text=True)
            self.assertEqual(done.returncode, 0, done.stdout)


if __name__ == "__main__":
    unittest.main()
