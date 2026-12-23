"""Rider meshes of your own: read the rider skeleton, give a mesh's vertices their bones, write the rider .rom.

What the game's rider files hold (docs/rider-format.md, "A shape of your own"):
  Characters\\<Model>\\<MODEL>.rom        the mesh in a race
  FrontEnd\\Characters\\<Model>.rom       the same mesh on Rider Select
A mesh vertex is 56 bytes: position, normal, texture place, a second texture place (the mud), 4 zero bytes, a grey
colour and the number of the bone it follows. A vertex follows exactly one bone; a triangle whose corners follow
different bones stretches between them, which is how the game's own riders bend. The Bezier patches of the game's
riders are not needed: the files written here hold plain triangles only.

    py -3 tools\\rider_mesh.py template <ATV folder> <file.obj>     a mannequin in the game's pose to model around
    py -3 tools\\rider_mesh.py import <ATV folder> <mods files folder> <rider copy> <model> [picture.png]
        [--height metres | --keep] [--turn]                         what the Studio's "New shape" button does
"""
import math
import struct
import sys
import zlib
from pathlib import Path

import anim
import meshio
import models

VERSION_END = 0x48                    # the header: magic, version, counts, the box
RECORD = 140                          # one texture record
MUD = "CH_quadmud_01"                 # the game's dirt, laid over a rider by the second texture place
LIMIT = 20000                         # triangles in one rider; the biggest of the game's has about 850. 20048 raced fine at 60;
                                      # the game draws nothing of a rider with more than 65535 corners in its list (21845 triangles)
SIDE = 1024                           # the picture's size; the game's own rider pictures are 512

# The bones that carry a shape, each as the line it runs along: (bone, start joint, end joint or offset) and how
# thick the body is around it. Nearest bone = smallest distance minus thickness, so a chest vertex does not go to
# the arm beside it. Left (+x) and right (-x) are the two sides of the file, not a view of the rider.
BONES = [
    (0, 0, 1, 0.15), (1, 1, 2, 0.155), (2, 2, 3, 0.16), (3, 3, 4, 0.13), (4, 4, (0.0, 0.17, 0.02), 0.13),
    (13, 13, 8, 0.09), (8, 8, 9, 0.065), (9, 9, 10, 0.055), (10, 10, 11, 0.045), (11, 11, (-0.13, 0.0, 0.0), 0.05),
    (21, 21, 16, 0.09), (16, 16, 17, 0.065), (17, 17, 18, 0.055), (18, 18, 19, 0.045), (19, 19, (0.13, 0.0, 0.0), 0.05),
    (23, 23, 24, 0.085), (24, 24, 25, 0.085), (25, 25, 26, 0.07),
    (27, 27, 28, 0.085), (28, 28, 29, 0.085), (29, 29, 30, 0.07),
]
FEET, TOP = -1.04, 0.74               # the game's standing rider: soles and crown


def joints(bas_data):
    """The 31 joints of the standing rider as (x, y, z), from a .bas file (the rest rotations are all none)."""
    bones = anim.read_bas(bas_data)
    out = []
    for (offset, _, _), parent in zip(bones, anim.tree(bones)):
        base = out[parent] if parent >= 0 else (0.0, 0.0, 0.0)
        out.append(tuple(base[k] + offset[k] for k in range(3)))
    return out


def _from_line(p, a, b):
    ab = [b[k] - a[k] for k in range(3)]
    length = sum(x * x for x in ab)
    t = max(0.0, min(1.0, sum((p[k] - a[k]) * ab[k] for k in range(3)) / length)) if length else 0.0
    return math.sqrt(sum((p[k] - a[k] - ab[k] * t) ** 2 for k in range(3)))


def nearest_bone(point, skeleton):
    best = None
    for bone, start, end, thick in BONES:
        a = skeleton[start]
        b = skeleton[end] if isinstance(end, int) else tuple(a[k] + end[k] for k in range(3))
        d = _from_line(point, a, b) - thick
        if best is None or d < best[0]:
            best = (d, bone)
    return best[1]


def fit(positions, turned=False):
    """The positions scaled and moved to stand where the game's rider stands: soles and crown at the same height,
    centred left to right and front to back. turned: face the other way."""
    low = [min(p[i] for p in positions) for i in range(3)]
    high = [max(p[i] for p in positions) for i in range(3)]
    if high[1] - low[1] < 1e-6:
        raise ValueError("the model is flat: it needs a height (export with Y up)")
    scale = (TOP - FEET) / (high[1] - low[1])
    mid = [(low[i] + high[i]) / 2 for i in range(3)]
    side = -1.0 if turned else 1.0
    return [((p[0] - mid[0]) * scale * side, (p[1] - low[1]) * scale + FEET, (p[2] - mid[2]) * scale * side)
            for p in positions]


def _mud_place(p):
    return (p[0] * 0.7 + 0.5, 0.5 - p[1] * 0.45)


def write_rom(template, textures, meshes):
    """A rider .rom. template: one of the game's rider .rom files (its header and texture records are kept in form).
    textures: names, without .bog; MUD is added to the list. meshes: [(texture number, positions, normals, uvs,
    bones, triangles)]."""
    record = template[VERSION_END:VERSION_END + RECORD]
    names = list(textures) + [MUD]
    out = bytearray(template[:VERSION_END])
    struct.pack_into("<I", out, 0x0C, len(names))
    struct.pack_into("<I", out, 0x20, len(meshes))
    for name in names:
        entry = bytearray(record)
        text = name.encode("ascii")
        if len(text) > 63:
            raise ValueError("texture name too long")
        entry[:64] = text + bytes(64 - len(text))
        struct.pack_into("<i", entry, RECORD - 4, -1)
        out += entry
    every = []
    for tex, positions, normals, uvs, bones, triangles in meshes:
        if not triangles or len(triangles) > LIMIT:
            raise ValueError("a rider can have 1 to %d triangles (this has %d)" % (LIMIT, len(triangles)))
        # kind, texture, mud texture, two unused, triangles, patches, extra, vertices, three unused
        out += struct.pack("<12i", 0, tex, len(names) - 1, -1, -1, len(triangles), 0, 0, len(positions), -1, -1, -1)
        out += struct.pack("<%dI" % (3 * len(triangles)), *[i for t in triangles for i in t])
        for p, n, uv, bone in zip(positions, normals, uvs, bones):
            out += struct.pack("<3f3f2f2f8x4sI", *p, *n, *uv, *_mud_place(p), b"\x80\x80\x80\x00", bone)
            every.append(p)
    struct.pack_into("<6f", out, 0x30, *[min(p[i] for p in every) for i in range(3)],
                     *[max(p[i] for p in every) for i in range(3)])
    return bytes(out)


# ---- a model of your own ------------------------------------------------------------------------

# Names an object or group in the model file can have to be tied to one bone, whatever is nearest. Right and left
# are the character's own, as in the game's atvrider.skel.
PARTS = {"hips": 0, "waist": 1, "chest": 2, "upper_chest": 3, "head": 4, "l_shoulder": 13, "l_upperarm": 8, "l_forearm": 9, "l_wrist": 10,
         "l_hand": 11, "r_shoulder": 21, "r_upperarm": 16, "r_forearm": 17, "r_wrist": 18, "r_hand": 19,
         "r_thigh": 23, "r_shin": 24, "r_foot": 25, "l_thigh": 27, "l_shin": 28, "l_foot": 29}
PIECE = 0.4                           # a separate piece smaller than this (metres) stays whole, on one bone


def part_bone(name):
    """The bone an object's name asks for, or None. "Head", "head.001" and "bone4" all work."""
    text = name.lower().split(".")[0].strip().replace(" ", "_")
    if text in PARTS:
        return PARTS[text]
    if text.startswith("bone") and text[4:].isdigit() and int(text[4:]) in [b for b, _, _, _ in BONES]:
        return int(text[4:])
    return None


def assign(positions, triangles, names, skeleton):
    """A bone for every vertex. names: the object name of every triangle. A named object follows its bone; a small
    separate piece (a hat, a buckle, a hand) follows one bone whole; anything else follows the nearest bone vertex
    by vertex, so a body bends at its joints."""
    wanted = [nearest_bone(p, skeleton) for p in positions]
    root = {}

    def find(k):
        while root.setdefault(k, k) != k:
            root[k] = root[root[k]]
            k = root[k]
        return k
    key = [tuple(round(x, 4) for x in p) for p in positions]     # files repeat a corner where uv or normal differ
    for a, b, c in triangles:
        root[find(key[b])] = find(key[a])
        root[find(key[c])] = find(key[a])
    pieces = {}
    for i in range(len(positions)):
        pieces.setdefault(find(key[i]), []).append(i)
    for members in pieces.values():
        if all(max(positions[i][k] for i in members) - min(positions[i][k] for i in members) < PIECE
               for k in range(3)):
            counts = [wanted[i] for i in members]
            whole = max(set(counts), key=counts.count)
            for i in members:
                wanted[i] = whole
    for triangle, name in zip(triangles, names):
        bone = part_bone(name)
        if bone is not None:
            for i in triangle:
                wanted[i] = bone
    return wanted


def read_png(data):
    """(width, height, RGB bytes) of an ordinary PNG: 8 bits a channel, not interlaced."""
    if data[:8] != b"\x89PNG\r\n\x1a\n":
        raise ValueError("the picture must be a PNG (in Blender, save the texture as PNG)")
    at, idat, palette = 8, b"", b""
    width = height = depth = kind = interlace = 0
    while at + 8 <= len(data):
        length, tag = struct.unpack_from(">I4s", data, at)
        chunk = data[at + 8:at + 8 + length]
        if tag == b"IHDR":
            width, height, depth, kind, _, _, interlace = struct.unpack(">IIBBBBB", chunk)
        elif tag == b"PLTE":
            palette = chunk
        elif tag == b"IDAT":
            idat += chunk
        at += 12 + length
    step = {0: 1, 2: 3, 3: 1, 4: 2, 6: 4}.get(kind)
    if depth != 8 or interlace or step is None or not 0 < width * height <= 4096 * 4096:
        raise ValueError("this kind of PNG cannot be read: save it as 8-bit RGB, up to 4096x4096")
    raw, row, before, out = zlib.decompress(idat), width * step, bytearray(width * step), bytearray()
    for y in range(height):
        mode = raw[y * (row + 1)]
        line = bytearray(raw[y * (row + 1) + 1:(y + 1) * (row + 1)])
        for i in range(row):
            left = line[i - step] if i >= step else 0
            up = before[i]
            corner = before[i - step] if i >= step else 0
            if mode == 1:
                line[i] = (line[i] + left) & 255
            elif mode == 2:
                line[i] = (line[i] + up) & 255
            elif mode == 3:
                line[i] = (line[i] + (left + up) // 2) & 255
            elif mode == 4:
                guess = left + up - corner
                near = min((abs(guess - left), 0, left), (abs(guess - up), 1, up), (abs(guess - corner), 2, corner))
                line[i] = (line[i] + near[2]) & 255
        before = line
        for x in range(width):
            v = line[x * step:(x + 1) * step]
            if kind in (0, 4):
                out += bytes(v[:1]) * 3
            elif kind == 3:
                out += palette[3 * v[0]:3 * v[0] + 3]
            else:
                out += v[:3]
    return width, height, bytes(out)


def resize(rgb, width, height, side=SIDE):
    """The picture stretched to side x side (nearest point); texture places are fractions, so nothing shifts."""
    out = bytearray()
    for y in range(side):
        row = y * height // side * width
        for x in range(side):
            at = (row + x * width // side) * 3
            out += rgb[at:at + 3]
    return bytes(out)


def _srgb(linear):
    return max(0, min(255, round(255 * (linear * 12.92 if linear <= 0.0031308 else
                                        1.055 * linear ** (1 / 2.4) - 0.055))))


def palette(uvs, triangles, materials):
    """For a model coloured by materials only: a picture of one square per colour, and texture places (per vertex)
    pointing at the squares. Returns (uvs, RGB bytes of an 8 x 8 grid)."""
    colours, uvs = [], list(uvs)
    for triangle, material in zip(triangles, materials):
        colour = tuple(_srgb(c) for c in material["colour"]) if material else (160, 160, 160)
        if colour not in colours:
            colours.append(colour)
        k = colours.index(colour)
        if k >= 64:
            raise ValueError("up to 64 material colours: bake the rest into one picture")
        for i in triangle:
            uvs[i] = ((k % 8 + 0.5) / 8, (k // 8 + 0.5) / 8)
    pixels = bytearray()
    for y in range(64):
        for x in range(64):
            k = y // 8 * 8 + x // 8
            pixels += bytes(colours[k] if k < len(colours) else (160, 160, 160))
    return uvs, bytes(pixels)


def place(positions, normals, skeleton, height=None, keep=False, turn=False):
    """The model (as meshio gives it) moved into the game's pose. Model files have a character facing +Z (glTF's and
    the mannequin's front); meshio mirrors Z, so half a turn about the height faces them forward again. keep: the
    model is already in the game's place and size (built around the mannequin). Otherwise it is made `height` tall
    (hat and all), stood on the game's soles and centred."""
    way = 1.0 if turn else -1.0
    normals = [(way * n[0], n[1], way * n[2]) for n in normals]
    positions = [(way * p[0], p[1], way * p[2]) for p in positions]
    if not keep:
        low = [min(p[i] for p in positions) for i in range(3)]
        high = [max(p[i] for p in positions) for i in range(3)]
        positions = fit(positions) if not height else [
            ((p[0] - (low[0] + high[0]) / 2) * height / (high[1] - low[1]),
             (p[1] - low[1]) * height / (high[1] - low[1]) + FEET,
             (p[2] - (low[2] + high[2]) / 2) * height / (high[1] - low[1])) for p in positions]
    if any(abs(c) > 4.0 for p in positions for c in p):
        raise ValueError("the model is far too big or far from the middle: import it with a height, "
                         "not \"as built\"")
    return positions, normals


def convert(template, name, model_name, model, picture=None, height=None, keep=False, turn=False,
            skeleton=None):
    """A model file as the rider's files: (rom, bog, report). template: a game rider .rom; name: the texture's name;
    picture: (width, height, RGB) to use for the whole model, else the model's own picture or material colours."""
    info = []
    positions, normals, uvs, triangles = meshio.read_any(model_name, model, info)
    if len(triangles) > LIMIT:
        raise ValueError("%d triangles: a rider can have %d (use Blender's Decimate modifier)" % (len(triangles), LIMIT))
    if not all(math.isfinite(c) for p in positions for c in p):
        raise ValueError("the model has a broken number in it")
    positions, normals = place(positions, normals, skeleton, height, keep, turn)
    notes = []
    if picture is None:
        materials = [m for _, m in info]
        images = {m["image"] for m in materials if m and m["image"]}
        if len(images) > 1 or (images and any(not (m and m["image"]) for m in materials)):
            raise ValueError("the model uses more than one picture, or pictures and plain colours: bake them into "
                             "one picture, or choose a picture for the whole model")
        if images:
            picture = read_png(images.pop())
        else:
            uvs, pixels = palette(uvs, triangles, materials)
            picture = (64, 64, pixels)
            if all(m is None for m in materials):
                notes.append("no picture and no material colours: the rider is plain grey")
    bones = assign(positions, triangles, [n for n, _ in info], skeleton)
    wide = max(p[0] for p in positions) - min(p[0] for p in positions)
    if wide < 0.6 * (max(p[1] for p in positions) - min(p[1] for p in positions)):
        notes.append("the model is narrow: its arms should be held out to the sides, as the mannequin's are")
    width, tall, rgb = picture
    bog = models.write_bog(resize(rgb, width, tall), SIDE, SIDE)
    rom = write_rom(template, [name], [(0, positions, normals, uvs, bones, triangles)])
    return rom, bog, {"triangles": len(triangles), "bones": len(set(bones)), "notes": notes}


def texture_name(rider):
    return "rider_" + rider


def shape_files(rider):
    """Where an imported shape's files go, under the mods' files folder: (rom paths, texture paths).
    The race looks rider pictures up by name in the game's own rider folders and Characters\\GEN only (a new
    folder's picture is never found); the menu looks in FrontEnd\\Characters."""
    return ((Path("Characters") / rider / (rider + ".rom"), Path("FrontEnd") / "Characters" / (rider + ".rom")),
            (Path("Characters") / "GEN" / (texture_name(rider) + ".bog"),
             Path("FrontEnd") / "Characters" / (texture_name(rider) + ".bog")))


def import_model(base_folder, files, rider, model_name, model, picture=None, height=None, keep=False, turn=False):
    """Writes the shape into the rider copy's files. base_folder: the game's Characters\\<Model> of its base."""
    template = next(f for f in base_folder.iterdir() if f.suffix.lower() == ".rom").read_bytes()
    skeleton = joints(next(f for f in base_folder.iterdir() if f.suffix.lower() == ".bas").read_bytes())
    rom, bog, report = convert(template, texture_name(rider), model_name, model, picture, height, keep, turn,
                               skeleton)
    roms, bogs = shape_files(rider)
    for paths, data in ((roms, rom), (bogs, bog)):
        for path in paths:
            (files / path).parent.mkdir(parents=True, exist_ok=True)
            (files / path).write_bytes(data)
    return report


# ---- the mannequin to model around ---------------------------------------------------------------

def _tube(mesh, a, b, ra, rb, uv, sides=8, rings=4):
    """A closed tapering tube from a to b added to mesh = (positions, normals, uvs, triangles)."""
    pos, nor, uvs, tris = mesh
    axis = [b[i] - a[i] for i in range(3)]
    length = math.sqrt(sum(x * x for x in axis))
    w = [x / length for x in axis]
    u = (w[2], 0.0, -w[0]) if abs(w[1]) < 0.9 else (w[1], -w[0], 0.0)
    n = math.sqrt(sum(x * x for x in u))
    u = [x / n for x in u]
    v = (w[1] * u[2] - w[2] * u[1], w[2] * u[0] - w[0] * u[2], w[0] * u[1] - w[1] * u[0])
    first = len(pos)
    for r in range(rings + 1):
        t = r / rings
        radius = ra + (rb - ra) * t
        for s in range(sides):
            angle = 2 * math.pi * s / sides
            out = [u[i] * math.cos(angle) + v[i] * math.sin(angle) for i in range(3)]
            pos.append(tuple(a[i] + axis[i] * t + out[i] * radius for i in range(3)))
            nor.append(tuple(out))
            uvs.append(uv)
    for r in range(rings):
        for s in range(sides):
            p = first + r * sides + s
            q = first + r * sides + (s + 1) % sides
            tris += [(p, q, q + sides), (p, q + sides, p + sides)]
    for end, ring, way in ((a, 0, -1), (b, rings, 1)):
        centre = len(pos)
        pos.append(tuple(end))
        nor.append(tuple(way * x for x in w))
        uvs.append(uv)
        for s in range(sides):
            p = first + ring * sides + s
            q = first + ring * sides + (s + 1) % sides
            tris.append((centre, q, p) if way < 0 else (centre, p, q))


def mannequin(skeleton):
    """A plain figure in the game's pose, as an .obj to model around: one object per bone, named as PARTS knows it."""
    named = {bone: part for part, bone in PARTS.items()}
    out, first = ["# The game's standing rider: model around it, keep its place and size, and import \"as built\"."], 1
    for bone, start, end, thick in BONES:
        a = skeleton[start]
        b = skeleton[end] if isinstance(end, int) else tuple(a[k] + end[k] for k in range(3))
        mesh = ([], [], [], [])
        _tube(mesh, a, b, thick * 0.8, thick * 0.8, (0, 0), sides=8, rings=1)
        out.append("o " + named[bone])
        out += ["v %.4f %.4f %.4f" % p for p in mesh[0]]                     # +z forward, the character's right -x
        out[-len(mesh[0]):] = ["v %.4f %.4f %.4f" % (-p[0], p[1], p[2]) for p in mesh[0]]
        out += ["f %d %d %d" % (t[0] + first, t[2] + first, t[1] + first) for t in mesh[3]]
        first += len(mesh[0])
    return "\n".join(out) + "\n"


def main(argv):
    args, options = [], {"height": None, "keep": False, "turn": False}
    words = iter(argv[1:])
    for word in words:
        if word == "--height":
            options["height"] = float(next(words))
        elif word in ("--keep", "--turn"):
            options[word[2:]] = True
        else:
            args.append(word)
    if len(args) == 3 and args[0] == "template":
        folder = Path(args[1]) / "Characters" / "Male1"
        skeleton = joints(next(f for f in folder.iterdir() if f.suffix.lower() == ".bas").read_bytes())
        Path(args[2]).write_text(mannequin(skeleton), "utf-8")
        return 0
    if len(args) in (5, 6) and args[0] == "import":
        disc, files, rider, model = Path(args[1]), Path(args[2]), args[3], Path(args[4])
        import track_editor                      # for the copy list and the base's folder
        base = track_editor.read_rider_copies(files / "riders.txt").get(rider)
        if not base:
            raise SystemExit("no rider copy called %s (make one first)" % rider)
        folder = disc / "Characters" / dict(track_editor.original_riders(disc))[base]
        picture = read_png(Path(args[5]).read_bytes()) if len(args) == 6 else None
        print(import_model(folder, files, rider, model.name, model.read_bytes(), picture, **options))
        return 0
    print(__doc__)
    return 1


if __name__ == "__main__":
    sys.exit(main(sys.argv))
