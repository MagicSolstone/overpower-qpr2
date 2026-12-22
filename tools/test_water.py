"""The water of custom maps: what the Studio's tools\\water.py saves, that the game's ground drives as water under it
(water_ground_test.c), the Studio's own page (test_water.js), and the renderer's surface, held against the line of sight (water_test.c).
Set QPR2_TEST_PICTURES to a folder to keep the pictures. python3 tools/test_water.py"""
import json
import math
import os
import shutil
import struct
import subprocess
import tempfile
import unittest
from pathlib import Path
from unittest import mock

import terrain
import track_data
import water
from test_boost_pads import row, thing
from test_ground_tiles import write
from test_object_room import CC, ROOT
from test_quad_shadows import READY, build


def land(c, r):
    """The hollow water_test.c expects, 2 m between heights."""
    x, z = c * 2 - 512, r * 2 - 512
    away = math.hypot(x, z) / 90
    if away < 1:
        return -8 * (0.5 + 0.5 * math.cos(math.pi * away)) + 2 * away * away
    return 2 + 0.06 * (away * 90 - 90) + 9 * math.sin(x / 41) * math.sin(z / 33) * min(1, away - 1)


def turned(angle):
    c, s = math.cos(angle), math.sin(angle)
    return [c, 0, -s, 0, 1, 0, s, 0, c]


def pool(position=(10, 0, -20), size=(60, 4, 30), rotation=None, name="WaterBox own 1"):
    return {"name": name, "position": list(position), "size": list(size), "rotation": rotation or turned(0.5)}


def kinds(kdt):
    return [struct.unpack_from("<I", kdt, 4 + 92 * i + 88)[0] for i in range(struct.unpack_from("<I", kdt)[0])]


class Saved(unittest.TestCase):
    def test_new_boxes(self):
        data = row([pool(), pool(name="WaterBox own 2")])
        self.assertEqual([b["name"] for b in track_data.boxes(bytes(data))], ["Start1", "WaterBox own 1", "WaterBox own 2"])
        self.assertEqual(struct.unpack_from("<I", data, 0x18)[0], 3)
        box = track_data.boxes(bytes(data))[1]
        self.assertEqual([round(v, 4) for v in box["position"] + box["size"]], [10, 0, -20, 60, 4, 30])
        self.assertEqual([track_data.kind(n) for n in ("WaterBox own 3", "waterbox", "WaterBox01")], ["water", "other", "other"])
        with self.assertRaises(ValueError):             # other boxes are copies of what the map has
            track_data.restructure(data, [dict(pool(name="Respot"), kind="respawn")], [])

    def test_the_file(self):
        with tempfile.TemporaryDirectory() as folder:
            folder = Path(folder)
            data = row([pool()], [thing("mod_boost_pad.clm", (1, 2, 3), size=(2, 1, 0.5)), thing("hut.clm", (0, 0, 0))])
            water.write(folder, data, {"colour": "#ff8000", "murk": 0.5})
            got = [float(v) for v in (folder / "water.txt").read_text().split()]
            want = [10, 2, -20, math.cos(0.5), -math.sin(0.5), 30, 15, 1, 128 / 255, 0, 0.5]
            self.assertEqual(len(got), 11)
            for a, b in zip(got, want):
                self.assertAlmostEqual(a, b, places=3)
            self.assertEqual([float(v) for v in (folder / "boost.txt").read_text().split()],
                             [1, 2, 3, 1, 0, 0, 0, 1, 0, 0, 0, 1, 4, 1.5, 1])
            water.write(folder, row(), None)            # all taken away again
            self.assertEqual(list(folder.iterdir()), [])
            for bad in ({"colour": "red"}, {"murk": "much"}):
                with self.assertRaises(ValueError):
                    water.look(bad)

    def test_water_stands_level(self):
        tilted = [0.8, 0.6, 0, -0.6, 0.8, 0, 0, 0, 1]
        self.assertEqual(water.upright(tilted), [1, 0, 0, 0, 1, 0, 0, 0, 1])
        for a, b in zip(water.upright(turned(2.5)), turned(2.5)):
            self.assertAlmostEqual(a, b)

    def test_small_maps_ground(self):
        spec = {"size": 256, "x": -128, "z": -128, "heights": [land(192 + i, 192 + k) for k in range(129) for i in range(129)],
                "paint": [0] * 128 * 128, "blocky": False}
        textures = [("", b"", 9)]
        found = water.sheets(row([pool((0, -4, 0), (120, 4, 60))]))
        dry, wet = terrain.collision(spec, textures), terrain.collision(spec, textures, found)
        self.assertEqual({9, terrain.WALL_TYPE}, set(kinds(dry)))
        under = kinds(wet).count(water.SURFACE)
        self.assertTrue(500 < under < 6000, under)
        # an original track's file, wetted afterwards and dried again, comes to the same
        later = bytearray(dry)
        self.assertTrue(water.wet(later, dry, found))
        differ = sum(a != b for a, b in zip(kinds(later), kinds(wet)))
        self.assertLess(differ, under * 0.06)           # a triangle's middle and its box's are not quite one
        self.assertFalse(water.wet(later, dry, found))
        self.assertTrue(water.wet(later, dry, []))
        self.assertEqual(bytes(later), dry)

    def test_after_every_change(self):
        """What a save does about water: on an original track's ground, a small map's own, and a large map's."""
        spec = {"size": 256, "x": -128, "z": -128, "heights": [land(192 + i, 192 + k) for k in range(129) for i in range(129)],
                "paint": [0] * 128 * 128, "blocky": False, "textures": [], "mountains": None}
        dry = terrain.collision(spec, [("", b"", 9)])
        with tempfile.TemporaryDirectory() as folder, mock.patch.dict(os.environ, {"QPR2_GAME": folder + "/game", "QPR2_MODS_HOME": folder + "/mods"}):
            import track_editor as studio
            disc, tracks = Path(folder) / "game/ATV", Path(folder) / "mods/tracks"
            base, home = "Dunes1", tracks / "lake"
            for where, data in ((studio.row_path(base), bytes(row())), (studio.kdt_path(base), dry)):
                for root in (disc, home / "files"):
                    (root / where).parent.mkdir(parents=True, exist_ok=True)
                    (root / where).write_bytes(data)
            (home / "track.json").write_text(json.dumps({"name": "Lake", "mode": "race", "base": base}))
            with mock.patch.multiple(studio, DISC=disc, TRACKS=tracks), \
                    mock.patch.object(terrain, "texture_files", lambda *a: [("", b"", 9)]):
                target = studio.Target("@lake")
                self.assertEqual(target.folder, home / "files")
                kdt = home / "files" / studio.kdt_path(base)
                wet = lambda: water.SURFACE in kinds(kdt.read_bytes())
                self.assertFalse(studio.follow_water(target))
                target.write(studio.row_path(base), row([pool((0, -4, 0), (120, 4, 60))]))
                studio.set_water(target, {"colour": "#102030", "murk": 1})
                self.assertTrue(studio.follow_water(target) and wet())
                self.assertTrue((home / "files/water.txt").read_text().rstrip().endswith("1.000"))
                self.assertFalse(studio.follow_water(target))               # nothing new
                kdt.write_bytes(dry)
                self.assertTrue(studio.follow_water(target, False, True) and wet())     # back on the original ground
                target.write(studio.row_path(base), row())
                self.assertTrue(studio.follow_water(target))
                self.assertEqual(kdt.read_bytes(), dry)
                self.assertFalse((home / "files/water.txt").exists())
                studio.terrain_file(target).write_text(json.dumps(spec))    # a small map's own ground
                target.write(studio.row_path(base), row([pool((0, -4, 0), (120, 4, 60))]))
                self.assertTrue(studio.follow_water(target) and wet())
                studio.ground_file(target).write_bytes(b"")                 # a large map's file is only its walls
                target.write(studio.row_path(base), row([pool((0, -5, 0), (120, 4, 60))]))
                self.assertFalse(studio.follow_water(target))
                self.assertTrue((home / "files/water.txt").exists())

    @unittest.skipUnless(CC, "no C compiler")
    def test_large_maps_ground(self):
        with tempfile.TemporaryDirectory() as folder:
            folder = Path(folder)
            write(folder / "ground.tiles", 8, 8, -512.0, -512.0, 2.0, land, lambda c, r: 10, n=64)
            water.write(folder, row([pool((0, -4, 0), (120, 4, 60))]), None)
            render = ROOT / "src" / "render"
            program = folder / "water_ground_test"
            subprocess.run([CC, "-std=c11", "-O2", "-Wall", "-Wextra", "-I", str(render), str(ROOT / "tools/water_ground_test.c"),
                            *(str(render / n) for n in ("ground_grid.c", "roads.c", "water.c")), "-lm", "-o", str(program)], check=True)
            ran = subprocess.run([str(program), str(folder / "ground.tiles"), str(folder / "water.txt")], capture_output=True, text=True)
            self.assertEqual(ran.returncode, 0)
            wet, dry, wrong = map(int, ran.stdout.split())
            self.assertGreater(dry, 100000)
            self.assertLess(wrong, wet * 0.06)          # as above, at the shore
            # and tools/water.py finds the same ground wet
            found = water.sheets(row([pool((0, -4, 0), (120, 4, 60))]))
            mine = sum(water.covers(found, c * 2 - 511, land(c + .5, r + .5), r * 2 - 511) for c in range(512) for r in range(512))
            self.assertLess(abs(mine - wet), wet * 0.03)


@unittest.skipUnless(shutil.which("node"), "no node")
class Studio(unittest.TestCase):
    def test_the_page(self):
        ran = subprocess.run(["node", str(ROOT / "tools" / "test_water.js")], capture_output=True, text=True, timeout=120)
        print(ran.stdout)
        self.assertEqual(ran.returncode, 0, ran.stdout + ran.stderr)


@unittest.skipUnless(READY, "no compiler or development files")
class Drawn(unittest.TestCase):
    def test_it_is_where_the_sight_meets_it(self):
        with tempfile.TemporaryDirectory() as folder:
            program = build(folder, "water_test.c")
            ground = Path(folder) / "ground.tiles"
            write(ground, 8, 8, -512.0, -512.0, 2.0, land, lambda c, r: 10 if (c // 9 + r // 7) % 3 else 9, n=64)
            ran = subprocess.run([program, folder + "/cache", str(ground)], cwd=folder, capture_output=True, text=True, timeout=300)
            print(ran.stdout, ran.stderr[-3000:] if ran.returncode else "")
            self.assertEqual(ran.returncode, 0)


if __name__ == "__main__":
    unittest.main()
