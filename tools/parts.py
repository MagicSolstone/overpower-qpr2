"""Makes bolt-on parts for a vehicle from short descriptions (docs/vehicle-format.md, "Parts made in the Studio").

What the Studio's Parts page keeps in vehicle_parts.json for a vehicle:

    {"parts": [{"kind": "bumper", "style": "hoop", "w": 0.5, "h": 0.2, "l": 0.2, "x": 0, "y": 0.5, "z": 0.95, ...}],
     "hide": ["exhaust"]}

Nothing here comes from the game: shapes and pictures are worked out from the numbers. x is to the vehicle's right, y up
from the ground and z forward, in metres; a part is made round its own middle, facing forward, then turned and moved.
"""
import functools
import math
import random
import re
import struct
import sys

import bodies
import models
import own_parts
import romwalk
import tires
import vehicles

MOST_PARTS = 16
SHEET, CELLS = 256, 8                                       # the picture: 8 x 8 cells, four to a part
CELL = SHEET // CELLS
SHADES = ("main", "second", "dark", "light")                # dark and light are made from the first two

# name: (lowest, highest)
RANGES = {"x": (-1.0, 1.0), "y": (0.0, 2.2), "z": (-1.6, 1.6),
          "tilt": (-90, 90), "turn": (-180, 180), "thick": (.006, .06), "count": (1, 12)}
HIDE = {"frontFenders": ("FLMudguard", "FRMudguard"), "rearFenders": ("RLMudguard", "RRMudguard"),
        "exhaust": ("Exhaust",), "bodywork": ("Body",), "body": ("Body",), "handlebars": ("Handlebars",),
        "arms": ("FLWishbone", "FRWishbone", "RearTrailArm", "RearShock")}

# kind: styles, which of thick and count do something in each ("t", "n"), and which are wood
KINDS = {
    "bumper": {"hoop": ("Hoop", "t"), "double": ("Two bars", "t"), "bull": ("Bull bar", "tn"), "plate": ("Plate", "t")},
    "rack": {"tubes": ("Tubes", "tn"), "basket": ("Basket", "tn"), "flat": ("Flat deck", "t")},
    "seat": {"race": ("Race", ""), "long": ("Two up", ""), "bucket": ("Bucket", ""), "bench": ("Bench", "")},
    "exhaust": {"can": ("Can", "t"), "dual": ("Twin cans", "t"), "mega": ("Trumpet", "t"), "stack": ("Tall stack", "t")},
    "fender": {"arch": ("Round", "t"), "wide": ("Flared", "t"), "flat": ("Flat top", "t"), "short": ("Short", "t")},
    "lights": {"bar": ("Bar", "n"), "round": ("Round lamps", "tn"), "box": ("Square lamps", "tn")},
    "screen": {"tall": ("Curved", "t"), "flat": ("Flat", "t")},
    "cage": {"full": ("Full cage", "tn"), "roof": ("Cage with a roof", "tn"), "hoop": ("Single hoop", "t")},
    "steps": {"bar": ("Bar", "t"), "guard": ("Guard", "tn"), "plate": ("Plate", "tn")},
    "box": {"crate": ("Wood crate", "n"), "trunk": ("Trunk", ""), "tray": ("Open wagon box", "n"), "barrel": ("Barrel", "n"), "jerry": ("Fuel can", "")},
    "wing": {"single": ("One blade", "t"), "double": ("Two blades", "t"), "lip": ("Lip", "t")},
    "flag": {"flag": ("Flag", "t"), "pennant": ("Pennant", "t"), "ball": ("Antenna ball", "t")},
    "nose": {"wedge": ("Wedge", ""), "round": ("Round", ""), "grille": ("Grille", "n")},
    "tank": {"round": ("Tank", ""), "drum": ("Drum", "n"), "boiler": ("Boiler", "n")},
    "shape": {"box": ("Box", ""), "wedge": ("Wedge", ""), "tube": ("Tube", ""), "ball": ("Ball", ""), "cone": ("Cone", "")},
    **bodies.STYLES,
}
# the smallest and largest w, h and l of each kind; one number twice: it does nothing there
SIZES = {
    "bumper": ((.15, 1.2), (.06, .8), (.08, .6)), "rack": ((.15, 1.2), (.04, .6), (.15, 1.4)), "seat": ((.1, .9), (.05, .5), (.2, 1.4)),
    "exhaust": ((.04, .4), (.04, .4), (.2, 1.4)), "fender": ((.06, .9), (.06, .8), (.2, 2.0)), "lights": ((.06, 1.4), (.03, .4), (.02, .3)),
    "screen": ((.15, 1.2), (.1, 1.0), (.02, .3)), "cage": ((.3, 1.4), (.3, 1.6), (.3, 2.0)), "steps": ((.08, .6), (.02, .4), (.2, 1.4)),
    "box": ((.1, 1.4), (.08, 1.2), (.1, 1.8)), "wing": ((.15, 1.6), (.06, 1.0), (.06, .6)), "flag": ((.02, .02), (.3, 2.0), (.06, .8)),
    "nose": ((.1, 1.2), (.08, 1.0), (.06, 1.0)), "tank": ((.06, 1.0), (.06, 1.0), (.1, 1.8)), "shape": ((.02, 1.6), (.02, 1.6), (.02, 2.2)),
    **bodies.SIZES,
}
WOOD = {("box", "crate"), ("box", "tray"), ("box", "barrel"), ("body", "wagon")}
PAIRS = {"fender", "steps"}                                 # one on each side unless told otherwise
OWN = "own"                                                 # a model of the user's (own_parts.py): the part names it in "model"
SIZES[OWN] = ((.01, 2.4), (.01, 2.4), (.01, 2.4))
FINISHES = {"plain": "Plain", "stripes": "Stripes", "checker": "Checker", "camo": "Camo", "carbon": "Carbon", "rust": "Rusty", "worn": "Worn paint"}


def _preset(label, about, kind, style, size, at, main, second, hide=None, **more):
    out = {"kind": kind, "style": style, "w": size[0], "h": size[1], "l": size[2], "x": at[0], "y": at[1], "z": at[2],
           "tilt": 0, "turn": 0, "thick": .016, "count": 4, "pair": kind in PAIRS, "main": main, "second": second}
    out.update(more)
    return {"label": label, "about": about, "hide": hide, "part": out}


def _body(label, about, style, size, main, second, y=.62, **more):
    return _preset(label, about, "body", style, size, (0, y, -.04), main, second, "body", **more)


PRESETS = {
    "frontBumper": _preset("Front bumper", "Tubes, a bull bar or a plate.", "bumper", "bull", (.44, .26, .24), (0, .56, .93), "#26282c", "#b9bdc4", count=2),
    "rearBumper": _preset("Rear bumper", "The same kinds, at the back.", "bumper", "hoop", (.36, .18, .20), (0, .60, -.93), "#26282c", "#b9bdc4", turn=180),
    "frontRack": _preset("Front rack", "Somewhere to tie things down.", "rack", "tubes", (.50, .10, .34), (0, .98, .62), "#1d1f22", "#5a5f66", thick=.011, count=5),
    "rearRack": _preset("Rear rack", "Tubes, a basket or a deck.", "rack", "basket", (.56, .14, .40), (0, .94, -.74), "#1d1f22", "#5a5f66", thick=.011, count=5),
    "seat": _preset("Seat", "Low, long, or with a back.", "seat", "long", (.28, .14, .66), (0, .85, -.36), "#1c1c1f", "#b3261e"),
    "exhaust": _preset("Exhaust", "Cans, a trumpet or a stack.", "exhaust", "can", (.10, .10, .60), (.17, .62, -.66), "#a9adb3", "#2b2d31", "exhaust"),
    "frontFenders": _preset("Front fenders", "One over each front wheel.", "fender", "arch", (.24, .20, .62), (.44, .47, .60), "#b3261e", "#1d1f22", "frontFenders", thick=.012),
    "rearFenders": _preset("Rear fenders", "One over each rear wheel.", "fender", "arch", (.30, .22, .66), (.42, .47, -.70), "#b3261e", "#1d1f22", "rearFenders", thick=.012),
    "lights": _preset("Light bar", "A bar or a row of lamps.", "lights", "bar", (.48, .06, .05), (0, 1.14, .40), "#17181a", "#f4efd8", count=6),
    "screen": _preset("Windshield", "Dark, curved or flat.", "screen", "tall", (.42, .30, .10), (0, 1.16, .46), "#3a4650", "#17181a", tilt=-28, thick=.008),
    "cage": _preset("Roll cage", "Tubes round the rider.", "cage", "full", (.62, 1.02, 1.06), (0, 1.26, -.24), "#d8a21c", "#26282c", thick=.02, count=2),
    "steps": _preset("Side steps", "Bars or plates by the feet.", "steps", "guard", (.20, .06, .50), (.32, .36, -.02), "#26282c", "#8b9097", thick=.014),
    "box": _preset("Cargo box", "Crate, trunk, barrel, wagon box.", "box", "crate", (.52, .30, .42), (0, 1.04, -.76), "#8a5f34", "#4a4d52", count=4),
    "wing": _preset("Wing", "One blade, two, or a lip.", "wing", "single", (.74, .26, .20), (0, 1.12, -.92), "#b3261e", "#17181a", tilt=8, thick=.012),
    "flag": _preset("Flag", "A whip with a flag.", "flag", "flag", (.02, 1.2, .34), (.20, 1.36, -.86), "#f08020", "#d8dde3", thick=.007),
    "nose": _preset("Nose", "A wedge, a dome or a truck grille.", "nose", "grille", (.40, .34, .16), (0, .82, .80), "#3c5a3a", "#c9ccd1", count=7),
    "tank": _preset("Tank", "Fuel tank, drum or boiler.", "tank", "round", (.26, .20, .38), (0, .94, .10), "#b3261e", "#d8dde3", count=3),
    "shape": _preset("Plain shape", "Box, wedge, tube, ball or cone: build your own.", "shape", "box", (.20, .20, .20), (0, 1.0, 0), "#8b9097", "#26282c"),
    "mower": _body("Lawn mower", "A hood, a cutting deck and a tractor seat.", "mower", (.64, .54, 1.5), "#2f7a34", "#e0c020"),
    "wagon": _body("Wagon", "Planks, low sides and a bench.", "wagon", (.66, .60, 1.6), "#8a5f34", "#3b3e44", count=5),
    "kart": _body("Go-kart", "A flat floor, side pods and an engine behind.", "kart", (.80, .56, 1.6), "#1f5fae", "#c9ccd1", thick=.016),
    "truck": _body("Pickup", "Hood, doors and a bed.", "truck", (.72, .58, 1.8), "#b3261e", "#c9ccd1", count=6),
    "rod": _body("Hot rod", "Grille, long hood and eight pipes.", "rod", (.70, .58, 1.8), "#141416", "#d8661a", count=7),
    "buggy": _body("Tube buggy", "An open frame with a floor and panels.", "buggy", (.74, .62, 1.7), "#d8a21c", "#26282c", thick=.018),
    "boat": _body("Boat", "A hull with a motor at the back.", "boat", (.84, .64, 2.0), "#e9e6dc", "#1f5fae"),
    "tub": _body("Bathtub", "Taps at one end, claws below.", "tub", (.76, .62, 1.6), "#e9e6dc", "#f4f6f8"),
    "couch": _body("Couch", "Arms, cushions, legs.", "couch", (1.0, .62, 1.1), "#7a2f4a", "#9c4a63", count=3),
    "steeringWheel": _preset("Steering wheel", "A wheel, bars, levers or a yoke.", "steering", "wheel", (.50, .42, .26), (0, 1.03, .13), "#17181a", "#c9ccd1", "handlebars", thick=.014),
    "levers": _preset("Levers", "One for each hand.", "steering", "tiller", (.56, .50, .10), (0, 1.05, .13), "#26282c", "#b9bdc4", "handlebars", thick=.012),
}


def check(sent):
    """A complete, safe description from what was sent."""
    found = sent.get("parts") or []
    if not isinstance(found, list) or len(found) > MOST_PARTS:
        raise ValueError("a vehicle can have up to %d parts" % MOST_PARTS)
    out = {"parts": [check_part(p) for p in found], "hide": [h for h in HIDE if h in (sent.get("hide") or [])]}
    return out


def check_part(sent):
    kind = str(sent.get("kind"))
    if kind == OWN:
        base = PRESETS["shape"]["part"]
        out = {"kind": OWN, "style": "model", "model": own_parts.known(sent.get("model")), "tint": bool(sent.get("tint"))}
    elif kind not in KINDS:
        raise ValueError("no such part")
    else:
        base = next(p["part"] for p in PRESETS.values() if p["part"]["kind"] == kind)
        out = {"kind": kind, "style": str(sent.get("style", base["style"]))}
        if out["style"] not in KINDS[kind]:
            raise ValueError("no such kind of " + kind)
        if sent.get("finish", "plain") != "plain":              # only what is not as usual is kept: older files stay as they are
            if sent["finish"] not in FINISHES:
                raise ValueError("no such finish")
            out["finish"] = sent["finish"]
    if bool(sent.get("smoke", kind == "exhaust")) != (kind == "exhaust"):
        out["smoke"] = kind != "exhaust"                        # an exhaust without smoke, or something else that smokes
    if any(any(p) for p in sent.get("shape") or []):
        out["shape"] = own_parts.check_cage(sent["shape"])
    for key, (low, high) in {**RANGES, **dict(zip("whl", SIZES[kind]))}.items():
        value = float(sent.get(key, base[key]))
        if not (low - 1e-6 <= value <= high + 1e-6):            # also refuses NaN
            raise ValueError("%s must be %g to %g" % (key, low, high))
        out[key] = round(min(high, max(low, value)), 4)
    out["count"] = int(round(out["count"]))
    out["pair"] = bool(sent.get("pair", base["pair"]))
    for key in ("main", "second"):
        out[key] = str(sent.get(key, base[key])).lower()
        if not re.fullmatch(r"#[0-9a-f]{6}", out[key]):
            raise ValueError("a colour is # and six digits")
    return out


# ---- the picture ---------------------------------------------------------------------------------------------------
BLOBS = [(random.Random(5 + i).uniform(0, 32), random.Random(50 + i).uniform(0, 32), random.Random(500 + i).uniform(3, 6)) for i in range(14)]


def _pattern(finish, colour, other, x, y):
    """The colour of one point of a cell. A face shows the middle of its cell, 14 points across."""
    dark = [v * .5 for v in colour]
    if finish == "stripes":
        return other if (x + y) % 10 < 4 else colour
    if finish == "checker":
        return other if (x // 4 + y // 4) % 2 else colour
    if finish == "camo":
        near = [i % 2 for i, (bx, by, r) in enumerate(BLOBS) if (x - bx) ** 2 + (y - by) ** 2 < r * r]
        return colour if not near else other if near[0] else dark
    if finish == "carbon":
        return tires._mix(colour, [0, 0, 0], .45 if (x // 2 + y // 2) % 2 else .1)
    if finish in ("rust", "worn"):
        blob = sum(max(0, 1 - ((x - bx) ** 2 + (y - by) ** 2) / (r * r)) for bx, by, r in BLOBS)
        under = [122, 62, 28] if finish == "rust" else [148, 150, 152]
        return tires._mix(colour, under, min(1, blob * 1.6) if finish == "rust" else (1 if blob > .55 else 0))
    return colour


@functools.lru_cache(maxsize=400)
def _cell(colour, grain, wood, row, finish="plain", other=(0, 0, 0)):
    """One cell's rows of r g b bytes; row: where it is in the picture, for the grain of wood."""
    dice, out = random.Random(11), []
    for y in range(CELL):
        line = bytearray()
        for x in range(CELL):
            now = tires._mix(colour, [0, 0, 0], .24 * (.5 + .5 * math.sin((row + y) * 1.5 + math.sin(x * .3)))) if wood else _pattern(finish, colour, other, x, y)
            shift = dice.uniform(-grain, grain)
            line += bytes(max(0, min(255, int(c + shift))) for c in now)
        out.append(bytes(line))
    return out


def layout(spec):
    """How the picture is laid out: (its side, [(across, down, scale) for each part's texture places], [the tiles]).
    Only made parts: the SHEET of cells and nothing else. With models of your own, the cells are the top left corner of a
    picture of four or sixteen tiles, and each model (in each tint) has a tile: (its key, tint or None, left, top, side)."""
    wanted = []
    for p in spec["parts"]:
        if p["kind"] == OWN and (p["model"], p["main"] if p["tint"] else None) not in wanted:
            wanted.append((p["model"], p["main"] if p["tint"] else None))
    if not wanted:
        return SHEET, [(0.0, 0.0, 1.0)] * len(spec["parts"]), []
    side = 2 * SHEET
    if len(wanted) <= 3:
        spots = [(SHEET, 0, SHEET), (0, SHEET, SHEET), (SHEET, SHEET, SHEET)]
    else:                                                       # twelve small ones round the cells
        half = SHEET // 2
        spots = [(x * half, y * half, half) for y in range(4) for x in range(4) if x > 1 or y > 1]
        if len(wanted) > len(spots):
            raise ValueError("up to %d different models of your own on one vehicle" % len(spots))
    tiles = [(*want, *spot) for want, spot in zip(wanted, spots)]
    places = []
    for p in spec["parts"]:
        if p["kind"] != OWN:
            places.append((0.0, 0.0, SHEET / side))
            continue
        _, _, x, y, size = tiles[wanted.index((p["model"], p["main"] if p["tint"] else None))]
        places.append((x / side, y / side, size / side))
    return side, places, tiles


def picture(spec):
    """The parts' picture as rows of r g b bytes, as layout() has it."""
    side, _, tiles = layout(spec)
    cells = _cells(spec)
    if side == SHEET:
        return cells
    out, row = bytearray(side * side * 3), SHEET * 3
    for y in range(SHEET):
        out[y * side * 3:y * side * 3 + row] = cells[y * row:(y + 1) * row]
    for key, tint, left, top, size in tiles:
        rgb = own_parts.picture(key, size, tint)
        for y in range(size):
            at = ((top + y) * side + left) * 3
            out[at:at + size * 3] = rgb[y * size * 3:(y + 1) * size * 3]
    return bytes(out)


def _cells(spec):
    """SHEET x SHEET: a cell for each shade of each part."""
    black, white, cells = [0, 0, 0], [255, 255, 255], []
    for part in spec["parts"]:
        main, second = tires._rgb(part["main"]), tires._rgb(part["second"])
        wood = (part["kind"], part["style"]) in WOOD
        finish = part.get("finish", "plain")
        cells += [(main, 6, wood, finish, tuple(second)), (second, 5, False, "plain", (0, 0, 0)),
                  (tires._mix(main, black, .45), 5, wood, finish, tuple(tires._mix(second, black, .45))), (tires._mix(second, white, .35), 3, False, "plain", (0, 0, 0))]
    cells += [([128, 128, 128], 0, False, "plain", (0, 0, 0))] * (CELLS * CELLS - len(cells))
    out = []
    for high in range(CELLS):
        row = [_cell(tuple(colour), grain, wood, high * CELL, finish, other) for colour, grain, wood, finish, other in cells[high * CELLS:(high + 1) * CELLS]]
        out += [cell[y] for y in range(CELL) for cell in row]
    return b"".join(out)


def texture(spec):
    side = layout(spec)[0]
    return models.write_bog(picture(spec), side, side)


def texture_name(vehicle):
    return "PT_" + vehicle


# ---- building blocks -------------------------------------------------------------------------------------------------
def _add(a, b, t=1.0):
    return tuple(x + y * t for x, y in zip(a, b))


def _sub(a, b):
    return tuple(x - y for x, y in zip(a, b))


def _dot(a, b):
    return sum(x * y for x, y in zip(a, b))


def _cross(a, b):
    return (a[1] * b[2] - a[2] * b[1], a[2] * b[0] - a[0] * b[2], a[0] * b[1] - a[1] * b[0])


def _unit(a, other=(0.0, 1.0, 0.0)):
    size = math.sqrt(_dot(a, a))
    return tuple(x / size for x in a) if size > 1e-9 else other


class Maker(tires.Shape):
    """A shape whose faces take their colour by name: one of SHADES, of the part being made."""
    def __init__(self, number=0):
        super().__init__()
        self.places = {}
        for k, name in enumerate(SHADES):
            cy, cx = divmod(number * len(SHADES) + k, CELLS)
            low, high = .28, .72                                # well inside, for the smaller versions of the picture
            self.places[name] = [((cx + a) / CELLS, (cy + b) / CELLS) for a, b in ((low, low), (high, low), (high, high), (low, high))]

    def face(self, corners, name, normal=None, normals=None):
        kept = []
        for i, p in enumerate(corners):                         # a corner met twice leaves a triangle
            if all(max(abs(a - b) for a, b in zip(p, corners[k])) > 1e-6 for k in kept):
                kept.append(i)
        if len(kept) < 3:
            return
        corners = [corners[i] for i in kept]
        side = _cross(_sub(corners[1], corners[0]), _sub(corners[2], corners[0]))
        if _dot(side, side) < 1e-16:
            return
        uvs = [self.places[name][i] for i in kept]
        if normals is None:
            super().face(corners, uvs, normal)
            return
        normals = [normals[i] for i in kept]
        thirds = [(0, i, i + 1) for i in range(1, len(corners) - 1)]
        sides = [_cross(_sub(corners[b], corners[a]), _sub(corners[c], corners[a])) for a, b, c in thirds]
        if len({_dot(n, s) > 0 for n in normals for s in sides}) == 1:
            super().face(corners, uvs, None, normals)
            return
        for three, side in zip(thirds, sides):                  # round a sharp bend: what looks away from its own face is put right
            if _dot(side, side) < 1e-16:
                continue
            side = _unit(side)
            if sum(_dot(normals[i], side) for i in three) < 0:
                side = tuple(-v for v in side)
            super().face([corners[i] for i in three], [uvs[i] for i in three], None,
                         [normals[i] if _dot(normals[i], side) > 0 else side for i in three])

    def flat(self, corners, name, inside):
        """A flat face that looks away from the point `inside`."""
        n = _unit(_cross(_sub(corners[1], corners[0]), _sub(corners[2], corners[0])))
        middle = tuple(sum(p[k] for p in corners) / len(corners) for k in range(3))
        if _dot(n, _sub(middle, inside)) < 0:
            n = tuple(-v for v in n)
        self.face(corners, name, normal=n)

    def grid(self, rows, name, inside, closed=False):
        """A smooth skin over rows of points; `inside(point)` is a point it looks away from. closed: rows are rings."""
        high, wide = len(rows), len(rows[0])
        normals = []
        for i in range(high):
            line = []
            for j in range(wide):
                up, down = rows[max(0, i - 1)][j], rows[min(high - 1, i + 1)][j]
                if closed:
                    left, right = rows[i][(j - 1) % wide], rows[i][(j + 1) % wide]
                else:
                    left, right = rows[i][max(0, j - 1)], rows[i][min(wide - 1, j + 1)]
                n = _cross(_sub(down, up), _sub(right, left))
                away = _sub(rows[i][j], inside(rows[i][j]))
                n = _unit(n, _unit(away))
                line.append(n if _dot(n, away) >= 0 else tuple(-v for v in n))
            normals.append(line)
        for i in range(high - 1):
            for j in range(wide if closed else wide - 1):
                k = (j + 1) % wide
                self.face([rows[i][j], rows[i][k], rows[i + 1][k], rows[i + 1][j]], name,
                          normals=[normals[i][j], normals[i][k], normals[i + 1][k], normals[i + 1][j]])

    def cap(self, ring, name, inside):
        """Closes a ring of points with a fan."""
        middle = tuple(sum(p[k] for p in ring) / len(ring) for k in range(3))
        for i in range(len(ring)):
            self.flat([middle, ring[i], ring[(i + 1) % len(ring)]], name, inside)

    def tube(self, path, radius, name="main", sides=8, closed=False, ends=True, end_name=None):
        """A tube along a path; radius is one number or one for each point."""
        radii = list(radius) if isinstance(radius, (list, tuple)) else [radius] * len(path)
        n, rings = len(path), []
        ways = []
        for i in range(n):
            a = path[(i - 1) % n] if closed or i else path[i]
            b = path[(i + 1) % n] if closed or i < n - 1 else path[i]
            ways.append(_unit(_sub(b, a)))
        side = _cross(ways[0], (0, 1, 0))
        if _dot(side, side) < .01:
            side = _cross(ways[0], (1, 0, 0))
        side = _unit(side)
        start = side
        for i, way in enumerate(ways):                          # carried along, so that it does not twist
            side = _unit(_add(side, way, -_dot(side, way)), side)
            other = _cross(way, side)
            ring = []
            for k in range(sides):
                a = 2 * math.pi * k / sides
                ring.append(_add(_add(path[i], side, radii[i] * math.cos(a)), other, radii[i] * math.sin(a)))
            rings.append(ring)
        # normals from the axis, so that joints stay round; a cone's lean is small enough to leave out
        spans = range(n if closed else n - 1)
        turn = 0
        if closed:                                              # where the first ring's start comes out after the way round
            last = _unit(_add(side, ways[0], -_dot(side, ways[0])), side)
            angle = math.atan2(_dot(_cross(last, start), ways[0]), _dot(last, start))
            turn = int(round(-angle / (2 * math.pi / sides)))
        for i in spans:
            j = (i + 1) % n
            shift = turn if closed and j == 0 else 0
            for k in range(sides):
                m = (k + 1) % sides
                corners = [rings[i][k], rings[i][m], rings[j][(m - shift) % sides], rings[j][(k - shift) % sides]]
                centres = [path[i], path[i], path[j], path[j]]
                away = [_unit(_sub(p, c), _unit(_sub(rings[i][k], path[i]))) for p, c in zip(corners, centres)]
                self.face(corners, name, normals=away)
        if ends and not closed:
            for at, near in ((0, 1), (-1, -2)):
                if radii[at] > 1e-6:
                    self.cap(rings[at], end_name or name, path[near])

    def slab(self, middle, size, name="main", edge=None, soft=.12):
        """A box with its edges cut; edge: the shade of the cuts and sides."""
        half = [s / 2 for s in size]
        cut = min(half) * 2 * soft
        edge = edge or name

        def at(sx, sy, sz, less):
            """A corner, drawn in on every axis but `less`."""
            return tuple(m + s * (h - (0 if k == less else cut)) for k, (m, s, h) in enumerate(zip(middle, (sx, sy, sz), half)))
        for axis in range(3):
            for sign in (-1, 1):
                corners = []
                for a, b in ((-1, -1), (1, -1), (1, 1), (-1, 1)):
                    s = [0, 0, 0]
                    s[axis], s[(axis + 1) % 3], s[(axis + 2) % 3] = sign, a, b
                    corners.append(at(*s, axis))
                self.flat(corners, name, middle)
        if cut < 1e-5:
            return
        for axis in range(3):                                   # the twelve edges run along `axis`
            u, v = (axis + 1) % 3, (axis + 2) % 3
            for a in (-1, 1):
                for b in (-1, 1):
                    corners = []
                    for run, face in ((-1, u), (1, u), (1, v), (-1, v)):
                        s = [0, 0, 0]
                        s[axis], s[u], s[v] = run, a, b
                        corners.append(at(*s, face))
                    self.flat(corners, edge, middle)
        for sx in (-1, 1):
            for sy in (-1, 1):
                for sz in (-1, 1):
                    self.flat([at(sx, sy, sz, k) for k in range(3)], edge, middle)

    def strip(self, path, x0, x1, thick, name="main", under="dark", lean=0.0):
        """A bent plate: path is (y, z) from front to back along its top, across from x0 to x1. lean: how much lower
        the outer edge x1 is."""
        n = len(path)
        ups = []
        for i in range(n):
            a, b = path[max(0, i - 1)], path[min(n - 1, i + 1)]
            dy, dz = b[0] - a[0], b[1] - a[1]
            size = math.hypot(dy, dz) or 1
            ups.append((-dz / size, dy / size))
        if sum(u[0] for u in ups) < 0:                          # up is away from the wheel
            ups = [(-u[0], -u[1]) for u in ups]
        top = [[(x, p[0] - low, p[1]) for x, low in ((x0, 0), (x1, lean))] for p in path]
        low = [[(q[0], q[1] - u[0] * thick, q[2] - u[1] * thick) for q in row] for row, u in zip(top, ups)]
        self.grid(top, name, lambda p: _nearest(p, top, ups, -1))
        self.grid(low, under, lambda p: _nearest(p, low, ups, 1))
        for i in range(n - 1):
            for k, other in ((0, 1), (1, 0)):
                inside = tuple((a + b) / 2 for a, b in zip(top[i][other], low[i + 1][other]))
                self.flat([top[i][k], top[i + 1][k], low[i + 1][k], low[i][k]], name, inside)
        for i, near in ((0, 1), (n - 1, n - 2)):
            self.flat([top[i][0], top[i][1], low[i][1], low[i][0]], name, tuple(sum(p[k] for p in top[near] + low[near]) / 4 for k in range(3)))

    def loft(self, sections, name="main", ends=None):
        """A skin over closed rings of points, one after the other, closed at both ends."""
        middles = [tuple(sum(p[k] for p in ring) / len(ring) for k in range(3)) for ring in sections]
        where = {id(p): m for ring, m in zip(sections, middles) for p in ring}
        self.grid(sections, name, lambda p: where[id(p)], closed=True)
        for at, near in ((0, 1), (-1, -2)):
            self.cap(sections[at], ends or name, middles[near])


def _nearest(point, rows, ups, sign):
    """A point under (or over) this one of a plate, by the plate's own up there."""
    i = next(i for i, row in enumerate(rows) if any(p is point for p in row))
    return (point[0], point[1] + sign * ups[i][0], point[2] + sign * ups[i][1])


def rounded(path, radius, steps=4, closed=False):
    """A path of straight lines with its corners rounded."""
    out, n = [], len(path)
    for i, p in enumerate(path):
        if not closed and i in (0, n - 1):
            out.append(p)
            continue
        a, b = _sub(path[(i - 1) % n], p), _sub(path[(i + 1) % n], p)
        la, lb = math.sqrt(_dot(a, a)), math.sqrt(_dot(b, b))
        r = min(radius, la * .45, lb * .45)
        if r < 1e-5:
            out.append(p)
            continue
        first, last = _add(p, a, r / la), _add(p, b, r / lb)
        for k in range(steps + 1):                              # a parabola through both, near enough to an arc
            t = k / steps
            out.append(tuple((1 - t) ** 2 * f + 2 * t * (1 - t) * m + t * t * e for f, m, e in zip(first, p, last)))
    return out


def ring(middle, wide, high, z, power=2.6, sides=14, flat_bottom=False):
    """A rounded oblong across the vehicle at z."""
    out = []
    for k in range(sides):
        a = 2 * math.pi * (k + .5) / sides
        c, s = math.cos(a), math.sin(a)
        x = math.copysign(abs(c) ** (2 / power), c) * wide / 2
        y = math.copysign(abs(s) ** (2 / power), s) * high / 2
        if flat_bottom and y < 0:
            y = max(y, -high / 2 * .8)
        out.append((middle[0] + x, middle[1] + y, z))
    return out


def loop(w, l, y, corner=.3):
    """A rounded rectangle lying flat."""
    r = min(w, l) * corner
    return rounded([(-w / 2, y, l / 2), (w / 2, y, l / 2), (w / 2, y, -l / 2), (-w / 2, y, -l / 2)], r, closed=True)


def spread(count, wide):
    """`count` places evenly inside a width, none at its edges."""
    return [wide * ((i + 1) / (count + 1) - .5) for i in range(count)]


# ---- the parts: each is made round the middle of its w x h x l box, facing forward -----------------------------------
def bumper(m, p):
    w, h, l, r = p["w"], p["h"], p["l"], p["thick"]
    front, back, arm = l / 2, -l / 2, min(w * .28, w / 2 - r)
    if p["style"] == "double":
        for y, bar in ((h / 2, w * .92), (-h / 2, w)):
            bend = min(l * .5, .1)
            m.tube(rounded([(-bar / 2, y, front - bend), (-bar / 2 * .86, y, front), (bar / 2 * .86, y, front), (bar / 2, y, front - bend)], .05), r)
        for x in (-arm, arm):
            m.tube([(x, -h / 2, front), (x, h / 2, front)], r * .85)
    elif p["style"] == "plate":
        m.slab((0, 0, front), (w, h, max(.008, r * .8)), "main", "dark")
        for x in (-w * .42, w * .42):
            for y in (-h * .32, h * .32):
                m.tube([(x, y, front), (x, y, front + r * .8 + .006)], max(.006, r * .6), "second", 6)
    else:
        m.tube(rounded([(-w / 2, -h / 2, front), (w / 2, -h / 2, front), (w / 2 * .9, h / 2, front), (-w / 2 * .9, h / 2, front)], min(w, h) * .3, closed=True), r, closed=True)
        if p["style"] == "bull":
            for x in spread(p["count"], w * .9):
                m.tube([(x, -h / 2, front), (x, h / 2, front)], r * .8)
            m.slab((0, -h * .30, front + r * .7), (w * .62, h * .3, .008), "second", "second")
    for x in (-arm, arm):
        m.tube(rounded([(x, -h * .42, front), (x, -h * .42, front - l * .45), (x * .8, h * .05, back)], .05), r)


def rack(m, p):
    w, h, l, r = p["w"], p["h"], p["l"], p["thick"]
    deck = h / 2 if p["style"] != "basket" else -h * .1
    foot = -h / 2
    if p["style"] == "flat":
        m.slab((0, deck, 0), (w, max(.012, r), l), "main", "dark")
        m.tube(loop(w * .96, l * .96, deck + r * 2.4), r, "second", closed=True)
        for x in (-w * .46, w * .46):
            for z in spread(3, l):
                m.tube([(x, deck, z), (x, deck + r * 2.4, z)], r * .8, "second", 6)
    else:
        m.tube(loop(w, l, deck), r, closed=True)
        for x in spread(p["count"], w):
            m.tube([(x, deck, -l / 2), (x, deck, l / 2)], r * .75, "second", 6)
        if p["style"] == "basket":
            m.tube(loop(w * 1.06, l * 1.06, h / 2), r, closed=True)
            for sx in (-1, 1):
                for z in (-l * .36, 0, l * .36):
                    m.tube([(sx * w / 2, deck, z), (sx * w * .53, h / 2, z)], r * .75, "main", 6)
            for sz in (-1, 1):
                for x in (-w * .3, 0, w * .3):
                    m.tube([(x, deck, sz * l / 2), (x, h / 2, sz * l * .53)], r * .75, "main", 6)
    for x in (-w * .26, w * .26):
        for z in (-l * .3, l * .3):
            m.tube([(x, deck, z), (x * .6, foot - .02, z)], r * .9, "main", 6)


def seat(m, p):
    w, h, l = p["w"], p["h"], p["l"]
    # along it, front to back: (place, width, top, bottom), parts of w and h
    shape = {"race": [(1, .34, .1, -.5), (.86, .52, .16, -.5), (.4, .74, .05, -.5), (-.1, .96, 0, -.5), (-.5, 1, .1, -.5), (-.82, .88, .42, -.4), (-1, .6, .5, -.1)],
             "long": [(1, .38, 0, -.5), (.86, .56, .06, -.5), (.45, .8, 0, -.5), (.05, .98, .02, -.5), (-.12, 1, .3, -.5), (-.55, 1, .32, -.5), (-.88, .9, .44, -.5), (-1, .7, .3, -.3)],
             "bucket": [(1, .8, .02, -.5), (.86, .96, .1, -.5), (.2, 1, -.02, -.5), (-.5, 1, .02, -.5), (-.8, .96, .06, -.5)],
             "bench": [(1, .94, 0, -.5), (.8, 1, .3, -.5), (0, 1, .26, -.5), (-.8, 1, .3, -.5), (-1, .94, 0, -.5)]}[p["style"]]
    rows = []
    for t, wide, top, low in shape:
        rows.append(ring((0, h * (top + low) / 2), w * wide, h * (top - low), t * l / 2, 3.2))
    m.loft(rows, "main")
    trim = [ring((0, h * (low + .1)), w * wide * 1.03, h * .16, t * l / 2 * 1.01, 4) for t, wide, _, low in shape]
    m.loft(trim, "second")
    if p["style"] == "bucket":                                  # its back goes up from the rear edge
        tall = max(h * 2.6, .2)
        back = []
        for t, wide in ((0, .9), (.25, 1), (.7, .96), (.94, .8), (1, .5)):
            back.append([(x, y + t * tall, z - t * tall * .22) for x, z, y in
                         ((a, b, 0) for a, b, _ in ring((0, -l * .44), w * wide, max(.05, h * .45), 0, 3))])
        m.loft(back, "main")
        m.slab((0, tall * .55, -l * .44 - tall * .12 + max(.05, h * .45) / 2), (w * .5, tall * .4, .012), "second", "second")


def exhaust(m, p):
    w, h, l, r = p["w"], p["h"], p["l"], p["thick"]
    size = min(w, h) / 2
    if p["style"] == "stack":                                   # up, with a guard and a cut end
        tall = max(h * 5, .3)
        m.tube(rounded([(0, 0, l / 2), (0, 0, 0), (0, tall, 0)], .08), r * 1.3, "second", 10)
        m.tube([(0, tall * .22, 0), (0, tall * .28, 0), (0, tall * .82, 0), (0, tall * .88, 0)], [r * 1.3, size, size, r * 1.3], "main", 12)
        m.tube([(0, tall * .98, 0), (0, tall * 1.06, -.05)], [r * 1.5, r * 1.6], "main", 10, end_name="dark")
        return
    for x in ((-w * .55, w * .55) if p["style"] == "dual" else (0,)):
        pipe = [(0, -h * .5, l / 2), (x * .6, -h * .2, l * .28), (x, 0, l * .12), (x, 0, -l * .02)]
        m.tube(rounded(pipe, .05), r, "second", 8)
        if p["style"] == "mega":
            m.tube([(x, 0, 0), (x, 0, -l * .42), (x, 0, -l / 2)], [r, size, size * 1.04], "main", 14, end_name="dark")
            m.tube([(x, 0, -l * .30), (x, 0, -l * .33)], size * .86, "second", 14)
        else:
            m.tube([(x, 0, .02), (x, 0, -l * .04), (x, 0, -l * .42), (x, 0, -l * .47)], [r, size, size, size * .7], "main", 14)
            for z in (-l * .05, -l * .40):
                m.tube([(x, 0, z), (x, 0, z - .022)], size * 1.05, "second", 14)
            m.tube([(x, 0, -l * .45), (x, 0, -l / 2)], [size * .5, size * .5], "second", 10, end_name="dark")


def fender(m, p):
    w, h, l, t = p["w"], p["h"], p["l"], p["thick"]
    lean = 0.0
    if p["style"] == "flat":                                    # a truck's: level, then down behind
        path = rounded([(0, -h * .1, l / 2), (0, h / 2, l * .34), (0, h / 2, -l * .30), (0, -h / 2, -l / 2)], .08)
        path = [(q[1], q[2]) for q in path]
    else:
        low, high = {"short": (62, 168)}.get(p["style"], (18, 162))
        path = [(h * math.sin(a) - h / 2, l / 2 * math.cos(a)) for a in (math.radians(low + (high - low) * i / 12) for i in range(13))]
        lean = h * .28 if p["style"] == "wide" else 0
    m.strip(path, -w / 2, w / 2, t, "main", "dark", lean)
    edge = [(w / 2, y - lean - t / 2, z) for y, z in path]      # a rolled edge, and a stay to the frame
    m.tube(edge, t * .8, "second", 6)
    y, z = path[len(path) // 2]
    m.tube([(w * .1, y - t * 1.5, z), (-w / 2 - .06, y - t * 1.5 - .03, z)], max(.008, t * .8), "second", 6)


def lights(m, p):
    w, h, l, r = p["w"], p["h"], p["l"], p["thick"]
    n = p["count"]
    step = w / n
    if p["style"] == "bar":
        m.slab((0, 0, 0), (w, h, l), "main", "main")
        for i in range(n):
            m.slab((-w / 2 + step * (i + .5), 0, l / 2), (step * .82, h * .72, .008), "light", "second")
    else:
        m.tube([(-w / 2, -h * .62, -l * .2), (w / 2, -h * .62, -l * .2)], max(.006, r * .7), "main")
        size = min(h, step * .96) / 2
        for i in range(n):
            x = -w / 2 + step * (i + .5)
            if p["style"] == "round":
                m.tube([(x, 0, -l / 2), (x, 0, -l * .1), (x, 0, l / 2)], [size * .45, size, size], "main", 14)
                m.tube([(x, 0, l / 2), (x, 0, l / 2 + .006)], size * .86, "light", 14)
            else:
                m.slab((x, 0, 0), (size * 2, h, l), "main", "main")
                m.slab((x, 0, l / 2), (size * 1.66, h * .82, .008), "light", "second")
            m.tube([(x, 0, -l * .2), (x, -h * .62, -l * .2)], max(.005, r * .5), "main", 6)
    for x in (-w * .36, w * .36):
        m.tube([(x, -h * .4, -l * .2), (x, -h * .5 - .07, -l * .2)], max(.006, r * .6), "main", 6)


def screen(m, p):
    w, h, l, t = p["w"], p["h"], p["l"], p["thick"]
    bend = l if p["style"] == "tall" else 0
    n = 10

    def at(i, up, off):
        s = -1 + 2 * i / n
        narrow = 1 - .22 * max(0, up) if bend else 1
        return (s * w / 2 * narrow, up * h / 2, bend / 2 - bend * s * s + off)
    front = [[at(i, up, t / 2) for i in range(n + 1)] for up in (-1, -.3, .4, 1)]
    back = [[at(i, up, -t / 2) for i in range(n + 1)] for up in (-1, -.3, .4, 1)]
    m.grid(front, "main", lambda q: (q[0], q[1], q[2] - 1))
    m.grid(back, "main", lambda q: (q[0], q[1], q[2] + 1))
    edge = [at(i, -1, 0) for i in range(n + 1)] + [at(n, .4, 0)] + [at(i, 1, 0) for i in range(n, -1, -1)] + [at(0, .4, 0)]
    m.tube(edge, max(.005, t * .75), "second", 6, closed=True)
    for i in (2, n - 2):
        a = at(i, -.8, 0)
        m.tube([a, (a[0] * .8, a[1] - .08, a[2] - .10)], max(.005, t * .7), "second", 6)


def cage(m, p):
    w, h, l, r = p["w"], p["h"], p["l"], p["thick"]
    top, low, narrow = h / 2, -h / 2, .8

    def hoop(z, lean):
        return rounded([(-w / 2, low, z), (-w / 2, top - h * .3, z + lean * .7), (-w / 2 * narrow, top, z + lean),
                        (w / 2 * narrow, top, z + lean), (w / 2, top - h * .3, z + lean * .7), (w / 2, low, z)], .1)
    if p["style"] == "hoop":
        m.tube(hoop(0, 0), r)
        for sx in (-1, 1):
            m.tube([(sx * w * .43, top - h * .16, 0), (sx * w * .36, low + h * .1, -l / 2)], r * .85)
        m.tube([(-w * .47, 0, 0), (w * .47, 0, 0)], r * .85)
        return
    front, rear = l / 2, -l / 2
    lean = -l * .16
    m.tube(hoop(front, lean), r)
    m.tube(hoop(rear, 0), r)
    for sx in (-1, 1):
        m.tube([(sx * w / 2 * narrow, top, front + lean), (sx * w / 2 * narrow, top, rear)], r)
        m.tube([(sx * w / 2, low + h * .18, front), (sx * w / 2, low + h * .18, rear)], r)
        m.tube([(sx * w / 2 * .95, top - h * .2, rear), (sx * w / 2, low + h * .18, rear + l * .4)], r * .8)
    for i in range(p["count"]):
        z = rear + (l + lean) * (i + 1) / (p["count"] + 1)
        m.tube([(-w / 2 * narrow, top, z), (w / 2 * narrow, top, z)], r * .8)
    m.tube([(-w * .47, 0, rear), (w * .47, 0, rear)], r * .85)
    if p["style"] == "roof":
        m.slab((0, top + r, (front + lean + rear) / 2), (w * narrow * 1.06, .014, (l + lean) * 1.06), "second", "second")


def steps(m, p):
    w, h, l, r = p["w"], p["h"], p["l"], p["thick"]
    out, inside = w / 2, -w / 2
    if p["style"] == "plate":
        m.slab((0, 0, 0), (w, max(.012, r), l), "main", "dark")
        for z in spread(p["count"], l):
            m.slab((0, max(.012, r) / 2, z), (w * .84, .008, l / p["count"] * .3), "second", "second")
        for z in (-l * .3, l * .3):
            m.tube([(inside * .4, -r, z), (inside - .08, -r * 2, z)], r * .8, "main", 6)
        return
    m.tube(rounded([(inside - .06, 0, l / 2), (out, 0, l * .40), (out, 0, -l * .40), (inside - .06, 0, -l / 2)], .08), r)
    if p["style"] == "guard":
        for x in [inside + (w * .94) * (i + 1) / (p["count"] + 1) for i in range(p["count"])]:
            m.tube([(x, -r * .3, l * .42), (x, -r * .3, -l * .42)], r * .55, "second", 6)
        m.slab((inside * .1, -r * .6, 0), (w * .8, .008, l * .22), "second", "second")
        m.tube([(out, 0, l * .30), (out, h, l * .30), ], r * .8, "main", 6)


def box(m, p):
    w, h, l, n = p["w"], p["h"], p["l"], p["count"]
    style = p["style"]
    if style in ("crate", "tray"):
        board = min(.022, w * .1, l * .1)
        gap = h / n
        for i in range(n):
            y = -h / 2 + gap * (i + .5)
            for z in (-l / 2 + board / 2, l / 2 - board / 2):
                m.slab((0, y, z), (w, gap * .88, board), "main", "main")
            for x in (-w / 2 + board / 2, w / 2 - board / 2):
                m.slab((x, y, 0), (board, gap * .88, l - 2 * board), "main", "main")
        m.slab((0, -h / 2 + board / 2, 0), (w - 2 * board, board, l - 2 * board), "dark", "dark")
        if style == "crate":
            for x in [(-.5 + (i + .5) / 5) * w for i in range(5)]:
                m.slab((x, h / 2 + board / 2, 0), (w / 5 * .9, board, l), "main", "main")
        for x in (-w / 2, w / 2):
            for z in (-l / 2, l / 2):
                m.slab((x * .99, 0, z * .99), (board * 1.7, h * 1.02, board * 1.7), "second", "second")
    elif style == "barrel":
        r = min(w, l) / 2
        up = [(0, h * (i / 8 - .5), 0) for i in range(9)]
        m.tube(up, [r * (.8 + .2 * math.sin(math.pi * i / 8)) for i in range(9)], "main", 16, end_name="dark")
        for i in range(n):
            t = (i + .5) / n
            m.tube([(0, h * (t - .5) - .012, 0), (0, h * (t - .5) + .012, 0)], r * (.8 + .2 * math.sin(math.pi * t)) + .005, "second", 16)
    elif style == "jerry":
        m.slab((0, -h * .06, 0), (w, h * .88, l), "main", "main", .14)
        for x in (-w / 2, w / 2):
            m.slab((x, -h * .06, 0), (.008, h * .6, l * .62), "dark", "dark")
        for k in (-1, 0, 1):
            m.tube([(k * w * .28, h * .44, l * .2), (k * w * .28, h * .44, -l * .2)], max(.007, min(w, l) * .06), "main", 6)
        m.tube([(0, h * .36, l * .34), (0, h / 2, l * .40)], min(w, l) * .16, "second", 10)
    else:
        m.slab((0, -h * .1, 0), (w, h * .8, l), "main", "main", .1)
        m.slab((0, h * .4, 0), (w * 1.03, h * .2, l * 1.03), "main", "dark", .25)
        for x in (-w * .28, w * .28):
            m.slab((x, h * .26, l / 2), (w * .1, h * .2, .02), "second", "second")
        for x in (-w * .36, 0, w * .36):
            m.slab((x, -h * .1, 0), (.03, h * .82, l * 1.02), "second", "second")


def wing(m, p):
    w, h, l, t = p["w"], p["h"], p["l"], p["thick"]

    def blade(y, z, long, wide):
        """An upside-down wing: flat on top, bent below."""
        top = [(y, z + long / 2), (y + long * .02, z), (y + long * .10, z - long / 2)]
        rows = []
        for x in (-wide / 2, wide / 2):
            low = [(y - t * 1.2 * math.sin(math.pi * i / 6) - .002 + long * .10 * (i / 6) ** 2, z + long / 2 - long * i / 6) for i in range(7)]
            rows.append([(x, a, b) for a, b in low] + [(x, a + .003, b) for a, b in reversed(top)])
        m.loft(rows, "main", "main")
    if p["style"] == "lip":
        blade(h * .1, 0, l, w)
        for x in (-w * .35, w * .35):
            m.slab((x, -h * .2, l * .2), (.012, h * .6, l * .5), "second", "second")
        return
    blade(h / 2, 0, l, w)
    if p["style"] == "double":
        blade(h * .12, l * .08, l * .7, w * .96)
    for x in (-w / 2, w / 2):
        m.slab((x, h * .36, 0), (.010, h * .46, l * 1.15), "second", "second")
    for x in (-w * .22, w * .22):
        m.tube([(x, h / 2 - t, 0), (x * .8, -h / 2, l * .5)], max(.008, t * .8), "second", 6)


def flag(m, p):
    w, h, l, r = p["w"], p["h"], p["l"], p["thick"]
    m.tube([(0, -h / 2 + h * i / 5, -h * .06 * (i / 5) ** 2) for i in range(6)], [r * (1 - .1 * i) for i in range(6)], "second", 6)
    top, back = h / 2, -h * .06
    if p["style"] == "ball":
        size = max(.02, l * .16)
        _ball(m, (0, top, back), (size, size, size), "main")
        return
    tall = min(h * .4, l * .66)
    rows = []
    for i in range(9):
        t = i / 8
        wave = math.sin(t * 5.5) * l * .06 * t
        shrink = 1 - t if p["style"] == "pennant" else 1
        middle = top - tall / 2
        rows.append([(wave, middle + tall / 2 * shrink * s, back - t * l) for s in (1, 0, -1)])
    m.grid(rows, "main", lambda q: (q[0] - 1, q[1], q[2]))      # both sides
    m.grid([[_add(q, (-.002, 0, 0)) for q in row] for row in rows], "main", lambda q: (q[0] + 1, q[1], q[2]))


def nose(m, p):
    w, h, l = p["w"], p["h"], p["l"]
    if p["style"] == "grille":
        edge = min(w, h) * .12
        m.slab((0, 0, -l * .1), (w, h, l * .8), "main", "main", .1)
        for y in (h / 2 - edge / 2, -h / 2 + edge / 2):
            m.slab((0, y, l * .36), (w, edge, l * .2), "main", "main")
        m.slab((0, 0, l * .31), (w * .9, h - edge * 2, .01), "dark", "dark")
        step = w * .84 / p["count"]
        for i in range(p["count"]):
            m.slab((-w * .42 + step * (i + .5), 0, l * .38), (step * .46, h - edge * 2, l * .14), "second", "second")
        return
    if p["style"] == "round":
        rows = [(math.sin(a), math.cos(a)) for a in (math.radians(d) for d in (0, 14, 30, 48, 66, 80, 88))]
        m.loft([ring((0, 0), max(.004, w * k), max(.004, h * k), -l / 2 + l * z, 2.4) for z, k in rows], "main")
        m.loft([ring((0, 0), w * 1.03, h * 1.03, z, 2.4) for z in (-l / 2, -l / 2 + l * .08)], "second")
        return
    m.loft([[(x * w / 2 * wide, (h / 2 * up if s > 0 else -h / 2), z * l / 2) for x, s in ((-1, -1), (-1, 1), (1, 1), (1, -1))]
            for z, wide, up in ((-1, 1, 1), (.2, .92, .5), (1, .7, -.6))], "main")
    m.slab((0, -h * .42, l * .1), (w * 1.04, h * .10, l * .9), "second", "second")


def tank(m, p):
    w, h, l, n = p["w"], p["h"], p["l"], p["count"]
    if p["style"] == "round":
        rows = [(1, .30, .32), (.9, .56, .58), (.55, .92, .92), (.1, 1, 1), (-.4, .86, .92), (-.85, .56, .66), (-1, .36, .4)]
        m.loft([ring((0, -h * .1 * (1 - k)), w * k2, h * k, z * l / 2, 2.5) for z, k2, k in rows], "main")
        m.tube([(0, h * .44, l * .12), (0, h / 2 + .018, l * .12)], min(w, l) * .14, "second", 12)
        return
    r = min(w, h) / 2
    ends = [(l / 2, r * .7), (l / 2 - r * .15, r), (-l / 2 + r * .15, r), (-l / 2, r * .7)]
    m.tube([(0, 0, z) for z, _ in ends], [q for _, q in ends], "main", 18, end_name="dark")
    for z in spread(n, l):
        m.tube([(0, 0, z + .012), (0, 0, z - .012)], r * 1.035, "second", 18)
    if p["style"] == "boiler":
        m.tube([(0, 0, l / 2 - .004), (0, 0, l / 2 + .02)], r * .62, "second", 16)
        m.tube([(0, r * .9, -l * .1), (0, r * 1.35, -l * .1), (0, r * 1.5, -l * .1), (0, r * 1.62, -l * .1)], [r * .32, r * .32, r * .22, .004], "second", 14)
    else:
        m.tube([(r * .4, r * .8, l * .25), (r * .4, r * 1.08, l * .25)], r * .16, "second", 10)


def _ball(m, middle, half, name):
    rows = []
    for i in range(9):
        a = math.pi * i / 8
        rows.append([(middle[0] + half[0] * math.sin(a) * math.cos(b), middle[1] + half[1] * math.cos(a), middle[2] + half[2] * math.sin(a) * math.sin(b))
                     for b in (2 * math.pi * k / 14 for k in range(14))])
    m.grid(rows, name, lambda q: middle, closed=True)


def shape(m, p):
    w, h, l = p["w"], p["h"], p["l"]
    style = p["style"]
    if style == "box":
        m.slab((0, 0, 0), (w, h, l), "main", "main", .05)
    elif style == "ball":
        _ball(m, (0, 0, 0), (w / 2, h / 2, l / 2), "main")
    elif style == "wedge":
        a, b = -w / 2, w / 2
        inside = (0, -h * .2, -l * .2)
        m.flat([(a, -h / 2, -l / 2), (b, -h / 2, -l / 2), (b, h / 2, -l / 2), (a, h / 2, -l / 2)], "main", inside)
        m.flat([(a, -h / 2, -l / 2), (b, -h / 2, -l / 2), (b, -h / 2, l / 2), (a, -h / 2, l / 2)], "main", inside)
        m.flat([(a, h / 2, -l / 2), (b, h / 2, -l / 2), (b, -h / 2, l / 2), (a, -h / 2, l / 2)], "main", inside)
        for x in (a, b):
            m.flat([(x, -h / 2, -l / 2), (x, h / 2, -l / 2), (x, -h / 2, l / 2)], "main", inside)
    else:                                                       # along its length
        small = .02 if style == "cone" else 1
        rows = [[(w / 2 * k * math.cos(a), h / 2 * k * math.sin(a), z) for a in (2 * math.pi * i / 16 for i in range(16))]
                for z, k in ((-l / 2, 1), (0, (1 + small) / 2), (l / 2, small))]
        m.loft(rows, "main", "main")


MAKERS = {"bumper": bumper, "rack": rack, "seat": seat, "exhaust": exhaust, "fender": fender, "lights": lights, "screen": screen,
          "cage": cage, "steps": steps, "box": box, "wing": wing, "flag": flag, "nose": nose, "tank": tank, "shape": shape,
          "body": lambda m, p: bodies.body(m, p, sys.modules[__name__]), "steering": lambda m, p: bodies.steering(m, p, sys.modules[__name__])}


def in_place(part, number=0):
    """One part round its own middle, before it is pulled into shape, tilted and moved: (positions, normals, uvs, triangles)."""
    if part["kind"] == OWN:
        return own_parts.sized(part["model"], part["w"], part["h"], part["l"])
    m = Maker(number)
    MAKERS[part["kind"]](m, part)
    return m.pos, m.nor, m.uv, m.tri


def bounds(part):
    """The corners of the box round a part as in_place() has it: where the shape cage's outer points start."""
    pos = in_place(part)[0]
    return [min(p[k] for p in pos) for k in range(3)], [max(p[k] for p in pos) for k in range(3)]


def make(part, number=0, place=(0.0, 0.0, 1.0)):
    """One part where it goes on the vehicle: (positions, normals, uvs, triangles). number: whose colours it has;
    place: where its colours are in the picture (layout)."""
    mesh = in_place(part, number)
    if part.get("shape"):
        mesh = own_parts.pulled(mesh, part["shape"])
    if place != (0.0, 0.0, 1.0):
        mesh = mesh[0], mesh[1], [(place[0] + u * place[2], place[1] + v * place[2]) for u, v in mesh[2]], mesh[3]
    pos, nor = _placed(part, mesh[0]), _placed(part, mesh[1], False)
    mesh = pos, nor, mesh[2], mesh[3]
    if part["pair"]:                                            # the same on the other side
        other = tires.mirrored(mesh)
        first = len(pos)
        mesh = (pos + other[0], nor + other[1], mesh[2] + other[2], mesh[3] + [tuple(i + first for i in t) for t in other[3]])
    return mesh


def smoke_places(spec):
    """Where the exhausts end, in order: smoke comes out there (dress() in track_editor.py)."""
    out = []
    for part in spec["parts"]:
        if not part.get("smoke", part["kind"] == "exhaust"):
            continue
        w, h, l = part["w"], part["h"], part["l"]
        if part["kind"] != "exhaust":
            ends = [(0, 0, -l / 2)]
        elif part["style"] == "stack":
            ends = [(0, max(h * 5, .3) * 1.06, -.05)]
        else:
            ends = [(x, 0, -l / 2) for x in ((-w * .55, w * .55) if part["style"] == "dual" else (0,))]
        if part.get("shape"):
            low, high = bounds(part)
            ends = [own_parts.moved_place(p, low, high, part["shape"]) for p in ends]
        ends = _placed(part, ends)
        out += ends + ([(-x, y, z) for x, y, z in ends] if part["pair"] else [])
    return out[:MOST_SMOKES]


def _placed(part, points, at=True):
    """Points of a part tilted, turned and, for places, put where the part goes."""
    tilt, turn = math.radians(part["tilt"]), math.radians(part["turn"])
    ct, st, cy, sy = math.cos(tilt), math.sin(tilt), math.cos(turn), math.sin(turn)
    out, move = [], (part["x"], part["y"], part["z"]) if at else (0, 0, 0)
    for x, y, z in points:
        y, z = y * ct + z * st, z * ct - y * st                 # tilt: a front that rises
        out.append((x * cy + z * sy + move[0], y + move[1], z * cy - x * sy + move[2]))
    return out


def make_all(spec):
    every, places = [[], [], [], []], layout(spec)[1]
    for number, part in enumerate(spec["parts"]):
        mesh = make(part, number, places[number])
        first = len(every[0])
        for k in range(3):
            every[k] += mesh[k]
        every[3] += [tuple(i + first for i in t) for t in mesh[3]]
    return tuple(every)


def moved(mesh, by):
    return ([_add(p, by) for p in mesh[0]],) + tuple(mesh[1:])


# ---- into the game's files --------------------------------------------------------------------------------------------
MOST_TRIANGLES = 24000
MOST_SMOKES = 8                                             # as many as src/decomp/vehicles_ext.c looks for


def check_size(triangles):
    if triangles > MOST_TRIANGLES:
        raise ValueError("too many parts at once: take one off, or use fewer bars")


PIECE = 6000                                                # triangles; one mesh of 23,000 is not drawn at all


def split(mesh, most=PIECE):
    """A mesh as several, none with more triangles than that."""
    pos, nor, uvs, tris = mesh
    for first in range(0, len(tris), most):
        seen, own = {}, []
        for t in tris[first:first + most]:
            own.append(tuple(seen.setdefault(i, len(seen)) for i in t))
        yield [pos[i] for i in seen], [nor[i] for i in seen], [uvs[i] for i in seen], own


def with_mesh(data, mesh, picture_name):
    """The .rom with this mesh too (as several where it is big), and one more picture for it."""
    tris = mesh[3]
    if not tris:
        return data
    check_size(len(tris))
    meshes, end, ok = romwalk.walk(data)
    if not ok:
        raise ValueError("cannot read this model file")
    count, = struct.unpack_from("<I", data, 0x0C)
    names = models.texture_names(data)
    like = names.index("GEN_components") if "GEN_components" in names else 0
    record = bytearray(data[0x48 + 140 * like:0x48 + 140 * (like + 1)])
    record[:32] = picture_name.encode("latin-1").ljust(32, b"\0")
    split_at = 0x48 + 140 * count
    # the last word but seven says when a mesh is drawn; one like the file's own plain ones
    plain = next((h[4] for _, h, _ in meshes if h[0] == 0 and h[1] >= 0 and h[5]), -1)
    out = bytearray(data[:split_at]) + record + data[split_at:]
    more = 0
    for pos, nor, uvs, own in split(mesh):
        out += struct.pack("<12i", 0, count, -1, -1, plain, len(own), 0, 0, len(pos), -1, -1, -1)
        out += b"".join(struct.pack("<3I", *t) for t in own)
        out += b"".join(struct.pack("<8f4fIf", *p, *n, *uv, 0, 0, 0, 0, tires.PLAIN, 0) for p, n, uv in zip(pos, nor, uvs))
        more += 1
    struct.pack_into("<I", out, 0x0C, count + 1)
    struct.pack_into("<I", out, 0x20, len(meshes) + more)
    return tires._set_box(bytes(out))


def pieces(data, move=(0.0, 0.0, 0.0)):
    """Every curved patch and triangle of a .rom: [(mesh, "patch" or "tri", number, picture's name, middle)]."""
    names, out = models.texture_names(data), []
    for m, (at, h, _) in enumerate(romwalk.walk(data)[0]):
        name = names[h[1]] if 0 <= h[1] < len(names) else ""
        first = at + 48 + 12 * h[5]
        for i in range(h[5]):
            corners = [struct.unpack_from("<3f", data, first + 56 * k) for k in struct.unpack_from("<3I", data, at + 48 + 12 * i)]
            out.append((m, "tri", i, name, tuple(sum(c[k] for c in corners) / 3 + move[k] for k in range(3))))
        for b in range(h[6]):
            f = struct.unpack_from("<48f", data, first + 56 * h[8] + 672 * b + 12)
            out.append((m, "patch", b, name, tuple(sum(f[16 * k:16 * k + 16]) / 16 + move[k] for k in range(3))))
    return out


def without(data, gone):
    """The .rom without some of its patches and triangles: gone(mesh, "patch" or "tri", number)."""
    meshes, _, ok = romwalk.walk(data)
    if not ok:
        raise ValueError("cannot read this model file")
    out = bytearray(data[:meshes[0][0]])
    for m, (at, h, _) in enumerate(meshes):
        tris = [data[at + 48 + 12 * i:at + 60 + 12 * i] for i in range(h[5]) if not gone(m, "tri", i)]
        verts = at + 48 + 12 * h[5]
        bends = verts + 56 * h[8]
        kept = [data[bends + 672 * b:bends + 672 * (b + 1)] for b in range(h[6]) if not gone(m, "patch", b)]
        head = bytearray(data[at:at + 48])
        corners = data[verts:bends] if tris or not h[5] else b""
        struct.pack_into("<4i", head, 20, len(tris), len(kept), h[7], len(corners) // 56)
        out += head + b"".join(tris) + corners + b"".join(kept) + data[bends + 672 * h[6]:bends + 672 * h[6] + 4 * h[7]]
    return bytes(out)


def bodywork(name):
    """Whether a picture is a vehicle's own paint, and not the frame's and engine's."""
    return not name.startswith("GEN_") and name != ""


def hide_in_part(data, paint_only):
    """A part's file with nothing to see in it, or without what has the vehicle's paint."""
    if not paint_only:
        return without(data, lambda *_: True)
    names = {(m, what, i): name for m, what, i, name, _ in pieces(data)}
    return without(data, lambda *key: bodywork(names[key]))


CLOSE = .06                                                 # metres; the worst real one is 0.043 (Charger)


def hide_in_menu(data, parts):
    """The select-screen model, which is one file, without the same pieces as these part files have:
    [(the part's data, where it is placed, paint only)]."""
    here, gone = pieces(data), set()
    for part, move, paint_only in parts:
        for _, what, _, name, middle in pieces(part, move):
            if paint_only and not bodywork(name):
                continue
            near = [(math.dist(middle, p[4]), p[:3]) for p in here if p[1] == what and p[3] == name and p[:3] not in gone]
            best = min(near, default=(9, None))
            if best[0] < CLOSE:
                gone.add(best[1])
    return without(data, lambda *key: key in gone)
