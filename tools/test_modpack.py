"""Checks tools/modpack.py: py -3 tools/test_modpack.py"""
import json
import os
import shutil
import sys
import tempfile
import unittest
import zipfile

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import modpack  # noqa: E402


def make_track(root, name="My Track"):
    folder = os.path.join(root, "src", name)
    os.makedirs(os.path.join(folder, "files", "Setup"))
    with open(os.path.join(folder, "track.json"), "w") as f:
        json.dump({"name": name, "mode": "race", "base": "Dunes1"}, f)
    with open(os.path.join(folder, "files", "Setup", "Tracks.xml"), "w") as f:
        f.write("<x/>")
    return folder


def bad_pack(path, entries, manifest=None):
    with zipfile.ZipFile(path, "w") as z:
        if manifest is not False:
            z.writestr("mod.json", json.dumps(manifest or {"format": 1, "kind": "track", "name": "Bad"}))
        z.writestr("track.json", "{}")
        z.writestr("files/a", "a")
        for name, data in entries:
            z.writestr(name, data)


class Pack(unittest.TestCase):
    def setUp(self):
        self.dir = tempfile.mkdtemp()
        self.tracks = os.path.join(self.dir, "tracks")

    def tearDown(self):
        shutil.rmtree(self.dir, ignore_errors=True)

    def test_round_trip(self):
        folder = make_track(self.dir)
        out = modpack.pack(folder, os.path.join(self.dir, "x"), author="Ann", about="Hi")
        self.assertTrue(out.endswith(".qpr2mod"))
        self.assertEqual(modpack.install(out, self.tracks), "My Track")
        got = modpack.listing(self.tracks)
        self.assertEqual([t["name"] for t in got], ["My Track"])
        self.assertEqual(got[0]["author"], "Ann")
        self.assertTrue(os.path.isfile(os.path.join(self.tracks, "My Track", "files", "Setup", "Tracks.xml")))
        with self.assertRaises(modpack.PackError):      # already there
            modpack.install(out, self.tracks)
        modpack.install(out, self.tracks, replace=True)
        modpack.remove(self.tracks, "My Track")
        self.assertEqual(modpack.listing(self.tracks), [])

    def test_own_shapes_travel(self):
        folder = make_track(os.path.join(self.dir, "mods"))    # mods/src/<name>
        models = os.path.join(folder, "files", "Levels", "Dunes", "Models")
        os.makedirs(models)
        with open(os.path.join(models, "mod_Ramp.rom"), "w") as f:
            f.write("r")
        for label in ("Ramp", "Unused"):
            shape = os.path.join(self.dir, "mods", "models", label)
            os.makedirs(shape)
            with open(os.path.join(shape, "model.json"), "w") as f:
                json.dump({"file": "mod_" + label}, f)
        out = modpack.pack(folder, os.path.join(self.dir, "x"))
        other = os.path.join(self.dir, "other", "tracks")
        name = modpack.install(out, other)
        shapes = os.path.join(self.dir, "other", "models")
        self.assertEqual(os.listdir(shapes), ["Ramp"])
        self.assertFalse(os.path.exists(os.path.join(other, name, "models")))
        modpack.install(out, other, replace=True)          # what is there stays

    def test_escape_is_refused(self):
        for evil in ("../evil.txt", "files/../../evil.txt", "/abs.txt", "C:/abs.txt", "..\\evil.txt"):
            p = os.path.join(self.dir, "e.qpr2mod")
            bad_pack(p, [(evil, "x")])
            with self.assertRaises(modpack.PackError, msg=evil):
                modpack.install(p, self.tracks)
        self.assertFalse(os.path.exists(os.path.join(self.dir, "evil.txt")))

    def test_link_is_refused(self):
        p = os.path.join(self.dir, "l.qpr2mod")
        with zipfile.ZipFile(p, "w") as z:
            z.writestr("mod.json", json.dumps({"format": 1, "kind": "track", "name": "L"}))
            z.writestr("track.json", "{}")
            z.writestr("files/a", "a")
            info = zipfile.ZipInfo("files/link")
            info.external_attr = (0o120777 << 16)
            z.writestr(info, "/etc/passwd")
        with self.assertRaises(modpack.PackError):
            modpack.install(p, self.tracks)

    def test_bad_manifests(self):
        cases = [False, {"format": 2, "kind": "track", "name": "x"},
                 {"format": 1, "kind": "exe", "name": "x"},
                 {"format": 1, "kind": "track", "name": "///"}]
        for manifest in cases:
            p = os.path.join(self.dir, "m.qpr2mod")
            bad_pack(p, [], manifest)
            with self.assertRaises(modpack.PackError, msg=str(manifest)):
                modpack.install(p, self.tracks)

    def test_not_a_zip_and_remove_guards(self):
        p = os.path.join(self.dir, "n.qpr2mod")
        with open(p, "wb") as f:
            f.write(b"hello")
        with self.assertRaises(modpack.PackError):
            modpack.install(p, self.tracks)
        os.makedirs(self.tracks)
        for name in ("..", "a/b", "", "."):
            with self.assertRaises(modpack.PackError):
                modpack.remove(self.tracks, name)

    def test_name_is_cleaned(self):
        self.assertEqual(modpack.clean_name("../My <Track>?"), "My Track")


class Setup(unittest.TestCase):
    def setUp(self):
        self.dir = tempfile.mkdtemp()
        self.addCleanup(shutil.rmtree, self.dir, True)
        self.here = os.path.join(self.dir, "here", "mods")
        self.there = os.path.join(self.dir, "there", "mods")

    def put(self, mods, name, text):
        path = os.path.join(mods, *name.split("/"))
        os.makedirs(os.path.dirname(path), exist_ok=True)
        with open(path, "w") as f:
            f.write(text)

    def read(self, mods, name):
        with open(os.path.join(mods, *name.split("/"))) as f:
            return f.read()

    def test_round_trip_keeps_what_was_there(self):
        for name in ("files/vehicles.txt", "files/Cars/New/New.pts", "tracks/A/track.json", "vehicle_cards.json"):
            self.put(self.here, name, "new " + name)
        self.put(self.here, "scenery/x.bin", "not part of it")
        out, count = modpack.export_setup(self.here, os.path.join(self.dir, "all"))
        self.assertTrue(out.endswith(".qpr2setup"))
        self.assertEqual(count, 4)
        self.put(self.there, "files/music.txt", "old")
        self.put(self.there, "scenery/keep.bin", "kept")
        backup = modpack.import_setup(out, self.there)
        self.assertEqual(self.read(self.there, "tracks/A/track.json"), "new tracks/A/track.json")
        self.assertFalse(os.path.exists(os.path.join(self.there, "files", "music.txt")))
        self.assertEqual(self.read(backup, "files/music.txt"), "old")
        self.assertEqual(self.read(self.there, "scenery/keep.bin"), "kept")
        self.assertFalse(os.path.exists(self.there + ".importing"))

    def test_first_import_has_no_backup(self):
        self.put(self.here, "files/vehicles.txt", "v")
        out, _ = modpack.export_setup(self.here, os.path.join(self.dir, "all"))
        self.assertIsNone(modpack.import_setup(out, self.there))

    def test_save_and_records_travel(self):
        here = os.path.join(self.dir, "here", "hdd")
        there = os.path.join(self.dir, "there", "hdd")
        self.put(self.here, "records/A.txt", "best")
        self.put(here, "UDATA/4143000a/P/Records", "new save")
        self.put(here, "Partition1.img", "made by the game")
        self.put(there, "UDATA/4143000a/Q/Records", "old save")
        self.put(there, "Partition1.img", "kept")
        out, count = modpack.export_setup(self.here, os.path.join(self.dir, "all"), here)
        self.assertEqual(count, 2)
        backup = modpack.import_setup(out, self.there, there)
        self.assertEqual(self.read(self.there, "records/A.txt"), "best")
        self.assertEqual(self.read(there, "UDATA/4143000a/P/Records"), "new save")
        self.assertFalse(os.path.exists(os.path.join(there, "UDATA", "4143000a", "Q")))
        self.assertEqual(self.read(backup, "save/UDATA/4143000a/Q/Records"), "old save")
        self.assertEqual(self.read(there, "Partition1.img"), "kept")

    def test_older_file_leaves_save_and_records(self):
        there = os.path.join(self.dir, "there", "hdd")
        self.put(self.here, "files/vehicles.txt", "v")
        self.put(self.there, "records/A.txt", "mine")
        self.put(there, "UDATA/4143000a/Q/Records", "my save")
        out, _ = modpack.export_setup(self.here, os.path.join(self.dir, "all"))
        modpack.import_setup(out, self.there, there)
        self.assertEqual(self.read(self.there, "records/A.txt"), "mine")
        self.assertEqual(self.read(there, "UDATA/4143000a/Q/Records"), "my save")

    def test_bad_files_change_nothing(self):
        self.put(self.there, "files/music.txt", "old")
        for entries in ({"../out.txt": "x"}, {"elsewhere/x": "x"}, {"files/../../x": "x"}, {"save/Partition1.img": "x"}):
            p = os.path.join(self.dir, "bad.qpr2setup")
            with zipfile.ZipFile(p, "w") as z:
                z.writestr("mod.json", '{"format": 1, "kind": "everything"}')
                for name, text in entries.items():
                    z.writestr(name, text)
            with self.assertRaises(modpack.PackError, msg=str(entries)):
                modpack.import_setup(p, self.there)
        self.assertEqual(self.read(self.there, "files/music.txt"), "old")
        with self.assertRaises(modpack.PackError):      # nothing to export
            modpack.export_setup(os.path.join(self.dir, "empty"), os.path.join(self.dir, "none"))


if __name__ == "__main__":
    unittest.main()
