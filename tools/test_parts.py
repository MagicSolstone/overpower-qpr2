"""Bolt-on parts (parts.py and the Studio's part in track_editor.py): every part in every style with its sliders at their
ends is a sound shape; the game's models take them, and lose what is hidden; saving, moving the rider, importing a body,
copying, deleting and going back leave the right files.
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

import parts                    # noqa: E402
import romwalk                  # noqa: E402
import track_editor as editor   # noqa: E402
import vehicles                 # noqa: E402


def preset(key, **more):
    return dict(parts.PRESETS[key]["part"], **more)


def extremes():
    """Every kind in every style as it is, then with each slider at either end."""
    seen = set()
    for key, found in parts.PRESETS.items():
        kind = found["part"]["kind"]
        if kind in seen:
            continue
        seen.add(kind)
        for style in parts.KINDS[kind]:
            yield preset(key, style=style)
            limits = {**parts.RANGES, **dict(zip("whl", parts.SIZES[kind]))}
            for slider in ("w", "h", "l", "thick", "count", "tilt", "turn"):
                for value in limits[slider]:
                    yield preset(key, style=style, **{slider: value})
            for end in (0, 1):
                yield preset(key, style=style, **{s: limits[s][end] for s in ("w", "h", "l", "thick", "count")})


class ShapeTest(unittest.TestCase):
    def test_every_slider(self):
        kinds = set()
        for sent in extremes():
            part = parts.check_part(sent)
            kinds.add(part["kind"])
            with self.subTest(part=part):
                pos, nor, uvs, tris = parts.make(part, 15)
                self.assertTrue(8 <= len(tris) < 6000, len(tris))
                self.assertTrue(len(pos) == len(nor) == len(uvs))
                self.assertLess(max(max(t) for t in tris), len(pos))
                self.assertTrue(all(abs(v) < 12 for p in pos for v in p))         # also no NaN
                self.assertTrue(all(.98 < sum(v * v for v in n) < 1.02 for n in nor))
                self.assertTrue(all(0 <= v <= 1 for uv in uvs for v in uv))
                wrong = 0                                                       # winding and normals agree
                for a, b, c in tris:
                    n = parts._cross(parts._sub(pos[b], pos[a]), parts._sub(pos[c], pos[a]))
                    wrong += sum(n[i] * (nor[a][i] + nor[b][i] + nor[c][i]) for i in range(3)) < -1e-9
                self.assertEqual(wrong, 0)
        self.assertEqual(kinds, set(parts.KINDS))

    def test_size_is_the_size_asked_for(self):
        for key in ("box", "shape", "tank", "nose"):
            pos = parts.make(parts.check_part(preset(key, tilt=0, w=.4, h=.3, l=.5)))[0]
            for axis, size in enumerate((.4, .3, .5)):
                span = max(p[axis] for p in pos) - min(p[axis] for p in pos)
                self.assertAlmostEqual(span, size, delta=.07, msg=(key, axis))

    def test_pairs_are_mirrored(self):
        pos = parts.make(parts.check_part(preset("frontFenders")))[0]
        self.assertAlmostEqual(min(p[0] for p in pos), -max(p[0] for p in pos), places=6)

    def test_refused(self):
        for bad in ({"kind": "rocket"}, {"kind": "seat", "style": "x"}, {"kind": "seat", "w": 9}, {"kind": "seat", "x": float("nan")},
                    {"kind": "seat", "main": "red"}):
            with self.assertRaises(ValueError, msg=str(bad)):
                parts.check({"parts": [bad]})
        with self.assertRaises(ValueError):
            parts.check({"parts": [preset("box")] * (parts.MOST_PARTS + 1)})
        self.assertEqual(parts.check({"hide": ["Body", "exhaust"]})["hide"], ["exhaust"])


@unittest.skipUnless((editor.DISC / "Cars").is_dir(), "needs the game folder")
class StudioTest(unittest.TestCase):
    ALL = {"parts": [preset(k) for k in list(parts.PRESETS)[:parts.MOST_PARTS]], "hide": list(parts.HIDE)}

    def files(self):
        return {str(p.relative_to(editor.MODS)): p.read_bytes() for p in editor.MODS.rglob("*")
                if p.is_file() and p.suffix in (".rom", ".shm", ".bog", ".pts", ".plain")}

    def rom(self, name, part="Body"):
        return (editor.MODS / "Cars" / name / (part + ".rom")).read_bytes()

    def test_models_of_every_vehicle(self):
        """Body and select-screen model take the parts, and lose exactly what is hidden."""
        spec = parts.check(self.ALL)
        for name in vehicles.vehicles(editor.CARS):
            with self.subTest(name=name):
                body = editor.disc(name, "Body.rom").read_bytes()
                made = parts.with_mesh(parts.hide_in_part(body, True), parts.make_all(spec), "PT_Test")
                meshes, _, ok = romwalk.walk(made)
                self.assertTrue(ok)
                self.assertEqual(len(meshes), len(romwalk.walk(body)[0]) + -(-len(parts.make_all(spec)[3]) // parts.PIECE))
                self.assertEqual(editor.rom_textures(made), editor.rom_textures(body) + ["PT_Test"])
                left = [p for p in parts.pieces(made) if p[3] != "PT_Test"]
                self.assertTrue(left and all(not parts.bodywork(p[3]) for p in left))
                menu = editor.menu_model(name).read_bytes()
                hidden = 0
                spec["hide"] = [h for h in parts.HIDE if h != "arms" or name != "ATC"]     # its fork is held otherwise there
                for h in set(spec["hide"]) - {"bodywork"}:  # "body" is the same file, all of it
                    for part in parts.HIDE[h]:
                        f = editor.disc(name, part + ".rom")
                        if f.is_file():
                            hidden += sum(h != "bodywork" or parts.bodywork(p[3]) for p in parts.pieces(f.read_bytes()))
                shown = editor.menu_with_parts(menu, name, json.dumps(spec), "PT_Test")
                self.assertTrue(romwalk.walk(shown)[2])
                gone = len(parts.pieces(menu)) - sum(p[3] != "PT_Test" for p in parts.pieces(shown))
                self.assertGreater(gone, hidden * .9)
                self.assertLessEqual(gone, hidden)

    def test_save_and_put_back(self):
        before = self.files()
        spec = {"parts": [preset("box"), preset("exhaust")], "hide": ["exhaust", "rearFenders"]}
        editor.save_parts("Bandit", {"spec": spec})
        self.assertIn("PT_Bandit", editor.rom_textures(self.rom("Bandit")))
        for part in ("Exhaust", "RLMudguard", "RRMudguard"):
            self.assertFalse(parts.pieces(self.rom("Bandit", part)))
        self.assertIn("PT_Bandit", editor.rom_textures((editor.MODS / "FrontEnd" / "Cars" / "Bandit.rom").read_bytes()))
        self.assertTrue((editor.MODS / "FrontEnd" / "Cars" / "PT_Bandit.bog").is_file())
        first = self.files()
        editor.save_parts("Bandit", {"spec": spec})             # again: not put on twice
        self.assertEqual(self.files(), first)
        info = editor.parts_info("Bandit")
        self.assertEqual(info["spec"], parts.check(spec))
        body = next(p for p in info["plain"] if p["part"] == "Body")
        self.assertNotIn("PT_Bandit", [m["tex"] for m in body["meshes"]])
        editor.save_parts("Bandit", {"spec": {"parts": [], "hide": []}})
        self.assertEqual(self.files(), before)
        self.assertFalse(editor.PARTS_FILE.exists())

    def test_with_everything_else(self):
        """The rider moved, a part swapped, tires, a copy of it all: the parts stay, and come off cleanly."""
        before = self.files()
        spec = {"parts": [preset("shape", x=0, y=1, z=0)], "hide": ["bodywork"]}
        editor.swap_part("Storm", "Body", "Rocket")
        plain = self.rom("Storm")
        editor.save_parts("Storm", {"spec": spec})
        self.assertEqual(editor.vehicle_layout("Storm")["parts"][0]["own"], True)
        editor.set_rider("Storm", [0, .5, 0])                   # the vehicle goes down, the parts with it
        middle = [p[4] for p in parts.pieces(self.rom("Storm")) if p[3] == "PT_Storm"]
        self.assertAlmostEqual(sum(m[1] for m in middle) / len(middle), .5, delta=.02)
        editor.save_tires("Storm", {"spec": {"style": "mud"}})
        names = editor.rom_textures((editor.MODS / "FrontEnd" / "Cars" / "Storm.rom").read_bytes())
        self.assertTrue({"PT_Storm", "TY_Storm"} <= set(names))

        editor.copy_vehicle("Storm", "Stormy")
        self.assertIn("PT_Stormy", editor.rom_textures(self.rom("Stormy")))
        self.assertNotIn("PT_Storm", editor.rom_textures(self.rom("Stormy")))
        editor.save_parts("Stormy", {"reset": True})
        self.assertTrue((editor.MODS / "Cars" / "Stormy" / "Body.rom").is_file())        # a copy needs all its files
        editor.save_parts("Stormy", {"spec": spec})
        editor.delete_copy("Stormy")
        self.assertFalse([f for f in self.files() if "Stormy" in f])
        self.assertEqual(list(editor.read_parts()), ["Storm"])

        editor.set_rider("Storm", [0, 0, 0])
        editor.save_parts("Storm", {"reset": True})
        a, b = self.rom("Storm"), plain
        self.assertTrue(editor.nearly_same(a, b))
        editor.save_parts("Storm", {"spec": spec})
        editor.reset_vehicle("Storm")
        self.assertEqual(self.files(), before)

    def test_rider_moves_curved_pieces(self):
        """The body's curved pieces go along when the rider is moved."""
        data = editor.disc("Bandit", "Body.rom").read_bytes()
        now = parts.pieces(vehicles.shift_part(data, (0, -.5, 0)))
        self.assertTrue(all(abs(a[4][1] - b[4][1] - .5) < 1e-4 for a, b in zip(parts.pieces(data), now)))

    def test_refused_leaves_the_old_ones(self):
        editor.save_parts("Rocket", {"spec": {"parts": [preset("wing")], "hide": []}})
        was = self.files()
        with self.assertRaises(ValueError):
            editor.save_parts("Rocket", {"spec": {"parts": [preset("wing", w=7)], "hide": []}})
        with self.assertRaises(ValueError):
            editor.import_mesh("Rocket", "Body", "x.obj", b"", 1, [0, 0, 0])
        self.assertEqual(self.files(), was)
        editor.save_parts("Rocket", {"reset": True})


if __name__ == "__main__":
    unittest.main()
