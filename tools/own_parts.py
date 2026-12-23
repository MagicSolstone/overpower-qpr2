"""Parts from models of your own (.obj, .glb, .gltf), and the cage that pulls any part into another shape
(docs/vehicle-format.md, "Parts made in the Studio"). parts.py uses both.

A model is kept in the mods home, never in the repo or the game's folder: part_models/<key>.json with its label, its
real size, its triangles in a box one metre each way, and one picture made from its own pictures and colours.
"""
import base64
import functools
import json
import math
import re
import struct
import zlib
from pathlib import Path

import meshio

FOLDER = Path("part_models")                                # the editor sets the real one
SIDE = 256                                                  # a model's picture
MOST = 6000                                                 # triangles a model is brought down to
READ = 400000                                               # and the most a file may have
KEY = re.compile(r"[a-z0-9_]{1,40}")


# ---- the cage: 3 x 3 x 3 points round a part; a part is pulled along with them ------------------------------------
PULL = 1.5                                                  # metres a point can be moved
FINE = 9                                                    # a pulled part has edges no longer than its longest side over this


def check_cage(cage):
    """27 moves (x, y, z), left to right, then bottom to top, then back to front."""
    if not isinstance(cage, list) or len(cage) != 27:
        raise ValueError("a shape has 27 points")
    out = []
    for p in cage:
        p = [float(v) for v in p]
        if len(p) != 3 or not all(abs(v) <= PULL for v in p):   # also refuses NaN
            raise ValueError("a shape point can move up to %g m" % PULL)
        out.append([round(v, 4) for v in p])
    return out


def _weights(t):
    """How much each of the three points along a side counts at t (0 to 1), and how fast that changes. All of it at its
    own place, nothing at the others', so the part stays under the points."""
    return ((2 * (t - .5) * (t - 1), 4 * t * (1 - t), 2 * t * (t - .5)), (4 * t - 3, 4 - 8 * t, 4 * t - 1))


def finer(mesh, longest):
    """The same surface with no edge longer than that (within reason). An edge is halved for both its triangles alike."""
    pos, nor, uvs, tris = [list(part) for part in mesh]
    for _ in range(5):
        middle, out = {}, []

        def half(a, b):
            if math.dist(pos[a], pos[b]) <= longest:
                return None
            key = (min(a, b), max(a, b))
            if key not in middle:
                middle[key] = len(pos)
                pos.append(tuple((p + q) / 2 for p, q in zip(pos[a], pos[b])))
                n = [p + q for p, q in zip(nor[a], nor[b])]
                size = math.sqrt(sum(v * v for v in n))
                nor.append(tuple(v / size for v in n) if size > 1e-6 else nor[a])
                uvs.append(tuple((p + q) / 2 for p, q in zip(uvs[a], uvs[b])))
            return middle[key]
        for t in tris:
            mids = [half(t[i], t[(i + 1) % 3]) for i in range(3)]
            count = sum(m is not None for m in mids)
            if not count:
                out.append(t)
            elif count == 3:
                a, b, c = mids
                out += [(t[0], a, c), (a, t[1], b), (c, b, t[2]), (a, b, c)]
            else:
                first = next(i for i in range(3) if mids[i] is not None and (count == 1 or mids[(i + 1) % 3] is not None))
                a, b, c = t[first], t[(first + 1) % 3], t[(first + 2) % 3]
                m, n = mids[first], mids[(first + 1) % 3]
                out += [(a, m, c), (m, b, c)] if count == 1 else [(m, b, n), (a, m, n), (a, n, c)]
        tris = out
        if not middle or len(tris) > 4 * MOST:
            break
    return pos, nor, uvs, tris


def moved_place(p, low, high, cage):
    """Where one place of a part ends up; low and high are the corners of the part's box."""
    w = [_weights((p[k] - low[k]) / ((high[k] - low[k]) or 1e-6))[0] for k in range(3)]
    return tuple(p[k] + sum(w[0][i % 3] * w[1][i // 3 % 3] * w[2][i // 9] * d[k] for i, d in enumerate(cage)) for k in range(3))


def pulled(mesh, cage):
    """The mesh drawn along with the cage's points."""
    low = [min(p[k] for p in mesh[0]) for k in range(3)]
    size = [max(p[k] for p in mesh[0]) - low[k] or 1e-6 for k in range(3)]
    pos, nor, uvs, tris = finer(mesh, max(size) / FINE)
    moves = [(i % 3, i // 3 % 3, i // 9, d) for i, d in enumerate(cage) if any(d)]
    out, away = [], []
    for p, n in zip(pos, nor):
        w, dw = zip(*(_weights((p[k] - low[k]) / size[k]) for k in range(3)))
        q, j = list(p), [[1.0, 0, 0], [0, 1.0, 0], [0, 0, 1.0]]     # j: how the place changes along x, y and z
        for a, b, c, d in moves:
            weight = w[0][a] * w[1][b] * w[2][c]
            slope = (dw[0][a] * w[1][b] * w[2][c] / size[0], w[0][a] * dw[1][b] * w[2][c] / size[1], w[0][a] * w[1][b] * dw[2][c] / size[2])
            for r in range(3):
                q[r] += weight * d[r]
                for s in range(3):
                    j[r][s] += slope[s] * d[r]
        # what a face looks along turns with the cofactors of j
        turned = [sum((j[(r + 1) % 3][(s + 1) % 3] * j[(r + 2) % 3][(s + 2) % 3] - j[(r + 1) % 3][(s + 2) % 3] * j[(r + 2) % 3][(s + 1) % 3]) * n[s]
                      for s in range(3)) for r in range(3)]
        length = math.sqrt(sum(v * v for v in turned))
        out.append(tuple(q))
        away.append(tuple(v / length for v in turned) if length > 1e-9 else n)
    return out, away, uvs, tris


# ---- models ------------------------------------------------------------------------------------------------------
def path(key):
    if not KEY.fullmatch(str(key)):
        raise ValueError("no such model")
    return FOLDER / (key + ".json")


def known(key):
    if not path(key).is_file():
        raise ValueError("the model %s of this part is gone: import it again" % key)
    return str(key)


@functools.lru_cache(maxsize=40)
def _read(file, _changed):
    found = json.loads(Path(file).read_text("utf-8"))
    data, (verts, tris) = zlib.decompress(base64.b64decode(found["mesh"])), found["counts"]
    rows = [struct.unpack_from("<8f", data, 32 * i) for i in range(verts)]
    faces = [struct.unpack_from("<3I", data, 32 * verts + 12 * i) for i in range(tris)]
    return ([r[:3] for r in rows], [r[3:6] for r in rows], [r[6:] for r in rows], faces), zlib.decompress(base64.b64decode(found["picture"])), found


def read(key):
    file = path(known(key))
    return _read(str(file), file.stat().st_mtime_ns)


def sized(key, w, h, l):
    pos, nor, uvs, tris = read(key)[0]
    size, away = (w, h, l), []
    for n in nor:
        n = [n[k] / size[k] for k in range(3)]
        length = math.sqrt(sum(v * v for v in n)) or 1.0
        away.append(tuple(v / length for v in n))
    return [tuple(p[k] * size[k] for k in range(3)) for p in pos], away, uvs, tris


def _shrink(rgb, side, to):
    """A square picture made smaller, each point the middle of those it stands for."""
    if side == to:
        return bytes(rgb)
    step, out = side // to, bytearray()
    for y in range(to):
        for x in range(to):
            spots = [((y * step + j) * side + x * step + i) * 3 for j in range(step) for i in range(step)]
            out += bytes(sum(rgb[s + k] for s in spots) // len(spots) for k in range(3))
    return bytes(out)


@functools.lru_cache(maxsize=60)
def _picture(file, changed, size, tint):
    rgb = _shrink(_read(file, changed)[1], SIDE, size)
    if tint:                                                # its light and dark kept, its colour replaced
        colour, out = [int(tint[i:i + 2], 16) for i in (1, 3, 5)], bytearray()
        light = sorted((rgb[i] * 77 + rgb[i + 1] * 151 + rgb[i + 2] * 28) // 256 for i in range(0, len(rgb), 3))
        usual = max(40, light[len(light) * 3 // 4])
        for i in range(0, len(rgb), 3):
            k = min(1.35, ((rgb[i] * 77 + rgb[i + 1] * 151 + rgb[i + 2] * 28) >> 8) / usual)
            out += bytes(min(255, int(c * k)) for c in colour)
        rgb = bytes(out)
    return rgb


def picture(key, size, tint=None):
    file = path(known(key))
    return _picture(str(file), file.stat().st_mtime_ns, size, tint)


def listing():
    out = []
    for f in sorted(FOLDER.glob("*.json")) if FOLDER.is_dir() else []:
        try:
            found = json.loads(f.read_text("utf-8"))
            out.append({"key": f.stem, "label": found["label"], "size": found["size"], "triangles": found["counts"][1]})
        except (ValueError, KeyError):
            continue
    return out


def lighter(mesh, tags, most=MOST):
    """The mesh with corners that lie close together made one, until it has few enough triangles. tags: a number per
    triangle that must not be mixed (its picture)."""
    pos, nor, uvs, tris = mesh
    if len(tris) <= most:
        return mesh, tags
    low = [min(p[k] for p in pos) for k in range(3)]
    long = max(max(p[k] for p in pos) - low[k] for k in range(3)) or 1.0
    small, big, best = 1, 400, None                         # cells along the longest side: as many as still give few enough
    while small <= big:
        cells = (small + big) // 2
        cell = long / cells
        place = [tuple(int((p[k] - low[k]) / cell) for k in range(3)) + tuple(int(round(n)) for n in away) for p, away in zip(pos, nor)]
        seen, out, kept, had = {}, [], [], set()
        for t, tag in zip(tris, tags):
            corners = tuple(seen.setdefault((place[i], tag), i) for i in t)
            spots = {place[i][:3] for i in corners}
            if len(spots) == 3 and frozenset(corners) not in had:
                had.add(frozenset(corners))
                out.append(corners)
                kept.append(tag)
        if out and len(out) <= most:
            best, small = (out, kept), cells + 1
        else:
            big = cells - 1
    if not best:
        raise ValueError("this model cannot be made light enough: use Blender's Decimate modifier")
    used = {}
    tris = [tuple(used.setdefault(i, len(used)) for i in t) for t in best[0]]
    return ([pos[i] for i in used], [nor[i] for i in used], [uvs[i] for i in used], tris), best[1]


def _srgb(v):
    v = max(0.0, min(1.0, v))
    return v * 12.92 if v <= .0031308 else 1.055 * v ** (1 / 2.4) - .055


def open_file(name, data):
    """(mesh, a number per triangle, [(colour 0 to 1, picture's bytes or None)] by that number)."""
    info = []
    mesh = meshio.read_any(name, data, info, READ)
    looks, tags = [], []
    for _, material in info:
        look = (tuple(_srgb(c) for c in material["colour"]), material["image"]) if material else ((.62, .63, .65), None)
        if look not in looks:
            looks.append(look)
        tags.append(looks.index(look))
    if not all(math.isfinite(v) for p in mesh[0] for v in p):
        raise ValueError("the model has a broken number in it")
    return mesh, tags, looks


def add(label, name, data, pictures=None, replace=None):
    """Keep a model for use as a part. pictures: every picture the file holds as (width, height, rgb bytes), in the order
    of needs(); without them, {"needs": [bytes]} comes back when it has any. The browser opens them: it knows every kind."""
    label = " ".join(str(label).split())[:30]
    if not label:
        raise ValueError("the part needs a name")
    mesh, tags, looks = open_file(name, data)
    images = []
    for _, image in looks:
        if image is not None and image not in images:
            images.append(image)
    if len(images) > 15:
        raise ValueError("the model has %d pictures: bake them into one in Blender" % len(images))
    if images and pictures is None:
        return {"needs": images}
    had, notes = len(mesh[3]), []
    mesh, tags = lighter(mesh, tags)
    if len(mesh[3]) < had:
        notes.append("made lighter, from %d to %d triangles" % (had, len(mesh[3])))
    mesh, rgb, more = _one_picture(mesh, tags, looks, images, pictures or [])
    notes += more
    pos, nor, uvs, tris = mesh
    low = [min(p[k] for p in pos) for k in range(3)]
    size = [max(p[k] for p in pos) - low[k] for k in range(3)]
    if max(size) <= 0:
        raise ValueError("the model is one point")
    scale = 1.0
    if not .04 <= max(size) <= 2.2:                         # made in centimetres, or a whole building: half a metre
        scale = .5 / max(size)
        notes.append("made half a metre long: its own size does not fit a vehicle")
    flat = [max(v, max(size) * 1e-4) for v in size]
    middle = [low[k] + size[k] / 2 for k in range(3)]
    out = bytearray()
    for p, n, uv in zip(pos, nor, uvs):
        n = [n[k] * flat[k] for k in range(3)]              # as sized() turns it back
        length = math.sqrt(sum(v * v for v in n)) or 1.0
        out += struct.pack("<8f", *((p[k] - middle[k]) / flat[k] for k in range(3)), *(v / length for v in n), *uv)
    out += b"".join(struct.pack("<3I", *t) for t in tris)
    key = replace
    if not key:
        stem = re.sub(r"[^a-z0-9]+", "_", label.lower()).strip("_")[:30] or "part"
        key, k = stem, 2
        while path(key).exists():
            key, k = "%s_%d" % (stem, k), k + 1
    FOLDER.mkdir(parents=True, exist_ok=True)
    found = {"label": label, "file": Path(name).name, "size": [round(min(2.4, max(.01, v * scale)), 4) for v in flat], "counts": [len(pos), len(tris)],
             "mesh": base64.b64encode(zlib.compress(bytes(out), 6)).decode(), "picture": base64.b64encode(zlib.compress(rgb, 6)).decode()}
    path(key).write_text(json.dumps(found), "utf-8")
    return {"key": key, "label": label, "size": found["size"], "triangles": len(tris), "notes": notes}


def _one_picture(mesh, tags, looks, images, pictures):
    """The mesh with its places in one SIDE x SIDE picture, that picture, and notes."""
    if len(pictures) != len(images) or any(len(rgb) != w * h * 3 or not rgb for w, h, rgb in pictures):
        raise ValueError("the pictures did not arrive whole")
    # one square for each look; plain colours are small squares inside one
    plain = [i for i, (_, image) in enumerate(looks) if image is None]
    painted = [i for i, (_, image) in enumerate(looks) if image is not None]
    if len(plain) > 256:
        raise ValueError("the model has more than 256 colours: bake them into one picture in Blender")
    squares = len(painted) + bool(plain)
    grid = next(g for g in (1, 2, 4, 8, 16) if g * g >= squares)
    if grid > 4:
        raise ValueError("the model uses its pictures in too many colours: bake them into one in Blender")
    side, canvas, spots = SIDE // grid, bytearray(SIDE * SIDE * 3), {}
    for number, i in enumerate(painted):
        (colour, image), left, top = looks[i], number % grid * side, number // grid * side
        w, h, rgb = pictures[images.index(image)]
        for y in range(side):
            row = y * h // side * w
            for x in range(side):
                at, to = (row + x * w // side) * 3, ((top + y) * SIDE + left + x) * 3
                canvas[to:to + 3] = bytes(int(rgb[at + k] * min(1, colour[k])) for k in range(3))
        spots[i] = (left, top, side)
    if plain:
        left, top = len(painted) % grid * side, len(painted) // grid * side
        inner = next(g for g in (1, 2, 4, 8, 16) if g * g >= len(plain))
        if side // inner < 4:
            raise ValueError("the model has too many colours: bake them into one picture in Blender")
        for number, i in enumerate(plain):
            small = side // inner
            x0, y0, value = left + number % inner * small, top + number // inner * small, bytes(int(255 * c) for c in looks[i][0])
            for y in range(y0, y0 + small):
                canvas[(y * SIDE + x0) * 3:(y * SIDE + x0 + small) * 3] = value * small
            spots[i] = (x0, y0, small)
    # places in the picture: outside 0 to 1 means the picture repeats, which one square of many cannot
    pos, nor, uvs, tris = mesh
    seen, out, faces, wide = {}, ([], [], []), [], 0
    for t, tag in zip(tris, tags):
        x0, y0, size = spots[tag]
        corners = [uvs[i] if looks[tag][1] is not None else (.5, .5) for i in t]
        corners = [uv if all(math.isfinite(v) for v in uv) else (0.0, 0.0) for uv in corners]
        shift = [math.floor(min(c[k] for c in corners) + 1e-4) for k in range(2)]
        wide += any(c[k] - shift[k] > 1.01 for c in corners for k in range(2))
        face = []
        for i, c in zip(t, corners):
            u, v = (max(0.0, min(1.0, c[k] - shift[k])) for k in range(2))
            edge = 1.5
            place = ((x0 + edge + u * (size - 2 * edge)) / SIDE, (y0 + edge + v * (size - 2 * edge)) / SIDE)
            key = (i, round(place[0], 5), round(place[1], 5))
            if key not in seen:
                seen[key] = len(out[0])
                out[0].append(pos[i])
                out[1].append(nor[i])
                out[2].append(place)
            face.append(seen[key])
        faces.append(tuple(face))
    notes = ["its picture repeats over large faces, which a part cannot do: those faces are stretched"] if wide > len(tris) * .02 else []
    return (*out, faces), bytes(canvas), notes
