"""The launcher's "Save a report": one file with the report, the whole log and the newest frame saved with F8.
py -3 tools\\test_report.py"""
import ast
import glob
import os
import tempfile
import unittest
import zipfile
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent


class Report(unittest.TestCase):
    def test_bundle(self):
        # the function alone: the launcher itself needs a window
        tree = ast.parse((ROOT / "launcher.pyw").read_text("utf-8"))
        tree.body = [f for f in tree.body if isinstance(f, ast.FunctionDef) and f.name in ("bundle", "keep_logs")]
        with tempfile.TemporaryDirectory() as folder:
            logs = Path(folder) / "logs"
            logs.mkdir()
            names = {"glob": glob, "os": os, "GAME_LOG": str(logs / "game.log"), "RECOMP": folder}
            exec(compile(tree, "launcher.pyw", "exec"), names)
            (logs / "report.txt").write_text("this computer")
            packed, frame = names["bundle"](logs / "report.txt")
            self.assertFalse(frame)
            self.assertEqual(zipfile.ZipFile(packed).namelist(), ["report.txt"])
            (logs / "game.log").write_text("line\n" * 5000)
            for when in ("20261222-100000", "20261222-110000"):
                (logs / f"frame-{when}.qpr2").write_bytes(b"x")
                (logs / f"frame-{when}.bmp").write_bytes(b"x")
            packed, frame = names["bundle"](logs / "report.txt")
            self.assertTrue(frame)
            with zipfile.ZipFile(packed) as got:
                self.assertEqual(got.namelist(), ["report.txt", "game.log", "frame-20261222-110000.qpr2", "frame-20261222-110000.bmp"])
                self.assertEqual(got.read("game.log").count(b"\n"), 5000)
            # the runs before are kept, the oldest falls off
            for i in range(5):
                names["keep_logs"](names["GAME_LOG"])
                (logs / "game.log").write_text("run %d" % i)
            names["keep_logs"](str(logs / "none.log"))
            self.assertEqual([(logs / n).read_text() for n in ("game.log", "game-1.log", "game-2.log", "game-3.log")], ["run 4", "run 3", "run 2", "run 1"])
            self.assertFalse((logs / "game-4.log").exists())
            with zipfile.ZipFile(names["bundle"](logs / "report.txt")[0]) as got:
                self.assertEqual(got.namelist()[:5], ["report.txt", "game.log", "game-1.log", "game-2.log", "game-3.log"])


if __name__ == "__main__":
    unittest.main()
