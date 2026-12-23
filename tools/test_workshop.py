"""The Studio's bigger tools: the shape cage, own models as parts, ready-made vehicles, their poses, riders made in the
creator, and "Try in game". The first two need nothing; the rest uses the game folder (skipped without it) and a mods
folder of its own."""
import base64
import json
import os
import sys
import tempfile
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).parent))
HOME = tempfile.TemporaryDirectory()
os.environ["QPR2_MODS_HOME"] = HOME.name            # before the editor works out its folders
ASKED = Path(HOME.name) / "asked.json"
os.environ["QPR2_PLAY_REQUEST"] = str(ASKED)

import bodies                   # noqa: E402
import modpack                  # noqa: E402
import own_parts                # noqa: E402
import parts                    # noqa: E402
import rider_maker              # noqa: E402
import rider_mesh               # noqa: E402
import track_editor as editor   # noqa: E402
import vehicles                 # noqa: E402

CUBE = b"""v -1 -1 -1
v 1 -1 -1
v 1 1 -1
v -1 1 -1
v -1 -1 1
v 1 -1 1
v 1 1 1
v -1 1 1
f 4 3 2 1
f 5 6 7 8
f 1 2 6 5
f 3 4 8 7
f 2 3 7 6
f 4 1 5 8
"""


class CageTest(unittest.TestCase):
    def test_the_part_goes_with_its_points(self):
        mesh = parts.make(parts.check_part(parts.PRESETS["box"]["part"] if "box" in parts.PRESETS else next(iter(parts.PRESETS.values()))["part"]), 0)
        still = [[0.0, 0.0, 0.0] for _ in range(27)]
        pos, nor, _, _ = own_parts.pulled(mesh, still)
        self.assertLess(max(abs(a - b) for p, q in zip(mesh[0], pos) for a, b in zip(p, q)), 1e-9)     # nothing pulled: nothing moves
        low, high = ([f(p[k] for p in mesh[0]) for k in range(3)] for f in (min, max))
        for i in (0, 13, 26):                               # a corner, the middle, the far corner
            cage = [list(p) for p in still]
            cage[i] = [.1, .2, -.1]
            at = [low[k] + (high[k] - low[k]) * [i % 3, i // 3 % 3, i // 9][k] / 2 for k in range(3)]
            moved = own_parts.moved_place(at, low, high, cage)
            for a, b, d in zip(at, moved, cage[i]):
                self.assertAlmostEqual(b - a, d, places=6)
            _, nor, _, tris = own_parts.pulled(mesh, own_parts.check_cage(cage))
            self.assertTrue(all(.98 < sum(v * v for v in n) < 1.02 for n in nor))
            self.assertTrue(tris)
        for bad in (still[:5], [[9, 0, 0]] + still[1:], [[float("nan"), 0, 0]] + still[1:], None):
            with self.assertRaises(ValueError):
                own_parts.check_cage(bad)

    def test_a_model_of_ones_own(self):
        with tempfile.TemporaryDirectory() as folder:
            was, own_parts.FOLDER = own_parts.FOLDER, Path(folder)
            try:
                made = own_parts.add("My Crate!", "crate.obj", CUBE)
                self.assertEqual((made["key"], made["triangles"]), ("my_crate", 12))
                self.assertEqual(own_parts.add("My Crate!", "crate.obj", CUBE)["key"], "my_crate_2")
                pos, nor, _, _ = own_parts.sized("my_crate", .4, .2, .6)
                for k, size in enumerate((.4, .2, .6)):
                    self.assertAlmostEqual(max(p[k] for p in pos) - min(p[k] for p in pos), size, places=4)
                with self.assertRaises(ValueError):
                    own_parts.known("gone")
                with self.assertRaises(ValueError):
                    own_parts.path("../out")
            finally:
                own_parts.FOLDER = was


@unittest.skipUnless((editor.DISC / "Cars").is_dir(), "needs the game folder")
class StudioTest(unittest.TestCase):
    def tearDown(self):
        for name in list(editor.read_extra()):
            editor.delete_copy(name)
        for name in list(editor.read_rider_copies()):
            editor.delete_rider_copy(name)

    def points(self, name):
        return vehicles.read_points(editor.layout_files(name)[1].read_bytes())

    def test_every_kind_of_vehicle(self):
        info = editor.kits_info("Bandit")
        self.assertEqual(set(info["kits"]), set(bodies.KITS))
        for i, kit in enumerate(bodies.KITS):
            with self.subTest(kit=kit):
                name = "Kind%d" % i
                self.assertEqual(editor.new_vehicle({"base": "Bandit", "kit": kit, "name": name})["name"], name)
                self.assertTrue((editor.MODS / "Cars" / name / "Body.rom").is_file())
                self.assertIn(name, editor.read_extra())
                spec = editor.read_parts().get(name)
                if spec and parts.smoke_places(spec):       # the smoke comes from the new exhausts
                    at = {p["name"]: p["position"] for p in editor.vehicle_layout(name)["points"]}
                    self.assertTrue(at)
                editor.delete_copy(name)
                self.assertFalse((editor.MODS / "Cars" / name).exists())
        with self.assertRaises(ValueError):
            editor.new_vehicle({"base": "Bandit", "kit": "spaceship", "name": "No"})
        self.assertNotIn("No", editor.read_extra())

    def test_layout_keeps_with_two_exhausts(self):
        editor.copy_vehicle("Bandit", "Twin")
        key, found = next((k, p) for k, p in parts.PRESETS.items() if p["part"]["kind"] == "exhaust")
        spec = {"parts": [dict(found["part"], pair=True)], "hide": ["exhaust"] if "exhaust" in parts.HIDE else []}
        editor.save_parts("Twin", {"spec": spec})
        self.assertGreater(len(self.points("Twin")), 29)    # more smoke points than the game's vehicles have
        sent = [{"name": p["name"], "position": list(p["position"])} for p in editor.vehicle_layout("Twin")["points"]]
        k = next(i for i, p in enumerate(sent) if p["name"] == "steeringcentre") if any(p["name"] == "steeringcentre" for p in sent) else 0
        sent[k]["position"][1] += .05
        editor.save_layout("Twin", sent)
        now = editor.vehicle_layout("Twin")["points"]
        self.assertAlmostEqual(now[k]["position"][1], sent[k]["position"][1], places=4)
        self.assertGreater(len(self.points("Twin")), 29)
        editor.save_parts("Twin", {"reset": True})          # the exhausts off again: the moved point stays
        self.assertEqual(len(self.points("Twin")), 29)
        self.assertAlmostEqual(self.points("Twin")[k]["position"][1], sent[k]["position"][1], places=4)

    def test_pose_goes_with_its_vehicle(self):
        editor.copy_vehicle("Bandit", "Chair")
        info = editor.pose_info("Chair", "leen_back")
        files = info["files"]["leen_back"] if "files" in info else info["leen_back"]
        self.assertFalse(files["changed"])
        folder = editor.pose_folder("Chair") / "Generic"
        folder.mkdir(parents=True)
        original = editor.pose_path("leen_back", "Chair")[0].read_bytes()
        (folder / "leen_back.cuban").write_bytes(original)
        editor.copy_vehicle("Chair", "Chair2") if "Chair" in [v["name"] for v in editor.list_vehicles()] else None
        self.assertEqual((editor.pose_folder("Chair2") / "Generic" / "leen_back.cuban").read_bytes(), original)
        editor.delete_copy("Chair")
        self.assertFalse(editor.pose_folder("Chair").exists())
        self.assertTrue(editor.pose_folder("Chair2").exists())

    def test_a_rider_of_the_creator(self):
        spec = {**rider_maker.PLAIN, **rider_maker.PRESETS["wizard"][1]}
        icon = base64.b64encode(bytes((9, 8, 7, 255)) * 64 * 64).decode()
        self.assertEqual(editor.make_rider({"new": True, "name": "Merlin", "spec": spec, "icon": icon})["name"], "Merlin")
        roms, bogs = rider_mesh.shape_files("Merlin")
        first = [(editor.MODS / p).read_bytes() for p in (*roms, *bogs)]
        self.assertEqual(first[0], first[1])
        rider = next(c for c in editor.list_riders()["copies"] if c["name"] == "Merlin")
        self.assertEqual((rider["look"], rider["shape"], rider["icon"]), (rider_maker.check(spec), True, True))
        self.assertEqual(len(editor.rider_view("Merlin")["meshes"]), 1)
        self.assertIn("rider_looks.json", modpack.SETUP)
        # saved again with another hat: the same rider, other files
        editor.make_rider({"name": "Merlin", "spec": {**spec, "hat": "crown"}})
        self.assertNotEqual(first[0], (editor.MODS / roms[0]).read_bytes())
        self.assertEqual(editor.read_looks()["Merlin"]["hat"], "crown")
        # one made when pictures were smaller says so, until it is saved again
        older = lambda: next(c for c in editor.list_riders()["copies"] if c["name"] == "Merlin")["older"]
        self.assertFalse(older())
        (editor.MODS / bogs[0]).write_bytes(editor.models.write_bog(bytes(64 * 64 * 3), 64, 64))
        self.assertTrue(older())
        # painted by hand
        editor.paint_rider("Merlin", {"rgba": base64.b64encode(bytes((200, 10, 10, 255)) * rider_mesh.SIDE ** 2).decode()})
        self.assertNotEqual((editor.MODS / bogs[0]).read_bytes(), first[2])
        # refused before anything is written
        for bad in ({"new": True, "name": "Merlin", "spec": spec}, {"new": True, "name": "No good", "spec": spec},
                    {"new": True, "name": "Fresh", "spec": {"hat": "nonsense"}}, {"name": "Doug_Gust", "spec": spec}):
            with self.assertRaises(ValueError):
                editor.make_rider(bad)
        self.assertEqual(list(editor.read_rider_copies()), ["Merlin"])
        # back to the plain figure, then gone: nothing of it stays behind
        editor.reset_rider_shape("Merlin")
        self.assertEqual(editor.read_looks(), {})
        editor.make_rider({"name": "Merlin", "spec": spec})
        editor.delete_rider_copy("Merlin")
        self.assertEqual(editor.read_looks(), {})
        self.assertEqual([str(p) for p in editor.MODS.rglob("*erlin*")], [])

    def test_try_in_game(self):
        editor.make_rider({"new": True, "name": "Ted", "spec": {}})
        editor.request_ride("Ted")
        self.assertEqual(json.loads(ASKED.read_text("utf-8")), {"rider": "Ted"})
        editor.request_drive("Bandit")
        self.assertEqual(json.loads(ASKED.read_text("utf-8")), {"vehicle": "Bandit"})
        for ask, name in ((editor.request_ride, "Nobody"), (editor.request_drive, "Nothing")):
            with self.assertRaises(ValueError):
                ask(name)

    def test_the_pages_scripts_go_with_a_release(self):
        import re
        tools = Path(__file__).resolve().parent
        page = (tools / "vehicle_editor.html").read_text("utf-8")
        for name in re.findall(r'<script src="/([\w.]+)"', page):
            self.assertTrue((tools / name).is_file(), name)
            for script in ("make_release.py", "make_linux_release.py", "track_editor.py"):
                self.assertIn(name, (tools / script).read_text("utf-8"), script)


if __name__ == "__main__":
    unittest.main()
