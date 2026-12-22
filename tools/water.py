"""Water and boost pads of your own maps: what the Studio's boxes and objects say, written as two small text files
beside the map for the game's renderer (src/render/water.h) and its physics (src/decomp/boost_pads.c).
The game itself reads the water's boxes from the .row, by their name."""
import math
import re
import struct

import models
import track_data

PREFIX = "WaterBox own"         # the disc's are plain "waterbox": those are the original track's sea
MOST = 32                       # src/render/water.h WATER_MOST
PADS_MOST = 128                 # src/decomp/boost_pads.h
SURFACE = 20                    # Setup/Materials.xml: Water
COLOUR, MURK = "#1d5a68", 0.35  # of deep water by plain day, and how little is seen through it

# the two pads: what each is called, how hard it pushes, and its colours
PADS = {"Boost pad": (1.0, (28, 30, 36), (255, 150, 20)), "Strong boost pad": (1.7, (28, 30, 36), (40, 190, 255))}
PAD_SIZE = (4.0, 6.0, 0.14)     # wide, long, high


def stem(label):
    return "mod_" + label.replace(" ", "_")


def is_own(name):
    return name.lower().startswith(PREFIX.lower())


def upright(rotation):
    """A box's rotation with only its heading kept: water does not stand at a slope."""
    heading = math.atan2(rotation[6], rotation[8])
    c, s = math.cos(heading), math.sin(heading)
    return [c, 0.0, -s, 0.0, 1.0, 0.0, s, 0.0, c]


def sheets(row):
    """The map's own water, as the game will have it: the top of each box."""
    found = []
    for box in track_data.boxes(bytes(row)):
        if is_own(box["name"]) and min(box["size"]) > 0:
            r = upright(box["rotation"])
            x, y, z = box["position"]
            found.append({"at": (x, y + box["size"][1] / 2, z), "along": (r[0], r[2]),
                          "half": (box["size"][0] / 2, box["size"][2] / 2)})
    return found[:MOST]


def covers(found, x, y, z):
    """As Water_Covers in water.c."""
    for s in found:
        dx, dz, (ax, az) = x - s["at"][0], z - s["at"][2], s["along"]
        if y < s["at"][1] - 0.1 and abs(dx * ax + dz * az) <= s["half"][0] and abs(dz * ax - dx * az) <= s["half"][1]:
            return True
    return False


def wet(kdt, disc_kdt, found):
    """The ground of an original track under the map's own water drives as water; elsewhere as it did. True if any changed."""
    count = struct.unpack_from("<I", kdt, 0)[0]
    if count != struct.unpack_from("<I", disc_kdt, 0)[0]:
        return False
    changed = False
    for i in range(count):
        at = 4 + i * 92 + 88
        kind = struct.unpack_from("<I", disc_kdt, at)[0]
        box = struct.unpack_from("<6f", kdt, at - 24)
        if found and covers(found, (box[0] + box[3]) / 2, (box[1] + box[4]) / 2, (box[2] + box[5]) / 2):
            kind = SURFACE
        if struct.unpack_from("<I", kdt, at)[0] != kind:
            struct.pack_into("<I", kdt, at, kind)
            changed = True
    return changed


def _write(path, lines):
    if lines:
        text = "\n".join(" ".join(f"{v:.5g}" if abs(v) < 1 else f"{v:.3f}" for v in line) for line in lines) + "\n"
        if not path.is_file() or path.read_text("ascii") != text:
            path.write_text(text, "ascii")
    else:
        path.unlink(missing_ok=True)


def look(wanted):
    """A map's "water" in track.json, checked: {"colour": "#rrggbb", "murk": 0 to 1}."""
    wanted = wanted or {}
    colour = str(wanted.get("colour", COLOUR))
    if not re.fullmatch(r"#[0-9a-fA-F]{6}", colour):
        raise ValueError("the water's colour must look like #1d5a68")
    return {"colour": colour, "murk": round(max(0.0, min(1.0, float(wanted.get("murk", MURK)))), 3)}


def write(files, row, wanted):
    """water.txt and boost.txt in a map's files folder; neither when there is nothing to say."""
    wanted = look(wanted)
    colour, murk = [int(wanted["colour"][i:i + 2], 16) / 255 for i in (1, 3, 5)], wanted["murk"]
    _write(files / "water.txt", [[*s["at"], *s["along"], *s["half"], *colour, murk] for s in sheets(row)])
    power = {stem(label).lower() + ".clm": p[0] for label, p in PADS.items()}
    pads = []
    for o in track_data.objects(bytes(row)):
        if o["name"].lower() in power:
            pads.append([*o["position"], *o["rotation"], o["size"][0] * PAD_SIZE[0] / 2, o["size"][2] * PAD_SIZE[1] / 2,
                         power[o["name"].lower()]])
    _write(files / "boost.txt", pads[:PADS_MOST])


def _pad_picture(ground, bright, side=128):
    """Three arrow heads pointing the way the pad is ridden (up the picture), and a bright rim."""
    out = bytearray()
    for y in range(side):
        for x in range(side):
            u, v = abs(x + 0.5 - side / 2) / (side / 2), (y + 0.5) / side
            on = u > 0.9 or v < 0.05 or v > 0.95 or (u < 0.72 and 0.12 < v < 0.94 and ((v - 0.3 * u - 0.1) * 4) % 1 < 0.5 and v - 0.3 * u > 0.1)
            out += bytes(bright if on else ground)
    return models.write_bog(bytes(out), side, side)


def make_pads(disc, folder):
    """The pads as two of the user's own shapes, made when they are first wanted; {label: stem}."""
    w, l, h = PAD_SIZE
    x, z, low = w / 2, l / 2, -0.25                 # let into the ground a little: it is not quite even
    top = [((-x, h, z), (0, 0)), ((x, h, z), (1, 0)), ((x, h, -z), (1, 1)), ((-x, h, -z), (0, 1))]
    rim = 0.02
    faces = [([p for p, _ in top], [t for _, t in top], (0, 1, 0))]
    ends = [(-x, z), (x, z), (x, -z), (-x, -z)]
    for (ax, az), (bx, bz) in zip(ends, ends[1:] + ends[:1]):
        faces.append(([(ax * 1.03, low, az * 1.02), (bx * 1.03, low, bz * 1.02), (bx, h, bz), (ax, h, az)],
                      [(rim, rim), (rim, 1 - rim), (rim * 2, 1 - rim), (rim * 2, rim)], (ax + bx, 0, az + bz)))
    verts = []
    for points, uvs, outward in faces:
        n = models.normal(*points[:3])
        order = (0, 1, 2, 0, 2, 3)
        if sum(a * b for a, b in zip(n, outward)) < 0:
            n, order = [-c for c in n], (0, 2, 1, 0, 3, 2)
        verts += [(list(points[i]), n, uvs[i], models.shade(n)) for i in order]
    made = {}
    for label, (_, ground, bright) in PADS.items():
        if not (folder / label / "model.json").is_file():
            models.make(disc, folder, label, verts, _pad_picture(ground, bright), False,
                        {"shape": "boost", "width": w, "length": l, "height": h})
        made[label] = stem(label)
    return made
