"""Challenges of your own: src/decomp/challenges.c, its rules, records and two players. python3 tools/test_challenges.py"""
import subprocess
import tempfile
import unittest
from pathlib import Path

from test_object_room import CC, ROOT, TYPES


class Challenges(unittest.TestCase):
    @unittest.skipUnless(CC, "no C compiler")
    def test_rules(self):
        with tempfile.TemporaryDirectory() as folder:
            folder = Path(folder)
            for name, text in (("hill", "type hill\ntime 30\nboost 2 4\nmedals 11 15 20\ngate 100 50 0 8\ngate 200 90 0 8\n"),
                               ("death", "type death\ntime 10\nadd 8 1 1\nmedals 9 6 3\ngate 0 10 0 8\ngate 100 10 0 8\n"),
                               ("tower", "type tower\ntime 60\nfall 3 2\nmedals 30 40 50\nprize 1 rider Big_Red\nprize 2 vehicle Machine2\nprize 9 rider Bob\nprize 1 song Bob\nprize 3 map next one\ngate 40 8 0 7 90\ngate 80 8 0 7 90\ngate 120 8 0 9 90\n")):
                (folder / name).mkdir()
                (folder / name / "challenge.txt").write_text(text)
            gen = folder / "recomp" / "gen"
            gen.mkdir(parents=True)
            (gen / "recomp_types.h").write_text(TYPES)
            (gen / "recomp_funcs.h").write_text("void sub_000C6EF0(void);\nvoid sub_0012B267(void);\nvoid sub_000264C0(void);\nvoid sub_000C1BC0(void);\nvoid sub_000C0290(void);\n")
            program = folder / "challenges_test"
            decomp = ROOT / "src" / "decomp"
            subprocess.run([CC, "-std=c11", "-O2", "-Wall", "-Wextra", "-Werror", "-I", str(folder), "-I", str(decomp),
                            str(ROOT / "tools" / "challenges_test.c"), str(decomp / "challenges.c"), str(decomp / "prizes.c"), "-lm", "-o", str(program)],
                           check=True)
            done = subprocess.run([str(program), str(folder)], capture_output=True, text=True)
            self.assertEqual(done.returncode, 0, done.stdout)


if __name__ == "__main__":
    unittest.main()
