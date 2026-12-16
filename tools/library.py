"""The Studio's library (docs/studio-redesign.md): your own source files, kept as you gave them, so that one import can
be used in more than one place. It lives beside the built mod files, never among them: the game does not read it.

    mods/library/<name>/item.json   {"kind": "model" | "picture" | "song", "file": "source.glb", "added": "2026-12-16"}
                                    a song also has "artist" and "title"
    mods/library/<name>/source.*    the file as imported
    mods/library/uses.json          where each item is in use on vehicles and riders, so a replaced file can be
                                    built in again: {slot: {"item": name, "type": ..., settings}}
"""
import datetime
import json
import math
import os
import shutil
import tempfile

import meshio
import models
import music_pack
import rider_mesh

MODEL_TYPES = (".glb", ".gltf", ".obj")
PICTURE_TYPES = {".png": b"\x89PNG", ".jpg": b"\xff\xd8", ".jpeg": b"\xff\xd8"}
PREVIEW_TRIANGLES = 6000        # as many as the Library screen draws


def clean_name(name):
    name = " ".join(str(name).split())
    if not models.NAME.fullmatch(name):
        raise ValueError("name: 1 to 23 letters, numbers, spaces, - or _")
    return name


def items(folder):
    """Every item, by lower-case name."""
    found = {}
    for path in sorted(folder.glob("*/item.json")) if folder.is_dir() else []:
        try:
            about = json.loads(path.read_text("utf-8"))
            source = path.parent / about["file"]
        except (ValueError, KeyError):
            continue
        if source.is_file():
            found[path.parent.name.lower()] = dict(about, name=path.parent.name, path=source)
    return found


def get(folder, name):
    item = items(folder).get(str(name).lower())
    if not item:
        raise ValueError(f"the library has no {name}")
    return item


def kind_of(filename, data):
    suffix = ("." + filename.rsplit(".", 1)[-1].lower()) if "." in filename else ""
    if suffix in MODEL_TYPES:
        read_model(filename, data)                      # refuse a file that cannot be read, now rather than later
        return "model", suffix
    if suffix in PICTURE_TYPES:
        if not data.startswith(PICTURE_TYPES[suffix]):
            raise ValueError(f"{filename} is not really a {suffix[1:]} picture")
        return "picture", suffix
    if suffix in music_pack.KINDS:
        check_song(filename, data, suffix)
        return "song", suffix
    raise ValueError("the library takes .glb, .gltf, .obj, .png, .jpg, .wav, .ogg, .mp3 and .flac files")


def check_song(filename, data, suffix):
    """Refuse a song the game could not play, with the same checks as the soundtrack (music_pack.py)."""
    with tempfile.TemporaryDirectory() as where:
        path = os.path.join(where, "song" + suffix)
        with open(path, "wb") as f:
            f.write(data)
        problems = (music_pack.check_wav(path) if suffix == ".wav" else music_pack.check_compressed(path, suffix))
    if problems:
        raise ValueError(problems[0].replace(path, filename))


def song_text(filename, old=None):
    """(artist, title) for a file named "Artist - Title"; without the dash, what the item had before, else the name."""
    stem = filename.rsplit(".", 1)[0]
    artist, dash, title = stem.partition(" - ")
    if not dash and old and old.get("title"):
        return old["artist"], old["title"]
    artist, title = (artist, title) if dash else ("Unknown artist", stem)
    return artist.strip()[:60] or "Unknown artist", title.strip()[:60] or "Untitled"


def add(folder, name, filename, data, replace=False):
    name = clean_name(name)
    kind, suffix = kind_of(filename, data)
    old = items(folder).get(name.lower())
    if old:
        if not replace or old["kind"] != kind:
            raise ValueError(f"the library already has {old['name']}: give this one another name")
        name = old["name"]
        old["path"].unlink()
    where = folder / name
    where.mkdir(parents=True, exist_ok=True)
    (where / ("source" + suffix)).write_bytes(data)
    about = {"kind": kind, "file": "source" + suffix, "added": datetime.date.today().isoformat()}
    if kind == "song":
        about["artist"], about["title"] = song_text(filename, old)
    (where / "item.json").write_text(json.dumps(about, indent=1), "utf-8")
    return name


def remove(folder, name):
    shutil.rmtree(folder / get(folder, name)["name"])


def uses(folder):
    """{slot: record}. A slot is one place that holds one thing, such as car/Name/paint or rider/Name/face."""
    try:
        return json.loads((folder / "uses.json").read_text("utf-8"))
    except (FileNotFoundError, ValueError):
        return {}


def write_uses(folder, found):
    folder.mkdir(parents=True, exist_ok=True)
    (folder / "uses.json").write_text(json.dumps(found, indent=1), "utf-8")


def forget(folder, *slots):
    """Something else went into these places (or they are gone): the library item is no longer what is there.
    A slot also covers what is under it: "car/Name" covers its parts and paint."""
    found = uses(folder)
    kept = {k: v for k, v in found.items() if not any(k == s or k.startswith(s + "/") for s in slots)}
    if kept != found:
        write_uses(folder, kept)


def read_model(filename, data):
    """(positions, normals, uvs, triangles, materials per triangle) as meshio reads the file."""
    info = []
    try:
        positions, normals, uvs, triangles = meshio.read_any(filename, data, info)
    except (KeyError, IndexError, TypeError, UnicodeDecodeError) as error:
        raise ValueError(f"{filename} could not be read as a model ({type(error).__name__})")
    if not all(math.isfinite(c) for p in positions for c in p):
        raise ValueError("the model has a broken number in it")
    return positions, normals, uvs, triangles, [material for _, material in info]


def shape_parts(filename, data, scale=1.0):
    """A library model ready to become a map shape: (verts for models.make, the model's own picture or None).
    The picture is (width, height, RGB): the one inside the file, else one square for each material colour.
    Placed as the Maps screen places an .obj (x mirrored, faces reversed: models.read_obj)."""
    positions, _, uvs, triangles, materials = read_model(filename, data)
    if len(triangles) > models.MAX_COLLISION * 4:
        raise ValueError(f"{len(triangles)} triangles: a map shape can have {models.MAX_COLLISION * 4}")
    picture = None
    images = {m["image"] for m in materials if m and m["image"]}
    if len(images) == 1 and all(m and m["image"] for m in materials):
        picture = rider_mesh.read_png(images.pop())
        picture = (256, 256, rider_mesh.resize(picture[2], picture[0], picture[1], 256))
    elif not images and any(materials):
        uvs, pixels = rider_mesh.palette(uvs, triangles, materials)
        picture = (64, 64, pixels)
    positions = [(-p[0] * scale, p[1] * scale, p[2] * scale) for p in positions]
    verts = []
    for a, b, c in triangles:
        corners = (c, b, a)
        normal = models.normal(*(positions[i] for i in corners))
        shade = models.shade(normal)
        for i in corners:
            uv = uvs[i] if uvs[i] is not None else (positions[i][0] / 2, positions[i][2] / 2)
            verts.append((positions[i], normal, uv, shade))
    return verts, picture


def preview(triangles):
    """What the Library screen draws: corners as x y z, thinned evenly if there are very many, and the size in metres."""
    corners = [p for t in triangles for p in t]
    low = [min(p[i] for p in corners) for i in range(3)]
    high = [max(p[i] for p in corners) for i in range(3)]
    step = max(1, -(-len(triangles) // PREVIEW_TRIANGLES))
    return {"tris": [round(v, 3) for t in triangles[::step] for p in t for v in p], "low": low, "high": high,
            "size": [round(high[i] - low[i], 2) for i in range(3)], "triangles": len(triangles)}
