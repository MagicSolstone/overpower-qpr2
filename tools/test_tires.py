"""Tires for one vehicle (tires.py and the Studio's part in track_editor.py): every type and every slider at its ends
gives a sound wheel; saving, copying, deleting and going back leave the right files.
The shapes need nothing; the rest uses the game folder (skipped without it) and a mods folder of its own."""
import json
import os
import struct
import sys
import tempfile
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).parent))
HOME = tempfile.TemporaryDirectory()
os.environ["QPR2_MODS_HOME"] = HOME.name            # before the editor works out its folders

import romwalk                  # noqa: E402
import tires                    # noqa: E402
import track_editor as editor   # noqa: E402
import vehicles                 # noqa: E402


def extremes():
    """Every type as it is, then with each slider at either end, each tread and each rim."""
    for style in tires.STYLES:
        yield {"style": style}
        for key, ends in tires.RANGES.items():
            for value in ends:
                yield {"style": style, key: value}
        for radius in tires.SIZES["radius"]:
            for width in tires.SIZES["width"]:
                size = {"radius": radius, "width": width}
                yield {"style": style, "front": size, "rear": size}
        for tread in tires.TREADS:
            yield {"style": style, "tread": tread, "depth": .07}
        for rim in tires.RIMS:
            yield {"style": style, "rim": rim}


class ShapeTest(unittest.TestCase):
    def test_every_slider(self):
        for sent in extremes():
            spec = tires.check(sent)
            for end in ("front", "rear"):
                with self.subTest(sent=sent, end=end):
                    pos, nor, uvs, tris = tires.make(spec, end)
                    size = spec[end]
                    self.assertLess(len(tris), 8000)
                    self.assertTrue(len(pos) == len(nor) == len(uvs))
                    self.assertLess(max(max(t) for t in tris), len(pos))
                    self.assertTrue(all(abs(v) < 2 for p in pos for v in p))          # also no NaN
                    self.assertTrue(all(.98 < sum(v * v for v in n) < 1.02 for n in nor))
                    self.assertTrue(all(0 <= v <= 1 for uv in uvs for v in uv))
                    out = max((p[1] ** 2 + p[2] ** 2) ** .5 for p in pos)
                    self.assertLess(out, size["radius"] + .002)
                    self.assertGreater(out, size["radius"] * .9)

    def test_faces_look_outward(self):
        """A face's winding and its normals agree, on the left wheel and on the mirrored right one."""
        for style in tires.STYLES:
            left = tires.make(tires.default_spec(style), "rear")
            for pos, nor, _, tris in (left, tires.mirrored(left)):
                wrong = 0
                for a, b, c in tris:
                    u, v = ([pos[k][i] - pos[a][i] for i in range(3)] for k in (b, c))
                    n = (u[1] * v[2] - u[2] * v[1], u[2] * v[0] - u[0] * v[2], u[0] * v[1] - u[1] * v[0])
                    wrong += sum(n[i] * (nor[a][i] + nor[b][i] + nor[c][i]) for i in range(3)) < -1e-12
                self.assertEqual(wrong, 0, style)

    def test_refused(self):
        for bad in ({"style": "square"}, {"tread": "x"}, {"rim": "x"}, {"tire": "red"}, {"depth": 5}, {"depth": float("nan")},
                    {"front": {"radius": 9}}):
            with self.assertRaises(ValueError, msg=str(bad)):
                tires.check(bad)


@unittest.skipUnless((editor.DISC / "Cars").is_dir(), "needs the game folder")
class StudioTest(unittest.TestCase):
    def numbers(self, name):
        return [round(v, 3) for v, _ in editor.tire_numbers(name)]

    def files(self):
        return sorted(str(p.relative_to(editor.MODS)) for p in editor.MODS.rglob("*") if p.is_file() and p.suffix in (".rom", ".shm", ".bog", ".params"))

    def test_menu_models(self):
        """Every vehicle's select-screen model takes tires: the wheels stand on one floor and it asks for the new picture."""
        for name in vehicles.vehicles(editor.CARS):
            for style in ("minecart", "monster"):
                with self.subTest(name=name, style=style):
                    data = editor.menu_model(name).read_bytes()
                    made = tires.menu_rom(data, tires.default_spec(style), "TY_Test")
                    self.assertTrue(romwalk.walk(made)[2])
                    self.assertIn("TY_Test", editor.rom_textures(made))
                    self.assertNotIn("GEN_Tyre", editor.rom_textures(made))
                    self.assertEqual(len(tires.menu_wheels(data)), 3 if name == "ATC" else 4)
                    self.assertLess(abs(struct.unpack_from("<f", made, 0x34)[0] + .02), .05)      # the floor

    def test_save_copy_delete_reset(self):
        before, game = self.files(), self.numbers("Bandit")
        editor.save_tires("Bandit", {"spec": {"style": "mud"}})
        self.assertEqual(self.numbers("Bandit"), [.30, .30, .31, .31])
        folder = editor.MODS / "Cars" / "Bandit"
        for own, _, end in editor.TIRE_PLACES:
            data = (folder / (own + ".rom")).read_bytes()
            self.assertTrue(romwalk.walk(data)[2])
            self.assertIn("TY_Bandit", editor.rom_textures(data))
            self.assertAlmostEqual(struct.unpack_from("<f", data, 0x40)[0], tires.STYLES["mud"][end]["radius"], delta=.01)
        self.assertEqual(self.numbers("Challenger"), game)          # nobody else's changed
        self.assertTrue((editor.MODS / "FrontEnd" / "Cars" / "TY_Bandit.bog").is_file())

        editor.copy_vehicle("Bandit", "Muddy")
        mine = editor.MODS / "Cars" / "Muddy"
        self.assertIn("TY_Muddy", editor.rom_textures((mine / "wheel_rear_left.rom").read_bytes()))
        self.assertFalse((mine / "TY_Bandit.bog").exists())
        self.assertIn("TY_Muddy", editor.rom_textures((editor.MODS / "FrontEnd" / "Cars" / "Muddy.rom").read_bytes()))
        editor.save_card("Muddy", {"name": "Muddy", "ratings": {}, "menuModel": "Bullet"})       # keeps its tires
        self.assertIn("TY_Muddy", editor.rom_textures((editor.MODS / "FrontEnd" / "Cars" / "Muddy.rom").read_bytes()))
        editor.delete_copy("Muddy")
        self.assertFalse([f for f in self.files() if "Muddy" in f])
        self.assertEqual(list(json.loads(editor.TIRE_FILE.read_text())), ["Bandit"])

        editor.save_tires("Bandit", {"spec": {"style": "monster", "drive": False}})              # the look alone
        self.assertEqual(self.numbers("Bandit"), game)
        editor.save_tires("Bandit", {"spec": {"style": "wagon"}})
        editor.reset_vehicle("Bandit")
        self.assertEqual((self.files(), self.numbers("Bandit")), (before, game))
        self.assertFalse(editor.TIRE_FILE.exists())

    def test_scaled_vehicles(self):
        """Storm draws its wheels smaller than their models; the size asked for is the size seen."""
        editor.save_tires("Storm", {"spec": {"style": "knobby"}})
        data = (editor.MODS / "Cars" / "Storm" / "wheel_rear_left.rom").read_bytes()
        self.assertAlmostEqual(struct.unpack_from("<f", data, 0x40)[0] * .85, .27, delta=.004)
        editor.save_tires("Storm", {"reset": True})


if __name__ == "__main__":
    unittest.main()
