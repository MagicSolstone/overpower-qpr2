"""rider_mesh: the rider .rom written from a model file, bones, pictures. A made-up skeleton and template stand in
for the game's, so no game files are needed: py -3 tools\\test_rider_mesh.py
With QPR2_GAME set (the folder holding ATV), the nearest-bone rule is also measured on the game's own rider."""
import base64
import json
import os
import struct
import sys
import tempfile
import unittest
import zlib
from pathlib import Path

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import rider_mesh  # noqa: E402
import romwalk  # noqa: E402
import models  # noqa: E402
import track_editor  # noqa: E402

# The standing skeleton's joints, rounded: enough for bones to be chosen.
SPINE = {0: (0, -0.04, 0), 1: (0, 0.07, 0.02), 2: (0, 0.27, 0), 3: (0, 0.41, 0), 4: (0, 0.52, 0.03)}
RIGHT = {13: (-.108, .443, 0), 7: (-.059, .4, 0), 8: (-.155, .417, 0), 9: (-.4, .41, 0), 10: (-.66, .4, 0),
         11: (-.78, .4, 0), 14: (-.19, .51, 0), 23: (.102, -.067, 0), 24: (.063, -.49, 0), 25: (.076, -.956, -.08),
         26: (.079, -1.02, .14)}
MIRROR = {13: 21, 8: 16, 9: 17, 10: 18, 11: 19, 14: 22, 23: 27, 24: 28, 25: 29, 26: 30}


def skeleton():
    joints = [(0.0, 0.0, 0.0)] * 31
    for k, v in SPINE.items():
        joints[k] = v
    for k, v in RIGHT.items():
        joints[k] = v
        if k in MIRROR:
            joints[MIRROR[k]] = (-v[0], v[1], v[2])
    return joints


def template():
    head = bytearray(struct.pack("<4s4sI6I2if6f", b"ROM ", b"1.26", 0x77F50100, 1, 0, 0, 0, 0, 1, -1, -1, -1.0,
                                 *[0.0] * 6))
    record = bytearray(140)
    record[:6] = b"male11"
    return bytes(head + record)


def box_obj(boxes):
    """An .obj of boxes [(object name, centre, half size)], in model-file axes (front +Z, character's right -X)."""
    out, first = [], 1
    faces = [(0, 2, 6, 4), (1, 5, 7, 3), (0, 4, 5, 1), (2, 3, 7, 6), (0, 1, 3, 2), (4, 6, 7, 5)]
    for name, c, h in boxes:
        out.append("o " + name)
        for i in range(8):
            out.append("v %f %f %f" % tuple(c[k] + (h[k] if i >> k & 1 else -h[k]) for k in range(3)))
        out += ["f " + " ".join(str(first + i) for i in f) for f in faces]
        first += 8
    return "\n".join(out).encode()


def read_rom(data):
    """(texture names, mesh headers, vertices [(position, uv, bone)], triangles) of a written rider."""
    meshes, _, ok = romwalk.walk(data)
    assert ok
    names = [data[0x48 + 140 * i:0x48 + 140 * i + 64].split(b"\0")[0].decode()
             for i in range(struct.unpack_from("<I", data, 0x0C)[0])]
    at, h, _ = meshes[0]
    tris = [struct.unpack_from("<3I", data, at + 48 + 12 * i) for i in range(h[5])]
    start = at + 48 + 12 * h[5]
    verts = [(struct.unpack_from("<3f", data, start + 56 * i), struct.unpack_from("<2f", data, start + 56 * i + 24),
              struct.unpack_from("<I", data, start + 56 * i + 52)[0]) for i in range(h[8])]
    return names, [h for _, h, _ in meshes], verts, tris


def png(width, height, rows):
    def piece(tag, data):
        return struct.pack(">I", len(data)) + tag + data + struct.pack(">I", zlib.crc32(tag + data))
    return (b"\x89PNG\r\n\x1a\n" + piece(b"IHDR", struct.pack(">IIBBBBB", width, height, 8, 2, 0, 0, 0))
            + piece(b"IDAT", zlib.compress(rows)) + piece(b"IEND", b""))


class Writer(unittest.TestCase):
    def convert(self, boxes, **more):
        rom, bog, report = rider_mesh.convert(template(), "rider_Wizard", "w.obj", box_obj(boxes),
                                              skeleton=skeleton(), **more)
        return read_rom(rom), bog, report

    def test_rom_layout(self):
        (names, heads, verts, tris), bog, report = self.convert([("body", (0, 0.2, 0), (0.1, 0.2, 0.1))], keep=True)
        self.assertEqual(names, ["rider_Wizard", "CH_quadmud_01"])
        self.assertEqual(len(heads), 1)
        self.assertEqual(heads[0][1:3], (0, 1))                     # its own picture, then the mud
        self.assertEqual((heads[0][5], heads[0][6], len(tris)), (12, 0, 12))   # no Bezier patches
        self.assertEqual(report["triangles"], 12)
        self.assertEqual(bog[:8], b"BOG 1.01")
        self.assertEqual(struct.unpack_from("<2I", bog, 16), (rider_mesh.SIDE, rider_mesh.SIDE))

    def test_character_right_stays_right(self):
        # a model facing +Z holds its right hand at -X; in the game's files that hand is at +x, on bones 16..19
        (_, _, verts, _), _, _ = self.convert([("hand", (-0.85, 0.4, 0.0), (0.05, 0.05, 0.05))], keep=True)
        self.assertGreater(min(p[0] for p, _, _ in verts), 0.5)
        self.assertTrue({b for _, _, b in verts} <= {18, 19})
        (_, _, turned, _), _, _ = self.convert([("hand", (-0.85, 0.4, 0.0), (0.05, 0.05, 0.05))], keep=True,
                                               turn=True)
        self.assertTrue({b for _, _, b in turned} <= {10, 11})

    def test_small_piece_is_rigid_and_names_win(self):
        hat = ("thing", (0.0, 0.75, 0.0), (0.18, 0.02, 0.18))       # a brim: corners near the collar bones too
        staff = ("r_hand.001", (-0.8, 0.0, 0.0), (0.02, 0.9, 0.02))  # long, but named: all on the right hand
        (_, _, verts, _), _, _ = self.convert([hat, staff], keep=True)
        self.assertEqual({b for p, _, b in verts if abs(p[0]) < 0.5}, {4})
        self.assertEqual({b for p, _, b in verts if p[0] > 0.5}, {19})

    def test_large_piece_bends(self):
        (_, _, verts, _), _, _ = self.convert([("robe", (0, -0.3, 0), (0.2, 0.6, 0.1))], keep=True)
        self.assertGreater(len({b for _, _, b in verts}), 1)

    def test_height(self):
        (_, _, verts, _), _, _ = self.convert([("body", (3.0, 5.0, 1.0), (10, 20, 10))], height=2.0)
        self.assertAlmostEqual(min(p[1] for p, _, _ in verts), rider_mesh.FEET, 4)
        self.assertAlmostEqual(max(p[1] for p, _, _ in verts), rider_mesh.FEET + 2.0, 4)
        self.assertAlmostEqual(min(p[0] for p, _, _ in verts) + max(p[0] for p, _, _ in verts), 0.0, 4)

    def test_far_too_big_as_built(self):
        with self.assertRaises(ValueError):
            self.convert([("body", (0, 0, 0), (10, 20, 10))], keep=True)

    def test_too_many_triangles(self):
        boxes = [("b%d" % i, (0, 0, 0), (0.1, 0.1, 0.1)) for i in range(rider_mesh.LIMIT // 12 + 1)]
        with self.assertRaises(ValueError):
            self.convert(boxes, keep=True)

    def test_material_colours_become_a_picture(self):
        uvs, pixels = rider_mesh.palette([(0, 0)] * 6, [(0, 1, 2), (3, 4, 5)],
                                         [{"colour": (1.0, 0.0, 0.0)}, {"colour": (0.0, 0.0, 1.0)}])
        self.assertEqual(pixels[(4 * 64 + 4) * 3:][:3], bytes((255, 0, 0)))
        self.assertEqual(pixels[(4 * 64 + 12) * 3:][:3], bytes((0, 0, 255)))
        self.assertEqual((uvs[0], uvs[3]), ((0.0625, 0.0625), (0.1875, 0.0625)))

    def test_png(self):
        # two rows: stored plain, then as differences from the row above
        width, height, rgb = rider_mesh.read_png(png(2, 2, bytes((0, 10, 20, 30, 40, 50, 60, 2, 1, 1, 1, 1, 1, 1))))
        self.assertEqual((width, height), (2, 2))
        self.assertEqual(rgb, bytes((10, 20, 30, 40, 50, 60, 11, 21, 31, 41, 51, 61)))
        self.assertEqual(rider_mesh.resize(rgb, 2, 2, 4)[:12], bytes((10, 20, 30, 10, 20, 30, 40, 50, 60, 40, 50, 60)))

    def test_glb_picture(self):
        corners = struct.pack("<9f", 0, 0, 0, 0.5, 0, 0, 0, 0.5, 0)
        picture = png(1, 1, bytes((0, 200, 100, 50)))
        blob = corners + picture
        doc = {"scene": 0, "scenes": [{"nodes": [0]}], "nodes": [{"mesh": 0, "name": "head"}],
               "meshes": [{"primitives": [{"attributes": {"POSITION": 0}, "material": 0}]}],
               "materials": [{"pbrMetallicRoughness": {"baseColorTexture": {"index": 0}}}],
               "textures": [{"source": 0}], "images": [{"bufferView": 1}],
               "accessors": [{"bufferView": 0, "componentType": 5126, "count": 3, "type": "VEC3"}],
               "bufferViews": [{"buffer": 0, "byteLength": 36}, {"buffer": 0, "byteOffset": 36,
                                                                 "byteLength": len(picture)}],
               "buffers": [{"byteLength": len(blob)}]}
        text = json.dumps(doc).encode()
        text += b" " * (-len(text) % 4)
        blob += b"\0" * (-len(blob) % 4)
        glb = (struct.pack("<4sII", b"glTF", 2, 28 + len(text) + len(blob)) + struct.pack("<I4s", len(text), b"JSON")
               + text + struct.pack("<I4s", len(blob), b"BIN\0") + blob)
        rom, _, _ = rider_mesh.convert(template(), "rider_W", "w.glb", glb, keep=True, skeleton=skeleton())
        self.assertEqual({b for _, _, b in read_rom(rom)[2]}, {4})

    def test_mannequin_round_trip(self):
        # what the Studio hands out comes back on the bones it names
        data = rider_mesh.mannequin(skeleton()).encode()
        rom, _, _ = rider_mesh.convert(template(), "rider_M", "m.obj", data, keep=True, skeleton=skeleton())
        verts = read_rom(rom)[2]
        self.assertEqual({b for _, _, b in verts}, set(rider_mesh.PARTS.values()))
        self.assertTrue(all(p[0] > 0.3 for p, _, b in verts if b == 17))     # the right forearm is at +x

    def test_import_writes_both_sets(self):
        with tempfile.TemporaryDirectory() as folder:
            base, files = Path(folder) / "Male11", Path(folder) / "files"
            base.mkdir()
            (base / "Male11.rom").write_bytes(template())
            bas = bytearray(struct.pack("<8sII", b"BAS 1.02", 0, 31))
            for i in range(31):                                     # a chain: bone i under bone i-1
                bas += struct.pack("<7fI", 0, 0.05, 0, 0, 0, 0, 1, 1 if i < 30 else 0)
            (base / "Male11.bas").write_bytes(bytes(bas))
            rider_mesh.import_model(base, files, "Wizard", "w.obj", box_obj([("a", (0, 0, 0), (0.1, 0.5, 0.1))]))
            self.assertEqual(sorted(p.relative_to(files).as_posix() for p in files.rglob("*") if p.is_file()),
                             ["Characters/GEN/rider_Wizard.bog", "Characters/Wizard/Wizard.rom",
                              "FrontEnd/Characters/Wizard.rom", "FrontEnd/Characters/rider_Wizard.bog"])


class Copy(unittest.TestCase):
    """A rider copy with a skin, a face and a shape of its own, on a made-up game folder."""

    def setUp(self):
        self.dir = tempfile.TemporaryDirectory()
        root = Path(self.dir.name)
        self.saved = (track_editor.DISC, track_editor.MODS, track_editor.MODS_HOME, track_editor.RIDERS_FILE,
                      track_editor.GAME)
        disc, home = root / "ATV", root / "mods"
        track_editor.DISC, track_editor.MODS_HOME, track_editor.MODS = disc, home, home / "files"
        track_editor.RIDERS_FILE = home / "files" / "riders.txt"
        self.files = home / "files"
        track_editor.GAME = root                                   # where the game's user.xml is read from
        (root / "user.xml").write_text('<Root mUseArchive="1"/>', "latin-1")
        skin = models.write_bog(bytes(64 * 64 * 3), 64, 64)
        bas = struct.pack("<8sII", b"BAS 1.02", 0, 31) + b"".join(
            struct.pack("<7fI", 0, 0.05, 0, 0, 0, 0, 1, 1 if i < 30 else 0) for i in range(31))
        for path, data in (("Setup/Riders.xml",
                            b'<Cletus_Jones mAvailable="1" mAvailability="Unlocked" mModelFilename="Male11"/>'),
                           ("Characters/Male11/Male11.rom", template()), ("Characters/Male11/Male11.bas", bas),
                           ("Characters/Male1/MALE1.bas", bas), ("Characters/Male11/male11.bog", skin),
                           ("Setup/Riders.xml", b'<Cletus_Jones mAvailable="1" mModelFilename="Male11" mSkillRating="3" mResidence="WV"><Characteristics mAbility="1"/></Cletus_Jones>'), ("FrontEnd/Characters/Male11.rom", template()),
                           ("FrontEnd/RiderMugs.bog", models.write_bog(bytes(512 * 256 * 3), 512, 256))):
            (disc / path).parent.mkdir(parents=True, exist_ok=True)
            (disc / path).write_bytes(data)

    def tearDown(self):
        track_editor.DISC, track_editor.MODS, track_editor.MODS_HOME, track_editor.RIDERS_FILE, track_editor.GAME = self.saved
        self.dir.cleanup()

    def named(self):
        """The picture name in the copy's race model."""
        return (self.files / "Characters" / "Wizard" / "Wizard.rom").read_bytes()[0x48:0x48 + 64].split(b"\0")[0].decode()

    def skin(self):
        return track_editor.skin_save("Wizard", {"texture": "male11", "width": 64, "height": 64,
                                                 "rgba": base64.b64encode(bytes(64 * 64 * 4)).decode()})

    def shape(self):
        data = base64.b64encode(box_obj([("body", (0, 0, 0), (0.3, 0.5, 0.1))])).decode()
        return track_editor.import_rider_shape("Wizard", {"file": "w.obj", "data": data})

    def test_own_ratings_and_bio(self):
        track_editor.new_rider("Merlin")
        stats = self.files / "rider_stats.txt"
        base = track_editor.list_riders()["copies"][0]
        self.assertFalse(base["ownStats"])
        saved = track_editor.rider_stats_save("Merlin", {"skill": 7, "ability": 5, "from": "Camelot, UK"})
        self.assertEqual((saved["stats"]["skill"], saved["stats"]["from"], saved["ownStats"]), (7, "Camelot, UK", True))
        self.assertIn("Merlin.skill=7\n", stats.read_text("utf-8"))
        for wrong in ({"skill": 8}, {"ability": 0}, {"born": "x" * 41}, {"from": "a\nb"}):
            with self.assertRaises(ValueError):
                track_editor.rider_stats_save("Merlin", wrong)
        with self.assertRaises(ValueError):
            track_editor.rider_stats_save("Cletus_Jones", {"skill": 7})
        track_editor.rider_stats_save("Merlin", {"reset": True})
        self.assertFalse(stats.exists())
        track_editor.rider_stats_save("Merlin", {"skill": 7})
        track_editor.delete_rider_copy("Merlin")
        self.assertFalse(stats.exists())

    def test_new_rider(self):
        track_editor.new_rider("Merlin")
        look = track_editor.list_riders()["copies"][0]
        self.assertEqual((look["new"], look["shape"], look["textures"], look["icon"]), (True, True, [], True))
        self.assertEqual((self.files / "riders.txt").read_text(), "Merlin=Cletus_Jones icon\n")
        rom = self.files / "Characters" / "Merlin" / "Merlin.rom"
        plain = rom.read_bytes()
        track_editor.import_rider_shape("Merlin", {"file": "w.obj", "data": base64.b64encode(
            box_obj([("body", (0, 0, 0), (0.3, 0.5, 0.1))])).decode()})
        self.assertNotEqual(rom.read_bytes(), plain)
        track_editor.reset_rider_shape("Merlin")                      # the plain figure, never the base's look
        self.assertEqual(rom.read_bytes(), plain)
        track_editor.icon_save("Merlin", {"reset": True})
        self.assertTrue(track_editor.list_riders()["copies"][0]["icon"])
        track_editor.delete_rider_copy("Merlin")
        left = [p.relative_to(self.files).as_posix() for p in self.files.rglob("*") if p.is_file()]
        self.assertEqual([p for p in left if p != "user.xml"], [])

    def test_skin_face_and_shape_together(self):
        track_editor.copy_rider("Cletus_Jones", "Wizard")
        track_editor.icon_save("Wizard", {"rgba": base64.b64encode(bytes(64 * 64 * 4)).decode()})
        self.skin()
        own = track_editor.skin_name("Wizard", "male11")
        self.assertEqual(self.named(), own)
        self.shape()
        self.assertEqual(self.named(), "rider_Wizard")
        look = track_editor.list_riders()["copies"][0]
        self.assertEqual((look["shape"], look["textures"], look["icon"]), (True, [], True))
        with self.assertRaises(ValueError):
            self.skin()
        track_editor.reset_rider_shape("Wizard")
        self.assertEqual(self.named(), own)                        # the skin from before is back on
        look = track_editor.list_riders()["copies"][0]
        self.assertEqual((look["shape"], look["textures"][0]["changed"]), (False, True))
        self.skin()                                                # and can be changed again
        self.shape()
        track_editor.delete_rider_copy("Wizard")
        left = [p.relative_to(self.files).as_posix() for p in self.files.rglob("*") if p.is_file()]
        self.assertEqual([p for p in left if p != "user.xml"], [])


@unittest.skipUnless(os.environ.get("QPR2_GAME"), "set QPR2_GAME to measure on the game's rider")
class GameRider(unittest.TestCase):
    def test_nearest_bone_agrees_with_the_game(self):
        # by body part: the trunk's bones (spine and collars) hardly move against each other, so which of them a
        # point follows does not show
        part = dict.fromkeys((0, 1, 2, 3, 13, 21), "trunk")
        part.update({10: "left hand", 11: "left hand", 18: "right hand", 19: "right hand"})
        folder = Path(os.environ["QPR2_GAME"]) / "ATV" / "Characters" / "Male1"
        skeleton_ = rider_mesh.joints(next(folder.glob("*.bas")).read_bytes())
        _, _, verts, _ = read_rom(next(folder.glob("*.rom")).read_bytes())
        right = sum(part.get(rider_mesh.nearest_bone(p, skeleton_), rider_mesh.nearest_bone(p, skeleton_))
                    == part.get(b, b) for p, _, b in verts)
        print("\nnearest bone is in the same body part as the game's on %d of %d vertices" % (right, len(verts)))
        self.assertGreater(right / len(verts), 0.85)


class CurvedSurfaces(unittest.TestCase):
    def test_patch_becomes_textured_triangles(self):
        """A flat square patch: the Studio draws it as triangles whose texture places follow the points."""
        block = [0.0] * 168
        for a in range(4):
            for b in range(4):
                k = a * 4 + b
                block[3 + k], block[19 + k] = a / 3, b / 3                  # x and y; z stays 0
                block[52 + 2 * k], block[53 + 2 * k] = b / 3, a / 3         # u follows y, v follows x
        header = bytearray(0x48)
        struct.pack_into("<I", header, 0x0C, 1)
        data = bytes(header) + b"skin".ljust(140, b"\0")
        mesh = (len(data), (3, 0, 0, -1, -1, 0, 1, 0, 0, -1, -1, -1), None)
        data += struct.pack("<12i", *mesh[1]) + struct.pack("<168f", *block)
        real, romwalk.walk = romwalk.walk, lambda _: ([mesh], None, True)
        try:
            (made,) = track_editor.curved_meshes(data, steps=2)
        finally:
            romwalk.walk = real
        raw = base64.b64decode(made["data"])
        corners = [struct.unpack_from("<5f", raw, i) for i in range(0, len(raw), 20)]
        self.assertEqual((made["tex"], len(corners)), ("skin", 2 * 2 * 6))
        for x, y, z, u, v in corners:
            self.assertAlmostEqual(z, 0)
            self.assertAlmostEqual(u, y, places=5)
            self.assertAlmostEqual(v, x, places=5)


class Export(unittest.TestCase):
    def test_an_export_imports_where_it_was(self):
        """The .obj the Studio writes is the reverse of what meshio reads: same places, same winding, same normals."""
        import meshio
        up = (0.0, 0.0, 1.0)
        face = [(0.0, 0.0, 0.5, 0.1, 0.2, up), (1.0, 0.0, 0.5, 0.9, 0.2, up), (0.0, 1.0, 0.5, 0.1, 0.8, up)]
        pos, nor, uvs, tris = meshio.read_any("a.obj", track_editor.obj_text([("a", "skin", face)], "m.mtl").encode())
        (a, b, c), = tris
        self.assertEqual([tuple(pos[i]) for i in (a, b, c)], [f[:3] for f in face])
        self.assertEqual([tuple(round(x, 5) for x in uvs[i]) for i in (a, b, c)], [(f[3], f[4]) for f in face])
        self.assertEqual(tuple(nor[a]), up)


if __name__ == "__main__":
    unittest.main()
