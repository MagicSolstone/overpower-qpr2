"""Trails: what roads.py keeps and writes, and (with a C compiler) what
src/render/roads.c reads back of it. python3 tools/test_roads.py"""
import shutil
import struct
import subprocess
import tempfile
import unittest
from pathlib import Path

import roads

ROOT = Path(__file__).resolve().parent.parent
TRAILS = [{"kind": "dirt", "width": 10, "points": [[0, 0], [100, 0], [200, 100]]},
          {"kind": "snow", "width": 6, "points": [[50, -40], [50, 40]]}]
# the surface type at each point given: a later trail lies on top
PROGRAM = r"""
#include <stdio.h>
#include <stdlib.h>
#include "roads.h"
int main(int argc, char **argv)
{
    Roads r;
    if (!Roads_Open(&r, argv[1]))
        return 1;
    for (int i = 2; i + 1 < argc; i += 2)
        printf("%d ", Roads_Surface(&r, (float)atof(argv[i]), (float)atof(argv[i + 1])));
    Roads_Close(&r);
    return 0;
}
"""


class Trails(unittest.TestCase):
    def test_checked_curved_and_written(self):
        kept = roads.check(TRAILS + [{"kind": "mud", "width": 5, "points": [[1, 1]]}], -500, -500, 1000)
        self.assertEqual([t["kind"] for t in kept], ["dirt", "snow"])          # one point is no trail yet
        for bad in ({"kind": "lava"}, {"width": 90}, {"points": [[0, 0], [900, 0]]}):
            with self.assertRaises(ValueError):
                roads.check([dict(TRAILS[0], **bad)], -500, -500, 1000)
        line = roads.curve(kept[0])
        for point in kept[0]["points"]:                                        # it goes through every point
            self.assertTrue(any(abs(a - point[0]) + abs(b - point[1]) < 1e-6 for a, b, _ in line))
        # a node's own width, and a race route closing into a loop
        loop = dict(kept[0], route=True, points=[[0, 0], [100, 0, 20], [50, 80]])
        line = roads.curve(loop)
        self.assertEqual(line[-1][:2], [0, 0])
        self.assertEqual((line[0][2], max(p[2] for p in line)), (10, 20))
        with tempfile.TemporaryDirectory() as folder:
            path = Path(folder) / "ground.roads"
            roads.write(path, kept)
            data = path.read_bytes()
            count = struct.unpack_from("<I", data, 4)[0]
            self.assertEqual((data[:4], len(data)), (b"QRD2", 8 + 40 * count))
            roads.write(path, [])
            self.assertFalse(path.exists())

    def test_the_game_reads_it(self):
        compiler = shutil.which("cc") or shutil.which("gcc")
        if not compiler:
            self.skipTest("no C compiler")
        with tempfile.TemporaryDirectory() as folder:
            source, program, path = (Path(folder) / n for n in ("main.c", "main", "ground.roads"))
            source.write_text(PROGRAM, "utf-8")
            render = ROOT / "src" / "render"
            subprocess.run([compiler, "-I", str(render), str(source), str(render / "roads.c"), "-o", str(program),
                            "-lm"], check=True)
            roads.write(path, TRAILS)
            # on the dirt, beside it, at its soft edge, where the snow crosses it, off the whole map
            asked = [20, 1, 20, 9, 20, 4.8, 50, 0, -900, 0]
            out = subprocess.run([str(program), str(path), *map(str, asked)], check=True, capture_output=True, text=True)
            self.assertEqual(out.stdout.split(), ["5", "-1", "-1", "16", "-1"])


if __name__ == "__main__":
    unittest.main()
