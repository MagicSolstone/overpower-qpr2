"""The game's models, and making new ones.

A model is up to three files of one name: `.rom` (what you see), `.ink` (the
triangles you can drive on or hit) and `_Collision.hsc` (a simpler solid shape
used for things that can be knocked about). Textures are `.bog` files: a
40-byte header and an ordinary DDS. Formats: docs/track-format.md.

Nothing from the game is stored here; the one thing a new model borrows from the
disc (a material record) is read from the user's own copy when it is made.
"""
import json
import math
import re
import shutil
import struct
from pathlib import Path

RECORD, PART, VERTEX = 140, 48, 56
POINT = 124                             # a named point smoke or a light hangs on, such as CHECKSMOKE
INK_TAG = 0x00CEFDAB
MAX_COLLISION = 6000                    # triangles in one new model
NAME = re.compile(r"[A-Za-z0-9][A-Za-z0-9 _-]{0,22}")


# --- reading ---------------------------------------------------------------

def read_parts(data, normals=False):
    """[(texture number, [(a, b, c)], [(position, uv)])], each corner also with its
    normal when `normals`. Stops at a part laid out in a way not understood (a few
    of the disc's models have one)."""
    if len(data) < 0x48 or data[:4] != b"ROM ":
        return []
    (count, points), total = struct.unpack_from("<2I", data, 0x0C), struct.unpack_from("<I", data, 0x20)[0]
    at, found = 0x48 + RECORD * count + POINT * points, []
    for _ in range(total):
        if at + PART > len(data):
            break
        head = struct.unpack_from("<12i", data, at)
        triangles, vertices = head[5], head[8]
        start = at + PART + 12 * triangles
        if head[9] != -1 or triangles < 0 or vertices < 0 or start + VERTEX * vertices > len(data):
            break
        tris = [struct.unpack_from("<3I", data, at + PART + 12 * i) for i in range(triangles)]
        verts = [(struct.unpack_from("<3f", data, start + VERTEX * i),
                  struct.unpack_from("<2f", data, start + VERTEX * i + 24))
                 + ((struct.unpack_from("<3f", data, start + VERTEX * i + 12),) if normals else ())
                 for i in range(vertices)]
        found.append((head[1], tris, verts))
        at = start + VERTEX * vertices
    return found


def bounds(data):
    """(lowest x, y, z), (highest x, y, z) from the header."""
    values = struct.unpack_from("<6f", data, 0x30)
    return list(values[:3]), list(values[3:])


def texture_names(data):
    names = []
    for i in range(struct.unpack_from("<I", data, 0x0C)[0]):
        raw = data[0x48 + RECORD * i:0x48 + RECORD * i + 64]
        names.append(raw.split(b"\0")[0].decode("latin-1"))
    return names


# --- the library -------------------------------------------------------------

def disc_models(disc):
    """{lower-case name: {"name": as spelled, "envs": {folder: path}}}"""
    found = {}
    for path in sorted(disc.glob("Levels/*/Models/*.rom")):
        entry = found.setdefault(path.stem.lower(), {"name": path.stem, "envs": {}})
        entry["envs"][path.parent.parent.name] = path
    return found


def home(entry, env):
    """Which folder's copy of a model a track in `env` should get."""
    for choice in (env, "Generic"):
        if choice in entry["envs"]:
            return choice
    return sorted(entry["envs"])[0]


def companions(rom):
    """The other files that go with a disc model."""
    stem = rom.stem.lower()
    wanted = {stem + ".ink", stem + ".shm", stem + "_collision.hsc", "gen_" + stem + "_collision.hsc"}
    return [p for p in rom.parent.iterdir() if p.name.lower() in wanted]


def custom_models(folder):
    """The user's own models: mods/models/<name>/model.json."""
    found = {}
    for path in sorted(folder.glob("*/model.json")) if folder.is_dir() else []:
        try:
            about = json.loads(path.read_text("utf-8"))
        except ValueError:
            continue
        rom = path.parent / (about.get("file", "") + ".rom")
        if rom.is_file():
            found[rom.stem.lower()] = {"name": rom.stem, "label": path.parent.name,
                                       "folder": path.parent, "rom": rom, "about": about}
    return found


def passable(disc):
    """{stem: entry} of the disc's models the game gives no collision: you drive through them."""
    return {key: entry for key, entry in disc_models(disc).items()
            if not any(p.suffix.lower() in (".ink", ".hsc")
                       for rom in entry["envs"].values() for p in companions(rom))}


def ink_triangles(path):
    """How many triangles a solid shape (.ink) has; 0 for a file that is not one."""
    with open(path, "rb") as f:
        head = f.read(8)
    tag, count = struct.unpack("<II", head) if len(head) == 8 else (0, 0)
    return count if tag == INK_TAG else 0


def most_solid(data):
    """The most triangles solid_triangles can make of a model, read from its parts' headers alone."""
    if len(data) < 0x48 or data[:4] != b"ROM ":
        return 0
    count, points = struct.unpack_from("<2I", data, 0x0C)
    at, made = 0x48 + RECORD * count + POINT * points, 0
    for _ in range(struct.unpack_from("<I", data, 0x20)[0]):
        if at + PART > len(data):
            break
        head = struct.unpack_from("<12i", data, at)
        if head[9] != -1 or head[5] < 0 or head[8] < 0:
            break
        made += head[5]
        at += PART + 12 * head[5] + VERTEX * head[8]
    return 2 * made


def solid_triangles(data):
    """A model's own surface as the game's solid shape (.ink): each triangle wound
    so that its front is the side its normals face. A triangle only blocks from its
    front, and some of these models' walls face inwards (the lighthouse: driven into
    from outside, then solid from within), so a wall is written both ways round.
    Floors are not: a second face underneath one could catch a quad driving on it."""
    found = []
    for _, triangles, vertices in read_parts(data, normals=True):
        for corners in triangles:
            a, b, c = (vertices[i][0] for i in corners)
            face = _cross(_sub(b, a), _sub(c, a))
            if not any(face):
                continue
            facing = sum(face[k] * vertices[i][2][k] for i in corners for k in range(3))
            found.append((a, c, b) if facing < 0 else (a, b, c))
            if face[1] * face[1] < 0.49 * sum(v * v for v in face):    # steeper than 45 degrees: a wall
                first, second, third = found[-1]
                found.append((first, third, second))
    return found


def make_solid(disc, files, env, placed, wanted):
    """Give the track's own files a solid shape for each model of `wanted` that is
    `placed` on it, and take away the shapes no longer wanted. Only models the
    game gives none are touched, so any such file there is one written here."""
    wanted = {n.lower() for n in wanted} & {n.lower() for n in placed}
    for key, entry in passable(disc).items():
        folder = home(entry, env)
        rom = entry["envs"][folder]
        ink = files / "Levels" / (folder if folder in (env, "Generic") else env) / "Models" / (rom.stem + ".ink")
        if key not in wanted:
            ink.unlink(missing_ok=True)
            continue
        ink.parent.mkdir(parents=True, exist_ok=True)
        ink.write_bytes(write_ink(solid_triangles(rom.read_bytes())))


def supply(disc, folder, files, env, names):
    """Put into a mod's file tree whatever models `names` need that a track in
    `env` would not find on the disc."""
    library, own = disc_models(disc), custom_models(folder)
    models, textures = files / "Levels" / env / "Models", files / "Levels" / env / "Textures"

    def put(source, where):
        where.mkdir(parents=True, exist_ok=True)
        target = where / source.name
        if not target.is_file() or target.stat().st_mtime_ns != source.stat().st_mtime_ns:
            shutil.copy2(source, target)

    def present(name):
        return any((disc / "Levels" / e / "Textures" / (name + ".bog")).is_file()
                   for e in (env, "Generic"))

    for name in {n.lower() for n in names}:
        if name in own:
            for path in own[name]["folder"].iterdir():
                if path.suffix.lower() in (".rom", ".ink"):
                    put(path, models)
                elif path.suffix.lower() == ".bog":
                    put(path, textures)
            continue
        entry = library.get(name)
        if not entry or home(entry, env) == env:
            continue
        source = entry["envs"][home(entry, env)]
        if home(entry, env) != "Generic":
            for path in [source] + companions(source):
                put(path, models)
        # (some models every track has, like the fir and the palm, have their textures with one environment only:
        # without them they are flat boards)
        folders = [source.parent.parent] + [path.parent.parent for path in entry["envs"].values()]
        for texture in texture_names(source.read_bytes()):
            if not texture or present(texture):
                continue
            bog = next((f / "Textures" / (texture + ".bog") for f in folders if (f / "Textures" / (texture + ".bog")).is_file()), None)
            if bog:
                put(bog, textures)


# --- textures ----------------------------------------------------------------

def _pack565(r, g, b):
    return (r >> 3) << 11 | (g >> 2) << 5 | b >> 3


def _block(pixels):
    """One 4x4 block of (r, g, b) as DXT1."""
    low = [min(p[i] for p in pixels) for i in range(3)]
    high = [max(p[i] for p in pixels) for i in range(3)]
    # The two end colours are opposite corners of the box round the block's colours.
    # Which corners matters: where one channel falls as another rises (orange on
    # blue), taking all highest against all lowest gives colours that are in neither.
    widest = max(range(3), key=lambda k: high[k] - low[k])
    mean = [sum(p[i] for p in pixels) / len(pixels) for i in range(3)]
    for k in range(3):
        if sum((p[k] - mean[k]) * (p[widest] - mean[widest]) for p in pixels) < 0:
            low[k], high[k] = high[k], low[k]
    if _pack565(*high) < _pack565(*low):        # the first must be the larger number
        low, high = high, low
    first, second = _pack565(*high), _pack565(*low)
    if first == second:
        return struct.pack("<HHI", first, second, 0)
    axis = [high[i] - low[i] for i in range(3)]
    length = sum(a * a for a in axis)
    bits = 0
    # indices: 0 = first (high), 1 = second (low), 2 = 2/3 high, 3 = 1/3 high
    order = (1, 3, 2, 0)
    for i, p in enumerate(pixels):
        t = sum((p[k] - low[k]) * axis[k] for k in range(3)) / length
        bits |= order[max(0, min(3, int(t * 3 + 0.5)))] << (2 * i)
    return struct.pack("<HHI", first, second, bits)


def _squares(pixels, w, h):
    """All of a picture's 4x4 blocks: what _block gives, several times faster. Sides are 4 or more."""
    out = bytearray()
    planes = [bytes(pixels[k::3]) for k in range(3)]
    for y in range(0, h, 4):
        rows = [[p[(y + j) * w:(y + j + 1) * w] for j in range(4)] for p in planes]
        for x in range(0, w, 4):
            r, g, b = [a[x:x + 4] + c[x:x + 4] + d[x:x + 4] + e[x:x + 4] for a, c, d, e in rows]
            low, high = [min(r), min(g), min(b)], [max(r), max(g), max(b)]
            spans = [high[0] - low[0], high[1] - low[1], high[2] - low[2]]
            if not any(spans):
                one = _pack565(*low)
                out += struct.pack("<HHI", one, one, 0)
                continue
            widest = spans.index(max(spans))
            wide = (r, g, b)[widest]
            total = sum(wide)
            for k, c in enumerate((r, g, b)):
                # 256 times what _block sums: whole numbers, so the same sign without rounding
                if k != widest and spans[k] and 16 * sum(map(int.__mul__, c, wide)) < sum(c) * total:
                    low[k], high[k] = high[k], low[k]
            first, second = _pack565(*high), _pack565(*low)
            if first < second:
                low, high, first, second = high, low, second, first
            if first == second:
                out += struct.pack("<HHI", first, second, 0)
                continue
            l0, l1, l2 = low
            a0, a1, a2 = high[0] - l0, high[1] - l1, high[2] - l2
            length = a0 * a0 + a1 * a1 + a2 * a2
            bits = at = 0
            for p, q, s in zip(r, g, b):
                t = ((p - l0) * a0 + (q - l1) * a1 + (s - l2) * a2) / length
                bits |= (1, 3, 2, 0)[int(t * 3 + 0.5)] << at
                at += 2
            out += struct.pack("<HHI", first, second, bits)
    return bytes(out)


def _halved(pixels, w, h):
    """The picture at half the size, each pixel the middle of four."""
    out = bytearray(w // 2 * (h // 2) * 3)
    for k in range(3):
        p = bytes(pixels[k::3])
        small = bytearray()
        for y in range(0, h - 1, 2):
            a, b = p[y * w:(y + 1) * w], p[(y + 1) * w:(y + 2) * w]
            small += bytes([(c + d + e + f) // 4 for c, d, e, f in zip(a[0::2], a[1::2], b[0::2], b[1::2])])
        out[k::3] = small
    return out


def write_bog(rgb, width, height):
    """rgb: width*height*3 bytes, top row first. Sizes are powers of two."""
    if len(rgb) != width * height * 3 or width & (width - 1) or height & (height - 1):
        raise ValueError("texture must have power-of-two sides")
    levels, pixels, w, h = [], rgb, width, height
    while True:
        out = bytearray(_squares(pixels, w, h) if w >= 4 and h >= 4 else b"")
        for y in range(0, h if not out else 0, 4):
            for x in range(0, w, 4):
                block = []
                for j in range(4):
                    row = min(y + j, h - 1) * w
                    for i in range(4):
                        at = (row + min(x + i, w - 1)) * 3
                        block.append((pixels[at], pixels[at + 1], pixels[at + 2]))
                out += _block(block)
        levels.append(bytes(out))
        if w <= 4 or h <= 4:
            break
        pixels, w, h = _halved(pixels, w, h), w // 2, h // 2
    dds = struct.pack("<4s7I44x", b"DDS ", 124, 0x000A1007, height, width, len(levels[0]), 0, len(levels))
    dds += struct.pack("<2I4s5I", 32, 4, b"DXT1", 0, 0, 0, 0, 0)
    dds += struct.pack("<5I", 0x00401008, 0, 0, 0, 0)
    dds += b"".join(levels)
    return struct.pack("<8s8I", b"BOG 1.01", 0x00202020, 256, width, height, len(levels), 1, len(dds), 0) + dds


def flat_texture(colour, grain=10, size=64):
    """A plain colour with a little noise, so surfaces do not look like plastic."""
    seed, out = 12345, bytearray()
    for _ in range(size * size):
        seed = (seed * 1103515245 + 12345) & 0x7FFFFFFF
        shift = (seed >> 16) % (2 * grain + 1) - grain
        out += bytes(max(0, min(255, c + shift)) for c in colour)
    return write_bog(bytes(out), size, size)


# --- writing models ------------------------------------------------------------

def _sub(a, b):
    return [a[0] - b[0], a[1] - b[1], a[2] - b[2]]


def _cross(u, v):
    return [u[1] * v[2] - u[2] * v[1], u[2] * v[0] - u[0] * v[2], u[0] * v[1] - u[1] * v[0]]


def normal(a, b, c):
    n = _cross(_sub(b, a), _sub(c, a))
    length = math.sqrt(sum(x * x for x in n)) or 1.0
    return [x / length for x in n]


def shade(n):
    """The colour of a point, BGRA: 84 of 255, which the game draws at normal
    brightness, whichever way it faces. The game lights what we make itself, by
    the track's sun. The disc's models carry their light baked in here instead;
    ours used to as well, from a sun on the other side of the sky, so slopes
    were lit twice and brightest where the game's sun does not reach."""
    return bytes((84, 84, 84, 255))


def material_template(disc):
    """The settings of an ordinary opaque surface, from the user's disc."""
    source = disc / "Levels" / "Stadium" / "Models" / "Alkansramp.rom"
    data = source.read_bytes()
    return data[0x48:0x48 + RECORD]


def write_rom(template, textures, meshes):
    """textures: names. meshes: [(texture number, [(p, n, uv, colour)])], three
    vertices a triangle."""
    points = [v[0] for _, verts in meshes for v in verts]
    low = [min(p[i] for p in points) for i in range(3)]
    high = [max(p[i] for p in points) for i in range(3)]
    # the game compares the version as text, so the byte after it must be 0
    out = bytearray(struct.pack("<4s4sI", b"ROM ", b"1.26", 0x77F50100))
    out += struct.pack("<6I2if", len(textures), 0, 0, 0, 0, len(meshes), -1, -1, -1.0)
    out += struct.pack("<6f", *low, *high)
    assert len(out) == 0x48
    for name in textures:
        record = bytearray(template)
        text = name.encode("ascii") + b"\0"
        record[:len(text)] = text
        out += record
    for texture, verts in meshes:
        count = len(verts) // 3
        out += struct.pack("<12i", 0, texture, -1, -1, -1, count, 0, 0, len(verts), -1, -1, -1)
        out += struct.pack(f"<{len(verts)}I", *range(len(verts)))
        for p, n, uv, colour in verts:
            out += struct.pack("<3f3f2f16x4s4x", *p, *n, *uv, colour)
    return bytes(out)


def write_ink(triangles):
    out = bytearray(struct.pack("<II", INK_TAG, len(triangles)))
    for triangle in triangles:
        for p in triangle:
            out += struct.pack("<3f", *p)
    return bytes(out)


# --- shapes ------------------------------------------------------------------

def _face(points, outward):
    """A flat polygon turned so its front looks along `outward`."""
    n = normal(*points[:3])
    return points if sum(n[i] * outward[i] for i in range(3)) >= 0 else points[::-1]


def _profile(points, half):
    """A ramp-like solid: a side profile [(z, y)], y >= 0, stretched across."""
    faces = []
    for (z0, y0), (z1, y1) in zip(points, points[1:]):
        # the top surface; its outward side is up and back from the slope
        faces.append(_face([[-half, y0, z0], [half, y0, z0], [half, y1, z1], [-half, y1, z1]], [0, 1, 0])
                     if z1 != z0 else
                     _face([[-half, y0, z0], [half, y0, z0], [half, y1, z1], [-half, y1, z1]],
                           [0, 0, 1 if y1 < y0 else -1]))
        for x, side in ((-half, -1), (half, 1)):
            wall = [[x, 0, z0], [x, y0, z0], [x, y1, z1], [x, 0, z1]]
            wall = [p for i, p in enumerate(wall) if p != wall[i - 1]]
            if len(wall) >= 3 and z1 != z0:
                faces.append(_face(wall, [side, 0, 0]))
    first, last = points[0], points[-1]
    for (z, y), way in ((first, -1), (last, 1)):
        if y > 0:
            faces.append(_face([[-half, 0, z], [half, 0, z], [half, y, z], [-half, y, z]], [0, 0, way]))
    return faces


def _revolve(rings, sides):
    """A round solid from [(radius, height)] going from the base to the top."""
    faces = []
    for (r0, y0), (r1, y1) in zip(rings, rings[1:]):
        for i in range(sides):
            a, b = 2 * math.pi * i / sides, 2 * math.pi * (i + 1) / sides
            quad = [[r0 * math.cos(a), y0, r0 * math.sin(a)], [r0 * math.cos(b), y0, r0 * math.sin(b)],
                    [r1 * math.cos(b), y1, r1 * math.sin(b)], [r1 * math.cos(a), y1, r1 * math.sin(a)]]
            quad = [p for k, p in enumerate(quad) if math.dist(p, quad[k - 1]) > 1e-4]
            if len(quad) < 3:
                continue
            middle = (a + b) / 2
            out = [(y1 - y0) * math.cos(middle), r0 - r1, (y1 - y0) * math.sin(middle)]
            faces.append(_face(quad, out))
    radius, top = rings[-1]
    if radius > 1e-3:
        faces.append(_face([[radius * math.cos(2 * math.pi * i / sides), top,
                             radius * math.sin(2 * math.pi * i / sides)] for i in range(sides)], [0, 1, 0]))
    return faces


SHAPES = {"ramp": "Ramp", "kicker": "Curved kicker", "tabletop": "Tabletop jump", "block": "Block",
          "wall": "Wall", "cylinder": "Pillar", "cone": "Cone / volcano", "hill": "Round hill",
          "boulder": "Boulder", "boulders": "Pile of boulders",
          "roller": "Roller (smooth hump)", "whoops": "Whoops (row of bumps)", "double": "Double jump",
          "stairs": "Steps", "quarter": "Quarter pipe",
          "tree": "Tree", "pine": "Pine tree", "palm": "Palm tree", "bush": "Bush"}
PLANTS = ("tree", "pine", "palm", "bush")      # made of bark (solid) and leaves (not), from one two-colour picture


class _Bark(list):
    """A face of a trunk."""


class _Leaf(list):
    """A face of leaves."""


def _moved(faces, kind, dx=0.0, dy=0.0, dz=0.0, bend=0.0, top=1.0):
    """Faces copied as `kind`, shifted, and for a leaning trunk bent along x as y rises."""
    return [kind([[p[0] + dx + bend * (p[1] / top) ** 2, p[1] + dy, p[2] + dz] for p in f]) for f in faces]


def plant(kind, w, l, h, seed):
    """A tree, pine, palm or bush standing on y = 0: bark faces first, then leaves."""
    import random
    rng = random.Random(seed)
    trunk_r = max(0.12, min(w, l) * 0.05)
    bark, leaves = [], []
    if kind == "tree":
        top = h * 0.5
        bark = _moved(_revolve([(trunk_r * 1.3, 0), (trunk_r, top)], 8), _Bark)
        leaves += _moved(_rock(0, 0, w / 2, l / 2, h * 0.5, rng), _Leaf, dy=h * 0.45)
        for i in range(3):
            a = 2 * math.pi * (i + rng.random()) / 3
            leaves += _moved(_rock(0, 0, w * 0.28, l * 0.28, h * 0.3, rng), _Leaf,
                             dx=math.cos(a) * w * 0.28, dy=h * (0.35 + 0.1 * i), dz=math.sin(a) * l * 0.28)
    elif kind == "pine":
        bark = _moved(_revolve([(trunk_r * 1.3, 0), (trunk_r * 0.6, h * 0.9)], 8), _Bark)
        for i in range(4):
            lift = h * (0.18 + 0.2 * i)
            reach = w / 2 * (1 - i * 0.22)
            leaves += _moved(_revolve([(reach, 0), (reach * 0.08, h * (0.36 - 0.04 * i))], 10), _Leaf, dy=lift)
    elif kind == "palm":
        lean = w * 0.3
        bark = _moved(_revolve([(trunk_r * 1.4, 0), (trunk_r * 1.1, h * 0.35), (trunk_r, h * 0.7), (trunk_r * 0.9, h)],
                               8), _Bark, bend=lean, top=h)
        tip = [lean + 0.0, h, 0.0]
        for i in range(8):
            a = 2 * math.pi * i / 8 + rng.random() * 0.3
            reach = w / 2 * (0.8 + 0.4 * rng.random())
            dx, dz = math.cos(a), math.sin(a)
            end = [tip[0] + dx * reach, tip[1] - reach * 0.45, tip[2] + dz * reach]
            mid = [tip[0] + dx * reach * 0.5, tip[1] + reach * 0.12, tip[2] + dz * reach * 0.5]
            side = [-dz * reach * 0.16, 0.0, dx * reach * 0.16]
            for a0, a1 in ((tip, mid), (mid, end)):
                s0, s1 = (0.0, 1.0) if a0 is tip else (1.0, 0.0)
                quad = _Leaf([[a0[0] - side[0] * (1 - s0 * 0.2), a0[1], a0[2] - side[2] * (1 - s0 * 0.2)],
                              [a1[0] - side[0] * s1, a1[1], a1[2] - side[2] * s1],
                              [a1[0] + side[0] * s1, a1[1], a1[2] + side[2] * s1],
                              [a0[0] + side[0] * (1 - s0 * 0.2), a0[1], a0[2] + side[2] * (1 - s0 * 0.2)]])
                leaves += [quad, _Leaf(quad[::-1])]            # seen from both sides
    elif kind == "bush":
        for i in range(4):
            a = 2 * math.pi * (i + rng.random()) / 4
            leaves += _moved(_rock(0, 0, w * 0.32, l * 0.32, h * (0.7 + 0.3 * rng.random()), rng), _Leaf,
                             dx=math.cos(a) * w * 0.22, dz=math.sin(a) * l * 0.22)
        leaves += _moved(_rock(0, 0, w * 0.4, l * 0.4, h, rng), _Leaf)
    return bark + leaves


def plant_texture(bark, leaf):
    """16 x 16: bark colour on the left half, leaf colour on the right."""
    def rgb(text):
        text = str(text).lstrip("#")
        return [int(text[i:i + 2], 16) for i in (0, 2, 4)]
    left, right = rgb(bark), rgb(leaf)
    row = bytes(left * 8 + right * 8)
    return write_bog(row * 16, 16, 16)


def _rock(cx, cz, half_x, half_z, height, rng, rings=5, sides=11):
    """One lumpy rock standing on y = 0: a dome whose points are pushed in and out."""
    def lump():
        return 0.8 + 0.4 * rng.random()
    grid = [[[cx, height * (0.9 + 0.2 * rng.random()), cz]]]                 # the top
    for k in range(1, rings + 1):
        theta = math.pi / 2 * k / rings
        grid.append([[cx + half_x * math.sin(theta) * lump() * math.cos(2 * math.pi * j / sides),
                      0.0 if k == rings else height * math.cos(theta) * (0.85 + 0.3 * rng.random()),
                      cz + half_z * math.sin(theta) * lump() * math.sin(2 * math.pi * j / sides)]
                     for j in range(sides)])
    faces, inside = [], [cx, height * 0.3, cz]
    for k in range(rings):
        for j in range(sides):
            j2 = (j + 1) % sides
            quad = ([grid[0][0], grid[1][j], grid[1][j2]] if k == 0
                    else [grid[k][j], grid[k + 1][j], grid[k + 1][j2], grid[k][j2]])
            centre = [sum(p[a] for p in quad) / len(quad) - inside[a] for a in range(3)]
            faces.append(_face(quad, centre))
    return faces


def _boulders(w, l, h, count, seed):
    import random
    rng = random.Random(seed)
    if count == 1:
        return _rock(0, 0, w / 2, l / 2, h, rng)
    faces = []
    for i in range(count):
        a = 2 * math.pi * i / count + rng.random()
        spread = 0.28 + 0.12 * rng.random()
        size = 0.34 + 0.2 * rng.random()
        faces += _rock(math.cos(a) * w * spread, math.sin(a) * l * spread, w * size / 2 + 0.1, l * size / 2 + 0.1,
                       h * (0.45 + 0.55 * rng.random()), rng)
    faces += _rock(0, 0, w * 0.3, l * 0.3, h, rng)
    return faces


def shape(kind, width, length, height):
    """Faces of a ready-made shape, standing on y = 0, rising towards +z."""
    w, l, h = (max(0.2, min(200.0, float(v))) for v in (width, length, height))
    half, end = w / 2, l / 2
    if kind == "ramp":
        return _profile([(-end, 0), (end, h)], half)
    if kind == "kicker":
        return _profile([(-end + l * i / 10, h * (i / 10) ** 2) for i in range(11)], half)
    if kind == "tabletop":
        return _profile([(-end, 0), (-end + l * 0.33, h), (end - l * 0.33, h), (end, 0)], half)
    if kind in ("block", "wall"):
        return _profile([(-end, h), (end, h)], half)
    if kind == "cylinder":
        return _revolve([(half, 0), (half, h)], 16)
    if kind == "cone":
        return _revolve([(half, 0), (half * 0.62, h * 0.55), (half * 0.3, h), (half * 0.18, h * 0.82)], 24)
    if kind == "hill":
        return _revolve([(half * (1 - i / 8), h * math.sin(math.pi / 2 * i / 8) ** 2) for i in range(9)], 24)
    if kind in ("boulder", "boulders"):
        return _boulders(w, l, h, 1 if kind == "boulder" else 5, int(w * 100 + l * 10 + h))
    if kind == "roller":
        return _profile([(-end + l * i / 12, h * math.sin(math.pi * i / 12) ** 2) for i in range(13)], half)
    if kind == "whoops":
        return _profile([(-end + l * i / 32, h * 0.5 * (1 - math.cos(2 * math.pi * 4 * i / 32))) for i in range(33)], half)
    if kind == "double":
        return _profile([(-end, 0), (-end + l * 0.22, h * 0.6), (-end + l * 0.32, h * 0.6), (-end + l * 0.5, 0),
                         (-end + l * 0.72, h), (-end + l * 0.82, h), (end, 0)], half)
    if kind == "stairs":
        steps = 5
        points = [(-end, 0)]
        for i in range(steps):
            z = -end + l * (i + 1) / steps
            points += [(z - l / steps, h * (i + 1) / steps), (z, h * (i + 1) / steps)]
        return _profile(points + [(end, 0)], half)
    if kind == "quarter":
        return _profile([(-end + l * i / 10, h * (1 - math.sqrt(max(0.0, 1 - (i / 10) ** 2)))) for i in range(11)]
                        + [(end, h)], half)
    if kind in PLANTS:
        return plant(kind, w, l, h, int(w * 100 + l * 10 + h))
    raise ValueError("unknown shape")


def mesh_from_faces(faces, tile):
    """Flat faces to vertices, the texture repeating every `tile` units."""
    verts = []
    for face in faces:
        n = normal(*face[:3])
        axis = max(range(3), key=lambda i: abs(n[i]))
        u, v = ((2, 1), (0, 2), (0, 1))[axis]
        colour = shade(n)
        flat = (0.25, 0.5) if isinstance(face, _Bark) else (0.75, 0.5) if isinstance(face, _Leaf) else None
        for i in range(1, len(face) - 1):
            for p in (face[0], face[i], face[i + 1]):
                verts.append((p, n, flat or (p[u] / tile, -p[v] / tile), colour))
    return verts


def read_obj(text, scale=1.0):
    """A Wavefront .obj (as Blender writes): vertices with texture coordinates.
    The file is right-handed and the game left-handed, so x is mirrored."""
    points, coords, verts = [], [], []
    for line in text.splitlines():
        words = line.split()
        if not words:
            continue
        if words[0] == "v" and len(words) >= 4:
            points.append([-float(words[1]) * scale, float(words[2]) * scale, float(words[3]) * scale])
        elif words[0] == "vt" and len(words) >= 3:
            coords.append((float(words[1]), 1.0 - float(words[2])))
        elif words[0] == "f" and len(words) >= 4:
            corners = []
            for word in words[1:]:
                numbers = word.split("/")
                index = int(numbers[0])
                point = points[index - 1 if index > 0 else index]
                uv = None
                if len(numbers) > 1 and numbers[1]:
                    index = int(numbers[1])
                    uv = coords[index - 1 if index > 0 else index]
                corners.append((point, uv))
            corners.reverse()
            for i in range(1, len(corners) - 1):
                three = (corners[0], corners[i], corners[i + 1])
                n = normal(*(c[0] for c in three))
                colour = shade(n)
                for point, uv in three:
                    verts.append((point, n, uv or (point[0] / 2, point[2] / 2), colour))
    if not verts:
        raise ValueError("the .obj has no faces")
    return verts


def make(disc, folder, label, verts, texture, solid=True, about=None):
    """Write a new model into mods/models/<label>/. texture: .bog bytes."""
    if not NAME.fullmatch(label):
        raise ValueError("name: 1 to 23 letters, numbers, spaces, - or _")
    stem = "mod_" + re.sub(r"[^A-Za-z0-9]", "_", label)
    if len(verts) // 3 > MAX_COLLISION * 4:
        raise ValueError("that model has too many triangles")
    where = folder / label
    where.mkdir(parents=True, exist_ok=True)
    # texture names are short in the model, so make one from the model's own
    digest = 2166136261
    for byte in stem.lower().encode():
        digest = (digest ^ byte) * 16777619 & 0xFFFFFFFF
    name = f"mod_{digest:08x}"
    (where / (name + ".bog")).write_bytes(texture)
    (where / (stem + ".rom")).write_bytes(write_rom(material_template(disc), [name], [(0, verts)]))
    ink = where / (stem + ".ink")
    ink.unlink(missing_ok=True)
    if solid:
        triangles = [[v[0] for v in verts[i:i + 3]] for i in range(0, len(verts), 3)]
        if solid is not True:                  # a number: only that many triangles, the first ones, are solid
            triangles = triangles[:int(solid)]
        if len(triangles) > MAX_COLLISION:
            raise ValueError(f"a solid model may have at most {MAX_COLLISION} triangles")
        ink.write_bytes(write_ink(triangles))
    (where / "model.json").write_text(json.dumps(dict(about or {}, file=stem, solid=bool(solid)), indent=1),
                                      "utf-8")
    return stem
