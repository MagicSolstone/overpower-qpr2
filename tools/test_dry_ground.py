"""Freestyle riders go back to dry ground: src/decomp/dry_ground.c against made-up memory. python3 tools/test_dry_ground.py"""
import subprocess
import tempfile
import unittest
from pathlib import Path

from test_object_room import CC, ROOT, TYPES


class DryGround(unittest.TestCase):
    @unittest.skipUnless(CC, "no C compiler")
    def test_put_back(self):
        with tempfile.TemporaryDirectory() as folder:
            folder = Path(folder)
            (folder / "water.txt").write_text("150 0 0 1 0 50 200 0 0 1 0.5\n")
            types = folder / "recomp" / "gen" / "recomp_types.h"
            types.parent.mkdir(parents=True)
            types.write_text(TYPES)
            program = folder / "dry_ground_test"
            decomp = ROOT / "src" / "decomp"
            subprocess.run([CC, "-std=c11", "-O2", "-Wall", "-Wextra", "-Werror", "-I", str(folder), "-I", str(decomp),
                            str(ROOT / "tools" / "dry_ground_test.c"), str(decomp / "dry_ground.c"),
                            str(ROOT / "src" / "render" / "water.c"), "-lm", "-o", str(program)], check=True)
            done = subprocess.run([str(program), str(folder)], capture_output=True, text=True)
            self.assertEqual(done.returncode, 0, done.stdout)

    def test_it_is_wrapped(self):
        self.assertIn("TRACE(000AC420,", (ROOT / "src/decomp/traces.def").read_text("utf-8"))


if __name__ == "__main__":
    unittest.main()
