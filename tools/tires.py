"""Makes a vehicle's own tires from a short description (docs/vehicle-format.md, "Tires for one vehicle").

A description ("spec") is what the Studio's Tires page keeps in vehicle_tires.json:

    {"style": "knobby", "front": {"radius": 0.27, "width": 0.3}, "rear": {...}, "tread": "blocks", ...}

Nothing here comes from the game: shapes and pictures are worked out from the numbers. A wheel is made as a left
wheel: the axle along x, the outside at -x, centred on the hub. The game's own wheel files only lend their frame.
"""
import math
import random
import re
import struct

import models
import romwalk
import vehicles

TREADS = ("blocks", "bars", "paddles", "ribs", "smooth", "flange")
RIMS = ("steel", "spokes", "beadlock", "wood", "solid")
# name: (lowest, highest)
SIZES = {"radius": (0.15, 0.55), "width": (0.06, 0.60)}
RANGES = {"lugs": (6, 40), "depth": (0.0, 0.07), "round": (0.0, 1.0), "rimSize": (0.3, 0.92), "spokes": (3, 16),
          "stripeWidth": (0.0, 1.0)}
COLOURS = ("tire", "rim", "accent", "stripe")


def _style(label, about, front, rear, tread, lugs, depth, roundness, rim, rim_size, spokes, tire, rim_colour, accent,
           stripe="#e8e4da", stripe_width=0.0):
    return {"label": label, "about": about, "front": dict(zip(("radius", "width"), front)),
            "rear": dict(zip(("radius", "width"), rear)), "tread": tread, "lugs": lugs, "depth": depth,
            "round": roundness, "rim": rim, "rimSize": rim_size, "spokes": spokes, "tire": tire,
            "rimColour": rim_colour, "accent": accent, "stripe": stripe, "stripeWidth": stripe_width}


STYLES = {
    "knobby": _style("Knobby", "Square blocks, the everyday race tire.", (.27, .28), (.27, .38), "blocks", 18, .022, .35,
                     "steel", .52, 5, "#232326", "#b9bdc4", "#3a3d42"),
    "mud": _style("Mud", "Tall slanted bars that dig in.", (.31, .30), (.32, .40), "bars", 14, .04, .3,
                  "beadlock", .5, 5, "#1f1f21", "#3b3e44", "#d8661a"),
    "paddle": _style("Sand paddle", "Scoops across the tire, like on dune racers.", (.27, .26), (.29, .44), "paddles", 12, .045, .45,
                     "spokes", .52, 5, "#29282a", "#d9b23c", "#2a2a2e"),
    "street": _style("Street", "Low and wide with plain grooves.", (.25, .30), (.26, .42), "ribs", 20, .01, .08,
                     "spokes", .72, 6, "#1d1d20", "#c9ccd2", "#8f1d1d"),
    "balloon": _style("Balloon", "Fat, soft and round.", (.31, .40), (.33, .52), "smooth", 12, .0, 1.0,
                      "steel", .36, 5, "#2b2b2e", "#e9e6dc", "#b3261e", "#e8e4da", .35),
    "monster": _style("Monster", "Far too big, on purpose.", (.44, .40), (.46, .50), "bars", 12, .055, .4,
                      "beadlock", .46, 5, "#1e1e20", "#8b9099", "#e0b020"),
    "wagon": _style("Wagon wheel", "Wood spokes and an iron band.", (.36, .09), (.42, .10), "smooth", 12, .0, .0,
                    "wood", .88, 12, "#3d3b3a", "#7a5230", "#2c2a29"),
    "minecart": _style("Mine cart", "Small iron wheels with a flange.", (.20, .13), (.20, .13), "flange", 12, .035, .0,
                       "solid", .8, 6, "#5b5f66", "#4a4d52", "#8a4b2a"),
}


def default_spec(style="knobby"):
    return check({"style": style})


def check(sent):
    """A complete, safe description from what was sent; anything missing is taken from its style."""
    style = str(sent.get("style") or "knobby")
    if style not in STYLES:
        raise ValueError("no such tire type")
    base, out = STYLES[style], {"style": style}

    def number(value, low, high, what):
        value = float(value)
        if not (low - 1e-6 <= value <= high + 1e-6):            # also refuses NaN
            raise ValueError("%s must be %g to %g" % (what, low, high))
        return round(min(high, max(low, value)), 4)
    for end in ("front", "rear"):
        given = sent.get(end) or {}
        out[end] = {k: number(given.get(k, base[end][k]), *SIZES[k], end + " " + k) for k in SIZES}
    for key, limits in RANGES.items():
        out[key] = number(sent.get(key, base[key]), *limits, key)
    out["lugs"], out["spokes"] = int(round(out["lugs"])), int(round(out["spokes"]))
    for key, choices in (("tread", TREADS), ("rim", RIMS)):
        out[key] = str(sent.get(key, base[key]))
        if out[key] not in choices:
            raise ValueError("no such " + key)
    for key in ("tire", "rimColour", "accent", "stripe"):
        out[key] = str(sent.get(key, base[key])).lower()
        if not re.fullmatch(r"#[0-9a-f]{6}", out[key]):
            raise ValueError("a colour is # and six digits")
    return out


# ---- the picture: a sheet of plain swatches, four by four, the bottom row a strip for the sidewall --------------
SHEET = 128
CELL = SHEET // 4
SWATCH = {"valley": (0, 0), "top": (1, 0), "edge": (2, 0), "rim": (0, 1), "rimdark": (1, 1), "accent": (2, 1),
          "back": (3, 1), "rimlight": (3, 0)}


def _rgb(text):
    return [int(text[i:i + 2], 16) for i in (1, 3, 5)]


def _mix(a, b, t):
    return [x + (y - x) * t for x, y in zip(a, b)]


def picture(spec):
    """The tire's picture as rows of r g b bytes, SHEET x SHEET."""
    tire, rim, accent, stripe = (_rgb(spec[k]) for k in ("tire", "rimColour", "accent", "stripe"))
    black, white = [0, 0, 0], [255, 255, 255]
    plain = {"valley": (_mix(tire, black, .38), 5), "top": (_mix(tire, white, .13), 9), "edge": (_mix(tire, black, .16), 6),
             "rim": (rim, 7), "rimdark": (_mix(rim, black, .5), 6), "accent": (accent, 6),
             "back": (_mix(rim, black, .78), 4), "rimlight": (_mix(rim, white, .3), 5)}
    cells = {place: plain[name] for name, place in SWATCH.items()}
    dice, out = random.Random(7), bytearray()
    for y in range(SHEET):
        for x in range(SHEET):
            if y >= 2 * CELL:                                   # the sidewall, from the rim (top) to the shoulder
                v = (y - 2 * CELL) / (2 * CELL - 1)
                colour = _mix(tire, black, .1 + .15 * abs(v - .5))
                if abs(v - .16) < .02 or abs(v - .84) < .02:    # moulding lines
                    colour = _mix(tire, white, .16)
                half = spec["stripeWidth"] * .3
                if half and abs(v - .5) < half:
                    colour = stripe
                grain = 5
            else:
                colour, grain = cells.get((x // CELL, y // CELL), (tire, 5))
                if spec["rim"] == "wood" and (x // CELL, y // CELL) == SWATCH["rim"]:
                    colour = _mix(colour, black, .22 * (.5 + .5 * math.sin(x * 1.7 + math.sin(y * .35))))
            shift = dice.uniform(-grain, grain)
            out += bytes(max(0, min(255, int(c + shift))) for c in colour)
    return bytes(out)


def texture(spec):
    return models.write_bog(picture(spec), SHEET, SHEET)


# ---- the shape ---------------------------------------------------------------------------------------------------
class Shape:
    def __init__(self):
        self.pos, self.nor, self.uv, self.tri = [], [], [], []

    def vert(self, p, n, uv):
        self.pos.append(p)
        self.nor.append(n)
        self.uv.append(uv)
        return len(self.pos) - 1

    def face(self, corners, name, normal=None, normals=None):
        """A flat piece of three or four corners, wound so that its front is on its normal's side."""
        if normal is None and normals is None:
            normal = models.normal(corners[0], corners[1], corners[2])
        places = _swatch(name) if isinstance(name, str) else name
        at = [self.vert(p, normals[i] if normals else normal, places[i]) for i, p in enumerate(corners)]
        mean = [sum(n[k] for n in (normals or [normal])) for k in range(3)]
        side = models.normal(corners[0], corners[1], corners[2])
        flip = sum(a * b for a, b in zip(side, mean)) < 0
        for t in ([(0, 1, 2), (0, 2, 3)] if len(corners) == 4 else [(0, 1, 2)]):
            a, b, c = (at[i] for i in t)
            self.tri.append((a, c, b) if flip else (a, b, c))

    def done(self):
        return self.pos, self.nor, self.uv, self.tri


def _swatch(name):
    """Four places well inside a swatch, so that smaller versions of the picture do not mix it with its neighbours."""
    cx, cy = SWATCH[name]
    low, high = .25, .75
    return [((cx + a) * CELL / SHEET, (cy + b) * CELL / SHEET) for a, b in ((low, low), (high, low), (high, high), (low, high))]


def around(x, r, angle):
    return (x, r * math.cos(angle), r * math.sin(angle))


def lathe(shape, rings, steps, name, smooth=True, strip=None):
    """A surface of turning: rings = [(x, radius)], its front to the left of the way the rings run (seen with x to
    the right and radius up). strip: (v at the first ring, v at the last) on the sidewall strip."""
    normals = []
    for i in range(len(rings)):
        a, b = rings[max(0, i - 1)], rings[min(len(rings) - 1, i + 1)]
        dx, dr = b[0] - a[0], b[1] - a[1]
        size = math.hypot(dx, dr) or 1
        normals.append((-dr / size, dx / size))
    for i in range(len(rings) - 1):
        (x0, r0), (x1, r1) = rings[i], rings[i + 1]
        n0, n1 = normals[i], normals[i + 1]
        if not smooth:
            dx, dr = x1 - x0, r1 - r0
            size = math.hypot(dx, dr) or 1
            n0 = n1 = (-dr / size, dx / size)
        for k in range(steps):
            a, b = 2 * math.pi * k / steps, 2 * math.pi * (k + 1) / steps
            corners = [(x0, r0, a), (x1, r1, a), (x1, r1, b), (x0, r0, b)]
            normal = [(n[0], n[1] * math.cos(t), n[1] * math.sin(t)) for n, t in ((n0, a), (n1, a), (n1, b), (n0, b))]
            if strip:
                v0, v1 = (.5 + .5 * (.04 + .92 * (strip[0] + (strip[1] - strip[0]) * j / (len(rings) - 1))) for j in (i, i + 1))
                u0, u1 = (.1 + .8 * abs((t % 8) / 4 - 1) for t in (k, k + 1))       # there and back: no seam
                places = [(u0, v0), (u0, v1), (u1, v1), (u1, v0)]
            else:
                places = name
            points = [around(*c) for c in corners]
            if r0 < 1e-6:                                       # the middle of a disc
                shape.face(points[:3], places if isinstance(places, str) else places[:3], normals=normal[:3])
            elif r1 < 1e-6:
                shape.face([points[0], points[1], points[3]], places if isinstance(places, str) else [places[0], places[1], places[3]],
                           normals=[normal[0], normal[1], normal[3]])
            else:
                shape.face(points, places, normals=normal)


def lump(shape, x0, x1, a0, a1, foot, top, skew=0.0, taper=.12, name="top", sides="edge", bottom=False):
    """A block on a turned surface, from x0 to x1 and angle a0 to a1; foot(x) and top(x) are radii there.
    skew: how far the x1 end is turned on. taper: how much narrower the top is."""
    def ring(radius, pull):
        dx, da = (x1 - x0) * pull / 2, (a1 - a0) * pull / 2
        return [around(x, radius(x), a) for x, a in ((x0 + dx, a0 + da), (x1 - dx, a0 + skew + da),
                                                     (x1 - dx, a1 + skew - da), (x0 + dx, a1 - da))]
    low, high = ring(foot, 0), ring(top, taper)
    middle = [sum(p[k] for p in low + high) / 8 for k in range(3)]

    def out(corners, swatch):
        n = models.normal(*corners[:3])
        centre = [sum(p[k] for p in corners) / 4 - middle[k] for k in range(3)]
        if sum(a * b for a, b in zip(n, centre)) < 0:
            n = tuple(-v for v in n)
        shape.face(corners, swatch, normal=n)
    out(high, name)
    if bottom:
        out(low, sides)
    for i in range(4):
        j = (i + 1) % 4
        out([low[i], low[j], high[j], high[i]], sides)


def make(spec, end):
    """One left wheel: (positions, normals, uvs, triangles)."""
    size, shape = spec[end], Shape()
    radius, half = size["radius"], size["width"] / 2
    soft, tread = spec["round"], spec["tread"]
    depth = 0.0 if tread == "smooth" else min(spec["depth"], radius * .2)
    body = radius - depth                                       # the tire without its tread
    rim = radius * spec["rimSize"]
    rim = min(rim, body - .012)
    wall = body - rim
    steps = 24 if radius < .24 else 32
    shoulder = half * (.94 - .30 * soft)                        # where the tread ends
    drop = wall * (.05 + .30 * soft)                            # how much lower the tire is there

    def crown(x):
        t = min(1.0, abs(x) / shoulder)
        return body - drop * t ** 2.4

    bead = half * (.80 - .1 * soft)
    side = [(-bead, rim), (-half * .97, rim + wall * .28), (-half, rim + wall * (.55 - .05 * soft)),
            (-half * (.99 - .08 * soft), body - drop - wall * .12 * (1 + soft)), (-shoulder, crown(shoulder))]
    lathe(shape, side, steps, None, strip=(0, 1))
    lathe(shape, [(-x, r) for x, r in reversed(side)], steps, None, strip=(1, 0))
    across = [shoulder * t for t in (-1, -.6, -.2, .2, .6, 1)]
    lathe(shape, [(x, crown(x)) for x in across], steps, "valley" if depth else "top")

    n = spec["lugs"]
    pitch = 2 * math.pi / n

    def base(x):
        return crown(x) - .004

    def tip(x):
        return crown(x) + depth
    if tread == "blocks" and depth:
        for i in range(n):
            a = i * pitch
            for x0, x1, shift in ((-.98, -.58, 0), (-.46, -.06, .5), (.06, .46, 0), (.58, .98, .5)):
                lump(shape, x0 * shoulder, x1 * shoulder, a + pitch * (shift + .18), a + pitch * (shift + .76), base, tip)
    elif tread == "bars" and depth:
        for i in range(n):
            for sign, shift in ((-1, 0), (1, .5)):
                a, lean = (i + shift) * pitch, pitch * .32
                lump(shape, sign * .04 * shoulder, sign * .55 * shoulder, a, a + pitch * .42, base, tip, lean)
                lump(shape, sign * .53 * shoulder, sign * 1.03 * shoulder, a + lean, a + lean + pitch * .46, base, tip, lean * .5)
    elif tread == "paddles" and depth:
        parts = 6
        thick = min(pitch * .3, .035 / radius)
        cup = pitch * .22
        for i in range(n):
            for k in range(parts):                              # a scoop: the middle lies behind the ends
                t0, t1 = -1 + 2 * k / parts, -1 + 2 * (k + 1) / parts
                a0, a1 = i * pitch + cup * t0 * t0, i * pitch + cup * t1 * t1
                lump(shape, t0 * shoulder, t1 * shoulder, a0, a0 + thick, base, tip, a1 - a0, 0)
    elif tread == "ribs" and depth:
        ribs = 5
        for k in range(ribs):
            x0, x1 = (-1 + 2 * (k + .08) / ribs) * shoulder, (-1 + 2 * (k + .92) / ribs) * shoulder
            lathe(shape, [(x0, base(x0)), (x0, tip(x0)), (x1, tip(x1)), (x1, base(x1))], steps, "top", smooth=False)
    elif tread == "flange" and depth:                           # a rail wheel's edge, on the inside
        x0, x1 = half * .55, half
        lathe(shape, [(x0 - depth * .4, body - .002), (x0, radius), (x1, radius), (x1, rim)], steps, "top", smooth=False)

    # the rim: a lip, the barrel going in, and a face that depends on its kind
    kind = spec["rim"]
    face_x = -half * .42
    lip = max(.006, rim * .05)
    metal = "rim"
    lathe(shape, [(face_x, rim * .9 - lip), (-bead * .9, rim - lip), (-bead - .004, rim - lip * .4), (-bead - .002, rim + lip * .7)], steps, "rimlight" if kind != "wood" else metal)
    hub = max(.022, rim * .24)
    inner = rim * .9 - lip
    count = spec["spokes"]
    if kind == "wood":                                          # open: the ground shows between the spokes
        lathe(shape, [(bead + .002, rim + lip * .5), (bead + .002, inner), (face_x, inner)], steps, metal, smooth=False)
        deep = max(.012, half * .4)
        for i in range(count):
            wide = min(2 * math.pi / count * .3, 1.0)
            _spoke(shape, -deep / 2, deep / 2, 2 * math.pi * i / count, hub * .8, inner * 1.02, hub * wide * 1.1, inner * wide * .4, metal, True)
        lathe(shape, [(-deep, 0), (-deep, hub), (deep, hub), (deep, 0)], 12, "accent", smooth=False)
        return shape.done()
    lathe(shape, [(bead + .002, rim + lip * .5), (bead * .5, rim * .9), (bead * .4, 0)], steps, "back", smooth=False)
    if kind == "spokes":
        back = min(face_x + half * .5, bead * .3)
        lathe(shape, [(back, 0), (back, inner), (face_x, inner)], steps, "back", smooth=False)
        thick = max(.012, half * .22)
        for i in range(count):
            a = 2 * math.pi * i / count
            wide = min(math.pi / count, 1.0)
            _spoke(shape, face_x, face_x + thick, a, hub * .8, inner * 1.02, hub * wide * 1.1, inner * wide * .55, metal)
    else:
        dish = face_x + half * (.18 if kind != "solid" else .06)
        lathe(shape, [(dish, 0), (dish, hub * 1.6), (face_x, inner)] if kind != "solid" else
              [(dish, 0), (dish, inner * .75), (face_x, inner)], steps, metal, smooth=False)
        if kind == "steel":                                     # dark holes around the dish
            for i in range(count):
                a = 2 * math.pi * (i + .5) / count
                r0, r1 = hub * 1.6 + (inner - hub * 1.6) * .3, hub * 1.6 + (inner - hub * 1.6) * .74

                def level(r):
                    return dish + (face_x - dish) * (r - hub * 1.6) / (inner - hub * 1.6) - .0025
                w = min(math.pi / count * .5, .35)
                pts = [around(level(r), r, a + t) for r, t in ((r0, -w), (r1, -w * .8), (r1, w * .8), (r0, w))]
                shape.face(pts, "back", normal=(-1, 0, 0))
    lathe(shape, [(face_x - half * .1, 0), (face_x - half * .1, hub * .82), (face_x + half * .2, hub)], 12, "accent", smooth=False)
    if kind == "beadlock":                                      # a bolted ring over the tire's edge
        x = -bead - .012
        lathe(shape, [(x + .012, rim * .86), (x, rim * .9), (x, rim * 1.06), (x + .014, rim * 1.1)], steps, "accent", smooth=False)
        for i in range(12):
            a = 2 * math.pi * i / 12
            _bolt(shape, x, a, rim * .98, max(.006, rim * .045))
    return shape.done()


def _box(shape, corners, name, sides, closed=False):
    """corners: four in front (at the outside), then the four behind them."""
    middle = [sum(p[k] for p in corners) / 8 for k in range(3)]
    for quad, swatch in (((0, 1, 2, 3), name), ((0, 1, 5, 4), sides), ((1, 2, 6, 5), sides), ((2, 3, 7, 6), sides), ((3, 0, 4, 7), sides),
                         ((4, 5, 6, 7), name))[:6 if closed else 5]:
        points = [corners[i] for i in quad]
        n = models.normal(*points[:3])
        if sum(a * (sum(p[k] for p in points) / 4 - middle[k]) for k, a in enumerate(n)) < 0:
            n = tuple(-v for v in n)
        shape.face(points, swatch, normal=n)


def _spoke(shape, x0, x1, angle, r0, r1, w0, w1, name, closed=False):
    c, s = math.cos(angle), math.sin(angle)

    def place(x, r, w):
        return (x, r * c - w * s, r * s + w * c)
    front = [place(x0, r0, -w0 / 2), place(x0, r1, -w1 / 2), place(x0, r1, w1 / 2), place(x0, r0, w0 / 2)]
    behind = [(x1, p[1], p[2]) for p in front]
    _box(shape, front + behind, name, "rimdark", closed)


def _bolt(shape, x, angle, r, size):
    _, y, z = around(0, r, angle)
    front = [(x - size * .6, y + a * size, z + b * size) for a, b in ((-1, -1), (1, -1), (1, 1), (-1, 1))]
    _box(shape, front + [(x + .002, p[1], p[2]) for p in front], "rimlight", "rimdark")


def mirrored(mesh):
    """The wheel for the other side: x flipped, the faces turned back round."""
    pos, nor, uvs, tris = mesh
    return [(-p[0], p[1], p[2]) for p in pos], [(-n[0], n[1], n[2]) for n in nor], uvs, [(a, c, b) for a, b, c in tris]


def scaled(mesh, across, out):
    """The mesh made `across` times as wide and `out` times as big round: the game scales it when drawing."""
    pos, nor, uvs, tris = mesh
    return [(p[0] * across, p[1] * out, p[2] * out) for p in pos], nor, uvs, tris


# ---- into the game's files ---------------------------------------------------------------------------------------
NOTHING = ([(0, 0, 0)] * 3, [(0, 1, 0)] * 3, [(0, 0)] * 3, [(0, 1, 2)])
PLAIN = 0xFF7F7F7F                                          # the game doubles this: the picture as it is


def texture_name(vehicle):
    return "TY_" + vehicle


def _without_patches(data, drop):
    """The .rom with the curved patches of the meshes `drop(header)` chooses taken out."""
    meshes, _, ok = romwalk.walk(data)
    if not ok:
        raise ValueError("cannot read this model file")
    out = bytearray(data[:meshes[0][0]])
    for at, h, end in meshes:
        flat = 48 + 12 * h[5] + 56 * h[8]
        if not (h[6] and drop(h)):
            out += data[at:at + flat + 672 * h[6] + 4 * h[7]]
            continue
        head = bytearray(data[at:at + 48])
        struct.pack_into("<i", head, 24, 0)
        out += head + data[at + 48:at + flat] + data[at + flat + 672 * h[6]:at + flat + 672 * h[6] + 4 * h[7]]
    return bytes(out)


def _rename(data, old, new):
    """The model asks for the picture `new` where it asked for `old`."""
    out = bytearray(data)
    for i in range(struct.unpack_from("<I", data, 0x0C)[0]):
        at = 0x48 + 140 * i
        if data[at:at + 32].split(b"\0")[0].lower() == old.lower().encode():
            out[at:at + 32] = new.encode("latin-1").ljust(32, b"\0")
    return bytes(out)


def _set_box(data):
    """The header's box, from every flat mesh and patch in the file."""
    low, high = [1e9] * 3, [-1e9] * 3
    for at, h, _ in romwalk.walk(data)[0]:
        first = at + 48 + 12 * h[5]
        points = [struct.unpack_from("<3f", data, first + 56 * i) for i in range(h[8])]
        for b in range(h[6]):
            f = struct.unpack_from("<48f", data, first + 56 * h[8] + 672 * b + 12)
            points += list(zip(f[:16], f[16:32], f[32:]))
        for p in points:
            low, high = [min(a, b) for a, b in zip(low, p)], [max(a, b) for a, b in zip(high, p)]
    out = bytearray(data)
    struct.pack_into("<6f", out, 0x30, *low, *high)
    return bytes(out)


def wheel_rom(original, mesh, picture_name):
    """A race wheel file: the game's own with its rubber and rim replaced by `mesh`. The rear axle stays."""
    out = _without_patches(original, lambda h: True)
    spans = vehicles.part_spans(out)
    heads = [struct.unpack_from("<12i", out, s[0]) for s in spans]
    ours = max((i for i, h in enumerate(heads) if h[1] == 1), key=lambda i: spans[i][1])
    for i in reversed(range(len(spans))):
        if i == ours:
            out = vehicles.replace_mesh(out, i, *mesh, colour=PLAIN)
        elif not (heads[i][1] == 2 and spans[i][1] > 40):       # 48 triangles: the axle shaft
            out = vehicles.replace_mesh(out, i, *NOTHING)
    return _set_box(_rename(out, "GEN_Tyre", picture_name))


def _shifted_up(data, up):
    """Every flat mesh and patch of a model moved up."""
    out = bytearray(data)
    for at, h, _ in romwalk.walk(data)[0]:
        first = at + 48 + 12 * h[5]
        for i in range(h[8]):
            struct.pack_into("<f", out, first + 56 * i + 4, struct.unpack_from("<f", data, first + 56 * i + 4)[0] + up)
        for b in range(h[6]):
            place = first + 56 * h[8] + 672 * b + 12 + 64
            struct.pack_into("<16f", out, place, *[v + up for v in struct.unpack_from("<16f", data, place)])
    return bytes(out)


def menu_wheels(data):
    """Where the wheels of a select-screen model are: {(side, end): (x, y, z)}, side -1 left, 0 the one in the middle
    (ATC), 1 right; end 1 front, -1 rear."""
    names = models.texture_names(data)
    tyre = names.index("GEN_Tyre")
    groups = {}
    for at, h, _ in romwalk.walk(data)[0]:
        if h[1] != tyre:
            continue
        first = at + 48 + 12 * h[5] + 56 * h[8]
        for b in range(h[6]):
            f = struct.unpack_from("<48f", data, first + 672 * b + 12)
            x, y, z = f[:16], f[16:32], f[32:]
            groups.setdefault((0 if abs(sum(x)) < 16 * .16 else 1 if sum(x) > 0 else -1, 1 if sum(z) > 0 else -1), []).append((x, y, z))
    return {key: tuple((min(v for q in g for v in q[k]) + max(v for q in g for v in q[k])) / 2 for k in range(3))
            for key, g in groups.items()}


def menu_rom(data, spec, picture_name, was=.27):
    """The select-screen model with these tires; the body goes up or down with the size of the wheels."""
    places = menu_wheels(data)
    if len(places) < 3:
        raise ValueError("cannot find the wheels of this model")
    names = models.texture_names(data)
    tyre = names.index("GEN_Tyre")
    lift = (spec["front"]["radius"] + spec["rear"]["radius"]) / 2 - was
    out = _shifted_up(_without_patches(data, lambda h: h[1] == tyre), lift)
    every = [[], [], [], []]
    for (side, end), (x, y, z) in places.items():
        size = "front" if end > 0 else "rear"
        mesh = make(spec, size)
        if side > 0:
            mesh = mirrored(mesh)
        at = (x, y - was + spec[size]["radius"], z)
        first = len(every[0])
        every[0] += [tuple(a + b for a, b in zip(p, at)) for p in mesh[0]]
        every[1] += mesh[1]
        every[2] += mesh[2]
        every[3] += [tuple(i + first for i in t) for t in mesh[3]]
    spans = vehicles.part_spans(out)
    ours = [i for i, s in enumerate(spans) if struct.unpack_from("<i", out, s[0] + 4)[0] == tyre]
    pick = max(ours, key=lambda i: spans[i][1])
    for i in reversed(ours):
        out = vehicles.replace_mesh(out, i, *(every if i == pick else NOTHING), **({"colour": PLAIN} if i == pick else {}))
    at = vehicles.part_spans(out)[pick][0]
    out = bytearray(out)
    struct.pack_into("<i", out, at, 0)                          # the plain kind of surface
    return _set_box(_rename(bytes(out), "GEN_Tyre", picture_name))
