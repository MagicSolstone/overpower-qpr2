"""Edit the game's tracks and make new ones, in your web browser.

    py -3 tools\\track_editor.py            then open http://127.0.0.1:8137

Moves, resizes, turns, copies and deletes checkpoints, grid slots, respawns,
trick boxes and placed objects, moves and turns the inflatable arches, and
edits the track's settings.

Editing an original track writes to mods\\files\\, which the game reads in place
of the disc files. A custom track is its own folder in mods\\tracks\\, chosen in
the game with the switch on the menus. The disc files are never changed.
Everything in mods\\ is made from game data: keep it out of the repo.
"""
import base64
import gzip
import functools
import hashlib
import io
import json
import math
import os
import re
import shutil
import statistics
import struct
import sys
import tempfile
import zipfile
import zlib
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
from pathlib import Path
from urllib.parse import parse_qs, unquote, urlsplit

import anim
import bodies
import meshio
import roads
import blank_map
import library as lib
import models
import moves
import parts
import rider_maker
import rider_wear
import rider_mesh
import backups
import music_pack
import own_parts
import romwalk
import terrain
import tiled
import track_data
import water
import world_pieces
import track_view
import tires
import vehicles
import wavebank

ROOT = Path(__file__).resolve().parent.parent
GAME = Path(os.environ.get("QPR2_GAME") or ROOT / "recomp" / "game")   # the launcher says where
DISC = GAME / "ATV"                 # loose copy of what the game's archive holds
MODS_HOME = Path(os.environ.get("QPR2_MODS_HOME") or ROOT / "mods")   # the launcher says where
MODS = MODS_HOME / "files"
TRACKS = MODS_HOME / "tracks"
MODELS = MODS_HOME / "models"        # your own shapes
LIBRARY = MODS_HOME / "library"      # your source files (library.py)
PREFABS = MODS_HOME / "prefabs"      # groups of objects kept for any map: one .json each
BACKUPS = backups.beside(TRACKS)      # earlier versions of your maps: map-backups, beside mods
PAGE = Path(__file__).with_name("track_editor.html")
SHELL_SCRIPT = Path(__file__).with_name("shell.js")   # the menu every screen shares
PICK_SCRIPT = Path(__file__).with_name("libpick.js")   # the menu every screen shares
WORKSHOP_SCRIPT = Path(__file__).with_name("workshop.js")
POSING_SCRIPT = Path(__file__).with_name("posing.js")
MOVES_SCRIPT = Path(__file__).with_name("moves.js")
UNDO_SCRIPT = Path(__file__).with_name("undo.js")
ENGINE_SCRIPT = Path(__file__).with_name("engine_sound.js")     # also run by the page's sound thread
ENGINE_PAGE = Path(__file__).with_name("engine.js")
SOUNDS_SCRIPT = Path(__file__).with_name("sounds.js")
RIDERS_SCRIPT = Path(__file__).with_name("riders.js")
LIBRARY_PAGE = Path(__file__).with_name("library.html")
VEHICLE_PAGE = Path(__file__).with_name("vehicle_editor.html")
SCRIPT = Path(__file__).with_name("editor3d.js")
TILED_SCRIPT = Path(__file__).with_name("tiled.js")
ROADS_SCRIPT = Path(__file__).with_name("roads.js")
COURSE_SCRIPT = Path(__file__).with_name("course.js")
MAKER_SCRIPTS = {"/map_maker.js": Path(__file__).with_name("map_maker.js"), "/map_maker_page.js": Path(__file__).with_name("map_maker_page.js")}
WATER_SCRIPT = Path(__file__).with_name("water.js")
LAYERS_SCRIPT = Path(__file__).with_name("layers.js")
LAMPS_SCRIPT = Path(__file__).with_name("lamps.js")
CHALLENGE_SCRIPT = Path(__file__).with_name("challenge.js")
SHAPE_SCRIPT = Path(__file__).with_name("shape.js")
PROFILE_SCRIPT = Path(__file__).with_name("profile.js")
PORT = int(os.environ.get("PORT") or 8137)
SETTINGS = Path("Setup/Tracks.xml")

# mode: the slots the game plays it on, and the tracks a new one may start from
RACE_SLOTS = [f"{place}{n}" for place in ("Dunes", "Forest", "Glacier", "Industrial", "Swamp") for n in (1, 2, 3)]
STADIUMS = ["Stadium1", "Stadium2", "Stadium3", "Stadium4"]
BLANK_BASE = "Dunes1"       # whose settings and textures a blank map starts with
MODES = {
    "race": {"slots": RACE_SLOTS, "from": RACE_SLOTS},
    "freestyle": {"slots": ["Stadium1"], "from": STADIUMS + RACE_SLOTS},
    "challenge": {"slots": ["Stadium2"], "from": STADIUMS},
}


def track_names():
    return sorted(p.stem for p in DISC.glob("Levels/*/World/*.row"))


def custom_tracks():
    found = []
    for path in sorted(TRACKS.glob("*/track.json")):
        info = json.loads(path.read_text("utf-8"))
        found.append({"key": "@" + path.parent.name, **info})
    return found


def row_path(track):
    return Path("Levels") / track / "World" / f"{track}.row"


def bin_path(track):
    return Path("Levels") / track / "World" / f"{track}BIN.xml"


def xml_path(track):
    return Path("Levels") / track / "World" / f"{track}.xml"


def kdt_path(track):
    return Path("Levels") / track / "Kdt" / f"{track}.kdt"


def aid_path(track):
    return Path("Levels") / track / "World" / f"{track}.aid"


class Target:
    """What is being edited: an original track, or a custom one ("@folder")."""

    def __init__(self, key):
        if key.startswith("@"):
            custom = next((t for t in custom_tracks() if t["key"] == key), None)
            if not custom:
                raise ValueError(f"no custom track {key}")
            self.custom = custom
            self.base = custom["base"]
            self.folder = TRACKS / key[1:] / "files"
            self.layers = [self.folder, MODS, DISC]
            self.slots = MODES[custom["mode"]]["slots"]
        else:
            if key not in track_names():
                raise ValueError(f"no track {key}")
            self.custom = None
            self.base = key
            self.folder = MODS
            self.layers = [MODS, DISC]
            self.slots = [key]

    def find(self, relative):
        """The copy of a file this track uses."""
        return next((layer / relative for layer in self.layers if (layer / relative).exists()),
                    DISC / relative)

    def write(self, relative, data):
        (self.folder / relative).parent.mkdir(parents=True, exist_ok=True)
        (self.folder / relative).write_bytes(data)

    def edited(self):
        return any((self.folder / path(self.base)).exists() for path in (row_path, aid_path))


def environment(track):
    return track.rstrip("0123456789")


@functools.lru_cache(maxsize=1)
def game_sizes():
    """{"name.clm": [x, y, z]}: the size the game's own tracks usually give each object. The models are built at
    very different scales (a palm is placed about 80 times its file's size, a fence about a thirtieth)."""
    seen = {}
    for name in track_names():
        for o in track_data.objects((DISC / row_path(name)).read_bytes()):
            seen.setdefault(o["name"].lower(), []).append(o["size"])
    return {name: [round(statistics.median(s[i] for s in sizes), 4) for i in range(3)] for name, sizes in seen.items()}


def placed_size(name, low, high):
    """The size to place a disc object at: what the game uses, or for one no track places, its own size unless
    that would make it a speck or a giant."""
    if name.lower() + ".clm" in game_sizes():
        return game_sizes()[name.lower() + ".clm"]
    longest = max(h - l for l, h in zip(low, high))
    factor = 3 / longest if 0 < longest < 0.5 else 10 / longest if longest > 60 else 1
    return [round(factor, 4)] * 3


def library():
    """Every object that can be put on a map: the disc's, then your own."""
    found = []
    for key, entry in models.disc_models(DISC).items():
        groups = sorted(entry["envs"])
        source = entry["envs"][groups[0]]
        low, high = models.bounds(source.read_bytes())
        others = [p for path in entry["envs"].values() for p in models.companions(path)]
        beside = {p.suffix.lower() for p in others}
        inks = [models.ink_triangles(p) for p in others if p.suffix.lower() == ".ink"]
        found.append({"name": entry["name"], "label": entry["name"], "groups": groups,
                      "size": placed_size(entry["name"], low, high), "low": low, "high": high, "solid": bool(beside & {".ink", ".hsc"}),
                      # triangles of its solid shape, and of the one it gets if a map makes it solid
                      "triangles": max(inks, default=0),
                      "made": 0 if beside & {".ink", ".hsc"} else models.most_solid(source.read_bytes())})
    for entry in models.custom_models(MODELS).values():
        low, high = models.bounds(entry["rom"].read_bytes())
        ink = entry["rom"].with_suffix(".ink")
        found.append({"name": entry["name"], "label": entry["label"], "groups": ["My shapes"],
                      "triangles": models.ink_triangles(ink) if ink.is_file() else 0, "made": 0,
                      "low": low, "high": high, "solid": entry["about"].get("solid", True),
                      "about": entry["about"]})
    return found


def prefab_stem(name):
    name = " ".join(str(name).split())
    if not re.fullmatch(r"[A-Za-z0-9 '!&.,()\-]{1,40}", name):
        raise ValueError("name: 1 to 40 letters, digits, spaces and ' ! & . , ( ) -")
    return name


def list_prefabs():
    found = []
    for path in sorted(PREFABS.glob("*.json")) if PREFABS.is_dir() else []:
        try:
            found.append(json.loads(path.read_text("utf-8")))
        except ValueError:
            pass
    return found


def save_prefab(name, items):
    """items: [{name 'Tree.clm', offset [x,y,z], size [3], rotation [9]}]"""
    name = prefab_stem(name)
    clean = []
    for item in list(items)[:200]:
        model = str(item["name"])
        if item.get("lamp"):
            clean.append({"name": "Lamp", "offset": [float(v) for v in item["offset"]][:3], "lamp": clean_lamp(item["lamp"])})
            continue
        if not re.fullmatch(r"[\w .\-]{1,40}\.clm", model):
            raise ValueError(f"object not usable: {model}")
        clean.append({"name": model, "offset": [float(v) for v in item["offset"]][:3],
                      "size": [float(v) for v in item["size"]][:3],
                      "rotation": [float(v) for v in item["rotation"]][:9]})
    if not clean:
        raise ValueError("nothing to keep")
    PREFABS.mkdir(parents=True, exist_ok=True)
    (PREFABS / (name + ".json")).write_text(json.dumps({"name": name, "items": clean}, indent=1), "utf-8")
    return name


def delete_prefab(name):
    path = PREFABS / (prefab_stem(name) + ".json")
    if path.is_file():
        path.unlink()


def model_file(name):
    own = models.custom_models(MODELS).get(name.lower())
    if own:
        return own["rom"]
    entry = models.disc_models(DISC).get(name.lower())
    if not entry:
        raise ValueError(f"no model {name}")
    return entry["envs"][sorted(entry["envs"])[0]]


def decode_texture(data):
    """The largest picture of a .bog: (width, height, RGBA). Most hold a DDS
    (DXT1, 3 or 5); some are plain BGRA pixels straight after the header."""
    dds = data[40:]
    if dds[:4] != b"DDS ":
        width, height = struct.unpack_from("<2I", data, 16)
        if 0 < width * height <= 2048 * 2048 and len(data) == 40 + 1024 + width * height:
            palette, index = data[40:1064], data[1064:]       # 256 colours, then a byte a pixel
            def place(x, y):                # the console stores pixels in a Z-curve
                n, bit, mask = 0, 1, 1
                while mask < width or mask < height:
                    if mask < width:
                        n |= bit if x & mask else 0
                        bit <<= 1
                    if mask < height:
                        n |= bit if y & mask else 0
                        bit <<= 1
                    mask <<= 1
                return n
            out = bytearray(width * height * 4)
            for y in range(height):
                for x in range(width):
                    at, to = index[place(x, y)] * 4, (y * width + x) * 4
                    out[to:to + 4] = bytes((palette[at + 2], palette[at + 1], palette[at], palette[at + 3]))
            return width, height, bytes(out)
        bits, width, height = struct.unpack_from("<3I", data, 12)
        size = width * height * 4
        if bits != 32 or not 0 < size <= len(dds) or width > 2048 or height > 2048:
            raise ValueError("cannot show this texture")
        pixels = bytearray(dds[:size])
        pixels[0::4], pixels[2::4] = dds[2:size:4], dds[0:size:4]
        return width, height, bytes(pixels)
    height, width = struct.unpack_from("<II", dds, 12)
    kind = dds[84:88]
    if kind not in (b"DXT1", b"DXT3", b"DXT5") or width > 2048 or height > 2048:
        raise ValueError("cannot show this texture")
    size, skip = (8, 0) if kind == b"DXT1" else (16, 8)
    out, at = bytearray(width * height * 4), 128
    for y in range(0, height, 4):
        for x in range(0, width, 4):
            alpha = [255] * 16
            if kind == b"DXT3":
                bits = int.from_bytes(dds[at:at + 8], "little")
                alpha = [(bits >> (4 * i) & 15) * 17 for i in range(16)]
            elif kind == b"DXT5":
                a, b = dds[at], dds[at + 1]
                steps = [a, b] + ([((7 - i) * a + i * b) // 7 for i in range(1, 7)] if a > b else
                                  [((5 - i) * a + i * b) // 5 for i in range(1, 5)] + [0, 255])
                bits = int.from_bytes(dds[at + 2:at + 8], "little")
                alpha = [steps[bits >> (3 * i) & 7] for i in range(16)]
            first, second, bits = struct.unpack_from("<HHI", dds, at + skip)
            at += size
            a, b = ([(c >> 11) * 255 // 31, (c >> 5 & 63) * 255 // 63, (c & 31) * 255 // 31]
                    for c in (first, second))
            holes = False
            if first > second or skip:
                mixed = [[(2 * a[k] + b[k]) // 3 for k in range(3)], [(a[k] + 2 * b[k]) // 3 for k in range(3)]]
            else:
                mixed, holes = [[(a[k] + b[k]) // 2 for k in range(3)], [0, 0, 0]], True
            colours = [a, b] + mixed
            for j in range(min(4, height - y)):
                for i in range(min(4, width - x)):
                    to = ((y + j) * width + x + i) * 4
                    index = bits >> (2 * (4 * j + i)) & 3
                    out[to:to + 3] = bytes(colours[index])
                    out[to + 3] = 0 if holes and index == 3 else alpha[4 * j + i]
    return width, height, bytes(out)


def png(width, height, rgba):
    def piece(tag, data):
        return struct.pack(">I", len(data)) + tag + data + struct.pack(">I", zlib.crc32(tag + data))
    rows = b"".join(b"\0" + rgba[y * width * 4:(y + 1) * width * 4] for y in range(height))
    return (b"\x89PNG\r\n\x1a\n" + piece(b"IHDR", struct.pack(">IIBBBBB", width, height, 8, 6, 0, 0, 0))
            + piece(b"IDAT", zlib.compress(rows, 3)) + piece(b"IEND", b""))


def find_texture(env, name, key=None):
    """A texture file by name, looked for where the game would, then anywhere."""
    if not re.fullmatch(r"[A-Za-z0-9_ \-\.]{1,60}", name) or not re.fullmatch(r"[A-Za-z0-9_]{1,20}", env):
        raise ValueError("no such texture")
    if env == "sky":                # the sky domes keep their pictures in SkyDomes
        for path in (DISC / "SkyDomes").glob("*.bog"):
            if path.stem.lower() == name.lower():
                return path
        raise ValueError(f"no sky picture {name}")
    places = [MODELS.glob(f"*/{name}.bog")]
    if key:
        places.append(iter([Target(key).folder / "Levels" / env / "Textures" / f"{name}.bog"]))
    places.append(iter([DISC / "Levels" / e / "Textures" / f"{name}.bog" for e in (env, "Generic")]))
    places.append(DISC.glob(f"Levels/*/Textures/{name}.bog"))
    for found in places:
        for path in found:
            if path.is_file():
                return path
    raise ValueError(f"no texture {name}")


def mesh_groups(parts, names):
    """Model or world parts as {texture name: [x, y, z, u, v, ...]}."""
    groups = {}
    for number, tris, verts in parts:
        name = names[number] if 0 <= number < len(names) else ""
        if name.lower().endswith(("_shad", "_shadow")):
            continue                # baked shadows, which only the game can lay on
        out = groups.setdefault(name, [])
        for t in tris:
            if max(t) < len(verts):
                for i in t:
                    p, uv = verts[i]
                    # a few vertices on the disc hold "not a number" picture coordinates
                    out.extend(round(v, 4) if math.isfinite(v) else 0.0 for v in (*p, *uv))
    return groups


def model_mesh(name):
    data = model_file(name).read_bytes()
    low, high = models.bounds(data)
    groups = mesh_groups(models.read_parts(data), models.texture_names(data))
    if re.fullmatch(r"oildrum(_rust)?", name, re.I) and not any(groups.values()):
        groups = {models.texture_names(data)[0]: barrel(low, high)}       # packed in a way of its own: a plain one stands in
    return {"low": low, "high": high, "groups": groups}


def barrel(low, high, sides=14):
    """Corners [x, y, z, u, v, ...] of a barrel that fills the space from low to high."""
    out, middle, half = [], [(a + b) / 2 for a, b in zip(low, high)], [min(high[i] - low[i] for i in (0, 2)) / 2] * 2
    ring = [(middle[0] + half[0] * math.cos(a), middle[2] + half[1] * math.sin(a)) for a in (2 * math.pi * i / sides for i in range(sides + 1))]
    for i, (a, b) in enumerate(zip(ring, ring[1:])):
        u, v = i / sides, (i + 1) / sides
        for (x, z), y, across, up in ((a, low[1], u, 1), (a, high[1], u, 0), (b, high[1], v, 0), (a, low[1], u, 1), (b, high[1], v, 0), (b, low[1], v, 1)):
            out += [round(x, 4), round(y, 4), round(z, 4), round(across, 4), up]
        for (x, z) in ((middle[0], middle[2]), b, a):
            out += [round(x, 4), round(high[1], 4), round(z, 4), .5, .1]
    return out


def sky_mesh(name):
    """A sky dome (SkyDomes/<name>.rom) as {texture name: [x, y, z, u, v, ...]}."""
    stem = re.sub(r"^.*[\\/]", "", name)
    stem = re.sub(r"\.rom$", "", stem, flags=re.I)
    for path in (DISC / "SkyDomes").glob("*.rom"):
        if path.stem.lower() == stem.lower():
            data = path.read_bytes()
            return {"groups": mesh_groups(models.read_parts(data), models.texture_names(data))}
    raise ValueError(f"no sky {name}")


def world_mesh(key):
    """The track's visible scenery (without the placed objects)."""
    target = Target(key)
    if load_terrain(target):
        return {"groups": {}}
    row = target.find(row_path(target.base)).read_bytes()
    parts = []
    for chunk in track_data.chunks(row):
        verts = [(track_data.point(row, at), struct.unpack_from("<2f", row, at + 24)) for at in chunk["points"]]
        indices = chunk["indices"]
        parts.append((chunk["material"], [indices[i:i + 3] for i in range(0, len(indices), 3)], verts))
    for patch in track_data.patches(row):
        verts, tris = track_data.patch_mesh(row, patch["at"])
        parts.append((patch["material"], tris, verts))
    return {"groups": mesh_groups(parts, track_data.materials(row))}


def game_textures():
    return {f"{p.parent.parent.name}/{p.stem}": p for p in sorted(DISC.glob("Levels/*/Textures/*.bog"))}


def texture_bytes(choice):
    """choice: {"colour": "#rrggbb"}, {"game": "Env/name"} or
    {"image": base64 RGB, "width": n, "height": n}."""
    if "game" in choice:
        return game_textures()[choice["game"]].read_bytes()
    if "image" in choice:
        return models.write_bog(base64.b64decode(choice["image"]), int(choice["width"]), int(choice["height"]))
    colour = str(choice.get("colour", "#b08050")).lstrip("#")
    return models.flat_texture([int(colour[i:i + 2], 16) for i in (0, 2, 4)])


def new_model(wanted):
    """A shape of your own: a ready-made one, or from an .obj file."""
    label = " ".join(str(wanted["name"]).split())
    tile = max(0.25, min(64.0, float(wanted.get("tile") or 2)))
    if wanted.get("obj"):
        verts = models.read_obj(wanted["obj"], float(wanted.get("scale") or 1))
        about = {"shape": "obj"}
    else:
        kind = wanted.get("shape", "ramp")
        sides = [float(wanted.get(k) or d) for k, d in (("width", 4), ("length", 6), ("height", 1.5))]
        faces = models.shape(kind, *sides)
        verts = models.mesh_from_faces(faces, tile)
        about = {"shape": kind, "width": sides[0], "length": sides[1], "height": sides[2]}
    solid, texture = wanted.get("solid", True), None
    if not wanted.get("obj") and kind in models.PLANTS:
        # trunks are solid, leaves are not; the picture is bark on one half and leaves on the other
        texture = models.plant_texture(wanted.get("bark") or "#6b4a2b", wanted.get("leaf") or "#3f7a2e")
        solid = sum(len(f) - 2 for f in faces if isinstance(f, models._Bark)) if solid else False
    stem = models.make(DISC, MODELS, label, verts, texture or texture_bytes(wanted.get("texture") or {}),
                       solid, about)
    if wanted.get("obj"):                         # keep the file itself, to use again (a picture's name is left alone)
        old = lib.items(LIBRARY).get(label.lower())
        if not old or old["kind"] == "model":
            lib.add(LIBRARY, label, label + ".obj", wanted["obj"].encode("utf-8"), replace=True)
            link_shape(label)
    refresh_maps(stem)
    return stem


def refresh_maps(stem):
    """Give every map that holds a shape the shape's files as they are now."""
    for key in all_maps():
        supply_track(Target(key), only=stem)


def all_maps():
    return track_names() + [t["key"] for t in custom_tracks()]


def maps_using(stem):
    """The maps (as their names) that have a shape placed on them."""
    found = []
    for key in all_maps():
        target = Target(key)
        path = target.folder / row_path(target.base)
        if path.exists() and any(o["name"].lower() == stem.lower() + ".clm"
                                 for o in track_data.objects(path.read_bytes())):
            found.append(target.custom["name"] if target.custom else key)
    return found


def link_shape(label, linked=True):
    """Note in a shape whether the library holds the file it was made from."""
    path = MODELS / label / "model.json"
    about = json.loads(path.read_text("utf-8"))
    about.pop("library", None)
    if linked:
        about["library"] = label
    path.write_text(json.dumps(about, indent=1), "utf-8")


def use_label(use):
    kind = use["type"]
    if kind == "wheel":
        which = [w for w in (use.get("surface"), use.get("axle")) if w and w != "all"]
        return "the wheels (every vehicle%s)" % "".join(", " + w for w in which)
    if "vehicle" in use:
        return f"{use['vehicle']}: " + (use["part"] if kind == "part" else "paint")
    return f"{use['rider']}: " + {"shape": "shape", "face": "face", "skin": f"skin {use.get('texture', '')}"}[kind]


# what a record keeps of each kind of use (the pixels are made again from the file)
USE_FIELDS = {"part": ("vehicle", "part", "scale"), "wheel": ("scale", "surface", "axle"), "paint": ("vehicle", "width", "height"),
              "skin": ("rider", "texture", "width", "height"), "face": ("rider",),
              "shape": ("rider", "keep", "turn", "height", "picture")}


def library_apply(wanted):
    """Put a library item on a vehicle or a rider, and note where it went. A picture arrives as "rgba" from the
    browser, which can read .jpg and resize; a model is read here."""
    item = lib.get(LIBRARY, wanted["name"])
    use = dict(wanted["use"])
    kind = use.get("type")
    if kind not in USE_FIELDS:
        raise ValueError("no such place for a library item")
    if item["kind"] != ("model" if kind in ("part", "wheel", "shape") else "picture"):
        raise ValueError(f"{item['name']} is a {item['kind']}, which does not go there")
    use = {"type": kind, **{k: use[k] for k in USE_FIELDS[kind] if use.get(k) is not None}}
    data = item["path"].read_bytes() if item["kind"] == "model" else None
    scale = float(use.get("scale") or 1)
    pixels = {k: wanted.get(k) for k in ("rgba", "width", "height")}
    report = {}
    if kind == "part":
        report = import_mesh(use["vehicle"], use["part"], item["file"], data, scale, [0, 0, 0])
        slot = f"car/{use['vehicle']}/part/{use['part']}"
    elif kind == "wheel":
        surface, axle = use.get("surface") or "all", use.get("axle") or "all"
        report = import_wheel({"file": item["file"], "data": base64.b64encode(data).decode(), "scale": scale,
                               "surface": surface, "axle": axle})
        slot = f"wheel/{surface}/{axle}"
    elif kind == "paint":
        paint_save(use["vehicle"], pixels)
        slot = f"car/{use['vehicle']}/paint"
    elif kind == "skin":
        skin_save(use["rider"], dict(pixels, texture=use["texture"]))
        slot = f"rider/{use['rider']}/skin/{use['texture']}"
    elif kind == "face":
        icon_save(use["rider"], pixels)
        slot = f"rider/{use['rider']}/face"
    else:
        picture = None
        if use.get("picture"):
            use["picture"] = lib.get(LIBRARY, use["picture"])["name"]
            picture = wanted.get("picture")
        report = import_rider_shape(use["rider"], {
            "file": item["file"], "data": base64.b64encode(data).decode(), "picture": picture,
            "height": use.get("height"), "keep": use.get("keep"), "turn": use.get("turn")})
        slot = f"rider/{use['rider']}/shape"
    found = lib.uses(LIBRARY)
    found[slot] = dict(use, item=item["name"])
    lib.write_uses(LIBRARY, found)
    return report


def music_holding(data):
    """Where the soundtrack holds exactly this song: [(kind, key, label)]. Found by comparing the files, so there is
    no record to fall out of date."""
    def same(name, ext):
        path = music_file(name, ext)
        return bool(path) and os.path.getsize(path) == len(data) and Path(path).read_bytes() == data
    found = [("slot", i + 1, "Music: slot %d" % (i + 1)) for i, s in enumerate(read_music()) if s and same(s[2], s[3])]
    found += [("extra", s[2], "Music: extra song %s" % s[1]) for s in read_extras() if same(s[2], s[3])]
    found += [("place", k, "Music: " + PLACE_LABELS[k]) for k, v in read_places().items() if same(*v)]
    return found


def library_add(name, filename, data, replace=False):
    """Import a file. A replaced song goes into the soundtrack again wherever the old one was."""
    old = lib.items(LIBRARY).get(lib.clean_name(name).lower())
    held = music_holding(old["path"].read_bytes()) if replace and old and old["kind"] == "song" else []
    name = lib.add(LIBRARY, name, filename, data, replace)
    for kind, key, _ in held:
        item = lib.get(LIBRARY, name)
        file_name = name + item["path"].suffix
        if kind == "place":
            set_music_place(key, file_name, data)
        elif kind == "slot":
            song = read_music()[key - 1]
            set_music_song(key, song[0], song[1], file_name, data)
        else:                                       # an extra song is known by its file: swap it for a new one
            song = next(s for s in read_extras() if s[2] == key)
            remove_music_extra(key)
            set_music_extra(None, song[0], song[1], file_name, data)
    return {"name": name, "music": [label for _, _, label in held]}


def music_from_library(wanted):
    """A request naming a library song, filled out as if the file had been sent."""
    item = lib.get(LIBRARY, wanted["library"])
    if item["kind"] != "song":
        raise ValueError(f"{item['name']} is not a song")
    return dict(wanted, file=item["name"] + item["path"].suffix, data=item["path"].read_bytes(),
                artist=wanted.get("artist") or item["artist"], title=wanted.get("title") or item["title"])


def xbox_adpcm_wav(data, seconds):
    """The start of one of the game's songs (Xbox ADPCM) as a plain 16-bit WAV a browser can play."""
    channels, rate = struct.unpack_from("<HI", data, 22)
    if data[:4] != b"RIFF" or struct.unpack_from("<H", data, 20)[0] != 0x69 or channels not in (1, 2):
        raise ValueError("this song is in a form the Studio cannot play")
    at = data.index(b"data", 12) + 8
    block = 36 * channels
    blocks = min((len(data) - at) // block, seconds * rate // 64)
    return wavebank.wav(wavebank.decode(data[at:], channels, blocks), channels, rate)


@functools.lru_cache(maxsize=4)
def original_preview(kind, key):
    """The first seconds of the game's own song for a slot (its number) or a place."""
    if kind == "slot":
        songs = original_music()
        name = songs[music_slot(key)]["file"] + ".wav"
    else:
        name = music_pack.PLACES[music_place(key)]
    return xbox_adpcm_wav(DISC.parent.joinpath(*name.split("\\")).read_bytes(), PREVIEW_SECONDS)


def music_play(which):
    """(bytes, type) to play: file/<name> one of your songs, slot/<n> or place/<key> the game's own."""
    kind, _, key = which.partition("/")
    if kind in ("slot", "place"):
        return original_preview(kind, key), AUDIO_KINDS[".wav"]
    for name, ext in music_users(read_music(), read_places(), read_extras()):
        path = music_file(name, ext) if name == key else None
        if path:
            return Path(path).read_bytes(), AUDIO_KINDS[os.path.splitext(path)[1].lower()]
    raise ValueError("there is no such song")


def library_names():
    return [{"name": i["name"], "kind": i["kind"]} for i in sorted(lib.items(LIBRARY).values(),
                                                                   key=lambda i: i["name"].lower())]


def library_list():
    """The library's items, then the shapes whose file it does not hold ("built in")."""
    shapes = {e["label"].lower(): e for e in models.custom_models(MODELS).values()}
    placed = {name: maps_using(e["name"]) for name, e in shapes.items()}
    found, used = [], lib.uses(LIBRARY).values()
    for key, item in lib.items(LIBRARY).items():
        shape = shapes.get(key)
        ours = bool(shape and shape["about"].get("library"))
        found.append({"name": item["name"], "kind": item["kind"], "file": item["file"], "added": item.get("added"),
                      "builtin": False, "onMaps": ours, "maps": placed[key] if ours else [],
                      "settings": {k: shape["about"].get(k) for k in ("scale", "surface", "solid")} if ours else {},
                      "artist": item.get("artist"), "title": item.get("title"),
                      "music": [label for _, _, label in music_holding(item["path"].read_bytes())]
                               if item["kind"] == "song" else [],
                      "uses": [dict(u, label=use_label(u)) for u in used
                               if key in (u["item"].lower(), str(u.get("picture", "")).lower())],
                      "shapes": sorted(e["label"] for e in shapes.values()
                                       if str(e["about"].get("picture", "")).lower() == key)})
        if ours:
            del shapes[key]
    for key, shape in shapes.items():
        found.append({"name": shape["label"], "kind": "model", "builtin": True, "onMaps": True, "maps": placed[key],
                      "shapes": [], "uses": [], "music": []})
    return sorted(found, key=lambda i: i["name"].lower())


def library_preview(name):
    item = lib.items(LIBRARY).get(name.lower())
    if item:
        if item["kind"] != "model":
            raise ValueError("only models have a shape to draw")
        positions, _, _, triangles, _ = lib.read_model(item["file"], item["path"].read_bytes())
        return lib.preview([[positions[i] for i in t] for t in triangles])
    shape = next((e for e in models.custom_models(MODELS).values() if e["label"].lower() == name.lower()), None)
    if not shape:
        raise ValueError(f"the library has no {name}")
    triangles = [[verts[i][0] for i in t] for _, tris, verts in models.read_parts(shape["rom"].read_bytes())
                 for t in tris if max(t) < len(verts)]
    return lib.preview(triangles)


def library_use(wanted):
    """Make (or remake) the map shape of a library model. surface: {"own": true} for the model's own picture or
    colours, {"picture": name, "image": base64 RGB, "width", "height"} for a library picture, or {"colour": "#..."}."""
    item = lib.get(LIBRARY, wanted["name"])
    if item["kind"] != "model":
        raise ValueError("only a model can be put on a map")
    name = item["name"]
    shape = next((e for e in models.custom_models(MODELS).values() if e["label"].lower() == name.lower()), None)
    if shape and not shape["about"].get("library"):
        raise ValueError(f"there is already a shape called {shape['label']} on Maps: delete it or rename this item")
    scale = max(0.01, min(100.0, float(wanted.get("scale") or 1)))
    verts, own = lib.shape_parts(item["file"], item["path"].read_bytes(), scale)
    surface, about = wanted.get("surface") or {}, {"shape": "library", "scale": scale}
    if surface.get("picture"):
        about["picture"] = lib.get(LIBRARY, surface["picture"])["name"]
    if surface.get("own") and own:
        texture = models.write_bog(own[2], own[0], own[1])
    else:
        texture = texture_bytes(surface)
    # remember the choices, so the screen shows them and an update does not quietly undo them
    about["surface"] = ("p:" + about["picture"] if "picture" in about else
                        "g:" + surface["game"] if "game" in surface else "own")
    stem = models.make(DISC, MODELS, name, verts, texture, bool(wanted.get("solid", True)), about)
    link_shape(name)
    refresh_maps(stem)
    return stem


def library_delete(name):
    """Take an item out. A shape that is placed on a map stays, built in; one that is not placed goes too."""
    item = lib.items(LIBRARY).get(name.lower())
    if not item:
        shape = next((e for e in models.custom_models(MODELS).values() if e["label"].lower() == name.lower()), None)
        if not shape:
            raise ValueError(f"the library has no {name}")
        delete_model(shape["name"])               # refuses while it is placed
        return {"deleted": True, "kept": []}
    shape = next((e for e in models.custom_models(MODELS).values()
                  if e["label"].lower() == name.lower() and e["about"].get("library")), None)
    maps = maps_using(shape["name"]) if shape else []
    lib.remove(LIBRARY, name)          # what was built from it stays where it is
    lib.write_uses(LIBRARY, {k: v for k, v in lib.uses(LIBRARY).items() if v["item"].lower() != name.lower()})
    if shape and maps:
        link_shape(shape["label"], linked=False)
    elif shape:
        shutil.rmtree(shape["folder"])
    return {"deleted": True, "kept": maps}


def copy_for_test(key, grid, home):
    """A copy of a map that starts somewhere else, for one ride: {at, position, rotation} for each start position.
    Its files are the map's own (linked, not copied, where the disk can), except the one that is changed. Its
    records stay in the copy too. The launcher clears old copies away."""
    target = Target(key)
    path = row_path(target.base)
    data = bytearray(target.find(path).read_bytes())
    starts = {b["at"]: b for b in track_data.boxes(bytes(data)) if track_data.kind(b["name"]) == "grid"}
    if not grid:
        raise ValueError("this map has no start positions")
    for spot in grid:
        if int(spot["at"]) not in starts:
            raise ValueError("no start position at %s: save the map and try again" % spot["at"])
        track_data.write_box(data, dict(starts[int(spot["at"])], position=[float(v) for v in spot["position"]][:3],
                                        rotation=[float(v) for v in spot["rotation"]][:9]))

    def link(source, to):
        try:
            os.link(source, to)
        except OSError:
            shutil.copyfile(source, to)

    home.mkdir(parents=True, exist_ok=True)
    tracks = Path(tempfile.mkdtemp(prefix="ride-", dir=home)) / "tracks"
    copy = tracks / key[1:]
    shutil.copytree(TRACKS / key[1:], copy, copy_function=link)
    changed = copy / "files" / path
    changed.unlink(missing_ok=True)         # it is the map's own file until it is replaced
    changed.parent.mkdir(parents=True, exist_ok=True)
    changed.write_bytes(data)
    return tracks


def leave_request(wanted):
    """Ask the launcher (which started this editor) to start the game this way."""
    where = os.environ.get("QPR2_PLAY_REQUEST")
    if not where:
        raise ValueError("open the Studio from the launcher to try things in the game")
    Path(where).parent.mkdir(parents=True, exist_ok=True)
    note = Path(where + ".new")             # the launcher may look at any moment
    note.write_text(json.dumps(wanted), "utf-8")
    note.replace(where)
    return {"asked": True}


def request_drive(name, show=None):
    """Try it in the game: a race with this vehicle (src/render/quick_start.c). show: one of your animations, which
    the riders then keep doing (src/decomp/moves_ext.c): "wheelie", "trick:Superman"."""
    vehicle_path(name)                      # checks the name
    if show and show not in moves.RIDING and show.partition(":")[0::2] not in [("trick", t) for t in moves.TRICKS]:
        raise ValueError("no such animation")
    return leave_request({"vehicle": name, "show": show} if show else {"vehicle": name})


def request_ride(name):
    """The same for a rider of yours."""
    if name not in read_rider_copies():
        raise ValueError("only riders you added can be tried here")
    return leave_request({"rider": name})


def request_play(key, grid=None):
    """Test in game: ask the launcher (which started this editor) to start the game
    with this track chosen; with `grid`, a copy of it that starts there."""
    where = os.environ.get("QPR2_PLAY_REQUEST")
    if not where:
        raise ValueError("open the editor from the launcher's MAP EDITOR button to test in the game")
    if not key.startswith("@") or not (TRACKS / key[1:] / "track.json").is_file():
        raise ValueError("only your own tracks can be tried in the game")
    Path(where).parent.mkdir(parents=True, exist_ok=True)
    wanted = {"track": key}
    if grid is not None:
        wanted["tracks"] = str(copy_for_test(key, grid, Path(where).parent / "test-rides"))
    return leave_request(wanted)


# ---- vehicles: physics in Cars\\<Name>\\<Name>.params ---------------------------------
CARS = DISC / "Cars"
EXTRA_FILE = MODS / "vehicles.txt"      # "Name=Base [unlock=Other]" lines: the copies the game adds (src/decomp/vehicles_ext.c)


def read_extra_lines():
    """{copy: (the game's vehicle it was made from, the vehicle that must be unlocked first or "")}"""
    out = {}
    if EXTRA_FILE.is_file():
        for line in EXTRA_FILE.read_text("utf-8").splitlines():
            name, _, rest = line.partition("=")
            words = rest.split()
            if name.strip() and words:
                needs = [w[7:] for w in words[1:] if w.startswith("unlock=")]
                out[name.strip()] = (words[0], needs[0] if needs else "")
    return out


def read_extra():
    """{copy: the game's vehicle it was made from}"""
    return {k: v[0] for k, v in read_extra_lines().items()}


def write_extra(lines):
    """Write the copies list back ({copy: (base, unlock)}); no copies, no file.
    A copy's own menu name (Menu card page) goes last on its line: the game reads it there."""
    if lines:
        cards = read_cards()
        titles = {k: cards.get(k, {}).get("name") for k in lines}
        EXTRA_FILE.write_text("".join("%s=%s%s%s\n" % (k, b, " unlock=" + u if u else "",
                                                       " title=" + titles[k] if titles[k] else "")
                                      for k, (b, u) in lines.items()), "utf-8")
    else:
        EXTRA_FILE.unlink(missing_ok=True)


def all_vehicles():
    return vehicles.vehicles(CARS) + sorted(read_extra())


def origin(name):
    """The game's own vehicle whose files are this one's 'original'."""
    return read_extra().get(name, name)


def disc(name, filename):
    """A file of the game's own for this vehicle (a copy's is its base's, renamed back)."""
    base = origin(name)
    if base != name and filename.startswith(name):
        filename = base + filename[len(name):]
    return CARS / base / filename


def vehicle_path(name):
    if name not in all_vehicles():
        raise ValueError("no such vehicle")
    return MODS / "Cars" / name / (name + ".params")


def vehicle_files(name):
    """(the game's text, the text in use: yours if you changed it)."""
    original = (disc(name, name + ".params")).read_text("latin-1")
    mine = vehicle_path(name)
    return original, (mine.read_text("latin-1") if mine.is_file() else original)


def vehicle_changed(name):
    mine = vehicle_path(name)
    return mine.is_file() and mine.read_text("latin-1") != disc(name, name + ".params").read_text("latin-1")


def list_vehicles():
    extra = read_extra()
    return [{"name": n, "changed": vehicle_changed(n), "base": extra.get(n, "")} for n in all_vehicles()]


def load_vehicle(name):
    original, current = vehicle_files(name)
    generic = (CARS / "Generic" / "Generic.params").read_text("latin-1")
    now = vehicles.merged(generic, current)
    base = {i["id"]: i["values"] for i in vehicles.merged(generic, original)}
    for item in now:
        item["original"] = base.get(item["id"], item["values"])
    return {"name": name, "items": now, "changed": vehicle_path(name).is_file()}


def save_vehicle(name, sent):
    generic = (CARS / "Generic" / "Generic.params").read_text("latin-1")
    _, current = vehicle_files(name)
    items = vehicles.merged(generic, current)
    byid = {i["id"]: i for i in items}
    for entry in sent:
        item = byid.get(entry["id"])
        if not item:
            raise ValueError(f"no setting {entry['id']}")
        values = entry["values"]
        if item["curve"]:
            if not all(isinstance(r, list) and len(r) == len(item["default"][0]) for r in values) or not values:
                raise ValueError(f"{item['key']} needs rows of {len(item['default'][0])} numbers")
            values = [[float(v) for v in r] for r in values]
        else:
            values = [v if isinstance(v, str) else float(v) for v in values]
            if len(values) != len(item["default"]):
                raise ValueError(f"{item['key']} needs {len(item['default'])} numbers")
        item["values"] = values
    path = vehicle_path(name)
    path.parent.mkdir(parents=True, exist_ok=True)
    text = vehicles.write(name, items)
    if text == vehicles.write(name, vehicles.merged(generic, (disc(name, name + ".params")).read_text("latin-1"))):
        path.unlink(missing_ok=True)            # same as the game's own: nothing to keep
    else:
        path.write_text(text, "latin-1", newline="\n")
        use_loose_files()
    return {"saved": True}


def layout_files(name):
    """(the game's .pts, the one in use)."""
    original = disc(name, name + ".pts")
    mine = MODS / "Cars" / name / (name + ".pts")
    return original, (mine if mine.is_file() else original)


# ---- where the rider sits on the vehicle -----------------------------------------------------
# The game puts the rider at a fixed place; moving the rider is done by moving the vehicle's model,
# points and wheels the opposite way. vehicle_riders.json keeps how far each rider has been moved.
RIDER_FILE = MODS_HOME / "vehicle_riders.json"      # {vehicle: [side, up, forward]}


def read_riders():
    return json.loads(RIDER_FILE.read_text("utf-8")) if RIDER_FILE.is_file() else {}


def rider_offset(name):
    return read_riders().get(name, [0.0, 0.0, 0.0])


def nearly_same(a, b):
    if len(a) != len(b):
        return False
    if a == b:
        return True
    for i in range(0, len(a) - 3, 4):
        if a[i:i + 4] != b[i:i + 4]:
            x, y = struct.unpack_from("<f", a, i)[0], struct.unpack_from("<f", b, i)[0]
            if not abs(x - y) < 1e-4:
                return False
    return a[len(a) - len(a) % 4:] == b[len(b) - len(b) % 4:]


def bare(change):
    """For what changes a vehicle's part files: the parts made in the Studio come off first and go back on after."""
    @functools.wraps(change)
    def wrapped(name, *args, **kwargs):
        spec = read_parts().get(name)
        if not spec:
            return change(name, *args, **kwargs)
        undress(name, spec)
        try:
            return change(name, *args, **kwargs)
        finally:
            dress(name, spec)
            use_loose_files()
    return wrapped


def set_rider(name, offset):
    """Move the rider by `offset` (side, up, forward) from where the game puts it."""
    vehicle_path(name)
    offset = [round(float(v), 3) for v in offset]
    if len(offset) != 3 or not all(abs(v) <= 3 for v in offset):
        raise ValueError("the rider can be moved up to 3 metres each way")
    return move_vehicle(name, offset)


@bare
def move_vehicle(name, offset):
    delta = [-(a - b) for a, b in zip(offset, rider_offset(name))]      # the vehicle moves the other way
    folder = MODS / "Cars" / name
    folder.mkdir(parents=True, exist_ok=True)
    for original, target, make in (
            (disc(name, name + ".pts"), folder / (name + ".pts"), vehicles.shift_points),
            (disc(name, "Body.rom"), folder / "Body.rom", vehicles.shift_part)):
        source = target if target.is_file() else original
        data = make(source.read_bytes(), delta)
        if nearly_same(data, original.read_bytes()) and not any(offset):
            target.unlink(missing_ok=True)
        else:
            target.write_bytes(data)
    now = load_vehicle(name)["items"]
    moves = []
    for item in now:
        if item["key"] == "WHEELOFFSET":
            moves.append({"id": item["id"], "values": [round(a + b, 4) for a, b in zip(item["values"], delta)]})
    save_vehicle(name, moves)
    riders = read_riders()
    if any(offset):
        riders[name] = offset
    else:
        riders.pop(name, None)
    RIDER_FILE.parent.mkdir(parents=True, exist_ok=True)
    RIDER_FILE.write_text(json.dumps(riders, indent=1), "utf-8")
    use_loose_files()
    return {"saved": True}


def vehicle_layout(name):
    vehicle_path(name)                                  # checks the name
    original, current = layout_files(name)              # without what the parts made in the Studio change
    kept = current.with_name(current.name + PLAIN)
    if smokes(read_parts().get(name)):
        current = kept if kept.is_file() else original
    points = vehicles.read_points(current.read_bytes())
    base = vehicles.read_points(original.read_bytes())
    shift = [-v for v in rider_offset(name)]
    for p, b in zip(points, base):
        p["original"] = [a + s for a, s in zip(b["position"], shift)]
    parts = []
    for part, point in vehicles.PART_POINT.items():
        rom = part_rom(name, part)
        if rom.is_file():
            parts.append({"part": part, "point": point, "meshes": vehicles.mesh_flat(rom.read_bytes()),
                          "own": part_rom(name, part, plain=True) != disc(name, part + ".rom")})
    return {"points": points, "parts": parts, "changed": current != original, "rider": rider_offset(name),
            "smoke": bool(smokes(read_parts().get(name))), "hidden": (read_parts().get(name) or {}).get("hide", [])}


def rom_patches(data):
    """The curved surfaces of a .rom: each mesh's "blocks" (672 bytes) are bicubic Bezier patches, 16 control points
    as x[16], y[16], z[16] (neighbouring patches share their four edge points), and further down a bone number (word
    152, the rider's patches) -- found from the game's mesh code (0x124640) and checked by the shared edges.
    [(control points as 48 floats, bone)]"""
    out = []
    meshes, _, ok = romwalk.walk(data)
    for at, h, _ in meshes:
        base = at + 48 + 12 * h[5]
        for p in range(max(0, h[6])):
            f = struct.unpack_from("<168f", data, base + 672 * p)
            if all(math.isfinite(v) and abs(v) < 5 for v in f[3:51]):
                out.append((f[3:51], struct.unpack_from("<i", data, base + 672 * p + 4 * 152)[0]))
    return out


def _bezier_weights(steps):
    """For each point of a (steps+1) x (steps+1) grid on a patch, the weight of each of its 16 control points."""
    line = [((1 - t) ** 3, 3 * t * (1 - t) ** 2, 3 * t * t * (1 - t), t ** 3)
            for t in (i / steps for i in range(steps + 1))]
    return [[u * v for u in line[i] for v in line[j]] for i in range(steps + 1) for j in range(steps + 1)]


def curved_meshes(data, steps=6):
    """The curved surfaces of a .rom as triangle meshes like textured_meshes. A patch's 16 texture places (u v pairs,
    floats 52 to 83 of its block) follow its control points, so they bend the same way."""
    names, weights, out = rom_textures(data), _bezier_weights(steps), {}
    for at, h, _ in romwalk.walk(data)[0]:
        base = at + 48 + 12 * h[5]
        for p in range(max(0, h[6])):
            f = struct.unpack_from("<168f", data, base + 672 * p)
            if not all(math.isfinite(v) and abs(v) < 5 for v in f[3:51]):
                continue
            grid = [[sum(w * v for w, v in zip(ws, values))
                     for values in (f[3:19], f[19:35], f[35:51], f[52:84:2], f[53:84:2])] for ws in weights]
            flat = out.setdefault(names[h[1]] if 0 <= h[1] < len(names) else "", [])
            for i in range(steps):
                for j in range(steps):
                    a = i * (steps + 1) + j
                    for k in (a, a + 1, a + steps + 1, a + 1, a + steps + 2, a + steps + 1):
                        flat += grid[k]
    return [{"tex": tex, "data": base64.b64encode(struct.pack("<%df" % len(flat), *flat)).decode()}
            for tex, flat in out.items()]


def patches_b64(patches):
    flat = [v for pts, _ in patches for v in pts]
    return base64.b64encode(struct.pack("<%df" % len(flat), *flat)).decode()


def road_wheels():
    """{key: file} of the road wheel models in use (left front, left rear, right rear; the right front is the left
    mirrored): your own where you have replaced them."""
    out = {}
    for key, name in (("fl", "road_wheel_front_left"), ("rl", "road_wheel_rear_left"), ("rr", "road_wheel_rear_right")):
        f = MODS / "Cars" / "Generic" / (name + ".rom")
        f = f if f.is_file() else CARS / "Generic" / (name + ".rom")
        if f.is_file():
            out[key] = f
    return out


def wheel_patches():
    """The tyre rubber of the road wheel models (the ones every vehicle shares)."""
    return {key: patches_b64(rom_patches(f.read_bytes())) for key, f in road_wheels().items()}


def textured_meshes(data):
    """The triangle meshes of a vehicle or wheel model, each with its texture's name (x y z u v per corner)."""
    names = rom_textures(data)
    meshes = []
    for tex, tris, verts in vehicles.car_parts(data):
        flat = []
        for tri in tris:
            for i in tri:
                flat += [*verts[i][0], *verts[i][1]]
        meshes.append({"tex": names[tex] if 0 <= tex < len(names) else "",
                       "data": base64.b64encode(struct.pack("<%df" % len(flat), *flat)).decode()})
    return meshes


_RIDER = {}


def rider_model():
    """The rider's body in its rest pose, rigid to bones: triangles (x y z per corner, float32), a bone per corner
    (uint8), and the Bezier patches with a bone each."""
    if not _RIDER:
        data = (DISC / "Characters" / "Male1" / "MALE1.rom").read_bytes()
        meshes, _, _ = romwalk.walk(data)
        tris, bones = [], []
        for at, h, _ in meshes:
            if h[5] <= 0 or h[8] <= 0:
                continue
            idx = struct.unpack_from("<%dI" % (3 * h[5]), data, at + 48)
            v0 = at + 48 + 12 * h[5]
            for i in idx:
                tris += struct.unpack_from("<3f", data, v0 + 56 * i)
                bones.append(struct.unpack_from("<I", data, v0 + 56 * i + 52)[0] & 255)
        patches = rom_patches(data)
        _RIDER.update({"tris": base64.b64encode(struct.pack("<%df" % len(tris), *tris)).decode(),
                       "bones": base64.b64encode(bytes(bones)).decode(),
                       "patches": patches_b64(patches), "patchBones": [b for _, b in patches]})
    return _RIDER


def rom_textures(data):
    """Texture names listed in a vehicle part .rom (140 bytes each after the 0x48 header)."""
    n = struct.unpack_from("<I", data, 0x0C)[0]
    return [data[0x48 + 140 * i:0x48 + 140 * i + 64].split(b"\0")[0].decode("latin-1") for i in range(n)]


def vehicle_model(name):
    """Everything the 3D view needs: per part its meshes (x y z u v per triangle corner, float32 base64) with the
    texture each uses, the wheel sizes and which textures to fetch."""
    vehicle_path(name)
    parts = []
    for part, point in vehicles.PART_POINT.items():
        rom = part_rom(name, part)
        if not rom.is_file():
            continue
        data = rom.read_bytes()
        parts.append({"part": part, "point": point, "meshes": textured_meshes(data) + curved_meshes(data)})
    items = {i["id"]: i["values"] for i in load_vehicle(name)["items"]}
    wheels = [{"offset": items.get("WHEELOFFSET#%d" % k, [0, 0, 0]), "radius": items.get("WHEELRADIUS#%d" % k, [0.25])[0],
               "width": items.get("WHEELWIDTH#%d" % k, [0.3])[0]} for k in range(4)]
    own = read_tires().get(name)
    if own:                                             # this vehicle's own tires
        return {"parts": parts, "wheels": wheels, "wheelPatches": {}, "wheelMeshes": tire_meshes(own)}
    return {"parts": parts, "wheels": wheels, **shared_wheels()}


def shared_wheels():
    return {"wheelPatches": wheel_patches(), "wheelMeshes": {key: textured_meshes(f.read_bytes()) for key, f in road_wheels().items()}}


def vehicle_texture(name, tex):
    """A texture of a vehicle (its own picture first, then the shared ones) as a PNG."""
    vehicle_path(name)
    if tex == "TY_" and name in read_tires():
        return tire_picture(read_tires()[name])
    if not re.fullmatch(r"[A-Za-z0-9_\-]+", tex):
        raise ValueError("bad texture name")
    for folder in (MODS / "Cars" / name, CARS / origin(name), MODS / "Cars" / "Generic", CARS / "Generic"):
        f = folder / (tex + ".bog")
        if f.is_file():
            width, height, rgba = decode_texture(f.read_bytes())
            return png(width, height, rgba)
    raise ValueError("no texture " + tex)


@bare
def save_layout(name, sent):
    vehicle_path(name)
    original, current = layout_files(name)
    data = vehicles.write_points(original.read_bytes(), sent)
    target = MODS / "Cars" / name / (name + ".pts")
    if data == original.read_bytes():
        target.unlink(missing_ok=True)
    else:
        target.parent.mkdir(parents=True, exist_ok=True)
        target.write_bytes(data)
        use_loose_files()
    return {"saved": True}


@bare
def import_mesh(name, part, filename, data, scale, offset):
    """Replace the shape of a part with a model from Blender (.obj / .glb / .gltf). Its texture is the
    vehicle's own picture (see Paint), so UV-unwrap the model on that picture."""
    vehicle_path(name)
    if part not in vehicles.PART_POINT:
        raise ValueError("no such part")
    mesh = meshio.transform(meshio.read_any(filename, data), float(scale), [float(v) for v in offset])
    if part == "Body" and any(rider_offset(name)):     # keep the rider where it was put
        mesh = meshio.transform(mesh, 1.0, [-v for v in rider_offset(name)])
    folder = MODS / "Cars" / name
    target = folder / (part + ".rom")
    source = target if target.is_file() else disc(name, part + ".rom")
    rom = source.read_bytes()
    spans = vehicles.part_spans(rom)
    if not spans:
        raise ValueError("this part's model cannot be replaced yet")
    big = max(range(len(spans)), key=lambda i: spans[i][1])
    flat = ([(0, 0, 0)] * 3, [(0, 1, 0)] * 3, [(0.25, 0.5)] * 3, [(0, 1, 2)])
    for i in reversed(range(len(spans))):               # the other meshes of the part shrink to nothing
        rom = vehicles.replace_mesh(rom, i, *(mesh if i == big else flat))
    folder.mkdir(parents=True, exist_ok=True)
    target.write_bytes(rom)
    lib.forget(LIBRARY, f"car/{name}/part/{part}")
    for ext in (".shm",):                               # keep the part's shape file from the original
        if not (folder / (part + ext)).is_file() and (disc(name, part + ext)).is_file():
            shutil.copy2(disc(name, part + ext), folder / (part + ext))
    use_loose_files()
    return {"saved": True, "triangles": len(mesh[3]), "vertices": len(mesh[0])}


# ---- wheels (shared by every vehicle: Cars\\Generic\\<surface>_wheel_*.rom) ----------------------------
def wheel_files():
    generic = DISC / "Cars" / "Generic"
    return sorted(f for f in generic.glob("*wheel*.rom") if f.name.split("_")[-1] != "dummy.rom")


def cylinder_mesh(radius, width, segments=28):
    """A tyre: axis along x, centred on the origin. (positions, normals, uvs, triangles)"""
    P, N, U, T = [], [], [], []

    def vert(p, n, uv):
        P.append(p); N.append(n); U.append(uv)
        return len(P) - 1
    h = width / 2
    for i in range(segments):
        a0, a1 = i / segments * 2 * math.pi, (i + 1) / segments * 2 * math.pi
        y0, z0, y1, z1 = math.cos(a0) * radius, math.sin(a0) * radius, math.cos(a1) * radius, math.sin(a1) * radius
        a = vert((-h, y0, z0), (0, y0 / radius, z0 / radius), (i / segments, 0))
        b = vert((h, y0, z0), (0, y0 / radius, z0 / radius), (i / segments, 1))
        c = vert((h, y1, z1), (0, y1 / radius, z1 / radius), ((i + 1) / segments, 1))
        d = vert((-h, y1, z1), (0, y1 / radius, z1 / radius), ((i + 1) / segments, 0))
        T += [(a, b, c), (a, c, d)]
        for x, sign in ((-h, -1), (h, 1)):
            o = vert((x, 0, 0), (sign, 0, 0), (.5, .5))
            p = vert((x, y0, z0), (sign, 0, 0), (.5 + .5 * math.cos(a0), .5 + .5 * math.sin(a0)))
            q = vert((x, y1, z1), (sign, 0, 0), (.5 + .5 * math.cos(a1), .5 + .5 * math.sin(a1)))
            T.append((o, p, q) if sign > 0 else (o, q, p))
    return P, N, U, T


def wheel_rom(original, mesh):
    """The wheel .rom with its tyre rubber (block data) removed and the tyre mesh replaced by `mesh`."""
    meshes, end, ok = romwalk.walk(original)
    if not ok:
        raise ValueError("cannot read this wheel file")
    out = bytearray(original[:meshes[0][0]])
    for at, h, _ in meshes:
        keep = 48 + 12 * h[5] + 56 * h[8] + 4 * h[7]
        head = bytearray(original[at:at + 48])
        struct.pack_into("<i", head, 24, 0)
        out += head + original[at + 48:at + keep]
    out = bytes(out)
    spans = vehicles.part_spans(out)
    tyre = [i for i, s in enumerate(spans) if struct.unpack_from("<i", out, s[0] + 4)[0] == 1]
    pick = max(tyre or range(len(spans)), key=lambda i: spans[i][1])
    return vehicles.replace_mesh(out, pick, *mesh)


SURFACES = ("road", "sand", "snow")          # the game has a wheel set for each; a track's mTyreType picks one
TYRE_PICTURE = "GEN_Tyre.bog"                 # one picture for every tyre: a tread strip per surface, and the rims


def wheel_targets(surface="all", axle="all"):
    """The wheel files a change goes to. ATC's own front wheel is on every surface, so it follows "all" only."""
    if surface not in ("all",) + SURFACES or axle not in ("all", "front", "rear"):
        raise ValueError("choose road, sand, snow or all, and front, rear or all")
    return [f for f in wheel_files() if (surface == "all" or f.name.startswith(surface + "_"))
            and (axle == "all" or ("front" in f.name) == (axle == "front"))]


def mirrored(mesh):
    """The mesh for the other side of the vehicle: x flipped, the faces turned back round."""
    pos, nor, uvs, tris = mesh
    return ([(-p[0], p[1], p[2]) for p in pos], [(-n[0], n[1], n[2]) for n in nor], uvs,
            [(a, c, b) for a, b, c in tris])


def wheels_info():
    own = [f.name for f in wheel_files() if (MODS / "Cars" / "Generic" / f.name).is_file()]
    return {"changed": bool(own), "files": own, "picture": (MODS / "Cars" / "Generic" / TYRE_PICTURE).is_file()}


def tyre_png():
    """The tyre picture in use, opaque so that a paint program keeps the colour under the shine (see skin_save)."""
    own = MODS / "Cars" / "Generic" / TYRE_PICTURE
    width, height, rgba = decode_texture((own if own.is_file() else CARS / "Generic" / TYRE_PICTURE).read_bytes())
    rgba = bytearray(rgba)
    rgba[3::4] = b"\xff" * (width * height)
    return png(width, height, bytes(rgba))


def tyre_picture(sent):
    """Your own tyre picture, or the game's back. Its alpha (the shine) stays the game's, as for rider skins."""
    original, own = CARS / "Generic" / TYRE_PICTURE, MODS / "Cars" / "Generic" / TYRE_PICTURE
    if sent.get("reset"):
        own.unlink(missing_ok=True)
        return wheels_info()
    rgba, width, height = bytearray(base64.b64decode(sent["rgba"])), int(sent["width"]), int(sent["height"])
    w, h, was = decode_texture(original.read_bytes())
    if (width, height) != (w, h) or len(rgba) != w * h * 4:
        raise ValueError("the tyre picture must be %dx%d" % (w, h))
    rgba[3::4] = was[3::4]
    own.parent.mkdir(parents=True, exist_ok=True)
    own.write_bytes(vehicles.encode_bog(original.read_bytes(), bytes(rgba), w, h))
    use_loose_files()
    return wheels_info()


def forget_wheels(targets):
    """Library records of wheels that these files now replace, wholly or in part."""
    hit = {f.name for f in targets}
    for slot in [k for k in lib.uses(LIBRARY) if k == "wheel" or k.startswith("wheel/")]:
        words = slot.split("/")[1:] or ["all", "all"]
        if hit & {f.name for f in wheel_targets(*words)}:
            lib.forget(LIBRARY, slot)


def import_wheel(sent):
    folder = MODS / "Cars" / "Generic"
    if sent.get("reset"):
        lib.forget(LIBRARY, "wheel")
        for f in wheel_files():
            for ext in (".rom", ".shm"):
                (folder / (f.stem + ext)).unlink(missing_ok=True)
        return wheels_info()
    if sent.get("file"):
        mesh = meshio.transform(meshio.read_any(sent["file"], base64.b64decode(sent["data"])), float(sent.get("scale", 1)), [0, 0, 0])
    else:
        radius, width = float(sent.get("radius", 0.26)), float(sent.get("width", 0.3))
        if not (0.05 <= radius <= 1.5 and 0.02 <= width <= 1.5):
            raise ValueError("radius 0.05 to 1.5 and width 0.02 to 1.5 metres")
        mesh = cylinder_mesh(radius, width)
    targets = wheel_targets(sent.get("surface") or "all", sent.get("axle") or "all")
    forget_wheels(targets)
    folder.mkdir(parents=True, exist_ok=True)
    for f in targets:
        # the model is a left wheel; the right rear file runs the other way along x
        side = mirrored(mesh) if f.stem.endswith("rear_right") else mesh
        (folder / f.name).write_bytes(wheel_rom(f.read_bytes(), side))
        shm = f.with_suffix(".shm")
        if shm.is_file():
            shutil.copy2(shm, folder / shm.name)
    use_loose_files()
    return wheels_info()


# ---- tires for one vehicle: Cars\\<Name>\\wheel_*.rom, loaded instead of the shared ones (src/decomp/vehicles_ext.c) ----
TIRE_FILE = MODS_HOME / "vehicle_tires.json"        # {vehicle: what tires.check gives, and "drive"}
TIRE_PLACES = (("wheel_front_left", "road_wheel_front_left", "front"), ("wheel_rear_left", "road_wheel_rear_left", "rear"),
               ("wheel_rear_right", "road_wheel_rear_right", "rear"))
TIRE_TOUCH = .01                                    # the ground is felt a little inside the tread, as in the game


def read_tires():
    return json.loads(TIRE_FILE.read_text("utf-8")) if TIRE_FILE.is_file() else {}


def write_tires(found):
    if found:
        TIRE_FILE.parent.mkdir(parents=True, exist_ok=True)
        TIRE_FILE.write_text(json.dumps(found, indent=1), "utf-8")
    else:
        TIRE_FILE.unlink(missing_ok=True)


def tire_meshes(spec):
    """The three wheel models as the 3D view takes them."""
    front, rear = tires.make(spec, "front"), tires.make(spec, "rear")
    out = {}
    for key, (pos, _, uvs, tris) in (("fl", front), ("rl", rear), ("rr", tires.mirrored(rear))):
        flat = [v for t in tris for i in t for v in (*pos[i], *uvs[i])]
        out[key] = [{"tex": "TY_", "data": base64.b64encode(struct.pack("<%df" % len(flat), *flat)).decode()}]
    return out


def tire_picture(spec):
    rgb = tires.picture(spec)
    rgba = b"".join(rgb[i:i + 3] + b"\xff" for i in range(0, len(rgb), 3))
    return png(tires.SHEET, tires.SHEET, rgba)


def tires_info(name):
    vehicle_path(name)
    spec = read_tires().get(name)
    game = tire_numbers(name, original=True)
    return {"spec": spec, "styles": {k: {"label": s["label"], "about": s["about"], "spec": tires.default_spec(k)} for k, s in tires.STYLES.items()},
            "treads": tires.TREADS, "rims": tires.RIMS, "sizes": tires.SIZES, "ranges": tires.RANGES,
            "game": {"front": game[0], "rear": game[2]}}


def tires_preview(sent):
    spec = tires.check(sent)
    return {"spec": spec, "wheelMeshes": tire_meshes(spec), "picture": base64.b64encode(tire_picture(spec)).decode()}


def tire_numbers(name, original=False):
    """[(radius, width)] of the four wheels as the driving code has them."""
    items = {i["id"]: i["original" if original else "values"] for i in load_vehicle(name)["items"]}
    return [(items["WHEELRADIUS#%d" % k][0], items["WHEELWIDTH#%d" % k][0]) for k in range(4)]


def set_tire_numbers(name, spec):
    """The size the ground feels follows the tires; without them it is the game's again."""
    numbers = tire_numbers(name, original=True)
    if spec:
        ends = [spec["front"], spec["front"], spec["rear"], spec["rear"]]
        shown = (.28, .28, .41, .41)                    # how wide the game's own tires look, for its 0.3
        numbers = [(round(e["radius"] - TIRE_TOUCH, 4), round(w * e["width"] / s, 4)) for e, s, (_, w) in zip(ends, shown, numbers)]
    save_vehicle(name, [{"id": "%s#%d" % (key, k), "values": [n[j]]}
                        for k, n in enumerate(numbers) for j, key in enumerate(("WHEELRADIUS", "WHEELWIDTH"))])


def tire_files(name):
    folder, shown = MODS / "Cars" / name, MODS / "FrontEnd" / "Cars"
    picture = tires.texture_name(name) + ".bog"
    return [folder / (own + ext) for own, _, _ in TIRE_PLACES for ext in (".rom", ".shm")] + [folder / picture, shown / picture]


def make_tires(name, spec):
    """Write a vehicle's tire models and picture (its select-screen model is write_cards' work)."""
    folder, shown = MODS / "Cars" / name, MODS / "FrontEnd" / "Cars"
    folder.mkdir(parents=True, exist_ok=True)
    shown.mkdir(parents=True, exist_ok=True)
    scale = {i["key"]: i["values"][0] for i in load_vehicle(name)["items"] if i["key"].endswith("SCALE") and "WHEEL" in i["key"]}
    for own, shared, end in TIRE_PLACES:
        mesh = tires.make(spec, end)
        # some vehicles draw their wheels narrower or smaller than the model; the size asked for is the size seen
        mesh = tires.scaled(mesh, 1 / (scale.get(end.upper() + "WHEELWIDTHSCALE") or 1), 1 / (scale.get(end.upper() + "WHEELRADIUSSCALE") or 1))
        if own.endswith("right"):
            mesh = tires.mirrored(mesh)
        source = CARS / "Generic" / (shared + ".rom")
        (folder / (own + ".rom")).write_bytes(tires.wheel_rom(source.read_bytes(), mesh, tires.texture_name(name)))
        if source.with_suffix(".shm").is_file():
            shutil.copy2(source.with_suffix(".shm"), folder / (own + ".shm"))
    picture = tires.texture(spec)
    for where in (folder, shown):
        (where / (tires.texture_name(name) + ".bog")).write_bytes(picture)


def save_tires(name, sent):
    vehicle_path(name)
    found = read_tires()
    had = found.pop(name, None)
    if sent.get("reset"):
        for f in tire_files(name):
            f.unlink(missing_ok=True)
        write_tires(found)
        if had and had.get("drive", True):
            set_tire_numbers(name, None)
        write_cards()
        return tires_info(name)
    spec = tires.check(sent["spec"])
    spec["drive"] = bool(sent["spec"].get("drive", True))
    make_tires(name, spec)
    found[name] = spec
    write_tires(found)
    if spec["drive"]:
        set_tire_numbers(name, spec)
    elif had and had.get("drive", True):
        set_tire_numbers(name, None)
    write_cards()
    use_loose_files()
    return tires_info(name)


# ---- an engine sound for one vehicle: made of dials while the game runs (src/decomp/engine_sound.c, docs/sound.md) ----
ENGINE_FILE = MODS_HOME / "vehicle_engines.json"    # {vehicle: {"kind", "dials": {name: number}}}
ENGINE_DIALS = {                                    # name: (usual, lowest, highest), as the game's EngineSound_Read has them
    "volume": (100, 0, 200), "recorded": (0, 0, 100), "firing": (80, 0, 100), "lumpy": (20, 0, 100), "growl": (50, 0, 100),
    "rasp": (30, 0, 100), "knock": (0, 0, 100), "whine": (0, 0, 100), "air": (15, 0, 100), "pops": (15, 0, 100),
    "cylinders": (1, 1, 12), "strokes": (4, 2, 4), "idle": (1400, 200, 6000), "top": (9000, 1000, 24000)}


def engine_check(sent):
    given = sent.get("dials") if isinstance(sent, dict) else None
    if not isinstance(given, dict):
        raise ValueError("an engine is a set of dials")
    dials = {}
    for key, (usual, low, high) in ENGINE_DIALS.items():
        value = given.get(key, usual)
        if isinstance(value, bool) or not isinstance(value, (int, float)) or value != value:
            raise ValueError("'%s' must be a number" % key)
        dials[key] = round(min(high, max(low, value)))
    dials["strokes"] = 2 if dials["strokes"] < 3 else 4
    return {"kind": re.sub(r"[^a-z0-9]", "", str(sent.get("kind", "")))[:20], "dials": dials}


def read_engines():
    try:
        return json.loads(ENGINE_FILE.read_text("utf-8"))
    except (FileNotFoundError, ValueError):
        return {}


def engine_info(name):
    vehicle_path(name)
    return {"spec": read_engines().get(name)}


def save_engine(name, sent):
    """Keep it, and write the game's engine_sounds.txt: a line for each vehicle with an engine of its own."""
    vehicle_path(name)
    found = read_engines()
    found.pop(name, None)
    if not sent.get("reset"):
        found[name] = engine_check(sent.get("spec"))
    write_engines(found)
    return engine_info(name)


def write_engines(found):
    listed = MODS / "engine_sounds.txt"
    if not found:
        ENGINE_FILE.unlink(missing_ok=True)
        listed.unlink(missing_ok=True)
        return
    MODS.mkdir(parents=True, exist_ok=True)
    ENGINE_FILE.write_text(json.dumps(found, indent=1), "utf-8")
    listed.write_text("".join("%s: %s\n" % (name, " ".join("%s=%d" % d for d in spec["dials"].items()))
                              for name, spec in sorted(found.items())), "utf-8", newline="\n")
    use_loose_files()


# ---- parts made in the Studio: one more mesh in Body.rom, and the game's own pieces hidden (tools/parts.py) ----
PARTS_FILE = MODS_HOME / "vehicle_parts.json"       # {vehicle: what parts.check gives}
own_parts.FOLDER = MODS_HOME / "part_models"         # models of your own, kept to be parts
MY_PARTS = MODS_HOME / "my_parts.json"              # {name: a part as set}, to use again on any vehicle
PLAIN = ".plain"                                    # Body.rom.plain: your own part file as it was before the parts went on


def read_parts():
    return json.loads(PARTS_FILE.read_text("utf-8")) if PARTS_FILE.is_file() else {}


def write_parts(found):
    if found:
        PARTS_FILE.parent.mkdir(parents=True, exist_ok=True)
        PARTS_FILE.write_text(json.dumps(found, indent=1), "utf-8")
    else:
        PARTS_FILE.unlink(missing_ok=True)


def dressed(spec):
    """The part files that differ because of these parts."""
    if not spec:
        return []
    return sorted({f for h in spec["hide"] for f in parts.HIDE[h]} | ({"Body"} if spec["parts"] else set()))


def part_rom(name, part, plain=False):
    """The file a part is drawn from; plain: as it is without the parts made in the Studio."""
    own = MODS / "Cars" / name / (part + ".rom")
    if plain and part in dressed(read_parts().get(name)):
        own = own.with_name(own.name + PLAIN)
    return own if own.is_file() else disc(name, part + ".rom")


def smokes(spec):
    return parts.smoke_places(spec) if spec else []


def undress(name, spec):
    files = [part + ".rom" for part in dressed(spec)] + ([name + ".pts"] if smokes(spec) else [])
    for own in (MODS / "Cars" / name / f for f in files):
        kept = own.with_name(own.name + PLAIN)
        if kept.is_file():
            kept.replace(own)
        else:
            own.unlink(missing_ok=True)
    for f in parts_pictures(name):
        f.unlink(missing_ok=True)


def dress(name, spec):
    made = {}
    for part in dressed(spec):                          # all worked out before anything is written
        source = part_rom(name, part)
        if source.is_file():
            data = source.read_bytes()
            if part != "Body":
                data = parts.hide_in_part(data, False)
            elif "body" in spec["hide"] or "bodywork" in spec["hide"]:
                data = parts.hide_in_part(data, "body" not in spec["hide"])
            made[part] = data
    if spec["parts"]:
        mesh = parts.moved(parts.make_all(spec), [-v for v in rider_offset(name)])
        made["Body"] = parts.with_mesh(made["Body"], mesh, parts.texture_name(name))
    folder = MODS / "Cars" / name
    folder.mkdir(parents=True, exist_ok=True)
    made = {part + ".rom": data for part, data in made.items()}
    if smokes(spec):                                    # the smoke comes out where the new exhausts end
        move = [-v for v in rider_offset(name)]
        made[name + ".pts"] = vehicles.with_smoke(layout_files(name)[1].read_bytes(), [[a + b for a, b in zip(p, move)] for p in smokes(spec)])
    for file, data in made.items():
        own = folder / file
        if own.is_file():
            own.replace(own.with_name(own.name + PLAIN))
        own.write_bytes(data)
    if spec["parts"]:
        picture = parts.texture(spec)
        for f in parts_pictures(name):
            f.parent.mkdir(parents=True, exist_ok=True)
            f.write_bytes(picture)


def parts_pictures(name):
    file = parts.texture_name(name) + ".bog"
    return [MODS / "Cars" / name / file, MODS / "FrontEnd" / "Cars" / file]


def parts_info(name):
    vehicle_path(name)
    points = {p["name"]: p["position"] for p in vehicles.read_points(disc(name, name + ".pts").read_bytes())}
    presets = json.loads(json.dumps(parts.PRESETS))
    three = origin(name) == "ATC"                       # one wheel in front
    own = read_tires().get(name)
    fit_fenders(presets, points, own, three)
    plain = []
    for part, point in vehicles.PART_POINT.items():
        rom = part_rom(name, part, plain=True)
        if rom.is_file():
            data = rom.read_bytes()
            plain.append({"part": part, "point": point, "meshes": textured_meshes(data) + curved_meshes(data)})
    return {"spec": read_parts().get(name), "presets": presets, "most": parts.MOST_PARTS, "ranges": parts.RANGES, "sizes": parts.SIZES,
            "styles": {kind: {k: {"label": label, "uses": uses} for k, (label, uses) in found.items()} for kind, found in parts.KINDS.items()},
            "hide": {h: list(files) for h, files in parts.HIDE.items()
                     if any(disc(name, f + ".rom").is_file() for f in files) and (h != "arms" or not three)},
            "finishes": parts.FINISHES, "pull": own_parts.PULL, "plain": plain, **my_parts()}


def my_parts():
    """What can be used again on any vehicle: models brought in, and parts kept."""
    return {"models": own_parts.listing(), "mine": json.loads(MY_PARTS.read_text("utf-8")) if MY_PARTS.is_file() else {}}


def keep_part(sent):
    """Keep one part, as it is set, under a name (or, without the part, forget it)."""
    mine = my_parts()["mine"]
    name = " ".join(str(sent["name"]).split())[:30]
    if not name:
        raise ValueError("the part needs a name")
    mine.pop(name, None)
    if sent.get("part"):
        if len(mine) >= 200:
            raise ValueError("that is the most parts that can be kept")
        mine[name] = parts.check_part(sent["part"])
    MY_PARTS.parent.mkdir(parents=True, exist_ok=True)
    MY_PARTS.write_text(json.dumps(mine, indent=1), "utf-8")
    return my_parts()


def add_part_model(sent):
    """A model file to use as a part. Its pictures are opened by the browser, which knows every kind: without them, what
    is needed comes back."""
    pictures = sent.get("pictures")
    if pictures is not None:
        given, pictures = pictures, []
        for p in given:
            rgba = base64.b64decode(p["rgba"])
            rgb = bytearray(len(rgba) // 4 * 3)
            rgb[0::3], rgb[1::3], rgb[2::3] = rgba[0::4], rgba[1::4], rgba[2::4]
            pictures.append((int(p["width"]), int(p["height"]), bytes(rgb)))
    made = own_parts.add(sent["label"], str(sent["file"]), base64.b64decode(sent["data"]), pictures)
    if "needs" in made:
        return {"needs": [base64.b64encode(data).decode() for data in made["needs"]]}
    return {**made, **my_parts()}


def remove_part_model(key):
    using = [name for name, spec in read_parts().items() if any(p.get("model") == key for p in spec["parts"])]
    if using:
        raise ValueError("it is still on " + ", ".join(using) + ": take it off there first")
    if any(p.get("model") == key for p in my_parts()["mine"].values()):
        raise ValueError("one of your kept parts is made from it: remove that first")
    own_parts.path(key).unlink(missing_ok=True)
    return my_parts()


def fit_fenders(presets, points, own, three):
    for key, end, at in (("frontFenders", "front", points["frwheelcentre"]), ("rearFenders", "rear", points["rwheelcentre"])):
        part = presets[key]["part"]                     # over the tires as they are
        radius, wide = (own[end]["radius"], own[end]["width"]) if own else (.27, .28 if end == "front" else .41)
        part.update(w=round(min(.8, wide * .86), 3), l=round(min(2, radius * 2.4), 3), h=round(radius * .8, 3))
        part["y"] = round(at[1] + radius + .07 - part["h"] / 2, 3)
        if three and end == "front":
            part.update(x=0, pair=False)


# ---- ready-made vehicles (bodies.KITS): tires, parts and what they stand in for --------------------------------------
def kit_specs(kit, base):
    """(tires or None, parts or None) of a kit on a copy of `base`; the kit "same" keeps what the base has."""
    found = bodies.KITS.get(kit)
    if not found:
        raise ValueError("no such kind of vehicle")
    if kit == "same":
        return read_tires().get(base), read_parts().get(base)
    own = None
    if found["tires"]:
        style, more = found["tires"]
        own = {**tires.check({"style": style, **more}), "drive": True}
    presets = json.loads(json.dumps(parts.PRESETS))
    points = {p["name"]: p["position"] for p in vehicles.read_points(disc(base, base + ".pts").read_bytes())}
    fit_fenders(presets, points, own or read_tires().get(base), origin(base) == "ATC")
    spec = {"parts": [{**presets[key]["part"], **more} for key, more in found["parts"]], "hide": found["hide"]}
    return own, parts.check(spec) if spec["parts"] or spec["hide"] else None


def kits_info(base):
    vehicle_path(base)
    out = {}
    for key, kit in bodies.KITS.items():
        own, spec = kit_specs(key, base)
        out[key] = {"label": kit["label"], "about": kit["about"], "tires": own, "parts": spec, "pose": kit["pose"]}
    hidden = [f for f in vehicles.PART_POINT if disc(base, f + ".rom").is_file()]
    return {"kits": out, "hide": {h: [f for f in files if f in hidden] for h, files in parts.HIDE.items()}, "left": MAX_COPIES - len(read_extra())}


def new_vehicle(sent):
    """A vehicle of your own: a copy of `base` with a kit's tires and parts, in the colours asked for."""
    base, kit = str(sent["base"]), str(sent.get("kit") or "same")
    own, spec = kit_specs(kit, base)                    # all checked before anything is made
    if spec and sent.get("parts"):
        spec = parts.check(sent["parts"])
    if own and sent.get("tires"):
        own = {**tires.check(sent["tires"]), "drive": True}
    made = copy_vehicle(base, sent["name"])
    if kit != "same":
        try:
            if own:
                save_tires(made["name"], {"spec": own})
            save_parts(made["name"], {"spec": spec} if spec else {"reset": True})
        except Exception:
            delete_copy(made["name"])                   # half a vehicle is no use to anyone
            raise
    return {**made, "pose": bodies.KITS[kit]["pose"]}


@functools.lru_cache(maxsize=200)
def part_corners(part, number, move, place):
    """One part as the 3D view takes it, its triangles, and the box its shape cage starts from; kept, as only one
    changes at a time."""
    part = json.loads(part)
    pos, _, uvs, tris = parts.moved(parts.make(part, number, place), move)
    flat = [v for t in tris for i in t for v in (*pos[i], *uvs[i])]
    return base64.b64encode(struct.pack("<%df" % len(flat), *flat)).decode(), len(tris), parts.bounds(part)


def parts_preview(sent):
    """The parts as the 3D view takes them, one after the other, and their picture."""
    spec = parts.check(sent)
    move = tuple(-v for v in rider_offset(sent.get("vehicle")))
    side, places, _ = parts.layout(spec)
    made = [part_corners(json.dumps(part), number, move, places[number]) for number, part in enumerate(spec["parts"])]
    count = sum(n for _, n, _ in made)
    parts.check_size(count)
    rgb = parts.picture(spec)
    rgba = b"".join(rgb[i:i + 3] + b"\xff" for i in range(0, len(rgb), 3))
    return {"spec": spec, "parts": [data for data, _, _ in made], "boxes": [box for _, _, box in made], "triangles": count, "move": move,
            "smoke": [[a + b for a, b in zip(p, move)] for p in parts.smoke_places(spec)],
            "picture": base64.b64encode(png(side, side, rgba)).decode()}


def save_parts(name, sent):
    vehicle_path(name)
    spec = None if sent.get("reset") else parts.check(sent["spec"])
    if spec and not spec["parts"] and not spec["hide"]:
        spec = None
    if spec:
        parts.check_size(len(parts.make_all(spec)[3]))      # before anything is touched
    found = read_parts()
    undress(name, found.pop(name, None))
    write_parts(found)
    if spec:
        dress(name, spec)
        found[name] = spec
        write_parts(found)
        use_loose_files()
    write_cards()
    return parts_info(name)


@functools.lru_cache(maxsize=40)
def menu_with_parts(model, source, spec, picture):
    """The select-screen model of `source` (one of the game's vehicles) with parts; kept, as menu_with_tires is."""
    spec = json.loads(spec)
    points = {p["name"]: p["position"] for p in vehicles.read_points((CARS / source / (source + ".pts")).read_bytes())}
    gone = []
    for h in spec["hide"]:
        if h == "bodywork" and "body" in spec["hide"]:
            continue                                    # the whole body goes, its paint with it
        for part in parts.HIDE[h]:
            f = CARS / source / (part + ".rom")
            if f.is_file():
                gone.append((f.read_bytes(), points.get(vehicles.PART_POINT[part], (0, 0, 0)), h == "bodywork"))
    if gone:
        model = parts.hide_in_menu(model, gone)
    return parts.with_mesh(model, parts.make_all(spec), picture)


@functools.lru_cache(maxsize=40)
def menu_with_tires(model, spec, picture):
    """Kept, because every saved card or tire writes the select-screen models of all vehicles again."""
    return tires.menu_rom(model, json.loads(spec), picture)


def menu_model(name):
    """A vehicle's select-screen model on the disc, whatever the case of its file name (bullet.rom)."""
    return next(f for f in (DISC / "FrontEnd" / "Cars").iterdir() if f.name.lower() == name.lower() + ".rom")


# ---- models to start from in Blender (docs/vehicle-format.md, "Export") -------------------------
def corner_meshes(data):
    """Every mesh of a model file for export: [(picture name, [(x, y, z, u, v, normal) a corner])], three corners a
    face, turned so that the face looks the way its normal does. Flat meshes carry the game's own normals (their
    winding is mixed: the game does not rely on it); curved patches all run inward as cut up, so they are turned
    round and their normal is left to obj_text."""
    names, out = rom_textures(data), []
    for at, h, _ in romwalk.walk(data)[0]:
        if h[5] <= 0 or h[8] <= 0:
            continue
        start, corners = at + 48 + 12 * h[5], []
        for k in range(h[5]):
            face = []
            for i in struct.unpack_from("<3I", data, at + 48 + 12 * k):
                v = struct.unpack_from("<8f", data, start + 56 * i)
                face.append((v[0], v[1], v[2], v[6], v[7], v[3:6]))
            if facing(face) < 0:
                face = [face[0], face[2], face[1]]
            corners += face
        out.append((names[h[1]] if 0 <= h[1] < len(names) else "", corners))
    for mesh in curved_meshes(data):
        raw = base64.b64decode(mesh["data"])
        flat = [struct.unpack_from("<5f", raw, i) + (None,) for i in range(0, len(raw), 20)]
        out.append((mesh["tex"], [flat[i + k] for i in range(0, len(flat), 3) for k in (0, 2, 1)]))
    return out


def face_normal(face):
    a, b, c = (corner[:3] for corner in face)
    u, v = [b[i] - a[i] for i in range(3)], [c[i] - a[i] for i in range(3)]
    return (u[1] * v[2] - u[2] * v[1], u[2] * v[0] - u[0] * v[2], u[0] * v[1] - u[1] * v[0])


def facing(face):
    """Positive when the face's winding agrees with its corners' normals."""
    n = face_normal(face)
    return sum(n[i] * sum(corner[5][i] for corner in face) for i in range(3))


def moved(corners, add, flip=False):
    """The corners moved by add, and first mirrored in x (the faces turned back) when flip."""
    side = -1 if flip else 1
    out = [(side * c[0] + add[0], c[1] + add[1], c[2] + add[2], c[3], c[4],
            c[5] and (side * c[5][0], c[5][1], c[5][2])) for c in corners]
    return [out[i + k] for i in range(0, len(out) - 2, 3) for k in (0, 2, 1)] if flip else out


def obj_text(objects, library):
    """objects: [(name, picture, corners in the game's axes)] as a Wavefront .obj, exactly the reverse of what
    meshio reads (z negated, faces turned round), so an export imported again lands where it was."""
    lines = ["mtllib " + library]
    first = 1
    for name, tex, corners in objects:
        smooth = {}                     # for corners without a normal of their own: the faces around the point
        for i in range(0, len(corners) - 2, 3):
            n = face_normal(corners[i:i + 3])
            for c in corners[i:i + 3]:
                total = smooth.setdefault(tuple(round(x, 5) for x in c[:3]), [0.0, 0.0, 0.0])
                for k in range(3):
                    total[k] += n[k]
        seen, points, faces = {}, [], []
        for i in range(0, len(corners) - 2, 3):
            face = []
            for c in (corners[i], corners[i + 2], corners[i + 1]):
                n = c[5] or smooth[tuple(round(x, 5) for x in c[:3])]
                length = math.sqrt(sum(x * x for x in n)) or 1.0
                key = (round(c[0], 5), round(c[1], 5), round(-c[2], 5), round(c[3], 5), round(c[4], 5),
                       round(n[0] / length, 4), round(n[1] / length, 4), round(-n[2] / length, 4))
                if key not in seen:
                    seen[key] = len(points)
                    points.append(key)
                face.append(seen[key])
            if len({points[k][:3] for k in face}) == 3:          # a patch's pinched edge gives empty triangles
                faces.append(face)
        lines += ["o " + name, "usemtl " + (tex or "plain")]
        lines += ["v %.5f %.5f %.5f" % p[:3] for p in points]
        lines += ["vt %.5f %.5f" % (p[3], 1 - p[4]) for p in points]
        lines += ["vn %.4f %.4f %.4f" % p[5:] for p in points]
        lines += ["f " + " ".join("%d/%d/%d" % ((k + first,) * 3) for k in face) for face in faces]
        first += len(points)
    return "\n".join(lines) + "\n"


def size_line(corners):
    sizes = [max(c[i] for c in corners) - min(c[i] for c in corners) for i in range(3)]
    return "%.3f wide (x), %.3f high (y), %.3f long (z) metres" % tuple(sizes)


def export_zip(models_wanted, texture_file, notes):
    """models_wanted: {file stem: [(object, picture, corners)]}; texture_file(name) finds a picture's .bog.
    A .zip with an .obj for each, one .mtl, the pictures as .png and a README saying how to bring them back."""
    out = io.BytesIO()
    pictures = sorted({tex for objects in models_wanted.values() for _, tex, _ in objects if tex})
    mtl, sizes = [], []
    with zipfile.ZipFile(out, "w", zipfile.ZIP_DEFLATED) as z:
        for tex in pictures:
            path = texture_file(tex)
            mtl += ["newmtl " + tex, "Kd 1 1 1"]
            if path:
                width, height, rgba = decode_texture(path.read_bytes())
                rgba = bytearray(rgba)
                rgba[3::4] = b"\xff" * (width * height)          # the alpha is shine, not see-through
                z.writestr(tex + ".png", png(width, height, bytes(rgba)))
                mtl.append("map_Kd %s.png" % tex)
        for stem, objects in models_wanted.items():
            z.writestr(stem + ".obj", obj_text(objects, "materials.mtl"))
            sizes.append("%s.obj: %s" % (stem, size_line([c for _, _, corners in objects for c in corners])))
        z.writestr("materials.mtl", "\n".join(mtl) + "\n")
        z.writestr("README.txt", "\n".join(notes + ["", "Sizes:"] + sizes + [
            "", "Blender: File, Import, Wavefront (.obj) with the default axes (Y up, -Z forward); export the same way",
            "(.obj, .glb or .gltf). Keep the model where it is: its place and size are what the game uses.", "",
            "These files come from your own copy of the game. Keep them to yourself."]) + "\n")
    return out.getvalue()


def export_wheel(surface):
    """The tyres a surface uses now (yours where replaced): front and rear as import takes them (the left wheel,
    centred on the hub, axle along X), and the hubs, which stay in the game, to measure against."""
    if surface not in SURFACES:
        raise ValueError("choose road, sand or snow")
    wanted = {}
    for axle, where in (("front", "front_left"), ("rear", "rear_left")):
        name = "%s_wheel_%s.rom" % (surface, where)
        own = MODS / "Cars" / "Generic" / name
        meshes = corner_meshes((own if own.is_file() else CARS / "Generic" / name).read_bytes())
        tyre = [c for tex, corners in meshes if tex.lower() == "gen_tyre" for c in corners]
        rest = [(axle + "_hub_%d" % i, tex, corners) for i, (tex, corners) in enumerate(meshes)
                if tex.lower() != "gen_tyre"]
        wanted["%s_tyre" % axle] = [("%s_tyre" % axle, "GEN_Tyre", tyre)]
        if rest:
            wanted["%s_hub_stays_in_game" % axle] = rest

    def texture(tex):
        for folder in (MODS / "Cars" / "Generic", CARS / "Generic"):
            if (folder / (tex + ".bog")).is_file():
                return folder / (tex + ".bog")
    return export_zip(wanted, texture, [
        "The %s tyres." % surface, "",
        "front_tyre.obj and rear_tyre.obj are what the Studio's wheel import replaces (Parts and layout, Wheels):",
        "model one wheel (the left one), centred on the hub with the axle along X, and import it for Front or Rear.",
        "The hub files are the axle and brake disc that stay in the game; do not import them.",
        "GEN_Tyre.png is the one picture for every tyre (road, sand and snow each use their own tread strip).",
        "Paint it and bring it back with 'Tyre picture' on the same screen.", "",
        "The Radius and Width in a vehicle's Wheels and suspension settings are what the ground feels: match them."])


def export_parts(name, part=None):
    """One part of a vehicle, or (part None) every part and the whole vehicle put together."""
    vehicle_path(name)
    if part is not None and part not in vehicles.PART_POINT:
        raise ValueError("no such part")
    wanted, placed = {}, []
    points = {p["name"]: p["position"] for p in vehicle_layout(name)["points"]}
    offset = rider_offset(name)
    for each, point in vehicles.PART_POINT.items():
        if part not in (None, each):
            continue
        rom = part_rom(name, each, plain=True)
        if not rom.is_file():
            continue
        meshes = corner_meshes(rom.read_bytes())
        if not meshes:
            continue
        # Body import takes the rider's move off again, so it goes on here
        add = offset if each == "Body" and any(offset) else (0, 0, 0)
        wanted[each] = [("%s_%d" % (each, i), tex, moved(corners, add)) for i, (tex, corners) in enumerate(meshes)]
        at = points.get(point, (0, 0, 0)) if point else (0, 0, 0)
        placed += [("%s_%d" % (each, i), tex, moved(corners, at)) for i, (tex, corners) in enumerate(meshes)]
    if not wanted:
        raise ValueError("this part has no model to export")
    if part is None:
        half = abs(next((i["values"][0] for i in load_vehicle(name)["items"] if i["id"] == "WHEELOFFSET#2"), 0.35))
        rear = points.get("rwheelcentre", (0, 0.245, -0.7))
        spots = {"flwheel": ("fl", points.get("flwheelcentre"), False),
                 "frwheel": ("fl", points.get("frwheelcentre"), True),
                 "rlwheel": ("rl", (rear[0] - half, rear[1], rear[2]), False),
                 "rrwheel": ("rr", (rear[0] + half, rear[1], rear[2]), False)}
        files = road_wheels()
        for label, (key, at, flip) in spots.items():
            for i, (tex, corners) in enumerate(corner_meshes(files[key].read_bytes()) if at and key in files else []):
                placed.append(("%s_%d" % (label, i), tex, moved(corners, at, flip)))
        wanted["whole_vehicle_for_reference"] = placed

    def texture(tex):
        for folder in (MODS / "Cars" / name, CARS / origin(name), MODS / "Cars" / "Generic", CARS / "Generic"):
            if (folder / (tex + ".bog")).is_file():
                return folder / (tex + ".bog")
    return export_zip(wanted, texture, [
        "%s: %s." % (name, part or "every part"), "",
        "Each part's .obj is measured from the point it hangs on, the way Import a model expects it.",
        "Import replaces the part's flat surfaces with your one model, painted with one picture; the game's curved",
        "surfaces of that part (body shell, mudguards) stay, and a part made only of them cannot be replaced yet.",
        "Paint the pictures on the Paint screen."])


@bare
def swap_part(name, part, source):
    """Use another vehicle's model for one part (and its shape file), or put the own back."""
    vehicle_path(name)
    if part not in vehicles.PART_POINT:
        raise ValueError("no such part")
    lib.forget(LIBRARY, f"car/{name}/part/{part}")
    folder = MODS / "Cars" / name
    for ext in (".rom", ".shm"):
        (folder / (part + ext)).unlink(missing_ok=True)
    if source and source != name:
        vehicle_path(source)
        for ext in (".rom", ".shm"):
            if (disc(source, part + ext)).is_file():
                folder.mkdir(parents=True, exist_ok=True)
                shutil.copy2(disc(source, part + ext), folder / (part + ext))
        use_loose_files()
    if part == "Body" and any(rider_offset(name)):      # keep the rider where it was put
        target = folder / "Body.rom"
        shift = [-v for v in rider_offset(name)]
        target.parent.mkdir(parents=True, exist_ok=True)
        target.write_bytes(vehicles.shift_part((target if target.is_file() else disc(name, "Body.rom")).read_bytes(), shift))
        use_loose_files()
    return {"done": True}


# ---- paint: the vehicle's texture ----------------------------------------------------------
def paint_files(name):
    """[(path of the original, path of the loose copy)] for the race texture and the menu one."""
    vehicle_path(name)
    tex = vehicles.texture_name(CARS, origin(name))
    if not tex:
        raise ValueError("no texture found")
    return [(disc(name, tex), MODS / "Cars" / name / tex),
            (DISC / "FrontEnd" / "Cars" / tex, MODS / "FrontEnd" / "Cars" / tex)]


def paint_png(name):
    original, own = paint_files(name)[0]
    width, height, rgba = decode_texture((own if own.is_file() else original).read_bytes())
    return png(width, height, rgba)


def paint_save(name, sent):
    files = paint_files(name)
    lib.forget(LIBRARY, f"car/{name}/paint")
    if sent.get("reset"):
        for _, own in files:
            own.unlink(missing_ok=True)
        return {"saved": True}
    rgba = base64.b64decode(sent["rgba"])
    for original, own in files:
        if original.is_file():
            own.parent.mkdir(parents=True, exist_ok=True)
            own.write_bytes(vehicles.encode_bog(original.read_bytes(), rgba, int(sent["width"]), int(sent["height"])))
    use_loose_files()
    return {"saved": True}


def paint_info(name):
    original, own = paint_files(name)[0]
    width, height, _ = decode_texture(original.read_bytes())
    return {"file": original.name, "width": width, "height": height, "changed": own.is_file()}


# ---- the rider's riding pose (Animations\\Generic\\leen_back, leen_forward, sit_up) ---------------
POSE_FILES = ("sit_up", "leen_back", "leen_forward")


def pose_vehicle(vehicle):
    """A vehicle name safe to use as a folder name, or None for the poses every vehicle shares."""
    if not vehicle:
        return None
    if not re.fullmatch(r"[A-Za-z0-9_ -]{1,40}", vehicle):
        raise ValueError("not a vehicle name")
    return vehicle


def pose_folder(vehicle):
    """Where a vehicle's own animations are: src/decomp/vehicle_pose.c makes the game look there first."""
    return MODS / "Animations" / "Vehicle" / pose_vehicle(vehicle)


def pose_path(name, vehicle=None):
    """(the game's file, the shared mod file, this vehicle's own file or None)."""
    if name not in POSE_FILES:
        # any other animation of the game, as "Set/name" (Stunts/Y, Celebrations/...): shared, or one vehicle's own
        # copy in Animations/Vehicle/<vehicle>/<Set>/<name> (the game's file overlay looks there first for that vehicle)
        if not re.fullmatch(r"[A-Za-z0-9_]{1,40}/[A-Za-z0-9_ -]{1,60}", name) or not (DISC / "Animations" / (name + ".cuban")).is_file():
            raise ValueError("not an animation of the game")
        own = (MODS / "Animations" / "Vehicle" / vehicle / (name + ".cuban")) if vehicle else None
        return DISC / "Animations" / (name + ".cuban"), MODS / "Animations" / (name + ".cuban"), own
    shared = MODS / "Animations" / "Generic" / (name + ".cuban")
    own = (MODS / "Animations" / "Vehicle" / vehicle / "Generic" / (name + ".cuban")) if vehicle else None
    return DISC / "Animations" / "Generic" / (name + ".cuban"), shared, own


def anim_list(vehicle=None):
    """Every animation that moves the rider's 31 bones: set, name, keys, whether a changed copy is in the mods and whether
    the vehicle has its own."""
    vehicle = pose_vehicle(vehicle)
    out = []
    for f in sorted((DISC / "Animations").glob("*/*.cuban")):
        try:
            head = struct.unpack_from("<8I", f.read_bytes()[:44], 12)
        except Exception:
            continue
        if head[1] != 31:
            continue                                  # the bike's own one-bone animations
        name = f.parent.name + "/" + f.stem
        out.append({"name": name, "keys": head[2], "changed": (MODS / "Animations" / f.parent.name / f.name).is_file(),
                    "own": bool(vehicle) and (MODS / "Animations" / "Vehicle" / vehicle / f.parent.name / f.name).is_file()})
    return out


def pose_info(vehicle=None, only=None):
    """The skeleton (parents, rest offsets) and, per riding file, the original and the current pose.
    With a vehicle, the pose that vehicle has: its own file, else the shared one."""
    vehicle = pose_vehicle(vehicle)
    bas = anim.read_bas((DISC / "Characters" / "Male1" / "MALE1.bas").read_bytes())
    out = {"parents": anim.tree(bas), "rest": [list(b[0]) for b in bas], "files": {}, "vehicle": vehicle}
    for name in ((only,) if only else POSE_FILES):
        original, shared, own = pose_path(name, vehicle)
        o = anim.read_pose(original.read_bytes())
        mine = own if own is not None and own.is_file() else None
        source = mine or (shared if shared.is_file() else None)
        cur = anim.read_pose(source.read_bytes()) if source else o
        out["files"][name] = {"keys": cur["keys"], "frames": cur["frames"], "flag": o["flag"],
                              "changed": (mine is not None) if vehicle else shared.is_file(),
                              "positions": cur["positions"], "originalPositions": o["positions"], "original": o["quaternions"], "quaternions": cur["quaternions"]}
    return out


def pose_save(sent):
    vehicle = pose_vehicle(sent.get("vehicle"))
    for name, given in sent.get("files", {}).items():
        original, shared, own = pose_path(name, vehicle)
        target = own if vehicle else shared
        pose = anim.read_pose(original.read_bytes())
        # a list of rotations (the riding poses as before), or {"quaternions", "positions"} with the number of keys
        # possibly changed (only for animations whose keys are all full poses: flag 0)
        quats = given["quaternions"] if isinstance(given, dict) else given
        poses = given.get("positions") if isinstance(given, dict) else None
        keys = len(quats[0]) if quats else 0
        if len(quats) != pose["bones"] or any(len(q) != keys for q in quats) or keys < 1:
            raise ValueError("wrong number of bones or keys")
        if keys != pose["keys"] and (pose["flag"] & 1 or keys < 2 or keys > 600):
            raise ValueError("the number of keys can only change in animations without a base key (2 to 600 keys)")
        if poses is not None and (len(poses) != pose["bones"] or any(len(r) != keys for r in poses)):
            raise ValueError("wrong number of positions")
        norm = []
        for row in quats:
            fixed = []
            for q in row:
                n = math.sqrt(sum(v * v for v in q)) or 1.0
                fixed.append(tuple(v / n for v in q))
            norm.append(fixed)
        # what this file is compared with: the game's pose (shared), or what every other vehicle has (own)
        reference = anim.read_pose(shared.read_bytes()) if vehicle and shared.is_file() else pose
        if keys == reference["keys"] and all(
                all(max(abs(a - b) for a, b in zip(x, y)) < 1e-6 for x, y in zip(r1, r2))
                for r1, r2 in zip(norm, reference["quaternions"])) and (
                poses is None or all(all(max(abs(a - b) for a, b in zip(x, y)) < 1e-6 for x, y in zip(r1, r2))
                                     for r1, r2 in zip(poses, reference["positions"]))):
            target.unlink(missing_ok=True)
            continue
        pose["quaternions"] = norm
        if poses is not None:
            pose["positions"] = [[tuple(float(v) for v in x) for x in r] for r in poses]
        elif keys != pose["keys"]:
            raise ValueError("positions are needed when the number of keys changes")
        pose["keys"] = keys
        pose["frames"] = keys - (1 if pose["flag"] & 1 else 0)
        target.parent.mkdir(parents=True, exist_ok=True)
        target.write_bytes(anim.build_cuban(pose))
    if "leen_back" in sent.get("files", {}):
        remake_moves(vehicle)
    use_loose_files()
    return {"saved": True}


def pose_reset(vehicle=None, only=None):
    vehicle = pose_vehicle(vehicle)
    for name in ((only,) if only else POSE_FILES):
        _, shared, own = pose_path(name, vehicle)
        (own if vehicle else shared).unlink(missing_ok=True)
    if only in (None, "leen_back"):
        remake_moves(vehicle)
    return {"saved": True}


# ---- your own animations: tricks and riding moves (moves.py) --------------------------------
def moves_folder(vehicle):
    return pose_folder(vehicle) if vehicle else MODS / "Animations"


def moves_seat(vehicle):
    """How the rider sits on a vehicle: where a trick begins and ends."""
    original, shared, own = pose_path("leen_back", vehicle)
    return moves.seat_of(anim.read_pose(next(f for f in (own, shared, original) if f is not None and f.is_file()).read_bytes()))


def skeleton_rest():
    return [list(b[0]) for b in anim.read_bas((DISC / "Characters" / "Male1" / "MALE1.bas").read_bytes())]


def trick_numbers():
    """What the game's Setup\\Tricks.xml says of each trick: its points and the level it takes."""
    text = (DISC / "Setup" / "Tricks.xml").read_text("latin-1")
    out = {}
    for name, rest in re.findall(r"<(\w+) (mLevel=[^>]*)>", text):
        said = dict(re.findall(r'(\w+)="([^"]*)"', rest))
        out[name] = {"level": int(said["mLevel"]), "points": int(said["mScorePoints"]), "hold": int(said["mHoldPoints"])}
    return out


def moves_info(vehicle=None):
    """Everything the Animations page starts from. mine: what is kept for this vehicle, or for every vehicle without one;
    shared: the names of those for every vehicle, when a vehicle is looked at."""
    vehicle = pose_vehicle(vehicle)
    numbers = trick_numbers()
    shared = moves.read(MODS / "Animations")
    return {"vehicle": vehicle, "seat": moves_seat(vehicle), "mine": moves.read(moves_folder(vehicle)),
            "tricks": [dict(numbers.get(name, {}), name=name, file=file) for name, file in moves.TRICKS.items()],
            "shared": {k: sorted(v) for k, v in shared.items()} if vehicle else {"tricks": [], "riding": []}}


def move_from(name, vehicle=None):
    """A few poses of one of the game's tricks, or the whole of one you made for every vehicle, to start from."""
    vehicle = pose_vehicle(vehicle)
    kind, _, name = name.rpartition(":")
    if kind:
        kept = moves.read(MODS / "Animations").get(kind, {}).get(name)
        if not kept:
            raise ValueError("there is no such animation of yours")
        return kept
    if name not in moves.TRICKS:
        raise ValueError("no such trick")
    pose = anim.read_pose((DISC / "Animations" / "Stunts" / (moves.TRICKS[name] + ".cuban")).read_bytes())
    return {"steps": moves.steps_from(pose), "mode": "hold"}


def move_save(sent):
    """{"vehicle", "kind": "tricks" or "riding", "name", "move": the move, or null to have the game's again}"""
    vehicle, kind, name = pose_vehicle(sent.get("vehicle")), sent.get("kind"), sent.get("name")
    if vehicle and vehicle not in all_vehicles():
        raise ValueError("no such vehicle")
    if name not in (moves.TRICKS if kind == "tricks" else moves.RIDING if kind == "riding" else ()):
        raise ValueError("no such animation")
    folder = moves_folder(vehicle)
    kept = moves.read(folder)
    if sent.get("move") is None:
        if kept[kind].pop(name, None) is not None:
            moves.write(folder, kept, moves_seat(vehicle), skeleton_rest(), [(kind, name)])
    else:
        kept[kind][name] = moves.clean(kind, sent["move"])
        moves.write(folder, kept, moves_seat(vehicle), skeleton_rest())
        use_loose_files()
    return moves_info(vehicle)


def remake_moves(vehicle):
    """The rider sits differently now: the tricks, which begin and end sitting, are made again."""
    for who in [vehicle] if vehicle else [None] + all_vehicles():
        kept = moves.read(moves_folder(who))
        if kept["tricks"]:
            moves.write(moves_folder(who), kept, moves_seat(who), skeleton_rest())


# ---- the vehicle's menu card: its name and the five rating bars ----------------------------
CARD_FILE = MODS_HOME / "vehicle_cards.json"      # {vehicle: {"name": text, "ratings": {...}}}
RATINGS = ("mTopSpeed", "mAcceleration", "mStability", "mHandling", "mAirRating")
NAME_LINES = {"ATC": 25, "Bandit": 36, "Blaze": 53, "Challenger": 130, "Charger": 136,
              "Dimension": 640, "Storm": 687}      # a vehicle's name in Strings\Strings_*.txt (the other four have none)


def read_cards():
    return json.loads(CARD_FILE.read_text("utf-8")) if CARD_FILE.is_file() else {}


def unlock_choices(name):
    """The vehicles a copy can wait for: every other vehicle, but not one that waits for this copy."""
    copies = read_extra_lines()

    def waits_for(other, target, depth=0):
        needs = copies.get(other, ("", ""))[1]
        return depth < 40 and bool(needs) and (needs == target or waits_for(needs, target, depth + 1))
    return [v for v in all_vehicles() if v != name and not waits_for(v, name)]


def vehicle_card(name):
    vehicle_path(name)
    copies = read_extra_lines()
    setup = (CARDS_SETUP).read_text("latin-1")
    m = re.search(r"<%s [^>]*>\s*<Characteristics ([^/]*)/>" % origin(name), setup)
    original = {k: int(v) for k, v in re.findall(r'(\w+)="(\d+)"', m.group(1))}
    own = read_cards().get(name, {})
    shown = NAME_LINES.get(name) and (DISC / "Strings" / "Strings_USA.txt").read_bytes().split(b"\r\n")[NAME_LINES[name] - 1].decode("latin-1")
    return {"name": own.get("name") or shown or name, "nameOriginal": shown or name,
            "menuModel": own.get("menuModel", ""),
            "nameEditable": name in NAME_LINES or name in copies,
            "ratings": {**original, **own.get("ratings", {})}, "ratingsOriginal": original,
            "isCopy": name in copies, "unlock": copies.get(name, ("", ""))[1],
            "unlockChoices": unlock_choices(name) if name in copies else []}


def write_cards():
    """Rebuild the loose VehicleSetup.xml and string files from everything saved."""
    cards = read_cards()
    setup = CARDS_SETUP.read_text("latin-1")
    lines = read_extra_lines()
    if lines:
        write_extra(lines)                              # with the copies' menu names
    copies = {k: v[0] for k, v in lines.items()}
    for name, base in copies.items():                   # a copy is its base's element under its own name
        m = re.search(r"[ \t]*<%s [^>]*>.*?</%s>\r?\n?" % (base, base), setup, re.S)
        block = m.group(0).replace("<%s " % base, "<%s " % name).replace("</%s>" % base, "</%s>" % name)
        # the game's own unlock field: a copy is open unless it waits for another vehicle
        # (a copy of a locked vehicle would otherwise start as locked as its base)
        block = re.sub(r'mAvailability="[^"]*"', 'mAvailability="%s"' % ("LockedHuman" if lines[name][1] else "Unlocked"), block, count=1)
        setup = setup.replace("</Root>", block + "</Root>") if block.endswith("\n") else setup.replace("</Root>", block + "\r\n</Root>")
    for name, card in cards.items():
        for key, value in card.get("ratings", {}).items():
            setup = re.sub(r"(<%s [^>]*>\s*<Characteristics [^/]*?%s=\")\d+(\")" % (name, key),
                           lambda m: f"{m.group(1)}{int(value)}{m.group(2)}", setup, count=1)
    target = MODS / "Setup" / "VehicleSetup.xml"
    if setup == CARDS_SETUP.read_text("latin-1"):
        target.unlink(missing_ok=True)
    else:
        target.parent.mkdir(parents=True, exist_ok=True)
        target.write_text(setup, "latin-1", newline="")
    for path in (DISC / "Strings").glob("Strings_*.txt"):
        lines = path.read_bytes().split(b"\r\n")
        changed = False
        for name, card in cards.items():
            at = NAME_LINES.get(name)
            if at and card.get("name") and lines[at - 1].decode("latin-1") == name:
                lines[at - 1] = card["name"].encode("latin-1", "replace")
                changed = True
        out = MODS / "Strings" / path.name
        if changed:
            out.parent.mkdir(parents=True, exist_ok=True)
            out.write_bytes(b"\r\n".join(lines))
        else:
            out.unlink(missing_ok=True)
    own_tires, own_parts = read_tires(), read_parts()
    for car in all_vehicles():                 # the 3D model on the vehicle select screen
        out = MODS / "FrontEnd" / "Cars" / (car + ".rom")
        source = cards.get(car, {}).get("menuModel") or (origin(car) if car in copies or car in own_tires or car in own_parts else None)
        if source:
            out.parent.mkdir(parents=True, exist_ok=True)
            model = menu_model(origin(source)).read_bytes()
            if car in own_parts:
                model = menu_with_parts(model, origin(source), json.dumps(own_parts[car]), parts.texture_name(car))
            if car in own_tires:
                model = menu_with_tires(model, json.dumps(own_tires[car]), tires.texture_name(car))
            out.write_bytes(model)
        else:
            out.unlink(missing_ok=True)
    if cards or copies or own_tires or own_parts:
        use_loose_files()


def save_card(name, sent):
    vehicle_path(name)
    card = vehicle_card(name)
    cards = read_cards()
    entry = {}
    text = str(sent.get("name", "")).strip()
    if card["nameEditable"] and text and text != card["nameOriginal"]:
        if len(text) > 16 or not re.fullmatch(r"[A-Za-z0-9 '.\-]+", text):
            raise ValueError("the name may hold letters, numbers and spaces, up to 16")
        entry["name"] = text
    source = str(sent.get("menuModel") or "")
    if source and source != name:
        vehicle_path(source)                            # checks it is a vehicle
        entry["menuModel"] = source
    ratings = {k: max(1, min(5, int(v))) for k, v in sent.get("ratings", {}).items() if k in RATINGS}
    changed = {k: v for k, v in ratings.items() if v != card["ratingsOriginal"].get(k)}
    if changed:
        entry["ratings"] = changed
    if "unlock" in sent and name in read_extra():
        wanted = str(sent["unlock"] or "")
        if wanted and wanted not in unlock_choices(name):
            raise ValueError("a copy cannot wait for itself, or for a copy that waits for it")
        lines = read_extra_lines()
        lines[name] = (lines[name][0], wanted)
        write_extra(lines)
    if entry:
        cards[name] = entry
    else:
        cards.pop(name, None)
    CARD_FILE.parent.mkdir(parents=True, exist_ok=True)
    CARD_FILE.write_text(json.dumps(cards, indent=1), "utf-8")
    write_cards()
    return {"saved": True}


COPY_NAME = re.compile(r"[A-Za-z][A-Za-z0-9]{0,15}")
MAX_COPIES = 21                                         # the profile keeps one bit per vehicle: 11 + 21 = 32


def renamed(filename, old, new):
    return new + filename[len(old):] if filename.startswith(old) else filename


def sync_copies():
    """Every copy needs all of its files in the mods folder (the game looks them up by its
    own name); put back any that went missing, from the game's own."""
    for name, base in read_extra().items():
        folder = MODS / "Cars" / name
        folder.mkdir(parents=True, exist_ok=True)
        for f in (CARS / base).iterdir():
            target = folder / renamed(f.name, base, name)
            if f.is_file() and not target.exists():
                shutil.copy2(f, target)


def copy_vehicle(base, name):
    """A new vehicle that starts as a copy of `base` (the game's or one of your own)."""
    name = str(name).strip()
    extra = read_extra()
    if base not in all_vehicles():
        raise ValueError("no such vehicle to copy")
    if not COPY_NAME.fullmatch(name):
        raise ValueError("the name may hold letters and numbers only, up to 16, starting with a letter")
    if name.lower() in [v.lower() for v in all_vehicles()] + ["generic"]:
        raise ValueError("there is already a vehicle called " + name)
    if len(extra) >= MAX_COPIES:
        raise ValueError("the game can hold %d copies" % MAX_COPIES)
    game = origin(base)
    folder = MODS / "Cars" / name
    folder.mkdir(parents=True, exist_ok=True)
    own_tires = tire_files(base) if base in read_tires() else []     # made again below, under the new name
    own_parts = read_parts().get(base)
    skip = own_tires + (parts_pictures(base) + [MODS / "Cars" / base / (p + ".rom") for p in dressed(own_parts)] if own_parts else [])
    skip += [MODS / "Cars" / base / (base + ".pts")] if smokes(own_parts) else []
    for source, old in ((MODS / "Cars" / base, base), (CARS / game, game)):    # yours first, then the game's
        if not source.is_dir():
            continue
        for f in source.iterdir():
            target = folder / renamed(f.name.removesuffix(PLAIN), old, name)
            if f.is_file() and not target.exists() and f not in skip:
                shutil.copy2(f, target)
    lines = read_extra_lines()
    lines[name] = (game, "")
    write_extra(lines)
    cards, riders = read_cards(), read_riders()
    if base in cards:
        cards[name] = json.loads(json.dumps(cards[base]))
        cards[name].pop("name", None)                   # two vehicles with one name could not be told apart
        CARD_FILE.write_text(json.dumps(cards, indent=1), "utf-8")
    if base in riders:
        riders[name] = riders[base]
        RIDER_FILE.write_text(json.dumps(riders, indent=1), "utf-8")
    shown = MODS / "FrontEnd" / "Cars" / (base + ".rom")
    if shown.is_file():                                 # a changed menu picture comes along
        (MODS / "FrontEnd" / "Cars").mkdir(parents=True, exist_ok=True)
        shutil.copy2(shown, MODS / "FrontEnd" / "Cars" / (name + ".rom"))
    if pose_folder(base).is_dir():                      # and how its rider sits
        shutil.copytree(pose_folder(base), pose_folder(name), dirs_exist_ok=True)
    found = read_tires()
    if base in found:
        found[name] = found[base]
        make_tires(name, found[name])
        write_tires(found)
    if own_parts:
        dress(name, own_parts)
        write_parts({**read_parts(), name: own_parts})
    if base in read_engines():
        write_engines({**read_engines(), name: read_engines()[base]})
    write_cards()
    found = lib.uses(LIBRARY)                           # what came from the library came along with the files
    found.update({f"car/{name}/" + k[len(base) + 5:]: dict(v, vehicle=name)
                  for k, v in list(found.items()) if k.startswith(f"car/{base}/")})
    lib.write_uses(LIBRARY, found)
    return {"name": name, "base": game}


def delete_copy(name):
    extra = read_extra()
    if name not in extra:
        raise ValueError("only copies you made can be deleted")
    kept = {k: (v[0], "" if v[1] == name else v[1]) for k, v in read_extra_lines().items() if k != name}   # whoever waited for it is open now
    write_extra(kept)
    lib.forget(LIBRARY, f"car/{name}")
    found = read_tires()
    if found.pop(name, None):
        for f in tire_files(name):
            f.unlink(missing_ok=True)
        write_tires(found)
    found = read_parts()
    if found.pop(name, None):
        for f in parts_pictures(name):
            f.unlink(missing_ok=True)
        write_parts(found)
    if name in read_engines():
        write_engines({k: v for k, v in read_engines().items() if k != name})
    for folder in (MODS / "Cars" / name, pose_folder(name)):
        if folder.is_dir():
            shutil.rmtree(folder)
    (MODS / "FrontEnd" / "Cars" / (name + ".rom")).unlink(missing_ok=True)
    cards, riders = read_cards(), read_riders()
    if cards.pop(name, None) is not None:
        CARD_FILE.write_text(json.dumps(cards, indent=1), "utf-8")
    if riders.pop(name, None) is not None:
        RIDER_FILE.write_text(json.dumps(riders, indent=1), "utf-8")
    write_cards()
    return {"deleted": name}


RIDERS_FILE = MODS / "riders.txt"        # "Name=Base" lines: the rider copies the game adds (src/decomp/rider_ext.c)
RIDER_NAME = re.compile(r"[A-Za-z][A-Za-z0-9_]{0,23}")
MAX_RIDER_COPIES = 8                      # the profile's unlock mask has 32 bits: 24 riders + 8
NEW_RIDER_BASE = "Cletus_Jones"           # whom a "new rider" stands on: unlocked from the start, middling stats


def original_riders(disc=None):
    """The game's own riders: the element names of Setup/Riders.xml, with their model folder."""
    text = ((disc or DISC) / "Setup" / "Riders.xml").read_text("utf-8", "replace")
    return [(m.group(1), m.group(2)) for m in re.finditer(r'<([A-Za-z0-9_]+) mAvailable="[^"]*"[^>]*?mModelFilename="([^"]+)"', text)]


# ---- an added rider's own ratings and bio ----------------------------------------------------
# "Name.field=value" lines in rider_stats.txt, read by src/decomp/rider_ext.c over what the base's element gave.
# field: (the Riders.xml attribute, lowest, highest); text fields have no range.
RIDER_STATS = {"skill": ("mSkillRating", 1, 7), "ability": ("mAbility", 1, 5), "technique": ("mTechnique", 1, 5),
               "aggression": ("mAggression", 1, 5), "strength": ("mStrength", 1, 5), "born": ("mBirthDate",),
               "weight": ("mWeight", 1, 999), "height": ("mHeight", 1, 120), "from": ("mResidence",)}
RIDER_TEXT = 40                           # the longest birth date or home town kept


def stats_file():
    return RIDERS_FILE.with_name("rider_stats.txt")


def read_rider_stats():
    out = {}
    if stats_file().is_file():
        for line in stats_file().read_text("utf-8").splitlines():
            key, eq, value = line.partition("=")
            name, dot, field = key.partition(".")
            if eq and dot and field in RIDER_STATS:
                out.setdefault(name, {})[field] = value
    return out


def write_rider_stats(stats):
    text = "".join("%s.%s=%s\n" % (name, field, value) for name, own in stats.items() for field, value in own.items())
    if text:
        stats_file().parent.mkdir(parents=True, exist_ok=True)
        stats_file().write_text(text, "utf-8")
    else:
        stats_file().unlink(missing_ok=True)


def base_stats(base):
    """What the game's Riders.xml says of one of its riders, under the names used here."""
    text = (DISC / "Setup" / "Riders.xml").read_text("utf-8", "replace")
    element = re.search(r"<%s [^>]*>.*?</%s>" % (re.escape(base), re.escape(base)), text, re.S)
    out = {}
    for field, (attribute, *limits) in RIDER_STATS.items():
        found = element and re.search(r'\b%s="([^"]*)"' % attribute, element.group(0))
        if found:
            out[field] = int(found.group(1)) if limits else found.group(1).strip()
    return out


def rider_stats(name, base, stats=None):
    """The values the game will use for an added rider, and whether any are its own."""
    own = (read_rider_stats() if stats is None else stats).get(name, {})
    values = base_stats(base)
    for field, value in own.items():
        values[field] = int(value) if len(RIDER_STATS[field]) > 1 else value
    return {"stats": values, "ownStats": bool(own)}


def rider_stats_save(name, sent):
    copies = read_rider_copies()
    if name not in copies:
        raise ValueError("only riders you added can have their own ratings")
    stats = read_rider_stats()
    stats.pop(name, None)
    if not sent.get("reset"):
        own, base = {}, base_stats(copies[name])
        for field, (_, *limits) in RIDER_STATS.items():
            if field not in sent:
                continue
            if limits:
                value = int(sent[field])
                if not limits[0] <= value <= limits[1]:
                    raise ValueError("%s goes from %d to %d" % (field, *limits))
            else:
                value = str(sent[field]).strip()
                if not value or len(value) > RIDER_TEXT or not (value.isascii() and value.isprintable()):
                    raise ValueError("%s: 1 to %d plain letters" % ("birth date" if field == "born" else "home town", RIDER_TEXT))
            if value != base.get(field):
                own[field] = value
        if own:
            stats[name] = own
    write_rider_stats(stats)
    return rider_stats(name, copies[name], stats)


def read_rider_copies(path=None):
    out, path = {}, path or RIDERS_FILE
    if path.is_file():
        for line in path.read_text("utf-8").splitlines():
            if "=" in line:
                k, b = line.split("=", 1)
                b = b.strip().removesuffix(" icon").strip()     # see write_rider_copies
                if k.strip() and b:
                    out[k.strip()] = b
    return out


def write_rider_copies(copies):
    """"Name=Base" lines; " icon" after the base says the copy has a face of its own in the sheet."""
    if copies:
        MODS.mkdir(parents=True, exist_ok=True)
        RIDERS_FILE.write_text("".join("%s=%s%s\n" % (k, b, " icon" if rider_icon_file(k).is_file() else "")
                                       for k, b in copies.items()), "utf-8")
    else:
        RIDERS_FILE.unlink(missing_ok=True)
    write_rider_icons(copies)


# ---- the rider creator (tools/rider_maker.py): what was chosen for each rider made with it ---------
LOOKS_FILE = MODS_HOME / "rider_looks.json"     # {rider: the choices}


def read_looks():
    try:
        found = json.loads(LOOKS_FILE.read_text("utf-8"))
        return {k: rider_maker.check(v) for k, v in found.items()}
    except (OSError, ValueError, AttributeError, TypeError):
        return {}


def older_drawn():
    """The riders whose look was last drawn by an earlier version of the creator."""
    try:
        return {k for k, v in json.loads(LOOKS_FILE.read_text("utf-8")).items() if v.get("drawn", 0) < rider_maker.DRAWN}
    except (OSError, ValueError, AttributeError, TypeError):
        return set()


def keep_look(name, spec):
    looks = read_looks()
    if spec is None and name not in looks:
        return
    old = older_drawn()
    looks.pop(name, None)
    if spec is not None:
        looks[name] = spec
    for who in looks:                                   # those that still stand as an earlier version drew them
        looks[who] = {**looks[who], "drawn": 0 if who in old and who != name else rider_maker.DRAWN}
    LOOKS_FILE.parent.mkdir(parents=True, exist_ok=True)
    LOOKS_FILE.write_text(json.dumps(looks, indent=1), "utf-8")


def rider_choices():
    def drawn(art):                                     # a sticker as a small picture, for its tile
        wide, tall, rgba = rider_wear.sticker(art, "A7", "#f0c030")
        return "data:image/png;base64," + base64.b64encode(png(wide, tall, rgba)).decode()
    return {"helmets": rider_wear.HELMETS, "goggleHelmets": rider_wear.OPEN, "designs": rider_wear.DESIGNS, "gear": rider_wear.GEAR, "mostStickers": rider_wear.MOST_STICKERS, "stickerPicture": rider_wear.PICTURE, "stickerSizes": rider_wear.SIZES,
            "stickers": {k: {"label": label, "picture": None if k == "picture" else drawn(k)} for k, (label, _) in rider_wear.ART.items()},
            "choices": rider_maker.CHOICES, "extras": rider_maker.EXTRAS, "colours": rider_maker.COLOURS,
            "sliders": rider_maker.SLIDERS, "plain": rider_maker.PLAIN, "headStyle": rider_maker.HEAD_STYLE,
            "presets": {k: {"label": label, "spec": {**rider_maker.PLAIN, **spec}}
                        for k, (label, spec) in rider_maker.PRESETS.items()}}


def made_mesh(mesh, pose):
    """The drawing's data: x y z u v and the normal for each corner."""
    if pose not in rider_maker.POSES:
        raise ValueError("no such pose")
    points = rider_maker.posed(mesh.p, mesh.b, pose)
    normals = rider_maker.posed(mesh.n, mesh.b, pose, True)
    rows = [struct.pack("<8f", *p, *uv, *n) for p, uv, n in zip(points, mesh.u, normals)]
    return {"tex": "made", "smooth": True,
            "data": base64.b64encode(b"".join(rows[i] for t in mesh.t for i in t)).decode()}


def made_view(sent):
    """A rider of the creator as the page draws it. {"any": true} throws one together."""
    spec = rider_maker.anyone() if sent.get("any") else rider_maker.check(sent.get("spec"))
    mesh = rider_maker.build(spec, .6 if sent.get("small") else 1)
    rgba = bytearray(b"\xff" * (rider_maker.SIDE ** 2 * 4))
    rgb = rider_maker.picture(spec, mesh)
    rgba[0::4], rgba[1::4], rgba[2::4] = rgb[0::3], rgb[1::3], rgb[2::3]
    picture = "data:image/png;base64," + base64.b64encode(png(rider_maker.SIDE, rider_maker.SIDE, bytes(rgba))).decode()
    x, y, w, h = mesh.shell_area()                      # where on the picture the helmet is, for a click on it
    unit = rider_maker.UNIT
    return {"spec": spec, "meshes": [made_mesh(mesh, str(sent.get("pose", "stand")))], "picture": picture,
            "shell": [(x + 1) / unit, (y + 1) / unit, (w - 2) / unit, (h - 2) / unit] if mesh.shell else None,
            "triangles": len(mesh.t), "most": rider_maker.MOST}


def rider_picture_files(name, rgb):
    """The picture of an added rider with a shape of its own, in both places the game looks."""
    data = models.write_bog(rgb, rider_mesh.SIDE, rider_mesh.SIDE)
    for path in rider_mesh.shape_files(name)[1]:
        (MODS / path).parent.mkdir(parents=True, exist_ok=True)
        (MODS / path).write_bytes(data)


def make_rider(sent):
    """The creator's Save: the choices become the rider's shape, picture and face. "new": add the rider first."""
    spec = rider_maker.check(sent.get("spec"))
    shape = rider_maker.make(spec)                      # refuses before anything is written
    rgb = rider_maker.picture(spec)
    icon = sent.get("icon")
    if icon and len(base64.b64decode(icon)) != MUG * MUG * 4:
        raise ValueError("the face must be %d x %d" % (MUG, MUG))
    name = str(sent.get("name", "")).strip()
    if sent.get("new"):
        name = copy_rider(NEW_RIDER_BASE, name)["name"]
        new_marker(name).parent.mkdir(parents=True, exist_ok=True)
        new_marker(name).write_text("A new rider made in the Studio; it stands on %s.\n" % NEW_RIDER_BASE, "utf-8")
    model = rider_copy_model(name)
    template = next(f for f in (DISC / "Characters" / model).iterdir() if f.suffix.lower() == ".rom").read_bytes()
    rom = rider_mesh.write_rom(template, [rider_mesh.texture_name(name)], [(0, *shape)])
    for path in rider_mesh.shape_files(name)[0]:
        (MODS / path).parent.mkdir(parents=True, exist_ok=True)
        (MODS / path).write_bytes(rom)
    rider_picture_files(name, rgb)
    if icon:
        icon_save(name, {"rgba": icon})
    keep_look(name, spec)
    lib.forget(LIBRARY, f"rider/{name}/shape", f"rider/{name}/skin")
    use_loose_files()
    return {"name": name, "triangles": len(shape[4])}


def paint_rider(name, sent):
    """The picture of a rider with its own shape, painted over in a paint program."""
    rider_model_of(name)
    if not has_shape(name):
        raise ValueError("this rider still has the base's shape: change its skin instead")
    rgba, side = base64.b64decode(sent["rgba"]), rider_mesh.SIDE
    if len(rgba) != side * side * 4:
        raise ValueError("the picture must be %d x %d" % (side, side))
    rgb = bytearray(side * side * 3)
    rgb[0::3], rgb[1::3], rgb[2::3] = rgba[0::4], rgba[1::4], rgba[2::4]
    rider_picture_files(name, bytes(rgb))
    use_loose_files()
    return {"saved": True}


def older_look(name):
    """Whether a rider of the creator was made before its finer shapes: its picture is the old size."""
    try:
        with open(MODS / rider_mesh.shape_files(name)[1][0], "rb") as f:
            return struct.unpack_from("<I", f.read(20), 16)[0] < rider_mesh.SIDE
    except (OSError, struct.error):
        return False


def list_riders():
    looks, old = read_looks(), older_drawn()
    return {"originals": [{"name": n, "model": m} for n, m in original_riders()],
            "copies": [{"name": k, "base": b, "new": is_new_rider(k), **rider_look(k), **rider_stats(k, b), "look": looks.get(k), "older": k in looks and (k in old or older_look(k))}
                       for k, b in read_rider_copies().items()],
            "max": MAX_RIDER_COPIES, "newBase": NEW_RIDER_BASE}


def copy_rider(base, name):
    """A new rider that starts as a copy of one of the game's. It shares the base's stats, picture and model
    until its own model files are changed: those are copied here too, under its own name, so they can be."""
    name = str(name).strip()
    riders = dict(original_riders())
    copies = read_rider_copies()
    if base not in riders:
        raise ValueError("no such rider to copy")
    if not RIDER_NAME.fullmatch(name):
        raise ValueError("the name may hold letters, numbers and _ only, up to 24, starting with a letter")
    if name.lower() in [r.lower() for r in riders] + [c.lower() for c in copies]:
        raise ValueError("there is already a rider called " + name)
    if len(copies) >= MAX_RIDER_COPIES:
        raise ValueError("the game can hold %d added riders (new ones and copies together)" % MAX_RIDER_COPIES)
    copy_rider_files(riders[base], name)
    copies[name] = base
    write_rider_copies(copies)
    use_loose_files()
    return {"name": name, "base": base}


# ---- a new rider: not shown as anyone's copy -----------------------------------------------
# The game can only add a rider that stands on one of its own (docs/rider-format.md), so a new rider is a copy of
# NEW_RIDER_BASE that starts with a plain shape and face. The marker file in its folder says which it is.
def new_marker(name):
    return MODS / "Characters" / name / "new_rider.txt"


def is_new_rider(name):
    return new_marker(name).is_file()


def plain_shape(name):
    """The mannequin itself in one grey, as the rider's shape."""
    rider_mesh.import_model(DISC / "Characters" / rider_copy_model(name), MODS, name, "plain.obj",
                            rider_mannequin().encode(), (1, 1, bytes((150, 150, 150))), keep=True)


def plain_face():
    """A grey head and shoulders on a dark ground, as RGBA."""
    out = bytearray()
    for y in range(MUG):
        for x in range(MUG):
            head = (x - 31.5) ** 2 + (y - 24) ** 2 < 13 ** 2
            shoulders = ((x - 31.5) / 24) ** 2 + ((y - 64) / 24) ** 2 < 1
            out += bytes((150, 150, 150, 255) if head or shoulders else (40, 44, 52, 255))
    return bytes(out)


def new_rider(name):
    made = copy_rider(NEW_RIDER_BASE, name)
    name = made["name"]
    new_marker(name).parent.mkdir(parents=True, exist_ok=True)
    new_marker(name).write_text("A new rider made in the Studio; it stands on %s.\n" % NEW_RIDER_BASE, "utf-8")
    plain_shape(name)
    icon_save(name, {"rgba": base64.b64encode(plain_face()).decode()})
    return {"name": name}


def copy_rider_files(model, name, replace=False):
    """The base's model files under the copy's own name, so the game loads them for it."""
    source = DISC / "Characters" / model
    if not source.is_dir():
        return
    folder = MODS / "Characters" / name
    folder.mkdir(parents=True, exist_ok=True)
    for f in source.iterdir():
        if f.is_file():
            target = folder / (name + f.suffix if f.stem.lower() == model.lower() else f.name)
            if replace or not target.exists():
                shutil.copy2(f, target)
    shown = DISC / "FrontEnd" / "Characters"
    (MODS / "FrontEnd" / "Characters").mkdir(parents=True, exist_ok=True)
    for ext in (".rom", ".bas"):
        if (shown / (model + ext)).is_file():
            shutil.copy2(shown / (model + ext), MODS / "FrontEnd" / "Characters" / (name + ext))


def rider_copy_model(name):
    """The model folder name of a rider copy's base."""
    base = read_rider_copies().get(name)
    if not base:
        raise ValueError("only copies you made can have a new shape")
    return dict(original_riders())[base]


def import_rider_shape(name, sent):
    """A new shape for a rider copy from an uploaded .obj/.glb/.gltf (docs/rider-format.md)."""
    model = rider_copy_model(name)
    picture = None
    if sent.get("picture"):
        p = sent["picture"]
        rgba = base64.b64decode(p["rgba"])
        rgb = bytearray(len(rgba) // 4 * 3)
        rgb[0::3], rgb[1::3], rgb[2::3] = rgba[0::4], rgba[1::4], rgba[2::4]
        picture = (int(p["width"]), int(p["height"]), bytes(rgb))
        if len(rgb) != picture[0] * picture[1] * 3 or not rgb:
            raise ValueError("the picture did not arrive whole")
    height = float(sent["height"]) if sent.get("height") else None
    if height is not None and not 0.5 <= height <= 4:
        raise ValueError("the height can be 0.5 to 4 metres")
    report = rider_mesh.import_model(DISC / "Characters" / model, MODS, name, str(sent["file"]),
                                     base64.b64decode(sent["data"]), picture, height,
                                     bool(sent.get("keep")), bool(sent.get("turn")))
    keep_look(name, None)                               # no longer the creator's
    lib.forget(LIBRARY, f"rider/{name}/shape", f"rider/{name}/skin")
    use_loose_files()
    return report


def remove_rider_shape(name):
    """The imported picture files of a copy (its .rom files go with its model files)."""
    for path in rider_mesh.shape_files(name)[1]:
        (MODS / path).unlink(missing_ok=True)


def has_shape(name):
    """Whether the copy's model is an imported one (its picture is there then)."""
    return (MODS / rider_mesh.shape_files(name)[1][0]).is_file()


def reset_rider_shape(name):
    model = rider_copy_model(name)
    keep_look(name, None)
    lib.forget(LIBRARY, f"rider/{name}/shape")
    remove_rider_shape(name)
    if is_new_rider(name):
        plain_shape(name)
        return {"reset": True}
    copy_rider_files(model, name, replace=True)
    for stem in rider_textures(name):                    # a skin given before the shape goes back on
        if skin_file(name, stem).is_file():
            for rom in rider_models(name):
                rename_picture(rom, stem, skin_name(name, stem))
    return {"reset": True}


def rider_mannequin():
    bas = (DISC / "Characters" / "Male1" / "MALE1.bas").read_bytes()
    return rider_mesh.mannequin(rider_mesh.joints(bas))


def delete_rider_copy(name):
    copies = read_rider_copies()
    if name not in copies:
        raise ValueError("only copies you made can be deleted")
    for stem in rider_textures(name):
        skin_file(name, stem).unlink(missing_ok=True)
        (MODS / "FrontEnd" / "Characters" / (skin_name(name, stem) + ".bog")).unlink(missing_ok=True)
    rider_icon_file(name).unlink(missing_ok=True)
    del copies[name]
    write_rider_copies(copies)
    keep_look(name, None)
    lib.forget(LIBRARY, f"rider/{name}")
    write_rider_stats({k: v for k, v in read_rider_stats().items() if k != name})
    remove_rider_shape(name)
    folder = MODS / "Characters" / name
    if folder.is_dir():
        shutil.rmtree(folder)
    for ext in (".rom", ".bas"):
        (MODS / "FrontEnd" / "Characters" / (name + ext)).unlink(missing_ok=True)
    return {"deleted": name}


# ---- a rider copy's own skin and face ---------------------------------------------------------
# A model names its pictures, and the game finds a picture by that name (the Rider Select one in the
# shared folder FrontEnd\\Characters). So a copy with a skin of its own has the name inside its two
# models changed to one nobody else uses, of the same length, and the picture saved under it.
MUGS = "RiderMugs.bog"               # FrontEnd: the strip's faces, 8 x 4 cells; the last row is empty
MUG = 64                             # pixels along a face


def rider_model_of(name):
    copies = read_rider_copies()
    if name not in copies:
        raise ValueError("only copies you made can be changed")
    return dict(original_riders())[copies[name]]


def rider_textures(name):
    """The names of the pictures the copy's model is painted with (the game's names)."""
    return sorted(f.stem for f in (DISC / "Characters" / rider_model_of(name)).glob("*.bog"))


def skin_name(rider, stem):
    n = int(hashlib.md5(("%s/%s" % (rider.lower(), stem.lower())).encode()).hexdigest(), 16)
    digits = ""
    while len(digits) < 11:
        n, d = divmod(n, 36)
        digits += "0123456789abcdefghijklmnopqrstuvwxyz"[d]
    return ("z" + digits)[:len(stem)].ljust(len(stem), "_")


def skin_original(name, stem):
    if stem not in rider_textures(name):
        raise ValueError("this rider has no such picture")
    return DISC / "Characters" / rider_model_of(name) / (stem + ".bog")


def skin_file(name, stem):
    """Where a race looks for a copy's picture: the folder of the model it was copied from, not the
    copy's own (seen in the file log). The name is the copy's alone, so the original is untouched."""
    return MODS / "Characters" / rider_model_of(name) / (skin_name(name, stem) + ".bog")


def rider_models(name):
    return [MODS / "Characters" / name / (name + ".rom"), MODS / "FrontEnd" / "Characters" / (name + ".rom")]


def rename_picture(rom, old, new):
    """Change the picture name `old` to `new` (same length) wherever the model file holds it."""
    data = rom.read_bytes()
    changed, count = re.subn(rb"(?<![A-Za-z0-9_])" + re.escape(old.encode()) + rb"\x00", new.encode() + b"\x00",
                             data, flags=re.I)
    if count:
        rom.write_bytes(changed)
    return count or new.encode() + b"\x00" in data


def skin_save(name, sent):
    if has_shape(name):
        raise ValueError("this copy has a shape of its own, with its own picture; go back to the base's shape first")
    stem = str(sent.get("texture", ""))
    original = skin_original(name, stem)
    new = skin_name(name, stem)
    front = MODS / "FrontEnd" / "Characters" / (new + ".bog")
    models_of_copy = rider_models(name)
    if not all(m.is_file() for m in models_of_copy):
        raise ValueError("this copy has no model of its own; delete it and copy the rider again")
    lib.forget(LIBRARY, f"rider/{name}/skin/{stem}")
    if sent.get("reset"):
        for rom in models_of_copy:
            rename_picture(rom, new, stem)
        skin_file(name, stem).unlink(missing_ok=True)
        front.unlink(missing_ok=True)
        return {"saved": True}
    rgba, width, height = bytearray(base64.b64decode(sent["rgba"])), int(sent["width"]), int(sent["height"])
    # the game's alpha is not see-through but how parts of the skin shine: the exported picture
    # leaves it out (an editor would lose the colour under it), so it comes from the original
    w, h, was = decode_texture(original.read_bytes())
    if (width, height) != (w, h) or len(rgba) != w * h * 4:
        raise ValueError("the picture must be %dx%d" % (w, h))
    rgba[3::4] = was[3::4]
    rgba = bytes(rgba)
    race = vehicles.encode_bog(original.read_bytes(), rgba, width, height)
    shown = DISC / "FrontEnd" / "Characters" / (stem + ".bog")
    try:                                    # the menu's own copy of the picture, when it is the same size
        menu = vehicles.encode_bog(shown.read_bytes(), rgba, width, height) if shown.is_file() else race
    except ValueError:
        menu = race
    for rom in models_of_copy:
        if not rename_picture(rom, stem, new):
            raise ValueError("the model does not name the picture " + stem)
    skin_file(name, stem).parent.mkdir(parents=True, exist_ok=True)
    skin_file(name, stem).write_bytes(race)
    front.parent.mkdir(parents=True, exist_ok=True)
    front.write_bytes(menu)
    use_loose_files()
    return {"saved": True}


def skin_png(name, stem):
    original = skin_original(name, stem)
    own = skin_file(name, stem)
    width, height, rgba = decode_texture((own if own.is_file() else original).read_bytes())
    rgba = bytearray(rgba)
    rgba[3::4] = b"\xff" * (width * height)                # see skin_save
    return png(width, height, bytes(rgba))


def rider_icon_file(name):
    return MODS_HOME / "rider_icons" / (name + ".rgba")


def mug_cell(number, rgba):
    """The 64 x 64 pixels of cell `number` of the face sheet."""
    x, y = number % 8 * MUG, number // 8 * MUG
    return b"".join(rgba[((y + row) * 8 * MUG + x) * 4:][:MUG * 4] for row in range(MUG))


def rider_look(name):
    textures, shaped = [], has_shape(name)
    for stem in [] if shaped else rider_textures(name):
        width, height, _ = decode_texture(skin_original(name, stem).read_bytes())
        textures.append({"name": stem, "width": width, "height": height, "changed": skin_file(name, stem).is_file()})
    return {"textures": textures, "icon": rider_icon_file(name).is_file(), "shape": shaped}


def rider_icon_png(name):
    """The copy's face: its own, else its base rider's cell of the game's sheet."""
    rider_model_of(name)
    if rider_icon_file(name).is_file():
        return png(MUG, MUG, rider_icon_file(name).read_bytes())
    number = [n for n, _ in original_riders()].index(read_rider_copies()[name])     # XML order is the game's order
    _, _, sheet = decode_texture((DISC / "FrontEnd" / MUGS).read_bytes())
    return png(MUG, MUG, mug_cell(number, sheet))


# ---- a rider standing, for the Studio's pictures ----------------------------------------------
def rider_base_model(name):
    """The model folder behind a rider: an added one's base, or one of the game's own."""
    model = dict(original_riders()).get(read_rider_copies().get(name, name))
    if not model:
        raise ValueError("no such rider")
    return model


def rider_view(name):
    """The model a race would draw: its meshes, flat and curved, each with its picture's name."""
    model = rider_base_model(name)
    own = MODS / "Characters" / name / (name + ".rom")
    if not (name in read_rider_copies() and own.is_file()):
        own = next(f for f in (DISC / "Characters" / model).iterdir() if f.name.lower() == model.lower() + ".rom")
    look = read_looks().get(name)
    if look:                                            # standing at ease, in the picture the files hold
        return {"meshes": [dict(made_mesh(rider_maker.build(look), "stand"), tex=rider_mesh.texture_name(name))]}
    data = own.read_bytes()
    return {"meshes": textured_meshes(data) + curved_meshes(data)}


def rider_texture(name, tex):
    """A picture a rider's model names, found where a race finds it. Opaque: its alpha is shine (see skin_save)."""
    model = rider_base_model(name)
    characters = MODS / "Characters"
    for folder in (characters / model, characters / "GEN", characters / name,
                   DISC / "Characters" / model, DISC / "Characters" / "GEN"):
        for f in folder.iterdir() if folder.is_dir() else ():
            if f.name.lower() == tex.lower() + ".bog":
                width, height, rgba = decode_texture(f.read_bytes())
                rgba = bytearray(rgba)
                rgba[3::4] = b"\xff" * (width * height)
                return png(width, height, bytes(rgba))
    raise ValueError("no such picture")


def write_rider_icons(copies):
    """The game's face sheet with each own face in the empty last row (cell 24 + the copy's place)."""
    target = MODS / "FrontEnd" / MUGS
    own = [(i, rider_icon_file(k)) for i, k in enumerate(copies) if rider_icon_file(k).is_file()]
    if not own:
        target.unlink(missing_ok=True)
        return
    template = (DISC / "FrontEnd" / MUGS).read_bytes()
    width, height, rgba = decode_texture(template)
    sheet = bytearray(rgba)
    for i, path in own:
        face = path.read_bytes()
        for row in range(MUG):
            at = ((3 * MUG + row) * width + i * MUG) * 4
            sheet[at:at + MUG * 4] = face[row * MUG * 4:(row + 1) * MUG * 4]
    made = vehicles.encode_bog(template, bytes(sheet), width, height)
    keep = 40 + 128 + (3 * MUG // 4) * (width // 4) * 8      # DXT1: the game's three rows stay byte for byte
    target.parent.mkdir(parents=True, exist_ok=True)
    target.write_bytes(template[:keep] + made[keep:])


def icon_save(name, sent):
    rider_model_of(name)
    path = rider_icon_file(name)
    lib.forget(LIBRARY, f"rider/{name}/face")
    if sent.get("reset") and not is_new_rider(name):
        path.unlink(missing_ok=True)
    else:
        rgba = plain_face() if sent.get("reset") else base64.b64decode(sent["rgba"])
        if len(rgba) != MUG * MUG * 4:
            raise ValueError("the face must be %d x %d" % (MUG, MUG))
        path.parent.mkdir(parents=True, exist_ok=True)
        path.write_bytes(rgba)
    write_rider_copies(read_rider_copies())
    use_loose_files()
    return {"saved": True}


# ---- Sounds: your own clips in the game's sound banks (docs/sound.md, "The banks") ---------------
SOUND_BANKS = (("Riders", "Riders: voices, hits and falls"), ("Vehicles", "Vehicles"), ("SpotFX", "Effects"),
               ("Stadium", "Stadium"), ("Dunes", "Dunes background"), ("Forest", "Forest background"),
               ("Glacier", "Glacier background"), ("Indust", "Industrial background"), ("Swamp", "Swamp background"))
MOST_SOUND_SECONDS = 60
# The files name no sound. These are known from which clips a race and the menus play (docs/sound.md).
KNOWN_SOUNDS = {"Vehicles/0": "Engine", "Vehicles/1": "Engine, second layer", "Vehicles/4": "Tires rolling",
                "Vehicles/6": "Tires rolling, second layer", "SpotFX/1": "Menu: choose", "SpotFX/3": "Countdown beep"}


def sound_bank(bank):
    """(the disc's file, yours)."""
    if bank not in dict(SOUND_BANKS):
        raise ValueError("there is no such set of sounds")
    return DISC / "Sound" / bank / "SampleBank.xwb", MODS / "Sound" / bank / "SampleBank.xwb"


def sound_notes():
    """{"Riders/3": {"label": what you call it, "from": the file that replaced it}}. Kept beside the mods, not in
    them: the game does not read it."""
    try:
        return json.loads((MODS_HOME / "sounds.json").read_text("utf-8"))
    except (FileNotFoundError, ValueError):
        return {}


def read_bank(bank, original=False):
    disc_file, own = sound_bank(bank)
    return wavebank.read((disc_file if original or not own.is_file() else own).read_bytes())


def sounds_info():
    notes, banks = sound_notes(), []
    for bank, label in SOUND_BANKS:
        if not sound_bank(bank)[0].is_file():
            continue
        was, now = read_bank(bank, True)[1], read_bank(bank)[1]
        clips = []
        for n, (a, b) in enumerate(zip(was, now)):
            note = notes.get(f"{bank}/{n}", {})
            changed = a["data"] != b["data"]
            clips.append({"n": n, "seconds": round(wavebank.seconds(b), 2), "rate": wavebank.mini_format(b["format"])[2],
                          "changed": changed, "label": note.get("label", ""), "known": KNOWN_SOUNDS.get(f"{bank}/{n}", ""), "from": note.get("from", "") if changed else ""})
        banks.append({"id": bank, "label": label, "clips": clips})
    return {"banks": banks}


def sound_number(sounds, n):
    n = int(n)
    if not 0 <= n < len(sounds):
        raise ValueError("there is no such sound")
    return n


def sound_wav(bank, n, original=False):
    sounds = read_bank(bank, original)[1]
    return wavebank.wav(*wavebank.samples_of(sounds[sound_number(sounds, n)]))


def set_sound(sent):
    """One change: a clip's own sound (mono 16-bit samples at the clip's rate), its label, the game's clip or whole
    set back."""
    bank = sent.get("bank")
    disc_file, own = sound_bank(bank)
    header, was = wavebank.read(disc_file.read_bytes())
    now = read_bank(bank)[1]
    notes = sound_notes()
    if sent.get("reset") and sent.get("n") is None:
        now = was
        for note in (v for k, v in notes.items() if k.startswith(bank + "/")):
            note.pop("from", None)
    else:
        n = sound_number(was, sent.get("n"))
        note = notes.setdefault(f"{bank}/{n}", {})
        if "label" in sent:
            note["label"] = str(sent["label"]).strip()[:40]
        if sent.get("reset"):
            now[n] = was[n]
            note.pop("from", None)
        elif "pcm" in sent:
            pcm = base64.b64decode(sent["pcm"])
            rate = wavebank.mini_format(was[n]["format"])[2]
            if len(pcm) < 2 or len(pcm) % 2 or len(pcm) // 2 > MOST_SOUND_SECONDS * rate:
                raise ValueError("a sound must be between a moment and %d seconds long" % MOST_SOUND_SECONDS)
            data = wavebank.encode(struct.unpack("<%dh" % (len(pcm) // 2), pcm))
            now[n] = dict(was[n], data=data)
            note["from"] = str(sent.get("from") or "your sound")[:80]
    if all(a["data"] == b["data"] for a, b in zip(was, now)):
        own.unlink(missing_ok=True)               # nothing of yours left: the game reads its own file
    else:
        own.parent.mkdir(parents=True, exist_ok=True)
        own.write_bytes(wavebank.build(header, now))
        use_loose_files()
    MODS_HOME.mkdir(parents=True, exist_ok=True)
    (MODS_HOME / "sounds.json").write_text(json.dumps({k: v for k, v in notes.items() if any(v.values())}, indent=1),
                                           "utf-8")
    return sounds_info()


# ---- Music: songs of your own in the race playlist (docs/music-format.md) ----
# The pack is files\music.txt, one "Artist | Title | name.ext" line per song (a "-" keeps the game's song of that
# slot) and the song files in files\Custom. "+ Artist | Title | name.ext" lines are extra songs, any number, added
# to the race playlist. Menu and level music are lines such as "menu = name.ext". Saving writes music.txt and then has tools/music_pack.py make
# files\Setup\Music.xml from the game's own Music.xml, exactly as `music_pack.py build` does.
MUSIC_FILE = MODS / "music.txt"
MUSIC_SONGS = MODS / music_pack.FOLDER
MUSIC_XML = MODS / "Setup" / "Music.xml"
MUSIC_UPLOAD_LIMIT = 200 << 20       # bytes of request body for one song (a WAV is about 10 MB a minute)
TRACK_UPLOAD_LIMIT = 128 << 20     # a small map's 64 ground pictures, shadows painted in
PREVIEW_SECONDS = 30                 # how much of one of the game's own songs the Studio plays
AUDIO_KINDS = {".wav": "audio/wav", ".ogg": "audio/ogg", ".mp3": "audio/mpeg", ".flac": "audio/flac"}


def original_music():
    """The game's own songs, read from the game folder (never kept in this repository): [{artist, title, file}]."""
    path = DISC / "Setup" / "Music.xml"
    if not path.is_file():
        return []
    text = path.read_text("utf-8", "replace")
    out = []
    for m in re.finditer(r"<Track(\d+)\b([^>]*)>", text):
        attrs = dict(re.findall(r'(\w+)="([^"]*)"', m.group(2)))
        out.append({"artist": attrs.get("ArtistName", ""), "title": attrs.get("SongName", ""),
                    "file": attrs.get("FileName", "")})
    return out[:music_pack.MAX_SONGS]


def read_music():
    """Your songs by slot: a list of eight, each (artist, title, name, ext) or None."""
    songs = []
    if MUSIC_FILE.is_file():
        songs = music_pack.read_list(str(MUSIC_FILE))[0]
    return (songs + [None] * music_pack.MAX_SONGS)[:music_pack.MAX_SONGS]


def read_extras():
    """Your extra songs: a list of (artist, title, name, ext)."""
    return music_pack.read_extras(str(MUSIC_FILE))[0] if MUSIC_FILE.is_file() else []


def read_places():
    """Your menu and level music: {place: (name, ext or None)}."""
    return music_pack.read_places(str(MUSIC_FILE))[0] if MUSIC_FILE.is_file() else {}


PLACE_LABELS = {"menu": "Menus", "dunes": "Dunes levels", "forest": "Forest levels", "glacier": "Glacier levels",
                "indust": "Industrial levels", "swamp": "Swamp levels", "stadium": "Stadium"}


def music_file(name, ext):
    """The path of a song's file in the pack, or None."""
    return music_pack.find_song(str(MODS), name, ext)[0]


def music_entry(name, ext):
    path = music_file(name, ext)
    return {"name": name, "file": os.path.basename(path) if path else name + (ext or ""), "missing": path is None}


def read_order():
    return music_pack.read_order(str(MUSIC_FILE))[0] if MUSIC_FILE.is_file() else music_pack.ORDERS[0]


def list_music():
    songs, originals = read_music(), original_music()
    slots = []
    for i in range(music_pack.MAX_SONGS):
        song = songs[i]
        slots.append({"slot": i + 1, "original": originals[i] if i < len(originals) else None,
                      "mine": dict(artist=song[0], title=song[1], **music_entry(song[2], song[3])) if song else None})
    mine = read_places()
    places = [{"place": k, "label": PLACE_LABELS[k], "mine": music_entry(*mine[k]) if k in mine else None}
              for k in music_pack.PLACES]
    extras = [dict(artist=s[0], title=s[1], **music_entry(s[2], s[3])) for s in read_extras()]
    return {"slots": slots, "places": places, "extras": extras, "order": read_order(), "game": bool(originals), "folder": str(MUSIC_SONGS)}


def save_music(songs, places, extras, order=None):
    """Write music.txt, then the game's Music.xml for it with the same code as tools/music_pack.py."""
    order = order or read_order()
    while songs and songs[-1] is None:
        songs = songs[:-1]
    if not songs:
        MUSIC_XML.unlink(missing_ok=True)       # only ever written from music.txt, so the game's own is served again
    if not songs and not places and not extras and order == music_pack.ORDERS[0]:
        MUSIC_FILE.unlink(missing_ok=True)
        return
    MODS.mkdir(parents=True, exist_ok=True)
    lines = ["-" if s is None else "%s | %s | %s%s" % (s[0], s[1], s[2], s[3] or "") for s in songs]
    lines += ["+ %s | %s | %s%s" % (s[0], s[1], s[2], s[3] or "") for s in extras]
    lines += ["%s = %s%s" % (k, places[k][0], places[k][1] or "") for k in music_pack.PLACES if k in places]
    if order != music_pack.ORDERS[0]:
        lines.append("order = " + order)
    before = MUSIC_FILE.read_bytes() if MUSIC_FILE.is_file() else None
    MUSIC_FILE.write_text("# Written by the Studio's Music page. Artist | Title | file in Custom (\"-\" keeps the game's song);\n"
                          "# menu = file and the like replace menu and level music\n" + "\n".join(lines) + "\n", "utf-8")
    problems = music_pack.build(str(MODS), str(DISC / "Setup" / "Music.xml"))
    if problems:
        if before is None:                      # a refused list is not kept
            MUSIC_FILE.unlink()
        else:
            MUSIC_FILE.write_bytes(before)
        raise ValueError("; ".join(problems))


def set_music_order(order):
    if order not in music_pack.ORDERS:
        raise ValueError("there is no such order")
    save_music(read_music(), read_places(), read_extras(), order)
    return list_music()


def music_text(value, what):
    value = " ".join(str(value or "").replace("|", "/").split())
    if not value or len(value) > 60:
        raise ValueError("%s must be 1 to 60 characters" % what)
    return value


def music_slot(value):
    slot = int(value)
    if not 1 <= slot <= music_pack.MAX_SONGS:
        raise ValueError("there are %d song slots" % music_pack.MAX_SONGS)
    return slot - 1


def music_users(songs, places, extras):
    """Every (name, ext) that music.txt asks for."""
    return [(s[2], s[3]) for s in songs if s] + [(s[2], s[3]) for s in extras] + list(places.values())


def music_clean(songs, places, extras, old):
    """Delete a replaced song's file, unless a slot, extra song or place still uses it."""
    if not old:
        return
    path = music_file(*old)
    if path and not any(music_file(*u) == path for u in music_users(songs, places, extras)):
        Path(path).unlink(missing_ok=True)


def store_song(file_name, data, others, old):
    """Copy an uploaded song into Custom and return (name, ext). others: the (name, ext) of the other entries;
    old: what this entry held, whose file may be overwritten."""
    stem, ext = os.path.splitext(os.path.basename(str(file_name)))
    ext = ext.lower()
    if ext not in music_pack.KINDS:
        raise ValueError("the song must be a .wav, .ogg, .mp3 or .flac file")
    name = re.sub(r"[^A-Za-z0-9_-]+", "_", stem).strip("_")[:music_pack.MAX_NAME] or "song"

    def taken(n):
        # the game looks for <name>.wav before the other kinds, so a name may have one file only
        if any(u[0].lower() == n.lower() for u in others):
            return True
        return any((MUSIC_SONGS / (n + k)).exists() and not (old and old == (n, k) and k == ext)
                   for k in music_pack.KINDS)

    base, count = name, 1
    while taken(name):
        count += 1
        name = base[:music_pack.MAX_NAME - len(str(count)) - 1] + "_" + str(count)
    MUSIC_SONGS.mkdir(parents=True, exist_ok=True)
    target = MUSIC_SONGS / (name + ext)
    staged = MUSIC_SONGS / (name + ext + ".new")
    staged.write_bytes(data)
    problems = music_pack.check_wav(str(staged)) if ext == ".wav" else music_pack.check_compressed(str(staged), ext)
    if problems:
        staged.unlink(missing_ok=True)
        raise ValueError(problems[0].replace(str(staged), os.path.basename(str(file_name))))
    os.replace(staged, target)
    return name, ext


def set_music_song(slot, artist, title, file_name, data):
    """Put a song file in a slot (copied into the Custom folder) or, with no file, change the text of the slot's song."""
    index = music_slot(slot)
    artist, title = music_text(artist, "the artist"), music_text(title, "the title")
    songs, places, extras = read_music(), read_places(), read_extras()
    old = songs[index]
    if data is None:
        if not old:
            raise ValueError("choose a song file first")
        songs[index] = (artist, title, old[2], old[3])
        save_music(songs, places, extras)
        return list_music()
    held = (old[2], old[3]) if old else None
    others = music_users(songs[:index] + songs[index + 1:], places, extras)
    name, ext = store_song(file_name, data, others, held)
    songs[index] = (artist, title, name, ext)
    try:
        save_music(songs, places, extras)
    except ValueError:
        (MUSIC_SONGS / (name + ext)).unlink(missing_ok=True)
        raise
    music_clean(songs, places, extras, held)
    return list_music()


def music_extra(extras, value):
    """The position of the extra song with this name."""
    for i, song in enumerate(extras):
        if song[2] == value:
            return i
    raise ValueError("there is no such extra song")


def set_music_extra(name, artist, title, file_name, data):
    """With name None, add the file as a new extra song; else change that extra song's text (no file)."""
    artist, title = music_text(artist, "the artist"), music_text(title, "the title")
    songs, places, extras = read_music(), read_places(), read_extras()
    if name is not None:
        index = music_extra(extras, name)
        extras[index] = (artist, title, extras[index][2], extras[index][3])
        save_music(songs, places, extras)
        return list_music()
    if data is None:
        raise ValueError("choose a song file first")
    if len(extras) >= music_pack.MAX_EXTRAS:
        raise ValueError("the game takes %d extra songs" % music_pack.MAX_EXTRAS)
    stored, ext = store_song(file_name, data, music_users(songs, places, extras), None)
    extras.append((artist, title, stored, ext))
    try:
        save_music(songs, places, extras)
    except ValueError:
        (MUSIC_SONGS / (stored + ext)).unlink(missing_ok=True)
        raise
    return list_music()


def remove_music_extra(name):
    songs, places, extras = read_music(), read_places(), read_extras()
    old = extras.pop(music_extra(extras, name))
    save_music(songs, places, extras)
    music_clean(songs, places, extras, (old[2], old[3]))
    return list_music()


def music_place(value):
    if value not in music_pack.PLACES:
        raise ValueError("there is no such place")
    return value


def set_music_place(place, file_name, data):
    """Replace the menu's or a level's music with a song file."""
    place = music_place(place)
    if data is None:
        raise ValueError("choose a song file first")
    songs, places, extras = read_music(), read_places(), read_extras()
    old = places.pop(place, None)
    name, ext = store_song(file_name, data, music_users(songs, places, extras), old)
    places[place] = (name, ext)
    try:
        save_music(songs, places, extras)
    except ValueError:
        (MUSIC_SONGS / (name + ext)).unlink(missing_ok=True)
        raise
    music_clean(songs, places, extras, old)
    return list_music()


def reset_music_slot(slot):
    index = music_slot(slot)
    songs, places, extras = read_music(), read_places(), read_extras()
    old, songs[index] = songs[index], None
    save_music(songs, places, extras)
    music_clean(songs, places, extras, (old[2], old[3]) if old else None)
    return list_music()


def reset_music_place(place):
    songs, places, extras = read_music(), read_places(), read_extras()
    old = places.pop(music_place(place), None)
    save_music(songs, places, extras)
    music_clean(songs, places, extras, old)
    return list_music()


CARDS_SETUP = DISC / "Setup" / "VehicleSetup.xml"


def reset_vehicle(name):
    if name in read_parts():
        save_parts(name, {"reset": True})
    if name in read_tires():
        save_tires(name, {"reset": True})
    if name in read_engines():
        save_engine(name, {"reset": True})
    cards = read_cards()
    if cards.pop(name, None) is not None:
        CARD_FILE.write_text(json.dumps(cards, indent=1), "utf-8")
        write_cards()
    vehicle_path(name).unlink(missing_ok=True)
    lib.forget(LIBRARY, f"car/{name}/part")
    riders = read_riders()
    if riders.pop(name, None) is not None:
        RIDER_FILE.write_text(json.dumps(riders, indent=1), "utf-8")
    folder = MODS / "Cars" / name
    for path in (list(folder.glob("*.rom")) + list(folder.glob("*.shm")) + [folder / (name + ".pts")]) if folder.is_dir() else []:
        path.unlink(missing_ok=True)


def delete_model(name):
    own = models.custom_models(MODELS).get(name.lower())
    if not own:
        raise ValueError("only your own shapes can be deleted")
    for key in track_names() + [t["key"] for t in custom_tracks()]:
        target = Target(key)
        path = target.folder / row_path(target.base)
        if path.exists() and any(o["name"].lower() == name.lower() + ".clm"
                                 for o in track_data.objects(path.read_bytes())):
            where = target.custom["name"] if target.custom else key
            raise ValueError(f"still placed on {where}: remove it there first")
    shutil.rmtree(own["folder"])


def supply_track(target, only=None):
    """Make sure a changed track has the files of every object placed on it."""
    path = target.folder / row_path(target.base)
    if not path.exists():
        return
    names = {o["name"][:-4].lower() for o in track_data.objects(path.read_bytes())}
    if only is not None:
        names &= {only.lower()}
    if names:
        models.supply(DISC, MODELS, target.folder, environment(target.base), names)
    if only is None and target.custom:
        models.make_solid(DISC, target.folder, environment(target.base), names, target.custom.get("solid", []))


def set_solid(target, wanted):
    """Which of the passable models on this map are solid here; kept in track.json."""
    if not target.custom:
        raise ValueError("make your own track first: the originals stay as the game has them")
    passable = models.passable(DISC)
    chosen = sorted({str(n).lower() for n in wanted})
    unknown = [n for n in chosen if n not in passable]
    if unknown:
        raise ValueError(f"the game already gives {unknown[0]} its collision")
    record = TRACKS / target.custom["key"][1:] / "track.json"
    info = json.loads(record.read_text("utf-8"))
    info["solid"] = chosen
    record.write_text(json.dumps(info, indent=1) + "\n", "utf-8")
    target.custom["solid"] = chosen


def terrain_file(target):
    return TRACKS / target.custom["key"][1:] / "terrain.json"


def ground_file(target):
    """A large map's tiles (tiled.py), among the files the game reads."""
    return target.folder / "ground.tiles"


def large_ground(key):
    """The tile file of a custom track that has one."""
    if key not in [t["key"] for t in custom_tracks()]:
        raise ValueError("no such track")
    target = Target(key)
    if not ground_file(target).is_file():
        raise ValueError("this track has no large ground")
    return ground_file(target)


def read_tiles(key, query):
    """query: t=x.z,x.z of the tiles wanted."""
    words = [w for w in parse_qs(query).get("t", [""])[0].split(",") if w]
    if not 0 < len(words) <= 512:
        raise ValueError("ask for 1 to 512 tiles")
    return tiled.read(large_ground(key), [tuple(int(v) for v in w.split(".")) for w in words])


def write_tiles(key, changes):
    """changes["tiles"]: [{x, z, data: base64 of the tile's bytes}]"""
    changed = {(int(t["x"]), int(t["z"])): base64.b64decode(t["data"]) for t in changes["tiles"]}
    tiled.write(large_ground(key), changed)
    use_loose_files()
    return {"saved": len(changed)}


def build_large(target, size):
    """Rolling country of `size` metres: the tiles, and in place of the game's
    ground only the walls round the edge. The models and settings come from a
    small flat ground of our own, whose models then stand far underneath."""
    apply_terrain(target, blank_map.ground(256))
    loop = blank_map.loop_for(tiled.LOOP_SIZE)
    spec = tiled.spec(size)
    target.folder.mkdir(parents=True, exist_ok=True)
    tiled.create(ground_file(target), size, max(abs(p[0]) for p in loop.points),
                 max(abs(p[1]) for p in loop.points), blank_map.HEIGHT)
    target.write(kdt_path(target.base), tiled.walls(spec["x"], spec["z"], spec["size"]))
    row = bytearray((target.folder / row_path(target.base)).read_bytes())
    for item in track_data.objects(bytes(row)):
        if item["name"].startswith(terrain.PREFIX):
            item["position"][1] = -5000.0
            item["kind"] = "object"
            track_data.write_box(row, item)
    target.write(row_path(target.base), bytes(row))
    terrain_file(target).write_text(json.dumps(spec), "utf-8")


def edge_walls(target):
    """A large map's collision file is its edge walls. Maps made before they reached
    over the whole height range have low ones, which high ground goes over: put the
    present walls in. True if the file was rewritten."""
    spec = load_terrain(target)
    if not spec or not spec.get("tiled"):
        return False
    wanted = bytearray(tiled.walls(spec["x"], spec["z"], spec["size"]))
    row = target.find(row_path(target.base)).read_bytes()
    track_data.cover(wanted, [o["position"] for o in track_data.objects(row)])
    if target.find(kdt_path(target.base)).read_bytes() == bytes(wanted):
        return False
    target.write(kdt_path(target.base), wanted)
    return True


def set_roads(target, trails):
    """A large map's trails: kept in terrain.json, written beside its tiles for the game."""
    spec = load_terrain(target)
    if not spec or not spec.get("tiled"):
        raise ValueError("trails are for your own large maps")
    spec["roads"] = roads.check(trails, spec["x"], spec["z"], spec["size"])
    roads.write(target.folder / "ground.roads", spec["roads"])
    terrain_file(target).write_text(json.dumps(spec), "utf-8")


def load_terrain(target):
    if not target.custom or not terrain_file(target).exists():
        return None
    return json.loads(terrain_file(target).read_text("utf-8"))


# ---- the camera that flies over the track before the race -------------------------------
# The level's binary file (<Track>BIN.xml) holds camera objects of type 4: each starts
# at its position, moves to a path node and looks at a focus point. The same objects are in
# the readable <Track>.xml, which is how they are found; the numbers are then changed in the binary.
def intro_shots(base):
    """[{camera, node, focus, offsets}]: positions, and where each x, y, z sits in the binary."""
    text = (DISC / xml_path(base)).read_text("latin-1")
    binary = (DISC / bin_path(base)).read_bytes()
    objects = []
    for m in re.finditer(r"<Object(\d+) ([^>]*)>(.*?)</Object\1>", text, re.S):
        at = re.search(r'<Position X="([-\d.e+]+)" Y="([-\d.e+]+)" Z="([-\d.e+]+)"', m.group(3))
        if at:
            objects.append((dict(re.findall(r'(\w+)="([^"]*)"', m.group(2))), [float(v) for v in at.groups()]))
    nodes = {a["GUID"]: p for a, p in objects if a.get("ManipulatorType") == "Path Node"}
    focus = {a["mIndex"]: p for a, p in objects if a.get("ManipulatorType") == "Camera Focus Point"}

    def where(position):
        found = []
        for v in position:
            raw = struct.pack("<f", v)
            if binary.count(raw) != 1:
                return None
            found.append(binary.find(raw))
        return found
    shots = []
    for a, p in objects:
        if a.get("ManipulatorType") == "Camera" and a.get("CameraType") == "4":
            node, look = nodes.get(a.get("NextGUID")), focus.get(a.get("FocusIndex"))
            if node and look:
                spots = [where(p), where(node), where(look)]
                if all(spots):
                    shots.append({"camera": p, "node": node, "focus": look, "offsets": spots})
    return shots


def sink_extras(base, binary):
    """A blank map keeps the level's binary object file for its camera shots; the
    camera boxes (they steer the race camera) and bird places in it belong to the
    original ground, so they go far underneath."""
    text = (DISC / xml_path(base)).read_text("latin-1")
    for m in re.finditer(r"<Object(\d+) ([^>]*)>(.*?)</Object\1>", text, re.S):
        at = re.search(r'<Position X="([-\d.e+]+)" Y="([-\d.e+]+)" Z="([-\d.e+]+)"', m.group(3))
        if at and dict(re.findall(r'(\w+)="([^"]*)"', m.group(2))).get("ManipulatorType") in (
                "Camera Box", "Bird Roost", "Bird Trigger"):
            raw = struct.pack("<3f", *(float(v) for v in at.groups()))
            found = binary.find(raw)
            if found >= 0:
                struct.pack_into("<f", binary, found + 4, -20000.0)


def intro_state(target):
    """(the shots as they are now, as the game has them), or ([], []) where a track has none."""
    shots = intro_shots(target.base)
    original = [{k: s[k] for k in ("camera", "node", "focus")} for s in shots]
    kept = (target.custom or {}).get("intro")
    return (kept if kept and len(kept) == len(original) else original), original


def apply_intro(target, wanted):
    shots = intro_shots(target.base)
    if len(wanted) != len(shots):
        raise ValueError("this track has " + str(len(shots)) + " flyover shots")
    original = [{k: s[k] for k in ("camera", "node", "focus")} for s in shots]
    path = target.folder.parent / "track.json"
    info = json.loads(path.read_text("utf-8"))
    clean = [{k: [float(v) for v in w[k]] for k in ("camera", "node", "focus")} for w in wanted]
    for c in clean:
        if any(len(c[k]) != 3 for k in c) or any(abs(v) > 20000 for k in c for v in c[k]):
            raise ValueError("a flyover point needs three sensible numbers")
    binary = bytearray((DISC / bin_path(target.base)).read_bytes())
    target_file = target.folder / bin_path(target.base)
    blank = info.get("blank")
    if clean == original and not blank:
        info.pop("intro", None)
        target_file.unlink(missing_ok=True)
    else:
        if blank:
            sink_extras(target.base, binary)
        for shot, new in zip(shots, clean):
            for key, spots in zip(("camera", "node", "focus"), shot["offsets"]):
                for at, v in zip(spots, new[key]):
                    binary[at:at + 4] = struct.pack("<f", v)
        target.write(bin_path(target.base), bytes(binary))
        info["intro"] = clean
    path.write_text(json.dumps(info, indent=1), "utf-8")


def set_lighting(target, light):
    """Keep a track's lighting in its track.json."""
    path = target.folder.parent / "track.json"
    info = json.loads(path.read_text("utf-8"))
    tint = str(light.get("tint", "#ffffff"))
    if not re.fullmatch(r"#[0-9a-fA-F]{6}", tint):
        raise ValueError("lighting tint must look like #ff8040")
    sky = str(light.get("skyTint", "#ffffff"))
    if not re.fullmatch(r"#[0-9a-fA-F]{6}", sky):
        raise ValueError("lighting skyTint must look like #ff8040")
    info["lighting"] = {"tint": tint, "brightness": max(0.0, min(3.0, float(light.get("brightness", 1.0)))), "skyTint": sky}
    path.write_text(json.dumps(info, indent=1), "utf-8")


LAMPS_MOST = 64     # the game's own limit (src/render/vulkan/vk_renderer.h TRACK_LAMPS)


def clean_lamp(lamp):
    """A lamp's own settings, wherever it hangs."""
    colour = str(lamp.get("color", "#ffb060"))
    if not re.fullmatch(r"#[0-9a-fA-F]{6}", colour):
        raise ValueError("a lamp's colour must look like #ff8040")
    return {"color": colour, "radius": max(1.0, min(200.0, float(lamp.get("radius", 20)))),
            "intensity": max(0.0, min(8.0, float(lamp.get("intensity", 1))))}


def set_lights(target, lamps):
    """Keep a track's lamps (street lights) in its track.json; the game reads them from there."""
    if not isinstance(lamps, list) or len(lamps) > LAMPS_MOST:
        raise ValueError(f"a track can have up to {LAMPS_MOST} lamps")
    clean = [{**{k: round(float(lamp[k]), 2) for k in "xyz"}, **clean_lamp(lamp)} for lamp in lamps]
    path = target.folder.parent / "track.json"
    info = json.loads(path.read_text("utf-8"))
    if clean:
        info["lights"] = clean
    else:
        info.pop("lights", None)
    path.write_text(json.dumps(info, indent=1), "utf-8")


GATES_MOST = 64     # and of a challenge's checkpoints (src/decomp/challenges.h CHALLENGE_GATES)


def write_challenge(target):
    """What the game reads of a map's challenge, files/challenge.txt, out of its track.json."""
    info = json.loads((target.folder.parent / "track.json").read_text("utf-8"))
    dare, path = info.get("challenge"), target.folder / "challenge.txt"
    if not dare or dare["type"] not in ("hill", "death", "tower") or not dare["gates"] or info.get("mode") != "freestyle":
        path.unlink(missing_ok=True)
        return
    lines = [f"type {dare['type']}", f"time {dare['time']:g}"]
    if dare["type"] == "death":
        lines.append("add {:g} {:g} {:g}".format(*dare["add"]))
    if dare["type"] == "tower":
        lines.append("fall {:g} {:g}".format(*dare.get("fall", [5, 0])))
    lines.append("medals {:g} {:g} {:g}".format(*dare["medals"]))
    if dare.get("boost"):
        lines.append("boost {:g} {:g}".format(*dare["boost"]))
    lines += [f"prize {prize['medal']} {prize['kind']} {prize['name']}" for prize in dare.get("prizes", [])]
    lines += ["gate {:g} {:g} {:g} {:g} {:g}".format(*(round(v, 2) for v in gate[:5])) for gate in dare["gates"]]
    path.write_text("\n".join(lines) + "\n", "utf-8")


def set_challenge(target, dare):
    """A challenge on a free-roam map of your own: its kind, times, medals and checkpoints [x, y, z, reach, degrees]. {} takes it off."""
    if not target.custom or target.custom.get("mode") != "freestyle":
        raise ValueError("a challenge goes on your own freestyle maps")
    path = target.folder.parent / "track.json"
    info = json.loads(path.read_text("utf-8"))
    info.pop("challenge", None)
    if dare:
        if dare.get("type") not in ("", "hill", "death", "tower"):
            raise ValueError("a challenge is a hill climb, a death run or a tower")
        def numbers(values, count, most=1e5):
            values = [round(float(v), 2) for v in values]
            if len(values) != count or not all(abs(v) <= most for v in values):        # neither inf nor nan
                raise ValueError("a challenge's numbers must be numbers")
            return values
        gates = [numbers(gate, 5) for gate in dare.get("gates", [])]
        if len(gates) > GATES_MOST or any(gate[3] <= 0 for gate in gates):
            raise ValueError(f"a challenge can have up to {GATES_MOST} checkpoints, each with some reach")
        time, = numbers([dare.get("time", 60)], 1)
        info["challenge"] = {"type": dare["type"], "time": max(5.0, min(1800.0, time)), "add": numbers(dare.get("add", [10, 0.3, 1]), 3),
                             "medals": numbers(dare.get("medals", [0, 0, 0]), 3), "gates": gates}
        if dare["type"] == "tower":
            low, most = numbers(dare.get("fall", [5, 0]), 2)
            info["challenge"]["fall"] = [max(1.0, min(100.0, low)), int(max(0, min(999, most)))]
        if dare.get("boost"):
            info["challenge"]["boost"] = [max(0.5, min(60.0, v)) for v in numbers(dare["boost"], 2)]
        if dare.get("prizes"):
            info["challenge"]["prizes"] = [clean_prize(target, prize) for prize in dare["prizes"][:PRIZES_MOST]]
    path.write_text(json.dumps(info, indent=1), "utf-8")
    write_challenge(target)


PRIZES_MOST = 6     # src/decomp/challenges.h CHALLENGE_PRIZES


def clean_prize(target, prize):
    """What a medal (1 bronze to 3 gold) or a better one opens: a rider or vehicle that was added, or another map of your own by its folder."""
    medal, kind, name = prize.get("medal"), prize.get("kind"), prize.get("name")
    if medal not in (1, 2, 3) or kind not in ("rider", "vehicle", "map") or not isinstance(name, str) or not re.fullmatch(r"[^\x00-\x1f/\\]{1,63}", name):
        raise ValueError("a prize is a medal, and a rider, a vehicle or a map")
    if kind == "map" and name == target.folder.parent.name:
        raise ValueError("a map cannot be its own prize")
    return {"medal": medal, "kind": kind, "name": name}


def prize_choices(target):
    """What can be won: {kind: [[name in the files, name to show]]}. The game's own riders and vehicles have their own ways to be unlocked."""
    cards = read_cards()
    return {"rider": [[name, name.replace("_", " ")] for name in read_rider_copies()],
            "vehicle": [[name, cards.get(name, {}).get("name") or name] for name in read_extra()],
            "map": [[t["key"][1:], t["name"]] for t in custom_tracks() if t.get("mode") == "freestyle" and t["key"][1:] != target.folder.parent.name]}


def clear_results(target):
    """The best results of a map's challenge are gone, and with them its medals: what they opened has to be won again."""
    if not target.custom:
        raise ValueError("only your own maps have challenges")
    (MODS_HOME / "records" / f"{target.folder.parent.name}.challenge.txt").unlink(missing_ok=True)


def best_results(target):
    """The best results of a map's challenge, which the game keeps: [{value, medal, name}], best first."""
    path = MODS_HOME / "records" / f"{target.folder.parent.name}.challenge.txt"
    if not target.custom or not path.is_file():
        return []
    found = re.findall(r"^(\d+(?:\.\d+)?) ([0-3]) (.+)$", path.read_text("latin-1"), re.M)
    return [{"value": float(value), "medal": int(medal), "name": name.strip()} for value, medal, name in found]


def set_water(target, look):
    """The look of a track's own water, kept in its track.json."""
    path = target.folder.parent / "track.json"
    info = json.loads(path.read_text("utf-8"))
    info["water"] = water.look(look)
    path.write_text(json.dumps(info, indent=1), "utf-8")


def follow_water(target, ground_made=False, ground_back=False):
    """What the game's renderer and ground must know of the map's water and boost pads, after any change. True if the
    collision was written: ground under water drives as water (a large map's does by itself). ground_made: the
    collision is new and has the water in it; ground_back: it is the original track's again, and dry."""
    if not target.custom:
        return False
    row = target.find(row_path(target.base)).read_bytes()
    look = json.loads((target.folder.parent / "track.json").read_text("utf-8")).get("water")
    before = (target.folder / "water.txt").read_bytes() if (target.folder / "water.txt").is_file() else b""
    water.write(target.folder, row, look)
    after = (target.folder / "water.txt").read_bytes() if (target.folder / "water.txt").is_file() else b""
    if ground_made or (before == after and not ground_back) or ground_file(target).exists():
        return False
    found = water.sheets(row)
    if terrain_file(target).exists():
        spec = json.loads(terrain_file(target).read_text("utf-8"))
        target.write(kdt_path(target.base), terrain.collision(spec, terrain.texture_files(spec, DISC), found))
        return True
    kdt = bytearray(target.find(kdt_path(target.base)).read_bytes())
    if not water.wet(kdt, (DISC / kdt_path(target.base)).read_bytes(), found):
        return False
    target.write(kdt_path(target.base), kdt)
    return True


def apply_terrain(target, wanted):
    """wanted: a terrain description, or None to go back to the original ground."""
    if not target.custom:
        raise ValueError("make your own track first: originals keep their ground")
    base = target.base
    if ground_file(target).exists():
        raise ValueError("a large map keeps its ground: sculpt and paint it instead")
    disc_row = (DISC / row_path(base)).read_bytes()
    data = bytearray((target.folder / row_path(base)).read_bytes())
    had = terrain_file(target).exists()
    old = [o["at"] for o in track_data.objects(bytes(data)) if o["name"].startswith(terrain.PREFIX)]
    folder = target.folder / "Levels" / environment(base)
    for stale in list(folder.glob(f"Models/{terrain.PREFIX}*")) + list(folder.glob("Textures/mod_gr_*")) + list(folder.glob("Textures/mod_bk_*")):
        stale.unlink()
    if wanted is None:
        if had:
            track_data.restructure(data, [], old)
            terrain.restore_world(data, disc_row)
            terrain.sink_zones(data, False)
            target.write(row_path(base), data)
            target.write(kdt_path(base), (DISC / kdt_path(base)).read_bytes())
            terrain_file(target).unlink()
        return

    wanted = dict(wanted)
    baked = wanted.pop("bakes", None) or {}
    spec = terrain.check(wanted)
    textures = terrain.texture_files(spec, DISC)
    template = models.material_template(DISC)
    bakes = {}
    for key, text in baked.items():
        tx, ty = (int(v) for v in key.split(","))
        rgb = gzip.decompress(base64.b64decode(text))
        if not (0 <= tx < 8 and 0 <= ty < 8) or len(rgb) != terrain.BAKE * terrain.BAKE * 3:
            raise ValueError("a blended tile picture is the wrong size")
        bakes[(tx, ty)] = rgb
    if spec["blocky"]:
        bakes = {}
    spec_textures = len(textures)
    pieces = terrain.tiles(spec, template, textures, bakes, textures)
    far = terrain.mountains(spec, template)
    if far:
        pieces.append(far[:3])
        textures = textures + [(far[3][0], far[3][1], terrain.GROUND_TYPE)]
    (folder / "Models").mkdir(parents=True, exist_ok=True)
    (folder / "Textures").mkdir(parents=True, exist_ok=True)
    for name, _, rom in pieces:
        (folder / "Models" / (name + ".rom")).write_bytes(rom)
    for name, bog, _ in textures:
        if not any((DISC / "Levels" / e / "Textures" / (name + ".bog")).is_file()
                   for e in (environment(base), "Generic")):
            (folder / "Textures" / (name + ".bog")).write_bytes(bog)
    terrain.empty_world(data)
    terrain.sink_zones(data, True)
    added = [{"kind": "object", "model": True, "name": name + ".clm", "position": [x, 0.0, z],
              "size": [1, 1, 1], "rotation": [1, 0, 0, 0, 1, 0, 0, 0, 1]} for name, (x, z), _ in pieces]
    track_data.restructure(data, added, old)
    target.write(row_path(base), data)
    target.write(kdt_path(base), terrain.collision(spec, textures[:spec_textures], water.sheets(data)))
    terrain_file(target).write_text(json.dumps(spec), "utf-8")


def block(text, track):
    match = re.search(rf"<{track}\s.*?</{track}>", text, re.S)
    if not match:
        raise ValueError(f"{track} is not in Tracks.xml")
    return match


def setting_choices():
    """What each track setting can be, found from the 19 original tracks and the
    disc's files: {"pick": {key: [values]}, "hint": {key: [values seen]}}. "pick" is
    a closed list (files the game has, or the few words it uses); "hint" is the
    numbers the originals use, offered as suggestions."""
    text = (DISC / SETTINGS).read_text("latin-1")
    seen = {}
    for head in re.findall(r"<\w+ (mAvailable[^>]*)>", text):
        for key, value in re.findall(r'(\w+)="([^"]*)"', head):
            seen.setdefault(key, [])
            if value not in seen[key]:
                seen[key].append(value)

    def files(folder, pattern, strip, join=""):
        return sorted({join + p.stem if strip else join + p.name for p in (DISC / folder).glob(pattern)},
                      key=str.lower)

    pick = {}
    pick["mSkyFilename"] = ["SkyDomes" + chr(92) + n for n in files("SkyDomes", "*.rom", False)
                            if "cloud" not in n.lower()]
    pick["mMovingCloudsFilename"] = [""] + ["SkyDomes" + chr(92) + n for n in files("SkyDomes", "*.rom", False)]
    pick["mVehicleDirtTexture"] = files("Cars/Generic", "GEN_quad*.bog", True)
    for key in ("mTyreType", "mSunTexture"):
        pick[key] = seen.get(key, [])
    hint = {}
    for key, values in seen.items():
        if key in pick or key in ("mTrackName", "Checkpoints"):
            continue
        if set(values) <= {"0", "1"}:
            pick[key] = ["0", "1"]
        else:
            hint[key] = sorted(values, key=lambda v: (not v.replace(".", "", 1).lstrip("-").isdigit(),
                                                      float(v) if v.replace(".", "", 1).lstrip("-").isdigit() else 0, v))
    for key, values in pick.items():                # keep what a track already uses selectable
        for value in seen.get(key, []):
            if value.lower() not in [v.lower() for v in values]:
                values.append(value)
    for key, values in hint.items():                # 0 and 0.0 are one suggestion
        kept = {}
        for value in values:
            try:
                kept.setdefault(float(value), value)
            except ValueError:
                kept.setdefault(value, value)
        hint[key] = list(kept.values())
    return {"pick": pick, "hint": hint, "surfaces": list(terrain.SURFACES)}


def read_settings(text, track):
    body = block(text, track).group(0)
    head = body[:body.index(">")]
    settings = dict(re.findall(r'(\w+)="([^"]*)"', head))
    colours = {name: dict(re.findall(r'(\w)="([^"]*)"', rest))
               for name, rest in re.findall(r"<(m\w*Colour)\s([^>]*)/>", body)}
    return settings, colours


def write_settings(text, track, settings, colours):
    match = block(text, track)
    body = match.group(0)
    end = body.index(">")
    head = body[:end]
    for key, value in settings.items():
        if not re.fullmatch(r"\w+", key) or not re.fullmatch(r'[^"<>&\r\n]*', value):
            raise ValueError(f"setting not usable: {key}={value!r}")
        head = re.sub(rf'(\s{key}=)"[^"]*"', lambda m: f'{m.group(1)}"{value}"', head)
    body = head + body[end:]
    old = read_settings(text, track)[1]
    for name, channels in colours.items():
        values = {c: float(channels[c]) for c in "ARGB"}
        if name not in old or all(abs(float(old[name][c]) - v) < 1e-6 for c, v in values.items()):
            continue            # leave unchanged lines exactly as they were
        line = f"<{name} " + " ".join(f'{c}="{v}"' for c, v in values.items()) + "/>"
        body = re.sub(rf"<{re.escape(name)}\s[^>]*/>", lambda m: line, body)
    return text[:match.start()] + body + text[match.end():]


def put_block(text, slot, body):
    """Give a slot another track's settings block, keeping its own unlock flags."""
    old = block(text, slot)
    tag = re.match(r"<(\w+)", body).group(1)
    body = f"<{slot}" + body[len(tag) + 1:-len(tag) - 3] + f"</{slot}>"
    for key in ("mAvailable", "mAvailableForDemo"):
        value = re.search(rf'\s{key}="([^"]*)"', old.group(0)).group(1)
        body = re.sub(rf'(\s{key}=)"[^"]*"', lambda m: f'{m.group(1)}"{value}"', body, count=1)
    return text[:old.start()] + body + text[old.end():]


def arch_boxes(target, data):
    """The arches as editor boxes: rotation is how far each has been turned."""
    disc_row = (DISC / row_path(target.base)).read_bytes()
    disc_kdt = (DISC / kdt_path(target.base)).read_bytes()
    found, own = [], set()
    for number, arch in enumerate(track_data.arches(disc_row, disc_kdt)):
        middle, degrees = track_data.arch_state(disc_row, data, arch)
        cos, sin = math.cos(math.radians(degrees)), math.sin(math.radians(degrees))
        shape = []
        for i in arch["triangles"]:
            corners = track_data.corners_of(disc_kdt, i)
            shape.append([round(p[a] - arch["centre"][a], 2) for p in corners for a in (0, 2)])
            own.add(corners)
        found.append({"at": number, "name": f"Arch {number + 1}", "kind": "arch", "position": middle,
                      "size": arch["size"], "rotation": [cos, 0, -sin, 0, 1, 0, sin, 0, cos], "shape": shape})
    return found, own


def flat_area(corners):
    """A triangle's area seen from above."""
    a, b, c = corners
    return abs((b[0] - a[0]) * (c[2] - a[2]) - (c[0] - a[0]) * (b[2] - a[2])) / 2


def ai_line(target):
    """Where the computer riders will drive:
    [x, y, z, [next points], [room to each side]]."""
    path = target.find(aid_path(target.base))
    if not path.is_file():
        return []
    return [[*(round(v, 2) for v in position), following, [round(v, 2) for v in widths]]
            for position, following, widths in track_data.driving_line(path.read_bytes())]


def load(key):
    target = Target(key)
    data = target.find(row_path(target.base)).read_bytes()
    settings, colours = read_settings(target.find(SETTINGS).read_bytes().decode("latin-1"), target.slots[0])
    ground = load_terrain(target)
    arches, own = ([], set()) if ground else arch_boxes(target, data)
    # the arches' own surfaces are drawn with the arches, so that they move
    # also left out: the vast flat catch floor under some tracks, which would
    # colour everything around them
    drive = target.find(kdt_path(target.base)) if ground else DISC / kdt_path(target.base)
    # a large map's collision file is only its walls; its ground comes by tiles
    mesh = [t for t in ([] if ground and ground.get("tiled") else track_view.triangles(drive))
            if t[0] not in own and not (t[1][1] > 0.99 and flat_area(t[0]) > 10000)]
    mesh.sort(key=lambda t: max(p[1] for p in t[0]))          # lowest first, for painting
    boxes = [box for box in track_data.boxes(data) if box["position"][1] > -4000]   # not sunk
    for box in boxes:
        box["kind"] = track_data.kind(box["name"])
    boxes += [dict(item, kind="object") for item in track_data.objects(data)
              if not item["name"].startswith(terrain.PREFIX)
              and item["position"][1] > -4000]          # the one kept out of sight
    boxes += arches
    try:
        intro, intro_original = intro_state(target)
    except (OSError, ValueError, KeyError):
        intro, intro_original = [], []
    return {"boxes": boxes, "settings": settings, "colours": colours, "intro": intro,
            "introOriginal": intro_original, "custom": target.custom, "base": target.base, "modded": target.edited(),
            "env": environment(target.base), "terrain": ground,
            # your free-roam maps have no route: the line left in the files only places riders after a crash
            "line": [] if (target.custom or {}).get("mode") == "freestyle" else ai_line(target),
            "best": best_results(target), "canWin": prize_choices(target) if target.custom else None, "passable": sorted(models.passable(DISC)), "solid": (target.custom or {}).get("solid", []),
            "triangles": [[round(v, 1) for p in corners for v in p] for corners, _, _ in mesh],
            "shades": ["#" + track_view.shade(normal, kind).hex() for _, normal, kind in mesh]}


def cover_objects(target):
    """After any change: the collision file's outer box must hold every object,
    or the race freezes (track_data.cover). True if the file was rewritten."""
    row = target.find(row_path(target.base)).read_bytes()
    kdt = bytearray(target.find(kdt_path(target.base)).read_bytes())
    if not track_data.cover(kdt, [o["position"] for o in track_data.objects(row)]):
        return False
    target.write(kdt_path(target.base), kdt)
    return True


def use_loose_files():
    """The game only looks for loose files when user.xml says so, from start."""
    text = (GAME / "user.xml").read_text("latin-1")
    MODS.mkdir(parents=True, exist_ok=True)
    (MODS / "user.xml").write_text(text.replace('mUseArchive="1"', 'mUseArchive="0"'), "latin-1", newline="")


def save(key, changes):
    """changes: boxes (edited), added (copies), removed (offsets), settings, colours,
    terrain, line (the whole driving line, as ai_line() gives it)."""
    target = Target(key)
    base, done = target.base, []
    driving = None
    light = changes.get("lighting")
    if light is not None:
        if not target.custom:
            raise ValueError("make your own track first: only your own tracks can be relit")
        set_lighting(target, light)
        done.append("lighting")
    lamps = changes.get("lights")
    if lamps is not None:
        if not target.custom:
            raise ValueError("make your own track first: only your own tracks can have lamps")
        set_lights(target, lamps)
        done.append("lamps")
    if changes.get("water") is not None:
        if not target.custom:
            raise ValueError("make your own track first: only your own tracks can have water added")
        set_water(target, changes["water"])
        done.append("water")
    if changes.get("challenge") is not None:
        set_challenge(target, changes["challenge"])
        done.append("challenge")
    for box in [*changes.get("boxes", []), *changes.get("added", [])]:
        if box.get("kind") == "water":
            if not water.is_own(box["name"]) or min(box["size"]) <= 0:
                raise ValueError(f"not water: {box['name']!r}")
            box["rotation"] = water.upright(box["rotation"])
    if not target.custom and any(b.get("kind") == "water" for b in changes.get("added", [])):
        raise ValueError("make your own track first: only your own tracks can have water added")
    if "roads" in changes:
        if not target.custom:
            raise ValueError("trails are for your own large maps")
        set_roads(target, changes["roads"])
        done.append("trails")
    if "intro" in changes:
        if not target.custom:
            raise ValueError("make your own track first: only your own tracks have their own flyover")
        apply_intro(target, changes["intro"])
        done.append("intro")
    if "line" in changes:
        driving = track_data.make_driving_line(
            [([float(v) for v in p[:3]], [int(n) for n in p[3]], [float(v) for v in p[4]])
             for p in changes["line"]])
    data = bytearray(target.find(row_path(base)).read_bytes())
    before = bytes(data)
    moved = []
    for box in changes.get("boxes", []):
        if box.get("kind") == "arch":
            moved.append(box)
        else:
            track_data.write_box(data, box)
    if moved:
        disc_row = (DISC / row_path(base)).read_bytes()
        disc_kdt = (DISC / kdt_path(base)).read_bytes()
        kdt = bytearray(target.find(kdt_path(base)).read_bytes())
        old_kdt = bytes(kdt)
        arches = track_data.arches(disc_row, disc_kdt)
        for box in moved:
            if not 0 <= int(box["at"]) < len(arches):
                raise ValueError(f"no arch {box['name']}")
            position = [float(v) for v in box["position"]]
            degrees = math.degrees(math.atan2(box["rotation"][6], box["rotation"][8]))
            track_data.move_arch(disc_row, disc_kdt, data, kdt, arches[int(box["at"])], position, degrees)
        track_data.refit(kdt)
        if bytes(kdt) != old_kdt:
            target.write(kdt_path(base), kdt)
            done.append(str(kdt_path(base)))
    if "solid" in changes:
        set_solid(target, changes["solid"])
        done.append("collision")
    track_data.restructure(data, changes.get("added", []), changes.get("removed", []))
    if target.custom and terrain_file(target).exists():
        terrain.empty_world(data)       # ground saved by an older editor kept the sea and beach
    if bytes(data) != before:
        target.write(row_path(base), data)
        done.append(str(row_path(base)))
    if bytes(data) != before or "solid" in changes:
        supply_track(target)

    text = target.find(SETTINGS).read_bytes().decode("latin-1")
    new = write_settings(text, target.slots[0], changes.get("settings", {}), changes.get("colours", {}))
    if new != text:
        for slot in target.slots[1:]:
            new = put_block(new, slot, block(new, target.slots[0]).group(0))
        target.write(SETTINGS, new.encode("latin-1"))
        done.append(str(SETTINGS))
    if "terrain" in changes:
        apply_terrain(target, changes["terrain"])
        done.append("terrain")
    if follow_water(target, bool(changes.get("terrain")), "terrain" in changes) and str(kdt_path(base)) not in done:
        done.append(str(kdt_path(base)))
    if driving:
        target.write(aid_path(base), driving)
        done.append(str(aid_path(base)))
    if edge_walls(target) and str(kdt_path(base)) not in done:
        done.append(str(kdt_path(base)))
    if cover_objects(target) and str(kdt_path(base)) not in done:
        done.append(str(kdt_path(base)))
    if done:
        use_loose_files()
    return done


def clear_race(key):
    """Take the race off a freestyle map, as the game's own freestyle map has it: no checkpoints or start line, and
    an empty route in the settings. An inflatable arch is part of the scenery and stays."""
    target = Target(key)
    path = row_path(target.base)
    data = bytearray(target.find(path).read_bytes())
    gone = [b["at"] for b in track_data.boxes(bytes(data))
            if track_data.kind(b["name"]) in ("checkpoint", "start line")]
    if gone:
        track_data.restructure(data, [], gone)
        target.write(path, data)
    text = target.find(SETTINGS).read_bytes().decode("latin-1")
    for slot in target.slots:
        found = block(text, slot)
        if found:
            text = put_block(text, slot, re.sub(r'(\sCheckpoints=)"[^"]*"', r'\1""', found.group(0), count=1))
    target.write(SETTINGS, text.encode("latin-1"))


def new_track(name, mode, source):
    """A custom track starting as a copy of a track, original or custom."""
    name = " ".join(str(name).split())
    if not re.fullmatch(r"[A-Za-z0-9 '!&.,()\-]{1,32}", name):
        raise ValueError("name: 1 to 32 letters, digits, spaces and ' ! & . , ( ) -")
    if mode not in MODES:
        raise ValueError("mode must be race, freestyle or challenge")
    origin = Target(source)
    if origin.base not in MODES[mode]["from"]:
        raise ValueError(f"a {mode} track cannot start from {origin.base}")
    stem = re.sub(r"[^a-z0-9]+", "-", name.lower()).strip("-") or "track"
    folder, n = TRACKS / stem, 2
    while folder.exists() or BACKUPS.taken(folder.name):    # a deleted map keeps its name, so it can come back
        folder, n = TRACKS / f"{stem}-{n}", n + 1

    row = origin.find(row_path(origin.base)).read_bytes()
    kdt = origin.find(kdt_path(origin.base)).read_bytes()
    body = block(origin.find(SETTINGS).read_bytes().decode("latin-1"), origin.slots[0]).group(0)
    # the settings must name the track whose files they go with
    body = re.sub(r'(\smTrackName=)"[^"]*"', lambda m: f'{m.group(1)}"{origin.base}"', body, count=1)
    current = MODS / SETTINGS if (MODS / SETTINGS).exists() else DISC / SETTINGS
    text = current.read_bytes().decode("latin-1")
    for slot in MODES[mode]["slots"]:
        text = put_block(text, slot, body)

    folder.mkdir(parents=True)
    info = {"name": name, "mode": mode, "base": origin.base}
    for kept in ("lighting", "lights", "author", "about", "blank", "solid", "shadows", "water", "challenge"):         # what describes the map goes with its copy
        if origin.custom and origin.custom.get(kept):
            info[kept] = origin.custom[kept]
    (folder / "track.json").write_text(json.dumps(info, indent=1) + "\n", "utf-8")
    key = "@" + folder.name
    target = Target(key)
    if origin.custom and origin.custom.get("intro"):
        try:
            apply_intro(target, origin.custom["intro"])
        except (OSError, ValueError, KeyError):
            pass
    target.write(row_path(origin.base), row)
    target.write(kdt_path(origin.base), kdt)
    target.write(SETTINGS, text.encode("latin-1"))
    if origin.find(aid_path(origin.base)).is_file():
        target.write(aid_path(origin.base), origin.find(aid_path(origin.base)).read_bytes())
    if origin.custom and terrain_file(origin).exists():
        shutil.copy2(terrain_file(origin), terrain_file(target))
        shutil.copytree(origin.folder / "Levels" / environment(origin.base),
                        target.folder / "Levels" / environment(origin.base), dirs_exist_ok=True)
    if origin.custom and ground_file(origin).exists():
        shutil.copy2(ground_file(origin), ground_file(target))
        for beside in ("ground.roads", "ground.shadow"):
            if (origin.folder / beside).exists():
                shutil.copy2(origin.folder / beside, target.folder / beside)
    if mode == "freestyle":
        clear_race(key)
        write_challenge(target)
    follow_water(target, True)          # its collision was copied, wet or dry
    supply_track(target)
    use_loose_files()
    return key          # no picture is copied: the editor makes the new track its own


def blank_track(name, mode, size, sky):
    """A custom track with nothing of the original: flat ground of its own, a
    start, checkpoints and a driving line on a loop, under the chosen sky. The
    textures and settings come from BLANK_BASE."""
    size = int(size)
    large = size in tiled.SIZES
    if not large and size not in terrain.SIZES:
        raise ValueError(f"size must be one of {terrain.SIZES + tiled.SIZES}")
    if mode not in ("race", "freestyle"):
        raise ValueError("a blank map is a race or a freestyle map")
    if sky not in setting_choices()["pick"]["mSkyFilename"]:
        raise ValueError("unknown sky")
    base = BLANK_BASE
    disc_row = (DISC / row_path(base)).read_bytes()
    # on a large map the race is a 1 km blank map's, in the middle of the country
    course = tiled.LOOP_SIZE if large else size
    moved, removed = blank_map.layout(track_data.boxes(disc_row), course, walls=mode == "race")
    removed += [o["at"] for o in track_data.objects(disc_row)]
    key = new_track(name, mode, base)
    target = Target(key)
    record = TRACKS / key[1:] / "track.json"
    info = json.loads(record.read_text("utf-8"))
    info["blank"] = True
    record.write_text(json.dumps(info, indent=1) + "\n", "utf-8")
    # start from the disc's files, not from an edit of the base track in mods
    data = bytearray(disc_row)
    for box in moved:
        track_data.write_box(data, box)
    track_data.restructure(data, [], removed)
    target.write(row_path(base), data)
    loop = blank_map.loop_for(course)
    text = target.find(SETTINGS).read_bytes().decode("latin-1")
    wanted = {"mSkyFilename": sky, "mMovingCloudsFilename": "", "mUseNinjaOcclusion": "0",
              "mLength": str(round(loop.length))}
    new = write_settings(text, target.slots[0], wanted, {})
    for slot in target.slots[1:]:
        new = put_block(new, slot, block(new, target.slots[0]).group(0))
    target.write(SETTINGS, new.encode("latin-1"))
    if large:
        build_large(target, size)
    else:
        apply_terrain(target, blank_map.ground(size))
    target.write(aid_path(base), track_data.make_driving_line(blank_map.driving_line(course)))
    shots = intro_shots(base)
    if shots:
        apply_intro(target, blank_map.flyover(course, len(shots)))
    cover_objects(target)
    if mode == "freestyle":
        clear_race(key)             # the blank map was laid out from a race's boxes
    supply_track(target)
    use_loose_files()
    return key


def picture_path(name):
    return Path("FrontEnd") / f"{name}.bog"


def set_picture(key, bog, field="picture"):
    """A picture of your own track: "picture" is the game's track card, "icon" the
    small one in the Track Select strip. Each gets its own name, as the game keeps
    textures it has loaded by name. No picture (None) takes it away."""
    target = Target(key)
    if not target.custom:
        raise ValueError("only your own tracks have a picture")
    record = TRACKS / key[1:] / "track.json"
    info = json.loads(record.read_text("utf-8"))
    if info.get(field):
        (target.folder / picture_path(info.pop(field))).unlink(missing_ok=True)
    if bog:
        info[field] = f"mod_{'pic' if field == 'picture' else field}_{zlib.crc32(bog):08x}"
        target.write(picture_path(info[field]), bog)
    record.write_text(json.dumps(info, indent=1) + "\n", "utf-8")


def picture_png(key, field="picture"):
    target = Target(key)
    name = target.custom.get(field) if target.custom else None
    if not name:
        raise ValueError("no picture")
    return png(*decode_texture((target.folder / picture_path(name)).read_bytes()))


def set_shadows(key, changes):
    """Whether your own ground has cast shadows, and for a large map what its
    objects shade: ground.shadow, "QSHD", a side and side x side bytes, which the
    game adds the hills to. A small map's are painted into its ground pictures."""
    target = Target(key)
    if not target.custom:
        raise ValueError("only your own tracks have shadows")
    record = TRACKS / key[1:] / "track.json"
    info = json.loads(record.read_text("utf-8"))
    info["shadows"] = bool(changes.get("on"))
    shadow = target.folder / "ground.shadow"
    if info["shadows"] and changes.get("data"):
        size = int(changes["size"])
        data = gzip.decompress(base64.b64decode(changes["data"]))
        if not 64 <= size <= 4096 or size & (size - 1) or len(data) != size * size:
            raise ValueError("the shadows are the wrong size")
        shadow.write_bytes(b"QSHD" + struct.pack("<I", size) + data)
    else:
        shadow.unlink(missing_ok=True)
    record.write_text(json.dumps(info, indent=1) + "\n", "utf-8")


def tidy():
    """Remove emptied folders, and the loose-file switch once no mod is left."""
    if not MODS.exists():
        return
    for folder in sorted((p for p in MODS.rglob("*") if p.is_dir()), reverse=True):
        if not any(folder.iterdir()):
            folder.rmdir()
    if [p.name for p in MODS.iterdir()] == ["user.xml"] and not custom_tracks():
        (MODS / "user.xml").unlink()
        MODS.rmdir()


def revert(key):
    """Undo the changes to an original track."""
    target = Target(key)
    if target.custom:
        raise ValueError("delete a custom track instead")
    (MODS / row_path(key)).unlink(missing_ok=True)
    (MODS / kdt_path(key)).unlink(missing_ok=True)
    (MODS / aid_path(key)).unlink(missing_ok=True)
    modded = MODS / SETTINGS
    if modded.exists():
        original = (DISC / SETTINGS).read_bytes().decode("latin-1")
        text = modded.read_bytes().decode("latin-1")
        match = block(text, key)
        text = text[:match.start()] + block(original, key).group(0) + text[match.end():]
        if text == original:
            modded.unlink()
        else:
            modded.write_bytes(text.encode("latin-1"))
    tidy()


def rename(key, name):
    target = Target(key)
    if not target.custom:
        raise ValueError("only your own tracks can be renamed")
    name = " ".join(str(name).split())
    if not re.fullmatch(r"[A-Za-z0-9 '!&.,()\-]{1,32}", name):
        raise ValueError("name: 1 to 32 letters, digits, spaces and ' ! & . , ( ) -")
    path = target.folder.parent / "track.json"
    info = json.loads(path.read_text("utf-8"))
    info["name"] = name
    path.write_text(json.dumps(info, indent=1) + "\n", "utf-8")


def delete(key):
    if not Target(key).custom:
        raise ValueError("only custom tracks can be deleted")
    BACKUPS.keep(key[1:], "Before deleting")
    shutil.rmtree(TRACKS / key[1:])
    if not any(TRACKS.iterdir()):
        TRACKS.rmdir()
    tidy()


def restore(folder, version):
    BACKUPS.restore(folder, version)
    use_loose_files()                   # deleting the last map turned them off
    return "@" + folder


class Server(ThreadingHTTPServer):
    allow_reuse_address = False         # on Windows, reuse lets two editors share a port
    request_queue_size = 128            # a page asks for dozens of files at once; Windows refuses what does not fit, and the page stays blank


class Handler(BaseHTTPRequestHandler):
    def reply(self, body, kind="application/json", status=200):
        if self.command == "POST" and status == 200:
            sync_copies()                   # a save may have removed a file a copy still needs
        data = body if isinstance(body, bytes) else json.dumps(body).encode()
        self.send_response(status)
        self.send_header("Content-Type", kind)
        self.send_header("Content-Length", str(len(data)))
        self.send_header("Cache-Control", "no-store")
        self.end_headers()
        self.wfile.write(data)

    def reply_audio(self, data, kind):
        """A song, whole or the part asked for: a player needs parts to jump about in it."""
        first, last, status = 0, len(data) - 1, 200
        asked = re.fullmatch(r"bytes=(\d*)-(\d*)", self.headers.get("Range") or "")
        if asked and (asked[1] or asked[2]):
            first = int(asked[1]) if asked[1] else max(0, len(data) - int(asked[2]))
            last = min(int(asked[2]), last) if asked[1] and asked[2] else last
            if first > last:
                return self.reply({"error": "no such part"}, status=416)
            status = 206
        self.send_response(status)
        self.send_header("Content-Type", kind)
        self.send_header("Content-Length", str(last - first + 1))
        self.send_header("Accept-Ranges", "bytes")
        if status == 206:
            self.send_header("Content-Range", "bytes %d-%d/%d" % (first, last, len(data)))
        self.send_header("Cache-Control", "no-store")
        self.end_headers()
        try:
            self.wfile.write(data[first:last + 1])
        except (BrokenPipeError, ConnectionError):
            pass                                    # the player stopped listening

    def local(self):
        """Refuse requests made by other web sites through your browser."""
        hosts = (f"127.0.0.1:{PORT}", f"localhost:{PORT}")
        origin = self.headers.get("Origin")
        return self.headers.get("Host") in hosts and (not origin or origin.split("//")[-1] in hosts)

    def key(self, prefix):
        """The track named in the address, if it is one that exists."""
        # a picture's address has a tag; the browser writes a space as %20
        name = unquote(self.path[len(prefix):].split("?")[0])
        known = track_names() + [t["key"] for t in custom_tracks()]
        return name if self.path.startswith(prefix) and name in known else None

    def do_GET(self):
        if not self.local():
            return self.reply({"error": "refused"}, status=403)
        if self.path == "/":
            return self.reply(PAGE.read_bytes(), "text/html; charset=utf-8")
        if self.path == "/library":
            return self.reply(LIBRARY_PAGE.read_bytes(), "text/html; charset=utf-8")
        if self.path in ("/vehicles", "/riders", "/music", "/sounds"):   # one page, four sections
            return self.reply(VEHICLE_PAGE.read_bytes(), "text/html; charset=utf-8")
        if self.path == "/shell.js":
            return self.reply(SHELL_SCRIPT.read_bytes(), "text/javascript; charset=utf-8")
        if self.path == "/libpick.js":
            return self.reply(PICK_SCRIPT.read_bytes(), "text/javascript; charset=utf-8")
        if self.path == "/workshop.js":
            return self.reply(WORKSHOP_SCRIPT.read_bytes(), "text/javascript; charset=utf-8")
        if self.path == "/posing.js":
            return self.reply(POSING_SCRIPT.read_bytes(), "text/javascript; charset=utf-8")
        if self.path == "/moves.js":
            return self.reply(MOVES_SCRIPT.read_bytes(), "text/javascript; charset=utf-8")
        if self.path == "/undo.js":
            return self.reply(UNDO_SCRIPT.read_bytes(), "text/javascript; charset=utf-8")
        if self.path == "/sounds.js":
            return self.reply(SOUNDS_SCRIPT.read_bytes(), "text/javascript; charset=utf-8")
        if self.path == "/engine.js":
            return self.reply(ENGINE_PAGE.read_bytes(), "text/javascript; charset=utf-8")
        if self.path == "/engine_sound.js":
            return self.reply(ENGINE_SCRIPT.read_bytes(), "text/javascript; charset=utf-8")
        if self.path == "/riders.js":
            return self.reply(RIDERS_SCRIPT.read_bytes(), "text/javascript; charset=utf-8")
        if self.path == "/editor3d.js":
            return self.reply(SCRIPT.read_bytes(), "text/javascript; charset=utf-8")
        if self.path == "/tiled.js":
            return self.reply(TILED_SCRIPT.read_bytes(), "text/javascript; charset=utf-8")
        if self.path == "/roads.js":
            return self.reply(ROADS_SCRIPT.read_bytes(), "text/javascript; charset=utf-8")
        if self.path == "/profile.js":
            return self.reply(PROFILE_SCRIPT.read_bytes(), "text/javascript; charset=utf-8")
        if self.path == "/shape.js":
            return self.reply(SHAPE_SCRIPT.read_bytes(), "text/javascript; charset=utf-8")
        if self.path in MAKER_SCRIPTS:
            return self.reply(MAKER_SCRIPTS[self.path].read_bytes(), "text/javascript; charset=utf-8")
        if self.path == "/course.js":
            return self.reply(COURSE_SCRIPT.read_bytes(), "text/javascript; charset=utf-8")
        if self.path == "/water.js":
            return self.reply(WATER_SCRIPT.read_bytes(), "text/javascript; charset=utf-8")
        if self.path == "/layers.js":
            return self.reply(LAYERS_SCRIPT.read_bytes(), "text/javascript; charset=utf-8")
        if self.path == "/challenge.js":
            return self.reply(CHALLENGE_SCRIPT.read_bytes(), "text/javascript; charset=utf-8")
        if self.path == "/lamps.js":
            return self.reply(LAMPS_SCRIPT.read_bytes(), "text/javascript; charset=utf-8")
        if self.path == "/api/choices":
            return self.reply(setting_choices())
        if self.path == "/api/tracks":
            return self.reply({"original": track_names(), "custom": custom_tracks(),
                               "modes": {mode: rules["from"] for mode, rules in MODES.items()}})
        if self.path == "/api/deleted":
            return self.reply({"deleted": BACKUPS.deleted()})
        if (self.key("/api/versions/") or "").startswith("@"):
            return self.reply({"versions": BACKUPS.listing(self.key("/api/versions/")[1:])})
        if self.key("/api/track/"):
            return self.reply(load(self.key("/api/track/")))
        try:
            if self.path.startswith("/api/tiles/"):
                path, _, query = self.path[len("/api/tiles/"):].partition("?")
                name, _, what = unquote(path).partition("/")
                if what == "overview":
                    return self.reply(tiled.overview(large_ground(name)), "application/octet-stream")
                return self.reply(read_tiles(name, query), "application/octet-stream")
            if self.path == "/api/prefabs":
                return self.reply({"prefabs": list_prefabs()})
            if self.path == "/api/vehicles":
                return self.reply({"vehicles": list_vehicles()})
            if self.path == "/api/riders":
                return self.reply(list_riders())
            if self.path == "/api/rider-maker":
                return self.reply(rider_choices())
            if self.path.startswith("/api/rider-skin-png/"):
                who, _, stem = self.path[len("/api/rider-skin-png/"):].split("?")[0].partition("/")
                return self.reply(skin_png(unquote(who), unquote(stem)), "image/png")
            if self.path.startswith("/api/rider-view/"):
                return self.reply(rider_view(unquote(self.path[len("/api/rider-view/"):].split("?")[0])))
            if self.path.startswith("/api/rider-tex/"):
                who, _, stem = self.path[len("/api/rider-tex/"):].split("?")[0].partition("/")
                return self.reply(rider_texture(unquote(who), unquote(stem)), "image/png")
            if self.path.startswith("/api/rider-icon-png/"):
                return self.reply(rider_icon_png(unquote(self.path[len("/api/rider-icon-png/"):].split("?")[0])), "image/png")
            if self.path == "/api/sounds":
                return self.reply(sounds_info())
            if self.path.startswith("/api/sound/"):          # <bank>/<n>, ?original for the game's
                where, _, query = self.path[len("/api/sound/"):].partition("?")
                bank, _, n = where.partition("/")
                return self.reply_audio(sound_wav(bank, n, "original" in query.split("&")), AUDIO_KINDS[".wav"])
            if self.path == "/api/music":
                return self.reply(list_music())
            if self.path.startswith("/api/music-play/"):
                return self.reply_audio(*music_play(unquote(self.path[len("/api/music-play/"):].split("?")[0])))
            if self.path.startswith("/api/vehicle/"):
                return self.reply(load_vehicle(unquote(self.path[len("/api/vehicle/"):])))
            if self.path.startswith("/api/layout/"):
                return self.reply(vehicle_layout(unquote(self.path[len("/api/layout/"):])))
            if self.path == "/api/pose" or self.path.startswith("/api/pose?"):
                q = parse_qs(urlsplit(self.path).query)
                return self.reply(pose_info(q.get("vehicle", [""])[0], q.get("file", [""])[0] or None))
            if self.path == "/api/rider-mannequin.obj":
                return self.reply(rider_mannequin().encode(), "text/plain")
            if self.path == "/api/rider-model":
                return self.reply(rider_model())
            if self.path == "/api/anims" or self.path.startswith("/api/anims?"):
                return self.reply(anim_list(parse_qs(urlsplit(self.path).query).get("vehicle", [""])[0]))
            if self.path == "/api/moves" or self.path.startswith("/api/moves?"):
                return self.reply(moves_info(parse_qs(urlsplit(self.path).query).get("vehicle", [""])[0]))
            if self.path.startswith("/api/move-from?"):
                q = parse_qs(urlsplit(self.path).query)
                return self.reply(move_from(q.get("name", [""])[0], q.get("vehicle", [""])[0]))
            if self.path == "/api/wheels":
                return self.reply(wheels_info())
            if self.path == "/api/game-wheels":
                return self.reply(shared_wheels())
            if self.path.startswith("/api/tires/"):
                return self.reply(tires_info(unquote(self.path[len("/api/tires/"):])))
            if self.path.startswith("/api/engine/"):
                return self.reply(engine_info(unquote(self.path[len("/api/engine/"):])))
            if self.path.startswith("/api/parts/"):
                return self.reply(parts_info(unquote(self.path[len("/api/parts/"):])))
            if self.path.startswith("/api/kits/"):
                return self.reply(kits_info(unquote(self.path[len("/api/kits/"):])))
            if self.path.split("?")[0] == "/api/wheel-picture.png":
                return self.reply(tyre_png(), "image/png")
            if self.path.startswith("/api/export/"):
                words = [unquote(w) for w in self.path[len("/api/export/"):].split("?")[0].split("/")]
                if words[0] == "wheel" and len(words) == 2:
                    return self.reply(export_wheel(words[1]), "application/zip")
                if words[0] == "vehicle" and len(words) == 2:
                    return self.reply(export_parts(words[1]), "application/zip")
                if words[0] == "part" and len(words) == 3:
                    return self.reply(export_parts(words[1], words[2]), "application/zip")
            if self.path.startswith("/api/model/"):
                return self.reply(vehicle_model(unquote(self.path[len("/api/model/"):])))
            if self.path.startswith("/api/tex/"):
                n, _, t = unquote(self.path[len("/api/tex/"):].split("?")[0]).partition("/")
                return self.reply(vehicle_texture(n, t), "image/png")
            if self.path.startswith("/api/paint-png/"):
                return self.reply(paint_png(unquote(self.path[len("/api/paint-png/"):].split("?")[0])), "image/png")
            if self.path.startswith("/api/paint/"):
                return self.reply(paint_info(unquote(self.path[len("/api/paint/"):])))
            if self.path.startswith("/api/card/"):
                return self.reply(vehicle_card(unquote(self.path[len("/api/card/"):])))
            if self.path == "/api/library-names":
                return self.reply(library_names())
            if self.path == "/api/library":
                return self.reply({"items": library_list(), "textures": list(game_textures())})
            if self.path.startswith("/api/library-mesh/"):
                return self.reply(library_preview(unquote(self.path[len("/api/library-mesh/"):])))
            if self.path.startswith("/api/library-file/"):
                item = lib.get(LIBRARY, unquote(self.path[len("/api/library-file/"):].split("?")[0]))
                if item["kind"] == "song":
                    return self.reply_audio(item["path"].read_bytes(), AUDIO_KINDS[item["path"].suffix])
                kind = {".png": "image/png", ".jpg": "image/jpeg", ".jpeg": "image/jpeg"}.get(
                    item["path"].suffix, "application/octet-stream")
                return self.reply(item["path"].read_bytes(), kind)
            if self.path == "/api/models":
                return self.reply({"models": library(), "shapes": models.SHAPES,
                                   "textures": list(game_textures())})
            if self.path.startswith("/api/png/"):
                words = unquote(self.path[len("/api/png/"):]).split("/")
                path = find_texture(words[0], words[1], words[2] if len(words) > 2 else None)
                return self.reply(png(*decode_texture(path.read_bytes())), "image/png")
            if self.path.startswith("/api/mesh/"):
                return self.reply(model_mesh(unquote(self.path[len("/api/mesh/"):])))
            if self.path.startswith("/api/sky/"):
                return self.reply(sky_mesh(unquote(self.path[len("/api/sky/"):])))
            if self.path.startswith("/api/world/"):
                name = unquote(self.path[len("/api/world/"):])
                return self.reply(world_mesh(name))
            if self.key("/api/picture/"):
                return self.reply(picture_png(self.key("/api/picture/")), "image/png")
            if self.key("/api/icon/"):
                return self.reply(picture_png(self.key("/api/icon/"), "icon"), "image/png")
        except (ValueError, KeyError, OSError, struct.error) as error:
            return self.reply({"error": str(error)}, status=400)
        return self.reply({"error": "not found"}, status=404)

    def do_POST(self):
        if not self.local() or self.headers.get("Content-Type") != "application/json":
            return self.reply({"error": "refused"}, status=403)
        try:
            length = int(self.headers.get("Content-Length", 0))
            if length > (MUSIC_UPLOAD_LIMIT if self.path in ("/api/music-song", "/api/library-add") else TRACK_UPLOAD_LIMIT if self.path.startswith("/api/track/") else 32 << 20):
                return self.reply({"error": "too large"}, status=400)
            changes = json.loads(self.rfile.read(length) or b"{}")
            if self.path == "/api/library-add":
                return self.reply(library_add(changes["name"], str(changes["file"]),
                                              base64.b64decode(changes["data"]), bool(changes.get("replace"))))
            if self.path == "/api/library-apply":
                return self.reply(library_apply(changes))
            if self.path == "/api/library-use":
                return self.reply({"name": library_use(changes)})
            if self.path == "/api/library-delete":
                return self.reply(library_delete(str(changes["name"])))
            if self.path == "/api/pads":
                return self.reply({"made": water.make_pads(DISC, MODELS)})
            if self.path == "/api/world":
                return self.reply({"made": world_pieces.make(DISC, MODELS, changes.get("course") is True)})
            if self.path == "/api/model":
                return self.reply({"name": new_model(changes)})
            if self.path == "/api/prefab":
                return self.reply({"name": save_prefab(changes["name"], changes["items"])})
            if self.path == "/api/delete-prefab":
                delete_prefab(changes["name"])
                return self.reply({"deleted": True})
            if self.path == "/api/delete-model":
                delete_model(str(changes["name"]))
                return self.reply({"deleted": True})
            if self.path == "/api/play":
                return self.reply(request_play(str(changes["key"]), changes.get("grid")))
            if self.path.startswith("/api/vehicle/"):
                return self.reply(save_vehicle(unquote(self.path[len("/api/vehicle/"):]), changes["items"]))
            if self.path.startswith("/api/layout/"):
                return self.reply(save_layout(unquote(self.path[len("/api/layout/"):]), changes["points"]))
            if self.path.startswith("/api/import-mesh/"):
                return self.reply(import_mesh(unquote(self.path[len("/api/import-mesh/"):]), changes["part"],
                                              changes["file"], base64.b64decode(changes["data"]),
                                              changes.get("scale", 1), changes.get("offset", [0, 0, 0])))
            if self.path == "/api/wheels":
                return self.reply(import_wheel(changes))
            if self.path == "/api/tires-preview":
                return self.reply(tires_preview(changes))
            if self.path.startswith("/api/tires/"):
                return self.reply(save_tires(unquote(self.path[len("/api/tires/"):]), changes))
            if self.path.startswith("/api/engine/"):
                return self.reply(save_engine(unquote(self.path[len("/api/engine/"):]), changes))
            if self.path == "/api/parts-preview":
                return self.reply(parts_preview(changes))
            if self.path == "/api/part-model":
                return self.reply(remove_part_model(str(changes["remove"])) if changes.get("remove") else add_part_model(changes))
            if self.path == "/api/my-part":
                return self.reply(keep_part(changes))
            if self.path == "/api/vehicle-new":
                return self.reply(new_vehicle(changes))
            if self.path.startswith("/api/parts/"):
                return self.reply(save_parts(unquote(self.path[len("/api/parts/"):]), changes))
            if self.path == "/api/wheel-picture":
                return self.reply(tyre_picture(changes))
            if self.path == "/api/pose":
                return self.reply(pose_reset(changes.get("vehicle"), changes.get("file")) if changes.get("reset") else pose_save(changes))
            if self.path == "/api/moves":
                return self.reply(move_save(changes))
            if self.path.startswith("/api/ride/"):
                return self.reply(request_ride(unquote(self.path[len("/api/ride/"):])))
            if self.path.startswith("/api/drive/"):
                return self.reply(request_drive(unquote(self.path[len("/api/drive/"):]), changes.get("show")))
            if self.path.startswith("/api/rider/"):
                return self.reply(set_rider(unquote(self.path[len("/api/rider/"):]), changes["offset"]))
            if self.path.startswith("/api/paint/"):
                return self.reply(paint_save(unquote(self.path[len("/api/paint/"):]), changes))
            if self.path.startswith("/api/card/"):
                return self.reply(save_card(unquote(self.path[len("/api/card/"):]), changes))
            if self.path == "/api/swap-part":
                return self.reply(swap_part(str(changes["name"]), str(changes["part"]), str(changes.get("source") or "")))
            if self.path.startswith("/api/vehicle-reset/"):
                reset_vehicle(unquote(self.path[len("/api/vehicle-reset/"):]))
                sync_copies()
                return self.reply({"reset": True})
            if self.path == "/api/vehicle-copy":
                return self.reply(copy_vehicle(str(changes["base"]), changes["name"]))
            if self.path.startswith("/api/vehicle-delete/"):
                return self.reply(delete_copy(unquote(self.path[len("/api/vehicle-delete/"):])))
            if self.path == "/api/sound":
                return self.reply(set_sound(changes))
            if self.path == "/api/music-song":
                if changes.get("library"):
                    changes = music_from_library(changes)
                elif changes.get("data"):
                    changes["data"] = base64.b64decode(changes["data"])
                file_name, data = changes.get("file", ""), changes.get("data") or None
                if "place" in changes:
                    return self.reply(set_music_place(changes["place"], file_name, data))
                if "extra" in changes:
                    return self.reply(set_music_extra(changes["extra"], changes.get("artist"), changes.get("title"),
                                                      file_name, data))
                return self.reply(set_music_song(changes["slot"], changes.get("artist"), changes.get("title"),
                                                 file_name, data))
            if self.path == "/api/music-order":
                return self.reply(set_music_order(changes.get("order")))
            if self.path == "/api/music-reset":
                if "extra" in changes:
                    return self.reply(remove_music_extra(changes["extra"]))
                return self.reply(reset_music_place(changes["place"]) if "place" in changes
                                  else reset_music_slot(changes["slot"]))
            if self.path.startswith("/api/rider-shape/"):
                return self.reply(import_rider_shape(unquote(self.path[len("/api/rider-shape/"):]), changes))
            if self.path.startswith("/api/rider-shape-reset/"):
                return self.reply(reset_rider_shape(unquote(self.path[len("/api/rider-shape-reset/"):])))
            if self.path.startswith("/api/rider-skin/"):
                return self.reply(skin_save(unquote(self.path[len("/api/rider-skin/"):]), changes))
            if self.path.startswith("/api/rider-icon/"):
                return self.reply(icon_save(unquote(self.path[len("/api/rider-icon/"):]), changes))
            if self.path.startswith("/api/rider-stats/"):
                return self.reply(rider_stats_save(unquote(self.path[len("/api/rider-stats/"):]), changes))
            if self.path == "/api/rider-new":
                return self.reply(new_rider(changes["name"]))
            if self.path == "/api/rider-maker-view":
                return self.reply(made_view(changes))
            if self.path == "/api/rider-make":
                return self.reply(make_rider(changes))
            if self.path.startswith("/api/rider-paint/"):
                return self.reply(paint_rider(unquote(self.path[len("/api/rider-paint/"):]), changes))
            if self.path == "/api/rider-copy":
                return self.reply(copy_rider(str(changes["base"]), changes["name"]))
            if self.path.startswith("/api/rider-delete/"):
                return self.reply(delete_rider_copy(unquote(self.path[len("/api/rider-delete/"):])))
            if self.key("/api/tiles/"):
                return self.reply(write_tiles(self.key("/api/tiles/"), changes))
            if self.path == "/api/blank":
                return self.reply({"key": blank_track(changes["name"], changes["mode"], changes["size"],
                                                      str(changes["sky"]))})
            if self.path == "/api/new":
                return self.reply({"key": new_track(changes["name"], changes["mode"], changes["from"])})
            if self.key("/api/track/"):
                return self.reply({"saved": save(self.key("/api/track/"), changes)})
            if self.key("/api/picture/"):
                set_picture(self.key("/api/picture/"), texture_bytes(changes))
                return self.reply({"set": True})
            if self.key("/api/shadows/"):
                set_shadows(self.key("/api/shadows/"), changes)
                return self.reply({"ok": True})
            if self.key("/api/icon/"):
                set_picture(self.key("/api/icon/"), None if changes.get("remove") else texture_bytes(changes), "icon")
                return self.reply({"ok": True})
            if (self.key("/api/keep/") or "").startswith("@"):
                return self.reply({"id": BACKUPS.keep(self.key("/api/keep/")[1:], str(changes["why"])[:80], changes.get("name"))})
            if (self.key("/api/version-name/") or "").startswith("@"):
                BACKUPS.rename(self.key("/api/version-name/")[1:], str(changes["id"]), changes.get("name"))
                return self.reply({"ok": True})
            if self.path == "/api/restore":     # the map may be a deleted one, so it is not in the address
                return self.reply({"key": restore(str(changes["folder"]), str(changes["id"]))})
            if self.key("/api/revert/"):
                revert(self.key("/api/revert/"))
                return self.reply({"reverted": True})
            if self.key("/api/rename/"):
                rename(self.key("/api/rename/"), changes.get("name"))
                return self.reply({"ok": True})
            if self.key("/api/clear-results/"):
                clear_results(Target(self.key("/api/clear-results/")))
                return self.reply({"ok": True})
            if self.key("/api/delete/"):
                delete(self.key("/api/delete/"))
                return self.reply({"deleted": True})
        except (ValueError, KeyError, TypeError, IndexError, OSError, struct.error) as error:
            return self.reply({"error": str(error)}, status=400)
        return self.reply({"error": "not found"}, status=404)

    def log_message(self, *args):
        pass


if __name__ == "__main__":
    if not DISC.is_dir():
        sys.exit(f"No game files at {DISC}")
    try:
        server = Server(("127.0.0.1", PORT), Handler)
    except OSError:
        sys.exit(f"Port {PORT} is busy: is another track editor still running?")
    sync_copies()
    print(f"Track editor: http://127.0.0.1:{PORT}   (Ctrl+C to stop)", flush=True)
    server.serve_forever()
