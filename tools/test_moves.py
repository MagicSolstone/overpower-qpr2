"""Your own animations: the files made from a few poses (moves.py), and what the Studio keeps of them. The first part
needs nothing; the rest uses the game folder (skipped without it) and a mods folder of its own."""
import json
import math
import os
import re
import sys
import tempfile
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).parent))
HOME = tempfile.TemporaryDirectory()
os.environ["QPR2_MODS_HOME"] = HOME.name            # before the editor works out its folders
ASKED = Path(HOME.name) / "asked.json"
os.environ["QPR2_PLAY_REQUEST"] = str(ASKED)

import anim                     # noqa: E402
import moves                    # noqa: E402
import track_editor as editor   # noqa: E402

STILL = [0.0, 0.0, 0.0, 1.0]
SEAT = {"q": [list(STILL) for _ in range(31)], "p": [0.0, 0.0, 0.0]}
REST = [[0.0, 0.1 * b, 0.0] for b in range(31)]
SOURCE = Path(__file__).parent.parent / "src" / "decomp" / "moves_ext.c"


def pose(angle=0.0, **more):
    """Sitting, with the chest turned about x."""
    half = math.radians(angle) / 2
    q = [list(STILL) for _ in range(31)]
    q[2] = [math.sin(half), 0.0, 0.0, math.cos(half)]
    return dict({"q": q, "p": [0.0, angle / 100, 0.0], "time": .5, "stay": 0, "through": False}, **more)


def angle(q):
    return math.degrees(2 * math.atan2(q[0], q[3]))


def made(kind, **move):
    move = moves.clean(kind, move)
    baked = moves.bake(kind, move, SEAT, REST)
    return move, baked, anim.read_pose(baked["rider"])


class FileTest(unittest.TestCase):
    def test_a_table_goes_on_after_four_entries(self):
        for keys in range(2, 12):                       # 16-bit places: more than 256 different ones
            places = [[(b + k / 100, 0.0, 0.0) for k in range(keys)] for b in range(150)]
            turns = [[(0.0, 0.0, math.sin(k), math.cos(k)) for k in range(keys)] for _ in range(150)]
            data = anim.build_cuban({"bones": 150, "keys": keys, "frames": keys, "flag": 0, "positions": places, "quaternions": turns})
            back = anim.read_pose(data)
            self.assertAlmostEqual(back["quaternions"][149][keys - 1][2], math.sin(keys - 1), places=5)
            count = 150 * keys
            tables = len(data) - 44 - 12 * len({p for r in places for p in r}) - 16 * keys
            self.assertEqual(tables, (count + -count % 4) * back["pbits"] // 8 + count * back["qbits"] // 8)

    def test_a_held_trick(self):
        move, baked, got = made("tricks", steps=[pose(40), pose(80, time=.25)], title="My <best> trick!")
        self.assertEqual(baked["keys"], 31)             # .75 s, 40 keys a second
        self.assertAlmostEqual(angle(got["quaternions"][2][0]), 0, places=2)        # from the seat
        self.assertAlmostEqual(angle(got["quaternions"][2][20]), 40, places=2)
        self.assertAlmostEqual(angle(got["quaternions"][2][30]), 80, places=2)
        self.assertEqual(baked["loop"], 0)
        self.assertIsNone(baked["vehicle"])
        self.assertEqual(moves.trick_line("Superman", move, baked), "Superman speed=0.5 flags=0 loop=0 loopexit=0 title=My best trick!")

    def test_rocking_while_held_begins_at_its_pose(self):
        _, baked, got = made("tricks", steps=[pose(40), pose(80, time=.25)], rock=0)
        self.assertEqual(baked["loop"], 10)
        self.assertAlmostEqual(angle(got["quaternions"][2][baked["keys"] - 1 - baked["loop"]]), 40, places=2)

    def test_once_goes_back_to_the_seat_and_the_vehicle_comes_round(self):
        move, baked, got = made("tricks", steps=[pose(60, bike={"turn": 320})], mode="once", back=.3)
        self.assertAlmostEqual(angle(got["quaternions"][2][-1]), 0, places=2)
        ride = anim.read_pose(baked["vehicle"])
        self.assertEqual((ride["bones"], ride["keys"]), (1, got["keys"]))
        self.assertAlmostEqual(abs(ride["quaternions"][0][-1][3]), 1, places=4)
        self.assertIn(" flags=1 ", moves.trick_line("Superman", move, baked))
        self.assertIn(" bike=1", moves.trick_line("Superman", move, baked))

    def test_no_jump_from_one_key_to_the_next(self):
        _, baked, got = made("tricks", steps=[pose(90, through=True, bike={"roll": 200}), pose(-30, stay=.2, bike={"roll": 360}), pose(20, bike={"roll": 720})])
        for rows in (got["quaternions"], anim.read_pose(baked["vehicle"])["quaternions"]):
            for row in rows:
                for a, b in zip(row, row[1:]):
                    turn = 2 * math.degrees(math.acos(min(1, abs(sum(x * y for x, y in zip(a, b))))))
                    self.assertLess(turn, 40)

    def test_riding_goes_round(self):
        _, _, got = made("riding", steps=[pose(10), pose(50), pose(30)])
        self.assertAlmostEqual(angle(got["quaternions"][2][0]), 10, places=2)
        self.assertAlmostEqual(angle(got["quaternions"][2][-1]), 10, places=2)
        _, _, still = made("riding", steps=[pose(25)])
        self.assertEqual(still["keys"], 2)

    def test_what_makes_no_sense_is_refused(self):
        for kind, bad in (("riding", {}), ("riding", {"steps": []}), ("tricks", {"steps": [{"q": [], "p": [0, 0, 0]}]}),
                          ("tricks", {"steps": [dict(pose(), p=[0, float("nan"), 0])]}), ("riding", {"steps": [pose()] * 25}),
                          ("riding", {"steps": [dict(pose(), q=[[0, 0, 0, 0]] * 31)]})):
            with self.assertRaises(ValueError):
                moves.clean(kind, bad)
        with self.assertRaises(ValueError):
            made("tricks", steps=[pose(time=5, stay=5)] * 3)

    def test_the_game_has_the_same_names(self):
        text = SOURCE.read_text("utf-8")
        names = re.search(r"MOVE\[MOVES\] = \{(.*?)\}", text)[1]
        self.assertEqual(tuple(re.findall(r'"(\w+)"', names)), moves.RIDING)
        self.assertAlmostEqual(1 / float(re.search(r"KEYS_PER_SECOND ([\d.]+)f", text)[1]), moves.RIDING_KEY)


@unittest.skipUnless((editor.DISC / "Animations").is_dir(), "needs the game folder")
class StudioTest(unittest.TestCase):
    def setUp(self):
        self.folder = editor.MODS / "Animations"

    def save(self, kind, name, move, vehicle=""):
        return editor.move_save({"vehicle": vehicle, "kind": kind, "name": name, "move": move})

    def test_every_trick_of_the_game_can_be_started_from(self):
        self.assertEqual(set(editor.trick_numbers()), set(moves.TRICKS))
        for name in moves.TRICKS:
            got = editor.move_from(name)
            self.assertEqual(len(moves.clean("tricks", got)["steps"]), 3)

    def test_the_games_own_files_come_through(self):
        for name in ("Celebrations/bronze", "Stunts/Superman", "Generic/leen_back", "Crashes/fall_wheelie"):
            data = (editor.DISC / "Animations" / (name + ".cuban")).read_bytes()
            one = anim.read_pose(data)
            two = anim.read_pose(anim.build_cuban(one))
            self.assertEqual(one["positions"], two["positions"])
            self.assertEqual(one["quaternions"], two["quaternions"])

    def test_saving_and_taking_away(self):
        got = self.save("tricks", "Superman", {"steps": [pose(30, bike={"roll": 90})], "title": "Whip"})
        self.save("riding", "wheelie", {"steps": [pose(10)]}, "Blaze")
        self.assertEqual(got["mine"]["tricks"]["Superman"]["title"], "Whip")
        self.assertEqual(editor.moves_info("Blaze")["shared"], {"tricks": ["Superman"], "riding": []})
        self.assertTrue((self.folder / "Stunts" / "Superman_vehicle.cuban").is_file())
        self.assertTrue((self.folder / "Vehicle" / "Blaze" / "Riding" / "wheelie.cuban").is_file())
        self.assertIn("title=Whip", (self.folder / "tricks.txt").read_text())
        # sitting differently makes the trick again: it begins there
        before = (self.folder / "Stunts" / "Superman.cuban").read_bytes()
        file = editor.pose_info("", "leen_back")["files"]["leen_back"]
        for key in (0, 1):
            file["quaternions"][2][key] = moves.times(moves.turned(20, 0, 0), file["quaternions"][2][key])
        editor.pose_save({"files": {"leen_back": {"quaternions": file["quaternions"], "positions": file["positions"]}}})
        self.assertNotEqual(before, (self.folder / "Stunts" / "Superman.cuban").read_bytes())
        editor.pose_reset()
        self.assertEqual(before, (self.folder / "Stunts" / "Superman.cuban").read_bytes())
        # a trick that no longer moves the vehicle leaves nothing behind
        self.save("tricks", "Superman", {"steps": [pose(30)]})
        self.assertFalse((self.folder / "Stunts" / "Superman_vehicle.cuban").exists())
        self.save("tricks", "Superman", None)
        self.save("riding", "wheelie", None, "Blaze")
        self.assertEqual([f for f in self.folder.rglob("*") if f.is_file()], [])

    def test_try_in_game(self):
        editor.request_drive("Blaze", "trick:Superman")
        self.assertEqual(json.loads(ASKED.read_text()), {"vehicle": "Blaze", "show": "trick:Superman"})
        for bad in ("trick:Nothing", "wheelie:Superman", "x y"):
            with self.assertRaises(ValueError):
                editor.request_drive("Blaze", bad)
        for bad in ("../x", "Blazer"):
            with self.assertRaises(ValueError):
                self.save("riding", "wheelie", {"steps": [pose()]}, bad)


if __name__ == "__main__":
    unittest.main()
