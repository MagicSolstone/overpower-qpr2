"""The Studio's library (library.py): import once, use on more than one map, delete without breaking a map.
Uses the game folder (skipped without it) and a mods folder of its own."""
import os
import tempfile
import unittest
from pathlib import Path

HOME = tempfile.TemporaryDirectory()
os.environ["QPR2_MODS_HOME"] = HOME.name            # before the editor works out its folders

import library as lib           # noqa: E402
import track_data               # noqa: E402
import track_editor as editor   # noqa: E402

# a pyramid two metres across
PYRAMID = b"""v -1 0 -1
v 1 0 -1
v 1 0 1
v -1 0 1
v 0 1.5 0
f 1 2 5
f 2 3 5
f 3 4 5
f 4 1 5
f 1 4 3 2
"""


@unittest.skipUnless((editor.DISC / "Levels").is_dir(), "needs the game folder")
class LibraryTest(unittest.TestCase):
    def place(self, key, stem):
        editor.save(key, {"added": [{"kind": "object", "model": True, "name": stem + ".clm",
                                     "position": [0.0, 0.0, 0.0], "size": [1.0, 1.0, 1.0],
                                     "rotation": [1, 0, 0, 0, 1, 0, 0, 0, 1]}]})
        target = editor.Target(key)
        row = (target.folder / editor.row_path(target.base)).read_bytes()
        self.assertIn(stem.lower() + ".clm", [o["name"].lower() for o in track_data.objects(row)])
        models = target.folder / "Levels" / editor.environment(target.base) / "Models"
        self.assertTrue((models / (stem + ".rom")).is_file(), "the map did not get the shape's files")

    def test_import_once_use_on_two_maps(self):
        lib.add(editor.LIBRARY, "Pyramid", "pyramid.obj", PYRAMID)
        with self.assertRaises(ValueError):
            lib.add(editor.LIBRARY, "pyramid", "other.obj", PYRAMID)    # no silent overwrite
        with self.assertRaises(ValueError):
            lib.add(editor.LIBRARY, "Bad", "bad.png", b"not a picture")
        self.assertEqual(editor.library_preview("Pyramid")["size"], [2.0, 1.5, 2.0])

        stem = editor.library_use({"name": "Pyramid", "scale": 2, "solid": True, "surface": {"own": True, "colour": "#808080"}})
        kept = next(i for i in editor.library_list() if i["name"] == "Pyramid")["settings"]
        self.assertEqual(kept, {"scale": 2.0, "surface": "own", "solid": True})
        first = editor.new_track("Library one", "race", "Dunes1")
        second = editor.new_track("Library two", "race", "Forest1")
        self.place(first, stem)
        self.place(second, stem)
        item = next(i for i in editor.library_list() if i["name"] == "Pyramid")
        self.assertEqual(sorted(item["maps"]), ["Library one", "Library two"])

        # deleting a placed item forgets the file and leaves the maps their shape
        self.assertEqual(len(editor.library_delete("Pyramid")["kept"]), 2)
        item = next(i for i in editor.library_list() if i["name"] == "Pyramid")
        self.assertTrue(item["builtin"])
        with self.assertRaises(ValueError):
            editor.library_delete("Pyramid")                            # placed: refused

    def test_unplaced_item_goes_with_its_shape(self):
        lib.add(editor.LIBRARY, "Spare", "spare.obj", PYRAMID)
        editor.library_use({"name": "Spare", "surface": {"colour": "#808080"}})
        editor.library_delete("Spare")
        self.assertNotIn("Spare", [i["name"] for i in editor.library_list()])

    def test_uses_are_noted_and_forgotten(self):
        lib.add(editor.LIBRARY, "Tyre", "tyre.obj", PYRAMID)
        editor.library_apply({"name": "Tyre", "use": {"type": "wheel", "scale": 0.3}})
        item = next(i for i in editor.library_list() if i["name"] == "Tyre")
        self.assertEqual([(u["type"], u["scale"]) for u in item["uses"]], [("wheel", 0.3)])
        with self.assertRaises(ValueError):                             # a model is not a face
            editor.library_apply({"name": "Tyre", "use": {"type": "face", "rider": "Nobody"}})
        editor.import_wheel({"radius": 0.3, "width": 0.3})              # something else goes on the wheels
        self.assertEqual(lib.uses(editor.LIBRARY), {})

    def test_maps_screen_import_is_kept(self):
        editor.new_model({"name": "From maps", "obj": PYRAMID.decode(), "texture": {"colour": "#808080"}})
        item = next(i for i in editor.library_list() if i["name"] == "From maps")
        self.assertFalse(item["builtin"])
        self.assertTrue(item["onMaps"])


if __name__ == "__main__":
    unittest.main()
