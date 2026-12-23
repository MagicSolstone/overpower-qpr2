"""Vehicle physics files: Cars\\<Name>\\<Name>.params. See docs\\vehicle-format.md.

A vehicle's file only names what differs from Generic\\Generic.params. This reads
both, gives every setting with its default and the vehicle's value, and writes back
a new vehicle file holding just the differences."""
import re
from pathlib import Path

# a list of numbers: (count setting, list setting, numbers per line)
CURVES = {
    "ENGINETORQUECURVE": ("NENGINEBINS", 1), "BRAKECURVE": ("NBRAKEBINS", 1),
    "GEARRATIOS": ("NGEARS", 3), "CORNERINGFORCECURVE": ("NCORNERINGFORCEBINS", 1),
    "ANGDAMPINGCURVE": ("NANGDAMPINGBINS", 1), "SIDEFORCECURVE": ("NSIDEFORCEBINS", 1),
    "SLIDESCALECURVE": ("NSLIDESCALEBINS", 1), "STEERRATECURVE": ("NSTEERRATEBINS", 1),
}
COUNT_OF = {count: curve for curve, (count, _) in CURVES.items()}
WHEEL_KEYS = ["WHEELOFFSET", "WHEELMASS", "WHEELRADIUS", "WHEELWIDTH", "WHEELMINPOS",
              "WHEELMAXPOS", "WHEELMAXVEL", "WHEELSTIFFNESS", "WHEELDAMPING"]


def numbers(text):
    return [float(w) for w in re.findall(r"[-+]?\d*\.?\d+(?:[eE][-+]?\d+)?", text)]


def parse(text):
    """The settings of a file in order: [{key, values, curve, atv, comment, wheel}].
    values is a list of numbers (a list of lines for curves); words are kept as is."""
    out, atv, wheel = [], False, None
    lines = text.replace("\r", "").split("\n")
    i = 0
    while i < len(lines):
        raw = lines[i]
        i += 1
        body, _, comment = raw.partition("//")
        words = body.split()
        if not words:
            continue
        key = words[0].upper()
        if key == "ATV_BEGIN":
            atv = True
            continue
        if key == "ATV_END":
            atv = False
            continue
        if key in ("END",):
            continue
        if key == "WHEEL":
            wheel = int(words[1])
            continue
        if key in COUNT_OF:
            continue                                     # the count follows from the list
        if key in CURVES:
            count, width = CURVES[key]
            rows = [numbers(body)] if len(words) > 1 else []
            while i < len(lines) and (len(rows) < _count(out, text, key, lines)):
                row = lines[i].partition("//")[0]
                i += 1
                if row.strip():
                    rows.append(numbers(row))
            out.append({"key": key, "values": rows, "curve": True, "atv": atv,
                        "comment": comment.strip(), "wheel": None})
            continue
        vals = []
        for w in words[1:]:
            try:
                vals.append(float(w))
            except ValueError:
                vals.append(w)
        out.append({"key": key, "values": vals, "curve": False, "atv": atv,
                    "comment": comment.strip(), "wheel": wheel if key in WHEEL_KEYS else None})
    return out


def _count(out, text, key, lines):
    """How many lines the list has, from its NxxxBINS line."""
    count_key = CURVES[key][0]
    m = re.search(r"(?im)^\s*" + count_key + r"\s+(\d+)", "\n".join(lines))
    return int(m.group(1)) if m else 0


def ident(s):
    """A setting's name in the page: wheel settings carry the wheel number."""
    return s["key"] if s["wheel"] is None else f"{s['key']}#{s['wheel']}"


def merged(generic_text, car_text):
    """Every setting: generic value, the vehicle's value, and whether it differs."""
    base = {ident(s): s for s in parse(generic_text)}
    own = {ident(s): s for s in parse(car_text)} if car_text else {}
    items = []
    for k, s in base.items():
        mine = own.get(k, s)
        items.append({"id": k, "key": s["key"], "wheel": s["wheel"], "curve": s["curve"],
                      "atv": s["atv"], "comment": s["comment"], "default": s["values"],
                      "values": mine["values"], "changed": mine["values"] != s["values"]})
    for k, s in own.items():                             # a setting only this vehicle has
        if k not in base:
            items.append({"id": k, "key": s["key"], "wheel": s["wheel"], "curve": s["curve"],
                          "atv": s["atv"], "comment": s["comment"], "default": s["values"],
                          "values": s["values"], "changed": False, "extra": True})
    return items


def fmt(v):
    if isinstance(v, str):
        return v
    return ("%g" % round(v, 5))


def write(name, items):
    """The text of a vehicle file holding only what differs from the defaults."""
    std, atv = [], []
    wheels = {}
    for s in items:
        if s["values"] == s["default"] and not s.get("extra"):
            continue
        if s["curve"]:
            count = CURVES[s["key"]][0]
            lines = [f"{count}\t{len(s['values'])}", s["key"]]
            lines += ["\t" + "\t".join(fmt(v) for v in row) for row in s["values"]]
        else:
            lines = [f"{s['key']}\t" + "\t".join(fmt(v) for v in s["values"])]
        if s["wheel"] is not None:
            wheels.setdefault(s["wheel"], []).append(lines)
        else:
            (atv if s["atv"] else std).append(lines)
    text = [f"//", f"// {name} parameters (written by the vehicle editor: only what differs from Generic)", "//", ""]
    for lines in std:
        text += lines
    for n in sorted(wheels):
        text += ["", f"WHEEL\t{n}"]
        for lines in wheels[n]:
            text += lines
    if wheels:
        text.insert(len(text), "")
    text += ["", "END", ""]
    if atv:
        text += ["ATV_BEGIN"]
        for lines in atv:
            text += lines
        text += ["ATV_END", ""]
    return "\n".join(text)


def vehicles(cars):
    return sorted(p.name for p in Path(cars).iterdir()
                  if p.is_dir() and p.name != "Generic" and (p / (p.name + ".params")).is_file())


# ---- parts and layout ---------------------------------------------------------
import struct

import romwalk

# a part's model, and the point in <Name>.pts it is placed at (the body sits at the origin)
PART_POINT = {"Body": None, "Handlebars": "handlebarscentre", "Exhaust": "exhaustcentre",
              "FLWishbone": "flsuspcentre", "FRWishbone": "frsuspcentre", "RearTrailArm": "rsuspcentre",
              "RearShock": "rshockpivot", "FLMudguard": "flmudguardcentre", "FRMudguard": "frmudguardcentre",
              "RLMudguard": "rlmudguardcentre", "RRMudguard": "rrmudguardcentre"}


def car_parts(data):
    """The meshes of a vehicle part .rom as [(texture number, [triangles], [(position, uv)])].
    These files hold other data between the meshes, so the headers are searched for;
    a few small parts (the mudguards) are laid out differently and come back empty."""
    out, n = [], len(data)
    at = 0x48 + 140 * struct.unpack_from("<I", data, 0x0C)[0]
    while at < n - 48:
        h = struct.unpack_from("<12i", data, at)
        if h[9] == -1 and 0 < h[5] < 30000 and 0 < h[8] < 30000 and h[1] >= -1 \
                and at + 48 + 12 * h[5] + 56 * h[8] <= n:
            tris = [struct.unpack_from("<3I", data, at + 48 + 12 * i) for i in range(h[5])]
            if all(max(t) < h[8] for t in tris):
                s = at + 48 + 12 * h[5]
                verts = [(struct.unpack_from("<3f", data, s + 56 * i), struct.unpack_from("<2f", data, s + 56 * i + 24))
                         for i in range(h[8])]
                out.append((h[1], tris, verts))
                at = s + 56 * h[8]
                continue
        at += 4
    return out


def read_points(data):
    """The points of a .pts file: [{name, position, rotation}]."""
    if data[:5] != b"POINT":
        raise ValueError("not a points file")
    count = struct.unpack_from("<I", data, 16)[0]
    out = []
    for i in range(count):
        rec = data[20 + 80 * i:100 + 80 * i]
        floats = struct.unpack_from("<12f", rec, 32)
        out.append({"name": rec[:32].split(b"\0")[0].decode("latin-1"),
                    "position": list(floats[:3]), "rotation": list(floats[3:])})
    return out


SMOKE_DOWN = .42                                            # sub_000A4DE0


def with_smoke(data, places):
    """The points file with the exhaust smoke at these places: the game's own two points at the first, and two more
    points for each of the others, which src/decomp/vehicles_ext.c takes as they are: the height the game takes off its
    own two is already off them."""
    count = struct.unpack_from("<I", data, 16)[0]
    out = bytearray(data[:20 + 80 * count])
    names = [out[20 + 80 * i:52 + 80 * i].split(b"\0")[0].decode("latin-1") for i in range(count)]
    for k, place in enumerate(places):
        for way in ("on", "off"):
            like = "exhaust%ssmokecentre" % way
            if like not in names:
                raise ValueError("this vehicle has no place for exhaust smoke")
            at = 20 + 80 * names.index(like)
            if k:
                rec = bytearray(out[at:at + 80])
                rec[:32] = ("exhaust%ssmoke%dcentre" % (way, k + 1)).encode().ljust(32, b"\0")
                at = len(out)
                out += rec
            struct.pack_into("<3f", out, at + 32, place[0], place[1] - (SMOKE_DOWN if k else 0), place[2])
    struct.pack_into("<I", out, 16, (len(out) - 20) // 80)
    return bytes(out + data[20 + 80 * count:])


def write_points(data, points):
    """The same file with the positions replaced; the order and the rest are kept."""
    out = bytearray(data)
    if len(points) != struct.unpack_from("<I", data, 16)[0]:
        raise ValueError("the number of points cannot change")
    for i, p in enumerate(points):
        struct.pack_into("<3f", out, 20 + 80 * i + 32, *[float(v) for v in p["position"]])
    return bytes(out)


def mesh_flat(data):
    """Triangles as one list of x,y,z numbers per mesh part, for drawing."""
    return [[c for tri in tris for i in tri for c in verts[i][0]] for _, tris, verts in car_parts(data)]


# ---- replacing a part's mesh ----------------------------------------------------------------
def part_spans(data):
    """Where each mesh of a vehicle part .rom lies: [(header offset, triangles, vertices, end)]."""
    out, n = [], len(data)
    at = 0x48 + 140 * struct.unpack_from("<I", data, 0x0C)[0]
    while at < n - 48:
        h = struct.unpack_from("<12i", data, at)
        if h[9] == -1 and 0 < h[5] < 30000 and 0 < h[8] < 30000 and h[1] >= -1 \
                and at + 48 + 12 * h[5] + 56 * h[8] <= n:
            end = at + 48 + 12 * h[5] + 56 * h[8]
            tris = struct.unpack_from("<%dI" % (3 * h[5]), data, at + 48)
            if max(tris) < h[8]:
                out.append((at, h[5], h[8], end))
                at = end
                continue
        at += 4
    return out


def replace_mesh(data, index, positions, normals, uvs, triangles, colour=0xFF7F7F7F):
    """The same .rom with mesh number `index` (of part_spans) swapped for a new mesh, keeping its
    header (texture and the rest), the points and everything else in the file.
    positions, normals: lists of (x, y, z); uvs: (u, v); triangles: (a, b, c) indices."""
    at, tris, verts, end = part_spans(data)[index]
    head = bytearray(data[at:at + 48])
    struct.pack_into("<i", head, 20, len(triangles))
    struct.pack_into("<i", head, 32, len(positions))
    body = bytearray(b"".join(struct.pack("<3I", *t) for t in triangles))
    for p, n, uv in zip(positions, normals, uvs):
        body += struct.pack("<8f4fIf", *p, *n, *uv, 0, 0, 0, 0, colour, 0)
    out = bytearray(data[:at]) + head + body + data[end:]
    if index == len(part_spans(data)) - 1 or True:      # the box in the header describes all the meshes
        low = [min(p[i] for p in positions) for i in range(3)]
        high = [max(p[i] for p in positions) for i in range(3)]
        old = struct.unpack_from("<6f", data, 0x30)
        struct.pack_into("<6f", out, 0x30, *[min(a, b) for a, b in zip(old[:3], low)],
                         *[max(a, b) for a, b in zip(old[3:], high)])
    return bytes(out)


def box_mesh(half, centre=(0, 0, 0), uv=(0.25, 0.5)):
    """A closed box as (positions, normals, uvs, triangles)."""
    hx, hy, hz = half
    faces = [((1, 0, 0), [(1, -1, -1), (1, 1, -1), (1, 1, 1), (1, -1, 1)]),
             ((-1, 0, 0), [(-1, -1, 1), (-1, 1, 1), (-1, 1, -1), (-1, -1, -1)]),
             ((0, 1, 0), [(-1, 1, -1), (-1, 1, 1), (1, 1, 1), (1, 1, -1)]),
             ((0, -1, 0), [(-1, -1, 1), (-1, -1, -1), (1, -1, -1), (1, -1, 1)]),
             ((0, 0, 1), [(-1, -1, 1), (1, -1, 1), (1, 1, 1), (-1, 1, 1)]),
             ((0, 0, -1), [(1, -1, -1), (-1, -1, -1), (-1, 1, -1), (1, 1, -1)])]
    pos, nor, uvs, tris = [], [], [], []
    for normal, corners in faces:
        base = len(pos)
        for c in corners:
            pos.append((centre[0] + c[0] * hx, centre[1] + c[1] * hy, centre[2] + c[2] * hz))
            nor.append(normal)
            uvs.append(uv)
        tris += [(base, base + 1, base + 2), (base, base + 2, base + 3)]
    return pos, nor, uvs, tris


# ---- paint: the vehicle's texture (.bog) -----------------------------------------------------
def texture_name(cars, name):
    """The vehicle's own texture file name, such as Tpage2WB.bog."""
    found = sorted(p.name for p in (cars / name).glob("*.bog"))
    return found[0] if found else None


def _alpha_block(alphas):
    high, low = max(alphas), min(alphas)
    if high == low:
        return bytes([high, low]) + bytes(6)
    table = [high, low] + [((7 - i) * high + i * low) // 7 for i in range(1, 7)]
    bits = 0
    for i, a in enumerate(alphas):
        bits |= min(range(8), key=lambda k: abs(table[k] - a)) << (3 * i)
    return bytes([high, low]) + bits.to_bytes(6, "little")


def encode_bog(template, rgba, width, height):
    """A .bog like `template` (same size, mip levels and DXT kind) holding the picture rgba
    (width*height*4 bytes, top row first, the same size as the template)."""
    import models
    head = struct.unpack_from("<8s8I", template, 0)
    w, h, levels = head[3], head[4], head[5]
    if (width, height) != (w, h):
        raise ValueError("the picture must be %dx%d" % (w, h))
    kind = template[40 + 84:40 + 88]
    if kind not in (b"DXT1", b"DXT5"):
        raise ValueError("unsupported texture kind")
    pixels, out = bytes(rgba), bytearray()
    for _ in range(levels):
        for y in range(0, h, 4):
            for x in range(0, w, 4):
                block = [pixels[(min(y + j, h - 1) * w + min(x + i, w - 1)) * 4:
                                (min(y + j, h - 1) * w + min(x + i, w - 1)) * 4 + 4]
                         for j in range(4) for i in range(4)]
                if kind == b"DXT5":
                    out += _alpha_block([b[3] for b in block])
                out += models._block([tuple(b[:3]) for b in block])
        nw, nh = max(1, w // 2), max(1, h // 2)
        half = bytearray()
        for y in range(nh):
            for x in range(nw):
                at = [min(2 * y + j, h - 1) * w * 4 + min(2 * x + i, w - 1) * 4 for j in range(2) for i in range(2)]
                half += bytes(sum(pixels[a + k] for a in at) // 4 for k in range(4))
        pixels, w, h = bytes(half), nw, nh
    if len(out) != head[7] - 128:
        raise ValueError("texture size mismatch")
    return template[:40 + 128] + bytes(out)


def shift_part(data, d):
    """The part .rom with every vertex and curved patch of every mesh moved by d = (x, y, z)."""
    out = bytearray(data)
    for at, h, _ in romwalk.walk(data)[0]:
        first = at + 48 + 12 * h[5] + 56 * h[8]
        for b in range(h[6]):                           # 16 control points: x[16] y[16] z[16]
            spot = first + 672 * b + 12
            f = struct.unpack_from("<48f", data, spot)
            struct.pack_into("<48f", out, spot, *[v + d[i // 16] for i, v in enumerate(f)])
    for at, tris, verts, end in part_spans(data):
        start = at + 48 + 12 * tris
        for i in range(verts):
            o = start + 56 * i
            struct.pack_into("<3f", out, o, *[a + b for a, b in zip(struct.unpack_from("<3f", out, o), d)])
    low = struct.unpack_from("<6f", out, 0x30)
    struct.pack_into("<6f", out, 0x30, *[a + b for a, b in zip(low[:3], d)], *[a + b for a, b in zip(low[3:], d)])
    return bytes(out)


def shift_points(data, d):
    points = read_points(data)
    for p in points:
        p["position"] = [a + b for a, b in zip(p["position"], d)]
    return write_points(data, points)
