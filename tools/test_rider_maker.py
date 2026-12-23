"""The rider creator: every choice makes a rider the game can take. Needs no game files."""
import math
import sys
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
import rider_maker as maker  # noqa: E402
import rider_mesh  # noqa: E402
import rider_wear  # noqa: E402


def outside(points, triangles):
    """How much space the triangles close in: positive when they look outwards."""
    total = 0
    for a, b, c in triangles:
        a, b, c = points[a], points[b], points[c]
        total += (a[0] * (b[1] * c[2] - b[2] * c[1]) + a[1] * (b[2] * c[0] - b[0] * c[2]) + a[2] * (b[0] * c[1] - b[1] * c[0])) / 6
    return total


class Maker(unittest.TestCase):
    def sound(self, spec, what):
        points, normals, uvs, bones, triangles = maker.make(maker.check(spec))
        self.assertTrue(len(points) == len(normals) == len(uvs) == len(bones), what)
        self.assertLessEqual(len(triangles), rider_mesh.LIMIT, what)
        self.assertLess(len(points), 65536, what)
        for p, n, uv, bone in zip(points, normals, uvs, bones):
            self.assertTrue(all(map(math.isfinite, (*p, *n, *uv))), what)
            self.assertAlmostEqual(sum(v * v for v in n), 1, places=3, msg=what)
            self.assertTrue(-1e-6 <= uv[0] <= 1 + 1e-6 and -1e-6 <= uv[1] <= 1 + 1e-6, (what, uv))
            self.assertIn(bone, range(31), what)
        self.assertTrue(all(0 <= i < len(points) for t in triangles for i in t), what)
        self.assertGreater(outside(points, triangles), .01, what)
        self.assertGreater(min(p[1] for p in points), -1.06, what)     # stands on the ground, not under it
        self.assertLess(min(p[1] for p in points), -1.02, what)
        return triangles

    def test_every_choice(self):
        for key, options in maker.CHOICES.items():
            for value in options:
                style = maker.HEAD_STYLE.get(value, {}) if key == "head" else {}
                self.sound({**maker.PLAIN, **style, key: value}, "%s %s" % (key, value))

    def test_every_extra_and_slider(self):
        for extra in maker.EXTRAS:
            self.sound({**maker.PLAIN, "extras": [extra]}, extra)
        for key, (_, low, high) in maker.SLIDERS.items():
            for value in (low, high):
                self.sound({**maker.PLAIN, key: value}, "%s %s" % (key, value))

    def test_presets_and_chance(self):
        for key, (_, spec) in maker.PRESETS.items():
            self.sound({**maker.PLAIN, **spec}, key)
        for seed in range(60):
            self.sound(maker.anyone(seed), "seed %d" % seed)
        self.assertEqual(maker.anyone(5), maker.anyone(5))

    def test_too_much_is_refused(self):
        spec = {**maker.PLAIN, **maker.PRESETS["knight"][1], "extras": list(maker.EXTRAS)}
        try:
            made = maker.make(maker.check(spec))
        except ValueError as e:
            self.assertIn("extra", str(e))
        else:
            self.assertLessEqual(len(made[4]), maker.MOST)

    def test_picture(self):
        for key in ("racer", "wizard", "road", "woods", "alien", "clown"):
            spec = maker.check({**maker.PLAIN, **maker.PRESETS[key][1]})
            rgb = maker.picture(spec)
            self.assertEqual(len(rgb), maker.SIDE ** 2 * 3)
            self.assertEqual(rgb, maker.picture(spec))
        self.assertLessEqual(max(len(maker.build(maker.check({**maker.PLAIN, **s})).cells) for _, s in maker.PRESETS.values()), maker.CELLS)

    def test_helmets(self):
        for hat in rider_wear.HELMETS:
            for key in ("guard", "peak", "visor", "topper"):
                for value in maker.CHOICES[key]:
                    self.sound({**maker.PLAIN, "hat": hat, key: value}, "%s %s %s" % (hat, key, value))
        for peak in rider_wear.PEAKS:                       # its sliders at both ends
            for way in (-1, 1):
                self.sound({**maker.PLAIN, "hat": "race", "peak": peak, "peakLength": way, "peakAngle": way, "peakWidth": -way}, "%s %d" % (peak, way))
        # an ATV helmet takes goggles, not a shield; the jaw reaches a little past the brow, no more
        got = maker.check({"hat": "aero", "visor": "blue"})
        self.assertEqual((got["visor"], got["eyewear"], got["lens"]), ("none", "goggles", "blue"))
        self.assertEqual(maker.check({"hat": "road", "visor": "blue"})["visor"], "blue")
        for hat in rider_wear.CROSS:
            shell = rider_wear.Shell(maker.Head(maker.PLAIN), {**maker.PLAIN, "hat": hat})
            jaw, brow, tail = shell.on(0, .55)[2], shell.on(0, .705)[2], shell.on(.5, .62)[2]
            self.assertTrue(.05 < (jaw - brow) / (brow - tail) < .22, (hat, jaw, brow, tail))
        for label, look in rider_wear.DESIGNS.values():     # the ready-made ones are choices the page can make
            got = maker.check({**maker.PLAIN, **look})
            self.assertEqual({k: got[k] for k in look}, look, label)
            self.sound({**maker.PLAIN, **look}, label)
        bare = maker.picture(maker.check({"hat": "race", "helmetPrint": "plain"}))
        for graphics in rider_wear.PATTERNS:                # every graphic shows; most of them on both sides of the head
            got = maker.picture(maker.check({"hat": "race", "helmetPrint": graphics}))
            self.assertEqual(graphics == "plain", got == bare, graphics)
        for head in maker.CHOICES["head"]:                  # over every head, and the face behind the opening
            self.sound({**maker.PLAIN, "hat": "race", "head": head}, head)
        # a helmet and a dress both have a piece of the picture, and nothing else is on it
        spec = maker.check({**maker.PLAIN, "hat": "road", "bottom": "long", "gear": list(rider_wear.GEAR)})
        mesh = maker.build(spec)
        x, y, w, h = mesh.shell_area()
        for k in range(len(mesh.cells)):
            a, b, size = mesh.square(k)
            self.assertTrue(b + size <= y or b >= y + h or a + size <= x or a >= x + w)
        self.assertTrue(x + w <= maker.UNIT and y + h <= maker.HAIR[1])

    def test_gear(self):
        for gear in rider_wear.GEAR:
            for top in ("tee", "bare", "puffer", "armor", "robe"):
                self.sound({**maker.PLAIN, "gear": [gear], "top": top}, "%s %s" % (gear, top))
        self.sound({**maker.PLAIN, **maker.PRESETS["racer"][1], "gear": list(rider_wear.GEAR)}, "all pads")

    def test_stickers(self):
        plain = maker.check({"hat": "race", "helmetPrint": "plain"})
        bare = maker.picture(plain)
        for art in rider_wear.ART:
            data = __import__("base64").b64encode(bytes([255, 0, 0, 255]) * rider_wear.PICTURE ** 2).decode() if art == "picture" else ""
            for a, v in ((.25, .4), (-.5, .5), (0, .01)):
                got = maker.picture(maker.check({**plain, "stickers": [{"art": art, "text": "AB 7", "a": a, "v": v, "data": data, "color": "#00ff00"}]}))
                self.assertGreater(sum(x != y for x, y in zip(got, bare)), 300, (art, a, v))
        # text reads the right way round when looked at from outside: an L's foot is on the right
        shell = rider_wear.Shell(maker.Head(plain), plain)
        wide, tall, data = rider_wear.sticker("text", "L", "#000000")
        row = lambda y: [data[(y * wide + x) * 4 + 3] for x in range(wide)]
        self.assertGreater(sum(row(int(tall * .8))[wide // 2:]), sum(row(int(tall * .3))[wide // 2:]))
        got = maker.picture(maker.check({**plain, "hatColor": "#ffffff", "stickers": [{"art": "text", "text": "L", "a": 0, "v": .42, "size": .06, "color": "#000000"}]}))
        x0, y0, w, h = (v * maker.FINE for v in maker.build(plain).shell_area())
        foot = [x for y in range(y0, y0 + h) for x in range(x0, x0 + w) if got[(y * maker.SIDE + x) * 3] < 60]
        # the character's left (a > 0) is the viewer's right, and further along the picture
        self.assertLess(sum(foot) / len(foot), (min(foot) + max(foot)) / 2 - 2)            # its stem is on the left
        self.assertGreater(shell.at(-.25, .5)[0], 0)
        many = maker.check({"stickers": [{"art": "star"}] * 20})["stickers"]
        self.assertEqual(len(many), rider_wear.MOST_STICKERS)
        self.assertEqual(maker.check({"stickers": [{"art": "text", "text": "tyl<er>!"}]})["stickers"][0]["text"], "TYLER!")
        for bad in ({"stickers": 3}, {"stickers": [{"art": "nonsense"}]}, {"stickers": [{"art": "star", "a": float("nan")}]}, {"stickers": [{"art": "picture", "data": "AAAA"}]}):
            with self.assertRaises(ValueError):
                maker.check(bad)

    def test_saved_earlier(self):
        """Looks from before: what is gone becomes something like it."""
        got = maker.check({"head": "skull", "hat": "santa", "print": "bones", "bottom": "skirt", "extras": ["guitar", "kneepads", "cape"], "extraColor": "#123456"})
        self.assertEqual((got["head"], got["hat"], got["print"], got["bottom"], got["extras"]), ("oval", "beanie", "plain", "long", ["cape"]))
        self.assertEqual((got["gear"], got["gearColor"]), (["knees"], "#123456"))
        got = maker.check({"hat": "race", "hatTrim": "#abcdef"})
        self.assertEqual((got["guard"], got["peak"], got["guardColor"]), ("vents", "race", "#abcdef"))
        self.assertEqual(maker.check(got), got)
        for gone in ("skeleton", "pumpkin", "santa", "rocker"):
            self.assertNotIn(gone, maker.PRESETS)

    def test_check(self):
        self.assertEqual(maker.check({}), maker.check(maker.PLAIN))
        self.assertEqual(maker.check({"weight": 99, "number": "a12345", "extras": ["cape", "nonsense"]})["weight"], 1)
        self.assertEqual(maker.check({"number": "a12345"})["number"], "12")
        self.assertEqual(maker.check({"extras": ["cape", "nonsense"]})["extras"], ["cape"])
        for bad in ({"hat": "nonsense"}, {"skin": "red"}, {"skin": "#12345g"}, {"weight": float("nan")}, None, []):
            with self.assertRaises(ValueError):
                maker.check(bad)

    def test_poses(self):
        points, normals, _, bones, _ = maker.make(maker.check({}))
        self.assertEqual(maker.posed(points, bones, "built"), points)
        stand = maker.posed(points, bones, "stand")
        self.assertLess(max(p[0] for p in stand), .6)               # the arms hang down
        for a, b in zip(points, stand):
            self.assertEqual(a[0] == 0, b[0] == 0) if a[0] == 0 else None
        for n in maker.posed(normals, bones, "ride", True):
            self.assertAlmostEqual(sum(v * v for v in n), 1, places=3)


if __name__ == "__main__":
    unittest.main()
