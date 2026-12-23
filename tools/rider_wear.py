"""What a rider of the creator wears to ride: the helmet with its guard, peak, pattern and stickers, and the pads.

Drawn with rider_maker's Mesh and Paint, for riders in its pose. The helmet's shell has a piece of the picture of its own;
where a point of that piece is on the head is known, so patterns and stickers are not stretched over it."""
import base64
import functools
import math

import rider_maker as rm
from rider_maker import MIDDLE, Curve, _add, _bump, _cross, _dot, _ease, _mix, _mix3, _spaced, _sub, _unit, on_body, rgb, shade

HELMETS = ("race", "aero", "trail", "road", "open", "half")
FULL = ("race", "aero", "trail", "road")                    # these have a chin bar
CROSS = ("race", "aero", "trail")                           # and these the long one of a helmet for ATVs and dirt bikes
OPEN = ("race", "aero")                                     # worn with goggles: no face shield fits behind the long chin bar
GUARDS = {"none": "Plain", "vents": "Vented", "beak": "Long nose", "teeth": "Shark teeth", "bars": "Cage bars"}
PEAKS = {"none": "None", "race": "Race", "vented": "Open wings", "scoop": "Air scoop", "sharp": "Stealth", "point": "Pointed", "wide": "Wide", "long": "Long", "short": "Short", "flip": "Raised"}
LENSES = {"amber": "Amber", "dark": "Dark", "silver": "Silver mirror", "gold": "Gold mirror", "blue": "Blue mirror", "fire": "Fire mirror", "green": "Green mirror", "purple": "Purple mirror"}
VISORS = {"none": "None", "dark": "Dark", "silver": "Silver mirror", "gold": "Gold mirror", "blue": "Blue mirror", "fire": "Fire mirror"}
PATTERNS = {"plain": "Plain", "shards": "Shatter", "sweep": "Sweep", "claw": "Claw marks", "block": "Color block", "blades": "Blades", "stripe": "Stripe", "twin": "Two stripes", "split": "Half and half",
            "wave": "Wave", "flames": "Flames", "bolt": "Lightning", "rings": "Rings", "checks": "Checkers", "camo": "Camo"}
TOPPERS = {"none": "None", "mohawk": "Mohawk", "spikes": "Spikes", "fin": "Shark fin", "camera": "Camera"}
# ready-made helmets to start from
_look = lambda label, hat, shell, one, two, chin, pattern, **more: (label, {"hat": hat, "hatColor": shell, "hatTrim": one, "hatAccent": two, "guardColor": chin, "helmetPrint": pattern, "guard": "vents", "peak": "race", "visor": "none", "lens": "amber", "topper": "none", "peakLength": 0, "peakAngle": 0, "peakWidth": 0, **more})
DESIGNS = {
    "splinter": _look("Splinter", "race", "#15171b", "#2456e0", "#f4f4f4", "#2456e0", "shards", eyewear="goggles"),
    "stealth": _look("Stealth", "aero", "#24272b", "#24272b", "#24272b", "#1a1c1f", "plain", peak="sharp", eyewear="goggles", lens="dark"),
    "ripped": _look("Ripped", "race", "#ddd6c8", "#4a3fc0", "#2a2470", "#ddd6c8", "claw", peak="vented", eyewear="none"),
    "factory": _look("Factory", "aero", "#f2f4f6", "#b01844", "#22252a", "#f2f4f6", "block", eyewear="goggles"),
    "volt": _look("Volt", "race", "#1b1d20", "#f4f4f4", "#b8f020", "#1b1d20", "sweep", eyewear="goggles"),
    "inferno": _look("Inferno", "aero", "#17181a", "#e03010", "#f8c020", "#e03010", "flames", peak="point", eyewear="goggles", lens="fire"),
    "storm": _look("Storm", "race", "#10243c", "#f8d020", "#f4f4f4", "#f8d020", "bolt", peak="scoop", eyewear="goggles", lens="blue"),
    "predator": _look("Predator", "aero", "#3c4a34", "#20281c", "#d8dccc", "#20281c", "blades", guard="teeth", peak="sharp", eyewear="goggles", lens="green"),
}
MOST_STICKERS = 8
PICTURE = 64                                                # a sticker of your own: so many points across and down
TEXT = 8                                                    # letters
SIZES = (.012, .075)                                        # half a sticker's height, in metres

_MID = .640                                                 # the helmet is widest here
_LOW = .470
_END = math.pi / 2 + (_MID - _LOW) / .11                    # how far down the shell is counted: over the dome, then straight down


# ---- the shell's shape -----------------------------------------------------------------------------------------------
class Shell:
    """a: how far round, from -.5 to .5, 0 the front, negative the character's right; v: 0 the crown, 1 the lower edge."""
    def __init__(self, h, spec):
        self.h, self.kind, self.guard = h, spec["hat"], spec["guard"]
        eyes = [r for r in h.rows if .55 < r[0] < .70]
        self.wide, self.fore, self.back = max(r[1] for r in eyes) + .031, max(r[2] for r in eyes) + .028, -min(r[3] for r in eyes) + .042
        self.top = h.top + .036
        self.full, self.cross = self.kind in FULL, self.kind in CROSS
        self.half = {"road": .168}.get(self.kind, .172)
        self.edges = Curve(((0, .501), (.045, .494), (.10, .484), (.15, .484), (.205, .504), (.27, .527), (.34, .541), (.42, .540), (.50, .533)) if self.cross else ((0, .494), (.10, .497), (.25, .508), (.40, .520), (.50, .518)))
        if self.full:
            # the chin bar seen from below: (how far round, out to the side, forward), before the head's own width
            reach = {"race": .074, "aero": .080, "trail": .066, "road": .046}[self.kind] + (.024 if self.guard == "beak" else 0)
            w, f, blunt = self.wide, self.fore, {"road": 1.15, "aero": .72}.get(self.kind, 1) * (.75 if self.guard == "beak" else 1)
            self.bar = Curve(((0, 0, f + reach), (.030, .024 * blunt, f + reach - .003), (.075, .050 * blunt + .006, f + reach * .62), (.135, w * .80, f * .52 + reach * .34), (.195, w * .965, f * .32), (.25, w, 0)))
            self.prow = Curve(((.470, .30), (.490, .50), (.510, .72), (.535, .94), (.556, 1), (.575, .97), (.61, .75)) if self.cross else ((.470, .70), (.490, .88), (.520, .99), (.545, 1), (.575, .93), (.61, .75)))
        self.brow = .030 if self.cross else 0               # the forehead stands out over the face, nearly as far as the chin bar

    @staticmethod
    def down(y, top):
        """How far down the shell a height is, 0 to 1."""
        t = math.acos(max(-1, min(1, (y - _MID) / (top - _MID)))) if y > _MID else math.pi / 2 + (_MID - y) / .11
        return t / _END

    def height(self, v):
        t = v * _END
        return _MID + (self.top - _MID) * math.cos(t) if t < math.pi / 2 else _MID - (t - math.pi / 2) * .11

    def at(self, a, v, out=0.0):
        t, y = v * _END, self.height(v)
        fall = max(0, _MID - y) / .14
        k = min(abs(a), 1 - abs(a))
        behind = _ease((k - .27) / .16)
        # round over the ears, then in under them; the nape goes in and comes out again as a tail
        r = math.sin(t) ** .94 if t < math.pi / 2 else 1 - (.13 - .02 * behind) * fall ** 1.6
        if self.full and behind:
            r += behind * (.10 if self.cross else .03) * _ease((.578 - y) / .040)
        s, c = -math.sin(2 * math.pi * a), math.cos(2 * math.pi * a)
        x, z = rm._pow(s, 2.2), rm._pow(c, 2.2)
        grow = out * min(1, r * 3)
        x, z = x * (self.wide * r + grow), z * ((self.fore if c > 0 else self.back) * r + grow) + (0 if t > 1.5 else -.004 * math.cos(t))
        if self.cross and c > 0:                            # the forehead, from the crown forward to over the eyes
            z += self.brow * c ** 1.4 * _ease((.785 - y) / .085) * _ease((y - .625) / .035)
        if self.full and k < .25 and y < .650:              # into the chin bar
            w = _ease((.650 - y) / .068)
            bx, bz = self.bar(k)
            lean = self.prow(y)[0]
            bz = min(bz, self.fore) * r + max(0, bz - self.fore) * lean
            wide = math.hypot(s * .8, c) or 1
            bx, bz = bx * _mix(r, 1, .3) + out * abs(s) * .8 / wide, bz + out * c / wide
            x, z = _mix(x, math.copysign(bx, s), w), _mix(z, bz, w)
        return self.h.grown((x, y + out * max(0, math.cos(t)), z))

    def on(self, a, y, out=0.0):
        return self.at(a, self.down(y, self.top), out)

    def over(self, x, turn):
        """(a, v) at a distance from the middle, on the way from the brow (turn 0) over the crown to the back (half a turn) and down it."""
        x = x / self.wide
        q = math.sqrt(max(0, 1 - x * x))
        if turn > math.pi:
            return .5 + math.copysign(math.asin(min(1, abs(x) ** 1.1)), x) / (2 * math.pi), (math.pi / 2 + turn - math.pi) / _END
        t, z = math.acos(math.sin(turn) * q), math.cos(turn) * q
        e = lambda v: math.copysign(abs(v) ** 1.1, v)
        return -math.atan2(e(x), e(z)) / (2 * math.pi), t / _END

    def edge(self, a):
        """The height of the lower edge."""
        k = abs(a)
        if self.full:
            return self.edges(k)[0]
        if self.kind == "half":
            return .672 - .022 * _ease((k - .12) / .12)
        return _mix(.690, .555, _ease((k - .125) / .080)) + .006 * _ease((k - .35) / .1)

    def window(self, a):
        """(upper, lower) edge of the eye opening: its sides run down and forward to the chin bar."""
        k = min(1, abs(a) / self.half)
        if not self.cross:
            return .672 - .006 * k ** 2 - .022 * k ** 9, .578 + .006 * k ** 2 + .026 * k ** 7
        return .692 - .004 * k ** 2 - .034 * k ** 8, .569 - .006 * _bump(k, .5, .28) + .050 * k ** 5


def _face(m, rows, uv, sh, bone=4, two=False):
    """A piece of the shell, looking outwards."""
    i, j = len(rows) // 2, len(rows[0]) // 2
    a, b, c = rows[i][j - 1], rows[i][j], rows[i - 1][j - 1]
    n, first = _cross(_sub(b, a), _sub(a, c)), len(m.t)
    m.grid(rows, uv, bone, flip=_dot(n, _sub(a, sh.h.grown((0, .62, MIDDLE)))) < 0)
    if two:
        m.both_sides(first)


def _raised(m, sh, points, out, uv, both=True):
    """A plate standing out of the shell with crisp edges, painted as the shell is where it lies. points: (a, upper, lower edge)."""
    line = [points[0]]
    for p, q in zip(points, points[1:]):
        n = max(1, round(abs(q[0] - p[0]) / (.028 / max(.5, m.detail))))
        line += [tuple(_mix(x, y, i / n) for x, y in zip(p, q)) for i in range(1, n + 1)]
    last, vs = len(line) - 1, (0, .16, .5, .84, 1)
    for s in (1, -1) if both else (1,):
        def spot(i, f):
            a, hi, lo = line[i]
            rim = min(.0045, (hi - lo) * .3)
            y = hi if f == 0 else lo if f == 1 else hi - rim if f == .16 else lo + rim if f == .84 else (hi + lo) / 2
            return s * a, y, -.0008 if f in (0, 1) or i in (0, last) else out
        for rows in ((0, .16), (.16, .5, .84), (.84, 1)):
            spots = [[spot(i, f) for i in range(last + 1)] for f in rows]
            place = lambda x, y, spots=spots: uv(spots[round(y * (len(spots) - 1))][round(x * last)][0] + .5, sh.down(spots[round(y * (len(spots) - 1))][round(x * last)][1], sh.top))
            _face(m, [[sh.on(*q) for q in row] for row in spots], place, sh)


def _vent(m, sh, corners, out=.0010, uv=None, rim=None):
    """A hole with straight sides, a net in it: corners (a, y), upper two and then lower two, each from the front backwards."""
    a, b, c, d = corners
    rows = [[sh.on(*[_mix(_mix(p, q, i / 3), _mix(r, t, i / 3), f) for p, q, r, t in zip(a, b, c, d)], out) for i in range(4)] for f in (0, 1)]
    _face(m, rows, uv or m.swatch("#1b1d21", "cloth"), sh)
    ring = rows[0] + rows[1][::-1]
    m.tube(ring + [ring[0]], .0016 * sh.h.size, rim or m.swatch("#1c1d20", "smooth"), 4, 4, solid=False, more=1)


def draw_helmet(m, h, spec):
    sh = Shell(h, spec)
    m.shell = sh
    trim, dark, black, steel = m.swatch(spec["guardColor"], "smooth"), m.swatch("#1c1d20", "smooth"), m.swatch("#101113", "cloth"), m.swatch("#c4c8cc", "metal")
    area, around, k = m.area(m.shell_area()), m.fine(56, 28) // 4 * 4, h.size
    cols = [j / around - .5 for j in range(around + 1)]
    if sh.full:                                             # columns right at the window's sides
        cols = sorted([a for a in cols if abs(abs(a) - sh.half) > .4 / around] + [-sh.half, sh.half])
    place = lambda vs, cs: lambda x, y: area(cs[round(x * (len(cs) - 1))] + .5, vs[round(y * (len(vs) - 1))][round(x * (len(cs) - 1))])

    def patch(cs, top, bottom, rows):
        vs = [[_mix(top(a), bottom(a), i / rows) for a in cs] for i in range(rows + 1)]
        _face(m, [[sh.at(a, v) for a, v in zip(cs, line)] for line in vs], place(vs, cs), sh)
    down, first = lambda y: sh.down(y, sh.top), len(m.p)
    edge = lambda a: down(sh.edge(a))
    ends = None
    if sh.full:
        high, low = lambda a: down(sh.window(a)[0]), lambda a: down(sh.window(a)[1])
        patch(cols, lambda a: .012, high, m.fine(13, 6))
        for side in ([a for a in cols if a <= -sh.half], [a for a in cols if a >= sh.half]):
            patch(side, high, low, 3)
        patch(cols, low, edge, m.fine(8, 5))
        ends = len(m.p)
        ring = [a for a in cols if -sh.half <= a <= sh.half]
        rim = [(a, high(a)) for a in ring] + [(sh.half, _mix(high(sh.half), low(sh.half), t)) for t in (.33, .67)] + [(a, low(a)) for a in reversed(ring)] + [(-sh.half, _mix(high(sh.half), low(sh.half), t)) for t in (.67, .33)]
        line = [sh.at(a, v, .0005) for a, v in rim]
        m.tube(line + [line[0]], .0032 * k, dark, 4, 6, solid=False, more=1)
        eye = h.grown((0, .615, .02))                       # the padding behind the opening, and the dark behind that
        pads = [_mix3(p, eye, .13) for p in line]
        m.grid([line, [_mix3(p, eye, .07) for p in line]], dark, 4, closed=True, flip=_dot(_cross(_sub(line[1], line[0]), _sub(pads[0], line[0])), _sub(h.grown((0, .62, .10)), line[0])) < 0)
        m.tube(pads + [pads[0]], .0095 * k, m.swatch("#6a6f76", "rib"), 4, 7, solid=False, more=1)
        inner = [_mix3(p, eye, .24) for p in line]
        m.grid([pads, inner], black, 4, closed=True, flip=_dot(_cross(_sub(pads[1], pads[0]), _sub(inner[0], pads[0])), _sub(h.grown((0, .62, .10)), pads[0])) < 0)
    else:
        patch(cols, lambda a: .012, edge, m.fine(17, 8))
    total, key = {}, lambda p: tuple(round(v, 4) for v in p)     # one smooth surface, though made in pieces
    for i in range(first, ends or len(m.p)):
        total[key(m.p[i])] = _add(total.get(key(m.p[i]), (0, 0, 0)), m.n[i])
    for i in range(first, ends or len(m.p)):
        m.n[i] = _unit(total[key(m.p[i])])
    line = [sh.at(a, edge(a), .0005) for a in cols[:-1]]
    m.tube(line + [line[0]], .0044 * k, dark, 4, 6, solid=False, more=1)
    inner = [tuple(q + (c - q) * f for q, c, f in zip(p, h.grown((0, p[1], .006)), (.22, 0, .22))) for p in line]
    m.grid([line, inner, [_add(p, (0, .030 * k, 0)) for p in inner]], black, 4, closed=True, flip=_cross(_sub(line[1], line[0]), _sub(inner[0], line[0]))[1] > 0)
    c = sh.at(0, 0)                                         # the crown
    m.grid([[c] * len(cols), [sh.at(a, .012) for a in cols]], lambda x, y: area(cols[round(x * (len(cols) - 1))] + .5, .012 * y), 4, flip=_cross(_sub(sh.at(.1, .012), c), _sub(sh.at(0, .012), c))[1] > 0)
    if not sh.full:                                         # the strap under the chin
        for s in (1, -1):
            y = sh.edge(.23) + .012
            m.tube([sh.on(-s * .23, y, -.012), h.at(.5 - s * .215, .560, .009), h.at(.5 - s * .12, .497, .008), h.at(.5, .484, .008)], .0056 * k, black, 4, 5, squash=.5)
            m.tube([sh.on(-s * .29, y, -.012), h.at(.5 - s * .235, .575, .009), h.at(.5 - s * .20, .548, .009)], .0048 * k, black, 4, 5, squash=.5)
            m.ball(sh.on(-s * .235, sh.edge(.23) + .022, .001), (.0035 * k, .008 * k, .008 * k), steel, 4, 8, 4)
    _form(m, sh, area, dark)
    _peak(m, sh, spec, trim, dark, steel)
    _guard(m, sh, spec, trim, dark, black, steel)
    if spec["visor"] != "none":
        _visor(m, sh, spec, steel)
    if spec["eyewear"] == "goggles" and spec["visor"] == "none":        # their strap goes round the outside
        n = m.fine(26, 14)
        spans = [[_mix(s * (sh.half - .012), s * .5, i / n) for i in range(n + 1)] for s in (1, -1)] if sh.full else [[.5 + _mix(-.28, .28, i / n) for i in range(n + 1)]]
        for run in spans:
            rise = lambda a: .046 * _ease((min(abs(a), 1 - abs(a)) - .20) / .10) if sh.kind == "half" else 0     # up onto the short helmet
            _face(m, [[sh.on(a, y + rise(a), o + (.0035 if sh.full else 0)) for a in run] for y, o in ((.647, -.006), (.645, .0035), (.621, .0035), (.619, -.006))], m.swatch("#17181a", "cloth"), sh)
    _topper(m, sh, spec, trim, dark, steel)


def _form(m, sh, uv, dark):
    """What gives the shell its shape: plates with crisp edges, a spine, and air holes."""
    # the spine, from the brow over the crown to the tail
    if sh.kind != "half":
        half = {"aero": .026, "road": .040, "open": .036}.get(sh.kind, .033)
        turns = [_mix(.46 if sh.cross else .62, math.pi + (.35 if sh.full else .1), i / m.fine(20, 12)) for i in range(m.fine(20, 12) + 1)]
        wide = lambda i: half * (1 - .35 * i / (len(turns) - 1))
        for side in (1, -1):                                # each half by itself: the picture's ends meet at the back
            for pair in ((0, .5, 1), (1, 1.2)):
                spots = []
                for f in pair:
                    row = []
                    for i, t in enumerate(turns):
                        a, v = sh.over(-side * f * wide(i), t)
                        a = a - side if a * side > .5 else a
                        row.append((side * abs(a if abs(a) <= .5 else 1 - abs(a)), v, .0036 if f <= 1 and 0 < i < len(turns) - 1 else -.0008))
                    spots.append(row)
                place = lambda x, y, spots=spots: (lambda q: uv(q[0] + .5, q[1]))(spots[round(y * (len(spots) - 1))][round(x * (len(turns) - 1))])
                _face(m, [[sh.at(*q) for q in row] for row in spots], place, sh)
    if sh.cross:
        # the brow: a layer of its own over the opening, running back over the screws
        _raised(m, sh, [(a, _mix(.752, .716, (abs(a) / .185) ** 1.6), _mix(.707, .688, (abs(a) / .185) ** 2)) for a in [.185 * (i / 8 - 1) for i in range(17)]], .0060, uv, both=False)
        for s in (1, -1):
            _vent(m, sh, ((s * .022, .742), (s * .070, .736), (s * .026, .727), (s * .064, .722)), .0068)      # air in under the peak
        if sh.kind == "aero":
            _raised(m, sh, ((.215, .690, .682), (.30, .716, .662), (.40, .690, .640), (.475, .640, .628)), .0070, uv)
            _raised(m, sh, ((.205, .612, .604), (.265, .640, .590), (.36, .618, .588), (.455, .590, .582)), .0075, uv)
            _raised(m, sh, ((.060, .553, .512), (.13, .560, .522), (.185, .583, .530), (.24, .578, .548), (.29, .562, .555)), .0065, uv)
        else:
            _raised(m, sh, ((.195, .688, .676), (.27, .708, .662), (.38, .684, .640), (.470, .640, .626)), .0060, uv)
            _raised(m, sh, ((.062, .551, .512), (.13, .558, .520), (.19, .588, .528), (.26, .596, .546), (.35, .575, .560)), .0060, uv)
        for s in (1, -1):
            _vent(m, sh, ((s * .395, .672), (s * .445, .652), (s * .390, .660), (s * .438, .641)), .0066)       # out at the back
            _vent(m, sh, ((s * .215, .574), (s * .262, .582), (s * .222, .560), (s * .258, .568)) if sh.kind != "aero" else ((s * .275, .626), (s * .345, .614), (s * .275, .612), (s * .335, .602)), .0072 if sh.kind != "aero" else .0085)
            m.ball(sh.on(s * .205, .604, .0010), (.0050 * sh.h.size,) * 3, dark, 4, 7, 4)
    elif sh.kind == "road":
        _raised(m, sh, ((.075, .557, .518), (.15, .564, .522), (.22, .585, .532), (.34, .565, .548)), .0045, uv)
        for s in (1, -1):
            _vent(m, sh, ((s * .055, .738), (s * .085, .730), (s * .055, .728), (s * .080, .721)))
            _vent(m, sh, ((s * .425, .706), (s * .465, .702), (s * .425, .692), (s * .460, .689)))
    else:
        for s in (1, -1):
            _vent(m, sh, ((s * .060, .738), (s * .100, .730), (s * .062, .728), (s * .096, .721)))
            _vent(m, sh, ((s * .400, .724), (s * .450, .720), (s * .404, .710), (s * .446, .707)))


def _peak(m, sh, spec, uv, dark, steel):
    """The peak: flat planes that meet in straight folds, high in the middle; its wings run back to screws at the sides."""
    style, k = spec["peak"], sh.h.size
    if style == "none":
        return
    # how far ahead of the brow, how high its tip, half the tip's width, how far back the wings go; the tip's outline: (across, how far forward)
    square, blunt = ((0, 0), (.62, -.002), (1, -.022)), ((0, 0), (.45, -.003), (1, -.030))
    ahead, lift, tip, wing, front = {
        "race": (.098, .000, .046, .195, blunt), "vented": (.104, .004, .054, .200, blunt), "scoop": (.100, .006, .056, .195, ((0, -.016), (.30, -.012), (.42, .000), (.70, -.004), (1, -.028))),
        "sharp": (.100, .004, .066, .200, ((0, 0), (.42, -.004), (.70, -.004), (.78, -.024), (1, -.030))), "point": (.116, -.006, .040, .190, ((0, 0), (.30, -.012), (1, -.050))),
        "wide": (.092, -.004, .078, .190, square), "long": (.134, .000, .050, .190, blunt), "short": (.056, -.002, .064, .180, square), "flip": (.086, .046, .056, .195, blunt)}[style]
    ahead, lift, tip = ahead * (1 + .5 * spec["peakLength"]), lift + .045 * spec["peakAngle"], tip * (1 + .5 * spec["peakWidth"])
    low, top = (.698, .764) if sh.full else (.706, .756)
    if sh.kind == "half":
        low, top = .712, .764
    paint, under = m.swatch(spec["hatTrim"], "smooth"), m.swatch(shade(rgb(spec["guardColor"]), .45), "smooth")
    tall = {"sharp": .010, "scoop": .019, "wide": .010}.get(style, .013)
    height, outline = Curve(((0, tall), (.30, tall * .92), (.42, .0030), (.72, .0010), (1, -.0100))), front
    base = sh.fore + (sh.brow if sh.full else 0)

    def spot(s, t, down=0.0):
        """s: -1 to 1 across, positive the character's left; t: 0 on the shell, 1 at the tip."""
        f = abs(s)
        start = sh.on(s * wing, _mix(top, low, f ** 1.3), .007)
        for (f0, z0), (f1, z1) in zip(outline, outline[1:]):
            if f <= f1:
                far = _mix(z0, z1, (f - f0) / (f1 - f0))
                break
        g = sh.h.grown((-s * tip, .738 + lift - .010 * f, base + ahead + far))
        x, y, z = (_mix(p, q, t) for p, q in zip(start, g))
        kink = min(t / .34, (1 - t) / .66)                  # two straight runs: out from the screw, then in to the tip
        thick = (_mix(1, .55, t) if height(f)[0] > 0 else 1) * min(1, .35 + t * 3)
        return x - s * k * .012 * kink * f, y + k * (height(f)[0] * thick + (.006 * kink if style != "flip" else 0) - down), z
    folds = {.34} | ({.30, .62} if style == "vented" else {.42, .70} if style == "scoop" else set())
    ts = sorted({0, .10, .20, .34, .50, .66, .82, 1} | folds)

    def strip(s0, s1, colour, t0=0.0, t1=1.0, down=0.0, below=False):
        line = [t0] + [t for t in ts if t0 < t < t1] + [t1]
        rows = [[spot(s, t, down) for t in line] for s in (s0, s1)]
        i = max(0, len(line) // 2 - 1)
        a, b, c = rows[0][i], rows[0][i + 1], rows[1][i]
        m.grid(rows, colour, 4, flip=(_cross(_sub(b, a), _sub(a, c))[1] > 0) != below)
    # which part is painted how: (from, to across, colour), and what is cut out: (across, across, along, along)
    holes = {"vented": ((.50, .86, .30, .66),), "scoop": ((.52, .80, .42, .70),), "race": ((.54, .72, .22, .50),), "long": ((.54, .72, .20, .50),), "sharp": ((.50, .72, .34, .50),)}.get(style, ())
    cap = {"race": .80, "point": .72, "long": .82}.get(style, 1)                # the tip in the graphics' colour
    fold = {"scoop": uv, "vented": uv, "sharp": uv, "race": uv}.get(style, paint)
    for s in (1, -1):
        for f0, f1, colour in ((0, .30, uv), (.30, .42, fold), (.42, .72, uv), (.72, 1, uv)):
            spans = [(0, 1)]
            for h0, h1, t0, t1 in holes:
                if h0 < f1 and h1 > f0:                     # beside the hole, before it and behind it
                    spans = [(0, t0), (t1, 1)]
                    for a, b in ((f0, max(f0, h0)), (min(f1, h1), f1)):
                        if b - a > .001:
                            strip(s * a, s * b, colour, t0, t1)
                            strip(s * a, s * b, under, t0, t1, .0050, True)
            for t0, t1 in spans:
                for a, b, c in ((t0, min(t1, cap), colour), (max(t0, cap), t1, paint)):
                    if b - a > .001:
                        strip(s * f0, s * f1, c, a, b)
                strip(s * f0, s * f1, under, t0, t1, .0050, True)
        for h0, h1, t0, t1 in holes:                        # the walls of a hole
            walls = lambda down: [spot(s * f, t, down) for f, t in ((h0, t0), (h0, (t0 + t1) / 2), (h0, t1), ((h0 + h1) / 2, t1), (h1, t1), (h1, (t0 + t1) / 2), (h1, t0), ((h0 + h1) / 2, t0))]
            loop = walls(.0025)
            m.tube(loop + [loop[0]], .0030 * k, uv, 4, 4, solid=False, more=1)
    if style == "scoop":                                    # the dark mouth of the duct in the middle
        rows = [[spot(-.29 + .58 * j / 4, 1, d) for j in range(5)] for d in (.0010, .0045)]
        m.grid([[_add(p, (0, 0, .0006)) for p in row] for row in rows], dark, 4, flip=_cross(_sub(rows[0][1], rows[0][0]), _sub(rows[0][0], rows[1][0]))[2] < 0)
    # its edge all round: out along one wing, across the tip and back
    rim = [spot(-1, t, .0025) for t in ts] + [spot(s, 1, .0025) for s in sorted({q * f for f, _ in outline[:-1] for q in (1, -1)})] + [spot(1, t, .0025) for t in reversed(ts)]
    m.tube(rim, .0028 * k, uv, 4, 4, more=1)
    m.tube([spot(-1 + j / 8, 0, .0040) for j in range(17)], .0030 * k, under, 4, 4, more=1)
    for s in (1, -1):                                       # the screws at the ends of the wings
        c = sh.on(s * (wing + .006), low - .002, .006)
        out = _unit(_sub(sh.on(s * wing, low, .02), sh.on(s * wing, low)))
        m.tube([_add(c, out, -.010 * k), _add(c, out, .002 * k), _add(c, out, .004 * k)], [.0125 * k, .0125 * k, .0100 * k], uv, 4, 8, more=1)
        m.ball(_add(c, out, .004 * k), .0062 * k, steel, 4, 7, 4)


def _guard(m, sh, spec, uv, dark, black, steel):
    style, k = spec["guard"], sh.h.size
    if style == "bars":                                     # a cage of tubes round the front
        levels = (.644, .614, .584) if sh.full else (.622, .585, .548, .515)
        reach = sh.half + .030 if sh.full else .215
        out = lambda a: (.018 if sh.full else .012) + (.020 if sh.full else .034) * math.cos(math.pi / 2 * a / reach)
        for y in levels:
            m.tube([sh.on(reach * (j / 8 - 1), y, out(reach * (j / 8 - 1)) if 0 < j < 16 else 0) for j in range(17)], .0046 * k, uv, 4, 6, more=1)
        for a in (-.62, -.21, .21, .62):
            m.tube([sh.on(a * reach, y, out(a * reach)) for y in (levels[0] + .003, *levels[1:-1], levels[-1] - .003)], .0042 * k, uv, 4, 6, more=1)
        for s in (1, -1):
            m.tube([sh.on(s * reach, y, .001) for y in (levels[0] + .008, levels[-1] - .008)], .0072 * k, dark, 4, 6, squash=.6, up=(1, 0, 0))
        return
    if sh.full:
        return _mouth(m, sh, style, uv, dark, steel)
    if style == "none":
        return
    # a helmet without a chin bar gets a bar of its own
    reach, y1, y0 = .215, .572, .512
    ahead = (lambda a: {"beak": .050}.get(style, .022) * max(0, math.cos(2 * math.pi * a)) ** (3 if style == "beak" else 1.2))
    cols = [reach * (j / 14 - 1) for j in range(29)]
    tall = lambda a: 1 - .45 * abs(a / reach) ** 2.4
    plate = []
    for f, o in ((1.0, -.002), (.96, .0045), (.55, .0085), (0, .0100), (-.55, .0085), (-.96, .0045), (-1.0, -.002)):
        plate.append([sh.on(a, (y1 + y0) / 2 + f * (y1 - y0) / 2 * tall(a), (o if abs(a) < reach else -.002) + ahead(a)) for a in cols])
    _face(m, plate, uv, sh, two=True)
    front = lambda a, y, o=0.0: sh.on(a, y, .0095 + ahead(a) + o)
    middle = (y1 + y0) / 2
    for s in (1, -1):
        m.ball(sh.on(s * (reach - .008), middle + .004, .004), .0100 * k, steel, 4, 8, 5)
    if style == "teeth":
        _face(m, [[front(.118 * (j / 10 - 1), middle + f * .021 * (1 - .5 * abs(j / 10 - 1) ** 2) + .012 * abs(j / 10 - 1) ** 2, .0012) for j in range(21)] for f in (1, 0, -1)], m.swatch("#3a0c10", "smooth"), sh)
        white = m.swatch("#f4f0e4", "smooth")
        for j in range(9):
            a = .098 * (j / 4 - 1)
            up, part = .012 * abs(j / 4 - 1) ** 2, 1 - .4 * abs(j / 4 - 1) ** 2
            for d in (1, -1):
                m.tube([front(a, middle + up + d * .022 * part, .001), front(a, middle + up + d * .010 * part, .003), front(a, middle + up - d * .002, .002)], [.0085 * k * part, .0065 * k * part, .0008], white, 4, 6, squash=.55, up=(0, 0, 1), more=1)
        return
    for i in range(4):                                      # the grill in the middle
        y = middle + .014 - i * .0095
        m.tube([front(d, y) for d in (-.026 + .003 * i, 0, .026 - .003 * i)], .0026 * k, dark, 4, 5, more=1)
    for s in (1, -1):                                       # and slots at its sides
        for i in range(3):
            a = s * (.056 + .024 * i)
            m.tube([front(a, middle + .015 * tall(a), -.001), front(a + s * .008, middle - .015 * tall(a), -.001)], .0040 * k, dark, 4, 5, squash=.6)


def _mouth(m, sh, style, uv, dark, steel):
    """The front of a long chin bar: a frame with straight sides round a net, and slots along the jaw."""
    k = sh.h.size
    outline = {"beak": ((-.034, .560), (.034, .560), (.048, .538), (.030, .503), (-.030, .503), (-.048, .538)),
               "none": ((-.030, .549), (.030, .549), (.036, .538), (.026, .522), (-.026, .522), (-.036, .538))}.get(style, ((-.047, .559), (.047, .559), (.062, .535), (.040, .498), (-.040, .498), (-.062, .535)))
    middle = sum(y for _, y in outline) / 6
    corners = []
    for p, q in zip(outline, outline[1:] + outline[:1]):    # its sides follow the bar's bend
        corners += [p, (_mix(p[0], q[0], .5), _mix(p[1], q[1], .5))]
    ring = lambda f, out: [sh.on(a * f, middle + (y - middle) * f, out) for a, y in corners]
    stand = {"none": .003, "beak": .009}.get(style, .010)
    if style != "teeth":
        levels = [ring(1, -.0015), ring(.93, stand), ring(.70, stand), ring(.62, .0008)]
        for a, b in zip(levels, levels[1:]):
            _face_closed(m, a, b, uv, sh)
        net = ring(.62, .0008)
        centre = sh.on(0, middle, .0030)
        _face_closed(m, net, [centre] * len(net), m.swatch("#1b1d21", "cloth"), sh)
        if style != "none":
            for i in range(3 if style == "vents" else 1):
                y, wide = middle + (.0125 - .0125 * i if style == "vents" else 0), .034 - .004 * i
                m.tube([sh.on(d, y, stand * .75) for d in (-wide, -wide / 2, 0, wide / 2, wide)], .0024 * k, uv, 4, 5, more=1)
            m.tube([sh.on(0, middle + d * .018, stand * .9) for d in (1, 0, -1)], .0040 * k, uv, 4, 5, more=1) if style == "vents" else None
            for s in (1, -1):
                for i in range(2):
                    a = .082 + .034 * i
                    _vent(m, sh, ((s * a, .545), (s * (a + .022), .546), (s * (a + .010), .526), (s * (a + .032), .528)), .0070)
        return
    _face(m, [[sh.on(.150 * (j / 12 - 1), .531 + f * .023 * (1 - .55 * abs(j / 12 - 1) ** 2) + .014 * abs(j / 12 - 1) ** 2, .0078) for j in range(25)] for f in (1, 0, -1)], m.swatch("#3a0c10", "smooth"), sh)
    white = m.swatch("#f4f0e4", "smooth")
    for j in range(11):
        w = abs(j / 5 - 1)
        a, up, part = .130 * (j / 5 - 1), .531 + .014 * w ** 2, 1 - .45 * w ** 2
        for d in (1, -1):
            m.tube([sh.on(a, up + d * .024 * part, .0070), sh.on(a, up + d * .011 * part, .0100), sh.on(a, up - d * .003, .0088)], [.0092 * k * part, .0070 * k * part, .0008], white, 4, 6, squash=.55, up=(0, 0, 1), more=1)


def _face_closed(m, a, b, uv, sh):
    """The ring between two rings of points round the mouth, each side with a face of its own; the rings run as the clock does, seen from the front."""
    m.grid([a, b], uv, 4, flat=True, closed=True, flip=False)


def _visor(m, sh, spec, steel):
    uv = m.swatch({"dark": "#1a1d22", "silver": "#a8b4c0", "gold": "#d8a028", "blue": "#2a70d0", "fire": "#d8481c"}[spec["visor"]], "glass")
    k = sh.h.size
    if sh.full:
        half, y1, y0 = sh.half + .016, sh.window(0)[0] + .013, sh.window(0)[1] - .011
    else:                                                   # a shield hanging in front of the face
        half, y1, y0 = .215, .700, .560
    cols = [half * (j / 12 - 1) for j in range(25)]
    out = lambda a, f: (.0095 if abs(a) < half and abs(f) < 1 else .001) + (.008 * math.cos(math.pi / 2 * a / half) if not sh.full else 0)
    rows = []
    for i in range(7):
        f = 1 - i / 3
        rows.append([sh.on(a, (y1 + y0) / 2 + f * (y1 - y0) / 2 * (1 - .22 * abs(a / half) ** 4), out(a, f)) for a in cols])
    if sh.full:                                             # one sweep from the brow to the chin bar, not in and out with the shell
        for j, a in enumerate(cols):
            p, q, w = rows[1][j], rows[5][j], math.cos(math.pi / 2 * a / half) ** .5 if abs(a) < half else 0
            for i in (2, 3, 4):
                t = (i - 1) / 4
                bow = _add(_mix3(p, q, t), _unit(_sub(rows[3][j], sh.h.grown((0, .62, 0)))), .004 * k * math.sin(math.pi * t) * w)
                rows[i][j] = _mix3(rows[i][j], bow, w)
    _face(m, rows, uv, sh, two=not sh.full)
    for s in (1, -1):
        c = sh.on(s * (half + .006), (y1 + y0) / 2 + .006, .002)
        m.ball(c, (.007 * k, .016 * k, .016 * k), m.swatch(spec["guardColor"], "smooth"), 4, 10, 6)
        m.ball(_add(c, (-s * .006 * k, 0, 0)), (.003 * k, .006 * k, .006 * k), steel, 4, 7, 4)


def _topper(m, sh, spec, uv, dark, steel):
    style, k = spec["topper"], sh.h.size
    if style == "none":
        return
    # along the middle, from the forehead over the top to the back: (a, v)
    path = [(0, v) for v in (.40, .30, .20, .10)] + [(0, 0)] + [(.5, v) for v in (.10, .20, .30, .40, .50)]
    if style == "mohawk":                                   # bristles
        steps = 34
        for i in range(steps):
            t = i / (steps - 1) * (len(path) - 1)
            a, b = path[int(t)], path[min(int(t) + 1, len(path) - 1)]
            p = _mix3(sh.at(*a), sh.at(*b), t - int(t))
            q = _mix3(sh.at(*a, .05), sh.at(*b, .05), t - int(t))
            way, tall = _unit(_sub(q, p)), (.050 + .022 * math.sin(math.pi * i / (steps - 1)) + .004 * (i % 2)) * k
            m.tube([p, _add(p, way, tall * .6), _add(p, way, tall)], [.0100 * k, .0085 * k, .0045 * k], uv, 4, 6, squash=1.5, up=(1, 0, 0), more=1)
    elif style == "spikes":
        for a, v in ((0, .30), (0, .12), (.5, .08), (.5, .26), (.5, .44)):
            p, q = sh.at(a, v), sh.at(a, v, .06 * k)
            m.tube([_mix3(p, q, -.05), _mix3(p, q, .10), _mix3(p, q, 1)], [.017 * k, .015 * k, .0010], steel, 4, 10, more=1)
    elif style == "fin":
        base = [sh.at(0, .22), sh.at(0, .06), sh.at(.5, .12), sh.at(.5, .30), sh.at(.5, .42)]
        tip = _add(sh.at(.5, .30), (0, .085 * k, -.030 * k))
        rows = []
        for t, wide in ((0, .013), (.25, .0105), (.5, .008), (.75, .005), (1, .001)):
            line = [_mix3(p, _mix3(tip, _add(tip, (0, -.01 * i, -.004 * i)), 1), t) for i, p in enumerate(base)]
            rows.append([_add(p, (wide * k, 0, 0)) for p in line] + [_add(p, (-wide * k, 0, 0)) for p in reversed(line)])
        m.grid(rows, uv, 4, closed=True, solid=True)
    elif style == "camera":
        c = _add(sh.at(0, .10, .004), (0, .020 * k, 0))
        m.tube([sh.at(0, .10, -.002), _add(c, (0, -.010 * k, 0))], .010 * k, dark, 4, 8)
        m.box(c, (.050 * k, .036 * k, .028 * k), m.swatch("#2a2c30", "smooth"), 4)
        m.tube([_add(c, (.010 * k, .004 * k, .012 * k)), _add(c, (.010 * k, .004 * k, .020 * k))], .010 * k, dark, 4, 12, more=1)
        m.ball(_add(c, (.010 * k, .004 * k, .019 * k)), (.0075 * k, .0075 * k, .003 * k), m.swatch("#3a70c0", "glass"), 4, 9, 5)
        m.ball(_add(c, (-.014 * k, .009 * k, .014 * k)), .0026 * k, m.swatch("#e03030", "glow"), 4, 6, 4)


# ---- its picture -------------------------------------------------------------------------------------------------------
GRID = (128, 64)                                            # the shell is measured at this many places round and down


def _measure(sh):
    n, rows = GRID
    return [[sh.at(i / n - .5, j / rows) for i in range(n + 1)] for j in range(rows + 1)]


def _region(p, rect, values, colour, strength=1.0):
    """Paints where values (a number for each place of the grid) are above 0, with smooth edges."""
    n, rows = GRID
    x0, y0, w, h = ((rect[0] + 1) * rm.FINE, (rect[1] + 1) * rm.FINE, (rect[2] - 2) * rm.FINE, (rect[3] - 2) * rm.FINE)
    for y in range(int(h) + 2 * rm.FINE):                   # the piece's rim takes the colour next to it
        t = max(0, min(rows - 1e-6, (y - rm.FINE + .5) / h * rows))
        i = int(t)
        t -= i
        above, below = values[i], values[i + 1]
        line = [a + (b - a) * t for a, b in zip(above, below)]
        start = 0.0 if line[0] > 0 else None
        for j in range(n):
            a, b = line[j], line[j + 1]
            if (a > 0) != (b > 0):
                x = j + a / (a - b)
                if start is None:
                    start = x
                else:
                    p._row(x0 + start / n * w - (rm.FINE if start == 0 else 0), x0 + x / n * w, y0 - rm.FINE + y, colour, strength)
                    start = None
        if start is not None:
            p._row(x0 + start / n * w - (rm.FINE if start == 0 else 0), x0 + w + rm.FINE, y0 - rm.FINE + y, colour, strength)


def _inside(points):
    """How far inside a shape with straight sides (a, y) is, in metres on the side of the shell; the same on both sides."""
    pts = [(.75 * a, y) for a, y in points]
    sides = [(p, q, (q[0] - p[0]) ** 2 + (q[1] - p[1]) ** 2) for p, q in zip(pts, pts[1:] + pts[:1])]

    def value(x, y, z, a):
        u, near, inside = .75 * abs(a), 9.0, False
        for (px, py), (qx, qy), l in sides:
            dx, dy = qx - px, qy - py
            t = ((u - px) * dx + (y - py) * dy) / l
            t = 0 if t < 0 else 1 if t > 1 else t
            ex, ey = u - px - t * dx, y - py - t * dy
            near = min(near, ex * ex + ey * ey)
            if (py > y) != (qy > y) and u < px + (y - py) / dy * dx:
                inside = not inside
        near = math.sqrt(near)
        return near if inside else -near
    return value


def _along(points):
    """(how far along, how far beside) a line (a, y) on the side of the shell."""
    pts = [(.75 * a, y) for a, y in points]
    at = [0.0]
    for p, q in zip(pts, pts[1:]):
        at.append(at[-1] + math.dist(p, q))

    def value(y, a):
        u, best = .75 * abs(a), (9.0, 0, 0)
        for i, (p, q) in enumerate(zip(pts, pts[1:])):
            dx, dy, l = q[0] - p[0], q[1] - p[1], at[i + 1] - at[i]
            t = max(0, min(1, ((u - p[0]) * dx + (y - p[1]) * dy) / (l * l)))
            ex, ey = u - p[0] - t * dx, y - p[1] - t * dy
            far = math.hypot(ex, ey)
            if far < best[0]:
                best = far, math.copysign(far, ex * dy - ey * dx), (at[i] + t * l) / at[-1]
        return best[2], best[1]
    return value


def _pattern(style, sh):
    """[(value at (x, y, z, a), strength, tone)] for a pattern: above 0 is painted. tone 2: the second colour; others: the first, darker or lighter."""
    band = lambda v, half: half - abs(v)
    if style == "shards":                                   # long splinters flying back from the chin bar
        return [(_inside(q), 1, tone) for q, tone in (
            (((.00, .556), (.12, .556), (.20, .588), (.32, .664), (.50, .706), (.40, .640), (.47, .632), (.30, .560), (.20, .512), (.08, .492), (.00, .500)), 1),
            (((.175, .706), (.26, .744), (.42, .752), (.50, .738), (.36, .716), (.44, .706), (.27, .694)), 1),
            (((.07, .540), (.17, .548), (.255, .606), (.245, .572), (.36, .632), (.285, .564), (.335, .572), (.215, .518), (.12, .508)), 2),
            (((.19, .672), (.29, .684), (.46, .676), (.34, .666), (.38, .652)), 2),
            (((.23, .728), (.34, .736), (.46, .728), (.35, .724)), 2),
            (((.12, .528), (.20, .530), (.27, .560), (.20, .520)), 0),
            (((.30, .640), (.38, .668), (.44, .672), (.36, .640)), 0),
            (((.40, .600), (.50, .640), (.50, .600), (.42, .565)), 2),
            (((.41, .575), (.50, .605), (.50, .560), (.43, .550)), 1))]
    if style == "sweep":                                    # bands down behind the opening and out along the chin bar
        line = _along(((.44, .775), (.355, .720), (.315, .665), (.275, .610), (.205, .553), (.11, .523), (.00, .512)))

        def stripe(middle, half, start=0.0):
            def value(x, y, z, a):
                t, d = line(y, a)
                return min(half * (1 - .45 * t) - abs(d - middle * (1 - .4 * t)), (t - start) * .3 + .004)
            return value
        return [(stripe(.004, .026), 1, 2), (stripe(-.018, .0085), 1, 1), (stripe(.034, .0060, .15), 1, 1), (stripe(.008, .0050, .25), 1, .5),
                (_inside(((.17, .700), (.25, .728), (.33, .742), (.27, .712), (.20, .690))), 1, 1)]
    if style == "claw":                                     # torn bands round the side and over the brow
        rough = lambda x, y, z: .0032 * math.sin(190 * y + 60 * z) + .0026 * math.sin(310 * y - 170 * z) + .0018 * math.sin(520 * (y + z))
        out = []
        for path, half in (((((.33, .776), (.36, .715), (.345, .650), (.29, .585), (.20, .540), (.05, .512)), .021)), (((.20, .752), (.265, .712), (.275, .665), (.235, .632)), .014), (((.47, .74), (.485, .66), (.44, .585), (.36, .545)), .015)):
            line = _along(path)

            def value(x, y, z, a, line=line, half=half, grow=0.0):
                t, d = line(y, a)
                return half * (1 - abs(2 * t - .9) ** 3 * .95) - abs(d) + rough(x, y, z) + grow
            out += [(functools.partial(value, grow=.0040), 1, .30), (value, 1, 1), (functools.partial(value, grow=-.0095), 1, 2)]
        return out
    if style == "block":                                    # blocks of colour, one ending in dots
        def dots(x, y, z, a):
            u, w = .75 * abs(a) / .0125, (y - .5) / .0125
            row = math.floor(w)
            cx, cy = (u + .5 * (row % 2)) % 1 - .5, w % 1 - .5
            edge = (.75 * abs(a) - .235 + .55 * (y - .66)) / .10
            return (.62 * min(1, edge) - math.hypot(cx, cy)) * .0125 if y > .640 and 0 < edge else -.01
        return [(_inside(((-.05, .60), (.05, .568), (.168, .580), (.176, .640), (.215, .652), (.262, .585), (.230, .525), (.15, .470), (-.05, .465))), 1, 1), (dots, 1, 2),
                (_inside(((.405, .80), (.36, .690), (.52, .650), (.54, .80))), 1, 2), (_inside(((.262, .575), (.32, .600), (.50, .575), (.50, .560), (.33, .578), (.27, .555))), 1, 1)]
    if style == "blades":                                   # slanting blades, one behind the other
        out = []
        for i in range(5):
            a = .195 + .070 * i
            out.append((_inside(((a, .640 + .006 * i), (a + .075, .752), (a + .100, .752), (a + .052, .655), (a + .010, .535), (a - .022, .535))), 1, 1 if i % 2 == 0 else 2))
        return out + [(_inside(((.00, .550), (.13, .552), (.175, .566), (.155, .512), (.09, .496), (.00, .500))), 1, 1), (_inside(((.045, .534), (.14, .538), (.125, .518), (.05, .515))), 1, 2)]
    if style == "stripe":
        return [(lambda x, y, z, a: band(x, .030), 1, 1)]
    if style == "twin":
        return [(lambda x, y, z, a: band(abs(x) - .026, .011), 1, 1)]
    if style == "split":
        return [(lambda x, y, z, a: -x, 1, 1)]
    if style == "rings":
        return [(lambda x, y, z, a: math.sin((y - .50) * 96), 1, 1)]
    if style == "checks":
        def squares(x, y, z, a):
            u, v = math.sin(a * 2 * math.pi * 9), math.sin((sh.down(y, sh.top)) * _END * 9 * .92)
            return u * v
        return [(squares, 1, 1)]
    if style == "camo":
        noise = lambda k: lambda x, y, z, a: math.sin(41 * x + 7 * k + 2 * math.sin(38 * z)) + math.sin(47 * y + 5 * k + 2 * math.sin(33 * x)) + math.sin(39 * z + 3 * k + 2 * math.sin(44 * y)) - .75
        return [(noise(1), 1, .55), (noise(2.3), 1, 1), (noise(4.1), 1, .28)]
    if style == "wave":
        edge = lambda z: .612 + .034 * math.sin(26 * z + .6) - .10 * z
        return [(lambda x, y, z, a: edge(z) - y, 1, 1), (lambda x, y, z, a: .0055 - abs(edge(z) + .016 - y), 1, 2)]
    if style == "flames":                                   # from the face backwards
        def tongues(grow):
            def value(x, y, z, a):
                k = (y - .485 + .35 * max(0, .05 - z) ** 1.4 * math.sin(38 * z + 40 * y)) / .047
                tip = abs((k % 1) - .5) * 2                 # 0 in a tongue's middle; sharp there, round between two
                far = .085 + .055 * math.sin(2.4 * int(k) + 1)
                return min(z - .050 + (far + .035) * (1 - tip) ** 1.5 - .055 * grow, .4 * (z + .070))
            return value
        return [(tongues(.10), 1, .62), (tongues(.30), 1, 1), (tongues(.62), 1, 1.5)]
    if style == "bolt":
        zig = _inside(((.30, .765), (.43, .765), (.355, .680), (.425, .680), (.300, .598), (.350, .598), (.110, .498), (.235, .572), (.185, .572), (.290, .652), (.220, .652)))
        return [(lambda x, y, z, a: zig(x, y, z, a) + .0055, 1, 2), (zig, 1, 1)]
    return []


def paint_helmet(p, spec, sh, rect):
    main, trim = rgb(spec["hatColor"]), rgb(spec["hatTrim"])
    p.fill(rect, main, "smooth")
    places, n = _measure(sh), GRID[0]
    small = [[tuple(c + (v - c) / sh.h.size for v, c in zip(q, rm.NECK)) for q in row] for row in places]
    light = rm.blend(trim, (255, 224, 90), .55) if trim[0] > trim[2] else rm.blend(trim, (255, 255, 255), .5)
    second = rgb(spec["hatAccent"])
    for value, strength, tone in _pattern(spec["helmetPrint"], sh):
        colour = {0: main, 1: trim, 2: second, 1.5: light}.get(tone) or shade(trim, tone)
        _region(p, rect, [[value(*q, i / n - .5) for i, q in enumerate(row)] for row in small], colour, strength)
    for s in spec["stickers"]:
        for side in (1, -1) if s["both"] and min(abs(s["a"]), .5 - abs(s["a"])) * .8 > s["size"] else (1,):     # near the middle the two would overlap
            _stick(p, rect, places, s, side, sh.h.size)


def _stick(p, rect, places, s, side, size):
    """One sticker, laid flat on the shell round its place."""
    (n, rows), (wide, tall, data) = GRID, sticker(s["art"], s["text"], s["color"], s.get("data", ""))
    fi, fj = ((side * s["a"] + .5) % 1) * n, s["v"] * rows
    i, j = min(int(fi), n - 1), min(int(fj), rows - 1)
    at = lambda i, j, u, v: _mix3(_mix3(places[j][i], places[j][i + 1], u), _mix3(places[j + 1][i], places[j + 1][i + 1], u), v)
    c = at(i, j, fi - i, fj - j)
    n0 = _unit(_sub(c, (0, _mix(c[1], .60, .6), .0)))
    # the shell's own slope here, over a little way so that it is steady
    e = 2
    a, b = places[j][(i + e) % n], places[j][(i - e) % n]
    d, u = places[min(rows, j + e)][i], places[max(0, j - e)][i]
    slope = _cross(_sub(a, b), _sub(d, u))
    if _dot(slope, slope) > 1e-14:
        slope = _unit(slope)
        n0 = slope if _dot(slope, n0) > 0 else tuple(-q for q in slope)
    up = _sub((0, 1, -.35), tuple(q * _dot((0, 1, -.35), n0) for q in n0))
    up = _unit(up)
    right = _cross(n0, up)                                  # as it is seen: the character's right is on the left
    turn = math.radians(s["turn"]) * side
    right, up = tuple(r * math.cos(turn) + q * math.sin(turn) for r, q in zip(right, up)), tuple(q * math.cos(turn) - r * math.sin(turn) for r, q in zip(right, up))
    high = s["size"] * size * (.62 if s["art"] == "text" else 1)
    half = high * wide / tall
    reach = math.hypot(high, half)
    x0, y0, w, h = ((rect[0] + 1) * rm.FINE, (rect[1] + 1) * rm.FINE, (rect[2] - 2) * rm.FINE, (rect[3] - 2) * rm.FINE)
    cell = math.dist(places[rows // 2][0], places[rows // 2][1]) * 1.6
    planes, side_ = p.planes, rm.SIDE
    for j in range(rows):
        for i in range(n):
            q = places[j][i]
            if math.dist(q, c) > reach + cell or _dot(_sub(q, c), n0) < -reach * .9:
                continue
            q00, q10, q01, q11 = q, places[j][i + 1], places[j + 1][i], places[j + 1][i + 1]
            flat = [(_dot(_sub(v, c), right) / half, _dot(_sub(v, c), up) / high) for v in (q00, q10, q01, q11)]
            if min(v[0] for v in flat) > 1 or max(v[0] for v in flat) < -1 or min(v[1] for v in flat) > 1 or max(v[1] for v in flat) < -1:
                continue
            xa, xb, ya, yb = x0 + i * w / n, x0 + (i + 1) * w / n, y0 + j * h / rows, y0 + (j + 1) * h / rows
            for y in range(math.ceil(ya - .5), math.ceil(yb - .5)):
                v = (y + .5 - ya) / (yb - ya)
                lx, ly = _mix(flat[0][0], flat[2][0], v), _mix(flat[0][1], flat[2][1], v)
                rx, ry = _mix(flat[1][0], flat[3][0], v), _mix(flat[1][1], flat[3][1], v)
                for x in range(math.ceil(xa - .5), math.ceil(xb - .5)):
                    t = (x + .5 - xa) / (xb - xa)
                    u_, v_ = lx + (rx - lx) * t, ly + (ry - ly) * t
                    if not (-1 < u_ < 1 and -1 < v_ < 1):
                        continue
                    k = (int((1 - v_) / 2 * tall) * wide + int((u_ + 1) / 2 * wide)) * 4
                    alpha = data[k + 3]
                    if alpha:
                        spot = y * side_ + x
                        for plane, value in zip(planes, data[k:k + 3]):
                            was = plane[spot]
                            plane[spot] = was + (value - was) * alpha // 255


# ---- stickers -----------------------------------------------------------------------------------------------------------
def _star(points, r0, r1, turn=0.0):
    return [((r0 if i % 2 == 0 else r1) * math.sin(math.pi * i / points + turn), (r0 if i % 2 == 0 else r1) * math.cos(math.pi * i / points + turn)) for i in range(2 * points)]


def _heart():
    return [(.052 * 16 * math.sin(t) ** 3, .052 * (13 * math.cos(t) - 5 * math.cos(2 * t) - 2 * math.cos(3 * t) - math.cos(4 * t)) + .10) for t in [2 * math.pi * i / 40 for i in range(40)]]


# Each drawing: pieces painted one over the other; a piece is (colour, outline) or (colour, (x, y, half width, half height)).
# Colours: "c" the sticker's own, "d" a darker one, "l" a lighter one, "k" black, "w" white, or the colour itself.
_BLACK, _WHITE = "k", "w"
ART = {
    "star": ("Star", [("c", _star(5, .92, .40))]),
    "bolt": ("Lightning", [("c", [(.18, .92), (-.52, -.10), (-.06, -.10), (-.28, -.92), (.54, .18), (.06, .18)])]),
    "flame": ("Flame", [("c", [(0, .95), (.16, .55), (.44, .34), (.62, -.10), (.55, -.55), (.25, -.88), (-.25, -.88), (-.55, -.55), (-.62, -.05), (-.42, .32), (-.30, .02), (-.12, .42)]), ("l", [(.02, .22), (.20, -.10), (.32, -.42), (.18, -.76), (-.18, -.76), (-.32, -.45), (-.18, -.20), (-.08, -.36)])]),
    "heart": ("Heart", [("c", _heart())]),
    "crown": ("Crown", [("c", [(-.85, -.55), (-.92, .45), (-.45, -.02), (0, .72), (.45, -.02), (.92, .45), (.85, -.55)]), ("d", [(-.85, -.55), (-.86, -.34), (.86, -.34), (.85, -.55)]), ("w", (0, -.10, .11, .11))]),
    "paw": ("Paw", [("c", (0, -.34, .50, .42)), ("c", (-.64, .16, .20, .27)), ("c", (-.24, .55, .21, .29)), ("c", (.24, .55, .21, .29)), ("c", (.64, .16, .20, .27))]),
    "skull": ("Skull", [("c", (0, .18, .72, .66)), ("c", [(-.42, -.30), (.42, -.30), (.38, -.86), (-.38, -.86)]), ("k", (-.30, .10, .20, .23)), ("k", (.30, .10, .20, .23)), ("k", [(0, -.12), (.10, -.32), (-.10, -.32)]),
                         ("k", [(-.16, -.58), (-.12, -.58), (-.12, -.88), (-.16, -.88)]), ("k", [(.12, -.58), (.16, -.58), (.16, -.88), (.12, -.88)])]),
    "eyes": ("Angry eyes", [("w", [(-.94, .42), (-.12, -.02), (-.22, -.42), (-.62, -.48), (-.90, -.12)]), ("w", [(.94, .42), (.12, -.02), (.22, -.42), (.62, -.48), (.90, -.12)]), ("c", (-.42, -.18, .18, .22)), ("c", (.42, -.18, .18, .22)), ("k", (-.40, -.18, .08, .11)), ("k", (.40, -.18, .08, .11))]),
    "smile": ("Smile", [("c", (0, 0, .90, .90)), ("k", (-.30, .26, .11, .19)), ("k", (.30, .26, .11, .19)), ("k", [(-.58, -.14), (-.42, -.46), (0, -.62), (.42, -.46), (.58, -.14), (.36, -.32), (0, -.42), (-.36, -.32)])]),
    "target": ("Target", [("c", (0, 0, .90, .90)), ("w", (0, 0, .66, .66)), ("c", (0, 0, .43, .43)), ("w", (0, 0, .19, .19))]),
    "flag": ("Checkered flag", [("w", [(-.88, .66), (.88, .66), (.88, -.66), (-.88, -.66)])] + [("k", [(-.88 + .352 * i, .66 - .33 * j), (-.528 + .352 * i, .66 - .33 * j), (-.528 + .352 * i, .33 - .33 * j), (-.88 + .352 * i, .33 - .33 * j)]) for i in range(5) for j in range(4) if (i + j) % 2]),
    "arrows": ("Arrows", [("c", [(-.90 + d, .70), (-.62 + d, .70), (-.14 + d, 0), (-.62 + d, -.70), (-.90 + d, -.70), (-.42 + d, 0)]) for d in (0, .52, 1.04)]),
    "clover": ("Clover", [("c", (-.30, .30, .36, .36)), ("c", (.30, .30, .36, .36)), ("c", (-.30, -.24, .36, .36)), ("c", (.30, -.24, .36, .36)), ("d", [(-.04, 0), (.06, 0), (.24, -.90), (.10, -.92)])]),
    "wings": ("Wings", [("c", [(0, .10), (-.30, .38), (-.95, .56), (-.86, .22), (-.76, .02), (-.62, -.20), (-.42, -.36), (0, -.34)]), ("c", [(0, .10), (.30, .38), (.95, .56), (.86, .22), (.76, .02), (.62, -.20), (.42, -.36), (0, -.34)]),
                         ("d", [(-.86, .22), (-.34, .10), (-.76, .02)]), ("d", [(.86, .22), (.34, .10), (.76, .02)]), ("d", [(-.62, -.20), (-.26, -.10), (-.42, -.36)]), ("d", [(.62, -.20), (.26, -.10), (.42, -.36)]), ("w", (0, -.08, .15, .24))]),
    "bones": ("Crossed bones", [("c", [(-.70, .52), (-.52, .70), (.70, -.52), (.52, -.70)]), ("c", [(.70, .52), (.52, .70), (-.70, -.52), (-.52, -.70)])] + [("c", (x * a, y * b, .17, .17)) for x in (-1, 1) for y in (-1, 1) for a, b in ((.76, .54), (.54, .76))]),
    "text": ("Name or number", []),
    "picture": ("Your own picture", []),
}
# each letter as lines on a 4 by 7 field, down the page
LETTERS = {**rm.DIGITS,
           "A": (((0, 7), (0, 1.4), (1.4, 0), (2.6, 0), (4, 1.4), (4, 7)), ((0, 4), (4, 4))), "B": (((0, 0), (3.2, 0), (4, .9), (4, 2.6), (3.2, 3.4), (4, 4.2), (4, 6.1), (3.2, 7), (0, 7), (0, 0)), ((0, 3.4), (3.2, 3.4))), "C": (((4, .0), (0, 0), (0, 7), (4, 7)),),
           "D": (((0, 0), (2.8, 0), (4, 1.4), (4, 5.6), (2.8, 7), (0, 7), (0, 0)),), "E": (((4, 0), (0, 0), (0, 7), (4, 7)), ((0, 3.5), (3, 3.5))), "F": (((4, 0), (0, 0), (0, 7)), ((0, 3.5), (3, 3.5))), "G": (((4, 0), (0, 0), (0, 7), (4, 7), (4, 3.7), (2.2, 3.7)),),
           "H": (((0, 0), (0, 7)), ((4, 0), (4, 7)), ((0, 3.5), (4, 3.5))), "I": (((2, 0), (2, 7)), ((.6, 0), (3.4, 0)), ((.6, 7), (3.4, 7))), "J": (((4, 0), (4, 7), (0, 7), (0, 5)),), "K": (((0, 0), (0, 7)), ((4, 0), (0, 3.7), (4, 7))),
           "L": (((0, 0), (0, 7), (4, 7)),), "M": (((0, 7), (0, 0), (2, 3), (4, 0), (4, 7)),), "N": (((0, 7), (0, 0), (4, 7), (4, 0)),), "O": (((0, 0), (4, 0), (4, 7), (0, 7), (0, 0)),), "P": (((0, 7), (0, 0), (4, 0), (4, 3.7), (0, 3.7)),),
           "Q": (((0, 0), (4, 0), (4, 7), (0, 7), (0, 0)), ((2.4, 5), (4.3, 7.4))), "R": (((0, 7), (0, 0), (4, 0), (4, 3.5), (0, 3.5)), ((1.8, 3.5), (4, 7))), "S": (((4, 0), (0, 0), (0, 3.5), (4, 3.5), (4, 7), (0, 7)),), "T": (((0, 0), (4, 0)), ((2, 0), (2, 7))),
           "U": (((0, 0), (0, 7), (4, 7), (4, 0)),), "V": (((0, 0), (2, 7), (4, 0)),), "W": (((0, 0), (.7, 7), (2, 3.6), (3.3, 7), (4, 0)),), "X": (((0, 0), (4, 7)), ((4, 0), (0, 7))), "Y": (((0, 0), (2, 3.6), (4, 0)), ((2, 3.6), (2, 7))),
           "Z": (((0, 0), (4, 0), (0, 7), (4, 7)),), "-": (((.6, 3.5), (3.4, 3.5)),), "!": (((2, 0), (2, 4.6)), ((2, 6.7), (2, 7))), " ": (), ".": (((1.8, 6.7), (2.2, 6.7)),)}


def _stroke(a, b, half):
    n = math.dist(a, b) or 1
    dx, dy = (b[0] - a[0]) / n * half, (b[1] - a[1]) / n * half
    return [(a[0] - dx - dy, a[1] - dy + dx), (b[0] + dx - dy, b[1] + dy + dx), (b[0] + dx + dy, b[1] + dy - dx), (a[0] - dx + dy, a[1] - dy - dx)]


@functools.lru_cache(maxsize=64)
def sticker(art, text, colour, data=""):
    """(width, height, its points as red, green, blue, how solid)."""
    if art == "picture":
        try:
            raw = base64.b64decode(data, validate=True)
        except ValueError:
            raw = b""
        return (PICTURE, PICTURE, raw) if len(raw) == PICTURE * PICTURE * 4 else (1, 1, bytes(4))
    main = rgb(colour)
    tones = {"c": main, "d": shade(main, .6), "l": shade(main, 1.7), "k": (24, 24, 26), "w": (246, 246, 244)}
    if art == "text":
        text = text or "7"
        tall, step = 64, 6.0
        scale = tall / 10.4                                 # 7 for the letter, the rest for its line and the rim
        wide = max(24, round((len(text) * step - 2 + 3.4) * scale))
        pieces = []
        for i, letter in enumerate(text):
            for line in LETTERS[letter]:
                for a, b in zip(line, line[1:]):
                    f = lambda q: ((q[0] + i * step + 1.7) * scale, (q[1] + 1.7) * scale)
                    pieces.append(("c", _stroke(f(a), f(b), .62 * scale)))
    else:
        wide = tall = 96
        f = lambda q: ((q[0] * .90 + 1) * wide / 2, (1 - q[1] * .90) * tall / 2)
        pieces = []
        for tone, shape in ART[art][1]:
            if isinstance(shape, tuple):
                x, y, rx, ry = shape
                shape = [(x + rx * math.sin(t), y + ry * math.cos(t)) for t in [2 * math.pi * i / 28 for i in range(28)]]
            pieces.append((tone, [f(q) for q in shape]))
    colour_, solid = [(0.0, 0.0, 0.0)] * (wide * tall), [0.0] * (wide * tall)
    for tone, outline in pieces:
        cover = _cover(outline, wide, tall)
        c = tones[tone]
        for k, part in cover.items():
            was, a = colour_[k], solid[k]
            colour_[k] = tuple(v + (w - v) * part for v, w in zip(was, c)) if a else c
            solid[k] = a + (1 - a) * part
    rim = _grown(solid, wide, tall, 3 if art != "text" else 4)      # a white border, as if cut out
    out = bytearray(wide * tall * 4)
    for k, (c, a, r) in enumerate(zip(colour_, solid, rim)):
        if r > 0:
            out[k * 4:k * 4 + 4] = bytes([*(int(246 + (v - 246) * a) for v in c), int(255 * max(r, a))])
    return wide, tall, bytes(out)


def _cover(outline, wide, tall):
    """{place: how much of it the outline covers}"""
    out, fine = {}, 3
    ys = [q[1] for q in outline]
    for row in range(max(0, int(min(ys)) * fine), min(tall, int(max(ys)) + 1) * fine):
        y = (row + .5) / fine
        hits = sorted(x0 + (x1 - x0) * (y - y0) / (y1 - y0) for (x0, y0), (x1, y1) in zip(outline, outline[1:] + outline[:1]) if (y0 <= y) != (y1 <= y))
        for a, b in zip(hits[::2], hits[1::2]):
            a, b = max(0, a), min(wide, b)
            for x in range(int(a), min(wide, math.ceil(b))):
                part = min(b, x + 1) - max(a, x)
                if part > 0:
                    k = (row // fine) * wide + x
                    out[k] = min(1.0, out.get(k, 0) + part / fine)
    return out


def _grown(solid, wide, tall, far):
    rows = [solid[y * wide:(y + 1) * wide] for y in range(tall)]
    rows = [[max(row[max(0, x - far):x + far + 1]) for x in range(wide)] for row in rows]
    return [max(column) for y in range(tall) for column in zip(*rows[max(0, y - far):y + far + 1])]


def check_stickers(sent):
    if not isinstance(sent, (list, tuple)):
        raise ValueError("the stickers are not a list")
    out = []
    for s in sent[:MOST_STICKERS]:
        if not isinstance(s, dict) or s.get("art") not in ART:
            raise ValueError("there is no such sticker")
        text = "".join(c for c in str(s.get("text", "")).upper() if c in LETTERS)[:TEXT]
        one = {"art": s["art"], "text": text if s["art"] == "text" else "", "color": rm.colour(s.get("color", "#f0c030")), "both": bool(s.get("both"))}
        for key, low, high, usual in (("a", -.5, .5, .25), ("v", 0, 1, .42), ("size", *SIZES, .034), ("turn", -180, 180, 0)):
            value = float(s.get(key, usual))
            if not math.isfinite(value):
                raise ValueError("a number is not a number")
            one[key] = round(max(low, min(high, value)), 4)
        if s["art"] == "picture":
            one["data"] = str(s.get("data", ""))
            if sticker("picture", "", "", one["data"])[0] != PICTURE:
                raise ValueError("a sticker's picture must be %d x %d" % (PICTURE, PICTURE))
        out.append(one)
    return out


# ---- the pads -----------------------------------------------------------------------------------------------------------
GEAR = {"chest": "Chest protector", "neck": "Neck brace", "shoulder": "Shoulder guards", "elbows": "Elbow guards", "knees": "Knee guards", "shins": "Shin guards", "kidney": "Kidney belt", "water": "Water pack"}


def draw_gear(m, spec):
    gear = spec["gear"]
    if not gear:
        return
    main, trim, pad = m.swatch(spec["gearColor"], "smooth"), m.swatch(spec["gearTrim"], "smooth"), m.swatch("#202226", "cloth")
    steel = m.swatch("#c4c8cc", "metal")
    span = lambda middle, half, n=8: [middle + half * (2 * j / n - 1) for j in range(n + 1)]

    def on_trunk(rows, uv, bone=rm._trunk_bone):
        """rows: [(height, the places round, how far out)]"""
        lines = [[on_body(spec, u, y, o if not callable(o) else o(j / (len(us) - 1))) for j, u in enumerate(us)] for y, us, o in rows]
        i, j = len(lines) // 2, len(lines[0]) // 2
        a, b, c = lines[i][j - 1], lines[i][j], lines[i - 1][j - 1]
        m.grid(lines, uv, lambda p, i: bone(p[1]) if callable(bone) else bone, flip=_dot(_cross(_sub(b, a), _sub(a, c)), (a[0], 0, a[2])) < 0)

    def shield(middle, levels, uv, out):
        """A plate on the trunk: levels are (height, half its width), its rim going in to the cloth."""
        rim = lambda o: lambda t: -.002 if t in (0, 1) else o
        rows = [(levels[0][0] + .003, span(middle, levels[0][1] * .9), -.002)]
        rows += [(y, span(middle, half), rim(out * (.8 if i in (0, len(levels) - 1) else 1))) for i, (y, half) in enumerate(levels)]
        rows.append((levels[-1][0] - .003, span(middle, levels[-1][1] * .9), -.002))
        on_trunk(rows, uv)

    def on_arm(s, x, w, out):                               # w: 0 the back of the arm, where the elbow is; positive upwards
        r, sag = rm._arm_size(spec, x, rm.SLEEVES[spec["top"]] >= (x - .095) / .573 - .03)
        r += out
        return s * x, .409 - sag + r * math.sin(w), -.014 - r * math.cos(w)

    def on_leg(s, y, w, out):                               # w: 0 the front, 1 the outside
        length = rm.TROUSERS[spec["bottom"]][0]
        r, x, z = rm._leg_size(spec, y, (y - .045) / .915 < length)
        r += out
        return s * x + s * r * math.sin(w), -y, z + r * math.cos(w)

    def cover(put, s, a0, a1, middle, half, out, uv, bone, rows=5, across=8, point=0.0):
        """A plate on an arm or a leg; point: how much narrower its far end is."""
        lines = []
        for i in range(rows + 1):
            t = i / rows
            rim = i in (0, rows)
            wide = half * (1 - point * t) * (.86 if rim else 1)
            lines.append([put(s, _mix(a0, a1, t), middle + wide * (2 * j / across - 1), -.001 if rim or j in (0, across) else out * (1 - .35 * abs(2 * j / across - 1) ** 3)) for j in range(across + 1)])
        a, b, c = lines[rows // 2][across // 2], lines[rows // 2][across // 2 + 1], lines[rows // 2 + 1][across // 2]
        m.grid(lines, uv, bone, flip=_dot(_cross(_sub(b, a), _sub(c, a)), _sub(a, put(s, _mix(a0, a1, .5), middle, -.05))) < 0)

    def strap(put, s, at, bone, out=.0070, wide=.0080):
        ring = [put(s, at, 2 * math.pi * k / 18, out) for k in range(18)]
        way = (1, 0, 0) if put is on_arm else (0, 1, 0)
        rows = [[_add(p, way, d) for p in ring] for d in (-wide, -wide * .6, wide * .6, wide)]
        rows = [[_mix3(p, q, 0) if i in (1, 2) else tuple(v + (c - v) * .05 for v, c in zip(p, put(s, at, 0, -.05))) for p, q in zip(row, row)] for i, row in enumerate(rows)]
        m.grid(rows, pad, bone, closed=True)

    if "chest" in gear:
        for middle, front in ((.5, True), (0.0, False)):
            wide = ((.432, .075), (.405, .150), (.360, .185), (.310, .178), (.265, .150), (.225, .125)) if front else ((.430, .080), (.400, .155), (.350, .175), (.300, .160), (.250, .130), (.205, .105))
            shield(middle, wide, main, .016)
            shield(middle, [(y, half * .52) for y, half in wide[1:-1]], trim, .021)
            if front:
                for y, half in ((.205, .125), (.160, .115), (.118, .098)):      # the belly, in pieces
                    shield(middle, ((y, half), (y - .018, half + .006), (y - .034, half - .006)), main, .013)
                for s in (1, -1):
                    for i in range(3):                      # air holes
                        y = .368 - i * .026
                        m.tube([on_body(spec, .5 + s * a, y - .006 * n, .0175) for n, a in enumerate((.112, .130, .148))], .0034, pad, rm._trunk_bone(y), 5, more=1)
            else:
                for i, y in enumerate((.180, .145, .110, .075)):
                    shield(middle, ((y, .052 - .004 * i), (y - .013, .056 - .004 * i), (y - .027, .048 - .004 * i)), trim if i % 2 else main, .014)
        for y in (.265, .190):                              # straps round the sides
            for s in (1, -1):
                on_trunk([(y + d, [.5 + s * v for v in (.10, .15, .20, .25, .30, .35, .40)], o) for d, o in ((.011, -.001), (.009, .0045), (-.009, .0045), (-.011, -.001))], pad)
                m.box(on_body(spec, .5 + s * .205, y, .007), (.010, .026, .026), steel, rm._trunk_bone(y))
        for s in (1, -1):                                   # over the shoulders
            m.tube([on_body(spec, .5 + s * .085, .425, .010), (-s * .088, .462 + rm.LOOSE[spec["top"]] * .3, .030), (-s * .092, .468 + rm.LOOSE[spec["top"]] * .3, -.030), on_body(spec, (-s * .085) % 1, .420, .010)], .018, main, 3, 7, squash=.42, more=4)
    if "shoulder" in gear or "chest" in gear:
        thick = .052 * rm._arm_size(spec, .172, True)[0] / .0465

        def on_shoulder(s, x, w, out):                      # over the round of the shoulder; it goes with the arm
            r, sag = rm._arm_size(spec, x, rm.SLEEVES[spec["top"]] > 0)
            r = max(r, thick * (1 - _ease((.150 - x) / .09) * .45)) + out
            return s * x, .409 - sag * .5 + r * math.sin(w), -.014 - r * math.cos(w)
        for s, bone in ((1, 16), (-1, 8)):
            cover(on_shoulder, s, .092, .236, math.pi / 2, 1.45, .014, main, bone, rows=8, across=12, point=.10)
            cover(on_shoulder, s, .118, .214, math.pi / 2, .70, .020, trim, bone, rows=6, across=8, point=.15)
            cover(on_arm, s, .246, .330, math.pi / 2, 1.05, .012, main, bone, point=.30)
            strap(on_arm, s, .300, bone)
    if "neck" in gear:
        n, ring = 36, []
        for y, r, d in ((.452, .112, 0), (.448, .134, .004), (.457, .146, .006), (.472, .145, .006), (.482, .134, .004), (.485, .112, 0), (.476, .101, 0), (.460, .101, 0)):
            lift = rm.LOOSE[spec["top"]] * .55
            ring.append([(math.sin(a) * r * .98, y + lift + .012 * abs(math.sin(a)) ** 2 - .018 * max(0, math.cos(a)), .004 + math.cos(a) * (r + d) * .92) for a in [2 * math.pi * j / n for j in range(n)]])
        ring.append(ring[0])
        m.grid(ring, main, 3, closed=True)
        edge = [_add(p, (0, .004, 0)) for p in ring[3]]
        m.tube(edge + [edge[0]], .0050, trim, 3, 5, solid=False, more=1)
        shield(.5, ((.448, .044), (.410, .040), (.350, .026)), main, .014)
        shield(0.0, ((.450, .048), (.385, .040), (.315, .024)), main, .014)
        for s in (1, -1):
            m.ball(_mix3(ring[3][n // 4 if s > 0 else 3 * n // 4], ring[4][n // 4 if s > 0 else 3 * n // 4], .5), (.010, .010, .014), steel, 3, 8, 5)
    for s, (upper, fore) in ((1, (16, 17)), (-1, (8, 9))):
        if "elbows" in gear:
            cover(on_arm, s, .335, .388, .45, 1.0, .012, main, upper, rows=4)
            cover(on_arm, s, .428, .575, .45, 1.05, .013, main, fore, rows=6, point=.35)
            cover(on_arm, s, .445, .555, .45, .42, .018, trim, fore, rows=5, point=.35)
            r, sag = rm._arm_size(spec, .402, rm.SLEEVES[spec["top"]] == 1)
            c = on_arm(s, .404, .45, -.010)
            m.ball(c, (.040, .036, .036), main, upper, 14, 8, power=2.4)
            m.ball(on_arm(s, .404, .45, .012), (.024, .022, .018), trim, upper, 10, 6, power=2.4)
            for x, bone in ((.350, upper), (.470, fore), (.545, fore)):
                strap(on_arm, s, x, bone)
    booted = rm.BOOTS.get(spec["shoes"], 1) if rm.TROUSERS[spec["bottom"]][0] else rm.BOOTS.get(spec["shoes"], 1)
    for s, (thigh, shin) in ((1, (23, 24)), (-1, (27, 28))):
        if spec["bottom"] == "long" and ("knees" in gear or "shins" in gear):
            continue                                        # under the dress
        if "knees" in gear:
            cover(on_leg, s, .370, .462, .10, .95, .014, main, thigh, rows=5)
            end = min(.700, booted - .015)
            cover(on_leg, s, .522, end, .10, .95, .014, main, shin, rows=6, point=.25)
            cover(on_leg, s, .542, end - .025, .10, .40, .019, trim, shin, rows=5, point=.3)
            c = on_leg(s, .490, .10, -.018)
            m.ball(c, (.052, .050, .040), main, thigh, 14, 9, power=2.4)
            m.ball(on_leg(s, .490, .10, .012), (.030, .030, .016), trim, thigh, 11, 7, power=2.4)
            for y, bone in ((.395, thigh), (.440, thigh), (.560, shin), (min(.655, end - .03), shin)):
                strap(on_leg, s, y, bone)
        if "shins" in gear and booted > .88:
            top = .720 if "knees" in gear else .545
            cover(on_leg, s, top, .900, .06, .95, .014, main, shin, rows=8, point=.15)
            cover(on_leg, s, top + .025, .875, .06, .30, .019, trim, shin, rows=7, point=.15)
            for y in ((.760, .850) if "knees" in gear else (.600, .720, .840)):
                strap(on_leg, s, y, shin)
    if "kidney" in gear:
        around = [j / 36 for j in range(37)]
        on_trunk([(y, around, o) for y, o in ((.162, -.002), (.159, .008), (.120, .011), (.070, .011), (.033, .008), (.030, -.002))], pad)
        shield(0.0, ((.182, .100), (.150, .125), (.095, .130), (.045, .120), (.020, .100)), main, .017)
        for u in (-.075, -.040, 0, .040, .075):             # its stays
            m.tube([on_body(spec, u % 1, y, .0185) for y in (.165, .130, .095, .060, .035)], .0050, trim, 1, 5, squash=.6, more=1)
        shield(.5, ((.150, .060), (.095, .066), (.042, .060)), main, .014)
    if "water" in gear and not {"backpack", "jetpack"} & set(spec["extras"]):
        far = .034 if "chest" not in gear else .048
        c = _add(on_body(spec, 0.0, .28, far), (0, 0, 0))
        m.ball(c, (.088, .150, .040), main, 2, 16, 10, power=3.0)
        m.ball(_add(c, (0, -.045, -.030)), (.064, .070, .022), trim, 2, 14, 8, power=3.0)
        m.tube([_add(c, (-.050, .055, -.038)), _add(c, (0, .058, -.042)), _add(c, (.050, .055, -.038))], .0036, steel, 2, 5)
        lift = .462 + rm.LOOSE[spec["top"]] * .4 + (.018 if "chest" in gear or "neck" in gear else 0)
        out = .008 if "chest" not in gear else .024
        for s in (1, -1):
            m.tube([_add(c, (s * .060, .125, .010)), (s * .092, lift, -.02), (s * .094, lift - .004, .030), on_body(spec, .5 - s * .095, .390, out), on_body(spec, .5 - s * .125, .300, out), on_body(spec, .5 - s * .25, .200, .008), _add(c, (s * .070, -.100, .010))], .0125, pad, [2, 3, 3, 3, 2, 2, 2], 6, squash=.5, more=3)
        m.tube([on_body(spec, .5 - v, .345, out + .003) for v in (-.105, -.05, 0, .05, .105)], .0058, pad, 2, 5, squash=.6, more=1)
        m.tube([_add(c, (.050, .140, .000)), (.080, lift + .012, -.01), (.086, lift + .008, .034), on_body(spec, .5 - .085, .400, out + .012), on_body(spec, .5 - .075, .310, out + .012)], .0050, m.swatch("#3a78c0", "smooth"), [2, 3, 3, 3, 2], 6, more=4)
