"""The rider creator: every choice makes a rider the game can take. Needs no game files."""
import math
import sys
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
import rider_maker as maker  # noqa: E402
import rider_mesh  # noqa: E402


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
        for key in ("racer", "wizard", "skeleton", "pumpkin", "alien", "clown"):
            spec = maker.check({**maker.PLAIN, **maker.PRESETS[key][1]})
            rgb = maker.picture(spec)
            self.assertEqual(len(rgb), maker.SIDE ** 2 * 3)
            self.assertEqual(rgb, maker.picture(spec))
        self.assertLessEqual(max(len(maker.build(maker.check({**maker.PLAIN, **s})).cells) for _, s in maker.PRESETS.values()), 64)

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
