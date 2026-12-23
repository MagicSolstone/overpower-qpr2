"""Whole bodies for a vehicle that is not to look like a quad (mower, wagon, kart ...), what to steer it with, and the
ready-made vehicles of the Studio's "New vehicle" page. The shapes are parts like the others (parts.py uses this file).

Every body is drawn in a box from -.5 to .5 each way: x to the right, y up, z forward. In the box's usual place the seat
is at y .33, z -.12, the feet at y -.6, x .4 either side, z -.1, and the hands are above it, at z .1.
"""
import math

STYLES = {
    "body": {"mower": ("Lawn mower", ""), "wagon": ("Wagon", "n"), "kart": ("Go-kart", "t"), "truck": ("Pickup", "n"), "rod": ("Hot rod", "n"),
             "buggy": ("Tube buggy", "t"), "boat": ("Boat", ""), "tub": ("Bathtub", ""), "couch": ("Couch", "n")},
    "steering": {"wheel": ("Steering wheel", "t"), "bars": ("Handlebars", "t"), "tiller": ("Levers", "t"), "yoke": ("Yoke", "t")},
}
SIZES = {"body": ((.3, 1.4), (.2, 1.4), (.6, 2.8)), "steering": ((.2, .9), (.1, .9), (.05, .9))}


class Pen:
    """Draws on a parts.Maker with places given as parts of the box."""
    def __init__(self, m, p, tools):
        self.m, self.size, self.t = m, (p["w"], p["h"], p["l"]), tools

    def at(self, x, y, z):
        return tuple(v * s for v, s in zip((x, y, z), self.size))

    def slab(self, middle, size, name="main", edge=None, soft=.12):
        self.m.slab(self.at(*middle), [v * s for v, s in zip(size, self.size)], name, edge, soft)

    def loft(self, rows, name="main", power=3.0, ends=None):
        """rows: (z, width, top, bottom)."""
        w, h, l = self.size
        self.m.loft([self.t.ring((0, h * (top + low) / 2), max(.004, w * wide), max(.004, h * (top - low)), z * l, power) for z, wide, top, low in rows],
                    name, ends or name)

    def tube(self, path, radius, name="main", sides=8, round_by=0.0, **more):
        path = [self.at(*p) for p in path]
        self.m.tube(self.t.rounded(path, round_by) if round_by else path, radius, name, sides, **more)

    def both(self, draw):
        for side in (-1, 1):
            draw(side)

    def basin(self, rows, thick, outer="main", inner="second", floor=.12):
        """An open hull: rows of (z, half width at the rim, rim height, bottom height). Its inside is its own skin."""
        w, h, l = self.size
        angles = [math.pi * k / 10 for k in range(11)]

        def skin(less):
            out = []
            for z, half, rim, low in rows:
                deep = (rim - low) * h - less
                out.append([(math.copysign(abs(math.cos(a)) ** .6, math.cos(a)) * max(.002, half * w - less), rim * h - deep * math.sin(a) ** .7, z * l * (1 - less / l)) for a in angles])
            return out
        out, into = skin(0), skin(thick)
        above = {id(p): (0, row[2] * h, p[2]) for ring, row in zip(out + into, rows + rows) for p in ring}
        self.m.grid(out, outer, lambda p: above[id(p)])
        self.m.grid(into, inner, lambda p: (p[0] * 3, 2 * p[1] - above[id(p)][1] - 1, p[2]))
        for ring, less in ((out, 1), (into, -1)):               # both ends
            for row, near in ((ring[0], ring[1]), (ring[-1], ring[-2])):
                middle = tuple(sum(p[k] for p in row) / len(row) for k in range(3))
                back = tuple(sum(p[k] for p in near) / len(near) for k in range(3))
                inside = back if less > 0 else tuple(2 * a - b for a, b in zip(middle, back))
                for a, b in zip(row, row[1:] + row[:1]):
                    self.m.flat([middle, a, b], outer if less > 0 else inner, inside)
        for side in (0, -1):                                    # the rim
            path = [(row[side][0], row[side][1], row[side][2]) for row in out]
            self.m.tube(path, max(thick * .9, .008), "light", 6)
        for row in (out[0], out[-1]):
            self.m.tube([row[0], row[-1]], max(thick * .9, .008), "light", 6)


def seat(d, y=.2, z=-.16, wide=.62, long=.24, back=.55, name="second"):
    d.slab((0, y + .05, z), (wide, .13, long), name, name, .3)
    d.slab((0, y + .05 + back / 2, z - long / 2 - .02), (wide, back, .05), name, name, .3)


def lamps(d, x, y, z, size=.045):
    for side in (-1, 1):
        c = d.at(side * x, y, z)
        d.m.tube([(c[0], c[1], c[2] - .02), (c[0], c[1], c[2] + .012), (c[0], c[1], c[2] + .02)], [size, size, size * .8], "light", 12, end_name="light")


def body(m, p, tools):
    d, w, h, l, n = Pen(m, p, tools), p["w"], p["h"], p["l"], p["count"]
    t = p["thick"]
    style = p["style"]
    if style == "mower":
        d.loft([(.5, .56, .26, -.34), (.49, .66, .34, -.38), (.42, .72, .42, -.40), (.16, .74, .5, -.40), (.13, .70, .48, -.38)], "main", 5)
        d.slab((0, -.02, .497), (.5, .34, .012), "dark", "dark")
        for i in range(5):
            d.slab((0, -.14 + i * .06, .503), (.48, .02, .012), "second", "second")
        d.both(lambda s: d.slab((s * .372, .1, .3), (.01, .22, .16), "dark", "dark"))
        lamps(d, .2, .27, .49, .035)
        d.slab((0, .3, .13), (.62, .3, .03), "dark", "dark")
        d.slab((0, -.42, .02), (1.0, .06, .36), "second", "dark")                   # the foot boards
        d.both(lambda s: [d.slab((s * .4, -.385, z), (.16, .02, .012), "dark", "dark") for z in (-.08, -.04, 0, .04, .08)])
        d.loft([(-.12, .5, .02, -.42), (-.15, .62, .1, -.42), (-.34, .66, .1, -.42), (-.5, .6, .04, -.38)], "main", 5)
        d.both(lambda s: d.m.strip([(h * (.02 + .16 * math.sin(math.pi * k / 8)), l * (-.14 - .36 * k / 8)) for k in range(9)],
                                   *sorted((s * w * .24, s * w * .5)), .02, "main"))
        seat(d, .12, -.29, .46, .22, .42)
        d.both(lambda s: d.tube([(s * .27, .16, -.4), (s * .27, .34, -.38), (s * .27, .34, -.24)], .012, "dark", 6, .03))
        disc = [(0, h * y, l * .02) for y in (-.62, -.60, -.47, -.45)]                # the cutting deck
        m.tube(disc, [w * .5, w * .52, w * .52, w * .44], "main", 20, end_name="dark")
    elif style == "wagon":
        for i in range(n):
            d.slab((-.5 + (i + .5) / n, -.34, 0), (.94 / n, .07, 1.0), "main", "main", .1)
        for y in (-.2, -.02):
            d.both(lambda s: d.slab((s * .49, y, 0), (.035, .15, 1.0), "main", "main", .1))
            for z in (-.49, .49):
                d.slab((0, y, z), (.96, .15, .014), "main", "main", .1)
        d.both(lambda s: [d.slab((s * .515, -.14, z), (.02, .44, .035), "second", "second", .1) for z in (-.44, -.15, .15, .44)])
        for z in (-.28, .26):
            d.slab((0, -.42, z), (.8, .09, .06), "second", "dark")
        d.both(lambda s: d.slab((s * .3, .06, -.17), (.05, .3, .12), "main", "main"))
        d.slab((0, .23, -.17), (.84, .07, .19), "main", "main", .1)
        d.slab((0, .44, -.27), (.84, .2, .02), "main", "main", .1)
        d.both(lambda s: d.slab((s * .3, .34, -.268), (.05, .3, .02), "second", "second"))
        d.tube([(0, -.4, .48), (0, -.36, .5)], .025, "second", 8)
    elif style == "kart":
        d.slab((0, -.42, 0), (.62, .05, .92), "dark", "dark")
        d.both(lambda s: d.tube([(s * .30, -.38, .44), (s * .33, -.38, .2), (s * .33, -.38, -.46)], t, "second", 8, .06))
        d.loft([(.5, .5, -.24, -.42), (.47, .72, -.16, -.44), (.36, .78, -.06, -.44), (.24, .5, .12, -.42), (.2, .4, .14, -.4)], "main", 4)
        d.both(lambda s: m.loft([tools.ring((s * w * .42, h * -.27), w * wide, h * high, z * l, 3) for z, wide, high in
                                 ((.16, .06, .1), (.13, .15, .24), (-.12, .17, .28), (-.2, .1, .18))], "main"))
        d.slab((0, .0, -.13), (.34, .34, .16), "dark", "dark")
        seat(d, .16, -.14, .52, .2, .5)
        d.slab((0, -.18, -.38), (.5, .34, .16), "second", "dark")                    # the engine
        for i in range(4):
            d.slab((0, .02 + i * .045, -.38), (.36, .02, .13), "second", "second")
        d.both(lambda s: d.tube([(s * .2, -.2, -.44), (s * .24, -.1, -.52), (s * .24, .1, -.54)], .022, "light", 8, .03, end_name="dark"))
        d.tube([(-.4, -.3, .47), (-.4, -.3, .53), (.4, -.3, .53), (.4, -.3, .47)], t, "second", 8, .05)
    elif style == "truck":
        d.loft([(.5, .84, .1, -.36), (.485, .92, .2, -.4), (.2, .96, .27, -.4), (.17, .94, .26, -.4)], "main", 7)
        d.slab((0, -.08, .5), (.7, .24, .014), "dark", "dark")
        for i in range(n + 2):
            d.slab((-.33 + .66 * (i + .5) / (n + 2), -.08, .507), (.24 / (n + 2), .23, .014), "light", "light")
        lamps(d, .39, -.08, .5, .038)
        d.slab((0, -.32, .52), (1.04, .1, .03), "second", "second")
        d.slab((0, .24, .16), (.92, .1, .05), "dark", "dark")
        d.slab((0, -.38, -.02), (.94, .06, .4), "dark", "dark")
        d.both(lambda s: d.slab((s * .485, -.16, -.02), (.03, .4, .38), "main", "main"))
        d.both(lambda s: d.slab((s * .505, -.02, -.12), (.02, .03, .05), "light", "light"))
        d.slab((0, .0, -.12), (.44, .34, .16), "dark", "dark")
        seat(d, .16, -.13, .56, .18, .4)
        d.slab((0, -.06, -.23), (.94, .5, .025), "main", "main")
        d.slab((0, -.26, -.37), (.94, .05, .27), "second", "dark")                   # the bed
        d.both(lambda s: d.slab((s * .48, -.08, -.37), (.04, .42, .27), "main", "main"))
        d.slab((0, -.08, -.495), (.94, .4, .02), "main", "main")
        d.both(lambda s: d.slab((s * .42, -.12, -.507), (.07, .1, .01), "light", "light"))
        d.slab((0, -.34, -.52), (.98, .08, .03), "second", "second")
    elif style == "rod":
        d.loft([(.5, .44, .3, -.36), (.48, .5, .34, -.38), (.45, .5, .34, -.38)], "light", 5, "dark")
        for i in range(n + 1):
            d.slab((-.18 + .36 * (i + .5) / (n + 1), -.01, .505), (.16 / (n + 1), .56, .012), "light", "light")
        d.loft([(.45, .48, .3, -.36), (.16, .62, .34, -.38), (.12, .66, .34, -.38)], "main", 4)
        d.both(lambda s: [d.tube([(s * .28, .02, z), (s * .42, -.02, z - .01), (s * .5, -.24, z - .05), (s * .5, -.3, z - .12)], .016, "light", 7, .03, end_name="dark") for z in (.4, .34, .28, .22)])
        d.slab((0, .4, .3), (.2, .16, .12), "light", "light")
        d.tube([(0, .46, .3), (0, .6, .3)], [.06, .075], "second", 12)
        lamps(d, .36, .14, .46, .045)
        d.slab((0, -.38, -.06), (.7, .06, .38), "dark", "dark")
        d.both(lambda s: d.slab((s * .34, -.14, -.02), (.05, .46, .3), "main", "main", .3))
        d.slab((0, .0, -.13), (.4, .34, .16), "dark", "dark")
        seat(d, .16, -.14, .54, .18, .36)
        d.loft([(-.24, .72, .34, -.38), (-.34, .74, .36, -.38), (-.44, .6, .2, -.36), (-.5, .3, -.02, -.28)], "main", 3)
        d.both(lambda s: d.slab((s * .24, -.02, -.475), (.08, .1, .02), "second", "second"))
    elif style == "buggy":
        low, top = -.38, .24
        rail = lambda s: d.tube([(s * .18, low + .1, .5), (s * .34, low, .3), (s * .4, low, -.3), (s * .22, low + .14, -.5)], t, "main", 8, .08)
        side = lambda s: d.tube([(s * .18, low + .14, .5), (s * .32, top - .1, .16), (s * .4, top - .16, -.08), (s * .34, top + .12, -.28), (s * .22, low + .18, -.5)], t, "main", 8, .06)
        d.both(rail)
        d.both(side)
        d.both(lambda s: d.tube([(s * .4, low, -.06), (s * .4, top - .16, -.08)], t * .9, "main", 7))
        d.both(lambda s: d.tube([(s * .33, low, .28), (s * .32, top - .1, .16)], t * .9, "main", 7))
        d.both(lambda s: d.tube([(s * .38, low, -.3), (s * .34, top + .12, -.28)], t * .9, "main", 7))
        for y, z, x in ((low + .12, .5, .18), (top - .1, .16, .32), (top + .12, -.28, .34), (low, 0, .4), (low, -.3, .4), (low + .16, -.5, .22)):
            d.tube([(-x, y, z), (x, y, z)], t * .9, "main", 7)
        d.slab((0, low - .02, 0), (.7, .03, .6), "dark", "dark")
        d.slab((0, .0, .34), (.44, .03, .3), "second", "second")
        d.both(lambda s: d.slab((s * .37, -.14, .04), (.015, .3, .2), "second", "second"))
        seat(d, .16, -.13, .5, .19, .5, "dark")
        d.slab((0, -.1, -.38), (.4, .34, .15), "light", "dark")
        for i in range(4):
            d.slab((0, .1 + i * .04, -.38), (.3, .018, .12), "light", "light")
    elif style == "boat":
        rows = [(-.5, .4, .12, -.34), (-.46, .46, .14, -.42), (-.1, .5, .14, -.46), (.2, .44, .2, -.44), (.38, .26, .28, -.32), (.47, .1, .36, -.1), (.5, .02, .4, .1)]
        d.basin(rows, .025)
        d.slab((0, -.24, -.1), (.66, .04, .6), "second", "second")
        d.slab((0, .19, .3), (.52, .03, .2), "main", "main")
        d.slab((0, .0, -.13), (.4, .34, .16), "dark", "dark")
        seat(d, .16, -.13, .6, .19, .34)
        d.slab((0, .1, -.54), (.2, .44, .08), "dark", "dark")                        # the motor
        d.slab((0, .36, -.54), (.26, .2, .12), "second", "second", .3)
        d.tube([(0, -.1, -.55), (0, -.5, -.56)], .022, "dark", 8)
        for a in range(3):
            k = 2 * math.pi * a / 3
            d.slab((.11 * math.cos(k), -.5 + .11 * math.sin(k) * w / h, -.585), (.13, .07, .008), "light", "light")
        stripe = [(row[1], row[2] - .1, row[0]) for row in rows[1:-1]]
        d.both(lambda s: d.tube([(s * (x * 1.005), y, z) for x, y, z in stripe], .012, "second", 6))
    elif style == "tub":
        d.basin([(-.5, .3, .3, -.02), (-.47, .42, .28, -.26), (-.34, .48, .22, -.38), (.3, .48, .2, -.4), (.44, .42, .22, -.3), (.5, .3, .24, -.04)], .022)
        d.both(lambda s: [(d.tube([(s * .36, -.3, z), (s * .44, -.42, z), (s * .44, -.52, z)], [.03, .022, .026], "light", 8), ) for z in (-.32, .3)])
        seat(d, .14, -.14, .5, .2, .02, "second")
        d.slab((0, -.08, -.14), (.4, .34, .14), "light", "light")
        d.both(lambda s: d.tube([(s * .1, .22, .47), (s * .1, .34, .47)], .014, "light", 8))
        d.both(lambda s: d.slab((s * .1, .36, .47), (.1, .03, .012), "light", "light"))
        d.tube([(0, .22, .49), (0, .42, .49), (0, .42, .4), (0, .34, .4)], .014, "light", 8, .03, end_name="dark")
    else:                                                                              # the couch
        d.slab((0, -.26, 0), (.98, .2, .6), "main", "dark", .2)
        d.both(lambda s: d.slab((s * .44, -.04, 0), (.13, .5, .6), "main", "main", .45))
        for i in range(max(1, min(4, n))):
            k = max(1, min(4, n))
            x = -.375 + .75 * (i + .5) / k
            d.slab((x, .02, .04), (.74 / k, .3, .5), "second", "second", .3)
            d.slab((x, .34, -.25), (.74 / k, .44, .11), "second", "second", .4)
        d.slab((0, .2, -.32), (.98, .78, .08), "main", "main", .4)
        d.both(lambda s: [d.tube([(s * .42, -.36, z), (s * .42, -.47, z)], [.025, .015], "dark", 8) for z in (-.24, .24)])
        d.slab((0, -.40, .12), (.5, .05, .5), "dark", "dark")


def steering(m, p, tools):
    """Its middle is between the hands. The column goes down and forward to the end of the box."""
    w, h, l, t = p["w"], p["h"], p["l"], p["thick"]
    foot = (0, -h, l)
    r = w / 2
    lean = math.atan2(l, h)                                     # square to the column
    up = lambda x, y: (x, y * math.sin(lean), y * math.cos(lean))
    if p["style"] == "wheel":
        rim = [up(r * math.cos(a), r * math.sin(a) + r * .0) for a in (2 * math.pi * k / 28 for k in range(28))]
        m.tube(rim, t, "main", 8, closed=True)
        for k in range(3):
            a = math.pi / 2 + 2 * math.pi * k / 3
            m.tube([(0, 0, 0), up(r * math.cos(a), r * math.sin(a))], t * .6, "second", 6)
        m.tube([tuple(-v * .02 for v in foot), tuple(v * .06 for v in foot)], [t * 2.6, t * 2.2], "second", 12)
        m.tube([(0, 0, 0), foot], t * .9, "dark", 8)
    elif p["style"] == "bars":
        m.tube(tools.rounded([(-r, 0, -.03), (-r * .45, -h * .08, .02), (-r * .25, -h * .34, .05), (r * .25, -h * .34, .05), (r * .45, -h * .08, .02), (r, 0, -.03)], .05), t, "second", 8)
        for s in (-1, 1):
            m.tube([(s * r * 1.02, 0, -.032), (s * r * .7, -h * .035, -.012)], t * 1.35, "dark", 8)
        m.tube([(0, -h * .34, .05), foot], t * 1.2, "main", 8)
    elif p["style"] == "tiller":
        for s in (-1, 1):
            m.tube(tools.rounded([(s * r, .03, -.02), (s * r, -h * .3, .02), (s * r * .8, -h, l)], .06), t, "second", 8)
            m.tube([(s * r, .07, -.03), (s * r, -.04, -.012)], t * 1.5, "main", 8)
    else:
        m.tube(tools.rounded([(-r, .07, -.02), (-r, -.06, 0), (0, -.09, .02), (r, -.06, 0), (r, .07, -.02)], .05), t * 1.2, "main", 8)
        m.tube([(0, -.09, .02), foot], t, "dark", 8)


# ---- ready-made vehicles ---------------------------------------------------------------------------------------------
# tires: a type and what differs from it. parts: a preset of parts.PRESETS and what differs. pose: one of the pose page's.
GONE = ["body", "exhaust", "frontFenders", "rearFenders"]


def _kit(label, about, tires, parts, hide=(), pose=None):
    return {"label": label, "about": about, "tires": tires, "parts": parts, "hide": list(hide), "pose": pose}


KITS = {
    "same": _kit("As it is", "Just a copy to change yourself.", None, []),
    "race": _kit("Race quad", "Low, loud, with a wing.", ("knobby", {"rimColour": "#d8dde3", "accent": "#b3261e"}),
                 [("frontBumper", {"style": "hoop"}), ("exhaust", {"style": "dual", "w": .2}), ("wing", {})], ["exhaust"]),
    "work": _kit("Work quad", "Racks, a crate and a bull bar.", ("mud", {}), [("frontBumper", {}), ("frontRack", {}), ("rearRack", {"style": "flat"}), ("box", {"y": 1.12}), ("lights", {})]),
    "monster": _kit("Monster", "Huge tires and a cage.", ("monster", {}), [("cage", {}), ("lights", {"y": 1.8, "z": .2}), ("exhaust", {"style": "stack", "x": .3, "y": .75, "z": -.3, "pair": True})], ["exhaust"]),
    "mower": _kit("Lawn mower", "Hood, cutting deck and a big seat.",
                  ("street", {"front": {"radius": .21, "width": .16}, "rear": {"radius": .31, "width": .26}, "rimColour": "#e0c020", "tread": "bars", "depth": .02}),
                  [("mower", {}), ("steeringWheel", {}), ("exhaust", {"style": "stack", "x": .16, "y": .80, "z": .55, "thick": .014, "w": .06, "h": .06, "l": .2})], GONE + ["handlebars"], "chair"),
    "wagon": _kit("Wagon", "Planks, a bench and wood wheels.", ("wagon", {"front": {"radius": .32, "width": .09}, "rear": {"radius": .4, "width": .1}}),
                  [("wagon", {}), ("levers", {})], GONE + ["handlebars"], "chair"),
    "kart": _kit("Go-kart", "Flat, with side pods and an engine behind.", ("street", {"front": {"radius": .2, "width": .24}, "rear": {"radius": .23, "width": .36}}),
                 [("kart", {}), ("steeringWheel", {"w": .4})], GONE + ["handlebars"], "chair"),
    "truck": _kit("Pickup", "A little truck with a bed.", ("street", {}), [("truck", {}), ("steeringWheel", {}), ("exhaust", {"x": .3, "y": .4, "z": -.85, "l": .4, "w": .07, "h": .07, "turn": 0})], GONE + ["handlebars"], "chair"),
    "rod": _kit("Hot rod", "Long hood, pipes, fat rear tires.", ("street", {"front": {"radius": .24, "width": .2}, "rear": {"radius": .35, "width": .46}, "stripeWidth": .3, "stripe": "#e8e4da"}),
                [("rod", {}), ("steeringWheel", {"w": .42})], GONE + ["handlebars"], "chair"),
    "buggy": _kit("Tube buggy", "A frame, a seat and an engine.", ("paddle", {}), [("buggy", {}), ("steeringWheel", {"w": .42}), ("exhaust", {"style": "mega", "y": .7, "z": -.98, "x": .1, "pair": True, "l": .4})], GONE + ["handlebars"], "chair"),
    "boat": _kit("Boat", "For when the track is wet.", ("balloon", {}), [("boat", {}), ("steeringWheel", {})], GONE + ["handlebars"], "chair"),
    "tub": _kit("Bathtub", "Clawed feet and taps.", ("minecart", {}), [("tub", {}), ("levers", {})], GONE + ["handlebars"], "chair"),
    "couch": _kit("Couch", "The most comfortable way down.", ("balloon", {"front": {"radius": .24, "width": .26}, "rear": {"radius": .26, "width": .3}}), [("couch", {}), ("levers", {})], GONE + ["handlebars"], "chair"),
}
