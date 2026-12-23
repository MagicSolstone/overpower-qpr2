"""Riders made in the Studio from choices: build, head, face, hair, hat, clothes, shoes and extras (docs/rider-format.md,
"The rider creator"). Everything is drawn here, on the game's own skeleton: no model or picture of the game is used.

make(spec) -> (positions, normals, uvs, bones, triangles); picture(spec) -> SIDE x SIDE rows of r g b bytes.

The space is the game's standing rider: arms out, +x the character's right, y up, +z forward, soles at -1.04, crown near
.74. A corner follows exactly one bone, so what bends has a row of corners on each side of the joint."""
import functools
import math
import random

SIDE = 512                                                  # the picture
HEAD, TORSO = (0, 0, 256, 256), (256, 0, 256, 256)          # wrapped round, the front in the middle; y down
ARM, LEG, DRAPE = (0, 256, 128, 128), (128, 256, 128, 128), (0, 384, 256, 128)
SWATCHES, CELL = (256, 256), 32                             # 8 x 8 small squares for everything else
MOST = 6500                                                 # triangles; the game's own have up to about 850

# ---- what there is to choose ---------------------------------------------------------------------------------------------
CHOICES = {
    "head": {"oval": "Oval", "round": "Round", "square": "Square jaw", "long": "Long", "block": "Block", "skull": "Skull", "alien": "Alien",
             "robot": "Robot", "pumpkin": "Pumpkin", "cat": "Cat", "dog": "Dog", "bear": "Bear", "frog": "Frog", "pig": "Pig"},
    "eyes": {"normal": "Normal", "big": "Big", "happy": "Happy", "angry": "Angry", "sleepy": "Sleepy", "dots": "Dots", "glow": "Glowing"},
    "mouth": {"smile": "Smile", "grin": "Big grin", "calm": "Calm", "frown": "Grumpy", "open": "Shouting", "fangs": "Fangs", "none": "None"},
    "nose": {"small": "Small", "normal": "Normal", "big": "Big", "clown": "Red ball", "none": "None"},
    "hair": {"none": "None", "buzz": "Buzz cut", "short": "Short", "swept": "Swept up", "bob": "Bob", "long": "Long", "tail": "Ponytail",
             "pigtails": "Pigtails", "mohawk": "Mohawk", "spikes": "Spikes", "afro": "Afro"},
    "beard": {"none": "None", "stubble": "Stubble", "moustache": "Moustache", "goatee": "Goatee", "full": "Full beard", "long": "Long beard"},
    "hat": {"none": "None", "race": "Race helmet", "open": "Open helmet", "cap": "Cap", "backcap": "Cap, backwards", "beanie": "Beanie", "cowboy": "Cowboy hat",
            "wizard": "Wizard hat", "top": "Top hat", "crown": "Crown", "viking": "Viking helmet", "knight": "Knight helmet", "pirate": "Pirate hat", "chef": "Chef hat",
            "hard": "Hard hat", "santa": "Santa hat", "party": "Party hat", "bandana": "Bandana", "space": "Space helmet"},
    "eyewear": {"none": "None", "goggles": "Goggles", "shades": "Sunglasses", "round": "Round glasses", "patch": "Eye patch", "mask": "Face mask"},
    "top": {"tee": "T-shirt", "tank": "Tank top", "long": "Long sleeves", "jersey": "Race jersey", "jacket": "Jacket", "hoodie": "Hoodie", "suit": "Suit", "vest": "Vest",
            "overalls": "Overalls", "robe": "Robe", "armor": "Armor", "space": "Space suit", "bare": "Bare chest"},
    "print": {"plain": "Plain", "stripes": "Stripes", "hoops": "Hoops", "checks": "Checks", "camo": "Camo", "stars": "Stars", "flames": "Flames", "halves": "Two halves", "bones": "Bones"},
    "bottom": {"pants": "Pants", "jeans": "Jeans", "race": "Race pants", "shorts": "Shorts", "skirt": "Skirt", "long": "Long skirt", "armor": "Armor"},
    "shoes": {"sneakers": "Sneakers", "race": "Race boots", "work": "Work boots", "cowboy": "Cowboy boots", "clown": "Clown shoes", "bare": "Bare feet"},
    "gloves": {"none": "None", "gloves": "Gloves", "race": "Race gloves", "big": "Cartoon gloves"},
}
EXTRAS = {"cape": "Cape", "scarf": "Scarf", "backpack": "Backpack", "jetpack": "Jetpack", "wings": "Wings", "tail": "Tail", "chain": "Gold chain", "tie": "Tie",
          "pads": "Shoulder pads", "sword": "Sword on the back", "belt": "Belt", "horns": "Horns", "bunny": "Bunny ears", "earrings": "Earrings", "kneepads": "Knee pads", "guitar": "Guitar on the back"}
COLOURS = {"skin": "Skin", "eye": "Eyes", "hairColor": "Hair", "hatColor": "Hat", "hatTrim": "Hat trim", "topColor": "Top", "topTrim": "Top trim", "bottomColor": "Bottom", "bottomTrim": "Bottom trim",
           "shoeColor": "Shoes", "shoeTrim": "Shoe trim", "gloveColor": "Gloves", "extraColor": "Extras", "extraTrim": "Extras trim"}
SLIDERS = {"weight": ("Weight", -1, 1), "muscle": ("Muscles", 0, 1), "shoulders": ("Shoulders", -1, 1), "hips": ("Hips", -1, 1), "bust": ("Bust", 0, 1), "headSize": ("Head size", .75, 1.9), "handSize": ("Hands", .8, 1.8), "footSize": ("Feet", .8, 1.6)}

PLAIN = {"head": "oval", "eyes": "normal", "mouth": "smile", "nose": "normal", "hair": "short", "beard": "none", "hat": "none", "eyewear": "none", "top": "tee", "print": "plain", "bottom": "jeans",
         "shoes": "sneakers", "gloves": "none", "extras": [], "number": "",
         "skin": "#d9a27c", "eye": "#4a7ab0", "hairColor": "#4a2f1d", "hatColor": "#c62828", "hatTrim": "#f2f2f2", "topColor": "#c94a2a", "topTrim": "#f2f2f2", "bottomColor": "#33507a", "bottomTrim": "#e0a030",
         "shoeColor": "#e8e8e8", "shoeTrim": "#c62828", "gloveColor": "#25282c", "extraColor": "#8a2020", "extraTrim": "#d8b040",
         "weight": 0, "muscle": .3, "shoulders": 0, "hips": 0, "bust": 0, "headSize": 1, "handSize": 1, "footSize": 1}
# what a head that is no person's starts with
HEAD_STYLE = {"skull": {"skin": "#e8e2d0", "hair": "none", "beard": "none", "nose": "none", "mouth": "grin", "eyes": "dots"}, "alien": {"skin": "#7cc06a", "hair": "none", "beard": "none", "nose": "none", "eyes": "big", "mouth": "calm"},
              "robot": {"skin": "#a8b0b8", "hair": "none", "beard": "none", "nose": "none", "eyes": "glow", "eye": "#40d8ff", "mouth": "grin"}, "pumpkin": {"skin": "#e07a1c", "hair": "none", "beard": "none", "nose": "none", "eyes": "glow", "eye": "#ffd23c", "mouth": "grin"},
              "cat": {"skin": "#d08a3c", "hair": "none", "beard": "none", "nose": "small", "eyes": "big", "eye": "#6ab04a", "mouth": "calm"}, "dog": {"skin": "#a87848", "hair": "none", "beard": "none", "nose": "small", "eyes": "dots", "mouth": "smile"},
              "bear": {"skin": "#6a4428", "hair": "none", "beard": "none", "nose": "small", "eyes": "dots", "mouth": "calm"}, "frog": {"skin": "#5aa03c", "hair": "none", "beard": "none", "nose": "none", "eyes": "big", "eye": "#d8a020", "mouth": "smile"},
              "pig": {"skin": "#e8a0a0", "hair": "none", "beard": "none", "nose": "small", "eyes": "dots", "mouth": "smile"}, "block": {"eyes": "dots"}}

PRESETS = {
    "racer": ("Racer", {"hat": "race", "hatColor": "#d02828", "hatTrim": "#f4f4f4", "eyewear": "goggles", "top": "jersey", "topColor": "#d02828", "topTrim": "#f4f4f4", "number": "7", "bottom": "race", "bottomColor": "#22252a", "bottomTrim": "#d02828", "shoes": "race", "shoeColor": "#f0f0f0", "gloves": "race", "gloveColor": "#d02828"}),
    "champ": ("Champion", {"hair": "tail", "hairColor": "#c89040", "bust": .55, "hips": .4, "shoulders": -.4, "weight": -.3, "top": "jersey", "topColor": "#2a56c0", "topTrim": "#f0c030", "number": "21", "bottom": "race", "bottomColor": "#f0f0f0", "bottomTrim": "#2a56c0", "shoes": "race", "shoeColor": "#2a56c0", "gloves": "race", "gloveColor": "#2a56c0", "eye": "#5a8a4a"}),
    "wizard": ("Wizard", {"hat": "wizard", "hatColor": "#3a2a80", "hatTrim": "#e8c040", "hair": "long", "hairColor": "#e4e4e4", "beard": "long", "top": "robe", "topColor": "#3a2a80", "topTrim": "#e8c040", "print": "stars", "bottom": "long", "bottomColor": "#3a2a80", "bottomTrim": "#e8c040", "shoes": "work", "shoeColor": "#5a3c24", "nose": "big", "extras": ["belt"]}),
    "cowboy": ("Cowboy", {"hat": "cowboy", "hatColor": "#8a5a30", "hatTrim": "#3a2414", "beard": "stubble", "top": "vest", "topColor": "#6a4426", "topTrim": "#e8e0d0", "bottom": "jeans", "shoes": "cowboy", "shoeColor": "#6a3c1c", "shoeTrim": "#c8a060", "extras": ["belt", "scarf"], "extraColor": "#b02820", "extraTrim": "#d8b040"}),
    "farmer": ("Farmer", {"hat": "cap", "hatColor": "#2e7d32", "hatTrim": "#e8c020", "beard": "full", "hairColor": "#a86a34", "weight": .6, "top": "overalls", "topColor": "#3a5a8a", "topTrim": "#b83028", "print": "checks", "bottom": "jeans", "bottomColor": "#3a5a8a", "shoes": "work", "shoeColor": "#7a5030"}),
    "knight": ("Knight", {"hat": "knight", "hatColor": "#b0b6bc", "hatTrim": "#c02828", "top": "armor", "topColor": "#a8aeb4", "topTrim": "#d0a838", "bottom": "armor", "bottomColor": "#a8aeb4", "bottomTrim": "#6a7078", "shoes": "race", "shoeColor": "#8a9098", "gloves": "gloves", "gloveColor": "#8a9098", "extras": ["cape", "sword", "pads"], "extraColor": "#a01c1c", "extraTrim": "#c8ccd0", "muscle": .7}),
    "viking": ("Viking", {"hat": "viking", "hatColor": "#8a8f94", "hatTrim": "#e8dcc0", "hair": "long", "hairColor": "#c8702c", "beard": "long", "muscle": 1, "weight": .4, "top": "vest", "topColor": "#6a4a2c", "topTrim": "#c0a070", "bottom": "pants", "bottomColor": "#4a3828", "shoes": "work", "shoeColor": "#5a3c24", "extras": ["belt", "cape"], "extraColor": "#5a4028", "eyes": "angry"}),
    "pirate": ("Pirate", {"hat": "pirate", "hatColor": "#22201e", "hatTrim": "#e8c040", "hair": "long", "hairColor": "#1c1410", "beard": "goatee", "eyewear": "patch", "top": "jacket", "topColor": "#7a1c1c", "topTrim": "#e8c040", "bottom": "pants", "bottomColor": "#2a2624", "shoes": "cowboy", "shoeColor": "#2a201a", "shoeTrim": "#e8c040", "extras": ["belt", "sword", "earrings"], "extraColor": "#3a2a20"}),
    "astronaut": ("Astronaut", {"hat": "space", "hatColor": "#f0f0f0", "hatTrim": "#e07020", "top": "space", "topColor": "#f0f0f0", "topTrim": "#e07020", "bottom": "race", "bottomColor": "#f0f0f0", "bottomTrim": "#e07020", "shoes": "race", "shoeColor": "#d0d0d0", "gloves": "gloves", "gloveColor": "#d8d8d8", "extras": ["jetpack"], "extraColor": "#d0d4d8", "extraTrim": "#e07020", "weight": .5}),
    "robot": ("Robot", {"head": "robot", **HEAD_STYLE["robot"], "top": "armor", "topColor": "#8a94a0", "topTrim": "#40c8f0", "bottom": "armor", "bottomColor": "#5a646e", "bottomTrim": "#40c8f0", "shoes": "race", "shoeColor": "#4a525a", "gloves": "gloves", "gloveColor": "#4a525a", "extras": ["pads"], "extraColor": "#5a646e", "extraTrim": "#40c8f0"}),
    "skeleton": ("Skeleton", {"head": "skull", **HEAD_STYLE["skull"], "weight": -1, "muscle": 0, "top": "long", "topColor": "#17181b", "topTrim": "#e8e2d0", "print": "bones", "bottom": "pants", "bottomColor": "#17181b", "bottomTrim": "#e8e2d0", "shoes": "work", "shoeColor": "#17181b", "gloves": "gloves", "gloveColor": "#e8e2d0"}),
    "pumpkin": ("Pumpkin king", {"head": "pumpkin", **HEAD_STYLE["pumpkin"], "headSize": 1.35, "top": "suit", "topColor": "#26222c", "topTrim": "#e07a1c", "print": "stripes", "bottom": "pants", "bottomColor": "#26222c", "shoes": "cowboy", "shoeColor": "#1c1a20", "extras": ["cape", "tie"], "extraColor": "#4a1c6a", "extraTrim": "#e07a1c"}),
    "alien": ("Alien", {"head": "alien", **HEAD_STYLE["alien"], "eye": "#101418", "headSize": 1.2, "weight": -.8, "top": "space", "topColor": "#7a8a98", "topTrim": "#60e0a0", "bottom": "race", "bottomColor": "#5a6874", "bottomTrim": "#60e0a0", "shoes": "race", "shoeColor": "#3a444c", "gloves": "none"}),
    "chef": ("Chef", {"hat": "chef", "hatColor": "#f4f4f4", "beard": "moustache", "weight": .9, "top": "jacket", "topColor": "#f0f0f0", "topTrim": "#3a3a3a", "bottom": "pants", "bottomColor": "#4a4a50", "print": "plain", "shoes": "work", "shoeColor": "#222222", "extras": ["scarf"], "extraColor": "#c02828"}),
    "clown": ("Clown", {"skin": "#f2ece4", "nose": "clown", "mouth": "grin", "eyes": "big", "hair": "afro", "hairColor": "#e03030", "hat": "party", "hatColor": "#2a70d8", "hatTrim": "#f0d030", "top": "overalls", "topColor": "#f0c020", "topTrim": "#2a9ad8", "print": "hoops", "bottom": "pants", "bottomColor": "#f0c020", "shoes": "clown", "shoeColor": "#d02828", "gloves": "big", "gloveColor": "#f4f4f4"}),
    "santa": ("Santa", {"hat": "santa", "hatColor": "#c01c1c", "hatTrim": "#f4f4f4", "beard": "long", "hair": "short", "hairColor": "#f0f0f0", "weight": 1, "top": "jacket", "topColor": "#c01c1c", "topTrim": "#f4f4f4", "bottom": "pants", "bottomColor": "#c01c1c", "shoes": "work", "shoeColor": "#1c1c1c", "gloves": "gloves", "gloveColor": "#f0f0f0", "extras": ["belt"], "extraColor": "#1c1c1c"}),
    "ninja": ("Ninja", {"hat": "bandana", "hatColor": "#1a1c20", "hatTrim": "#b02020", "eyewear": "mask", "eyes": "angry", "hair": "none", "top": "long", "topColor": "#1c1e24", "topTrim": "#b02020", "bottom": "pants", "bottomColor": "#1c1e24", "shoes": "race", "shoeColor": "#15161a", "gloves": "gloves", "extras": ["sword", "belt"], "extraColor": "#b02020", "extraTrim": "#c8ccd0", "muscle": .6}),
    "rocker": ("Rocker", {"hair": "mohawk", "hairColor": "#d030a0", "eyewear": "shades", "top": "jacket", "topColor": "#1c1c20", "topTrim": "#c0c4c8", "bottom": "jeans", "bottomColor": "#2a2a30", "shoes": "work", "shoeColor": "#1a1a1a", "extras": ["chain", "guitar", "earrings"], "extraColor": "#c02020", "extraTrim": "#d8b040"}),
    "boss": ("The boss", {"hair": "swept", "eyewear": "shades", "top": "suit", "topColor": "#2a2e38", "topTrim": "#f0f0f0", "bottom": "pants", "bottomColor": "#2a2e38", "shoes": "cowboy", "shoeColor": "#1a1412", "shoeTrim": "#1a1412", "extras": ["tie"], "extraColor": "#a01c1c"}),
    "teddy": ("Teddy", {"head": "bear", **HEAD_STYLE["bear"], "skin": "#a06c3c", "headSize": 1.45, "weight": .8, "top": "tee", "topColor": "#c83838", "bottom": "shorts", "bottomColor": "#3a62a8", "shoes": "bare", "extras": ["scarf"], "extraColor": "#f0c030"}),
    "bunny": ("Bunny", {"head": "round", "skin": "#f0d8d0", "eyes": "happy", "hair": "bob", "hairColor": "#f0a0c0", "bust": .4, "hips": .4, "weight": -.3, "shoulders": -.5, "top": "hoodie", "topColor": "#f0f0f4", "topTrim": "#f0a0c0", "bottom": "skirt", "bottomColor": "#f0a0c0", "bottomTrim": "#f4f4f4", "shoes": "sneakers", "extras": ["bunny"], "extraColor": "#f4f0f0", "extraTrim": "#f0a0c0", "headSize": 1.2}),
}


def check(sent):
    """The choices with everything in range; what is missing is the plain one's."""
    if not isinstance(sent, dict):
        raise ValueError("no rider was sent")
    out = {}
    for key, plain in PLAIN.items():
        value = sent.get(key, plain)
        if key in CHOICES:
            if value not in CHOICES[key]:
                raise ValueError("there is no %s called %s" % (key, value))
        elif key in SLIDERS:
            value = float(value)
            if not math.isfinite(value):
                raise ValueError("a number is not a number")
            value = round(max(SLIDERS[key][1], min(SLIDERS[key][2], value)), 3)
        elif key in COLOURS:
            text = str(value).lower()
            if len(text) != 7 or text[0] != "#" or any(c not in "0123456789abcdef" for c in text[1:]):
                raise ValueError("a colour must look like #a1b2c3")
            value = text
        elif key == "extras":
            value = [e for e in EXTRAS if e in list(value)]
        elif key == "number":
            value = "".join(c for c in str(value) if c.isdigit())[:2]
        out[key] = value
    return out


def anyone(seed=None):
    """A rider thrown together, from parts that go well enough together."""
    r = random.Random(seed)
    key = r.choice(list(PRESETS))
    spec = {**PLAIN, **PRESETS[key][1]}
    people = [h for h in ("oval", "round", "square", "long")]
    if r.random() < .75:
        spec["head"] = r.choice(people)
        spec["skin"] = r.choice(("#f0c8a8", "#e0ac84", "#c98f66", "#a86f48", "#7c4c2e", "#5a3520"))
        spec["nose"], spec["eye"] = r.choice(("small", "normal", "big")), r.choice(("#4a7ab0", "#5a8a4a", "#5a3a20", "#707880"))
        spec["eyes"], spec["mouth"] = r.choice(("normal", "normal", "big", "happy", "angry", "sleepy")), r.choice(("smile", "grin", "calm", "frown"))
        spec["hair"] = r.choice([h for h in CHOICES["hair"] if h != "none"])
        spec["hairColor"] = r.choice(("#1c1410", "#4a2f1d", "#8a5a30", "#c89040", "#b04a20", "#d8d8d8", "#2a70d8", "#d030a0", "#30a060"))
        spec["beard"] = r.choice(("none", "none", "none", "stubble", "moustache", "goatee", "full"))
    else:
        spec["head"] = r.choice([h for h in CHOICES["head"] if h not in people])
        spec.update(HEAD_STYLE.get(spec["head"], {}))
    other = PRESETS[r.choice(list(PRESETS))][1]
    for k in ("hat", "hatColor", "hatTrim"):
        spec[k] = other.get(k, PLAIN[k])
    other = PRESETS[r.choice(list(PRESETS))][1]
    for k in ("bottom", "bottomColor", "bottomTrim", "shoes", "shoeColor", "shoeTrim"):
        spec[k] = other.get(k, PLAIN[k])
    spec["extras"] = r.sample(list(EXTRAS), r.choice((0, 0, 1, 1, 2)))
    bright = lambda: "#%02x%02x%02x" % tuple(r.choice((28, 70, 120, 170, 215, 240)) for _ in range(3))
    for k in ("topColor", "topTrim", "extraColor", "extraTrim"):
        if r.random() < .6:
            spec[k] = bright()
    if r.random() < .5:
        spec["print"] = r.choice(list(CHOICES["print"]))
    for k, low, high in (("weight", -.8, 1), ("muscle", 0, 1), ("shoulders", -.5, .7), ("headSize", .95, 1.35)):
        spec[k] = round(r.uniform(low, high), 2)
    return check(spec)


# ---- small sums ------------------------------------------------------------------------------------------------------------
def _add(a, b, t=1.0):
    return (a[0] + b[0] * t, a[1] + b[1] * t, a[2] + b[2] * t)


def _sub(a, b):
    return (a[0] - b[0], a[1] - b[1], a[2] - b[2])


def _dot(a, b):
    return a[0] * b[0] + a[1] * b[1] + a[2] * b[2]


def _cross(a, b):
    return (a[1] * b[2] - a[2] * b[1], a[2] * b[0] - a[0] * b[2], a[0] * b[1] - a[1] * b[0])


def _unit(a):
    n = math.sqrt(_dot(a, a)) or 1.0
    return (a[0] / n, a[1] / n, a[2] / n)


def _mix(a, b, t):
    return a + (b - a) * t


def _curve(rows, x):
    """rows of (x, a, b, ...) sorted by x, smoothly between them."""
    if x <= rows[0][0]:
        return rows[0][1:]
    for p, q in zip(rows, rows[1:]):
        if x <= q[0]:
            t = (x - p[0]) / (q[0] - p[0])
            return tuple(_mix(u, v, t) for u, v in zip(p[1:], q[1:]))
    return rows[-1][1:]


def _pow(v, power):
    return math.copysign(abs(v) ** (2 / power), v)


def rgb(text):
    return tuple(int(text[i:i + 2], 16) for i in (1, 3, 5))


def shade(colour, t):
    """darker (t below 1) or nearer white (above)."""
    return tuple(int(max(0, min(255, c * t if t <= 1 else c + (255 - c) * (t - 1)))) for c in colour)


# ---- the mesh --------------------------------------------------------------------------------------------------------------
class Mesh:
    def __init__(self, spec):
        self.spec = spec
        self.p, self.n, self.u, self.b, self.t = [], [], [], [], []
        self.cells = {}                                     # (colour, kind) -> its square of the picture

    def swatch(self, colour, kind="cloth"):
        colour = rgb(colour) if isinstance(colour, str) else tuple(colour)
        if (colour, kind) not in self.cells:
            if len(self.cells) >= 64:
                return next(iter(self.cells.values()))
            self.cells[colour, kind] = len(self.cells)
        k = self.cells[colour, kind]
        x, y = SWATCHES[0] + k % 8 * CELL, SWATCHES[1] + k // 8 * CELL
        return lambda a, b: ((x + 3 + (CELL - 6) * a) / SIDE, (y + 3 + (CELL - 6) * b) / SIDE)

    @staticmethod
    def area(rect):
        x, y, w, h = rect
        return lambda a, b: ((x + 1 + (w - 2) * a) / SIDE, (y + 1 + (h - 2) * b) / SIDE)

    def grid(self, rows, uv, bone, flat=False, closed=False, flip=None, solid=False):
        """rows of points, as many in each; uv(across, down); bone: one, one for each row, or bone(point, row).
        closed: each row comes round to its start. solid: the ends are closed too. The faces look outwards."""
        across, first = len(rows[0]) + (1 if closed else 0), len(self.p)
        points, places, bones = [], [], []
        for i, row in enumerate(rows):
            line = list(row) + ([row[0]] if closed else [])
            for j, p in enumerate(line):
                points.append(p)
                places.append(uv(j / (across - 1), i / (len(rows) - 1)))
                bones.append(bone(p, i) if callable(bone) else bone[i] if isinstance(bone, (list, tuple)) else bone)
        tris = []
        for i in range(len(rows) - 1):
            for j in range(across - 1):
                a = i * across + j
                tris += [(a, a + 1, a + across + 1), (a, a + across + 1, a + across)]
        if solid:
            for i in (0, len(rows) - 1):
                row = rows[i]
                middle = tuple(sum(p[k] for p in row) / len(row) for k in range(3))
                points.append(middle)
                places.append(uv(.5, i / (len(rows) - 1)))
                bones.append(bones[i * across])
                for j in range(across - 1):
                    a = i * across + j
                    tris.append((len(points) - 1, a + 1, a) if i == 0 else (len(points) - 1, a, a + 1))
        if flip is None:                                    # outwards: the volume must come out positive
            c = tuple(sum(p[k] for p in points) / len(points) for k in range(3))
            volume = sum(_dot(_sub(points[a], c), _cross(_sub(points[b], c), _sub(points[d], c))) for a, b, d in tris)
            flip = volume < 0
        if flip:
            tris = [(a, d, b) for a, b, d in tris]
        self._put(points, places, bones, tris, flat, first)

    def _put(self, points, places, bones, tris, flat, first):
        faces = []
        for a, b, d in tris:
            n = _cross(_sub(points[b], points[a]), _sub(points[d], points[a]))
            if _dot(n, n) > 1e-16:                          # no corner cut to nothing
                faces.append((a, b, d, n))
        if flat:
            for a, b, d, n in faces:
                n, at = _unit(n), len(self.p)
                for i in (a, b, d):
                    self.p.append(points[i]); self.n.append(n); self.u.append(places[i]); self.b.append(bones[i])
                self.t.append((at, at + 1, at + 2))
            return
        total = {}
        key = [(round(p[0], 4), round(p[1], 4), round(p[2], 4)) for p in points]
        for a, b, d, n in faces:
            for i in (a, b, d):
                was = total.get(key[i], (0, 0, 0))
                total[key[i]] = _add(was, n)
        self.p += points
        self.n += [_unit(total.get(k, (0, 1, 0))) for k in key]
        self.u += places
        self.b += bones
        self.t += [(a + first, b + first, d + first) for a, b, d, _ in faces]

    # shapes
    def tube(self, path, radii, uv, bone, sides=10, flat=False, squash=1.0, power=2.0, up=(0, 1, 0), solid=True):
        """A tube along path; radii: one or one for each point; squash: how flat along `up`."""
        radii = [radii] * len(path) if not isinstance(radii, (list, tuple)) else radii
        rows = []
        for i, c in enumerate(path):
            way = _unit(_sub(path[min(i + 1, len(path) - 1)], path[max(i - 1, 0)]))
            side = _cross(up, way)
            side = _unit(side) if _dot(side, side) > 1e-6 else (1.0, 0.0, 0.0)
            top = _cross(way, side)
            rows.append([_add(_add(c, side, radii[i] * _pow(math.sin(2 * math.pi * k / sides), power)), top, -radii[i] * squash * _pow(math.cos(2 * math.pi * k / sides), power)) for k in range(sides)])
        self.grid(rows, uv, bone, flat, closed=True, solid=solid)

    def ball(self, c, size, uv, bone, sides=10, rows=6, flat=False, power=2.0):
        size = (size, size, size) if not isinstance(size, (list, tuple)) else size
        ring = []
        for i in range(rows + 1):
            a = math.pi * min(max(i / rows, .02), .98)
            ring.append([(c[0] + size[0] * _pow(math.sin(a), power) * _pow(math.sin(2 * math.pi * k / sides), power), c[1] + size[1] * _pow(math.cos(a), power), c[2] - size[2] * _pow(math.sin(a), power) * _pow(math.cos(2 * math.pi * k / sides), power))
                         for k in range(sides)])
        self.grid(ring, uv, bone, flat, closed=True, solid=True)

    def box(self, c, size, uv, bone, turn=None):
        """size: the whole width, height, depth; turn(point) puts it where it belongs."""
        x, y, z = (v / 2 for v in size)
        turn = turn or (lambda p: p)
        rows = [[turn(_add(c, (sx * x, sy * y, sz * z))) for sx, sz in ((-1, -1), (1, -1), (1, 1), (-1, 1))] for sy in (1, -1)]
        self.grid(rows, uv, bone, True, closed=True, solid=True)

    def sheet(self, rows, uv, bone, thick=.006):
        """A cloth with two sides: rows of points, the outside being where the first row's order runs as seen from it."""
        middle = tuple(sum(p[k] for row in rows for p in row) / sum(len(r) for r in rows) for k in range(3))
        n = _unit(_cross(_sub(rows[0][-1], rows[0][0]), _sub(rows[-1][0], rows[0][0])))
        self.grid(rows, uv, bone, flip=False)
        self.grid([[_add(p, n, -thick) for p in row] for row in rows], uv, bone, flip=True)
        return middle


# ---- the head ----------------------------------------------------------------------------------------------------------------
# (height, half width, how far forward, how far back), from the crown down
OVAL = ((.742, .008, .020, .004), (.733, .036, .046, -.034), (.713, .057, .076, -.062), (.682, .071, .096, -.079), (.645, .077, .106, -.084), (.605, .076, .109, -.080),
        (.568, .072, .108, -.070), (.538, .064, .107, -.052), (.511, .051, .101, -.030), (.494, .034, .088, -.010), (.486, .010, .060, .012))
ROUND = tuple((y, min(w * 1.13, .087) if w > .01 else w, f, b) for (y, w, f, b) in OVAL)
SQUARE = ((.742, .010, .020, .004), (.734, .046, .050, -.036), (.715, .066, .080, -.066), (.682, .076, .098, -.080), (.645, .079, .107, -.084), (.605, .079, .109, -.080),
          (.568, .078, .109, -.070), (.538, .075, .110, -.052), (.511, .067, .108, -.030), (.494, .050, .096, -.010), (.486, .014, .064, .012))
LONG = tuple((.52 + (y - .52) * 1.13, w * .93, f, b) for (y, w, f, b) in OVAL)
SKULL = ((.742, .008, .020, .004), (.734, .042, .048, -.040), (.713, .064, .078, -.070), (.682, .077, .096, -.086), (.645, .079, .103, -.088), (.605, .074, .102, -.080),
         (.568, .060, .098, -.055), (.538, .049, .097, -.030), (.511, .044, .096, -.012), (.494, .034, .088, -.004), (.486, .010, .060, .012))
ALIEN = ((.790, .010, .020, -.010), (.778, .050, .056, -.060), (.750, .080, .088, -.095), (.710, .096, .108, -.112), (.665, .096, .116, -.110), (.620, .084, .114, -.092),
         (.580, .066, .110, -.066), (.545, .048, .104, -.040), (.517, .032, .097, -.018), (.497, .018, .086, -.002), (.488, .007, .062, .012))
PUMPKIN = ((.730, .012, .030, .000), (.738, .042, .056, -.032), (.728, .078, .090, -.066), (.690, .104, .118, -.094), (.645, .114, .128, -.104), (.600, .113, .128, -.102),
           (.560, .102, .118, -.092), (.525, .080, .098, -.070), (.503, .054, .074, -.044), (.492, .030, .050, -.020), (.490, .010, .030, .004))
BLOCK = ((.735, .010, .020, .004), (.735, .083, .100, -.078), (.725, .086, .103, -.081), (.680, .087, .104, -.082), (.640, .087, .104, -.082), (.600, .087, .104, -.082),
         (.560, .087, .104, -.082), (.525, .087, .104, -.082), (.505, .086, .103, -.081), (.495, .083, .100, -.078), (.495, .010, .020, .004))
FROG = ((.700, .012, .020, .004), (.696, .052, .056, -.040), (.682, .080, .084, -.066), (.655, .098, .108, -.082), (.625, .104, .122, -.086), (.595, .103, .130, -.084),
        (.565, .096, .128, -.074), (.538, .084, .118, -.056), (.514, .064, .102, -.034), (.497, .042, .082, -.012), (.488, .012, .056, .012))
HEADS = {"oval": (OVAL, 2.0), "round": (ROUND, 2.0), "square": (SQUARE, 2.5), "long": (LONG, 2.0), "block": (BLOCK, 9.0), "skull": (SKULL, 2.0), "alien": (ALIEN, 2.0), "robot": (BLOCK, 7.0),
         "pumpkin": (PUMPKIN, 2.0), "cat": (ROUND, 2.0), "dog": (OVAL, 2.0), "bear": (ROUND, 2.0), "frog": (FROG, 2.0), "pig": (ROUND, 2.0)}
NECK = (0.0, .50, .02)                                      # the head grows from here
MIDDLE = .012


class Head:
    """Where the head's surface is: u round it (.5 the front, .25 the character's right), y the height at size 1."""
    def __init__(self, spec):
        self.rows, self.power = HEADS[spec["head"]]
        self.size, self.kind = spec["headSize"], spec["head"]
        self.top, self.low = max(r[0] for r in self.rows), min(r[0] for r in self.rows)
        self.curve = sorted(((y, w, f, b) for y, w, f, b in self.rows), key=lambda r: r[0])

    def grown(self, p):
        return tuple(n + (v - n) * self.size for v, n in zip(p, NECK))

    def _at(self, u, y, w, f, b, grow):
        s, c = math.sin(2 * math.pi * u), -math.cos(2 * math.pi * u)
        if self.power > 4:                                  # a box: the same way out, further to the corners
            far = (abs(s) ** self.power + abs(c) ** self.power) ** (-1 / self.power)
            s, c = s * far, c * far
        else:
            s, c = _pow(s, self.power), _pow(c, self.power)
        ribs = 1 - .05 * abs(math.sin(math.pi * 8 * u)) if self.kind == "pumpkin" else 1
        return (s * (w + grow) * ribs, y, MIDDLE + c * ((f - MIDDLE if c > 0 else MIDDLE - b) + grow) * ribs)

    def at(self, u, y, grow=0.0):
        """grow: this far outside the skin; above the crown it closes over."""
        w, f, b = _curve(self.curve, min(y, self.top))
        up = max(0.0, (y - (self.top - .05)) / .05)         # near the crown the way out is up
        x = self._at(u, y, w, f, b, grow)
        return self.grown((x[0], x[1] + grow * min(1, up), x[2]))

    def cap(self, low, grow, rows=6, around=16, start=0.0, end=1.0):
        """Rows of points from the crown down to low(u): hair, hats, helmets."""
        out = []
        for i in range(rows + 1):
            t = i / rows
            row = []
            for j in range(around if (start, end) == (0.0, 1.0) else around + 1):
                u = start + (end - start) * j / around
                bottom = low(u)
                y = self.top - (self.top - bottom) * (1 - math.cos(t * math.pi / 2)) if t < 1 else bottom
                w, f, b = _curve(self.curve, y)
                wide = min(1.0, t * 2.2)
                g = grow(u, y) if callable(grow) else grow
                p = self._at(u, y, max(w, .0), f, b, g * wide)
                row.append(self.grown((p[0], y + g * (1 - t) ** .5, p[2])))
            out.append(row)
        return out


def _front(u):
    """1 at the face, 0 at the ears and behind."""
    return max(0.0, math.cos(2 * math.pi * (u - .5)))


def draw_head(m, h, spec):
    kind, area = spec["head"], m.area(HEAD)
    around = 20 if kind != "robot" and kind != "block" else 24
    rows = [[h.grown(h._at(j / around, y, w, f, b, 0)) for j in range(around)] for y, w, f, b in h.rows]
    top, low = h.top, h.low
    heights = [r[0] for r in h.rows]
    m.grid(rows, lambda a, b: area(a, (top - heights[round(b * (len(heights) - 1))]) / (top - low)), 4, flat=False, closed=True)
    skin, dark = m.swatch(spec["skin"], "skin"), m.swatch(shade(rgb(spec["skin"]), .55), "skin")
    neck = spec["skin"] if kind not in ("robot",) else "#50565c"
    thin = .8 if kind in ("skull", "alien", "robot") else 1
    r = (.050 + .012 * spec["weight"] + .012 * spec["muscle"]) * thin
    m.tube([(0, .545, .012), (0, .50, .012), (0, .46, .004), (0, .40, -.004)], [r, r, r * 1.12, r * 1.5], m.swatch(neck, "skin"), [4, 4, 3, 3], 10, solid=False)
    for s in (1, -1):
        def on(u, y, out=0.0):
            return h.at(.5 - s * u, y, out)
        if kind in ("oval", "round", "square", "long"):
            c = on(.245, .602, .004)
            m.ball(c, (.011 * h.size, .026 * h.size, .017 * h.size), skin, 4, 6, 4)
        elif kind == "robot":
            c = on(.25, .615, .008)
            m.tube([c, _add(c, (s * .022 * h.size, 0, 0))], .026 * h.size, m.swatch("#5a626a", "metal"), 4, 10)
        elif kind == "cat":
            tip = on(.17, .735, .058)
            m.grid([[on(.10, .722, 0), on(.17, .725, -.022), on(.225, .69, .002), on(.17, .70, .02)], [tip] * 4], skin, 4, closed=True, solid=True)
        elif kind == "bear":
            m.ball(on(.17, .715, .016), (.030 * h.size, .030 * h.size, .014 * h.size), skin, 4, 8, 5)
            m.ball(on(.165, .712, .024), (.018 * h.size, .018 * h.size, .012 * h.size), dark, 4, 8, 4)
        elif kind == "dog":
            top_, tip = on(.21, .705, .006), on(.25, .57, .022)
            m.tube([top_, _add(_mix3(top_, tip, .45), (s * .018, 0, 0)), tip], [.018 * h.size, .034 * h.size, .016 * h.size], dark, 4, 8, squash=.4, up=(s, 0, 0))
        elif kind == "pig":
            tip = on(.15, .725, .04)
            m.grid([[on(.09, .718, 0), on(.15, .72, -.016), on(.21, .69, .002), on(.15, .69, .014)], [tip] * 4], skin, 4, closed=True, solid=True)
        elif kind == "frog":
            c = on(.125, .690, .010)
            m.ball(c, .034 * h.size, skin, 4, 10, 6)
            m.ball(_add(c, (0, .004, .013 * h.size)), .027 * h.size, m.swatch("#f0ecd8", "smooth"), 4, 10, 6)
            m.ball(_add(c, (0, .006, .032 * h.size)), (.012 * h.size, .014 * h.size, .010 * h.size), m.swatch("#141414", "smooth"), 4, 8, 4)
    nose = spec["nose"]
    front = lambda y, out=0.0: h.at(.5, y, out)
    if kind in ("cat", "dog", "bear", "pig"):
        long_ = {"cat": .022, "dog": .062, "bear": .042, "pig": .034}[kind]
        wide = {"cat": .034, "dog": .032, "bear": .034, "pig": .030}[kind] * h.size
        light = m.swatch(shade(rgb(spec["skin"]), 1.35 if kind != "pig" else .92), "skin")
        a, b = front(.556, -.02), front(.552, long_)
        m.tube([a, _mix3(a, b, .6), b], [wide * 1.1, wide, wide * (.72 if kind != "pig" else .95)], light, 4, 10, squash=.78)
        if kind == "pig":
            for s in (1, -1):
                m.ball(_add(b, (s * .011 * h.size, 0, .001)), (.006 * h.size, .010 * h.size, .003), dark, 4, 6, 4)
        else:
            m.ball(_add(b, (0, .014 * h.size, -.002)), (.013 * h.size, .010 * h.size, .009 * h.size), m.swatch("#1c1614", "smooth"), 4, 8, 5)
    elif kind == "robot":
        a = front(.74, -.09)
        m.tube([a, _add(a, (0, .06 * h.size, 0))], .005, m.swatch("#5a626a", "metal"), 4, 6)
        m.ball(_add(a, (0, .066 * h.size, 0)), .014 * h.size, m.swatch(spec["eye"], "glow"), 4, 8, 5)
    elif kind == "pumpkin":
        a = front(.735, -.11)
        m.tube([a, _add(a, (.004, .024 * h.size, .003)), _add(a, (.018 * h.size, .046 * h.size, .006))], [.017 * h.size, .012 * h.size, .013 * h.size], m.swatch("#4a6a2a", "wood"), 4, 7)
    elif nose == "clown":
        m.ball(front(.578, .012), .021 * h.size, m.swatch("#e02020", "smooth"), 4, 10, 6)
    elif nose != "none":
        k = {"small": .72, "normal": 1.0, "big": 1.45}[nose] * h.size
        ridge, tip = front(.612, -.004), _add(front(.577, .0), (0, 0, .015 * k))
        low_ = front(.568, -.004)
        rows = [[_add(ridge, (-.005 * k, 0, 0)), _add(ridge, (0, 0, .003 * k)), _add(ridge, (.005 * k, 0, 0))], [_add(tip, (-.012 * k, .002, -.014 * k)), tip, _add(tip, (.012 * k, .002, -.014 * k))],
                [_add(low_, (-.012 * k, 0, 0)), _add(low_, (0, -.001, .006 * k)), _add(low_, (.012 * k, 0, 0))]]
        m.grid(rows, skin, 4)


def _mix3(a, b, t):
    return tuple(_mix(x, y, t) for x, y in zip(a, b))


HIDES_HAIR = {"race", "space", "knight"}                    # nothing of the hair can be seen
FLAT_HAIR = {"cap", "backcap", "beanie", "open", "cowboy", "wizard", "top", "viking", "pirate", "chef", "hard", "santa", "bandana"}      # what stands up is under the hat


def draw_hair(m, h, spec):
    style, uv, hat = spec["hair"], m.swatch(spec["hairColor"], "hair"), spec["hat"]
    if style in ("none", "buzz") or hat in HIDES_HAIR:
        style = "none"
    flat = hat in FLAT_HAIR
    if style != "none":
        if style in ("mohawk", "spikes", "afro", "swept") and flat:
            style = "short"
        line = lambda u: _mix(.560, .700, _front(u) ** .7) if style != "bob" else _mix(.528, .704, min(1, _front(u) * 1.25) ** 1.5)
        grow = .006 if flat else .013
        if style == "mohawk":
            left, right, ridge = [], [], []
            for i in range(9):
                a = math.radians(_mix(38, -118, i / 8))     # round the middle of the head, from the forehead to the neck
                out = (0, math.cos(a), math.sin(a))
                skin = _add((0, .628, -.002), out, .098 if a > 0 else .100)
                high = .062 * math.sin(math.pi * (.12 + .84 * i / 8)) ** .7 * (1.12 if i % 2 else .88)
                left.append(h.grown(_add(skin, (-.017, 0, 0))))
                right.append(h.grown(_add(skin, (.017, 0, 0))))
                ridge.append(h.grown(_add(skin, out, high)))
            m.grid([[a, b, c] for a, b, c in zip(left, ridge, right)], uv, 4, closed=True, solid=True)
        elif style == "afro":
            m.ball(h.grown((0, .672, -.012)), (.128 * h.size, .112 * h.size, .112 * h.size), uv, 4, 14, 9)
        else:
            m.grid(h.cap(line, grow, 6, 18), uv, 4, closed=True)
        if style == "swept":
            for i in range(5):
                x = (i - 2) * .022
                a, b = h.grown((x, .712, .066 - abs(x))), h.grown((x * 1.1, .762 - abs(x) * .5, .055 - abs(x)))
                m.tube([a, b, h.grown((x, .752, -.01))], [.017 * h.size, .020 * h.size, .008 * h.size], uv, 4, 7)
        elif style == "spikes":
            for ring, count, y, out in ((0, 1, .735, .055), (1, 7, .712, .052), (2, 9, .675, .045)):
                for i in range(count):
                    u = (i + .5 * ring) / count
                    if ring == 2 and _front(u) > .55:
                        continue
                    c = h.at(u, y, .004) if ring else h.grown((0, .738, 0))
                    way = _unit(_sub(c, h.grown((0, .62, 0))))
                    side = _unit(_cross(way, (0, .1, 1)))
                    other = _cross(way, side)
                    r = .021 * h.size
                    m.grid([[_add(_add(c, side, r * math.cos(k * math.pi / 2)), other, r * math.sin(k * math.pi / 2)) for k in range(4)], [_add(c, way, out * h.size)] * 4], uv, 4, closed=True, solid=True)
        elif style == "long":
            rows = []
            for i in range(6):
                t = i / 5
                y = .665 - t * .27
                rows.append([h.grown((math.sin(a) * _mix(.092, .105, t), y, MIDDLE - math.cos(a) * _mix(.092, .088, t) - .004 * i)) for a in [math.pi * (k / 8 - .5) * 1.12 for k in range(9)]])
            m.sheet([list(reversed(r)) for r in rows], uv, [4, 4, 4, 4, 3, 3], .018)
        elif style == "tail":
            a = h.at(0, .668, .012)
            m.tube([a, _add(a, (0, .012, -.035)), _add(a, (0, -.04, -.062)), _add(a, (0, -.13, -.058)), _add(a, (0, -.19, -.045))], [.014, .024, .027, .021, .005], uv, [4, 4, 4, 4, 3], 8)
            m.tube([_add(a, (0, .004, -.012)), _add(a, (0, .009, -.026))], .020, m.swatch(spec["topTrim"]), 4, 8)
        elif style == "pigtails":
            for s in (1, -1):
                a = h.at(.5 - s * .29, .655, .010)
                m.tube([a, _add(a, (s * .034, .006, -.004)), _add(a, (s * .054, -.05, -.004)), _add(a, (s * .050, -.125, .0))], [.013, .024, .026, .005], uv, 4, 8)
                m.tube([_add(a, (s * .010, .002, 0)), _add(a, (s * .022, .004, 0))], .019, m.swatch(spec["topTrim"]), 4, 8)
    beard = spec["beard"]
    if beard in ("moustache", "goatee", "full", "long") and hat not in ("space",):
        y = .553
        for s in (1, -1):
            a, b = h.at(.5 - s * .012, y, .005), h.at(.5 - s * .085, y - .013, .004)
            m.tube([a, _mix3(h.at(.5 - s * .05, y - .001, .010), a, .1), b], [.0085 * h.size, .0095 * h.size, .003], uv, 4, 6)
    if beard == "goatee":
        a = h.at(.5, .515, .002)
        m.tube([_add(a, (0, .012, -.006)), a, _add(a, (0, -.045 * h.size, -.004))], [.020 * h.size, .021 * h.size, .004], uv, 4, 8, squash=.7)
    if beard in ("full", "long"):
        rows = []
        for i, (y, out) in enumerate(((.590, .002), (.562, .012), (.532, .016), (.505, .014))):
            rows.append([h.at(u, y - (.022 if abs(u - .5) < .075 and i == 0 else 0), out if .27 < u < .73 else 0) for u in [.255 + .49 * k / 14 for k in range(15)]])
            if i == 0:                                      # the mouth stays free
                rows[0] = [h.at(u, _mix(.540, .600, min(1, abs(u - .5) / .17)), .001 if .27 < u < .73 else 0) for u in [.255 + .49 * k / 14 for k in range(15)]]
        ends = [h.grown((p[0] * .1, .468 if beard == "full" else .455, .060)) for p in rows[-1]]
        m.grid(rows + [[_add(_mix3(p, e, .45), (0, -.010, .0)) for p, e in zip(rows[-1], ends)], ends], uv, 4, flip=_outward(rows, h))
    if beard == "long":
        c = h.grown((0, .515, .078))
        m.tube([c, _add(c, (0, -.07, .022)), _add(c, (0, -.16, .036)), _add(c, (0, -.25, .036))], [.052 * h.size, .054 * h.size, .036, .004], uv, [4, 4, 4, 4], 10, squash=.55, up=(0, 0, 1))


def _outward(rows, h):
    a, b, c = rows[1][7], rows[1][8], rows[2][7]
    return _cross(_sub(b, a), _sub(c, a))[2] < 0


def _ring(h, y, wide, deep, middle=MIDDLE, sides=20, lift=None):
    return [h.grown((math.sin(2 * math.pi * k / sides) * wide, y + (lift(k / sides) if lift else 0), middle - math.cos(2 * math.pi * k / sides) * deep)) for k in range(sides)]


def draw_hat(m, h, spec):
    style = spec["hat"]
    if style == "none":
        return
    main, trim = m.swatch(spec["hatColor"], "smooth" if style in ("race", "open", "hard", "space") else "metal" if style in ("viking", "knight") else "cloth"), m.swatch(spec["hatTrim"], "smooth")
    dark = m.swatch(shade(rgb(spec["hatColor"]), .45), "cloth")
    wide = max(w for _, w, _, _ in h.rows) - .077          # hats stretch over a wider head
    lift = h.top - .742
    y = lambda v: v + lift
    if style in ("race", "open", "hard", "viking", "knight", "space"):
        low = {"race": lambda u: _mix(.505, .505, _front(u)), "open": lambda u: _mix(.565, .682, min(1, _front(u) * 2)), "hard": lambda u: .672, "viking": lambda u: .668, "knight": lambda u: .500, "space": lambda u: .475}[style]
        grow = {"race": .030, "open": .026, "hard": .024, "viking": .014, "knight": .020, "space": .055}[style]
        if style in ("race", "knight", "space"):            # a window in front
            half, high, base = {"race": (.155, .655, .580), "knight": (.150, .628, .600), "space": (.185, .700, .545)}[style]
            edge = lambda u: abs(u - .5) < half
            around = 24
            dome = 6                                        # rows from the top to the window's upper edge
            levels = [None] * dome + [high, (high + base) / 2, base, .545 if base > .56 else .51, low(0)]

            def place(u, i, out=0.0):                       # the shell's surface in row i
                g = grow + out
                if i >= dome:
                    w, f, b = _curve(h.curve, levels[i])
                    return h.grown(h._at(u, levels[i], w, f, b, g))
                a = math.pi / 2 * i / dome
                w, f, b = _curve(h.curve, high)
                p = h._at(u, high, w, f, b, g)
                k = math.sin(a) ** .9
                return h.grown((p[0] * k, high + (h.top + g - high) * math.cos(a), MIDDLE - .006 * math.cos(a) + (p[2] - MIDDLE) * k))
            rows = [[place(j / around, i) for j in range(around)] for i in range(len(levels))]
            out = lambda i, a=2: _outwards_from(rows[i][a], rows[i][a + 1], _add(rows[i][a], (0, -.01, 0)), h)
            m.grid(rows[:dome + 1], main, 4, closed=True, flip=out(dome))
            m.grid(rows[dome + 2:], main, 4, closed=True, flip=out(dome + 2))
            beside = [j for j in range(around + 1) if abs(j / around - .5) >= half - .5 / around]
            for run in ([j for j in beside if j <= around / 2], [j for j in beside if j >= around / 2]):
                m.grid([[rows[i][j % around] for j in run] for i in (dome, dome + 1, dome + 2)], main, 4, flip=out(dome, run[0] % around))
            if style == "race":
                chin = [[h.at(u, v, grow + out * _front(u) ** 2) for u in [.5 + .2 * (k / 10 - .5) * 2 for k in range(11)]] for v, out in ((.580, .004), (.565, .040), (.535, .044), (.508, .020), (.505, .0))]
                m.grid(chin, trim, 4, flip=_outwards_from(chin[1][5], chin[1][6], chin[2][5], h))
                peak = [[h.at(u, .682 + .022 * _front(u), grow - .006) for u in [.5 + .20 * (k / 8 - .5) * 2 for k in range(9)]]]
                peak.append([_add(p, (0, .020, .095 * h.size * (1 - (abs(k - 4) / 4) ** 2 * .55))) for k, p in enumerate(peak[0])])
                m.sheet(peak, trim, 4, .008)
                for middle, end in ((0, len(levels) - 1), (.5, dome - 1)):      # a stripe over the top, behind and in front
                    stripe = [[place(middle + d, i, .003) for d in (-.04, 0, .04)] for i in range(1, end + 1)]
                    m.grid(stripe, trim, 4, flip=_outwards_from(stripe[1][0], stripe[1][1], stripe[2][0], h))
            elif style == "knight":
                for k in range(5):
                    a = h.at(.5 + (k - 2) * .035, .565, grow + .002)
                    m.box(a, (.005, .035, .006), m.swatch("#1a1c1e", "smooth"), 4)
                a, b = h.grown((0, h.top + .010, .03)), h.grown((0, h.top + .012, -.07))
                m.tube([a, _add(_mix3(a, b, .5), (0, .075, .0)), _add(b, (0, .055, -.045)), _add(b, (0, -.03, -.085))], [.012, .026, .024, .006], trim, 4, 8)
                m.tube([h.at(.5, .640, grow + .004), h.at(.5, .515, grow + .006)], .006, main, 4, 6)
            else:
                ring = [[h.at(u, v, grow + .004) for u in [j / 24 for j in range(24)]] for v in (.492, .470)]
                m.grid(ring, trim, 4, closed=True)
                for s in (1, -1):
                    c = h.at(.5 - s * .25, .62, grow)
                    m.tube([c, _add(c, (s * .016, 0, 0))], .026 * h.size, trim, 4, 10)
        else:
            m.grid(h.cap(low, grow, 6, 20), main, 4, closed=True)
            if style == "open":
                m.sheet([[h.at(u, .680, grow - .004) for u in [.33 + .34 * k / 8 for k in range(9)]], [_add(h.at(u, .690, grow - .004), (0, .004, .055 * h.size * _front(u))) for u in [.33 + .34 * k / 8 for k in range(9)]]], trim, 4, .006)
            elif style == "hard":
                m.sheet([_front_first(_ring(h, .674, .098 + wide, .118, .014)), _front_first(_ring(h, .668, .112 + wide, .136, .022))], main, 4, .005)
                for x in (-.02, 0, .02):
                    m.tube([h.grown((x, .735, .070)), h.grown((x, h.top + .026, .01)), h.grown((x, .728, -.055))], .006, main, 4, 6)
            elif style == "viking":
                m.tube(_ring(h, .672, .096 + wide, .115, .012) + [_ring(h, .672, .096 + wide, .115, .012)[0]], .008, trim, 4, 6, solid=False)
                for s in (1, -1):
                    c = h.at(.5 - s * .25, .70, .010)
                    m.tube([c, _add(c, (s * .045, .010, 0)), _add(c, (s * .070, .050, .004)), _add(c, (s * .066, .098, .010))], [.021, .019, .013, .002], m.swatch("#e8dcc0", "smooth"), 4, 8)
        return
    if style in ("cap", "backcap"):
        s = 1 if style == "cap" else -1
        m.grid(h.cap(lambda u: .668 if s > 0 else _mix(.655, .675, _front(u)), .012, 6, 18), main, 4, closed=True)
        m.ball(h.grown((0, h.top + .012, 0)), .007, trim, 4, 6, 4)
        us = [(.5 if s > 0 else 0) + .36 * (k / 8 - .5) for k in range(9)]
        rows = [[h.at(u, .674, .010) for u in us], [_add(h.at(u, .670, .010), (0, -.002, s * .040 * h.size * _front(u if s > 0 else u + .5))) for u in us], [_add(h.at(u, .661, .008), (0, -.004, s * .080 * h.size * _front(u if s > 0 else u + .5) ** .8)) for u in us]]
        m.sheet(rows, trim, 4, .005)
    elif style == "beanie":
        m.grid(h.cap(lambda u: .672, .017, 6, 18), main, 4, closed=True)
        m.grid([[h.at(j / 18, v, g) for j in range(18)] for v, g in ((.700, .018), (.698, .024), (.664, .025), (.660, .014))], trim, 4, closed=True)
        m.ball(h.grown((0, h.top + .030, -.004)), .022 * h.size, trim, 4, 8, 6)
    elif style in ("cowboy", "wizard", "top", "pirate"):
        flap = {"cowboy": lambda t: .040 * abs(math.sin(2 * math.pi * t)) ** 1.5 - .006, "wizard": lambda t: -.010 * abs(math.sin(2 * math.pi * t)), "top": lambda t: .008 * abs(math.sin(2 * math.pi * t)), "pirate": lambda t: .0}[style]
        brim = {"cowboy": (.165, .175), "wizard": (.175, .185), "top": (.125, .145), "pirate": (.10, .12)}[style]
        base = y(.690)
        inner = _ring(h, base, .083 + wide, .100, .010)
        if style != "pirate":
            m.sheet([_front_first(inner), _front_first(_ring(h, base, brim[0] + wide, brim[1], .012, lift=lambda t: flap(t)))], main, 4, .005)
        crown = {"cowboy": ((base, .083, .100), (base + .045, .076, .092), (base + .082, .066, .082), (base + .092, .040, .060), (base + .080, .010, .030)),
                 "wizard": ((base, .083, .100), (base + .07, .062, .072), (base + .15, .040, .044), (base + .23, .019, .020), (base + .29, .002, .002)),
                 "top": ((base, .083, .100), (base + .03, .080, .097), (base + .14, .088, .104), (base + .145, .080, .095), (base + .145, .01, .01)),
                 "pirate": ((base - .012, .086, .104), (base + .03, .080, .096), (base + .06, .055, .066), (base + .066, .01, .01))}[style]
        bend = (lambda t: (.0, .0, -.075 * t * t)) if style == "wizard" else (lambda t: (0, 0, 0))
        m.grid([[_add(p, bend(i / (len(crown) - 1))) for p in _ring(h, v, w + wide * (1 if i < 2 else .4), d, .010)] for i, (v, w, d) in enumerate(crown)], main, 4, closed=True)
        if style != "pirate":
            m.grid([_ring(h, base + .001, .0855 + wide, .1025, .010), _ring(h, base + .024, (.0815 if style == "cowboy" else .0785 if style == "wizard" else .083) + wide, .0985 if style != "wizard" else .094, .010)], trim, 4, closed=True)
        else:
            for a0, a1 in ((.02, .48), (.52, .98)):         # the brim turned up in front and behind
                us = [(a0 + (a1 - a0) * k / 10) + .25 for k in range(11)]
                low_ = [h.grown((math.sin(2 * math.pi * u) * (.092 + wide), base - .008, .010 - math.cos(2 * math.pi * u) * .110)) for u in us]
                high = [h.grown((math.sin(2 * math.pi * u) * (.150 + wide), base + .012 + .085 * math.sin(math.pi * k / 10) ** .8, .010 - math.cos(2 * math.pi * u) * .128)) for k, u in enumerate(us)]
                m.sheet([low_, high], main, 4, .006)
                m.tube(high, .005, trim, 4, 6)
            m.ball(h.grown((0, base + .045, .137)), (.016, .017, .006), m.swatch("#f0ece0", "smooth"), 4, 8, 5)
    elif style == "crown":
        low_, high = _ring(h, y(.690), .088 + wide, .104, .010, 20), _ring(h, y(.725), .092 + wide, .108, .010, 20)
        points = _ring(h, y(.725), .096 + wide, .112, .010, 20, lift=lambda t: .034 if round(t * 20) % 2 else 0)
        gold = m.swatch(spec["hatColor"], "metal")
        m.sheet([_front_first(points), _front_first(high), _front_first(low_)], gold, 4, .005)
        for k in range(0, 20, 4):
            m.ball(_mix3(low_[k], high[k], .5), .008, trim, 4, 6, 4)
    elif style == "chef":
        m.grid([_ring(h, v, w + wide, d, .010) for v, w, d in ((y(.682), .086, .103), (y(.75), .084, .100))], main, 4, closed=True)
        m.ball(h.grown((0, y(.790), .005)), (.112 * h.size, .056 * h.size, .118 * h.size), main, 4, 14, 7)
    elif style in ("santa", "party"):
        base = y(.692)
        if style == "party":
            m.grid([_ring(h, base + .035 + .15 * t, .052 * (1 - t) + .002, .052 * (1 - t) + .002, .0, 14) for t in (0, .33, .66, 1)], m.swatch(spec["hatColor"], "stripes"), 4, closed=True)
            m.ball(h.grown((0, base + .187, 0)), .017, trim, 4, 8, 5)
        else:
            path = [h.grown(p) for p in ((0, base, .010), (0, base + .06, .0), (0, base + .105, -.035), (.02, base + .09, -.095), (.035, base + .02, -.130))]
            m.tube(path, [.094 * h.size, .076 * h.size, .050 * h.size, .026 * h.size, .012], main, 4, 14, up=(1, 0, 0))
            m.ball(path[-1], .024, trim, 4, 8, 6)
            m.tube(_ring(h, base - .006, .088 + wide, .104, .010) + [_ring(h, base - .006, .088 + wide, .104, .010)[0]], .017, trim, 4, 8, solid=False)
    elif style == "bandana":
        m.grid(h.cap(lambda u: .664, .010, 6, 18), main, 4, closed=True)
        m.grid([[h.at(j / 18, v, .013) for j in range(18)] for v in (.688, .660)], trim, 4, closed=True)
        a = h.at(0, .672, .012)
        for s in (1, -1):
            m.sheet([[_add(a, (s * .004 - .010, 0, 0)), _add(a, (s * .004 + .010, 0, 0))], [_add(a, (s * .030 - .013, -.085, -.030)), _add(a, (s * .030 + .013, -.090, -.030))]], trim, 4, .003)


def _front_first(ring):
    """A ring as an open row that comes back to its start, for sheet()."""
    return list(reversed(ring)) + [ring[-1]]


def _outwards_from(a, b, c, h):
    """Whether a face a, b, c looks at the middle of the head (and must be turned)."""
    n = _cross(_sub(b, a), _sub(c, a))
    return _dot(n, _sub(a, h.grown((0, .61, MIDDLE)))) < 0


def draw_eyewear(m, h, spec):
    style = spec["eyewear"]
    if style in ("none", "mask"):
        return
    black, helmet = m.swatch("#17181a", "smooth"), spec["hat"] in ("race", "open")
    if style == "goggles":
        us = [.5 + .36 * (k / 12 - .5) for k in range(13)]
        for y0, y1, out, uv in ((.648, .586, .012, m.swatch(spec["hatTrim"], "smooth")), (.640, .594, .0165, m.swatch("#e08a20", "glass"))):
            span = us if out < .013 else us[1:-1]
            rows = [[h.at(u, y0 + .003, 0) for u in span], [h.at(u, y0, out) for u in span], [h.at(u, y1 + (.010 if abs(u - .5) < .02 else 0), out) for u in span], [h.at(u, y1 - .003, 0) for u in span]]
            m.grid(rows, uv, 4, flip=_outwards_from(rows[1][6], rows[1][7], rows[2][6], h))
        rows = [[h.at(j / 20, v, .034 if helmet else .012 if spec["hair"] == "none" else .018) for j in range(-7, 8)] for v in (.632, .606)]
        m.grid(rows, black, 4, flip=_outwards_from(rows[0][7], rows[0][8], rows[1][7], h))
        return
    for s in (1, -1):
        if style == "patch" and s < 0:
            continue
        c, side = h.at(.5 - s * .078, .616, .010), h.at(.5 - s * .235, .620, .004)
        size = (.021 * h.size, (.015 if style == "shades" else .018) * h.size, .004)
        turn = s * .42
        if style == "round":
            ring = [_add(c, (math.cos(turn) * math.cos(a) * size[0], math.sin(a) * size[1] * 1.05, -math.sin(abs(turn)) * s * math.cos(a) * size[0])) for a in [2 * math.pi * k / 12 for k in range(13)]]
            m.tube(ring, .0024, m.swatch("#c8a040", "metal"), 4, 5, solid=False)
        else:
            rows = [[_add(c, (math.cos(turn) * dx * size[0], dy * size[1], -math.sin(abs(turn)) * s * dx * size[0] + dz)) for dx, dy in ((-1, .9), (0, 1), (1, .9), (1.05, 0), (.7, -.9), (-.0, -1), (-.8, -.9), (-1.05, 0))] for dz in (.004, -.006)]
            m.grid(rows, m.swatch("#17181a", "glass") if style == "shades" else black, 4, closed=True, solid=True)
        if style != "patch":
            m.tube([_add(c, (s * size[0] * .95, .006, -.008)), side], .003, black if style == "shades" else m.swatch("#c8a040", "metal"), 4, 5)
    if style == "patch":
        band = [h.at(j / 20, .655 - .034 * math.sin(2 * math.pi * (j / 20 - .25)) * 1.0, .006 if spec["hair"] == "none" else .012) for j in range(21)]
        m.tube(band, .003, black, 4, 5, solid=False)
    else:
        m.tube([h.at(.462, .620, .013), h.at(.5, .624, .013), h.at(.538, .620, .013)], .0028, black if style == "shades" else m.swatch("#c8a040", "metal"), 4, 5)


# ---- the body ------------------------------------------------------------------------------------------------------------------
SLEEVES = {"tee": .40, "tank": 0, "long": 1, "jersey": 1, "jacket": 1, "hoodie": 1, "suit": 1, "vest": 1, "overalls": .40, "robe": 1, "armor": 1, "space": 1, "bare": 0}
LOOSE = {"tee": .006, "tank": .003, "long": .005, "jersey": .010, "jacket": .015, "hoodie": .017, "suit": .011, "vest": .010, "overalls": .012, "robe": .018, "armor": .016, "space": .030, "bare": 0}
TROUSERS = {"pants": (1, .008), "jeans": (1, .010), "race": (1, .016), "shorts": (.44, .018), "skirt": (0, 0), "long": (0, 0), "armor": (1, .012)}


def body_rows(spec):
    """(height, half width, forward, back) of the trunk, from the neck down."""
    fat, muscle, broad, hip, bust = spec["weight"], spec["muscle"], spec["shoulders"], spec["hips"], spec["bust"]
    big, thin = max(0, fat), max(0, -fat)
    k = lambda v, w: v * (1 + .10 * fat) + w * big - .006 * thin
    s = 1 + .13 * broad + .09 * muscle
    belly = .085 * big ** 1.4
    waist = 1 - .13 * bust - .10 * max(0, hip) - .05 * muscle * (1 - big)
    chest = .020 * muscle
    return [(.462, .066, .060, -.062), (.446, .098 * s, .066, -.076), (.420, .146 * s, .078 + chest * .5, -.090), (.375, k(.162, .02) * s, .096 + chest + .016 * bust, -.104 - chest * .4),
            (.320, k(.160, .03) * (1 + .5 * (s - 1)), .106 + chest + .050 * bust + belly * .35, -.104), (.265, k(.152, .04), .100 + chest * .5 + .022 * bust + belly * .7, -.098), (.190, k(.142, .06) * waist, .094 + belly, -.090 - .01 * big),
            (.115, k(.140, .07) * waist, .095 + belly * 1.05, -.090 - .015 * big), (.045, k(.152, .06) * (1 + .10 * hip), .100 + belly * .85, -.100 - .02 * big), (-.020, k(.162, .05) * (1 + .15 * hip), .100 + belly * .45, -.112 - .02 * big - .012 * hip),
            (-.085, k(.160, .04) * (1 + .15 * hip), .090, -.108 - .02 * big), (-.135, .110, .066, -.084), (-.155, .030, .02, -.03)]


def _trunk_bone(y):
    return 3 if y > .36 else 2 if y > .22 else 1 if y > .035 else 0


def _around(row, grow, sides, power=2.3):
    y, w, f, b = row
    return [(_pow(math.sin(2 * math.pi * k / sides), power) * (w + grow), y, _pow(-math.cos(2 * math.pi * k / sides), power) * ((f if math.cos(2 * math.pi * k / sides) < 0 else -b) + grow)) for k in range(sides)]


def on_body(spec, u, y, out=0.0):
    """A place on the clothes: u as on the head."""
    rows = sorted(body_rows(spec), key=lambda r: r[0])
    w, f, b = _curve(rows, y)
    grow = LOOSE[spec["top"]] + out
    s, c = _pow(math.sin(2 * math.pi * u), 2.3), _pow(-math.cos(2 * math.pi * u), 2.3)
    return (s * (w + grow), y, c * ((f if c > 0 else -b) + grow))


def draw_body(m, spec):
    top, loose = spec["top"], LOOSE[spec["top"]]
    rows, area, sides = body_rows(spec), m.area(TORSO), 20
    high, low = rows[0][0], rows[-1][0]
    hem = [r[0] for r in rows]
    points = [_around(r, loose if r[0] > -.1 else loose * .4, sides) for r in rows]
    m.grid(points, lambda a, b: area(a, (high - hem[round(b * (len(hem) - 1))]) / (high - low)), [_trunk_bone(r[0]) for r in rows], closed=True, solid=True)
    fat, muscle = spec["weight"], spec["muscle"]
    arm = 1 + .22 * fat + .42 * muscle
    sleeve, wide = SLEEVES[top], {"robe": .045, "space": .012, "hoodie": .006}.get(top, 0)
    arms, legs = m.area(ARM), m.area(LEG)
    for s, (collar, upper, fore, wrist, hand) in ((1, (21, 16, 17, 18, 19)), (-1, (13, 8, 9, 10, 11))):
        # x, thickness, how much the muscles do, bone
        stops = [(.095, .044, .5, collar), (.140, .054, .8, collar), (.185, .055, 1, upper), (.240, .053, 1.15, upper), (.320, .047, 1, upper), (.385, .042, .6, upper), (.420, .042, .6, fore), (.480, .044, .9, fore), (.560, .038, .6, fore), (.640, .031, .2, fore), (.668, .030, .1, wrist)]
        rows, places = [], []
        for x, r, how, bone in stops:
            t = (x - .095) / (.668 - .095)
            cloth = loose * (.8 if x > .15 else .5) if t <= sleeve + .02 and sleeve else 0
            r = r * (1 + (arm - 1) * how) + cloth + wide * max(0, t - .35) ** 1.3
            y = .4171 + (.4092 - .4171) * min(1, (x - .15) / .25) if x < .4 else .4092 - .0063 * (x - .4) / .26
            rows.append(([(s * x, y - r * math.cos(2 * math.pi * k / 10), -.014 + s * r * math.sin(2 * math.pi * k / 10)) for k in range(10)], bone))
            places.append(t)
        if 0 < sleeve < 1:                                  # the sleeve's end: a step
            for i, t in enumerate(places):
                if t > sleeve + .02:
                    x = .095 + .573 * (sleeve + .02)
                    r = .047 * arm
                    for grow, at in ((0, t), (loose + .006, sleeve + .015)):
                        rows.insert(i, ([(s * x, .411 - (r + grow) * math.cos(2 * math.pi * k / 10), -.014 + s * (r + grow) * math.sin(2 * math.pi * k / 10)) for k in range(10)], upper))
                        places.insert(i, at)
                    break
        m.grid([r for r, _ in rows], lambda a, b, places=places: arms(a, places[round(b * (len(places) - 1))]), [b for _, b in rows], closed=True, solid=True)
        draw_hand(m, spec, s, wrist, hand)
        # legs
        length, extra = TROUSERS[spec["bottom"]]
        hip, thigh, shin, foot = (0, 23, 24, 25) if s > 0 else (0, 27, 28, 29)
        leg = 1 + .24 * fat + .20 * muscle
        stops = [(-.045, .066, 1, .078, .0, hip), (-.090, .080, 1, .084, -.002, thigh), (-.170, .081, 1, .086, -.003, thigh), (-.290, .073, 1, .079, -.004, thigh), (-.400, .062, .7, .070, -.005, thigh), (-.460, .057, .5, .066, -.004, thigh),
                 (-.515, .055, .5, .064, -.008, shin), (-.590, .057, 1, .066, -.022, shin), (-.680, .053, .9, .069, -.038, shin), (-.800, .042, .4, .072, -.058, shin), (-.905, .037, .2, .075, -.074, shin), (-.960, .037, .1, .076, -.080, foot)]
        rows, places = [], []
        for y, r, how, x, z, bone in stops:
            t = (-.045 - y) / .915
            r = r * (1 + (leg - 1) * how) + (extra * (1 if t < .8 else .8) if t <= length + .02 and length else 0)
            rows.append(([(s * x + r * math.sin(2 * math.pi * k / 10), y, z - r * math.cos(2 * math.pi * k / 10)) for k in range(10)], bone))
            places.append(t)
        if 0 < length < 1:
            for i, t in enumerate(places):
                if t > length + .02:
                    y, x, r = -.045 - .915 * (length + .02), .068, .058 * leg
                    for grow, at in ((0, t), (extra + .010, length + .015)):
                        rows.insert(i, ([(s * x + (r + grow) * math.sin(2 * math.pi * k / 10), y, -.004 - (r + grow) * math.cos(2 * math.pi * k / 10)) for k in range(10)], thigh))
                        places.insert(i, at)
                    break
        m.grid([r for r, _ in rows], lambda a, b, places=places: legs(a, min(1, places[round(b * (len(places) - 1))])), [b for _, b in rows], closed=True, solid=True)
        draw_shoe(m, spec, s, shin, foot)
    if spec["bottom"] in ("skirt", "long") or top == "robe":
        long_ = -.92 if spec["bottom"] == "long" or top == "robe" else -.36
        drape, stops, sides = m.area(DRAPE), [], 20
        big = spec["weight"]
        for i in range(8):
            t = i / 7
            y = .055 + (long_ - .055) * t
            flare = (.10 if long_ > -.5 else .075) * t
            w = .172 + .03 * max(0, spec["hips"]) + .055 * max(0, big) + flare + LOOSE[top] * .5
            d = .122 + .075 * max(0, big) * (1 - t * .5) + flare + LOOSE[top] * .5
            folds = .010 * t
            stops.append([(math.sin(2 * math.pi * k / sides) * w, y, -.004 - math.cos(2 * math.pi * k / sides) * d + (folds if k % 2 else -folds)) for k in range(sides)])

        def follow(p, i):                                   # the lap goes with the legs, so it sits down with them
            y = p[1]
            if y > -.06:
                return 0
            if y > -.50:
                return 23 if p[0] > 0 else 27
            return 24 if p[0] > 0 else 28
        m.grid(stops, drape, follow, closed=True, flip=None)
    draw_top(m, spec)


def draw_hand(m, spec, s, wrist, hand):
    style, k = spec["gloves"], spec["handSize"] * (1.35 if spec["gloves"] == "big" else 1)
    uv = m.swatch(spec["skin"], "skin") if style == "none" else m.swatch(spec["gloveColor"], "metal" if spec["top"] == "armor" else "cloth")
    if spec["head"] == "robot" and style == "none":
        uv = m.swatch(spec["skin"], "metal")
    y, z, wide = .402, -.002, .040 * k
    palm = [(s * (.650 + v), y, z) for v in (0, .02, .06 * k, .10 * k, .125 * k)]
    m.tube(palm, [.029 * k, .034 * k, wide, wide, .036 * k], uv, wrist, 10, squash=.48, power=2.6)
    fingers = [(s * (.655 + v * k), y + dy, z + .004) for v, dy in ((.115, 0), (.155, -.002), (.190, -.010), (.212, -.020))]
    m.tube(fingers, [.036 * k, .036 * k, .031 * k, .016 * k], uv, [hand] * 4, 10, squash=.44, power=2.8)
    m.tube([(s * (.655 + .035 * k), y, z + .026 * k), (s * (.655 + .075 * k), y - .004, z + .052 * k), (s * (.655 + .110 * k), y - .010, z + .058 * k)], [.013 * k, .013 * k, .008 * k], uv, wrist, 7)
    if style != "none":
        cuff = m.swatch(shade(rgb(spec["gloveColor"]), .6) if style != "race" else spec["topTrim"], "cloth")
        m.tube([(s * .615, .404, -.004), (s * .625, .404, -.004), (s * .672, .403, -.003)], [.034 * max(1, k * .9), .043 * max(1, k * .9), .041 * max(1, k * .9)], cuff, wrist, 10)


def draw_shoe(m, spec, s, shin, foot):
    style, k, x = spec["shoes"], spec["footSize"], s * .077
    bare = style == "bare"
    uv = m.swatch(spec["skin"] if bare else spec["shoeColor"], "skin" if bare else "leather" if style != "sneakers" else "cloth")
    trim, sole = m.swatch(spec["shoeTrim"], "cloth"), m.swatch("#1d1d1f" if style != "sneakers" else "#f0f0ee", "smooth")
    long_, wide = {"clown": (1.65, 1.4), "cowboy": (1.1, .86), "bare": (.95, .92)}.get(style, (1, 1))
    long_, wide = long_ * k, wide * k
    heel = .012 if style == "cowboy" else 0
    base = -1.040
    # along the foot: how far forward, half width, height
    rows = []
    for z, w, high in ((-.128, .018, .046), (-.118, .036, .080), (-.075, .041, .104), (-.020, .043, .088), (.040, .050, .062), (.095, .050, .050), (.135, .038, .042), (.155, .014, .026)):
        z = -.08 + (z + .08) * long_
        y0 = base + (0 if bare else .014) + (heel if z < -.03 else 0)
        high = high * (1.25 if style == "clown" and z > .06 else 1)
        rows.append([(x + w * wide * _pow(math.sin(2 * math.pi * j / 12), 2.6), y0 + high * (.5 - .5 * _pow(math.cos(2 * math.pi * j / 12), 2.6)), z) for j in range(12)])
    m.grid(rows, uv, foot, closed=True, solid=True)
    if not bare:
        flat = [[(x + (w + .003) * wide * _pow(math.sin(2 * math.pi * j / 12), 2.4), base + (0 if j in (10, 11, 0, 1, 2) else .018), -.08 + (z + .08) * long_) for j in range(12)] for z, w in ((-.131, .024), (-.10, .040), (-.02, .043), (.05, .052), (.10, .051), (.142, .036), (.160, .012))]
        m.grid(flat, sole, foot, closed=True, solid=True)
    tall = {"race": -.62, "work": -.80, "cowboy": -.66}.get(style)
    if tall:
        leg = 1 + .22 * spec["weight"] + .15 * spec["muscle"]
        grow = .022 if style != "work" else .017
        path = [(tall, .054), (tall - .012, .056), (-.80, .044), (-.905, .040), (-.965, .042)]
        path = [p for p in path if p[0] <= tall + 1e-6]
        z_at = lambda y: _curve(((-.96, -.080), (-.905, -.074), (-.80, -.058), (-.68, -.038), (-.59, -.022)), y)[0]
        m.grid([[(s * _curve(((-.96, .076), (-.60, .066)), y)[0] + (r * leg + grow) * math.sin(2 * math.pi * j / 12), y, z_at(y) - (r * leg + grow) * math.cos(2 * math.pi * j / 12)) for j in range(12)] for y, r in path], uv, [shin] * (len(path) - 1) + [foot], closed=True)
        if style == "race":
            for y in (-.70, -.78, -.86):
                m.tube([(x + .062 * s, y, z_at(y) + .02), (x + .040 * s, y, z_at(y) + .062), (x - .005, y, z_at(y) + .070)], .009, trim, shin, 6)
            rows = [[(s * .069 + dx, y, z_at(y) + .066 * leg + .022 * (1 - (dx / .045) ** 2)) for dx in (-.042, -.02, 0, .02, .042)] for y in (-.64, -.72, -.80, -.88)]
            m.grid(rows, trim, shin, flip=_cross(_sub(rows[0][1], rows[0][0]), _sub(rows[1][0], rows[0][0]))[2] < 0)
        else:
            m.tube([(s * .068 + (.054 * leg + grow) * math.sin(a), tall, z_at(tall) - (.054 * leg + grow) * math.cos(a)) for a in [2 * math.pi * j / 12 for j in range(13)]], .007, trim if style == "cowboy" else uv, shin, 6, solid=False)
    elif style in ("sneakers", "clown"):
        for i in range(3):
            z = .0 + i * .022 * long_
            m.tube([(x - .022 * wide, base + .086 - i * .009, z), (x, base + .101 - i * .011, z), (x + .022 * wide, base + .086 - i * .009, z)], .004, trim, foot, 5)


def _strip(m, spec, us, y0, y1, out, uv, rows=2):
    lines = [[on_body(spec, u, _mix(y0, y1, i / rows), out) for u in us] for i in range(rows + 1)]
    a, b, c = lines[0][0], lines[0][1], lines[1][0]
    n = _cross(_sub(b, a), _sub(c, a))
    m.grid(lines, uv, lambda p, i: _trunk_bone(p[1]), flip=_dot(n, (a[0], 0, a[2])) < 0)


def draw_top(m, spec):
    """What stands off the painted trunk: collars, hoods, straps, plates."""
    top, trim, main = spec["top"], m.swatch(spec["topTrim"], "cloth"), m.swatch(spec["topColor"], "cloth")
    loop = lambda r, y, z0, lift=0: [(math.sin(a) * r, y + lift * -math.cos(a), z0 - math.cos(a) * r * .95) for a in [2 * math.pi * j / 14 for j in range(15)]]
    if top in ("jacket", "suit", "vest", "robe"):
        m.grid([loop(.066, .492, -.002, -.012)[:-1], loop(.076, .470, -.002, -.010)[:-1], loop(.096, .446, .0)[:-1]], trim if top in ("robe", "jacket") else m.swatch(shade(rgb(spec["topTrim"]), .92)), 3, closed=True)
    elif top in ("tee", "long", "jersey", "overalls", "hoodie"):
        m.tube(loop(.071, .461, -.002, -.006), .008, trim, 3, 6, solid=False)
    if top == "hoodie":
        m.tube([(-.080, .452, .030), (-.088, .450, -.050), (-.045, .440, -.105), (0, .430, -.122), (.045, .440, -.105), (.088, .450, -.050), (.080, .452, .030)], [.018, .030, .040, .044, .040, .030, .018], main, 3, 8)
        for s in (1, -1):
            a = on_body(spec, .5 - s * .045, .435, .010)
            m.tube([a, on_body(spec, .5 - s * .05, .34, .006)], .003, trim, 3, 5)
    elif top == "overalls":
        for s in (1, -1):
            lines = [on_body(spec, .5 - s * .085, y, .006) for y in (.30, .37, .42)] + [(s * .085, .458, .0)] + [on_body(spec, s * .07 % 1, y, .006) for y in (.42, .36, .28)]
            m.tube(lines, .013, main, [2, 3, 3, 3, 3, 2, 2], 6, squash=.45)
            m.ball(on_body(spec, .5 - s * .085, .31, .012), (.010, .010, .005), m.swatch("#d8b040", "metal"), 2, 6, 4)
    elif top == "space":
        m.tube(loop(.085, .458, -.002), .017, m.swatch(spec["topTrim"], "metal"), 3, 8, solid=False)
        c = on_body(spec, .5, .27, .014)
        m.box(c, (.13, .085, .045), m.swatch("#c8ccd0", "metal"), 2)
        for i, colour in enumerate(("#e03030", "#40c040", "#3070e0")):
            m.ball(_add(c, (-.036 + i * .036, .014, .024)), .009, m.swatch(colour, "glow"), 2, 6, 4)
    elif top == "armor":
        plate = m.swatch(spec["topColor"], "metal")
        us = [.5 + .40 * (k / 10 - .5) for k in range(11)]
        _strip(m, spec, us, .425, .24, .010, plate, 4)
        for y in (.225, .165, .105):
            _strip(m, spec, [.5 + .44 * (k / 10 - .5) for k in range(11)], y, y - .052, .012, plate, 1)
        m.tube(loop(.080, .462, -.002), .012, m.swatch(spec["topTrim"], "metal"), 3, 8, solid=False)


def draw_extras(m, h, spec):
    extras = spec["extras"]
    main, trim, metal = m.swatch(spec["extraColor"]), m.swatch(spec["extraTrim"]), m.swatch("#c4c8cc", "metal")
    gold = m.swatch("#e0b030", "metal")
    back = lambda y, out=0.0, x=0.0: _add(on_body(spec, 0.0, y, out), (x, 0, 0))
    if "cape" in extras:
        rows = []
        for i in range(9):
            t = i / 8
            y = .448 - t * 1.02
            half = _mix(.120, .270, t ** .7)
            z = (back(y, .020)[2] if y > .0 else back(.0, .020)[2]) - .10 * t ** 1.5
            rows.append([(half * v, y - .012 * v * v, z + (.055 if i == 0 else .035 * (1 - t)) * v * v + .012 * t * (-1) ** j) for j, v in enumerate([k / 5 - 1 for k in range(11)])])
        m.sheet([list(r) for r in rows], main, lambda p, i: 3 if p[1] > .30 else 2 if p[1] > .16 else 1 if p[1] > .0 else 0, .008)
        for s in (1, -1):
            m.ball((s * .102, .445, .050), .017, gold, 3, 8, 5)
        m.tube([(-.102, .445, .050), (-.05, .428, .085), (0, .420, .098), (.05, .428, .085), (.102, .445, .050)], .005, gold, 3, 6)
    if "scarf" in extras:
        ring = [(math.sin(a) * .083, .468 + .010 * math.cos(a), .004 - math.cos(a) * .080) for a in [2 * math.pi * k / 14 for k in range(15)]]
        m.tube(ring, .026, main, 3, 8, solid=False)
        a = on_body(spec, .47, .435, .020)
        m.tube([a, on_body(spec, .47, .36, .020), on_body(spec, .465, .28, .018), on_body(spec, .465, .20, .020)], [.020, .026, .028, .026], main, [3, 3, 2, 2], 8, squash=.3, up=(0, 0, 1))
    if "backpack" in extras or "jetpack" in extras:
        c = back(.27, .070)
        if "jetpack" in extras:
            for s in (1, -1):
                p = _add(c, (s * .062, 0, -.012))
                m.tube([_add(p, (0, .165, 0)), _add(p, (0, .145, 0)), _add(p, (0, .10, 0)), _add(p, (0, -.13, 0)), _add(p, (0, -.15, 0))], [.008, .036, .056, .056, .034], main, 2, 12)
                m.tube([_add(p, (0, -.15, 0)), _add(p, (0, -.19, 0))], [.026, .046], trim, 2, 10)
            m.box(_add(c, (0, 0, .02)), (.13, .20, .05), metal, 2)
        else:
            m.ball(c, (.128, .160, .080), main, 2, 14, 8, power=3.2)
            m.ball(_add(c, (0, -.055, -.062)), (.090, .070, .040), trim, 2, 12, 6, power=3.2)
        for s in (1, -1):
            m.tube([_add(back(.40, .02), (s * .075, 0, 0)), (s * .100, .462, -.01), on_body(spec, .5 - s * .10, .40, .008), on_body(spec, .5 - s * .13, .30, .008), on_body(spec, .5 - s * .25, .20, .008)], .012, trim, [3, 3, 3, 2, 2], 6, squash=.5)
    if "wings" in extras:
        for s in (1, -1):
            a = _add(back(.36, .004), (s * .035, 0, 0))
            bones_ = [(.0, .0), (.16, .20), (.34, .24), (.50, .16)]
            tips = [(.05, -.20), (.22, -.17), (.36, -.12), (.52, .02)]
            rows = [[_add(a, (s * x, y, -.06 - .10 * x)) for x, y in bones_], [_add(a, (s * (x + tx) / 2, (y + ty) / 2, -.065 - .10 * x)) for (x, y), (tx, ty) in zip(bones_, tips)], [_add(a, (s * x, y, -.055 - .10 * x)) for x, y in tips]]
            rows = [[_add(a, (0, .01, 0)), _add(a, (0, -.03, 0))] and r for r in rows]
            m.sheet(rows if s < 0 else [list(reversed(r)) for r in rows], main, 3, .008)
            m.tube([a] + [_add(a, (s * x, y, -.062 - .10 * x)) for x, y in bones_[1:]], [.014, .013, .011, .005], trim, 3, 6)
    if "tail" in extras:
        a = back(-.03, -.01)
        m.tube([a, _add(a, (0, .0, -.09)), _add(a, (.02, .06, -.17)), _add(a, (.05, .17, -.20)), _add(a, (.05, .26, -.17))], [.020, .021, .021, .020, .008], m.swatch(spec["skin"] if spec["head"] in ("cat", "dog", "pig", "bear") else spec["extraColor"], "skin"), 0, 8)
    if "chain" in extras:
        pts = [on_body(spec, .5 + v * .16, .415 - .075 * (1 - v * v) - .0 * v, .006) for v in (-1, -.75, -.5, -.25, 0, .25, .5, .75, 1)]
        m.tube(pts, .007, gold, 3, 6)
        m.tube([_add(pts[4], (0, -.022, -.003)), _add(pts[4], (0, -.022, .007))], .021, gold, 3, 10)
    if "tie" in extras:
        rows = [[on_body(spec, .5 + v * w, y, o) for v in (-1, 0, 1)] for y, w, o in ((.448, .020, .016), (.432, .014, .018), (.33, .026, .014), (.215, .036, .012), (.180, .002, .012))]
        m.grid(rows, main, lambda p, i: _trunk_bone(p[1]), flip=_cross(_sub(rows[1][1], rows[1][0]), _sub(rows[2][0], rows[1][0]))[2] < 0)
    if "pads" in extras:
        k = 1 + .15 * spec["shoulders"] + .15 * spec["muscle"]
        for s, bone in ((1, 21), (-1, 13)):
            m.ball((s * .185 * k, .440, -.012), (.092, .070 + .02 * spec["muscle"], .094), m.swatch(spec["extraColor"], "metal"), bone, 12, 7)
            m.tube([(s * (.185 * k + .086), .440 + .036 * math.cos(a) - .010, -.012 + .080 * math.sin(a)) for a in (-1.4, -.7, 0, .7, 1.4)], .009, m.swatch(spec["extraTrim"], "metal"), bone, 6)
    if "sword" in extras:
        a, b = _add(back(.40, .045), (.13, .06, 0)), _add(back(.10, .045), (-.12, -.09, 0))
        way = _unit(_sub(b, a))
        m.tube([a, b], [.022, .013], m.swatch("#4a3020", "leather"), 2, 8, squash=.4, up=(0, 0, 1))
        m.tube([_add(a, way, -.115), a], .011, main, 2, 8)
        m.ball(_add(a, way, -.122), .016, gold, 2, 8, 5)
        side = _unit(_cross(way, (0, 0, 1)))
        m.tube([_add(a, side, -.062), _add(a, side, .062)], .010, gold, 2, 6)
    if "guitar" in extras:
        a, b = _add(back(.14, .050), (-.075, -.05, 0)), _add(back(.42, .060), (.15, .12, 0))
        way = _unit(_sub(b, a))
        for t, r in ((0, .092), (.105, .070)):
            c = _add(a, way, t)
            m.tube([_add(c, (0, 0, -.022)), _add(c, (0, 0, .022))], r, main, 2, 12)
        m.tube([_add(_add(a, way, .03), (0, 0, -.023)), _add(_add(a, way, .03), (0, 0, -.026))], .026, m.swatch("#18120e", "smooth"), 2, 10)
        m.tube([_add(a, way, .12), _add(a, way, .40)], .015, m.swatch("#5a3a20", "wood"), 2, 6, squash=.6)
        m.box(_add(_add(a, way, .425), (0, 0, 0)), (.045, .055, .016), m.swatch("#2a1c12", "wood"), 2)
    if "belt" in extras:
        rows = [[on_body(spec, k / 20, y, .006) for k in range(20)] for y in (.052, .010)]
        m.grid(rows, m.swatch(shade(rgb(spec["extraColor"]), .75), "leather"), 0, closed=True)
        m.box(on_body(spec, .5, .031, .010), (.055, .044, .010), gold, 0)
    for s in (1, -1):
        on = lambda u, y, out=0.0: h.at(.5 - s * u, y, out)
        if "horns" in extras:
            a = on(.13, .715, -.004)
            m.tube([a, _add(a, (s * .022, .030, .004)), _add(a, (s * .026, .066, .016)), _add(a, (s * .012, .098, .030))], [.017, .015, .010, .002], m.swatch(spec["extraTrim"], "smooth"), 4, 8)
        if "bunny" in extras:
            a = on(.10, h.top - .012, -.010)
            for grow, uv, z in ((1, main, 0), (.6, trim, .010)):
                m.tube([_add(a, (0, 0, z)), _add(a, (s * .012, .07, z - .004)), _add(a, (s * .026, .14, z - .010)), _add(a, (s * .032, .19, z - .014))], [.014 * grow, .026 * grow, .023 * grow, .005], uv, 4, 8, squash=.5, up=(0, 0, 1))
        if "earrings" in extras and spec["head"] in ("oval", "round", "square", "long"):
            c = on(.247, .573, .008)
            m.tube([_add(c, (0, .011 * math.sin(a) - .006, .011 * math.cos(a))) for a in [2 * math.pi * k / 10 for k in range(11)]], .0028, gold, 4, 5, solid=False)
        if "kneepads" in extras:
            for bone, y, z in ((23 if s > 0 else 27, -.465, .058), (24 if s > 0 else 28, -.505, .056)):
                m.ball((s * .066, y, z + .012 * spec["weight"]), (.048, .042, .022), m.swatch(spec["extraColor"], "smooth"), bone, 10, 6)


def build(spec):
    m, h = Mesh(spec), Head(spec)
    draw_body(m, spec)
    draw_head(m, h, spec)
    draw_hair(m, h, spec)
    draw_hat(m, h, spec)
    draw_eyewear(m, h, spec)
    draw_extras(m, h, spec)
    return m


def make(spec):
    m = build(spec)
    if len(m.t) > MOST:
        raise ValueError("%d triangles: a rider can have %d. Take one extra off" % (len(m.t), MOST))
    return m.p, m.n, m.u, m.b, m.t


# ---- the picture -------------------------------------------------------------------------------------------------------------------
@functools.lru_cache(maxsize=None)
def grain(kind, width, height):
    """How light each point of a material is, as bytes: 128 is the colour itself. Always the same."""
    r = random.Random("%s %d %d" % (kind, width, height))
    noise = lambda n: [r.randrange(-n, n + 1) for _ in range(width)]
    out = bytearray()
    for y in range(height):
        t = y / max(1, height - 1)
        row = {"skin": lambda: noise(2), "smooth": lambda: noise(1), "felt": lambda: noise(3), "cloth": lambda: [(-5 if (x + y) % 2 else 3) + v for x, v in enumerate(noise(4))], "leather": lambda: noise(9), "hair": None, "metal": None, "glass": None, "glow": lambda: noise(2),
               "wood": None, "stripes": None}[kind]
        if row:
            row = row()
        elif kind == "hair":
            if y == 0:
                strands = noise(22)
            row = [s + v for s, v in zip(strands, noise(5))]
        elif kind == "metal":
            row = [int(24 * math.sin(t * 9.0) + 10 * math.sin(x / width * 6.3)) + v for x, v in enumerate(noise(3))]
        elif kind == "glass":
            row = [int(70 * max(0, 1 - abs((x / width - .3) - t * .35) * 6)) + v for x, v in enumerate(noise(1))]
        elif kind == "wood":
            if y == 0:
                strands = noise(14)
            row = [s + v for s, v in zip(strands, noise(4))]
        else:
            row = [-60 if int(t * 6 + x / width * 2) % 2 else 0 for x in range(width)]
        light = (.5 - t) * 26                               # lighter above
        out += bytes(int(max(0, min(255, 128 + v + light))) for v in row)
    return bytes(out)


def _tables(colour):
    return [bytes(int(max(0, min(255, c * v / 128 if v <= 128 else c + (255 - c) * (v - 128) / 200 + (v - 128) * .12))) for v in range(256)) for c in colour]


class Paint:
    def __init__(self):
        self.planes = [bytearray(SIDE * SIDE) for _ in range(3)]

    def fill(self, rect, colour, kind="cloth"):
        x, y, w, h = rect
        light, tables = grain(kind, w, h), _tables(colour)
        for plane, table in zip(self.planes, tables):
            made = light.translate(table)
            for row in range(h):
                at = (y + row) * SIDE + x
                plane[at:at + w] = made[row * w:(row + 1) * w]

    def span(self, x0, x1, y, colour, strength=1.0):
        x0, x1, y = int(round(x0)), int(round(x1)), int(y)
        if x1 <= x0 or not 0 <= y < SIDE:
            return
        x0, x1 = max(0, x0), min(SIDE, x1)
        at = y * SIDE
        for plane, c in zip(self.planes, colour):
            if strength >= 1:
                plane[at + x0:at + x1] = bytes([c]) * (x1 - x0)
            else:
                table = _blend(c, round(strength * 20))
                plane[at + x0:at + x1] = plane[at + x0:at + x1].translate(table)

    def disc(self, cx, cy, rx, ry, colour, strength=1.0, top=-1.0, low=1.0):
        """An oval, or the slice of one between top and low (-1 to 1)."""
        for y in range(int(cy - ry), int(cy + ry) + 2):
            v = (y + .5 - cy) / ry
            if max(-1, top) <= v <= min(1, low):
                half = rx * math.sqrt(1 - v * v)
                self.span(cx - half, cx + half, y, colour, strength)

    def poly(self, points, colour, strength=1.0):
        ys = [p[1] for p in points]
        for y in range(int(min(ys)), int(max(ys)) + 1):
            hits = []
            for (x0, y0), (x1, y1) in zip(points, points[1:] + points[:1]):
                if (y0 <= y + .5) != (y1 <= y + .5):
                    hits.append(x0 + (x1 - x0) * (y + .5 - y0) / (y1 - y0))
            hits.sort()
            for a, b in zip(hits[::2], hits[1::2]):
                self.span(a, max(b, a + 1), y, colour, strength)

    def line(self, points, wide, colour, strength=1.0):
        for (x0, y0), (x1, y1) in zip(points, points[1:]):
            n = math.hypot(x1 - x0, y1 - y0) or 1
            dx, dy = (y1 - y0) / n * wide / 2, -(x1 - x0) / n * wide / 2
            self.poly([(x0 + dx, y0 + dy), (x1 + dx, y1 + dy), (x1 - dx, y1 - dy), (x0 - dx, y0 - dy)], colour, strength)

    def bytes(self):
        out = bytearray(SIDE * SIDE * 3)
        for k in range(3):
            out[k::3] = self.planes[k]
        return bytes(out)


@functools.lru_cache(maxsize=2000)
def _blend(colour, twentieths):
    t = twentieths / 20
    return bytes(int(v + (colour - v) * t) for v in range(256))


def paint_face(p, spec):
    """The front of the head is at x 128; a point across is twice as wide as one down. Rows are heights."""
    head = Head(spec)
    kind, skin, hair = spec["head"], rgb(spec["skin"]), rgb(spec["hairColor"])
    row = lambda y: (head.top - y) / (head.top - head.low) * 256
    dark, black, white = shade(skin, .55), (22, 18, 18), (244, 242, 236)
    p.fill(HEAD, skin, "metal" if kind == "robot" else "skin")
    tall = 256 / (head.top - head.low) / 990                # rows for a millimetre
    k = tall
    ey, my = row(.616 if kind != "frog" else .64), row(.540)
    sides = (-1, 1)
    if kind in ("oval", "round", "square", "long", "block"):
        for s in sides:
            p.disc(128 + s * 27, row(.585), 11, 13 * k, (214, 92, 80), .15)       # cheeks
            p.disc(128 + s * 20, ey + 1 * k, 13, 11 * k, shade(skin, .7), .25)    # the hollow of the eye
        p.disc(128, row(.566), 9, 4 * k, dark, .3)
    if kind == "skull":
        for s in sides:
            p.disc(128 + s * 20, ey + 3 * k, 13, 17 * k, black)
        p.poly([(128, row(.590)), (134, row(.566)), (122, row(.566))], black)
        p.line([(80, my), (176, my)], 2 * k, dark)
        for x in range(94, 164, 6):
            p.line([(x, my - 9 * k), (x, my + 9 * k)], 1.4, dark)
        if spec["eyes"] == "glow":
            for s in sides:
                p.disc(128 + s * 20, ey + 4 * k, 5, 6 * k, rgb(spec["eye"]))
    elif kind == "robot":
        p.poly([(88, ey - 14 * k), (168, ey - 14 * k), (168, ey + 14 * k), (88, ey + 14 * k)], (24, 28, 32))
        for s in sides:
            p.disc(128 + s * 20, ey, 9, 9 * k, rgb(spec["eye"]))
            p.disc(128 + s * 20, ey, 4, 4 * k, white)
        p.poly([(100, my - 10 * k), (156, my - 10 * k), (156, my + 8 * k), (100, my + 8 * k)], (40, 44, 50))
        for x in range(106, 156, 8):
            p.line([(x, my - 8 * k), (x, my + 6 * k)], 2, (150, 158, 166))
    elif kind == "pumpkin":
        glow, rim = rgb(spec["eye"]), shade(skin, .45)
        for grow, c in ((3, rim), (0, glow)):
            for s in sides:
                p.poly([(128 + s * (10 - grow), ey + (10 + grow) * k), (128 + s * (34 + grow), ey + (10 + grow) * k), (128 + s * 24, ey - (14 + grow * 1.5) * k)], c)
            p.poly([(128, ey + (12 - grow) * k), (134 + grow, ey + (26 + grow) * k), (122 - grow, ey + (26 + grow) * k)], c)
            teeth = [(82 - grow, my - (8 + grow) * k), (100, my - (0 + grow) * k), (106, my + 8 * k - grow * k), (112, my + (3 - grow) * k), (144, my + (3 - grow) * k), (150, my + 8 * k - grow * k), (156, my - (0 + grow) * k), (174 + grow, my - (8 + grow) * k),
                     (164, my + (16 + grow) * k), (146, my + (24 + grow) * k), (140, my + (15 + grow) * k), (132, my + (25 + grow) * k), (110, my + (24 + grow) * k), (92, my + (16 + grow) * k)]
            p.poly(teeth, c)
        for j in range(8):
            p.line([(j * 32 + 16, 0), (j * 32 + 16, 255)], 3, shade(skin, .7), .5)
    else:
        paint_eyes(p, spec, ey, k, skin, hair)
        if kind in ("oval", "round", "square", "long", "block", "alien", "frog"):
            paint_mouth(p, spec, my if kind != "frog" else row(.585), k * (1.5 if kind == "frog" else 1), dark, 2.1 if kind == "frog" else 1 if kind != "alien" else .5)
        elif kind == "cat":
            for s in sides:
                for j in (-1, 0, 1):
                    p.line([(128 + s * 24, row(.555) + j * 5 * k), (128 + s * 52, row(.553) + j * 11 * k)], 1.6, white)
            for j in (-1, 0, 1):
                p.line([(128 + j * 9, row(.70)), (128 + j * 7, row(.665))], 4, shade(skin, .6))
    if spec["beard"] == "stubble":
        for s in sides:
            p.poly([(128, row(.553)), (128 + s * 30, row(.558)), (128 + s * 58, row(.60)), (128 + s * 56, 255), (128, 255)], hair, .35)
    if spec["hair"] == "buzz" and kind in ("oval", "round", "square", "long", "block"):
        for y in range(0, 256):
            v = head.top - (y / 256) * (head.top - head.low)
            half = 0 if v > .70 else 128 * (.5 - math.acos(max(-1, min(1, (v - .560) / .14 * 2 - 1))) / math.pi * .5) if v > .565 else 128
            if half < 128 and v > .60:
                p.span(0, 128 - 38 * min(1, (.715 - v) / .02) if v < .715 else 128, y, hair, .75)
                p.span(128 + 38 * min(1, (.715 - v) / .02) if v < .715 else 128, 256, y, hair, .75)
            elif v > .575:
                p.span(0, 60, y, hair, .75)
                p.span(196, 256, y, hair, .75)
    if spec["eyewear"] == "mask":
        colour = rgb(spec["hatColor"])
        for y in range(int(row(.592)), 256):
            p.span(0, 256, y, shade(colour, .95 - .2 * (y / 256)))
        p.line([(40, row(.592)), (216, row(.592))], 3 * k, shade(colour, .6))


def paint_eyes(p, spec, ey, k, skin, hair):
    style, eye, black, white = spec["eyes"], rgb(spec["eye"]), (22, 18, 18), (246, 245, 240)
    if spec["head"] == "frog":
        return                                              # they stand on top of the head
    alien = spec["head"] == "alien"
    for s in (-1, 1):
        x = 128 + s * 20
        if alien:
            p.poly([(128 + s * 8, ey + 14 * k), (128 + s * 20, ey - 6 * k), (128 + s * 40, ey - 20 * k), (128 + s * 44, ey - 8 * k), (128 + s * 34, ey + 10 * k), (128 + s * 18, ey + 20 * k)], eye if style != "glow" else shade(eye, 1.4))
            p.disc(128 + s * 32, ey - 7 * k, 3.5, 4 * k, white, .8)
            continue
        if style == "happy":
            p.line([(x - 9, ey + 4 * k), (x - 5, ey - 3 * k), (x, ey - 5 * k), (x + 5, ey - 3 * k), (x + 9, ey + 4 * k)], 3.4 * k, black)
        elif style == "dots":
            p.disc(x, ey, 5, 9 * k, black)
            p.disc(x - 1.5, ey - 4 * k, 1.8, 2.6 * k, white)
        elif style == "glow":
            p.disc(x, ey, 11, 11 * k, shade(eye, .6), .6)
            p.disc(x, ey, 8, 8 * k, eye)
            p.disc(x, ey, 4, 4 * k, shade(eye, 1.8))
        else:
            rx, ry = (11, 14) if style == "big" else (9.5, 8)
            top = {"angry": -.35, "sleepy": .0}.get(style, -1)
            p.disc(x, ey, rx + 1.4, (ry + 2) * k, shade(skin, .5))
            p.disc(x, ey, rx, ry * k, white)
            p.disc(x - s * .8, ey + 1 * k, rx * .54, ry * .80 * k, eye)
            p.disc(x - s * .8, ey + 1 * k, rx * .30, ry * .46 * k, black)
            p.disc(x - s * .8 - 2, ey - ry * .32 * k, rx * .16, ry * .2 * k, white)
            if top > -1:                                    # the lid
                p.disc(x, ey, rx + 1.4, (ry + 2) * k, shade(skin, .82), 1, -1, top)
                p.line([(x - rx, ey + top * ry * k), (x + rx, ey + top * ry * k)], 2 * k, shade(skin, .4))
            else:
                p.disc(x, ey, rx + 1.4, (ry + 2) * k, black, .9, -1, -.72)
        if spec["head"] in ("oval", "round", "square", "long", "block"):
            tilt = {"angry": 6, "sleepy": -2, "big": -3}.get(style, 0)
            up = 19 if style == "big" else 15
            brow = shade(hair, .8) if spec["hair"] != "none" or spec["beard"] != "none" else shade(skin, .45)
            p.line([(x - s * 10, ey - (up - tilt) * k), (x, ey - (up + 2) * k), (x + s * 11, ey - (up - 4 + tilt * .5) * k)], 4.2 * k, brow)


def paint_mouth(p, spec, my, k, dark, wide):
    style, lip, black, white = spec["mouth"], (150, 62, 58), (46, 18, 20), (246, 244, 238)
    x = lambda v: 128 + v * wide
    curve = lambda bend, half: [(x(half * t / 4), my + bend * k * (1 - (t / 4) ** 2)) for t in range(-4, 5)]
    if style == "smile":
        p.line(curve(5, 13), 3.2 * k, lip)
    elif style == "calm":
        p.line(curve(0, 11), 3.2 * k, lip)
    elif style == "frown":
        p.line(curve(-6, 12), 3.4 * k, lip)
    elif style == "open":
        p.disc(128, my + 2 * k, 10 * wide, 13 * k, lip)
        p.disc(128, my + 2 * k, 8 * wide, 11 * k, black)
        p.disc(128, my + 2 * k, 8 * wide, 11 * k, white, 1, -.9, -.5)
        p.disc(128, my + 9 * k, 5 * wide, 4 * k, (200, 80, 80))
    elif style in ("grin", "fangs"):
        top, low = [(x(v), my - 5 * k) for v in (-15, 15)], [(x(v), my + b * k) for v, b in ((12, 4), (6, 10), (-6, 10), (-12, 4))]
        p.poly([(a + (1.5 if a > 128 else -1.5), b + (-2 if b < my else 2) * k) for a, b in top + low], lip)
        p.poly(top + low, white if style == "grin" else black)
        if style == "grin":
            p.line([(x(-13), my + 2 * k), (x(13), my + 2 * k)], 1.4 * k, (170, 160, 155))
            for v in (-9, -4.5, 0, 4.5, 9):
                p.line([(x(v), my - 5 * k), (x(v), my + 8 * k)], .9, (190, 182, 176))
        else:
            for s in (-1, 1):
                p.poly([(x(s * 5), my - 5 * k), (x(s * 10), my - 5 * k), (x(s * 7.5), my + 7 * k)], white)


def _print(p, rect, spec, main, trim, tight=1.0):
    """A pattern over a piece of clothing; the same everywhere it is used."""
    style, (x, y, w, h) = spec["print"], rect
    r = random.Random(style)
    if style == "stripes":
        step = 16 * tight
        for i in range(int(w / step) + 1):
            for row in range(h):
                p.span(x + i * step, min(x + w, x + i * step + step * .3), y + row, trim, .85)
    elif style == "hoops":
        for row in range(h):
            if row // max(4, int(h / 11)) % 2:
                p.span(x, x + w, y + row, trim, .85)
    elif style == "checks":
        step = int(24 * tight)
        for row in range(h):
            if row % step < step * .45:
                p.span(x, x + w, y + row, trim, .4)
            for i in range(0, w, step):
                p.span(x + i, min(x + w, x + i + step * .45), y + row, trim, .4)
    elif style == "camo":
        tones = (shade(main, .6), trim, shade(main, 1.25))
        for i in range(int(w * h / 560)):
            cx, cy = x + r.random() * w, y + r.random() * h
            for _ in range(3):
                rx, ry = r.uniform(5, 13) * tight, r.uniform(3, 8) * tight
                ox, oy = cx + r.uniform(-9, 9), cy + r.uniform(-5, 5)
                if x + rx < ox < x + w - rx and y + ry + 1 < oy < y + h - ry - 2:
                    p.disc(ox, oy, rx, ry, tones[i % 3], .8)
    elif style == "stars":
        for i in range(int(w * h / 1500)):
            size = r.uniform(4, 9) * tight
            cx, cy = x + r.uniform(size + 1, w - size - 1), y + r.uniform(size + 1, h - size - 2)
            p.poly([(cx + size * (1 if j % 2 == 0 else .42) * math.sin(math.pi * j / 5) * .8, cy - size * (1 if j % 2 == 0 else .42) * math.cos(math.pi * j / 5)) for j in range(10)], trim)
    elif style == "flames":
        for tall, colour in ((.62, trim), (.42, shade(trim, 1.4))):
            count = int(w / 22)
            top = []
            for i in range(count * 2 + 1):
                top.append((x + w * i / (count * 2), y + h - 1 - h * tall * ((.45 + .55 * r.random()) if i % 2 else .28)))
            p.poly([(x, y + h - 1)] + top + [(x + w, y + h - 1)], colour, .9)
    elif style == "halves":
        for row in range(h):
            p.span(x + w * .5 if w > 200 else x, x + w, y + row, trim)


DIGITS = {"0": "0110100110011001100101101", "1": "00100110001000100111", "2": "11100001011010001111", "3": "11100001011000011110", "4": "10011001111100010001", "5": "11111000111000011110",
          "6": "01101000111010010110", "7": "11110001001001000100", "8": "01101001011010010110", "9": "01101001011100010110"}
DIGITS["0"] = "01101001100110010110"


def _number(p, text, cx, cy, size, colour):
    wide = len(text) * 5 - 1
    for i, c in enumerate(text):
        for k, on in enumerate(DIGITS[c]):
            if on == "1":
                x0 = cx + (i * 5 + k % 4 - wide / 2) * size
                for row in range(int(size * 1.7) + 1):
                    p.span(x0, x0 + size + .4, cy + (k // 4 - 2.5) * size * 1.7 + row, colour)


def paint_clothes(p, spec):
    top, main, trim, skin = spec["top"], rgb(spec["topColor"]), rgb(spec["topTrim"]), rgb(spec["skin"])
    x0, y0, w, h = TORSO
    high, low = .462, -.155
    row = lambda y: y0 + (high - y) / (high - low) * h
    mid, dark = x0 + 128, shade(main, .55)
    kind = {"jacket": "leather", "armor": "metal", "bare": "skin", "space": "smooth"}.get(top, "cloth")
    under = main
    if top == "bare":
        p.fill(TORSO, skin, "skin")
        line = shade(skin, .68)
        p.line([(mid, row(.40)), (mid, row(.08))], 3, line, .6)
        for s in (-1, 1):
            p.line([(mid + s * 3, row(.285)), (mid + s * 26, row(.280)), (mid + s * 42, row(.315))], 4, line, .4 + .5 * spec["muscle"])
            p.disc(mid + s * 24, row(.315), 3, 4, shade(skin, .6))
            for y in (.22, .165, .11):
                p.line([(mid + s * 4, row(y)), (mid + s * 19, row(y + .006))], 3, line, .7 * spec["muscle"])
        p.disc(mid, row(.085), 2.5, 3.5, shade(skin, .5))
    else:
        if top in ("overalls", "vest"):
            under = trim
        p.fill(TORSO, under, kind)
        if spec["print"] != "bones":
            _print(p, TORSO, spec, under, main if top in ("overalls", "vest") else trim)
        else:
            bone = trim
            p.line([(mid, row(.43)), (mid, row(.0))], 7, bone)
            p.line([(x0 + 4, row(.43)), (x0 + 4, row(.0))], 7, bone)
            for i in range(5):
                y = .385 - i * .045
                for s in (-1, 1):
                    p.line([(mid + s * 4, row(y)), (mid + s * (44 - i * 3), row(y + .012)), (mid + s * (62 - i * 3), row(y - .012))], 6, bone)
            p.disc(mid, row(-.03), 40, 14, bone)
            p.disc(mid, row(-.035), 9, 7, under)
    for y in range(h):                                      # rounder: darker under the arms and at the sides
        for cx in (x0 + 64, x0 + 192):
            p.span(cx - 13, cx + 13, y0 + y, (0, 0, 0), .15)
    if top == "tank":
        for s in (-1, 1):
            for y in range(int(row(.46)), int(row(.36))):
                t = (y - row(.46)) / (row(.36) - row(.46))
                p.span(mid + s * 64 - 26 * (1 - t) - 3, mid + s * 64 + 26 * (1 - t) + 3, y, skin)
        p.disc(mid, row(.462), 26, 22, skin)
    elif top in ("jacket", "vest", "suit"):
        if top == "vest" or top == "suit":
            coat = main
            if top == "suit":
                p.poly([(mid - 24, y0), (mid + 24, y0), (mid, row(.19))], shade(trim, .98))
            for s in (-1, 1):
                if top == "vest":
                    p.poly([(mid + s * 12, row(.0)), (mid + s * 12, row(.26)), (mid + s * 30, y0), (mid + s * 46, y0), (mid + s * 46, row(.36)), (mid + s * 52, row(.30)), (mid + s * 127, row(.30)), (mid + s * 127, row(.0))], coat)
                    p.poly([(mid + s * 86, y0), (mid + s * 127, y0), (mid + s * 127, row(.29)), (mid + s * 80, row(.29))], coat)
                else:
                    p.poly([(mid + s * 24, y0), (mid + s * 36, y0), (mid + s * 34, row(.32)), (mid + s * 1, row(.17))], shade(main, .7))
        line = trim if top == "jacket" else dark
        if top != "vest":
            p.line([(mid, row(.18) if top == "suit" else y0), (mid, y0 + h)], 3, line)
        for y in (.14, .075) if top == "suit" else (.24, .16, .08) if top == "vest" else ():
            p.disc(mid + (0 if top == "suit" else 16), row(y), 2.4, 3, trim if top == "vest" else (30, 28, 28))
        if top == "jacket":
            for s in (-1, 1):
                p.line([(mid + s * 20, row(.16)), (mid + s * 42, row(.10))], 3, dark)
                p.line([(mid + s * 18, row(.35)), (mid + s * 40, row(.35))], 3, dark)
            p.line([(x0, row(.02)), (x0 + w, row(.02))], 7, dark)
    elif top == "jersey":
        for s in (-1, 1):
            p.poly([(mid + s * 128, row(.42)), (mid + s * 60, row(.42)), (mid + s * 0, row(.27)), (mid + s * 0, row(.24)), (mid + s * 60, row(.375)), (mid + s * 128, row(.375))], trim)
            p.poly([(mid + s * 48, row(.30)), (mid + s * 78, row(.30)), (mid + s * 74, row(.0)), (mid + s * 56, row(.0))], trim)
        if spec["number"]:
            _number(p, spec["number"], mid, row(.145), 6 if len(spec["number"]) == 1 else 5, trim)
            for shift in (0, w):                            # the back is cut in two by the picture's edge
                _clipped_number(p, spec["number"], x0 + shift, row(.24), 9 if len(spec["number"]) == 1 else 7, trim, x0, x0 + w)
    elif top == "overalls":
        p.poly([(mid - 30, row(.32)), (mid + 30, row(.32)), (mid + 46, row(.12)), (mid - 46, row(.12))], main)
        p.poly([(mid - 14, row(.27)), (mid + 14, row(.27)), (mid + 13, row(.20)), (mid, row(.185)), (mid - 13, row(.20))], shade(main, .75))
        for y in range(int(row(.12)), y0 + h):
            p.span(x0, x0 + w, y, main, .95)
    elif top == "robe":
        for s in (-1, 1):
            p.poly([(mid + s * 5, y0), (mid + s * 15, y0), (mid + s * 9, y0 + h - 1), (mid - s * 0, y0 + h - 1)], trim)
        p.line([(x0, row(.05)), (x0 + w, row(.05))], 8, trim)
    elif top == "hoodie":
        p.poly([(mid - 26, row(.15)), (mid + 26, row(.15)), (mid + 38, row(.03)), (mid - 38, row(.03))], shade(main, .78))
    elif top == "space":
        for y in (.37, .10):
            p.line([(x0, row(y)), (x0 + w, row(y))], 6, trim)
    if top in ("tee", "long", "tank", "hoodie", "bare") and spec["number"] and top != "bare":
        _number(p, spec["number"], mid, row(.27), 5, trim)
        for shift in (0, w):
            _clipped_number(p, spec["number"], x0 + shift, row(.24), 7, trim, x0, x0 + w)
    bottom, lower, edge = spec["bottom"], rgb(spec["bottomColor"]), rgb(spec["bottomTrim"])
    if top not in ("robe", "overalls"):                     # the trousers reach the waist
        for y in range(int(row(.025 if top in ("bare", "tank", "tee", "vest", "suit") else -.02)), y0 + h):
            p.span(x0, x0 + w, y, shade(lower, .92))
        if top in ("bare", "tank", "vest"):
            p.line([(x0, row(.025)), (x0 + w, row(.025))], 5, shade(lower, .6))
    # arms: down the picture is from the shoulder to the wrist
    ax, ay, aw, ah = ARM
    sleeve = SLEEVES[top]
    cloth = under if top != "bare" else skin
    p.fill(ARM, cloth if sleeve else skin, kind if sleeve else "skin")
    if sleeve:
        cut = ay + int(ah * sleeve) if sleeve < 1 else ay + ah
        if spec["print"] == "bones" and top != "bare":
            p.line([(ax + 64, ay), (ax + 64, ay + ah - 1)], 14, trim)
            p.disc(ax + 64, ay + ah * .54, 15, 6, trim)
        elif top not in ("armor", "space"):
            _print(p, (ax, ay, aw, cut - ay), spec, under, main if top in ("overalls", "vest") else trim, .8)
        if top == "jersey":
            p.poly([(ax + 40, ay), (ax + 88, ay), (ax + 78, ay + ah - 1), (ax + 50, ay + ah - 1)], trim)
        if top == "robe":
            p.line([(ax, ay + ah - 6), (ax + aw, ay + ah - 6)], 11, trim)
        elif top == "space":
            for t in (.3, .62):
                p.line([(ax, ay + ah * t), (ax + aw, ay + ah * t)], 7, trim)
        elif top == "armor":
            for t in (.1, .2, .3, .4, .62, .72, .82, .92):
                p.line([(ax, ay + ah * t), (ax + aw, ay + ah * t)], 2, dark)
        elif sleeve < 1:
            for y in range(cut, ay + ah):
                p.span(ax, ax + aw, y, shade(skin, 1.0 if (y - cut) > 3 else .75))
            p.line([(ax, cut - 3), (ax + aw, cut - 3)], 3, shade(under, .65))
        if sleeve == 1 and top in ("jacket", "suit", "long", "hoodie"):
            p.line([(ax, ay + ah - 5), (ax + aw, ay + ah - 5)], 6, trim if top != "jacket" else dark)
    # legs: from the hip to the ankle
    lx, ly, lw, lh = LEG
    length, _ = TROUSERS[bottom]
    if length:
        p.fill(LEG, lower, "metal" if bottom == "armor" else "cloth")
        if bottom == "jeans":
            for cx in (lx + 32, lx + 96):
                p.line([(cx, ly), (cx, ly + lh - 1)], 1.6, edge, .8)
            for y in range(ly + 10, ly + 62):
                p.span(lx + 50, lx + 78, y, shade(lower, 1.3), .25)
        elif bottom == "race":
            for cx in (lx + 32, lx + 96):
                p.line([(cx, ly), (cx, ly + lh - 1)], 13, edge)
            p.disc(lx + 64, ly + lh * .5, 21, 17, shade(lower, .6))
            for t in (.44, .5, .56):
                p.line([(lx + 48, ly + lh * t), (lx + 80, ly + lh * t)], 2, shade(lower, 1.3))
        elif bottom == "armor":
            p.disc(lx + 64, ly + lh * .5, 24, 9, edge)
            for t in (.14, .28, .40, .62, .74, .86):
                p.line([(lx, ly + lh * t), (lx + lw, ly + lh * t)], 2, shade(lower, .5))
        elif spec["print"] == "bones" and top != "bare":
            p.line([(lx + 64, ly), (lx + 64, ly + lh - 1)], 14, edge)
            p.disc(lx + 64, ly + lh * .49, 16, 7, edge)
        if length < 1:
            cut = ly + int(lh * length)
            for y in range(cut, ly + lh):
                p.span(lx, lx + lw, y, shade(skin, 1.0 if y - cut > 3 else .75))
            p.line([(lx, cut - 4), (lx + lw, cut - 4)], 4, edge)
    else:
        p.fill(LEG, skin, "skin")
    if spec["head"] == "robot" and bottom not in ("armor",) and length < 1:
        p.fill(LEG, skin, "metal")
    dx, dy, dw, dh = DRAPE
    robe = top == "robe"
    p.fill(DRAPE, main if robe else lower, "cloth")
    if robe or bottom in ("skirt", "long"):
        if robe:
            _print(p, DRAPE, spec, main, trim)
        elif spec["print"] in ("checks", "hoops", "stars") and bottom == "skirt":
            _print(p, DRAPE, spec, lower, edge)
        for k in range(10):                                 # folds
            cx = dx + dw * (k + .5) / 10
            p.poly([(cx - 1, dy + 20), (cx + 1, dy + 20), (cx + 6, dy + dh - 1), (cx - 6, dy + dh - 1)], (0, 0, 0), .15)
        p.line([(dx, dy + dh - 6), (dx + dw, dy + dh - 6)], 9, trim if robe else edge)
        p.line([(dx, dy + 3), (dx + dw, dy + 3)], 7, trim if robe else shade(lower, .6))
        if robe:
            p.poly([(dx + 124, dy), (dx + 132, dy), (dx + 136, dy + dh - 1), (dx + 120, dy + dh - 1)], trim)


def _clipped_number(p, text, cx, cy, size, colour, left, right):
    wide = len(text) * 5 - 1
    for i, c in enumerate(text):
        for k, on in enumerate(DIGITS[c]):
            a = cx + (i * 5 + k % 4 - wide / 2) * size
            a, b = max(left, a), min(right, a + size + .4)
            if on == "1" and b > a:
                for row in range(int(size * 1.7) + 1):
                    p.span(a, b, cy + (k // 4 - 2.5) * size * 1.7 + row, colour)


def picture(spec, mesh=None):
    p, mesh = Paint(), mesh or build(spec)
    p.fill((256, 256, 256, 256), (128, 128, 128), "cloth")
    paint_face(p, spec)
    paint_clothes(p, spec)
    for (colour, kind), k in mesh.cells.items():
        p.fill((SWATCHES[0] + k % 8 * CELL, SWATCHES[1] + k // 8 * CELL, CELL, CELL), colour, "felt" if kind == "cloth" else kind)
    return p.bytes()


# ---- how it stands in the Studio's pictures ------------------------------------------------------------------------------------
# For each arm and leg (the character's right): the bones that turn, the joint they turn about, and the turn in degrees
# about x, y and z, the innermost first. The left side is the mirror image.
_ARM, _FORE, _HAND, _LEG, _SHIN = {16, 17, 18, 19, 20}, {17, 18, 19, 20}, {18, 19, 20}, {23, 24, 25, 26}, {24, 25, 26}
_ELBOW, _SHOULDER, _WRIST, _HIP, _KNEE = (.402, .409, -.018), (.155, .417, -.013), (.662, .403, -.001), (.102, -.067, 0), (.063, -.489, -.005)
POSES = {"stand": ((_FORE, _ELBOW, 1, -16), (_ARM, _SHOULDER, 2, -64), (_LEG, _HIP, 2, 4)), "built": (),
         "ride": ((_FORE, _ELBOW, 1, -48), (_ARM, _SHOULDER, 2, -38), (_ARM, _SHOULDER, 1, -52), (_SHIN, _KNEE, 0, 84), (_LEG, _HIP, 0, -78), (_LEG, _HIP, 1, 14))}
_MIRROR = {**{k: k - 8 for k in range(16, 21)}, 23: 27, 24: 28, 25: 29, 26: 30}


def posed(points, bones, pose, turn_only=False):
    """The points (or, turn_only, the normals) with the arms and legs moved for a picture."""
    steps = {}
    for which, pivot, axis, angle in POSES[pose]:
        for bone in which:
            a = math.radians(angle)
            steps.setdefault(bone, []).append((pivot, axis, a))
            x, y, z = pivot
            steps.setdefault(_MIRROR[bone], []).append(((-x, y, z), axis, a if axis == 0 else -a))
    out = []
    for p, bone in zip(points, bones):
        for pivot, axis, a in steps.get(bone, ()):
            q = p if turn_only else _sub(p, pivot)
            c, s, (i, j) = math.cos(a), math.sin(a), ((1, 2), (2, 0), (0, 1))[axis]
            r = list(q)
            r[i], r[j] = q[i] * c - q[j] * s, q[i] * s + q[j] * c
            p = tuple(r) if turn_only else _add(r, pivot)
        out.append(p)
    return out
