"""A map's challenge as the Studio keeps it: track.json, and the challenge.txt the game reads (track_editor.py). No game files."""
import json
import tempfile
import types
import unittest
from pathlib import Path
from unittest import mock

try:
    import track_editor
except (ImportError, OSError, SystemExit):
    track_editor = None

DARE = {"type": "death", "time": 20, "add": [8, 0.25, 1], "medals": [30, 20, 10], "gates": [[1, 2, 3, 12, 90], [-40.123, 5, 6.5, 8, 0]]}


@unittest.skipUnless(track_editor, "needs what the Studio needs")
class Files(unittest.TestCase):
    def setUp(self):
        self.folder = tempfile.TemporaryDirectory()
        self.addCleanup(self.folder.cleanup)
        self.home = Path(self.folder.name)
        self.track = self.home / "tracks" / "peak"
        (self.track / "files").mkdir(parents=True)
        self.keep("freestyle")

    def keep(self, mode):
        (self.track / "track.json").write_text(json.dumps({"name": "Peak", "mode": mode, "base": "Stadium1"}), "utf-8")
        self.target = types.SimpleNamespace(folder=self.track / "files", custom={"mode": mode})

    def text(self):
        return (self.track / "files" / "challenge.txt").read_text("utf-8").splitlines()

    def test_saved_as_the_game_reads_it(self):
        track_editor.set_challenge(self.target, DARE)
        self.assertEqual(self.text(), ["type death", "time 20", "add 8 0.25 1", "medals 30 20 10", "gate 1 2 3 12 90", "gate -40.12 5 6.5 8 0"])
        track_editor.set_challenge(self.target, {**DARE, "type": "hill"})
        self.assertNotIn("add", " ".join(self.text()))
        track_editor.set_challenge(self.target, {**DARE, "type": ""})           # checkpoints without a kind are kept, not played
        self.assertFalse((self.track / "files" / "challenge.txt").exists())
        self.assertEqual(len(json.loads((self.track / "track.json").read_text("utf-8"))["challenge"]["gates"]), 2)
        track_editor.set_challenge(self.target, {})
        self.assertNotIn("challenge", json.loads((self.track / "track.json").read_text("utf-8")))

    def test_a_tower(self):
        track_editor.set_challenge(self.target, {**DARE, "type": "tower", "fall": [4, 3]})
        self.assertIn("fall 4 3", self.text())
        self.assertEqual(self.text()[-2:], ["gate 1 2 3 12 90", "gate -40.12 5 6.5 8 0"])
        track_editor.set_challenge(self.target, {**DARE, "type": "tower"})
        self.assertIn("fall 5 0", self.text())
        with self.assertRaises(ValueError):
            track_editor.set_challenge(self.target, {**DARE, "type": "tower", "fall": [4]})

    def test_boost_and_prizes(self):
        prizes = [{"medal": 1, "kind": "rider", "name": "Big_Red"}, {"medal": 3, "kind": "map", "name": "next-one", "more": 1}]
        track_editor.set_challenge(self.target, {**DARE, "boost": [4, 700], "prizes": prizes})
        self.assertEqual(self.text()[4:7], ["boost 4 60", "prize 1 rider Big_Red", "prize 3 map next-one"])
        self.assertNotIn("more", json.loads((self.track / "track.json").read_text("utf-8"))["challenge"]["prizes"][1])
        for wrong in ({"medal": 4, "kind": "rider", "name": "A"}, {"medal": 1, "kind": "song", "name": "A"}, {"medal": 1, "kind": "map", "name": "peak"},
                      {"medal": 1, "kind": "map", "name": "../x"}, {"medal": 1, "kind": "rider", "name": "a\nb"}):
            with self.assertRaises(ValueError):
                track_editor.set_challenge(self.target, {**DARE, "prizes": [wrong]})

    def test_results_cleared(self):
        with mock.patch.object(track_editor, "MODS_HOME", self.home):
            (self.home / "records").mkdir()
            for name in ("peak", "peak-2"):
                (self.home / "records" / f"{name}.challenge.txt").write_text("11.72 3 ANN\n", "utf-8")
            track_editor.clear_results(self.target)
            self.assertEqual([p.name for p in (self.home / "records").iterdir()], ["peak-2.challenge.txt"])

    def test_what_is_refused(self):
        for wrong in ({"type": "race"}, {"time": float("nan")}, {"medals": [1, 2]}, {"gates": [[0, 0, 0, 0, 0]]}, {"gates": [[0, 0, 0, 5, 0]] * 65}):
            with self.assertRaises(ValueError):
                track_editor.set_challenge(self.target, {**DARE, **wrong})
        self.assertNotIn("challenge", json.loads((self.track / "track.json").read_text("utf-8")))
        self.keep("race")
        with self.assertRaises(ValueError):
            track_editor.set_challenge(self.target, DARE)

    def test_best_results(self):
        with mock.patch.object(track_editor, "MODS_HOME", self.home):
            self.assertEqual(track_editor.best_results(self.target), [])
            (self.home / "records").mkdir()
            (self.home / "records" / "peak.challenge.txt").write_text("11.72 3 PLAYER 1\n14.00 0 ANN B\nbroken\n", "utf-8")
            self.assertEqual(track_editor.best_results(self.target), [{"value": 11.72, "medal": 3, "name": "PLAYER 1"}, {"value": 14.0, "medal": 0, "name": "ANN B"}])


if __name__ == "__main__":
    unittest.main()
