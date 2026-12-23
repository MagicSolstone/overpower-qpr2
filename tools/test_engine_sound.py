"""Engine sounds: the three lists of dials agree (Studio's server, page and game), and what is saved is what the game
reads. The parts that need a vehicle use the game folder (skipped without it)."""
import os
import re
import sys
import tempfile
import unittest
from pathlib import Path

ROOT = Path(__file__).parent
sys.path.insert(0, str(ROOT))
HOME = tempfile.TemporaryDirectory()
os.environ["QPR2_MODS_HOME"] = HOME.name            # before the editor works out its folders

import track_editor as editor   # noqa: E402

LISTED = Path(HOME.name) / "files" / "engine_sounds.txt"


class DialTest(unittest.TestCase):
    def test_one_list_in_three_places(self):
        game = re.findall(r"DIAL\((\w+), (\d+), (\d+), (\d+), (?:\.01|1)\)", (ROOT.parent / "src/decomp/engine_sound.c").read_text("utf-8"))
        page = re.findall(r'\["(\w+)",(\d+),(\d+),(\d+),(?:\.01|1)\]', (ROOT / "engine_sound.js").read_text("utf-8"))
        server = [(k, *map(str, v)) for k, v in editor.ENGINE_DIALS.items()]
        self.assertEqual(len(game), 14)
        self.assertEqual(game, page)
        self.assertEqual(game, server)

    def test_check(self):
        dials = editor.engine_check({"kind": "x/../y", "dials": {"growl": 500, "strokes": 2.4, "idle": -1, "other": 3}})
        self.assertEqual(dials["kind"], "xy")
        self.assertEqual((dials["dials"]["growl"], dials["dials"]["strokes"], dials["dials"]["idle"]), (100, 2, 200))
        self.assertNotIn("other", dials["dials"])
        for bad in (None, {}, {"dials": 3}, {"dials": {"growl": "loud"}}, {"dials": {"growl": float("nan")}}, {"dials": {"growl": True}}):
            with self.assertRaises(ValueError):
                editor.engine_check(bad)


@unittest.skipUnless((editor.DISC / "Cars").is_dir(), "needs the game folder")
class SaveTest(unittest.TestCase):
    def test_save_copy_and_put_back(self):
        editor.save_engine("Bandit", {"spec": {"kind": "diesel", "dials": {"knock": 75}}})
        self.assertTrue(LISTED.read_text("utf-8").startswith("Bandit: volume=100 "))
        self.assertIn(" knock=75 ", LISTED.read_text("utf-8"))
        made = editor.new_vehicle({"base": "Bandit", "name": "Rattler"})["name"]
        self.assertEqual(editor.engine_info(made)["spec"]["dials"]["knock"], 75)            # a copy sounds the same
        editor.delete_copy(made)
        self.assertEqual(list(editor.read_engines()), ["Bandit"])
        editor.reset_vehicle("Bandit")
        self.assertFalse(LISTED.exists())
        with self.assertRaises(ValueError):
            editor.save_engine("Nobody", {"reset": True})


if __name__ == "__main__":
    unittest.main()
