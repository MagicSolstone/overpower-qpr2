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


if __name__ == "__main__":
    unittest.main()
