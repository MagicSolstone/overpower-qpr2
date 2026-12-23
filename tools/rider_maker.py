"""Riders made in the Studio from choices: build, head, face, hair, hat, clothes, shoes and extras (docs/rider-format.md,
"The rider creator"). Everything is drawn here, on the game's own skeleton: no model or picture of the game is used.

make(spec) -> (positions, normals, uvs, bones, triangles); picture(spec) -> SIDE x SIDE rows of r g b bytes.
The picture's layout is in units, UNIT across; it is painted FINE times finer.

The space is the game's standing rider: arms out, +x the character's right, y up, +z forward, soles at -1.04, crown near
.74. A corner follows exactly one bone, so what bends has a row of corners on each side of the joint."""
import bisect
import functools
import math
import random

UNIT, FINE = 512, 2
SIDE = UNIT * FINE                                          # the picture
HEAD, TORSO = (0, 0, 256, 256), (256, 0, 256, 256)          # wrapped round, the front in the middle; y down
ARM, LEG, DRAPE = (0, 256, 128, 128), (128, 256, 128, 128), (0, 384, 256, 128)
SWATCHES, CELL, CELLS = (256, 256), 32, 48                  # rows of 8 small squares for everything else
HAIR = (256, 448, 255, 64)                                  # strands, in three tones side by side
MOST = 20000                                                # triangles. The game draws nothing at all of a rider with more than 65535 corners in its list
DRAWN = 2                                                   # raised when the same choices give a new shape: riders saved before are offered it
DETAIL = (1.0, .9, .8, .7, .6, .5, .4, .3, .2)                                # tried in turn until a rider fits

# ---- what there is to choose ---------------------------------------------------------------------------------------------
CHOICES = {
    "head": {"oval": "Oval", "round": "Round", "square": "Square jaw", "long": "Long", "block": "Block", "alien": "Alien",
             "robot": "Robot", "cat": "Cat", "dog": "Dog", "bear": "Bear", "frog": "Frog", "pig": "Pig"},
    "eyes": {"normal": "Normal", "big": "Big", "happy": "Happy", "angry": "Angry", "sleepy": "Sleepy", "dots": "Dots", "glow": "Glowing"},
    "mouth": {"smile": "Smile", "grin": "Big grin", "calm": "Calm", "frown": "Grumpy", "open": "Shouting", "fangs": "Fangs", "none": "None"},
    "nose": {"small": "Small", "normal": "Normal", "big": "Big", "clown": "Red ball", "none": "None"},
    "hair": {"none": "None", "buzz": "Buzz cut", "short": "Short", "swept": "Swept up", "bob": "Bob", "long": "Long", "tail": "Ponytail",
             "pigtails": "Pigtails", "mohawk": "Mohawk", "spikes": "Spikes", "afro": "Afro"},
    "beard": {"none": "None", "stubble": "Stubble", "moustache": "Moustache", "goatee": "Goatee", "full": "Full beard", "long": "Long beard"},
    "hat": {"none": "None", "race": "ATV helmet", "aero": "ATV helmet, sharp", "trail": "Adventure helmet", "road": "Road helmet", "open": "Open helmet", "half": "Half helmet", "cap": "Cap", "backcap": "Cap, backwards", "beanie": "Beanie", "cowboy": "Cowboy hat",
            "wizard": "Wizard hat", "top": "Top hat", "crown": "Crown", "viking": "Viking helmet", "knight": "Knight helmet", "pirate": "Pirate hat", "chef": "Chef hat",
            "hard": "Hard hat", "party": "Party hat", "bandana": "Bandana", "space": "Space helmet"},
    "eyewear": {"none": "None", "goggles": "Goggles", "shades": "Sunglasses", "round": "Round glasses", "patch": "Eye patch", "mask": "Face mask"},
    "top": {"tee": "T-shirt", "tank": "Tank top", "long": "Long sleeves", "jersey": "Race jersey", "sweat": "Sweatshirt", "hoodie": "Hoodie", "flannel": "Open shirt", "jacket": "Jacket", "puffer": "Puffer jacket", "suit": "Suit", "vest": "Vest",
            "overalls": "Overalls", "robe": "Robe", "armor": "Armor", "space": "Space suit", "bare": "Bare chest"},
    "print": {"plain": "Plain", "stripes": "Stripes", "hoops": "Hoops", "checks": "Checks", "camo": "Camo", "stars": "Stars", "flames": "Flames", "halves": "Two halves"},
    "bottom": {"pants": "Pants", "jeans": "Jeans", "baggy": "Baggy jeans", "cargo": "Cargo pants", "sweats": "Sweatpants", "race": "Race pants", "shorts": "Shorts", "long": "Long dress", "armor": "Armor"},
    "shoes": {"sneakers": "Sneakers", "race": "Race boots", "work": "Work boots", "cowboy": "Cowboy boots", "clown": "Clown shoes", "bare": "Bare feet"},
    "gloves": {"none": "None", "gloves": "Gloves", "race": "Race gloves", "big": "Cartoon gloves"},
}
EXTRAS = {"cape": "Cape", "scarf": "Scarf", "backpack": "Backpack", "jetpack": "Jetpack", "wings": "Wings", "tail": "Tail", "chain": "Gold chain", "tie": "Tie",
          "pads": "Shoulder pads", "sword": "Sword on the back", "belt": "Belt", "horns": "Horns", "bunny": "Bunny ears", "earrings": "Earrings"}
# the helmet's own choices and the pads are in rider_wear.py, which adds them here
COLOURS = {"skin": "Skin", "eye": "Eyes", "hairColor": "Hair", "hatColor": "Hat", "hatTrim": "Hat trim", "hatAccent": "Helmet graphics 2", "guardColor": "Peak and chin bar", "gearColor": "Pads", "gearTrim": "Pad trim", "topColor": "Top", "topTrim": "Top trim", "bottomColor": "Bottom", "bottomTrim": "Bottom trim",
           "shoeColor": "Shoes", "shoeTrim": "Shoe trim", "gloveColor": "Gloves", "extraColor": "Extras", "extraTrim": "Extras trim"}
SLIDERS = {"weight": ("Weight", -1, 1), "muscle": ("Muscles", 0, 1), "shoulders": ("Shoulders", -1, 1), "hips": ("Hips", -1, 1), "bust": ("Bust", 0, 1), "headSize": ("Head size", .75, 1.9), "handSize": ("Hands", .8, 1.8), "footSize": ("Feet", .8, 1.6),
           "peakLength": ("Peak length", -1, 1), "peakAngle": ("Peak angle", -1, 1), "peakWidth": ("Peak tip width", -1, 1)}

PLAIN = {"head": "oval", "eyes": "normal", "mouth": "smile", "nose": "normal", "hair": "short", "beard": "none", "hat": "none", "eyewear": "none", "top": "tee", "print": "plain", "bottom": "jeans",
         "shoes": "sneakers", "gloves": "none", "extras": [], "number": "", "guard": "none", "peak": "none", "visor": "none", "lens": "amber", "helmetPrint": "stripe", "topper": "none", "stickers": [], "gear": [],
         "skin": "#d9a27c", "eye": "#4a7ab0", "hairColor": "#4a2f1d", "hatColor": "#c62828", "hatTrim": "#f2f2f2", "hatAccent": "#22252a", "guardColor": "#f2f2f2", "gearColor": "#24272c", "gearTrim": "#c62828", "topColor": "#c94a2a", "topTrim": "#f2f2f2", "bottomColor": "#33507a", "bottomTrim": "#e0a030",
         "shoeColor": "#e8e8e8", "shoeTrim": "#c62828", "gloveColor": "#25282c", "extraColor": "#8a2020", "extraTrim": "#d8b040",
         "weight": 0, "muscle": .3, "shoulders": 0, "hips": 0, "bust": 0, "headSize": 1, "handSize": 1, "footSize": 1, "peakLength": 0, "peakAngle": 0, "peakWidth": 0}
# what a head that is no person's starts with
HEAD_STYLE = {"alien": {"skin": "#7cc06a", "hair": "none", "beard": "none", "nose": "none", "eyes": "big", "mouth": "calm"},
              "robot": {"skin": "#a8b0b8", "hair": "none", "beard": "none", "nose": "none", "eyes": "glow", "eye": "#40d8ff", "mouth": "grin"}, 
              "cat": {"skin": "#d08a3c", "hair": "none", "beard": "none", "nose": "small", "eyes": "big", "eye": "#6ab04a", "mouth": "calm"}, "dog": {"skin": "#a87848", "hair": "none", "beard": "none", "nose": "small", "eyes": "dots", "mouth": "smile"},
              "bear": {"skin": "#6a4428", "hair": "none", "beard": "none", "nose": "small", "eyes": "dots", "mouth": "calm"}, "frog": {"skin": "#5aa03c", "hair": "none", "beard": "none", "nose": "none", "eyes": "big", "eye": "#d8a020", "mouth": "smile"},
              "pig": {"skin": "#e8a0a0", "hair": "none", "beard": "none", "nose": "small", "eyes": "dots", "mouth": "smile"}, "block": {"eyes": "dots"}}

# what earlier versions had, and what a look saved with it has now
GONE = {"head": {"skull": "oval", "pumpkin": "round"}, "hat": {"santa": "beanie"}, "print": {"bones": "plain"}, "bottom": {"skirt": "long"}}

PRESETS = {
    "racer": ("Racer", {"hat": "race", "hatColor": "#d02828", "hatTrim": "#f4f4f4", "hatAccent": "#1c1f24", "guard": "vents", "peak": "race", "guardColor": "#1c1f24", "helmetPrint": "shards", "eyewear": "goggles", "top": "jersey", "topColor": "#d02828", "topTrim": "#f4f4f4", "number": "7", "bottom": "race", "bottomColor": "#22252a", "bottomTrim": "#d02828", "shoes": "race", "shoeColor": "#f0f0f0", "gloves": "race", "gloveColor": "#d02828",
                        "gear": ["chest", "neck"], "gearColor": "#24272c", "gearTrim": "#d02828", "stickers": [{"art": "text", "text": "7", "a": .27, "v": .40, "size": .050, "turn": 0, "color": "#22252a", "both": True}]}),
    "trail": ("Trail rider", {"hat": "trail", "hatColor": "#e8782a", "hatTrim": "#2a2e34", "hatAccent": "#f4f4f4", "guard": "beak", "peak": "long", "guardColor": "#2a2e34", "helmetPrint": "wave", "beard": "stubble", "top": "sweat", "topColor": "#5a6650", "topTrim": "#3a4436", "bottom": "cargo", "bottomColor": "#6a5c44", "bottomTrim": "#3a3226", "shoes": "race", "shoeColor": "#3a3c40", "shoeTrim": "#e8782a", "gloves": "gloves", "gear": ["elbows", "knees", "water"], "gearColor": "#2a2e34", "gearTrim": "#e8782a"}),
    "road": ("Speedster", {"hat": "road", "hatColor": "#17191d", "hatTrim": "#28b8d8", "hatAccent": "#f4f4f4", "helmetPrint": "sweep", "guardColor": "#28b8d8", "visor": "blue", "top": "jacket", "topColor": "#1c1f24", "topTrim": "#28b8d8", "bottom": "race", "bottomColor": "#1c1f24", "bottomTrim": "#28b8d8", "shoes": "race", "shoeColor": "#22252a", "shoeTrim": "#28b8d8", "gloves": "race", "gear": ["kidney"], "gearTrim": "#28b8d8"}),
    "street": ("Street kid", {"hat": "backcap", "hatColor": "#22252a", "hatTrim": "#f0c030", "hair": "short", "skin": "#96603c", "hairColor": "#1c1410", "top": "hoodie", "topColor": "#e8b828", "topTrim": "#22252a", "bottom": "baggy", "bottomColor": "#3a4a68", "shoes": "sneakers", "shoeTrim": "#e8b828"}),
    "woods": ("Lumberjack", {"hat": "beanie", "hatColor": "#3a4a36", "hatTrim": "#2c3a2a", "beard": "full", "hairColor": "#7a4422", "weight": .3, "muscle": .7, "top": "flannel", "print": "checks", "topColor": "#b02c24", "topTrim": "#e4e0d6", "bottom": "jeans", "shoes": "work", "shoeColor": "#7a5030"}),
    "winter": ("Winter rider", {"hat": "open", "hatColor": "#f0f0f0", "hatTrim": "#2a9ad8", "helmetPrint": "twin", "peak": "short", "guardColor": "#2a9ad8", "eyewear": "goggles", "hair": "bob", "hairColor": "#6a3a20", "bust": .4, "hips": .3, "shoulders": -.4, "weight": -.2, "top": "puffer", "topColor": "#2a9ad8", "topTrim": "#f0f0f0", "bottom": "sweats", "bottomColor": "#3a3f48", "shoes": "work", "shoeColor": "#6a4a30", "gloves": "gloves", "gloveColor": "#f0f0f0"}),
    "champ": ("Champion", {"hair": "tail", "hairColor": "#c89040", "bust": .55, "hips": .4, "shoulders": -.4, "weight": -.3, "top": "jersey", "topColor": "#2a56c0", "topTrim": "#f0c030", "number": "21", "bottom": "race", "bottomColor": "#f0f0f0", "bottomTrim": "#2a56c0", "shoes": "race", "shoeColor": "#2a56c0", "gloves": "race", "gloveColor": "#2a56c0", "eye": "#5a8a4a", "shoeTrim": "#f0c030"}),
    "wizard": ("Wizard", {"hat": "wizard", "hatColor": "#3a2a80", "hatTrim": "#e8c040", "hair": "long", "hairColor": "#e4e4e4", "beard": "long", "top": "robe", "topColor": "#3a2a80", "topTrim": "#e8c040", "print": "stars", "bottom": "long", "bottomColor": "#3a2a80", "bottomTrim": "#e8c040", "shoes": "work", "shoeColor": "#5a3c24", "nose": "big", "extras": ["belt"]}),
    "cowboy": ("Cowboy", {"hat": "cowboy", "hatColor": "#8a5a30", "hatTrim": "#3a2414", "beard": "stubble", "top": "vest", "topColor": "#6a4426", "topTrim": "#e8e0d0", "bottom": "jeans", "shoes": "cowboy", "shoeColor": "#6a3c1c", "shoeTrim": "#c8a060", "extras": ["belt", "scarf"], "extraColor": "#b02820", "extraTrim": "#d8b040"}),
    "farmer": ("Farmer", {"hat": "cap", "hatColor": "#2e7d32", "hatTrim": "#e8c020", "beard": "full", "hairColor": "#a86a34", "weight": .6, "top": "overalls", "topColor": "#3a5a8a", "topTrim": "#b83028", "print": "checks", "bottom": "jeans", "bottomColor": "#3a5a8a", "shoes": "work", "shoeColor": "#7a5030"}),
    "knight": ("Knight", {"hat": "knight", "hatColor": "#b0b6bc", "hatTrim": "#c02828", "top": "armor", "topColor": "#a8aeb4", "topTrim": "#d0a838", "bottom": "armor", "bottomColor": "#a8aeb4", "bottomTrim": "#6a7078", "shoes": "race", "shoeColor": "#8a9098", "gloves": "gloves", "gloveColor": "#8a9098", "extras": ["cape", "sword", "pads"], "extraColor": "#a01c1c", "extraTrim": "#c8ccd0", "muscle": .7, "shoeTrim": "#6a7078"}),
    "viking": ("Viking", {"hat": "viking", "hatColor": "#8a8f94", "hatTrim": "#e8dcc0", "hair": "long", "hairColor": "#c8702c", "beard": "long", "muscle": 1, "weight": .4, "top": "vest", "topColor": "#6a4a2c", "topTrim": "#c0a070", "bottom": "pants", "bottomColor": "#4a3828", "shoes": "work", "shoeColor": "#5a3c24", "extras": ["belt", "cape"], "extraColor": "#5a4028", "eyes": "angry"}),
    "pirate": ("Pirate", {"hat": "pirate", "hatColor": "#22201e", "hatTrim": "#e8c040", "hair": "long", "hairColor": "#1c1410", "beard": "goatee", "eyewear": "patch", "top": "jacket", "topColor": "#7a1c1c", "topTrim": "#e8c040", "bottom": "pants", "bottomColor": "#2a2624", "shoes": "cowboy", "shoeColor": "#2a201a", "shoeTrim": "#e8c040", "extras": ["belt", "sword", "earrings"], "extraColor": "#3a2a20"}),
    "astronaut": ("Astronaut", {"hat": "space", "hatColor": "#f0f0f0", "hatTrim": "#e07020", "top": "space", "topColor": "#f0f0f0", "topTrim": "#e07020", "bottom": "race", "bottomColor": "#f0f0f0", "bottomTrim": "#e07020", "shoes": "race", "shoeColor": "#d0d0d0", "gloves": "gloves", "gloveColor": "#d8d8d8", "extras": ["jetpack"], "extraColor": "#d0d4d8", "extraTrim": "#e07020", "weight": .5, "shoeTrim": "#e07020"}),
    "robot": ("Robot", {"head": "robot", **HEAD_STYLE["robot"], "top": "armor", "topColor": "#8a94a0", "topTrim": "#40c8f0", "bottom": "armor", "bottomColor": "#5a646e", "bottomTrim": "#40c8f0", "shoes": "race", "shoeColor": "#4a525a", "gloves": "gloves", "gloveColor": "#4a525a", "extras": ["pads"], "extraColor": "#5a646e", "extraTrim": "#40c8f0", "shoeTrim": "#40c8f0"}),
    "alien": ("Alien", {"head": "alien", **HEAD_STYLE["alien"], "eye": "#101418", "headSize": 1.2, "weight": -.8, "top": "space", "topColor": "#7a8a98", "topTrim": "#60e0a0", "bottom": "race", "bottomColor": "#5a6874", "bottomTrim": "#60e0a0", "shoes": "race", "shoeColor": "#3a444c", "gloves": "none", "shoeTrim": "#60e0a0"}),
    "chef": ("Chef", {"hat": "chef", "hatColor": "#f4f4f4", "beard": "moustache", "weight": .9, "top": "jacket", "topColor": "#f0f0f0", "topTrim": "#3a3a3a", "bottom": "pants", "bottomColor": "#4a4a50", "print": "plain", "shoes": "work", "shoeColor": "#222222", "extras": ["scarf"], "extraColor": "#c02828"}),
    "clown": ("Clown", {"skin": "#f2ece4", "nose": "clown", "mouth": "grin", "eyes": "big", "hair": "afro", "hairColor": "#e03030", "hat": "party", "hatColor": "#2a70d8", "hatTrim": "#f0d030", "top": "overalls", "topColor": "#f0c020", "topTrim": "#2a9ad8", "print": "hoops", "bottom": "pants", "bottomColor": "#f0c020", "shoes": "clown", "shoeColor": "#d02828", "gloves": "big", "gloveColor": "#f4f4f4"}),
    "ninja": ("Ninja", {"hat": "bandana", "hatColor": "#1a1c20", "hatTrim": "#b02020", "eyewear": "mask", "eyes": "angry", "hair": "none", "top": "long", "topColor": "#1c1e24", "topTrim": "#b02020", "bottom": "pants", "bottomColor": "#1c1e24", "shoes": "race", "shoeColor": "#15161a", "gloves": "gloves", "extras": ["sword", "belt"], "extraColor": "#b02020", "extraTrim": "#c8ccd0", "muscle": .6, "shoeTrim": "#2a2c32"}),
    "boss": ("The boss", {"hair": "swept", "eyewear": "shades", "top": "suit", "topColor": "#2a2e38", "topTrim": "#f0f0f0", "bottom": "pants", "bottomColor": "#2a2e38", "shoes": "cowboy", "shoeColor": "#1a1412", "shoeTrim": "#1a1412", "extras": ["tie"], "extraColor": "#a01c1c"}),
    "teddy": ("Teddy", {"head": "bear", **HEAD_STYLE["bear"], "skin": "#a06c3c", "headSize": 1.45, "weight": .8, "top": "tee", "topColor": "#c83838", "bottom": "shorts", "bottomColor": "#3a62a8", "shoes": "bare", "extras": ["scarf"], "extraColor": "#f0c030"}),
    "bunny": ("Bunny", {"head": "round", "skin": "#f0d8d0", "eyes": "happy", "hair": "bob", "hairColor": "#f0a0c0", "bust": .4, "hips": .4, "weight": -.3, "shoulders": -.5, "top": "hoodie", "topColor": "#f0f0f4", "topTrim": "#f0a0c0", "bottom": "skirt", "bottomColor": "#f0a0c0", "bottomTrim": "#f4f4f4", "shoes": "sneakers", "extras": ["bunny"], "extraColor": "#f4f0f0", "extraTrim": "#f0a0c0", "headSize": 1.2}),
}


def colour(value):
    text = str(value).lower()
    if len(text) != 7 or text[0] != "#" or any(c not in "0123456789abcdef" for c in text[1:]):
        raise ValueError("a colour must look like #a1b2c3")
    return text


def check(sent):
    """The choices with everything in range; what is missing is the plain one's."""
    if not isinstance(sent, dict):
        raise ValueError("no rider was sent")
    out, sent = {}, dict(sent)
    # a look saved before helmets had parts keeps the ones it was drawn with
    if sent.get("hat") in ("race", "open") and "guard" not in sent:
        sent = {"guard": "vents" if sent["hat"] == "race" else "none", "peak": "race" if sent["hat"] == "race" else "short", **sent}
    sent.setdefault("guardColor", sent.get("hatTrim", PLAIN["guardColor"]))
    if "gear" not in sent and "kneepads" in (sent.get("extras") or ()):
        sent.update(gear=["knees"], gearColor=sent.get("extraColor", PLAIN["gearColor"]), gearTrim=sent.get("extraTrim", PLAIN["gearTrim"]))
    if sent.get("hat") in rider_wear.OPEN and sent.get("visor", "none") != "none":        # goggles with that lens instead of a shield
        sent.update(eyewear="goggles", lens=sent["visor"], visor="none")
    for key, plain in PLAIN.items():
        value = sent.get(key, plain)
        if key in GONE and isinstance(value, str):
            value = GONE[key].get(value, value)
        if key in CHOICES:
            if value not in CHOICES[key]:
                raise ValueError("there is no %s called %s" % (key, value))
        elif key in SLIDERS:
            value = float(value)
            if not math.isfinite(value):
                raise ValueError("a number is not a number")
            value = round(max(SLIDERS[key][1], min(SLIDERS[key][2], value)), 3)
        elif key in COLOURS:
            value = colour(value)
        elif key == "extras":
            value = [e for e in EXTRAS if e in list(value)]
        elif key == "gear":
            value = [e for e in rider_wear.GEAR if e in list(value)]
        elif key == "stickers":
            value = rider_wear.check_stickers(value)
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
    if spec["head"] in people and r.random() < .45:         # dressed to ride
        spec["hat"] = r.choice(rider_wear.HELMETS)
        for k in ("guard", "peak", "visor", "lens", "helmetPrint"):
            spec[k] = r.choice(list(CHOICES[k]))
        spec["topper"] = r.choice(["none"] * 4 + list(CHOICES["topper"]))
        spec["eyewear"] = r.choice(("goggles", "none")) if spec["visor"] == "none" else "none"
        spec["stickers"] = [{"art": r.choice([k for k in rider_wear.ART if k not in ("text", "picture")]), "a": .27, "v": .42, "size": .045, "color": "#f0c030", "both": True}] if r.random() < .5 else []
        spec["gear"] = r.sample(list(rider_wear.GEAR), r.choice((0, 1, 2, 3)))
    elif spec["hat"] in rider_wear.HELMETS:
        spec.update(guard=other.get("guard", "none"), peak=other.get("peak", "none"))
    spec["extras"] = r.sample(list(EXTRAS), r.choice((0, 0, 1, 1, 2)))
    bright = lambda: "#%02x%02x%02x" % tuple(r.choice((28, 70, 120, 170, 215, 240)) for _ in range(3))
    for k in ("topColor", "topTrim", "extraColor", "extraTrim", "hatColor", "hatTrim", "hatAccent", "guardColor", "gearTrim"):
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


def _pow(v, power):
    return math.copysign(abs(v) ** (2 / power), v)


def _bump(x, middle, wide):
    """1 at the middle, falling off smoothly to nothing."""
    t = (x - middle) / wide
    return math.exp(-t * t) if -3 < t < 3 else 0.0


class Curve:
    """Rows of (x, a, b, ...) sorted by x; called with an x it gives (a, b, ...) smoothly between them, never past them."""
    def __init__(self, rows):
        self.x, self.v = [r[0] for r in rows], [r[1:] for r in rows]
        n = len(rows)
        steps = [max(1e-9, self.x[i + 1] - self.x[i]) for i in range(n - 1)]
        slopes = [tuple((b - a) / h for a, b in zip(self.v[i], self.v[i + 1])) for i, h in enumerate(steps)]
        self.m = [slopes[0] if slopes else (0.0,) * len(self.v[0])]
        for i in range(1, n - 1):
            h, k = steps[i - 1], steps[i]
            self.m.append(tuple(0.0 if p * q <= 0 else 3 * (h + k) / ((2 * k + h) / p + (k + 2 * h) / q) for p, q in zip(slopes[i - 1], slopes[i])))
        if n > 1:
            self.m.append(slopes[-1])

    def __call__(self, x):
        if x <= self.x[0]:
            return self.v[0]
        if x >= self.x[-1]:
            return self.v[-1]
        i = bisect.bisect_right(self.x, x) - 1
        h = max(1e-9, self.x[i + 1] - self.x[i])
        t = (x - self.x[i]) / h
        a, b, c = (1 + 2 * t) * (1 - t) ** 2, t * (1 - t) ** 2 * h, t * t * (3 - 2 * t)
        d = t * t * (t - 1) * h
        return tuple(a * p + b * mp + c * q + d * mq for p, mp, q, mq in zip(self.v[i], self.m[i], self.v[i + 1], self.m[i + 1]))


@functools.lru_cache(maxsize=256)
def _made_curve(rows):
    return Curve(rows)


def _curve(rows, x):
    """rows of (x, a, b, ...) sorted by x, smoothly between them."""
    return _made_curve(tuple(map(tuple, rows)))(x)


def _finer(path, radii, bones, more):
    """A path with `more` steps for each of its own, rounded at the corners. A path that ends where it starts stays a ring."""
    n, at = len(path), [0.0]
    for a, b in zip(path, path[1:]):
        at.append(at[-1] + max(1e-6, math.dist(a, b)))
    rows = [(s, *p, r) for s, p, r in zip(at, path, radii)]
    if n > 4 and math.dist(path[0], path[-1]) < 1e-5:
        rows = [(rows[-2][0] - at[-1], *rows[-2][1:])] + rows + [(rows[1][0] + at[-1], *rows[1][1:])]
    curve, out, wide, tied = Curve(rows), [], [], []
    for i in range(n - 1):
        for k in range(more):
            v = curve(at[i] + (at[i + 1] - at[i]) * k / more)
            out.append(v[:3])
            wide.append(v[3])
            tied.append(bones[i] if k * 2 <= more else bones[i + 1])
    return out + [tuple(path[-1])], wide + [radii[-1]], tied + [bones[-1]]


def rgb(text):
    return tuple(int(text[i:i + 2], 16) for i in (1, 3, 5))


def shade(colour, t):
    """darker (t below 1) or nearer white (above)."""
    return tuple(int(max(0, min(255, c * t if t <= 1 else c + (255 - c) * (t - 1)))) for c in colour)


def blend(a, b, t):
    return tuple(int(_mix(x, y, t)) for x, y in zip(a, b))


# ---- the mesh --------------------------------------------------------------------------------------------------------------
class Mesh:
    def __init__(self, spec, detail=1.0):
        self.spec, self.detail = spec, detail
        self.p, self.n, self.u, self.b, self.t = [], [], [], [], []
        self.cells = {}                                     # (colour, kind) -> its square of the picture
        self.shell = None                                   # the helmet, once it is drawn
        self.small = spec["hat"] in rider_wear.HELMETS and (spec["bottom"] == "long" or spec["top"] == "robe")       # both a helmet and a dress: smaller squares make room

    def shell_area(self):
        """The helmet's piece of the picture: the dress's, or below the smaller squares."""
        return (SWATCHES[0], SWATCHES[1] + 64, 256, 128) if self.small else DRAPE

    def square(self, k):
        """Where a square is in the picture, and its size."""
        size, across = (CELL // 2, 16) if self.small else (CELL, 8)
        return SWATCHES[0] + k % across * size, SWATCHES[1] + k // across * size, size

    def fine(self, count, least=4):
        """How many corners or rows to use where `count` is the finest."""
        return max(least, 2 * round(count * self.detail / 2))

    def swatch(self, colour, kind="cloth"):
        colour = rgb(colour) if isinstance(colour, str) else tuple(colour)
        if (colour, kind) not in self.cells:
            if len(self.cells) >= CELLS:
                return self._cell(0)
            self.cells[colour, kind] = len(self.cells)
        return self._cell(self.cells[colour, kind])

    def _cell(self, k):
        x, y, size = self.square(k)
        rim = 2 if size == CELL else 1
        return lambda a, b: ((x + rim + (size - 2 * rim) * a) / UNIT, (y + rim + (size - 2 * rim) * b) / UNIT)

    @staticmethod
    def area(rect):
        x, y, w, h = rect
        return lambda a, b: ((x + 1 + (w - 2) * a) / UNIT, (y + 1 + (h - 2) * b) / UNIT)

    def hair(self, tone=1):
        """Strands running down; tone 0 darker, 1 the colour, 2 lighter."""
        x, y, w, h = HAIR
        return self.area((x + w * tone / 3, y, w / 3, h))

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
    def tube(self, path, radii, uv, bone, sides=10, flat=False, squash=1.0, power=2.0, up=(0, 1, 0), solid=True, more=None):
        """A tube along path, its corners rounded; radii: one or one for each point; squash: how flat along `up`;
        more: steps for each of the path's own (1 leaves it as it is)."""
        radii = [radii] * len(path) if not isinstance(radii, (list, tuple)) else list(radii)
        if not flat:
            sides = self.fine(sides * 1.2, 6 if sides > 5 else 4)
            more = more or (3 if len(path) < 5 else 2 if len(path) < 10 else 1)
            more = more if self.detail > .8 else max(1, more - 1)
            if len(path) > 2 and more > 1:
                tied = bone if isinstance(bone, (list, tuple)) else [bone] * len(path)
                path, radii, bone = _finer(path, radii, tied, more)
        rows, last = [], len(path) - 1
        ring = last > 3 and math.dist(path[0], path[-1]) < 1e-5
        for i, c in enumerate(path):
            before, after = (path[last - 1], path[1]) if ring and i in (0, last) else (path[max(i - 1, 0)], path[min(i + 1, last)])
            way = _unit(_sub(after, before))
            side = _cross(up, way)
            side = _unit(side) if _dot(side, side) > 1e-6 else (1.0, 0.0, 0.0)
            top = _cross(way, side)
            rows.append([_add(_add(c, side, radii[i] * _pow(math.sin(2 * math.pi * k / sides), power)), top, -radii[i] * squash * _pow(math.cos(2 * math.pi * k / sides), power)) for k in range(sides)])
        self.grid(rows, uv, bone, flat, closed=True, solid=solid)

    def ball(self, c, size, uv, bone, sides=10, rows=6, flat=False, power=2.0, rough=0.0):
        """rough: how far bumps stand out, as a part of the size."""
        size = (size, size, size) if not isinstance(size, (list, tuple)) else size
        if not flat:
            sides, rows = self.fine(sides * 1.3, 6), self.fine(rows * 1.2)
        ring = []
        for i in range(rows + 1):
            a = math.pi * min(max(i / rows, .02), .98)
            line = []
            for k in range(sides):
                w = 2 * math.pi * k / sides
                far = 1 + rough * (math.sin(5 * w + 3 * a) * math.sin(7 * a) + .8 * math.sin(9 * w - 5 * a) * math.sin(5 * a + 1)) if rough else 1
                line.append((c[0] + far * size[0] * _pow(math.sin(a), power) * _pow(math.sin(w), power), c[1] + far * size[1] * _pow(math.cos(a), power), c[2] - far * size[2] * _pow(math.sin(a), power) * _pow(math.cos(w), power)))
            ring.append(line)
        self.grid(ring, uv, bone, flat, closed=True, solid=True)

    def both_sides(self, first):
        """The triangles from `first` on, seen from behind too."""
        new, tris = {}, self.t[first:]
        for a, b, d in tris:
            for i in (a, b, d):
                if i not in new:
                    new[i] = len(self.p)
                    self.p.append(_add(self.p[i], self.n[i], -.002)); self.n.append(tuple(-v for v in self.n[i])); self.u.append(self.u[i]); self.b.append(self.b[i])
            self.t.append((new[a], new[d], new[b]))

    def box(self, c, size, uv, bone, turn=None, edge=.18):
        """size: the whole width, height, depth; turn(point) puts it where it belongs; edge: how much is cut off its corners."""
        x, y, z = (v / 2 for v in size)
        turn = turn or (lambda p: p)
        cut = min(x, y, z) * edge * 2
        ring = lambda h, far: [turn(_add(c, p)) for p in ((-x + cut + far, h, -z + far), (x - cut - far, h, -z + far), (x - far, h, -z + cut + far), (x - far, h, z - cut - far), (x - cut - far, h, z - far), (-x + cut + far, h, z - far), (-x + far, h, z - cut - far), (-x + far, h, -z + cut + far))]
        self.grid([ring(y, cut), ring(y - cut, 0), ring(-y + cut, 0), ring(-y, cut)], uv, bone, True, closed=True, solid=True)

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
ALIEN = ((.790, .010, .020, -.010), (.778, .050, .056, -.060), (.750, .080, .088, -.095), (.710, .096, .108, -.112), (.665, .096, .116, -.110), (.620, .084, .114, -.092),
         (.580, .066, .110, -.066), (.545, .048, .104, -.040), (.517, .032, .097, -.018), (.497, .018, .086, -.002), (.488, .007, .062, .012))
BLOCK = ((.735, .010, .020, .004), (.735, .083, .100, -.078), (.725, .086, .103, -.081), (.680, .087, .104, -.082), (.640, .087, .104, -.082), (.600, .087, .104, -.082),
         (.560, .087, .104, -.082), (.525, .087, .104, -.082), (.505, .086, .103, -.081), (.495, .083, .100, -.078), (.495, .010, .020, .004))
FROG = ((.700, .012, .020, .004), (.696, .052, .056, -.040), (.682, .080, .084, -.066), (.655, .098, .108, -.082), (.625, .104, .122, -.086), (.595, .103, .130, -.084),
        (.565, .096, .128, -.074), (.538, .084, .118, -.056), (.514, .064, .102, -.034), (.497, .042, .082, -.012), (.488, .012, .056, .012))
HEADS = {"oval": (OVAL, 2.0), "round": (ROUND, 2.0), "square": (SQUARE, 2.5), "long": (LONG, 2.0), "block": (BLOCK, 9.0), "alien": (ALIEN, 2.0), "robot": (BLOCK, 7.0),
         "cat": (ROUND, 2.0), "dog": (OVAL, 2.0), "bear": (ROUND, 2.0), "frog": (FROG, 2.0), "pig": (ROUND, 2.0)}
NECK = (0.0, .50, .02)                                      # the head grows from here
MIDDLE = .012


PEOPLE = ("oval", "round", "square", "long")


def _wide_front(u):
    """Where a place round the head is across its picture: the face gets more of it than the back."""
    v = 2 * u - 1
    a = abs(v)
    return .5 + math.copysign(1.7 * a - .7 * a * a, v) / 2


class Head:
    """Where the head's surface is: u round it (.5 the front, .25 the character's right), y the height at size 1."""
    def __init__(self, spec):
        self.rows, self.power = HEADS[spec["head"]]
        self.size, self.kind, self.spec = spec["headSize"], spec["head"], spec
        self.top, self.low = max(r[0] for r in self.rows), min(r[0] for r in self.rows)
        level, rows = -9, []                                # the same height twice (a flat top): a hair apart
        for r in sorted(((y, w, f, b) for y, w, f, b in self.rows), key=lambda r: (r[0], -r[1] if r[0] > .6 else r[1])):
            level = max(r[0], level + 1e-5)
            rows.append((level, *r[1:]))
        self.curve = tuple(rows)
        self.shape = Curve(self.curve)

    def grown(self, p):
        return tuple(n + (v - n) * self.size for v, n in zip(p, NECK))

    def _at(self, u, y, w, f, b, grow):
        s, c = math.sin(2 * math.pi * u), -math.cos(2 * math.pi * u)
        if self.power > 4:                                  # a box: the same way out, further to the corners
            far = (abs(s) ** self.power + abs(c) ** self.power) ** (-1 / self.power)
            s, c = s * far, c * far
        else:
            s, c = _pow(s, self.power), _pow(c, self.power)
        return (s * (w + grow), y, MIDDLE + c * ((f - MIDDLE if c > 0 else MIDDLE - b) + grow))

    def at(self, u, y, grow=0.0):
        """grow: this far outside the skin; above the crown it closes over."""
        w, f, b = self.shape(min(y, self.top))
        up = max(0.0, (y - (self.top - .05)) / .05)         # near the crown the way out is up
        x = self._at(u, y, w, f, b, grow)
        return self.grown((x[0], x[1] + grow * min(1, up), x[2]))

    def features(self, u, y):
        """How far the face stands out here: brows, sockets, eyeballs, nose, cheeks, lips and chin."""
        a, kind, spec = abs(u - .5), self.kind, self.spec
        if a > .3 or kind in ("robot", "block", "frog"):
            return 0.0
        b = _bump
        if kind == "alien":
            return -.006 * b(a, .10, .05) * b(y, .618, .022) + .003 * b(a, .10, .035) * b(y, .616, .016) + .003 * b(a, 0, .02) * b(y, .566, .008) + .003 * b(a, 0, .03) * b(y, .506, .008)
        eyes = spec["eyes"]
        tall = 1.45 if eyes == "big" else 1
        out = -.0085 * b(a, .076, .040) * b(y, .619, .0135 * tall) + .0058 * b(a, .078, .024) * b(y, .6155, .0085 * tall)
        if kind not in PEOPLE:                              # animals: a brow and round cheeks; the snout is its own
            return out * .7 + .003 * b(a, .07, .05) * b(y, .642, .010) + .005 * b(a, .12, .05) * b(y, .570, .020)
        heavy = {"angry": 1.6, "sleepy": 1.1}.get(eyes, 1)
        out += .0040 * heavy * b(a, .062, .046) * b(y, .6375 - (.003 if eyes == "angry" else 0), .0075)
        out += .0042 * b(a, .125, .040) * b(y, .590, .014) - .0036 * b(a, .150, .038) * b(y, .556, .015) - .0025 * b(a, .215, .04) * b(y, .640, .018)
        nose = {"small": (.72, .85), "normal": (1, 1), "big": (1.5, 1.3), "clown": (.4, 1), "none": (0, 1)}[spec["nose"]]
        if nose[0] and y > .562:
            t = (.632 - y) / (.632 - .5775)
            if 0 < t:
                far = .0030 + .0175 * min(1, t) ** 1.35 if t <= 1 else .0205 * max(0, 1 - ((t - 1) / .22) ** 2)
                out += nose[0] * far * b(a, 0, (.0125 + .0085 * min(1, t) ** 2) * nose[1])
            out += nose[0] * .0085 * b(a, .0265 * nose[1], .0125) * b(y, .5755, .0058)
        mouth = spec["mouth"]
        out += .0030 * b(a, 0, .060) * b(y, .543, .014)
        if mouth == "open":
            out += -.013 * b(a, 0, .034) * b(y, .537, .0095) + .004 * (b(a, 0, .05) * b(y, .553, .004) + b(a, 0, .045) * b(y, .520, .004))
        elif mouth != "none":
            smile = {"smile": .10, "grin": .14, "frown": -.10}.get(mouth, 0)
            line = .540 + smile * a * a * 9 * .3
            wide = .050 if mouth in ("grin", "fangs") else .038
            out += .0036 * b(a, .007, wide) * b(y, line + .0048, .0034) + .0044 * b(a, 0, wide * .85) * b(y, line - .0052, .0040) - .0030 * b(a, 0, wide * 1.2) * b(y, line, .0018)
            if mouth in ("smile", "grin"):
                out += .003 * b(a, .115, .025) * b(y, .562, .010) - .002 * b(a, .082, .012) * b(y, .552, .012)
        out += -.0034 * b(a, 0, .045) * b(y, .5235, .0050) + .0042 * b(a, 0, .036) * b(y, .507, .0075)
        return out

    def skin(self, u, y, grow=0.0):
        """The surface with its features."""
        return self.at(u, y, grow + self.features(u, y))

    def cap(self, low, grow, rows=6, around=16, start=0.0, end=1.0):
        """Rows of points from the crown down to low(u) and in to the skin: hair, hats, helmets."""
        out = []
        for i in range(rows + 1):
            t = i / rows
            row = []
            for j in range(around if (start, end) == (0.0, 1.0) else around + 1):
                u = start + (end - start) * j / around
                bottom = low(u)
                y = self.top - (self.top - bottom) * (1 - math.cos(t * math.pi / 2)) if t < 1 else bottom
                w, f, b = self.shape(y)
                wide = min(1.0, t * 2.2)
                g = grow(u, y) if callable(grow) else grow
                p = self._at(u, y, max(w, .0), f, b, g * wide)
                row.append(self.grown((p[0], y + g * (1 - t) ** .5, p[2])))
            out.append(row)
        out.append([self.at(start + (end - start) * j / around, low(start + (end - start) * j / around) + .003, -.002) for j in range(len(out[0]))])
        return out


def _front(u):
    """1 at the face, 0 at the ears and behind."""
    return max(0.0, math.cos(2 * math.pi * (u - .5)))


def _dense(points):
    """(from, to, step) pieces, high to low, as one list of heights."""
    out = []
    for a, b, step in points:
        n = max(1, round((a - b) / step))
        out += [a + (b - a) * k / n for k in range(n)]
    return out + [points[-1][1]]


def draw_head(m, h, spec):
    kind, area = spec["head"], m.area(HEAD)
    hidden = spec["hat"] in HIDES_HAIR
    top, low, d = h.top, h.low, 1 / m.detail
    if kind in ("robot", "block"):
        around = m.fine(32)
        us, heights = [j / around for j in range(around + 1)], [r[0] for r in h.curve][::-1]
    else:
        around = m.fine(48 if not hidden else 32, 16)
        us = [.5 + .5 * math.copysign(.32 * abs(v) + .68 * abs(v) ** 1.6, v) for v in [2 * j / around - 1 for j in range(around + 1)]]
        crown = [top - (top - .70) * (1 - math.cos(math.pi / 2 * k / 6)) for k in range(6)]
        face = _dense(((.700, .650, .0125 * d), (.650, .600, .0062 * d), (.600, .583, .0070 * d), (.583, .562, .0032 * d), (.562, .553, .0045 * d), (.553, .528, .0032 * d), (.528, .500, .0060 * d), (.500, low, .0060 * d)))
        heights = [y for y in crown + face if low <= y <= top] if top > .70 else [y for y in _dense(((top, .5, .010 * d), (.5, low, .004 * d)))]
    rows = [[h.skin(u, y) if u < 1 else h.skin(0.0, y) for u in us] for y in heights]
    m.grid(rows, lambda a, b: area(_wide_front(us[round(a * (len(us) - 1))]), (top - heights[round(b * (len(heights) - 1))]) / (top - low)), 4, flip=_outwards_from(rows[8][3], rows[8][4], rows[9][3], h) if len(rows) > 9 else None)
    for i in (0, -1):                                       # the crown and under the chin
        c = tuple(sum(p[k] for p in rows[i]) / len(rows[i]) for k in range(3))
        m.grid([[c] * len(us), rows[i]], lambda a, b, i=i: area(_wide_front(a), 0 if i == 0 else 1), 4, flip=i == 0 and _cross(_sub(rows[i][1], c), _sub(rows[i][0], c))[1] > 0 or i == -1 and _cross(_sub(rows[i][1], c), _sub(rows[i][0], c))[1] < 0)
    skin, dark = m.swatch(spec["skin"], "skin"), m.swatch(shade(rgb(spec["skin"]), .55), "skin")
    inner = m.swatch(shade(rgb(spec["skin"]), .74), "skin")
    neck = spec["skin"] if kind not in ("robot",) else "#50565c"
    thin = .8 if kind in ("alien", "robot") else 1
    r = (.050 + .012 * spec["weight"] + .012 * spec["muscle"]) * thin
    m.tube([(0, .545, .012), (0, .52, .012), (0, .495, .009), (0, .455, .002), (0, .435, -.002), (0, .40, -.004)], [r, r * .99, r, r * 1.12, r * 1.28, r * 1.5], m.swatch(neck, "skin"), [4, 4, 4, 3, 3, 3], 12, solid=False, more=2)
    if kind in PEOPLE and spec["muscle"] + max(0, -spec["weight"]) > .55:
        for s in (1, -1):                                   # the two cords of the neck
            m.tube([(s * .044 * thin, .535, -.004), (s * r * .80, .492, .034), (s * .016, .447, .052)], [.007, .010, .007], skin, [4, 3, 3], 5)
    if kind == "robot":
        for y in (.505, .485, .465, .445):
            m.tube(_loop((0, y, .006), r * 1.10, r * 1.10, 18), .0055, m.swatch("#30353a", "metal"), 4 if y > .48 else 3, 4, solid=False, more=1)
    for s in (1, -1):
        def on(u, y, out=0.0):
            return h.at(.5 - s * u, y, out)
        k = h.size
        if kind in PEOPLE and not hidden and spec["hair"] not in ("bob", "long"):                   # an ear: the shell, its rim, the lobe
            c = on(.247, .603, .003)
            place = lambda out, up, back, c=c: _add(c, (s * out * k, up * k, -back * k))
            m.ball(place(.001, 0, .003), (.008 * k, .024 * k, .015 * k), inner, 4, 7, 5)
            m.tube([place(.002, .004, -.012), place(.008, .020, -.008), place(.012, .029, .004), place(.014, .022, .017), place(.013, .004, .019), place(.010, -.014, .012), place(.006, -.026, .001), place(.003, -.020, -.008)],
                   [.0030 * k, .0042 * k, .0048 * k, .0050 * k, .0046 * k, .0044 * k, .0062 * k, .0030 * k], skin, 4, 5, more=2)
            m.tube([place(.005, -.012, -.010), place(.008, -.002, -.012), place(.005, .006, -.010)], [.002 * k, .0042 * k, .002 * k], skin, 4, 4)
        elif kind == "robot":
            c = on(.25, .615, .004)
            m.tube([c, _add(c, (s * .010 * k, 0, 0)), _add(c, (s * .020 * k, 0, 0)), _add(c, (s * .024 * k, 0, 0))], [.028 * k, .028 * k, .024 * k, .018 * k], m.swatch("#5a626a", "metal"), 4, 14, more=1)
            m.ball(_add(c, (s * .024 * k, 0, 0)), (.006 * k, .010 * k, .010 * k), m.swatch(spec["eye"], "glow"), 4, 8, 4)
            for a in range(6):
                m.ball(_add(c, (s * .021 * k, .021 * k * math.sin(a * 1.047), .021 * k * math.cos(a * 1.047))), .0026 * k, m.swatch("#c4c8cc", "metal"), 4, 5, 3)
        elif kind == "cat":
            tip, base = on(.17, .738, .062), [on(.09, .722, -.004), on(.13, .730, -.020), on(.18, .724, -.024), on(.225, .69, .000), on(.19, .70, .014), on(.13, .716, .012)]
            m.grid([base, [_mix3(b, tip, .4) for b in base], [_mix3(b, tip, .75) for b in base], [tip] * 6], skin, 4, closed=True, solid=True)
            front, up = _add(_mix3(on(.17, .705, .020), tip, .1), (0, 0, .003)), _add(_mix3(on(.17, .72, .018), tip, .78), (0, 0, .003))
            m.tube([front, _mix3(front, up, .5), up], [.015 * k, .010 * k, .002], m.swatch(blend(rgb(spec["skin"]), (240, 160, 160), .6), "skin"), 4, 6, squash=.3, up=(0, 0, 1))
        elif kind == "bear":
            m.ball(on(.17, .715, .016), (.030 * k, .030 * k, .014 * k), skin, 4, 12, 7)
            m.ball(on(.165, .712, .024), (.018 * k, .018 * k, .012 * k), inner, 4, 10, 6)
        elif kind == "dog":
            top_, tip = on(.19, .712, .004), on(.25, .55, .020)
            m.tube([top_, _add(_mix3(top_, tip, .22), (s * .012, .006, 0)), _add(_mix3(top_, tip, .6), (s * .016, 0, 0)), tip], [.014 * k, .028 * k, .034 * k, .010 * k], dark, 4, 9, squash=.32, up=(s, 0, 0))
        elif kind == "pig":
            tip, base = _add(on(.155, .722, .045), (0, -.008, .022)), [on(.09, .718, 0), on(.12, .726, -.014), on(.17, .718, -.016), on(.21, .69, .002), on(.17, .695, .014), on(.12, .706, .012)]
            m.grid([base, [_add(_mix3(b, tip, .5), (0, .008, 0)) for b in base], [tip] * 6], skin, 4, closed=True, solid=True)
        elif kind == "frog":
            c = on(.125, .690, .010)
            m.ball(c, .034 * k, skin, 4, 14, 8)
            m.ball(_add(c, (0, .004, .013 * k)), .027 * k, m.swatch("#f0ecd8", "smooth"), 4, 14, 8)
            m.ball(_add(c, (0, .006, .030 * k)), (.015 * k, .017 * k, .0095 * k), m.swatch(spec["eye"], "smooth"), 4, 10, 6)
            m.ball(_add(c, (0, .006, .034 * k)), (.007 * k, .012 * k, .0080 * k), m.swatch("#141414", "smooth"), 4, 8, 5)
            m.ball(_add(c, (.005 * k, .012 * k, .0405 * k)), .0028 * k, m.swatch("#ffffff", "smooth"), 4, 5, 4)
            lid = {"sleepy": .010, "angry": .012}.get(spec["eyes"], .022)
            m.ball(_add(c, (0, lid * k, .009 * k)), (.031 * k, .018 * k, .027 * k), skin, 4, 12, 6)
            m.ball(on(.045, .600, .000), (.003 * k, .004 * k, .003 * k), dark, 4, 5, 4)
    nose = spec["nose"]
    front = lambda y, out=0.0: h.at(.5, y, out)
    if kind in ("cat", "dog", "bear", "pig"):
        long_ = {"cat": .022, "dog": .062, "bear": .042, "pig": .034}[kind]
        wide = {"cat": .034, "dog": .032, "bear": .034, "pig": .030}[kind] * h.size
        light = m.swatch(shade(rgb(spec["skin"]), 1.35 if kind != "pig" else .92), "skin")
        a, b = front(.556, -.02), front(.552, long_)
        m.tube([a, _mix3(a, b, .5), _mix3(a, b, .85), b], [wide * 1.15, wide * 1.04, wide * (.86 if kind != "pig" else .98), wide * (.55 if kind != "pig" else .86)], light, 4, 14, squash=.78)
        if kind == "pig":
            for s in (1, -1):
                m.ball(_add(b, (s * .011 * h.size, 0, .001)), (.006 * h.size, .010 * h.size, .003), dark, 4, 8, 5)
        else:
            black = m.swatch("#1c1614", "smooth")
            m.ball(_add(b, (0, .013 * h.size, -.003)), (.014 * h.size, .010 * h.size, .010 * h.size), black, 4, 10, 6)
            m.ball(_add(b, (.004 * h.size, .018 * h.size, .004 * h.size)), .0022 * h.size, m.swatch("#e8e4e0", "smooth"), 4, 5, 3)
            lip = lambda x, y, z=0: _add(b, (x * wide, y * wide, z * wide))
            m.tube([lip(0, .15, .06), lip(0, -.25, .06)], .0014 * h.size, black, 4, 4)
            for s in (1, -1):
                m.tube([lip(0, -.25, .06), lip(s * .28, -.42, .0), lip(s * .55, -.34, -.18), lip(s * .74, -.10, -.42)], .0016 * h.size, black, 4, 4, more=2)
    elif kind == "robot":
        a = h.grown((0, h.top - .004, MIDDLE))
        m.tube([a, _add(a, (0, .06 * h.size, 0))], .005, m.swatch("#5a626a", "metal"), 4, 6)
        m.tube([a, _add(a, (0, .010 * h.size, 0))], [.016, .010], m.swatch("#5a626a", "metal"), 4, 8)
        m.ball(_add(a, (0, .066 * h.size, 0)), .014 * h.size, m.swatch(spec["eye"], "glow"), 4, 8, 5)
        for x, y in ((-.066, .712), (.066, .712), (-.066, .520), (.066, .520)):
            m.ball(h.grown((x, y, .103)), .0045 * h.size, m.swatch("#c4c8cc", "metal"), 4, 6, 4)
    elif nose == "clown":
        m.ball(front(.578, .012), .021 * h.size, m.swatch("#e02020", "smooth"), 4, 12, 8)
        m.ball(_add(front(.578, .012), (.007 * h.size, .009 * h.size, .016 * h.size)), .004 * h.size, m.swatch("#ffe8e8", "smooth"), 4, 6, 4)


def _mix3(a, b, t):
    return tuple(_mix(x, y, t) for x, y in zip(a, b))


def _loop(c, wide, deep, count=24, lift=None):
    """A ring of points, level, that ends where it starts."""
    return [(c[0] + math.sin(a) * wide, c[1] + (lift(a) if lift else 0), c[2] - math.cos(a) * deep) for a in [2 * math.pi * (k % count) / count for k in range(count + 1)]]


HIDES_HAIR = {"race", "aero", "trail", "road", "space", "knight"}                    # nothing of the hair can be seen
FLAT_HAIR = {"cap", "backcap", "beanie", "open", "half", "cowboy", "wizard", "top", "viking", "pirate", "chef", "hard", "bandana"}      # what stands up is under the hat
# how low the hair grows, by how far from the middle of the face: forehead, temple, sideburn, over the ear, nape
SHORT_LINE = Curve(((0, .7015), (.07, .6995), (.12, .688), (.165, .660), (.198, .612), (.212, .583), (.226, .583), (.236, .628), (.266, .632), (.290, .604), (.335, .566), (.42, .546), (.5, .543)))
BOB_LINE = Curve(((0, .699), (.09, .690), (.135, .662), (.165, .615), (.19, .560), (.215, .530), (.30, .520), (.5, .516)))


def lock(m, h, points, wide, tone=1, bone=4, flat=.42, more=2):
    """A strand of hair along points, thin at its end, lying flat on the head."""
    out = _unit(_sub(points[len(points) // 2], h.grown((0, .61, MIDDLE))))
    n = len(points)
    radii = [wide * (.55 if i == 0 else 1.0 if i < n - 2 else .82 if i == n - 2 else .10) for i in range(n)]
    m.tube(points, radii, m.hair(tone), bone, 4, squash=flat, up=out, more=more)


def draw_hair(m, h, spec):
    style, uv, hat, k = spec["hair"], m.hair(1), spec["hat"], h.size
    if style in ("none", "buzz") or hat in HIDES_HAIR:
        style = "none"
    flat, r = hat in FLAT_HAIR, random.Random(style)
    at = lambda s, a, y, out: h.at((.5 - s * a) % 1, y, out)    # a: how far round from the middle of the face, to side s
    if style != "none":
        if style in ("mohawk", "spikes", "afro", "swept") and flat:
            style = "short"
        line = (lambda u: BOB_LINE(abs(u - .5))[0]) if style in ("bob", "long") else (lambda u: SHORT_LINE(abs(u - .5))[0])
        body = {"bob": .015, "long": .014, "tail": .008, "pigtails": .009, "spikes": .008}.get(style, .011)

        def grow(u, y):
            if flat:
                return .005
            crown = max(0.0, min(1.0, (y - .66) / .06))
            return body + (.007 if style in ("short", "swept") else .004) * crown + .0022 * math.sin(2 * math.pi * 17 * u + 45 * y) * (1 - .5 * crown)
        rows, around = m.fine(12), m.fine(64, 20)
        if style == "mohawk":
            for i in range(m.fine(17)):
                t = i / (m.fine(17) - 1)
                a = math.radians(_mix(42, -120, t))
                out, back = (0, math.cos(a), math.sin(a)), (0, math.sin(a), -math.cos(a))
                skin = _add((0, .628, -.002), out, .094)
                high = .078 * math.sin(math.pi * (.14 + .80 * t)) ** .7 * (1.10 if i % 2 else .92)
                x = .004 * (-1) ** i
                pts = [_add(skin, (x, 0, 0)), _add(_add(skin, out, high * .45), (x * 1.3, 0, 0)), _add(_add(_add(skin, out, high * .8), back, .008), (x, 0, 0)), _add(_add(skin, out, high * 1.08), back, .022)]
                m.tube([h.grown(p) for p in pts], [.018 * k, .019 * k, .012 * k, .0015], m.hair(i % 3), 4, 4, squash=.62, up=(1, 0, 0), more=2)
            style = "shaved"
        elif style == "afro":
            curls = [m.swatch(shade(rgb(spec["hairColor"]), t), "felt") for t in (.72, 1, 1.12)]
            m.ball(h.grown((0, .676, -.014)), (.112 * k, .098 * k, .098 * k), curls[0], 4, 14, 9)
            n = m.fine(150)                                 # a ball of curls, spread evenly
            for i in range(n):
                y = 1 - 2 * (i + .5) / n
                a, wide = i * 2.39996, math.sqrt(1 - y * y)
                x, z = math.cos(a) * wide, math.sin(a) * wide
                if y < -.72 or z > .45 and y < .12:         # not over the face or the neck
                    continue
                m.ball(h.grown((x * .112, .676 + y * .098, -.014 + z * .098)), (.0185 + .003 * (i % 3)) * k, curls[i * 7 % 3], 4, 5, 4)
            m.grid(h.cap(line, .008, m.fine(8), m.fine(36)), m.hair(0), 4, closed=True)
        else:
            m.grid(h.cap(line, grow, rows, around), uv, 4, closed=True)
        if style in ("short", "swept", "tail", "pigtails", "spikes") and not flat:
            for s in (1, -1):                               # sideburns and the hair at the nape
                lock(m, h, [at(s, .200, .640, .008), at(s, .216, .610, .009), at(s, .219, .582, .006), at(s, .216, .564, .001)], .009 * k, 1)
                if style in ("short", "swept", "spikes"):
                    for i in range(5):
                        a = .485 - i * .037
                        lock(m, h, [at(s, a, .610, .010), at(s, a, .580, .012), at(s, a - .004, .556, .010), at(s, a - .010, .534 + .004 * (i % 2) + .012 * (i > 3), .004)], .013 * k, (i + 1) % 3)
        if style == "short" and not flat:
            for i in range(11):                             # brushed over from a parting on the left
                t = i / 10
                u0, u1 = _mix(.66, .60, t), _mix(.655, .300, t)
                y1 = SHORT_LINE(abs(u1 - .5))[0]
                lock(m, h, [h.at(_mix(u0, .60, .5), .738 - .003 * t, .012), h.at(_mix(u0, u1, .45), .727, .019), h.at(_mix(u0, u1, .82), y1 + .020, .020), h.at(u1, y1 + .004 + .004 * (i % 2), .013), h.at(u1 - .022, y1 - .012 + .004 * (i % 3), .005)], .0165 * k, i % 3)
            for s in (1, -1):
                for i in range(6):                          # down the sides, towards the back
                    a = .200 + i * .048
                    lock(m, h, [at(s, a, .728, .014), at(s, a + .015, .700, .018), at(s, a + .030, .668, .016), at(s, a + .045, .640, .010)], .017 * k, (i * 2) % 3)
        elif style == "swept":
            for row, count, y0, high in ((0, 9, .700, .034), (1, 9, .722, .040), (2, 7, .737, .032)):
                for i in range(count):
                    x = (i / (count - 1) - .5) * 2
                    u = .5 + x * (.15 - .02 * row)
                    a = h.at(u, y0 - .014 * x * x * (row == 0), .008)
                    back = .030 + .020 * row
                    m.tube([a, _add(a, (x * .004 * k, high * .62 * k, (.010 - .012 * row) * k)), _add(a, (x * .003 * k, (high + .004 * (i % 2)) * k, -back * .55 * k)), _add(a, (x * -.006 * k, high * .80 * k, -back * 1.5 * k))],
                           [.013 * k, .0145 * k, .012 * k, .0015], m.hair((i + row) % 3), 4, 4, squash=.6, up=(0, .3, 1), more=2)
            for s in (1, -1):
                for i in range(5):
                    a = .165 + i * .042
                    lock(m, h, [at(s, a, .690 - .008 * i, .014), at(s, a + .05, .700 - .012 * i, .018), at(s, a + .11, .690 - .016 * i, .017), at(s, a + .17, .672 - .018 * i, .010)], .016 * k, i % 3)
        elif style == "spikes":
            for ring, count, y, out in ((0, 1, .735, .058), (1, 7, .716, .056), (2, 11, .690, .050), (3, 13, .655, .040)):
                for i in range(count):
                    u = (i + .5 * (ring % 2)) / count
                    if ring > 1 and _front(u) > (.62 if ring == 2 else .2):
                        continue
                    c = h.at(u, y, .000) if ring else h.grown((0, .738, 0))
                    way = _unit(_add(_sub(c, h.grown((0, .62, 0))), (0, .035, -.012)))
                    side = _unit(_cross(way, (0, .1, 1)))
                    bend = (i * 7 % 5 - 2) * .004 * k
                    m.tube([c, _add(_add(c, way, out * .5 * k), side, bend * .4), _add(_add(c, way, out * k), side, bend)], [.019 * k, .012 * k, .0008], m.hair((i + ring) % 3), 4, 4, up=side)
        elif style in ("bob", "long") and not flat:
            for s in (1, -1):                               # from a middle parting, round the face
                for i in range(4):
                    a = .045 + i * .042
                    end = BOB_LINE(a + .06)[0]
                    lock(m, h, [at(s, .010 + .008 * i, .741 - .004 * i, .012), at(s, a, .722, .020), at(s, a + .045, _mix(.722, end, .5), .023), at(s, a + .070, end, .018), at(s, a + .080, end - .022, .008)], .017 * k, i % 3)
        if style == "bob":
            for s in (1, -1):
                for i in range(8):                          # the ends, turned in
                    a = .188 + i * .043
                    lock(m, h, [at(s, a, .620, .017), at(s, a, .575, .024), at(s, a - .004, .530, .025), at(s, a - .008, .500, .014 if a > .3 else .010), at(s, a - .010, .492, -.004)], .0175 * k, i % 3)
        elif style == "long":
            for s in (1, -1):
                for i in range(9):                          # over the shoulders and down the back
                    a = .205 + i * .0365
                    x, z = math.sin(2 * math.pi * a) * s, math.cos(2 * math.pi * a)
                    low = .375 + .020 * (i % 2) - .02 * (i > 5)
                    far = lambda t: h.grown((x * _mix(.090, .118, t), _mix(.62, low, t), MIDDLE + z * _mix(.098, .104 + .020 * (z < -.5), t) - .012 * t))
                    lock(m, h, [at(s, a, .665, .012), far(0), far(.35), far(.72), far(1)], .0215 * k, (i + (s > 0)) % 3, [4, 4, 4, 3, 3], .36)
        elif style == "tail":
            a = h.at(0, .672, .010)
            for i in range(m.fine(22)):                     # pulled back to the band
                u = .19 + .62 * i / (m.fine(22) - 1)
                y = SHORT_LINE(abs(u - .5))[0] if _front(u) > 0 else .60
                turn = 1 if u > .5 else 0
                w = [_mix(u, turn, t) for t in (.0, .4, .8, .97)]
                lock(m, h, [h.at(w[0], y + .004, .007), h.at(w[1] % 1, _mix(y, .700, .6), .014), h.at(w[2] % 1, .688, .015), _mix3(h.at(w[3] % 1, .676, .012), a, .5)], .0125 * k, i % 3)
            for i in range(7):
                x, d = math.sin(i * .9) * .012, math.cos(i * .9) * .010
                m.tube([_add(a, (x * .4, .002, -.010)), _add(a, (x, .010 + d, -.040)), _add(a, (x * 1.5, -.045 + d, -.066 - d)), _add(a, (x * 1.4, -.125 - .008 * (i % 3), -.062 - d)), _add(a, (x * .8, -.190 - .012 * (i % 3), -.046))], [.009, .014, .015, .012, .001], m.hair(i % 3), [4, 4, 4, 4, 3], 4, squash=.7, more=2)
            m.tube([_add(a, (0, .001, -.008)), _add(a, (0, .004, -.015)), _add(a, (0, .007, -.022))], [.016, .018, .016], m.swatch(spec["topTrim"]), 4, 8, more=1)
        elif style == "pigtails":
            for s in (1, -1):
                a = h.at(.5 - s * .29, .655, .010)
                for i in range(6):
                    x, z = math.sin(i * 1.047) * .010, math.cos(i * 1.047) * .012
                    m.tube([_add(a, (s * .006, x * .3, z * .3)), _add(a, (s * .034, .008 + x, z)), _add(a, (s * (.054 + x), -.045, z * 1.3)), _add(a, (s * (.056 + x), -.095 - .006 * (i % 3), z)), _add(a, (s * .046, -.135 - .008 * (i % 2), z * .3))], [.009, .013, .014, .011, .001], m.hair(i % 3), 4, 4, squash=.75, up=(s, 0, 0), more=2)
                m.tube([_add(a, (s * .010, .002, 0)), _add(a, (s * .017, .003, 0)), _add(a, (s * .024, .004, 0))], [.014, .017, .014], m.swatch(spec["topTrim"]), 4, 8, more=1)
        if flat and style in ("bob", "short") and hat not in ("bandana",):
            for s in (1, -1):                               # what shows under the hat
                for i in range(6):
                    a = .23 + i * .052
                    end = .575 if style == "short" else .508
                    lock(m, h, [at(s, a, .668, .007), at(s, a, .630, .012), at(s, a, _mix(.630, end, .7), .014 if style == "bob" else .010), at(s, a - .006, end - .006 * (i % 2) + (.050 if style == "short" and i < 2 else 0), .003)], .021 * k, i % 3)
    draw_beard(m, h, spec)


def draw_beard(m, h, spec):
    beard, k = spec["beard"], h.size
    if beard in ("none", "stubble") or spec["hat"] == "space":
        return
    at = lambda s, a, y, out: h.at(.5 - s * a, y, out)
    for s in (1, -1):                                       # the moustache
        for i in range(3):
            low = i * .0035
            lock(m, h, [at(s, -.007, .5555 - low, .008), at(s, .030, .5570 - low, .0125), at(s, .062, .5510 - low * 1.2, .0105), at(s, .088 + .004 * i, .5400 - low * 1.5 + (.012 if beard == "moustache" else 0), .004)], .0060 * k, i % 3, flat=.7)
    if beard == "goatee":
        for i in range(9):
            a = (i / 8 - .5) * 2
            lock(m, h, [h.at(.5 + a * .052, .531, .002), h.at(.5 + a * .056, .517, .009), _add(h.at(.5 + a * .044, .500, .010), (0, 0, 0)), _add(h.at(.5, .494, .006), (a * .008 * k, (-.026 + .010 * abs(a)) * k, 0))], .0085 * k, i % 3)
        for s in (1, -1):
            lock(m, h, [at(s, .084, .546, .003), at(s, .086, .534, .007), at(s, .072, .518, .008), at(s, .052, .508, .005)], .0060 * k, 1)
    if beard in ("full", "long"):
        rows = []
        us = [.255 + .49 * j / 28 for j in range(29)]
        edge = lambda u: max(.0, 1 - max(0, abs(u - .5) - .19) / .055)      # thin at the ears
        rows.append([h.at(u, _mix(.5265, .600, min(1, max(0, abs(u - .5) - .035) / .17) ** .8), .0005) for u in us])
        for v, out in ((.25, .009), (.5, .013), (.75, .015), (1, .013)):
            rows.append([h.at(u, _mix(rows[0][j][1] / k + NECK[1] * (1 - 1 / k), .500, v), (out + .0018 * math.sin(j * 2.1)) * edge(u)) for j, u in enumerate(us)])
        ends = [h.grown((p[0] * .1, .478, .055)) for p in rows[-1]]
        flip = _outwards_from(rows[1][14], rows[1][15], rows[2][14], h)
        m.grid(rows + [[_add(_mix3(p, e, .45), (0, -.004, .0)) for p, e in zip(rows[-1], ends)], ends], m.hair(1), 4, flip=flip)
        for i in range(17):                                 # and loose strands over it
            u = .29 + .42 * i / 16
            a = abs(u - .5)
            y = _mix(.5265, .600, min(1, max(0, a - .035) / .17) ** .8)
            down = (.030 if beard == "full" else .022) * (1 - a * 3.2)
            lock(m, h, [h.at(u, y - .004, .004), h.at(u, _mix(y, .505, .45), .015), h.at(_mix(u, .5, .08), .508, .015), _add(h.at(_mix(u, .5, .22), .496, .008), (0, -down * k, 0))], .0125 * k, i % 3)
    if beard == "long":
        for row, count, long_ in ((0, 7, .27), (1, 6, .21), (2, 5, .15)):
            for i in range(count):
                x = (i / (count - 1) - .5) * 2
                c = h.grown((x * .040, .512, .070 + .006 * row - .012 * x * x))
                sway = .006 * math.sin(i * 2.3 + row)
                m.tube([c, _add(c, (x * .008, -long_ * .30, .024 + .004 * row)), _add(c, (x * .002 + sway, -long_ * .68, .034 + .004 * row)), _add(c, (x * -.016 + sway, -long_ * (1 - .18 * x * x), .030))], [.013 * k, .019 * k, .015 * k, .001], m.hair((i + row) % 3), 4, 4, squash=.6, up=(0, 0, 1), more=2)


def _ring(h, y, wide, deep, middle=MIDDLE, sides=40, lift=None):
    return [h.grown((math.sin(2 * math.pi * k / sides) * wide, y + (lift(k / sides) if lift else 0), middle - math.cos(2 * math.pi * k / sides) * deep)) for k in range(sides)]


def draw_hat(m, h, spec):
    style = spec["hat"]
    if style == "none":
        return
    if style in rider_wear.HELMETS:
        return rider_wear.draw_helmet(m, h, spec)
    main, trim = m.swatch(spec["hatColor"], "smooth" if style in ("hard", "space") else "metal" if style in ("viking", "knight") else "cloth"), m.swatch(spec["hatTrim"], "smooth")
    dark = m.swatch(shade(rgb(spec["hatColor"]), .45), "cloth")
    wide = max(w for _, w, _, _ in h.rows) - .077          # hats stretch over a wider head
    lift = h.top - .742
    y = lambda v: v + lift
    if style in ("hard", "viking", "knight", "space"):
        low = {"hard": lambda u: .672, "viking": lambda u: .668, "knight": lambda u: .500, "space": lambda u: .475}[style]
        grow = {"hard": .024, "viking": .014, "knight": .020, "space": .055}[style]
        if style in ("knight", "space"):                    # a window in front
            half, high, base = {"knight": (.150, .628, .600), "space": (.185, .700, .545)}[style]
            edge = lambda u: abs(u - .5) < half
            around = m.fine(48, 24) // 4 * 4
            dome = m.fine(12, 6)                                        # rows from the top to the window's upper edge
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
            if style == "knight":
                for k in range(7):
                    a = h.at(.5 + (k - 3) * .032, .562, grow + .002)
                    m.box(a, (.0045, .036, .006), m.swatch("#1a1c1e", "smooth"), 4)
                for v in (high + .004, base - .004, .507):
                    m.tube([h.at(.5 + .34 * (j / 20 - .5) * (1 if v > .52 else 1.6), v, grow + .003) for j in range(21)], .0055, main, 4, 5, more=1)
                for s in (1, -1):
                    c = h.at(.5 - s * .20, .614, grow + .002)
                    m.ball(c, (.010 * h.size,) * 3, trim, 4, 8, 5)
                    for j in range(6):
                        m.ball(h.at(.5 - s * (.20 + j * .05), .512, grow + .002), .0042 * h.size, trim, 4, 6, 4)
                a, b = h.grown((0, h.top + .010, .03)), h.grown((0, h.top + .012, -.07))
                m.tube([a, _add(_mix3(a, b, .5), (0, .075, .0)), _add(b, (0, .055, -.045)), _add(b, (0, -.03, -.085))], [.012, .026, .024, .006], trim, 4, 8)
                m.tube([h.at(.5, .640, grow + .004), h.at(.5, .515, grow + .006)], .006, main, 4, 6)
            else:
                ring = [[h.at(u, v, grow + .004) for u in [j / 48 for j in range(48)]] for v in (.496, .492, .470, .466)]
                m.grid(ring, trim, 4, closed=True)
                for s in (1, -1):
                    c = h.at(.5 - s * .25, .62, grow)
                    m.tube([c, _add(c, (s * .013, 0, 0)), _add(c, (s * .018, 0, 0))], [.028 * h.size, .028 * h.size, .020 * h.size], trim, 4, 12, more=1)
                    m.tube([_add(c, (s * .014, .010, 0)), _add(c, (s * .020, .060, .0)), _add(c, (s * .020, .085, .0))], [.004, .003, .003], m.swatch("#c4c8cc", "metal"), 4, 5)
                    m.ball(_add(c, (s * .020, .088, 0)), .006, m.swatch("#e03030", "glow"), 4, 7, 5)
                edge = [place(.5 - half + 2 * half * j / 16, dome, .003) for j in range(17)] + [place(.5 + half, i, .003) for i in range(dome + 1, dome + 3)]
                edge += [place(.5 + half - 2 * half * j / 16, dome + 2, .003) for j in range(1, 17)] + [place(.5 - half, dome + 1, .003)]
                m.tube(edge + [edge[0]], .0065, trim, 4, 6, solid=False, more=1)
        else:
            m.grid(h.cap(low, grow, m.fine(14), m.fine(48, 16)), main, 4, closed=True)
            if style == "hard":
                m.sheet([_front_first(_ring(h, .674, .098 + wide, .118, .014)), _front_first(_ring(h, .672, .106 + wide, .128, .018)), _front_first(_ring(h, .667, .113 + wide, .140, .024))], main, 4, .005)
                for x in (-.026, 0, .026):
                    m.tube([h.at(.5 + x * 1.6, .690, grow), h.at(.5 + x * 1.9, .720, grow + .003), h.grown((x, h.top + .024, .012)), h.at((-x * 1.9) % 1, .720, grow + .003), h.at((-x * 1.6) % 1, .690, grow)], .0058, main, 4, 6, more=5)
                for s in (1, -1):
                    m.tube([h.at(.5 - s * .235, .672, .014), h.at(.5 - s * .205, .560, .008), h.at(.5 - s * .10, .494, .006), h.at(.5, .485, .006)], .0045, dark, 4, 4, squash=.5)
            elif style == "viking":
                band = _ring(h, .672, .096 + wide, .115, .012)
                m.tube(band + [band[0]], .0085, trim, 4, 7, solid=False, more=1)
                steel = m.swatch(shade(rgb(spec["hatColor"]), .62), "metal")
                for quarter in (0, .25, .5, .75):           # bands over the top, with rivets
                    strip = [h.at(quarter, _mix(.676, h.top - .002, math.sin(math.pi / 2 * i / 9)), grow + .003) for i in range(10)]
                    m.tube(strip + [h.grown((0, h.top + grow + .004, 0))], .0075, steel, 4, 5, squash=.6, up=(1, 0, 0) if quarter in (0, .5) else (0, 0, 1), more=1)
                    for i in (1, 4, 7):
                        m.ball(strip[i], .0046 * h.size, trim, 4, 6, 4)
                m.ball(h.grown((0, h.top + grow + .006, 0)), (.014, .010, .014), steel, 4, 10, 6)
                for j in range(12):
                    m.ball(band[round(j * len(band) / 12) % len(band)], .0105, steel, 4, 6, 4)
                for s in (1, -1):
                    c = h.at(.5 - s * .25, .70, .010)
                    m.tube([c, _add(c, (s * .045, .010, 0)), _add(c, (s * .070, .050, .004)), _add(c, (s * .066, .098, .010))], [.021, .019, .013, .0015], m.swatch("#e8dcc0", "smooth"), 4, 10, more=5)
                    m.tube([_add(c, (-s * .004, -.001, 0)), _add(c, (s * .008, .001, 0)), _add(c, (s * .012, .002, 0))], [.027, .026, .021], steel, 4, 12, more=1)
        return
    if style in ("cap", "backcap"):
        s = 1 if style == "cap" else -1
        m.grid(h.cap(lambda u: .668 if s > 0 else _mix(.655, .675, _front(u)), lambda u, y: .014 + .006 * _front(u if s > 0 else u + .5) * max(0, (y - .67) / .07), m.fine(12), m.fine(48, 16)), main, 4, closed=True)
        m.ball(h.grown((0, h.top + .015, 0)), (.008, .005, .008), trim, 4, 8, 5)
        for j in range(6):                                  # the seams, and the holes between them
            u = j / 6
            m.tube([h.at(u, _mix(.672, h.top - .002, math.sin(math.pi / 2 * i / 7)), .0152 + .006 * _front(u if s > 0 else u + .5) * max(0, (_mix(.672, h.top - .002, math.sin(math.pi / 2 * i / 7)) - .67) / .07)) for i in range(8)], .0016, dark, 4, 4, more=1)
            m.ball(h.at(u + 1 / 12, .712, .0165 + .0036 * _front(u + 1 / 12 if s > 0 else u + 7 / 12)), .0034, dark, 4, 5, 3)
        band = [h.at(j / 40, .6705 if s > 0 else _mix(.6575, .6775, _front(j / 40)), .0150) for j in range(40)]
        m.tube(band + [band[0]], .0030, dark, 4, 4, solid=False, more=1)
        us = [(.5 if s > 0 else 0) + .36 * (k / 18 - .5) for k in range(19)]
        far = lambda u, t: s * .086 * t * h.size * _front(u if s > 0 else u + .5) ** (1.2 - .5 * t)
        rows = [[_add(h.at(u, .674 - .009 * t * t, .012 - .002 * t), (0, -.006 * t * t, far(u, t))) for u in us] for t in (0, .25, .5, .75, .95, 1)]
        m.sheet(rows, trim, 4, .005)
        for t in (.45, .70):                                # rows of stitches
            m.tube([_add(p, (0, .0008, 0)) for p in [_add(h.at(u, .674 - .009 * t * t, .012 - .002 * t), (0, -.006 * t * t, far(u, t))) for u in us]], .0010, m.swatch(shade(rgb(spec["hatTrim"]), .6)), 4, 4, more=1)
    elif style == "beanie":
        n = m.fine(72, 36)                                  # knitted: ribs all round
        m.grid(h.cap(lambda u: .672, lambda u, y: .0165 + .0022 * math.cos(2 * math.pi * 24 * u) * max(0, 1 - max(0, y - .70) / .05), m.fine(12), n), main, 4, closed=True)
        m.grid([[h.at(j / n, v, g + .0022 * math.cos(2 * math.pi * 36 * j / n)) for j in range(n)] for v, g in ((.702, .017), (.700, .023), (.692, .0265), (.672, .0265), (.662, .024), (.658, .012))], trim, 4, closed=True)
        m.ball(h.grown((0, h.top + .032, -.004)), .023 * h.size, trim, 4, 16, 12, rough=.09)
    elif style in ("cowboy", "wizard", "top", "pirate"):
        flap = {"cowboy": lambda t: .040 * abs(math.sin(2 * math.pi * t)) ** 1.5 - .006, "wizard": lambda t: -.010 * abs(math.sin(2 * math.pi * t)), "top": lambda t: .008 * abs(math.sin(2 * math.pi * t)), "pirate": lambda t: .0}[style]
        brim = {"cowboy": (.165, .175), "wizard": (.175, .185), "top": (.125, .145), "pirate": (.10, .12)}[style]
        base = y(.690)
        inner = _ring(h, base, .083 + wide, .100, .010)
        if style != "pirate":
            m.sheet([_front_first(inner)] + [_front_first(_ring(h, base, _mix(.083, brim[0], r) + wide, _mix(.100, brim[1], r), .010 + .002 * r, lift=lambda t, r=r: flap(t) * r ** 1.6)) for r in (.25, .5, .75, 1)], main, 4, .005)
            rim = _ring(h, base, brim[0] + wide, brim[1], .012, lift=lambda t: flap(t) - .0025)
            m.tube(rim + [rim[0]], .0036, trim if style != "cowboy" else dark, 4, 5, solid=False, more=1)
        crown = {"cowboy": ((base, .083, .100), (base + .022, .0805, .0965), (base + .045, .076, .092), (base + .066, .0715, .087), (base + .082, .063, .080), (base + .089, .050, .068), (base + .084, .034, .052), (base + .076, .018, .036), (base + .074, .004, .010)),
                 "wizard": ((base, .083, .100), (base + .035, .074, .087), (base + .062, .062, .073), (base + .070, .063, .073), (base + .105, .053, .060), (base + .138, .041, .046), (base + .146, .042, .046), (base + .185, .031, .034), (base + .210, .022, .024), (base + .217, .0225, .024), (base + .255, .012, .013), (base + .29, .0015, .0015)),
                 "top": ((base, .083, .100), (base + .03, .080, .097), (base + .07, .081, .098), (base + .11, .0845, .101), (base + .138, .089, .105), (base + .144, .087, .103), (base + .146, .080, .095), (base + .145, .01, .01)),
                 "pirate": ((base - .012, .086, .104), (base + .012, .084, .101), (base + .035, .077, .093), (base + .055, .060, .074), (base + .064, .038, .048), (base + .066, .01, .01))}[style]
        bend = (lambda t: (.0, .0, -.075 * t * t)) if style == "wizard" else (lambda t: (0, 0, 0))
        m.grid([[_add(p, bend(i / (len(crown) - 1))) for p in _ring(h, v, w + wide * (1 if i < 2 else .4), d, .010)] for i, (v, w, d) in enumerate(crown)], main, 4, closed=True)
        if style != "pirate":
            top_ = (.0815 if style == "cowboy" else .0785 if style == "wizard" else .083) + wide
            deep = .0985 if style != "wizard" else .094
            m.grid([_ring(h, base + .001, .0840 + wide, .1010, .010), _ring(h, base + .003, .0870 + wide, .1040, .010), _ring(h, base + .022, top_ + .0015, deep + .0015, .010), _ring(h, base + .025, top_ - .002, deep - .002, .010)], trim, 4, closed=True)
            if style == "wizard":
                m.box(h.grown((0, base + .012, .114)), (.034, .030, .008), m.swatch("#d8b040", "metal"), 4)
                m.box(h.grown((0, base + .012, .118)), (.018, .015, .006), trim, 4)
            elif style == "cowboy":
                m.box(h.grown((-.086 - wide, base + .012, .010)), (.005, .018, .020), m.swatch("#c4c8cc", "metal"), 4)
        else:
            for a0, a1 in ((.02, .48), (.52, .98)):         # the brim turned up in front and behind
                us = [(a0 + (a1 - a0) * k / 24) + .25 for k in range(25)]
                low_ = [h.grown((math.sin(2 * math.pi * u) * (.092 + wide), base - .008, .010 - math.cos(2 * math.pi * u) * .110)) for u in us]
                high = [h.grown((math.sin(2 * math.pi * u) * (.150 + wide), base + .012 + .085 * math.sin(math.pi * k / 24) ** .8, .010 - math.cos(2 * math.pi * u) * .128)) for k, u in enumerate(us)]
                m.sheet([low_] + [[_add(_mix3(a, b, t), (0, 0, 0)) for a, b in zip(low_, high)] for t in (.33, .66)] + [high], main, 4, .006)
                m.tube(high, .0052, trim, 4, 6, more=1)
            bone, black = m.swatch("#f0ece0", "smooth"), m.swatch("#17181a", "smooth")
            c = h.grown((0, base + .048, .137))             # skull and crossed bones
            m.ball(c, (.015, .014, .007), bone, 4, 10, 7)
            m.box(_add(c, (0, -.014, .001)), (.016, .010, .009), bone, 4)
            for s in (1, -1):
                m.ball(_add(c, (s * .0058, -.001, .0060)), (.0038, .0044, .0022), black, 4, 6, 4)
                a, b = _add(c, (s * -.026, -.034, -.004)), _add(c, (s * .026, -.012, -.001))
                m.tube([a, b], .0030, bone, 4, 5)
                for end in (a, b):
                    for y0 in (-.003, .003):
                        m.ball(_add(end, (0, y0, 0)), .0042, bone, 4, 5, 4)
    elif style == "crown":
        low_, high = _ring(h, y(.690), .088 + wide, .104, .010, 40), _ring(h, y(.722), .092 + wide, .108, .010, 40)
        tine = lambda t: 1 - abs((t * 10) % 1 - .5) * 2     # ten points
        points = _ring(h, y(.727), .096 + wide, .112, .010, 40, lift=lambda t: .036 * tine(t) ** 1.3)
        gold = m.swatch(spec["hatColor"], "metal")
        m.sheet([_front_first(points), _front_first(high), _front_first(low_)], gold, 4, .005)
        for ring, r in ((low_, .0046), (high, .0026)):
            m.tube([_add(p, (0, .003 if ring is low_ else 0, 0)) for p in ring + [ring[0]]], r, gold, 4, 6, solid=False, more=1)
        for k in range(2, 40, 4):
            m.ball(points[k], .0062, gold, 4, 7, 5)
        for k in range(0, 40, 4):
            c = _mix3(low_[k], high[k], .55)
            m.ball(c, (.0085, .0100, .0085) if k % 8 == 0 else .0055, trim, 4, 8, 5)
    elif style == "chef":
        m.grid([_ring(h, v, w + wide, d, .010) for v, w, d in ((y(.681), .083, .100), (y(.682), .087, .104), (y(.70), .0862, .103), (y(.73), .085, .101), (y(.752), .084, .100))], main, 4, closed=True)
        n, rows = m.fine(56, 28), []                        # gathered into pleats
        for v, r in ((.748, .84), (.757, .96), (.772, 1.05), (.792, 1.10), (.812, 1.05), (.828, .88), (.838, .60), (.841, .30), (.840, .02)):
            rows.append([h.grown((math.sin(a) * (.102 + wide) * r * (1 + .035 * math.cos(14 * a) * min(1, r)), y(v) + .004 * math.cos(3 * a), .008 - math.cos(a) * .112 * r * (1 + .035 * math.cos(14 * a) * min(1, r)))) for a in [2 * math.pi * j / n for j in range(n)]])
        m.grid(rows, main, 4, closed=True)
    elif style == "party":
        base = y(.692)
        m.grid([_ring(h, base + .035 + .15 * t, .052 * (1 - t) + .002, .052 * (1 - t) + .002, .0, 28) for t in (0, .2, .4, .6, .8, 1)], m.swatch(spec["hatColor"], "stripes"), 4, closed=True)
        m.ball(h.grown((0, base + .187, 0)), .019, trim, 4, 14, 10, rough=.12)
        ring = _loop(h.grown((0, base + .037, 0)), .053 * h.size, .053 * h.size, 28)
        m.tube(ring, .0062, trim, 4, 6, solid=False, more=1)
        for s in (1, -1):
            m.tube([h.grown((s * .052, base + .036, 0)), h.at(.5 - s * .235, .600, .012), h.at(.5 - s * .15, .515, .006), h.at(.5, .484, .005)], .0014, dark, 4, 4)
    elif style == "bandana":
        m.grid(h.cap(lambda u: .664, lambda u, y: .010 + .0014 * math.sin(2 * math.pi * 7 * u + 90 * y), m.fine(12), m.fine(48, 16)), main, 4, closed=True)
        m.grid([[h.at(j / 48, v, g + .0012 * math.sin(2 * math.pi * 5 * j / 48 + 200 * v)) for j in range(48)] for v, g in ((.690, .010), (.688, .0135), (.680, .0150), (.672, .0138), (.662, .0145), (.659, .010))], trim, 4, closed=True)
        m.ball(h.at(0, .674, .018), (.014, .012, .010), trim, 4, 9, 6)
        a = h.at(0, .672, .012)
        for s in (1, -1):
            tail = [(.004, .008, 0, 0), (.012, .012, -.022, -.020), (.020, .014, -.050, -.024), (.034, .015, -.080, -.036), (.044, .012, -.108, -.034)]
            m.sheet([[_add(a, (s * x + w * v, y_ - .006 * abs(v), z_ + .004 * v)) for v in (-1, -.3, .3, 1)] for x, w, y_, z_ in tail], trim, 4, .003)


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
    black, helmet = m.swatch("#17181a", "smooth"), spec["hat"] in rider_wear.HELMETS
    if style == "goggles":
        big = spec["hat"] in rider_wear.FULL                # they fill a helmet's opening
        us = [.5 + (.42 if big else .36) * (k / 24 - .5) for k in range(25)]
        top, end = (.668, .574) if big else (.648, .586)
        for y0, y1, out, uv in ((top, end, .012, m.swatch(spec["hatTrim"], "smooth")), (top - .008, end + .008, .0165, m.swatch({"amber": "#e08a20", "dark": "#1a1d22", "silver": "#a8b4c0", "gold": "#d8a028", "blue": "#2a70d0", "fire": "#d8481c", "green": "#2aa050", "purple": "#7a3ac0"}[spec["lens"]], "glass"))):
            span = us if out < .013 else us[2:-2]
            rows = [[h.at(u, y0 + .003, 0) for u in span], [h.at(u, y0, out) for u in span], [h.at(u, y1 + (.010 if abs(u - .5) < .02 else 0), out) for u in span], [h.at(u, y1 - .003, 0) for u in span]]
            m.grid(rows, uv, 4, flip=_outwards_from(rows[1][11], rows[1][12], rows[2][11], h))
        frame = [h.at(u, top + .002, .012) for u in us] + [h.at(us[-1], .617, .012)] + [h.at(u, end - .002 + (.010 if abs(u - .5) < .02 else 0), .012) for u in reversed(us)] + [h.at(us[0], .617, .012)]
        m.tube(frame + [frame[0]], .0045, m.swatch(spec["hatTrim"], "smooth"), 4, 5, solid=False, more=1)
        if helmet:
            return                                          # their strap is the helmet's
        rows = [[h.at(j / 40, v, .012 if spec["hair"] == "none" else .018) for j in range(-15, 16)] for v in (.633, .631, .608, .606)]
        m.grid(rows, black, 4, flip=_outwards_from(rows[1][15], rows[1][16], rows[2][15], h))
        return
    for s in (1, -1):
        if style == "patch" and s < 0:
            continue
        c, side = h.at(.5 - s * .078, .616, .010), h.at(.5 - s * .235, .620, .004)
        size = (.021 * h.size, (.015 if style == "shades" else .018) * h.size, .004)
        turn = s * .42
        if style == "round":
            ring = [_add(c, (math.cos(turn) * math.cos(a) * size[0], math.sin(a) * size[1] * 1.05, -math.sin(abs(turn)) * s * math.cos(a) * size[0])) for a in [2 * math.pi * (k % 24) / 24 for k in range(25)]]
            m.tube(ring, .0022, m.swatch("#c8a040", "metal"), 4, 5, solid=False)
        else:
            outline = [(_pow(math.sin(a), 3.2) * (1.06 - .14 * max(0, -math.cos(a))), _pow(math.cos(a), 3.2)) for a in [2 * math.pi * k / 24 for k in range(24)]]
            rows = [[_add(c, (math.cos(turn) * dx * size[0], dy * size[1], -math.sin(abs(turn)) * s * dx * size[0] + dz)) for dx, dy in shape] for dz, far in ((.0045, .93), (.0040, 1), (-.006, 1)) for shape in [[(dx * far, dy * far) for dx, dy in outline]]]
            m.grid(rows, m.swatch("#17181a", "glass") if style == "shades" else black, 4, closed=True, solid=True)
            if style == "shades":
                rim = [_mix3(a, b, .5) for a, b in zip(rows[1], rows[2])]
                m.tube(rim + [rim[0]], .0022, black, 4, 5, solid=False, more=1)
        if style != "patch":
            m.tube([_add(c, (s * size[0] * .95, .006, -.008)), _mix3(_add(c, (s * size[0] * .95, .006, -.008)), side, .5), side, h.at(.5 - s * .27, .604, .006)], .0026, black if style == "shades" else m.swatch("#c8a040", "metal"), 4, 5)
    if style == "patch":
        band = [h.at(j / 20, .655 - .034 * math.sin(2 * math.pi * (j / 20 - .25)) * 1.0, .006 if spec["hair"] == "none" else .012) for j in range(21)]
        m.tube(band, .003, black, 4, 5, solid=False)
    else:
        m.tube([h.at(.462, .620, .013), h.at(.5, .624, .013), h.at(.538, .620, .013)], .0028, black if style == "shades" else m.swatch("#c8a040", "metal"), 4, 5)


# ---- the body ------------------------------------------------------------------------------------------------------------------
SLEEVES = {"tee": .40, "tank": 0, "long": 1, "jersey": 1, "sweat": 1, "hoodie": 1, "flannel": 1, "jacket": 1, "puffer": 1, "suit": 1, "vest": 1, "overalls": .40, "robe": 1, "armor": 1, "space": 1, "bare": 0}
# how far the cloth stands off the body
LOOSE = {"tee": .012, "tank": .004, "long": .010, "jersey": .017, "sweat": .021, "hoodie": .025, "flannel": .018, "jacket": .020, "puffer": .027, "suit": .012, "vest": .011, "overalls": .014, "robe": .018, "armor": .016, "space": .030, "bare": 0}
# how much it falls straight from the chest and along the arm, and does not follow the waist and the wrist
HANG = {"tee": .6, "tank": .25, "long": .45, "jersey": .75, "sweat": .85, "hoodie": .9, "flannel": .8, "jacket": .8, "puffer": 1, "suit": .35, "vest": .2, "overalls": .3, "robe": .5}
RIBBED = {"sweat": .012, "hoodie": .015, "jacket": .009, "puffer": .010}        # a tight band at the hem and the cuffs, and how far the cloth falls over it
TROUSERS = {"pants": (1, .011), "jeans": (1, .010), "baggy": (1, .020), "cargo": (1, .016), "sweats": (1, .016), "race": (1, .016), "shorts": (.48, .022), "long": (0, 0), "armor": (1, .012)}
LEG_HANG = {"pants": .35, "jeans": .30, "baggy": 1, "cargo": .7, "sweats": .6, "race": .3}
# where a top ends over the trousers; one that is not here goes on into them
HEMS = {"tee": -.060, "tank": -.040, "long": -.050, "sweat": -.052, "hoodie": -.058, "flannel": -.085, "jacket": -.045, "puffer": -.040, "suit": -.100, "jersey": -.070, "vest": .009}
FOLDS = {"tee": .0040, "long": .0036, "sweat": .0062, "hoodie": .0070, "flannel": .0050, "jacket": .0050, "suit": .0016, "jersey": .0050, "vest": .0014, "robe": .0050, "space": .0030, "overalls": .0030, "tank": .0014}
OPEN = .088                                                 # half of the open shirt's gap, round the trunk


def body_rows(spec):
    """(height, half width, forward, back) of the trunk, from the neck down."""
    fat, muscle, broad, hip, bust = spec["weight"], spec["muscle"], spec["shoulders"], spec["hips"], spec["bust"]
    big, thin = max(0, fat), max(0, -fat)
    k = lambda v, w: v * (1 + .10 * fat) + w * big - .006 * thin
    s = 1 + .13 * broad + .09 * muscle
    belly = .085 * big ** 1.4
    waist = 1 - .13 * bust - .10 * max(0, hip) - .05 * muscle * (1 - big)
    chest = .020 * muscle
    return [(.462, .066, .060, -.062), (.452, .098 * s, .062, -.072), (.436, .138 * s, .070 + chest * .3, -.083), (.412, .156 * s, .080 + chest * .5, -.092), (.375, k(.162, .02) * s, .094 + chest + .008 * bust, -.104 - chest * .4),
            (.320, k(.160, .03) * (1 + .5 * (s - 1)), .100 + chest + .018 * bust + belly * .35, -.104), (.265, k(.152, .04), .097 + chest * .5 + .010 * bust + belly * .7, -.098), (.190, k(.142, .06) * waist, .094 + belly, -.090 - .01 * big),
            (.115, k(.140, .07) * waist, .095 + belly * 1.05, -.090 - .015 * big), (.045, k(.152, .06) * (1 + .10 * hip), .100 + belly * .85, -.100 - .02 * big), (-.020, k(.162, .05) * (1 + .15 * hip), .100 + belly * .45, -.112 - .02 * big - .012 * hip),
            (-.070, k(.156, .04) * (1 + .15 * hip), .084 + belly * .1, -.104 - .02 * big), (-.105, k(.140, .03) * (1 + .12 * hip), .056, -.086), (-.135, .098, .034, -.056), (-.155, .030, .02, -.03)]


@functools.lru_cache(maxsize=64)
def _body(fat, muscle, broad, hip, bust):
    return Curve(sorted(body_rows({"weight": fat, "muscle": muscle, "shoulders": broad, "hips": hip, "bust": bust})))


def _trunk_bone(y):
    return 3 if y > .36 else 2 if y > .22 else 1 if y > .035 else 0


def _flesh(spec, u, y):
    """How far the chest, back, belly and seat stand out here."""
    v = u % 1
    a, back = abs(v - .5), min(v, 1 - v)
    muscle, bust, big = spec["muscle"], spec["bust"], max(0, spec["weight"])
    lean = 1 - big
    out = (.004 + .011 * muscle * (1 - bust)) * _bump(a, .075, .055) * _bump(y, .335, .045) + .044 * bust * _bump(a, .088, .050) * _bump(y, .318, .042) - .012 * bust * _bump(a, 0, .032) * _bump(y, .322, .040)
    out += -(.003 + .005 * muscle) * _bump(a, 0, .022) * _bump(y, .335, .06)
    out += -(.004 + .006 * muscle) * _bump(back, 0, .025) * _bump(y, .20, .16) + (.004 + .006 * muscle) * _bump(back, .085, .045) * _bump(y, .345, .045)      # the spine and the shoulder blades
    out += .012 * (1 + .5 * spec["hips"]) * _bump(back, .075, .05) * _bump(y, -.045, .045) - .010 * _bump(back, 0, .020) * _bump(y, -.075, .045)                 # the seat
    if spec["top"] in ("bare", "tank") and muscle > 0:
        for h_ in (.225, .175, .125):
            out += .0055 * muscle * lean * _bump(a, .040, .022) * _bump(y, h_, .016)
    return out


def _ease(v):
    v = max(0.0, min(1.0, v))
    return v * v * (3 - 2 * v)


def _give(spec, u, y):
    """How far the top stands off the trunk here."""
    top = spec["top"]
    give, hem = LOOSE[top], HEMS.get(top, -9)
    if top in RIBBED:
        give += RIBBED[top] * _bump(y, hem + .066, .024)
        give += (.007 - give) * _ease((hem + .046 - y) / .010)
    elif top in ("tee", "long", "jersey", "flannel"):       # it opens a little downwards
        give += .006 * _ease((.12 - y) / .16)
    if top not in ("armor", "space", "robe"):
        give *= 1 - .6 * _ease((y - .400) / .055)           # it lies on the shoulders and meets the neck
        if "belt" in spec["extras"] or spec["bottom"] == "long":
            give = min(give, _mix(.005, give, _ease(abs(y - .031) / .055)) if spec["bottom"] != "long" else _mix(.003, give, _ease((y - .050) / .060)))
    if top == "flannel" and y < .44:
        give -= .013 * _ease((OPEN + .012 - abs(u % 1 - .5)) / .014)
    return give


def on_body(spec, u, y, out=0.0, bare=False):
    """A place on the clothes, or (bare) on the body in them: u as on the head."""
    trunk = _body(spec["weight"], spec["muscle"], spec["shoulders"], spec["hips"], spec["bust"])
    w, f, b = trunk(y)
    flesh = _flesh(spec, u, y)
    if not bare:
        fall = HANG.get(spec["top"], 0) * _ease((.330 - y) / .07)
        if spec["bottom"] == "long" or "belt" in spec["extras"]:
            fall *= _ease((y - .040) / .12)                 # held in at the waist
        if fall:
            cw, cf, cb = trunk(.330)
            w, f, b = w + fall * max(0, cw - w), f + fall * .7 * max(0, cf - f), b - fall * .6 * max(0, b - cb)
            flesh += fall * max(0, (.75 if y > .1 else .75 * _ease((y + .16) / .26)) * _flesh(spec, u, .318) - flesh)
        out += _give(spec, u, y)
    grow = out + flesh
    s, c = _pow(math.sin(2 * math.pi * u), 2.3), _pow(-math.cos(2 * math.pi * u), 2.3)
    return (s * (w + grow), y, c * ((f if c > 0 else -b) + grow))


def _quilt(v, step=.056):
    """The rolls of a quilted jacket."""
    return .013 * abs(math.sin(math.pi * v / step)) ** .6 - .005


def _creases(spec, u, y):
    """The folds of a loose top: from the armpits inwards, and gathered over the hem."""
    top = spec["top"]
    if top == "puffer":
        return _quilt(y - HEMS[top] - .046) * _ease((y - HEMS[top] - .046) / .01) * (1 - _ease((y - .40) / .05))
    k = FOLDS.get(top, 0)
    if not k:
        return 0.0
    hem = HEMS.get(top, -.05)
    if top in RIBBED and y < hem + .048:
        return 0.0
    a = abs(abs(2 * (u % 1) - 1) - .5)                      # 0 at the sides
    w = 2 * math.pi * u
    return k * (math.sin(46 * y + 26 * a + 2 * math.sin(2 * w) + 1.3 * math.sin(3 * w)) * (_bump(y, hem + .11, .065) + .8 * _bump(y, .30, .08) * _bump(a, .10, .12)) + .55 * math.sin(7 * w + 14 * y) * _bump(y, hem + .05, .10))


def _strip(m, spec, us, y0, y1, out, uv, rows=2, edge=.0, bare=False):
    """A piece of cloth or plate lying on the body; edge: how thick its rim is."""
    rows = max(rows, round(abs(y1 - y0) / .03))
    lines = [[on_body(spec, u, _mix(y0, y1, i / rows), out, bare) for u in us] for i in range(rows + 1)]
    if edge:                                                # the rim goes in to the cloth
        rim = lambda line: [line[0]] + line + [line[-1]]
        inner = [[on_body(spec, u, _mix(y0, y1, i / rows), out - edge, bare) for u in us] for i in range(rows + 1)]
        lines = [rim(inner[0])] + [[p[0]] + q + [p[-1]] for p, q in zip(inner, lines)] + [rim(inner[-1])]
    i = len(lines) // 2
    j = len(lines[0]) // 2
    a, b, c = lines[i][j - 1], lines[i][j], lines[i - 1][j - 1]
    n = _cross(_sub(b, a), _sub(a, c))
    m.grid(lines, uv, lambda p, i: _trunk_bone(p[1]), flip=_dot(n, (a[0], 0, a[2])) < 0)


def _limb(m, ring, places, bones, area, roll=None):
    """An arm, a leg or its cloth: ring(place, out) in rows; area: its part of the picture, down by place.
    roll: how far the cloth's end turns in."""
    rows, at, tied = [ring(t, 0) for t in places], list(places), list(bones)
    if roll:
        for out, back in ((-.4 * roll, -.004), (-roll, .004)):
            rows.append(ring(places[-1] - back, out))
            at.append(places[-1])
            tied.append(bones[-1])
    m.grid(rows, lambda a, b: area(a, max(0, min(1, at[round(b * (len(at) - 1))]))), tied, closed=True, solid=True)


ARM_SHAPE = Curve(((.095, .030, .3), (.140, .036, .5), (.172, .0465, .9), (.205, .0520, 1.1), (.250, .0510, 1.15), (.320, .0460, 1), (.385, .0405, .6), (.420, .0410, .6), (.465, .0435, .9), (.520, .0400, .8), (.590, .0335, .4), (.640, .0290, .2), (.668, .0285, .1)))
LEG_SHAPE = Curve(((.030, .066, 1, .080, -.004), (.060, .078, 1, .083, -.004), (.100, .083, 1, .085, -.004), (.170, .081, 1, .086, -.003), (.290, .073, 1, .079, -.004), (.400, .062, .7, .070, -.005), (.460, .057, .5, .066, -.002), (.515, .054, .5, .064, -.008),
                   (.590, .057, 1, .066, -.024), (.680, .053, .9, .069, -.040), (.800, .041, .4, .072, -.058), (.905, .036, .2, .075, -.074), (.960, .037, .1, .076, -.080)))


def _spaced(a, b, step):
    n = max(1, round((b - a) / step))
    return [a + (b - a) * i / n for i in range(n + 1)]


def _arm_size(spec, x, cloth):
    """The arm's radius at x, and how far its middle hangs under the bone."""
    arm = 1 + .22 * spec["weight"] + .42 * spec["muscle"]
    r, how = ARM_SHAPE(x)
    r *= 1 + (arm - 1) * how
    if not cloth:
        return r, 0.0
    top = spec["top"]
    give, t = LOOSE[top] * _mix(.45, .85, _ease((x - .12) / .07)), (x - .095) / .573
    give += {"robe": .045, "space": .012}.get(top, 0) * max(0, t - .35) ** 1.3
    if SLEEVES[top] < 1:
        give += .007 * _ease((x - .20) / .12)
    else:                                                   # a sleeve goes on as wide as it is over the elbow
        give += HANG.get(top, 0) * max(0, .041 * (1 + (arm - 1) * .5) - r) * _ease((x - .38) / .10)
    if top in RIBBED:
        give += RIBBED[top] * .8 * _bump(x, .598, .022)
        give += (.006 - give) * _ease((x - .612) / .020)
    return r + give, .62 * max(0, give - .005)


def arm_ring(spec, s, x, out, cloth, count):
    """The points round an arm or its sleeve at x."""
    r, sag = _arm_size(spec, x, cloth)
    r, muscle, fold = r + out, spec["muscle"], FOLDS.get(spec["top"], 0)
    y = .408 + .0091 * min(1, max(0, (x - .10) / .06)) - .0079 * min(1, max(0, (x - .15) / .25)) if x < .4 else .4092 - .0063 * (x - .4) / .26
    line = []
    for k in range(count):
        w = 2 * math.pi * k / count
        far = r + (.004 + .010 * muscle) * _bump(x, .285, .055) * max(0, math.sin(w)) + (.003 + .006 * muscle) * _bump(x, .270, .07) * max(0, -math.sin(w)) + (.002 + .004 * muscle) * _bump(x, .470, .05) * max(0, math.cos(w + .6))
        if cloth and spec["top"] == "puffer":
            far += _quilt(x - .612, .052) * _ease((.612 - x) / .01) * _ease((x - .15) / .05)
        elif cloth:                                         # gathered at the elbow and over the cuff
            tight = 1 - _ease((x - .612) / .02) if spec["top"] in RIBBED else 1
            far += fold * tight * (math.sin(118 * x + 2 * math.sin(w) + math.sin(2 * w)) * (_bump(x, .40, .07) + .9 * _bump(x, .575, .055)) + .5 * math.sin(80 * x - 2 * w) * _bump(x, .22, .06))
        line.append((s * x, y - sag - far * math.cos(w) * (1 - .24 * max(0, min(1, (x - .59) / .06)) * (not cloth)), -.014 + far * math.sin(w)))
    return line


def _leg_size(spec, y, cloth):
    """The leg's radius y below the hip, and where its middle is."""
    leg = 1 + .24 * spec["weight"] + .20 * spec["muscle"]
    r, how, x, z = LEG_SHAPE(y)
    r *= 1 + (leg - 1) * how
    if cloth:
        bottom = spec["bottom"]
        give = TROUSERS[bottom][1] * (1 - .25 * _ease((y - .74) / .06))
        hang = LEG_HANG.get(bottom, 0)
        give += hang * max(0, .066 * (1 + (leg - 1) * .7) - r) * _ease((y - .40) / .16) + .008 * (hang < .5) * hang * _ease((y - .78) / .12)
        if bottom == "sweats":                              # falls over a band at the ankle
            give += .010 * _bump(y, .875, .026)
            give += (.006 - give) * _ease((y - .900) / .016)
        elif bottom == "shorts":
            give += .008 * _ease((y - .25) / .2)
        if spec["shoes"] in BOOTS and TROUSERS[bottom][0] == 1:
            give += (.004 - give) * _ease((y - BOOTS[spec["shoes"]] + .05) / .03)
        z += .5 * give * _ease((y - .5) / .1) * (hang > .5)     # falls behind the shin
        r += give
    return r, x, z


def leg_ring(spec, s, y, out, cloth, count):
    r, x, z = _leg_size(spec, y, cloth)
    r, muscle, bottom = r + out, spec["muscle"], spec["bottom"]
    gather = {"jeans": .0040, "pants": .0040, "baggy": .0085, "cargo": .0065, "sweats": .0060, "race": .0044, "shorts": .0040}.get(bottom, 0)
    line = []
    for k in range(count):
        w = 2 * math.pi * k / count
        front, inside = -math.cos(w), -s * math.sin(w)
        far = r + (.003 + .008 * muscle) * _bump(y, .27, .10) * max(0, front) + .009 * _bump(y, .620, .075) * max(0, -front) ** 1.5 + .012 * _bump(y, .085, .055) * max(0, -front) ** 1.5 - .004 * _bump(y, .640, .08) * max(0, front) + .004 * _bump(y, .478, .03) * max(0, front) - .003 * _bump(y, .20, .1) * max(0, inside)
        if cloth:
            low = _bump(y, .885, .062) if bottom != "sweats" else _bump(y, .83, .05)
            far += gather * (math.sin(98 * y + 2.4 * math.sin(w) + math.sin(2 * w)) * (_bump(y, .49, .07) + 1.1 * low) + .6 * math.sin(70 * y + 3 * w) * _bump(y, .13, .07) * max(0, front))
        px = s * x + far * math.sin(w)
        line.append((s * max(.0015, s * px), -y, z + far * front))        # the legs meet, they do not cross
    return line


BOOTS = {"race": .70, "cowboy": .74, "work": .86}           # trousers go into these, this far down


def _band(m, rings, bones, colour):
    """A knitted band: rings of points, its ribs running across it."""
    m.grid(rings, m.swatch(colour, "rib"), bones, closed=True)


def draw_body(m, spec):
    top, loose = spec["top"], LOOSE[spec["top"]]
    area, sides = m.area(TORSO), m.fine(40, 16)
    fine = 1.45 if top == "puffer" else 1.2 if FOLDS.get(top, 0) > .0045 else 1     # rows enough for the folds
    step = .019 / m.detail / fine
    high, low, hem = .462, -.155, HEMS.get(top)
    trousers = min(.016, TROUSERS[spec["bottom"]][1])
    # the rows leave a space at each place the back bends
    parts = [_spaced(-.462, -.383, step), _spaced(-.340, -.242, step), _spaced(-.200, -.058, step), _spaced(-.014, .155, step)]
    heights = [-y for part in parts for y in part]
    if top in RIBBED:                                       # and are close where the band begins
        heights = sorted([y for y in heights if abs(y - hem - .041) > .008] + [hem + .047, hem + .035], reverse=True)
    us = [j / sides for j in range(sides)]
    if top == "flannel":                                    # a step at each side of the gap
        us = sorted([u for u in us if min(abs(abs(u - .5) - OPEN + .003), abs(abs(u - .5) - OPEN - .013)) > .006] + [.5 + s * v for s in (-1, 1) for v in (OPEN - .003, OPEN + .013)])
    place = lambda ys: lambda a, b: area(a if top != "flannel" else (us + [1.0])[round(a * len(us))], (high - ys[round(b * (len(ys) - 1))]) / (high - low))

    def cloth(y, out=0.0):
        return [on_body(spec, u, y, out + _creases(spec, u, y)) for u in us]

    def below(y):                                           # trousers: their own thickness
        return [on_body(spec, u, y, (trousers if spec["bottom"] != "long" else .002) * (1 if y < hem else -1), True) for u in us]
    if hem is None:
        rows = [cloth(y) if y > -.10 else [on_body(spec, u, y, loose * .4, True) for u in us] for y in heights]
        m.grid(rows, place(heights), [_trunk_bone(y) for y in heights], closed=True, solid=True)
    else:
        ys = [y for y in heights if y > hem + .006] + [hem]
        thick = LOOSE[top] + .010
        rows = [cloth(y) for y in ys] + [cloth(hem - .002, -.004), cloth(hem + .010, -min(thick, .016))]
        m.grid(rows, place(ys + [hem, hem]), [_trunk_bone(y) for y in ys] + [_trunk_bone(hem)] * 2, closed=True, solid=True)
        ys = [hem + .022, hem + .008] + [y for y in heights if y < hem]
        m.grid([below(y) for y in ys], lambda a, b: area(a, max((high - hem + .006) / (high - low), (high - ys[round(b * (len(ys) - 1))]) / (high - low))), 0, closed=True, solid=True)
    if top in RIBBED:
        n, dark = 4, shade(rgb(spec["topColor"]), .80) if top != "sweat" else rgb(spec["topTrim"])
        for q in range(n):
            quarter = [(q + j / 9) / n for j in range(10)]
            rows = [[on_body(spec, u, y, o) for u in quarter] for y, o in ((hem + .043, -.002), (hem + .040, .0035), (hem + .020, .0045), (hem + .001, .0035), (hem - .003, -.003))]
            m.grid(rows, m.swatch(dark, "rib"), 0, flip=_dot(_cross(_sub(rows[1][5], rows[1][4]), _sub(rows[2][4], rows[1][4])), (rows[1][4][0], 0, rows[1][4][2])) < 0)
    sleeve = SLEEVES[top]
    arms, legs, round_ = m.area(ARM), m.area(LEG), m.fine(16, 10)
    for s, (collar, upper, fore, wrist, hand) in ((1, (21, 16, 17, 18, 19)), (-1, (13, 8, 9, 10, 11))):
        at_x = lambda t: .095 + .573 * t
        to_t = lambda x: (x - .095) / .573
        close = .025 / m.detail / (1.6 if top == "puffer" else 1.35 if FOLDS.get(top, 0) > .0045 else 1)
        tie = lambda x: collar if x < .15 else upper if x < .40 else fore if x < .66 else wrist
        xs = [.095, .118, .140] + _spaced(.172, .384, .024 / m.detail) + _spaced(.420, .640, .025 / m.detail) + [.654, .668]
        if sleeve < 1:                                      # bare arms, from inside the sleeve
            start = .095 if not sleeve else .095 + .573 * sleeve - .045
            line = [x for x in xs if x >= start]
            _limb(m, lambda t, out: arm_ring(spec, s, at_x(t), out, False, round_), [to_t(x) for x in line], [tie(x) for x in line], arms)
        if sleeve:
            end = .660 if sleeve == 1 else .095 + .573 * (sleeve + .030)
            line = [.095, .118, .140] + _spaced(.172, .384, close) + _spaced(.420, .640, close)
            line = [x for x in line if x < end - .006] + [end]
            _limb(m, lambda t, out: arm_ring(spec, s, at_x(t), out, True, round_), [to_t(x) for x in line], [tie(x) for x in line], arms, roll=.008 + loose * .5 + (.018 if top == "robe" else 0) if top not in RIBBED else .004)
            if top in RIBBED:
                _band(m, [arm_ring(spec, s, x, o, True, round_) for x, o in ((.628, -.002), (.631, .0035), (.648, .0045), (.664, .0035), (.667, -.004))], fore, shade(rgb(spec["topColor"]), .80) if top != "sweat" else spec["topTrim"])
        deep = lambda t: lambda a, b: arms(a, t + .05 * b)
        arm = _arm_size(spec, .172, False)[0] / .0465
        out = _arm_size(spec, .172, True)[0] - _arm_size(spec, .172, False)[0] if sleeve else 0
        r = .0500 * (1 + (arm - 1) * .8) + out * .9
        m.ball((s * .158, .3890 - .8 * out - .02 * (arm - 1), -.014), (r, r, r * 1.05), deep(.13), upper, 14, 9)                 # the round of the shoulder
        r, sag = _arm_size(spec, .402, sleeve == 1)
        m.ball((s * .402, .409 - sag, -.016), (r * .99, r * .97, r), deep(.53), upper, 12, 7)                         # and of the elbow
        draw_hand(m, spec, s, wrist, hand)
        # legs
        length = TROUSERS[spec["bottom"]][0]
        thigh, shin, foot = (23, 24, 25) if s > 0 else (27, 28, 29)
        at_y, to_u = lambda t: .045 + .915 * t, lambda y: (y - .045) / .915
        tie_leg = lambda y: 0 if y < .08 else thigh if y < .49 else shin if y < .94 else foot
        close = .032 / m.detail / (1.45 if spec["bottom"] in ("baggy", "cargo", "sweats") else 1)
        if length < 1:
            ys = [.030, .045, .062, .078] + _spaced(.092, .466, .032 / m.detail) + _spaced(.512, .905, .032 / m.detail) + [.930, .960]
            line = [y for y in ys if not length or y > .045 + .915 * length - .05]
            _limb(m, lambda t, out: leg_ring(spec, s, at_y(t), out, False, round_), [to_u(y) for y in line], [tie_leg(y) for y in line], legs)
        if length:
            end = {"jeans": .972, "pants": .966, "baggy": .985, "cargo": .966, "sweats": .940}.get(spec["bottom"], .950) if length == 1 else .045 + .915 * (length + .026)
            end = BOOTS.get(spec["shoes"], end) if length == 1 else end      # tucked into boots
            ys = [.030, .045, .062, .078] + _spaced(.092, .466, close) + _spaced(.512, .905, close) + [.930, .960]
            line = [y for y in ys if y < end - .008] + [end]
            _limb(m, lambda t, out: leg_ring(spec, s, at_y(t), out, True, round_), [to_u(y) for y in line], [tie_leg(y) if y < .95 else shin for y in line], legs, roll=.012 if spec["bottom"] != "sweats" else .004)
            if spec["bottom"] == "sweats" and spec["shoes"] not in BOOTS:
                _band(m, [leg_ring(spec, s, y, o, True, round_) for y, o in ((.908, -.002), (.911, .0035), (.926, .0045), (.943, .0035), (.946, -.004))], shin, shade(rgb(spec["bottomColor"]), .82))
        r, x, z = _leg_size(spec, .489, length == 1)
        m.ball((s * x, -.489, z), (r * .97, r, r * 1.0), lambda a, b: legs(a, .465 + .04 * b), thigh, 12, 8)      # the knee
        draw_shoe(m, spec, s, shin, foot)
    if spec["bottom"] == "long" or top == "robe":
        draw_dress(m, spec, top == "robe")
    draw_top(m, spec)
    draw_bottom(m, spec)


def draw_dress(m, spec, robe):
    """A dress's skirt, or a robe's: to the feet, in deep folds, wider and wider."""
    waist, end = .055, -.955 if not robe else -.92
    drape, stops, sides, folds = m.area(DRAPE), [], m.fine(60, 36), 12 if not robe else 10
    big, hip, out = max(0, spec["weight"]), max(0, spec["hips"]), LOOSE[spec["top"]] * .6 if robe else .004
    ys = [.055, .035, .015, -.010, -.035] + [-y for y in _spaced(.085, .455, .035 / m.detail)] + [-y for y in _spaced(.535, .92, .035 / m.detail)]
    ys = [y for y in ys if y > end + .012] + [end, end - .001]
    trunk = _body(spec["weight"], spec["muscle"], spec["shoulders"], spec["hips"], spec["bust"])
    for i, y in enumerate(ys):
        t = (waist - y) / (waist - end)
        w0, f0, b0 = trunk(max(y, -.03))                    # over the hips it lies on the body
        flare = .085 * t if robe else .150 * t ** 1.25
        w = max(w0, .150 + .03 * hip) + .012 + .012 * _ease(t * 6) + out + flare
        d = max(f0, -b0) + .014 + out + flare * (1 - .3 * big)
        deep = (.013 if robe else .024) * t ** .8
        line = []
        for k in range(sides):
            a = 2 * math.pi * k / sides
            pleat = deep * (math.cos(folds * a + 1.2 * math.sin(3 * t)) + .35 * math.cos((folds - 5) * a + 2)) - (.006 if i == len(ys) - 1 else 0)
            front = d + pleat if math.cos(a) > 0 else d - flare * (.45 if robe else .78) - .012 * t + pleat * .7      # flatter in front, for the lap
            line.append((math.sin(a) * (w + pleat), y, -.004 - math.cos(a) * front))
        stops.append(line)

    def follow(p, i):                                       # the lap goes with the legs, so it sits down with them
        if p[1] > -.06:
            return 0
        if p[1] > -.50:
            return 23 if p[0] > 0 else 27
        return 24 if p[0] > 0 else 28
    first = len(m.t)
    m.grid(stops, lambda a, b: drape(a, max(0, min(1, (waist - ys[round(b * (len(ys) - 1))]) / (waist - end)))), follow, closed=True, flip=None)
    m.both_sides(first)
    if not robe:                                            # a sash, and a border sewn round the hem
        trim = m.swatch(spec["bottomTrim"], "cloth")
        for y0, y1, r in ((.060, .022, .0045),):
            ring = lambda y, o: [tuple(v * (1 + o / .16) if n != 1 else v for n, v in enumerate(p)) for p in _between(stops, ys, y)]
            m.grid([ring(y0, -.002), ring(y0 - .003, r), ring((y0 + y1) / 2, r + .003), ring(y1 + .003, r), ring(y1, -.002)], trim, 0, closed=True)
        c = _add(_between(stops, ys, .040)[0], (0, 0, -.012))    # its bow at the back
        for s in (1, -1):
            m.tube([c, _add(c, (s * .035, .020, -.016)), _add(c, (s * .068, .016, -.012)), _add(c, (s * .060, -.014, -.012)), _add(c, (s * .026, -.012, -.012)), c], [.008, .015, .017, .016, .011, .006], trim, 0, 6, squash=.45, up=(0, 0, 1))
            m.tube([c, _add(c, (s * .020, -.06, -.016)), _add(c, (s * .038, -.15, -.030))], [.007, .015, .019], trim, 0, 5, squash=.25, up=(0, 0, 1))
        m.ball(_add(c, (0, 0, -.008)), (.014, .015, .011), trim, 0, 8, 5)


def _between(rows, ys, y):
    """The row at height y, from the rows at heights ys (falling)."""
    for i in range(len(ys) - 1):
        if ys[i] >= y >= ys[i + 1]:
            t = (ys[i] - y) / ((ys[i] - ys[i + 1]) or 1)
            return [_mix3(a, b, t) for a, b in zip(rows[i], rows[i + 1])]
    return rows[0]


def draw_hand(m, spec, s, wrist, hand):
    style, k = spec["gloves"], spec["handSize"] * (1.35 if spec["gloves"] == "big" else 1)
    metal = spec["top"] == "armor" and style != "none" or spec["head"] == "robot" and style == "none"
    uv = m.swatch(spec["skin"], "metal" if metal else "skin") if style == "none" else m.swatch(spec["gloveColor"], "metal" if metal else "leather" if style == "race" else "cloth")
    x0, y, z = .655, .402, -.002
    at = lambda v, up, across: (s * (x0 + v * k), y + up * k, z + across * k)
    fat = 1.14 if style in ("gloves", "race") else 1.35 if style == "big" else 1
    palm = [(-.012, .0265, .82), (.012, .0285, .66), (.032, .0355, .46), (.058, .0405, .40), (.082, .0400, .36), (.100, .0370, .32), (.108, .0300, .26)]
    n, rows = m.fine(14, 10), []
    for v, half, thick in palm:
        rows.append([at(v, half * thick * fat ** .5 * -_pow(math.cos(2 * math.pi * j / n), 2.6) - .002, half * _pow(math.sin(2 * math.pi * j / n), 2.6)) for j in range(n)])
    m.grid(rows, uv, wrist, closed=True, solid=True)
    fingers = ((.0285, .0090, .080), (.0098, .0096, .089), (-.0090, .0092, .082), (-.0268, .0080, .064))
    if style == "big":                                      # a cartoon hand has three
        fingers = ((.025, .0125, .078), (.000, .0130, .084), (-.025, .0120, .072))
    for i, (across, r, long_) in enumerate(fingers):
        r *= fat ** .8
        spread = across * .12
        m.tube([at(.090, 0, across), at(.104, .001, across), at(.104 + long_ * .42, -.003, across + spread * .4), at(.104 + long_ * .78, -.013, across + spread * .6), at(.104 + long_ * .97, -.024, across + spread * .6), at(.104 + long_ * 1.04, -.029, across + spread * .6)],
               [r * .9 * k, r * 1.06 * k, r * 1.02 * k, r * .92 * k, r * .72 * k, r * .22 * k], uv, hand, 5, more=1 if m.detail < .9 else 2)
        if style == "race":                                 # the padded backs
            m.ball(at(.104 + long_ * .22, r * .85, across), (long_ * .19 * k, .0035 * k, r * .72 * k), m.swatch(spec["topTrim"], "smooth"), hand, 6, 4)
    r = .0110 * fat
    m.tube([at(.022, -.002, .020), at(.044, -.004, .040), at(.066, -.008, .054), at(.086, -.013, .060), at(.098, -.017, .061)], [r * 1.25 * k, r * 1.2 * k, r * k, r * .85 * k, r * .3 * k], uv, wrist, 7, more=2)
    if style == "race":
        m.ball(at(.062, .0125, 0), (.030 * k, .0050 * k, .030 * k), m.swatch(spec["topTrim"], "smooth"), wrist, 10, 4, power=3)
    if style == "big":
        for across in (-.013, 0, .013):
            m.tube([at(.045, .017, across), at(.075, .0175, across)], .0022 * k, m.swatch("#30343a", "smooth"), wrist, 4)
    if style != "none":
        cuff = m.swatch(shade(rgb(spec["gloveColor"]), .6) if style != "race" else spec["topTrim"], "cloth")
        r = max(1, k * .9) * (1.12 if LOOSE[spec["top"]] > .012 else 1)
        m.tube([(s * .612, .404, -.004), (s * .614, .404, -.004), (s * .632, .404, -.004), (s * .655, .4035, -.003), (s * .673, .403, -.003), (s * .676, .403, -.003)], [.034 * r, .0425 * r, .0415 * r, .0375 * r, .0375 * r, .030 * r], cuff, wrist, 12, more=2)
        if style in ("gloves", "race"):
            m.box((s * .640, .404 + .040 * r, -.004), (.030, .006, .034), m.swatch(shade(rgb(spec["gloveColor"]), .45), "smooth"), wrist)


# along a foot: how far forward, half width, height, and how far its middle is to the inside
FOOT = Curve(((-.131, .010, .040, 0), (-.126, .024, .066, 0), (-.112, .035, .090, 0), (-.075, .040, .106, 0), (-.030, .0415, .096, .001), (.020, .0465, .072, .002), (.065, .0505, .057, .004), (.105, .0470, .048, .006), (.135, .0365, .041, .008), (.152, .020, .032, .009), (.158, .006, .020, .009)))
SOLE = Curve(((-.135, .008, 0), (-.128, .028, 0), (-.105, .040, 0), (-.060, .0425, 0), (-.010, .0425, .001), (.040, .0500, .003), (.080, .0535, .005), (.115, .0485, .007), (.145, .0330, .009), (.163, .010, .010)))


def draw_shoe(m, spec, s, shin, foot):
    style, k, x = spec["shoes"], spec["footSize"], s * .077
    bare = style == "bare"
    kind = "skin" if bare else "leather" if style != "sneakers" else "cloth"
    uv = m.swatch(spec["skin"] if bare else spec["shoeColor"], kind)
    trim, sole = m.swatch(spec["shoeTrim"], "cloth"), m.swatch("#1d1d1f" if style != "sneakers" else "#f0f0ee", "smooth")
    long_, wide = {"clown": (1.65, 1.4), "cowboy": (1.1, .86), "bare": (.95, .92)}.get(style, (1, 1))
    long_, wide = long_ * k, wide * k
    heel = .012 if style == "cowboy" else 0
    base, n = -1.040, m.fine(18, 12)
    forward = lambda z: -.08 + (z + .08) * long_
    lift = lambda z: heel * max(0, min(1, (.02 - z) / .05))

    def upper(z, w, out=0.0):                               # the shoe's surface at z, round it by the angle w (0 below, pi above)
        half, high, inside = FOOT(z)
        high = high * (1.25 if style == "clown" and z > .06 else 1) * (.86 if bare and z > .0 else 1)
        if style == "clown" and z > .05:
            high += .030 * _bump(z, .115, .05)
        y0 = base + (0 if bare else .014) + lift(z)
        up = .5 - .5 * _pow(math.cos(w), 2.6)
        narrow = 1 - .30 * up ** 3 * (z < .06)              # narrower towards the laces
        return (x - s * inside * wide + (half * wide * narrow + out) * _pow(math.sin(w), 2.6), y0 + high * up + out * up, forward(z))
    zs = [-.131, -.126, -.119, -.108, -.092, -.075, -.055, -.032, -.008, .016, .040, .064, .086, .106, .122, .136, .147, .154, .158]
    if m.detail < .8:
        zs = zs[::2]
    m.grid([[upper(z, 2 * math.pi * j / n) for j in range(n)] for z in zs], uv, foot, closed=True, solid=True)

    def patch(z0, z1, w0, w1, out, uv, count=6, across=12):    # a piece sewn on
        turns = range(round(w0 / 2 / math.pi * n), round(w1 / 2 / math.pi * n) + 1)      # over the shoe's own corners, so it lies flat on it
        rows = [[upper(z, 2 * math.pi * j / n, out) for j in turns] for z in [z0] + [z for z in zs if z0 + .002 < z < z1 - .002] + [z1]]
        i, j = len(rows) // 2 - 1, len(turns) // 2
        a, b, c = rows[i][j], rows[i][j + 1], rows[i + 1][j]
        n_ = _cross(_sub(b, a), _sub(c, a))
        if z1 > .15:                                        # closed over the toe
            tip = [sum(p[q] for p in rows[-1]) / len(rows[-1]) for q in range(3)]
            rows.append([(tip[0], tip[1], tip[2] + .004)] * len(rows[-1]))
        m.grid(rows, uv, foot, flip=_dot(n_, _sub(a, (x, a[1] - .03, a[2]))) < 0)
    if bare:
        for i in range(5):                                  # toes
            t = i / 4
            r = (.0150, .0108, .0100, .0092, .0085)[i] * k
            c = (x - s * _mix(.030, -.034, t ** .85) * wide, base + r * .95, forward(_mix(.142, .092, t ** 1.4)))
            m.ball(c, (r, r * .95, r * 1.55), uv, foot, 7, 5)
        for side in (1, -1):
            m.ball((s * .076 + side * .036, -.945, -.078), (.010, .015, .014), uv, foot, 6, 4)
    else:
        rows = []
        for i, (y0, grow) in enumerate(((0, -.002), (.003, .002), (.012, .003), (.019, .0015), (.021, -.004))):
            line = []
            for j in range(m.fine(36, 16)):
                w = 2 * math.pi * j / m.fine(36, 16)
                z = .014 - .149 * math.cos(w)
                half, inside = SOLE(z)
                half = half * wide * (1 if math.sin(w) >= 0 else -1)
                line.append((x - s * inside * wide + half + math.copysign(grow, half) * min(1, abs(math.sin(w)) * 2), base + y0 + (lift(z) if i > 1 else (heel * .0 if z < -.045 else lift(z) * .9)), forward(z) - grow * math.cos(w)))
            rows.append(line)
        m.grid(rows, sole, foot, closed=True, solid=True)
    tall = {"race": -.62, "work": -.80, "cowboy": -.66}.get(style)
    z_at = lambda y: LEG_SHAPE(-y)[3]
    x_at = lambda y: LEG_SHAPE(-y)[2]
    if tall:
        leg = 1 + .22 * spec["weight"] + .15 * spec["muscle"]
        grow = .022 if style != "work" else .017
        shaft = Curve(((-.975, .026), (-.955, .032), (-.930, .036), (-.905, .038), (-.80, .044), (-.68, .053), (-.62, .054)))      # narrow at the ankle
        ys = [-y for y in _spaced(-tall, .905, .032 / m.detail)] + [-.925, -.945, -.960, -.975]
        ring = lambda y, out=0.0: [(s * x_at(y) + far * math.sin(w), y + (.018 * math.cos(2 * w) if style == "cowboy" and y > tall - .015 else 0), z_at(y) - far * math.cos(w)) for w in [2 * math.pi * j / n for j in range(n)] for far in [shaft(y)[0] * leg + grow + out + (.0028 * math.sin(150 * y + 2 * math.sin(w)) * _bump(y, -.915, .05))]]
        m.grid([ring(tall - .002, -.010)] + [ring(y) for y in ys], uv, [shin] * (1 + len([y for y in ys if y > -.935])) + [foot] * len([y for y in ys if y <= -.935]), closed=True, flip=None)
        if style == "race":                                 # straps with buckles, and a plate on the shin
            for y in (-.70, -.78, -.86):
                far = shaft(y)[0] * leg + grow + .001
                m.tube([(s * x_at(y) + far * math.sin(w) , y + .006 * math.cos(w), z_at(y) - far * math.cos(w)) for w in [math.pi * (.45 + .75 * j / 8) if s > 0 else math.pi * (1.55 - .75 * j / 8) for j in range(9)]], .008, trim, shin, 5, squash=2.0, more=1)
                w = math.pi * (.62 if s > 0 else 1.38)
                m.box((s * x_at(y) + (far + .006) * math.sin(w), y, z_at(y) - (far + .006) * math.cos(w)), (.014, .024, .022), m.swatch("#c4c8cc", "metal"), shin)
            rows = []
            for y in (-.628, -.640, -.68, -.72, -.76, -.80, -.84, -.872, -.880):
                far = shaft(y)[0] * leg + grow + (.007 if -.875 < y < -.63 else .0)
                half = .19 if y > -.64 or y < -.87 else .27
                rows.append([(s * x_at(y) + far * math.sin(w), y, z_at(y) - far * math.cos(w) + (.004 if abs(v) < .3 else 0)) for v in [j / 4 - 1 for j in range(9)] for w in [math.pi * (1 + half * v)]])
            m.grid(rows, trim, shin, flip=_cross(_sub(rows[3][5], rows[3][4]), _sub(rows[4][4], rows[3][4]))[2] < 0)
            patch(.095, .158, .30 * math.pi, 1.70 * math.pi, .003, m.swatch("#c4c8cc", "metal"), 5, 12)
        else:
            rim = ring(tall)
            m.tube(rim + [rim[0]], .0065, trim if style == "cowboy" else uv, shin, 5, solid=False, more=1)
            if style == "cowboy":
                for side in (1, -1):                        # pull straps and a stitched seam
                    m.tube([(s * x_at(tall) + side * (.054 * leg + grow + .003), tall - .02, z_at(tall)), (s * x_at(tall) + side * (.054 * leg + grow + .012), tall + .022, z_at(tall)), (s * x_at(tall) + side * (.054 * leg + grow - .004), tall + .010, z_at(tall))], .008, trim, shin, 4, squash=.4, up=(side, 0, 0), more=2)
                    m.tube([(s * x_at(y) + side * (shaft(y)[0] * leg + grow + .0006), y, z_at(y)) for y in (tall - .02, -.72, -.80, -.86)], .0022, trim, shin, 4, more=1)
                patch(.060, .158, .52 * math.pi, 1.48 * math.pi, .0016, trim, 5, 10)
            else:                                           # laced up the front
                patch(.075, .158, .34 * math.pi, 1.66 * math.pi, .0025, m.swatch(shade(rgb(spec["shoeColor"]), .72), "leather"), 5, 12)
                for y in (-.83, -.86, -.89, -.92):
                    far = shaft(max(y, -.905))[0] * leg + grow
                    for a, b in ((-.022, .022), (.022, -.022)):
                        m.tube([(s * x_at(y) + a, y, z_at(y) + far * .93), (s * x_at(y), y + .012, z_at(y) + far + .003), (s * x_at(y) + b, y + .026, z_at(y) + far * .93)], .0030, trim, shin, 4, more=2)
    if style in ("sneakers", "clown", "work"):
        if style != "work":
            patch(.088 if style == "sneakers" else .100, .158, .24 * math.pi, 1.76 * math.pi, .0022, sole if style == "sneakers" else trim, 5, 12)      # the toe
            patch(-.130, -.088, .30 * math.pi, 1.70 * math.pi, .0018, trim, 4, 12)
            m.tube([upper(.010, math.pi, .010), upper(-.020, math.pi, .012), (x, -.922, forward(-.030))], [.020 * wide, .022 * wide, .018 * wide], uv, foot, 6, squash=.25, up=(0, .5, .8), more=2)      # the tongue
            collar = [(x + .040 * math.sin(w), -.938 - .010 * math.cos(w) ** 2, -.076 - .046 * math.cos(w)) for w in [2 * math.pi * j / 14 for j in range(15)]]
            m.tube(collar, .008, uv, foot, 5, solid=False)
        for i in range(5 if style != "work" else 3):
            z = _mix(-.010, .062, i / 4) + (.010 if style == "work" else 0)
            for a, b in ((.74, 1.20), (1.26, .80)):
                m.tube([upper(z, a * math.pi, .001), upper(z + .006, math.pi, .0055), upper(z + .013, b * math.pi, .001)], .0028, trim if style != "sneakers" else m.swatch(spec["shoeTrim"], "cloth"), foot, 4, more=2)
        if style == "sneakers":
            for side in (1, -1):                            # a stripe down each side
                w = lambda t: math.pi * (1 - side * _mix(.30, .62, t))
                m.tube([upper(_mix(.030, -.085, t), w(t), .0012) for t in (0, .33, .66, 1)], [.002, .0055, .0070, .0065], trim, foot, 5, squash=.35, up=(side, 0, 0), more=2)


def _zip(m, spec, y0, y1, out, metal):
    rows = [on_body(spec, .5, _mix(y0, y1, i / 12), out) for i in range(13)]
    m.tube(rows, .0035, metal, [_trunk_bone(p[1]) for p in rows], 4, more=1)
    m.box(_add(on_body(spec, .5, y0 - .012, out), (0, -.006, .004)), (.006, .020, .003), metal, _trunk_bone(y0))


def _buttons(m, spec, u, heights, uv, r=.006, out=.003):
    for y in heights:
        m.ball(on_body(spec, u, y, out), (r, r, r * .5), uv, _trunk_bone(y), 7, 4)


def _pouch(m, spec, main, dark):
    """A hoodie's pocket: cloth that stands off, open at both slanting sides."""
    if "kidney" in spec["gear"]:
        return
    top_, low_, rows = .125, HEMS[spec["top"]] + .050, []
    for i in range(9):
        y = _mix(top_, low_, i / 8)
        half = _mix(.062, .125, _ease(i / 5))
        out = .004 + .012 * math.sin(math.pi * min(1, .12 + i / 9))
        rows.append([on_body(spec, .5 + half * v, y, (.001 if abs(v) == 1 and i > 5 or i in (0, 8) else out)) for v in (-1, -.94, -.6, -.3, 0, .3, .6, .94, 1)])
    m.grid(rows, main, lambda p, i: _trunk_bone(p[1]), flip=_cross(_sub(rows[4][4], rows[4][3]), _sub(rows[5][3], rows[4][3]))[2] < 0)
    for v in (-1, 1):                                       # the dark of the openings, and a seam along the top
        edge = [on_body(spec, .5 + v * _mix(.062, .125, _ease(i / 5)), _mix(top_, low_, i / 8), .006) for i in range(1, 6)]
        m.tube(edge, [.003, .0055, .006, .0055, .003], m.swatch(shade(rgb(spec["topColor"]), .42), "cloth"), [_trunk_bone(p[1]) for p in edge], 5, more=1)
    m.tube([on_body(spec, .5 + v, top_ - .003, .005) for v in (-.058, -.03, 0, .03, .058)], .0020, dark, 1, 4, more=1)


def draw_top(m, spec):
    """What stands off the trunk: collars, hoods, straps, pockets, zips, plates."""
    top, trim, main = spec["top"], m.swatch(spec["topTrim"], "cloth"), m.swatch(spec["topColor"], "cloth")
    steel, dark = m.swatch("#c4c8cc", "metal"), m.swatch(shade(rgb(spec["topColor"]), .68), "cloth")
    around = m.fine(32, 16)
    loop = lambda r, y, z0, lift=0: [(math.sin(a) * r, y + lift * -math.cos(a), z0 - math.cos(a) * r * .95) for a in [2 * math.pi * (j % around) / around for j in range(around + 1)]]
    span = lambda middle, half, n=6: [middle + half * (2 * j / n - 1) for j in range(n + 1)]
    if top == "flannel":                                    # its collar is open, over the T-shirt's neck
        for s in (1, -1):
            turn = [s * _mix(.40, 3.142, j / 12) for j in range(13)]
            lean = lambda a: max(0, math.cos(a))            # lower and further out in front
            rows = [[(math.sin(a) * (r + .012 * lean(a)), y - (.034 + d) * lean(a), -.002 - -math.cos(a) * (r + .014 * lean(a)) * .95) for a in turn] for r, y, d in ((.066, .462, 0), (.070, .490, 0), (.074, .493, 0), (.080, .486, .004), (.096, .458, .030), (.098, .452, .034), (.092, .450, .030))]
            a, b, c = rows[4][5], rows[4][6], rows[5][5]
            m.grid(rows, main, 3, flip=_dot(_cross(_sub(b, a), _sub(c, a)), (a[0], 0, a[2])) < 0)
    if top in ("jacket", "suit", "vest", "robe"):           # a collar folded over, open in front
        uv = trim if top in ("robe", "jacket") else m.swatch(shade(rgb(spec["topTrim"]), .92))
        rows = [loop(.064, .470, -.002, -.012), loop(.066, .494, -.002, -.012), loop(.069, .497, -.002, -.012), loop(.074, .490, -.002, -.011), loop(.084, .466, -.001, -.010), loop(.096, .446, .0), loop(.092, .440, .0)]
        m.grid([r[:-1] for r in rows], uv, 3, closed=True)
        if top in ("suit", "vest"):
            for s in (1, -1):                               # the points of the shirt's collar
                a = [(s * .012, .478, .066), (s * .052, .472, .052), (s * .040, .436, .080)]
                b = [_add(p, (0, .004, .006)) for p in a]
                m.grid([a, b, [_mix3(b[0], b[2], .5)] * 3], uv, 3, closed=True, solid=True)
    elif top == "sweat":
        _band(m, [loop(r, y, -.002, -.008)[:-1] for r, y in ((.078, .454), (.079, .460), (.074, .470), (.069, .476), (.064, .474))], 3, spec["topTrim"])
    elif top in ("tee", "long", "jersey", "overalls", "hoodie"):
        m.tube(loop(.070, .463, -.002, -.008), .0075, trim, 3, 6, solid=False, squash=1.3)
    if top == "tank":
        m.tube(loop(.082, .452, -.002, -.020), .004, dark, 3, 4, solid=False)
    if top == "hoodie":
        # the hood lies on the back: a deep fold, its edge coming round to the throat
        m.tube([(-.050, .448, .082), (-.082, .462, .050), (-.106, .468, .000), (-.110, .460, -.055), (-.068, .440, -.128), (0, .418, -.158), (.068, .440, -.128), (.110, .460, -.055), (.106, .468, .000), (.082, .462, .050), (.050, .448, .082)],
               [.010, .021, .029, .038, .052, .060, .052, .038, .029, .021, .010], main, 3, 12, more=3)
        m.tube([(-.040, .462, .080), (-.070, .480, .046), (-.088, .490, .000), (-.088, .490, -.050), (-.052, .482, -.108), (0, .474, -.128), (.052, .482, -.108), (.088, .490, -.050), (.088, .490, .000), (.070, .480, .046), (.040, .462, .080)],
               [.007, .010, .012, .013, .014, .015, .014, .013, .012, .010, .007], main, 3, 8, more=3)
        m.grid([loop(.078, .484, -.030)[:-1], loop(.060, .462, -.040)[:-1], loop(.030, .452, -.040)[:-1]], m.swatch(shade(rgb(spec["topColor"]), .42), "cloth"), 3, closed=True, flip=False)
        for s in (1, -1):
            pts = [on_body(spec, .5 - s * .045, .438, .012), on_body(spec, .5 - s * .050, .40, .008), on_body(spec, .5 - s * .046, .345, .008)]
            m.tube(pts, .0032, trim, 3, 5)
            m.tube([pts[-1], _add(pts[-1], (0, -.016, 0))], .0046, steel, 3, 5)
        _pouch(m, spec, main, dark)
    elif top == "puffer":
        rows = [loop(.082, .448, -.002, -.010), loop(.092, .468, -.002, -.012), loop(.084, .488, -.002, -.012), loop(.090, .506, -.002, -.013), loop(.080, .522, -.002, -.013), loop(.070, .520, -.002, -.013), loop(.066, .480, -.002, -.010)]
        m.grid([r[:-1] for r in rows], main, 3, closed=True)
        line = [on_body(spec, .5, y, .003 + _creases(spec, .5, y)) for y in [_mix(.445, HEMS[top] + .002, i / 26) for i in range(27)]]
        m.tube([(0, .512, .092), (0, .480, .096)] + line, .0052, trim, [3, 3] + [_trunk_bone(p[1]) for p in line], 5, more=1)
        m.box(_add(line[1], (0, -.010, .007)), (.008, .024, .004), steel, 3)
        for s in (1, -1):
            pts = [on_body(spec, .5 - s * a, y, .010) for a, y in ((.090, .130), (.120, .085), (.135, .045))]
            m.tube(pts, .0042, trim, 1, 5)
    elif top == "flannel":
        for s in (1, -1):                                   # the open edges, and a pocket on the chest
            line = [on_body(spec, .5 - s * (OPEN + .012), y, .002) for y in [_mix(.452, HEMS[top] - .001, i / 22) for i in range(23)]]
            m.tube(line, .0052, main, [_trunk_bone(p[1]) for p in line], 6, squash=.6, more=1)
            _strip(m, spec, span(.5 - s * .160, .034), .335, .255, .006, dark, edge=.006)
            _strip(m, spec, span(.5 - s * .160, .036), .338, .316, .009, main, edge=.004)
            _buttons(m, spec, .5 - s * .160, (.321,), trim, .0045, .010)
        _buttons(m, spec, .5 + OPEN + .013, (.40, .33, .26, .19, .12, .05), trim, .0045, .006)
        m.tube(loop(.071, .462, -.002, -.008), .0065, trim, 3, 6, solid=False, squash=1.2)
    elif top == "jacket":
        _zip(m, spec, .425, HEMS[top] + .046, .004, steel)
        for s in (1, -1):
            _strip(m, spec, span(.5 - s * .105, .042), .345, .318, .008, m.swatch(shade(rgb(spec["topColor"]), .72), "leather"), edge=.006)
            _buttons(m, spec, .5 - s * .105, (.329,), steel, .005, .008)
            pts = [on_body(spec, .5 - s * .075, .150, .003), on_body(spec, .5 - s * .115, .105, .003), on_body(spec, .5 - s * .140, .070, .003)]
            m.tube(pts, .004, steel, 1, 4)
            m.box((s * .125, .462 - .008, -.010), (.060, .008, .034), m.swatch(shade(rgb(spec["topColor"]), .72), "leather"), 21 if s > 0 else 13, turn=lambda p, s=s: (p[0], p[1] - .22 * (abs(p[0]) - .125), p[2]))
    elif top == "suit":
        for s in (1, -1):                                   # lapels
            rows = [[on_body(spec, .5 - s * a, y, o) for a, o in ((i0, .001), (i0 + .003, .007), ((i0 + i1) / 2, .008), (i1, .006), (i1 + .003, .000))] for y, i0, i1 in ((.440, .062, .098), (.400, .056, .108), (.372, .049, .118), (.362, .047, .088), (.300, .034, .076), (.240, .018, .050), (.195, .004, .016))]
            a, b, c = rows[2][1], rows[2][2], rows[3][1]
            m.grid(rows, m.swatch(shade(rgb(spec["topColor"]), 1.10), "cloth"), lambda p, i: _trunk_bone(p[1]), flip=_cross(_sub(b, a), _sub(c, a))[2] < 0)
            _strip(m, spec, span(.5 - s * .118, .040), .062, .040, .005, dark, edge=.005)
        _strip(m, spec, span(.5 - .108, .028), .318, .306, .004, dark, edge=.004)
        a = on_body(spec, .5 - .108, .318, .003)
        m.grid([[_add(a, (-.016, -.004, 0)), _add(a, (.016, -.004, 0))], [_add(a, (-.013, .010, .004)), _add(a, (.013, .006, .004))], [_add(a, (-.007, .020, .002)), _add(a, (.006, .015, .002))]], m.swatch(spec["extraColor"], "smooth"), 2, flip=False)
        _buttons(m, spec, .497, (.150, .085), m.swatch("#1c1a1a", "smooth"))
    elif top == "vest":
        for s in (1, -1):
            _strip(m, spec, span(.5 - s * .120, .036), .120, .104, .005, dark, edge=.005)
        _buttons(m, spec, .486, (.245, .190, .135, .080, .030), m.swatch(spec["topTrim"], "smooth"), .0055)
    elif top == "overalls":
        gold = m.swatch("#d8b040", "metal")
        _strip(m, spec, span(.5, .095, 10), .325, .115, .006, main, edge=.006)
        _strip(m, spec, span(.5, .050, 8), .270, .195, .011, dark, edge=.005)
        m.tube([on_body(spec, .5, y, .013) for y in (.268, .23, .197)], .0016, trim, 2, 4, more=1)
        for s in (1, -1):
            lines = [on_body(spec, .5 - s * .085, y, .008) for y in (.315, .37, .42)] + [(s * .085, .462, .0)] + [on_body(spec, s * .07 % 1, y, .006) for y in (.42, .36, .28)]
            m.tube(lines, .015, main, [2, 3, 3, 3, 3, 2, 2], 6, squash=.36, up=(0, .2, 1))
            c = on_body(spec, .5 - s * .085, .312, .014)
            m.box(c, (.026, .020, .006), gold, 2)
            m.ball(_add(c, (0, -.004, .004)), (.006, .006, .004), gold, 2, 7, 4)
            _buttons(m, spec, .5 - s * .215, (.060, .030), gold)
            _strip(m, spec, span((s * .085) % 1 if s > 0 else 1 - .085, .045), -.020, -.090, .005, dark, edge=.005)
    elif top == "robe":
        sash = [on_body(spec, j / around, .060, .012) for j in range(around)]
        m.tube(sash + [sash[0]], .014, trim, 1, 7, squash=.0 + 1.6, solid=False, more=1)
        a = on_body(spec, .465, .055, .020)
        m.ball(a, (.020, .018, .014), trim, 1, 8, 5)
        for x, long_ in ((-.010, .22), (.014, .17)):
            m.tube([a, _add(a, (x, -.05, .020)), _add(a, (x * 1.6, -long_, .012))], [.010, .013, .015], trim, 0, 5, squash=.4, up=(0, 0, 1))
    elif top == "space":
        ring = m.swatch(spec["topTrim"], "metal")
        m.tube(loop(.085, .458, -.002), .017, ring, 3, 9, solid=False)
        m.tube(loop(.092, .440, -.002), .010, steel, 3, 6, solid=False)
        c = on_body(spec, .5, .27, .014)
        m.box(c, (.13, .085, .045), m.swatch("#c8ccd0", "metal"), 2)
        for i, colour in enumerate(("#e03030", "#40c040", "#3070e0")):
            m.ball(_add(c, (-.036 + i * .036, .018, .024)), .009, m.swatch(colour, "glow"), 2, 8, 5)
        m.box(_add(c, (-.012, -.018, .023)), (.070, .022, .006), m.swatch("#182028", "glass"), 2)
        m.tube([_add(c, (.045, -.018, .022)), _add(c, (.045, -.018, .032))], .010, ring, 2, 8)
        for s in (1, -1):
            m.tube([_add(c, (s * .050, -.030, .010)), _add(c, (s * .090, -.090, .020)), _add(on_body(spec, .5 - s * .20, .12, .012), (0, 0, .010)), on_body(spec, .5 - s * .36, .18, .010)], .009, m.swatch("#8a9098", "metal"), [2, 1, 1, 2], 7, more=4)
            for x, bone in ((.385, 16), (.420, 17), (.630, 18)):
                r, sag = _arm_size(spec, x, True)
                m.tube([(s * x, .409 - sag - (r + .002) * math.cos(a), -.014 + (r + .002) * math.sin(a)) for a in [2 * math.pi * (j % 20) / 20 for j in range(21)]], .008, ring, bone if s > 0 else bone - 8, 5, solid=False, more=1)
    elif top == "armor":
        plate, rim = m.swatch(spec["topColor"], "metal"), m.swatch(spec["topTrim"], "metal")
        for s in (1, -1):                                   # the breastplate has a ridge down its middle
            _strip(m, spec, [.5 - s * .21 * j / 8 for j in range(9)], .428, .232, .013, plate, 7, edge=.010)
        ridge = [on_body(spec, .5, y, .015) for y in (.42, .37, .31, .26, .235)]
        m.tube(ridge, .005, rim, [_trunk_bone(p[1]) for p in ridge], 5)
        for i, y in enumerate((.228, .170, .112, .054)):    # the belly in plates, one over the other
            _strip(m, spec, [j / around for j in range(around + 1)], y, y - .062, .012 + .002 * (3 - i), plate, 2, edge=.004)
            for s in (1, -1):
                _buttons(m, spec, .5 - s * .16, (y - .014,), rim, .0055, .015 + .002 * (3 - i))
        _strip(m, spec, [.5 + .5 + .40 * (j / 12 - .5) for j in range(13)], .428, .235, .012, plate, 6, edge=.010)
        m.tube(loop(.080, .462, -.002), .012, rim, 3, 9, solid=False)
        m.tube(loop(.074, .480, -.002), .007, plate, 3, 6, solid=False)
        for s in (1, -1):                                   # arm plates
            for x0, x1, bone in ((.205, .370, 16), (.440, .620, 17)):
                rows = []
                for j in range(9):
                    x = _mix(x0, x1, j / 8)
                    r, sag = _arm_size(spec, x, True)
                    r += .007 if 0 < j < 8 else .001
                    rows.append([(s * x, .409 - sag - r * math.cos(a), -.014 + r * math.sin(a)) for a in [2 * math.pi * i / 16 for i in range(16)]])
                m.grid(rows, plate, bone if s > 0 else bone - 8, closed=True)
            m.ball((s * .402, .409, -.030), (.040, .046 + .010 * spec["muscle"], .040), rim, 16 if s > 0 else 8, 10, 6)


def draw_bottom(m, spec):
    """Belts, pockets, knee pads and plates of the trousers."""
    bottom, main = spec["bottom"], m.swatch(shade(rgb(spec["bottomColor"]), .80), "metal" if spec["bottom"] == "armor" else "cloth")
    trim, around = m.swatch(spec["bottomTrim"], "metal" if bottom == "armor" else "cloth"), m.fine(32, 16)
    out = .010
    covered = spec["top"] in ("overalls", "robe", "suit") or HEMS.get(spec["top"], 0) < -.022
    fat, muscle = spec["weight"], spec["muscle"]
    if spec["top"] in ("bare", "vest", "tank", "jacket") and bottom in ("jeans", "pants", "shorts", "race") and "belt" not in spec["extras"] and spec["top"] != "tank":
        belt = m.swatch("#2e221a", "leather")
        y1 = min(.030, HEMS.get(spec["top"], .030))
        if spec["top"] == "bare":
            _strip(m, spec, [j / around for j in range(around + 1)], y1, y1 - .034, out, belt, edge=.004, bare=True)
            m.box(on_body(spec, .5, y1 - .017, out + .003, True), (.044, .036, .008), m.swatch("#c4c8cc", "metal"), 0)

    def on_leg(s, y, w, grow):                              # w: 0 the front, 1 the outside
        r, x, z = _leg_size(spec, -y, True)
        r += grow
        return (s * x + s * r * math.sin(w), y, z + r * math.cos(w))

    def plate(s, bone, y0, y1, half, grow, uv, rows=5, middle=0.0, across=8):
        lines = []
        for i in range(rows + 1):
            y = _mix(y0, y1, i / rows)
            rim = i in (0, rows)
            lines.append([on_leg(s, y, middle + half * (2 * j / across - 1) * (.86 if rim else 1), 0 if rim or j in (0, across) else grow) for j in range(across + 1)])
        c = lines[rows // 2]
        a, b, d = c[across // 2], c[across // 2 + 1], lines[rows // 2 + 1][across // 2]
        m.grid(lines, uv, bone, flip=_dot(_cross(_sub(b, a), _sub(d, a)), _sub(a, on_leg(s, a[1], middle, -.06))) < 0)
    for s, thigh, shin in ((1, 23, 24), (-1, 27, 28)):
        if bottom == "race" and "knees" in spec["gear"]:
            pass                                            # the guards are where its own knees would be
        elif bottom == "race":                              # moulded knees and a panel on the thigh
            plate(s, thigh, -.415, -.476, .95, .020, m.swatch(shade(rgb(spec["bottomColor"]), .55), "smooth"), 5)
            plate(s, shin, -.503, -.590, .85, .017, m.swatch(shade(rgb(spec["bottomColor"]), .55), "smooth"), 6)
            for y in (-.530, -.552, -.574):
                m.tube([on_leg(s, y, w, .019) for w in (-.55, -.25, 0, .25, .55)], .0035, trim, shin, 4, more=1)
        elif bottom == "armor":
            plate(s, thigh, -.130, -.420, 1.25, .010, main, 8)
            plate(s, shin, -.560, -.880, 1.25, .010, main, 9)
            m.ball(on_leg(s, -.489, 0, -.004), (.040, .046, .026), trim, thigh, 12, 7)
            m.tube([on_leg(s, y, 0, .012) for y in (-.58, -.70, -.80, -.87)], .005, trim, shin, 5)
        elif bottom in ("jeans", "baggy", "cargo", "shorts"):
            if bottom in ("shorts", "cargo"):               # a pocket on the outside of each leg, its flap buttoned
                y = -.235 if bottom == "shorts" else -.285
                plate(s, thigh, y, y - .115, .55, .013, main, 4, 1.45)
                plate(s, thigh, y + .003, y - .030, .58, .017, main, 2, 1.45)
                m.ball(on_leg(s, y - .022, 1.45, .018), .0055, trim, thigh, 7, 4)
            else:
                m.tube([on_leg(s, y, 1.57, .0012) for y in (-.10, -.20, -.30, -.40, -.46)], .0016, trim, thigh, 4, more=1)
                m.tube([on_leg(s, y, 1.57, .0012) for y in (-.515, -.60, -.70, -.80, -.90)], .0016, trim, shin, 4, more=1)
            if spec["top"] not in ("robe", "overalls"):     # and at the back
                _strip(m, spec, [(-s * .085) % 1 + .040 * (2 * j / 6 - 1) for j in range(7)] if s < 0 else [1 - .085 + .040 * (2 * j / 6 - 1) for j in range(7)], -.050 if not covered else min(-.056, HEMS.get(spec["top"], -.05) - .004), -.112, out + .003, main, edge=.004, bare=True)


def draw_extras(m, h, spec):
    extras = spec["extras"]
    main, trim, metal = m.swatch(spec["extraColor"]), m.swatch(spec["extraTrim"]), m.swatch("#c4c8cc", "metal")
    gold = m.swatch("#e0b030", "metal")
    back = lambda y, out=0.0, x=0.0: _add(on_body(spec, 0.0, y, out), (x, 0, 0))
    if "cape" in extras:
        rows = []
        n, across = m.fine(16), m.fine(24)
        for i in range(n + 1):
            t = i / n
            y = .448 - t * 1.02
            half = _mix(.120, .270, t ** .7)
            off = .034 if spec["top"] in ("armor", "space") else .022
            z = (back(y, off)[2] if y > .0 else back(.0, off)[2]) - .10 * t ** 1.5
            rows.append([(half * v, y - .012 * v * v, z + (.055 * max(0, 1 - 11 * t) + .010 * (1 - t) * min(1, 11 * t)) * v * v + .016 * t ** .8 * math.cos(4.5 * math.pi * v + 1.5 * t)) for v in [2 * k / across - 1 for k in range(across + 1)]])
        m.sheet([list(r) for r in rows], main, lambda p, i: 3 if p[1] > .30 else 2 if p[1] > .16 else 1 if p[1] > .0 else 0, .008)
        m.tube([(-.098, .456, .030), (-.080, .466, -.050), (-.040, .462, -.088), (0, .458, -.098), (.040, .462, -.088), (.080, .466, -.050), (.098, .456, .030)], [.012, .018, .021, .022, .021, .018, .012], main, 3, 8)
        for s in (1, -1):
            m.ball((s * .102, .445, .050), (.018, .018, .010), gold, 3, 10, 6)
            m.ball((s * .102, .445, .059), (.007, .007, .005), trim, 3, 7, 4)
        m.tube([(-.102, .445, .055)] + [on_body(spec, .5 + v * .10, .418 + .012 * v * v, .012 + (.014 if spec["top"] in ("armor", "space") else 0)) for v in (1, .5, 0, -.5, -1)] + [(.102, .445, .055)], .005, gold, 3, 6)
    if "scarf" in extras:
        ring = [(math.sin(a) * .083, .468 + .010 * math.cos(a), .004 - math.cos(a) * .080) for a in [2 * math.pi * k / 14 for k in range(15)]]
        m.tube(ring, [.0255 + .0022 * math.sin(k * 2.5) for k in range(14)] + [.0255], main, 3, 9, solid=False, more=2)
        m.tube([(math.sin(a) * .078, .486 + .008 * math.cos(a), .006 - math.cos(a) * .074) for a in [2 * math.pi * (k % 14) / 14 for k in range(15)]], .015, main, 3, 7, solid=False)
        a = on_body(spec, .47, .435, .020)
        m.ball(_add(a, (0, .010, .008)), (.026, .022, .018), main, 3, 9, 6)
        end = on_body(spec, .465, .197, .020)
        for k in range(7):
            m.tube([_add(end, ((k - 3) * .0075, .004, 0)), _add(end, ((k - 3) * .0082, -.020 - .003 * (k % 2), .001))], .0028, trim, 2, 4)
        m.tube([a, on_body(spec, .47, .36, .020), on_body(spec, .465, .28, .018), on_body(spec, .465, .20, .020)], [.020, .026, .028, .026], main, [3, 3, 2, 2], 8, squash=.3, up=(0, 0, 1))
    if "backpack" in extras or "jetpack" in extras:
        c = back(.27, .070)
        if "jetpack" in extras:
            for s in (1, -1):
                p = _add(c, (s * .062, 0, -.012))
                m.tube([_add(p, (0, .165, 0)), _add(p, (0, .145, 0)), _add(p, (0, .10, 0)), _add(p, (0, -.13, 0)), _add(p, (0, -.15, 0))], [.008, .036, .056, .056, .034], main, 2, 12)
                m.tube([_add(p, (0, -.15, 0)), _add(p, (0, -.19, 0))], [.026, .046], trim, 2, 10)
            m.box(_add(c, (0, 0, .02)), (.13, .20, .05), metal, 2)
            for s in (1, -1):
                p = _add(c, (s * .062, 0, -.012))
                for y in (.085, .0, -.105):
                    m.tube(_loop(_add(p, (0, y, 0)), .0575, .0575, 20), .0045, trim, 2, 5, solid=False, more=1)
                m.tube([_add(p, (0, .130, -.030)), _add(p, (-s * .030, .150, -.034)), _add(p, (-s * .062, .120, -.030))], .006, metal, 2, 6)
                m.tube([_add(p, (0, -.188, 0)), _add(p, (0, -.215, 0)), _add(p, (0, -.245, 0))], [.026, .020, .002], m.swatch("#ffb030", "glow"), 2, 8)
            m.tube([_add(c, (0, .02, -.040)), _add(c, (0, .02, -.052))], .022, m.swatch("#f0f0f0", "smooth"), 2, 10)
            m.tube([_add(c, (0, .02, -.053)), _add(c, (.010, .032, -.054))], .002, m.swatch("#d02020", "smooth"), 2, 4)
        else:
            m.ball(c, (.128, .160, .080), main, 2, 14, 8, power=3.2)
            m.ball(_add(c, (0, -.055, -.062)), (.090, .070, .040), trim, 2, 12, 6, power=3.2)
            m.ball(_add(c, (0, .108, -.012)), (.124, .062, .078), m.swatch(shade(rgb(spec["extraColor"]), .78)), 2, 14, 7, power=3.0)
            m.tube([_add(c, (-.070, -.010, -.092)), _add(c, (0, -.004, -.100)), _add(c, (.070, -.010, -.092))], .0035, metal, 2, 5)
            m.tube([_add(c, (-.026, .165, .030)), _add(c, (-.018, .196, .020)), _add(c, (.018, .196, .020)), _add(c, (.026, .165, .030))], .007, trim, 2, 6)
            for s in (1, -1):
                m.ball(_add(c, (s * .128, -.060, -.004)), (.030, .066, .046), trim, 2, 9, 6, power=2.8)
                m.box(_add(c, (s * .052, .062, -.082)), (.018, .090, .008), m.swatch("#4a3422", "leather"), 2)
                m.box(_add(c, (s * .052, .040, -.088)), (.024, .020, .006), metal, 2)
            m.tube([_add(c, (-.135, .172, .0)), _add(c, (.135, .172, .0))], .036, m.swatch("#6a7a58"), 2, 10)
            for x in (-.075, .075):
                m.tube([(c[0] + x + math.cos(0) * 0, c[1] + .172 + .0375 * math.cos(a), c[2] + .0375 * math.sin(a)) for a in [2 * math.pi * (k % 16) / 16 for k in range(17)]], .005, m.swatch("#4a3422", "leather"), 2, 4, solid=False, more=1)
        for s in (1, -1):
            m.tube([_add(back(.40, .02), (s * .075, 0, 0)), (s * .100, .462, -.01), on_body(spec, .5 - s * .10, .40, .008), on_body(spec, .5 - s * .13, .30, .008), on_body(spec, .5 - s * .25, .20, .008)], .012, trim, [3, 3, 3, 2, 2], 6, squash=.5)
    if "wings" in extras:
        for s in (1, -1):
            a = _add(back(.36, .004), (s * .035, 0, 0))
            arm = [_add(a, (s * x, y, -.062 - .10 * x)) for x, y in ((.0, .0), (.09, .13), (.18, .205), (.30, .245), (.42, .225), (.52, .165))]
            line = Curve([(k / 5, *p) for k, p in enumerate(arm)])
            m.tube(arm, [.016, .017, .015, .013, .010, .004], main, 3, 8)
            pale = m.swatch(shade(rgb(spec["extraColor"]), 1.25))
            for row, count, long_, behind, uv in ((0, 13, .30, .010, main), (1, 11, .19, .002, trim), (2, 9, .11, -.006, pale)):
                for k in range(count):                      # feathers, the longest at the tip
                    t = _mix(.06, 1, k / (count - 1))
                    c = _add(line(t), (0, 0, -behind + .002 * (k % 2)))
                    turn = _mix(-1.45, .15, t ** 1.6)
                    way = (s * math.cos(turn), math.sin(turn), -.10)
                    far = long_ * _mix(.62, 1, math.sin(math.pi * min(1, .25 + .5 * t)))
                    m.tube([c, _add(c, way, far * .4), _add(_add(c, way, far * .8), (s * .004, .006, 0)), _add(_add(c, way, far), (s * .008, .012, 0))], [.012, .021, .019, .002], uv, 3, 4, squash=.16, up=(0, 0, 1), more=2)
    if "tail" in extras:
        a = back(-.03, -.01)
        fluffy = spec["head"] in ("dog", "bear")
        m.tube([a, _add(a, (0, .0, -.09)), _add(a, (.02, .06, -.17)), _add(a, (.05, .17, -.20)), _add(a, (.05, .26, -.17))], [.018, .024, .032, .030, .004] if fluffy else [.020, .021, .021, .020, .006], m.swatch(spec["skin"] if spec["head"] in ("cat", "dog", "pig", "bear") else spec["extraColor"], "skin"), 0, 10, more=5)
    if "chain" in extras:
        pts = [on_body(spec, .5 + v * .16, .415 - .075 * (1 - v * v) - .0 * v, .006) for v in (-1, -.75, -.5, -.25, 0, .25, .5, .75, 1)]
        fine = []
        for a, b in zip(pts, pts[1:]):
            fine += [_mix3(a, b, t) for t in (0, .33, .67)]
        for i, p in enumerate(fine + [pts[-1]]):            # link by link
            m.ball(_add(p, (0, 0, .001)), (.0085, .0050, .0042) if i % 2 else (.0060, .0062, .0052), gold, 3, 6, 4)
        m.tube([_add(pts[4], (0, -.024, -.003)), _add(pts[4], (0, -.024, .005)), _add(pts[4], (0, -.024, .008))], [.023, .023, .019], gold, 3, 14, more=1)
        m.ball(_add(pts[4], (0, -.024, .009)), (.009, .009, .004), trim, 3, 8, 5)
    if "tie" in extras:
        tie = Curve(((.180, .001, .010), (.186, .008, .012), (.215, .036, .013), (.27, .031, .014), (.33, .026, .015), (.39, .018, .016), (.428, .012, .017)))
        out = lambda v: (.004 if abs(v) < 1 else -.004) + .002 * (1 - v * v)
        rows = [[on_body(spec, .5 + v * tie(y)[0], y, tie(y)[1] + out(v)) for v in (-1, -.96, -.4, 0, .4, .96, 1)] for y in (.428, .40, .37, .34, .31, .28, .25, .22, .200, .186, .180)]
        m.grid(rows, main, lambda p, i: _trunk_bone(p[1]), flip=_cross(_sub(rows[1][3], rows[1][2]), _sub(rows[2][2], rows[1][2]))[2] < 0)
        for y in (.36, .305, .25):                          # stripes across it
            w = tie(y)[0] * .97
            m.tube([on_body(spec, .5 + v * w, y + .012 * v, tie(y)[1] + .0055) for v in (-1, 0, 1)], .0042, trim, _trunk_bone(y), 4, squash=.4, up=(0, 0, 1))
        m.tube([on_body(spec, .5, .450, .016), on_body(spec, .5, .440, .022), on_body(spec, .5, .422, .020)], [.018, .0165, .010], main, 3, 7, squash=.7, up=(0, 0, 1))
    if "pads" in extras:
        k = 1 + .15 * spec["shoulders"] + .15 * spec["muscle"]
        for s, bone in ((1, 21), (-1, 13)):
            plate, rim = m.swatch(spec["extraColor"], "metal"), m.swatch(spec["extraTrim"], "metal")
            tall = .070 + .02 * spec["muscle"]
            for i in range(3):                              # three plates, one under the other
                c, size = (s * (.180 + .022 * i) * k, .442 - .020 * i, -.012), (.090 - .003 * i, tall - .004 * i, .096 - .004 * i)
                rows = [[(c[0] + size[0] * math.sin(a) * math.cos(w), c[1] + size[1] * math.cos(a), c[2] + size[2] * math.sin(a) * math.sin(w)) for w in [2 * math.pi * j / n for n in (m.fine(20),) for j in range(n)]] for a in [math.pi * .56 * (t + .02) for t in (0, .2, .4, .6, .8, 1)]]
                m.grid(rows, plate, bone, closed=True, solid=True)
                m.tube(rows[-1] + [rows[-1][0]], .0055, rim, bone, 5, solid=False, more=1)
            for a in (-.8, 0, .8):
                m.ball((s * .180 * k + s * .062 * math.cos(a), .442 + tall * .70, -.012 + .066 * math.sin(a)), .0062, rim, bone, 6, 4)
    if "sword" in extras:
        a, b = _add(back(.40, .045), (.13, .06, 0)), _add(back(.10, .045), (-.12, -.09, 0))
        way = _unit(_sub(b, a))
        m.tube([a, b], [.022, .013], m.swatch("#4a3020", "leather"), 2, 8, squash=.4, up=(0, 0, 1))
        m.tube([_add(a, way, -.115), a], .011, main, 2, 8)
        m.ball(_add(a, way, -.122), .016, gold, 2, 8, 5)
        side = _unit(_cross(way, (0, 0, 1)))
        m.tube([_add(_add(a, side, -.070), way, .014), _add(a, side, -.045), a, _add(a, side, .045), _add(_add(a, side, .070), way, .014)], [.006, .0085, .011, .0085, .006], gold, 2, 7)
        for t in range(7):                                  # the grip, wound
            m.tube(_loop(_add(a, way, -.018 - t * .014), .0125, .0125, 10), .0024, gold, 2, 4, solid=False, more=1)
        for t in (.02, .5, .96):
            m.tube([_add(a, way, .02 + t * .30), _add(a, way, .04 + t * .30)], .0235 - .008 * t, gold, 2, 8, squash=.45, up=(0, 0, 1))
        strap = [on_body(spec, u, y, .007) for u, y in ((.93, .43), (.80, .455), (.62, .42), (.54, .33), (.46, .22), (.36, .13), (.22, .10), (.08, .13))]
        m.tube(strap, .011, m.swatch("#4a3020", "leather"), [_trunk_bone(p[1]) for p in strap], 5, squash=.4, up=(0, .3, 1), more=4)
    if "belt" in extras:
        leather = m.swatch(shade(rgb(spec["extraColor"]), .75), "leather")
        rows = [[on_body(spec, k / 40, y, out) for k in range(40)] for y, out in ((.054, .001), (.052, .008), (.031, .0095), (.010, .008), (.008, .001))]
        m.grid(rows, leather, 0, closed=True)
        for y in (.047, .015):
            line = [on_body(spec, k / 40, y, .0095) for k in range(40)]
            m.tube(line + [line[0]], .0012, trim, 0, 4, solid=False, more=1)
        c = on_body(spec, .5, .031, .012)                   # a frame, its tongue, a loop
        m.tube([_add(c, p) for p in ((-.026, -.020, 0), (.026, -.020, 0), (.026, .020, 0), (-.026, .020, 0), (-.026, -.020, 0))], .0052, gold, 0, 6, solid=False, more=1)
        m.tube([_add(c, (-.024, 0, .003)), _add(c, (.026, 0, .004))], .0032, gold, 0, 5)
        p = on_body(spec, .425, .031, .0100)
        m.box(p, (.012, .050, .008), leather, 0)
    for s in (1, -1):
        on = lambda u, y, out=0.0: h.at(.5 - s * u, y, out + (.028 if spec["hat"] in rider_wear.HELMETS else 0))
        if "horns" in extras:
            a = on(.13, .715, -.004)
            m.tube([a, _add(a, (s * .022, .030, .004)), _add(a, (s * .026, .066, .016)), _add(a, (s * .012, .098, .030))], [.0180, .0150, .0100, .0012], m.swatch(spec["extraTrim"], "smooth"), 4, 9, more=5)
            for t in range(4):                              # ridges
                c = _mix3(a, _add(a, (s * .024, .048, .008)), t / 4)
                m.tube(_loop(c, .0172 - .0014 * t, .0172 - .0014 * t, 12), .0022, m.swatch(shade(rgb(spec["extraTrim"]), .75), "smooth"), 4, 4, solid=False, more=1)
        if "bunny" in extras:
            a = on(.10, h.top - .012, -.010)
            for grow, uv, z in ((1, main, 0), (.6, trim, .0085)):
                m.tube([_add(a, (0, 0, z)), _add(a, (s * .012, .07, z - .004)), _add(a, (s * .026, .14, z - .010)), _add(a, (s * .032, .19, z - .014))], [.014 * grow, .026 * grow, .023 * grow, .003], uv, 4, 9, more=5, squash=.5, up=(0, 0, 1))
        if "earrings" in extras and spec["head"] in ("oval", "round", "square", "long"):
            c = on(.247, .573, .008)
            m.tube([_add(c, (0, .011 * math.sin(a) - .006, .011 * math.cos(a))) for a in [2 * math.pi * k / 10 for k in range(11)]], .0028, gold, 4, 5, solid=False)


def build(spec, finest=1):
    """The rider's mesh, as fine as fits; a small picture of it can do with less."""
    full = 0
    for detail in [d for d in DETAIL if d <= finest]:
        if full * detail ** 1.5 > MOST and detail > DETAIL[-1]:
            continue                                        # it will not fit: do not try
        m, h = Mesh(spec, detail), Head(spec)
        draw_body(m, spec)
        draw_head(m, h, spec)
        draw_hair(m, h, spec)
        draw_hat(m, h, spec)
        draw_eyewear(m, h, spec)
        draw_extras(m, h, spec)
        rider_wear.draw_gear(m, spec)
        if len(m.t) <= MOST:
            break
        full = full or len(m.t)
    return m


def make(spec):
    m = build(spec)
    if len(m.t) > MOST:
        raise ValueError("%d triangles: a rider can have %d. Take one extra off" % (len(m.t), MOST))
    return m.p, m.n, m.u, m.b, m.t


# ---- the picture -------------------------------------------------------------------------------------------------------------------
TILE = 128


@functools.lru_cache(maxsize=None)
def _grain(kind):
    """TILE rows of how light each point of a material is: 128 is the colour itself. Always the same."""
    r = random.Random("grain " + kind)
    noise = lambda n: [r.randrange(-n, n + 1) for _ in range(TILE)]
    turn = 2 * math.pi / TILE
    strands = noise(20)
    strands = [(strands[x - 1] + 2 * strands[x] + strands[(x + 1) % TILE]) * .45 for x in range(TILE)]
    spots = [(r.randrange(TILE), r.randrange(TILE), r.uniform(3, 9), r.uniform(-7, 7)) for _ in range(40)]
    rows = []
    for y in range(TILE):
        fine = noise({"skin": 2, "smooth": 1, "felt": 3, "cloth": 4, "leather": 5, "hair": 5, "metal": 3, "glass": 1, "glow": 2, "wood": 4, "stripes": 0, "denim": 6, "rib": 2}[kind])
        if kind == "cloth":
            fine = [v + (-5 if (x // 2 + y // 2) % 2 else 3) for x, v in enumerate(fine)]
        elif kind == "rib":                                 # knitted
            fine = [v + (-22 if x % 8 < 3 else 8) for x, v in enumerate(fine)]
        elif kind == "denim":                               # a slanting weave
            fine = [v + (8 if (x + y) % 6 < 2 else -4) for x, v in enumerate(fine)]
        elif kind == "leather":                             # worn in spots
            line = [0.0] * TILE
            for cx, cy, size, much in spots:
                d = min(abs(y - cy), TILE - abs(y - cy))
                if d < size:
                    half = math.sqrt(size * size - d * d)
                    for x in range(int(cx - half), int(cx + half)):
                        line[x % TILE] += much
            fine = [v + w for v, w in zip(fine, line)]
        elif kind == "hair":
            fine = [v * .6 + s + 5 * math.sin(3 * turn * y + x * .4) for x, (v, s) in enumerate(zip(fine, strands))]
        elif kind == "wood":
            fine = [v + strands[(x + int(3 * math.sin(turn * y))) % TILE] * .8 for x, v in enumerate(fine)]
        elif kind == "metal":                               # brushed
            fine = [v + strands[y % TILE] * .35 for v in fine]
        rows.append(fine)
    return rows


@functools.lru_cache(maxsize=None)
def grain(kind, width, height):
    """How light each point of a material is over a piece of the picture, as bytes: a little lighter above."""
    rows, out = _grain("smooth" if kind in ("glass", "stripes") else kind), bytearray()
    lifts = {}
    for y in range(height):
        t = y / max(1, height - 1)
        light = (.5 - t) * 26
        if kind == "metal":
            light += 22 * math.sin(t * 9.0)
        if kind in ("glass", "stripes"):
            line = [v + light + (70 * max(0, 1 - abs((x / width - .3) - t * .35) * 6) if kind == "glass" else -60 if int(t * 6 + x / width * 2) % 2 else 0) for x, v in enumerate((rows[y % TILE] * (width // TILE + 1))[:width])]
            out += bytes(int(max(0, min(255, 128 + v))) for v in line)
            continue
        key = (y % TILE, round(light))
        if key not in lifts:
            lifts[key] = bytes(int(max(0, min(255, 128 + v + key[1]))) for v in rows[key[0]])
        out += (lifts[key] * (width // TILE + 1))[:width]
    return bytes(out)


def _tables(colour):
    return [bytes(int(max(0, min(255, c * v / 128 if v <= 128 else c + (255 - c) * (v - 128) / 200 + (v - 128) * .12))) for v in range(256)) for c in colour]


class Paint:
    """Places are in the layout's units (UNIT across); everything is drawn FINE times finer, with soft edges."""
    def __init__(self):
        self.planes = [bytearray(SIDE * SIDE) for _ in range(3)]
        self.warp = None                                    # moves a place across, for the face
        self.inside = None                                  # {row: (from, to)}: only there

    def fill(self, rect, colour, kind="cloth"):
        x, y, w, h = (int(v * FINE) for v in rect)
        light, tables = grain(kind, w, h), _tables(colour)
        for plane, table in zip(self.planes, tables):
            made = light.translate(table)
            for row in range(h):
                at = (y + row) * SIDE + x
                plane[at:at + w] = made[row * w:(row + 1) * w]

    def _row(self, x0, x1, y, colour, strength):
        """One row of the picture itself, x0 to x1 with the part-covered points at the ends."""
        if self.inside is not None:
            if y not in self.inside:
                return
            a, b = self.inside[y]
            x0, x1 = max(x0, a), min(x1, b)
        x0, x1 = max(0.0, x0), min(float(SIDE), x1)
        if x1 <= x0 or not 0 <= y < SIDE:
            return
        a, b, at = math.ceil(x0), math.floor(x1), y * SIDE
        edges = ((a - 1, a - x0), (b, x1 - b)) if b >= a else ((b, x1 - x0),)
        for x, part in edges:
            t = round(part * strength * 20)
            if t > 0 and x < SIDE:
                for plane, c in zip(self.planes, colour):
                    v = plane[at + x]
                    plane[at + x] = v + (c - v) * t // 20
        if b > a:
            t = round(strength * 40)
            for plane, c in zip(self.planes, colour):
                plane[at + a:at + b] = bytes([c]) * (b - a) if t >= 40 else plane[at + a:at + b].translate(_blend(c, t))

    def span(self, x0, x1, y, colour, strength=1.0):
        """A row of the layout."""
        if self.warp:
            x0, x1 = self.warp(x0), self.warp(x1)
        for row in range(int(y) * FINE, int(y) * FINE + FINE):
            self._row(x0 * FINE, x1 * FINE, row, colour, strength)

    def disc(self, cx, cy, rx, ry, colour, strength=1.0, top=-1.0, low=1.0):
        """An oval, or the slice of one between top and low (-1 to 1)."""
        warp = self.warp or (lambda x: x)
        for y in range(int((cy - ry) * FINE), int((cy + ry) * FINE) + 2):
            v = ((y + .5) / FINE - cy) / ry
            if max(-1, top) <= v <= min(1, low):
                half = rx * math.sqrt(1 - v * v)
                self._row(warp(cx - half) * FINE, warp(cx + half) * FINE, y, colour, strength)

    def soft(self, cx, cy, rx, ry, colour, strength):
        """An oval that fades out to its edge."""
        for k in range(8):
            t = (k + 1) / 8
            self.disc(cx, cy, rx * t, ry * t, colour, strength / 5)

    def _rows(self, points):
        warp = self.warp or (lambda x: x)
        points = [(warp(x) * FINE, y * FINE) for x, y in points]
        ys = [p[1] for p in points]
        for y in range(int(min(ys)), int(max(ys)) + 1):
            hits = []
            for (x0, y0), (x1, y1) in zip(points, points[1:] + points[:1]):
                if (y0 <= y + .5) != (y1 <= y + .5):
                    hits.append(x0 + (x1 - x0) * (y + .5 - y0) / (y1 - y0))
            hits.sort()
            yield y, list(zip(hits[::2], hits[1::2]))

    def poly(self, points, colour, strength=1.0):
        for y, runs in self._rows(points):
            for a, b in runs:
                self._row(a, max(b, a + .5), y, colour, strength)

    def only(self, points):
        """What follows is drawn inside this shape alone, until only(None)."""
        self.inside = {y: runs[0] for y, runs in self._rows(points) if runs} if points else None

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


@functools.lru_cache(maxsize=4000)
def _blend(colour, fortieths):
    t = fortieths / 40
    return bytes(int(v + (colour - v) * t) for v in range(256))


def _arc(points, count=12):
    """More points along a line, round at its corners."""
    path, _, _ = _finer([(x, y, 0.0) for x, y in points], [0.0] * len(points), [0] * len(points), max(1, count // (len(points) - 1)))
    return [(x, y) for x, y, _ in path]


def paint_face(p, spec):
    """The front of the head is at x 128; a point across is twice as wide as one down (Paint.warp then gives the face more room). Rows are heights."""
    head = Head(spec)
    kind, skin, hair = spec["head"], rgb(spec["skin"]), rgb(spec["hairColor"])
    row = lambda y: (head.top - y) / (head.top - head.low) * 256
    dark, black, white = shade(skin, .55), (22, 18, 18), (244, 242, 236)
    p.fill(HEAD, skin, "metal" if kind == "robot" else "skin")
    p.warp = lambda x: 256 * _wide_front(max(0.0, min(1.0, x / 256)))
    k = 256 / (head.top - head.low) / 990                   # rows for a millimetre
    ey, my = row(.616 if kind != "frog" else .64), row(.540)
    sides = (-1, 1)
    human = kind in PEOPLE or kind == "block"
    if human:
        warm, deep = blend(skin, (206, 84, 70), .5), blend(shade(skin, .62), (120, 40, 40), .15)
        for s in sides:
            p.soft(128 + s * 28, row(.586), 15, 17 * k, warm, .30)                          # cheeks
            p.soft(128 + s * 19, ey - 1 * k, 15, 15 * k, deep, .42)                         # the hollow of the eye
            p.soft(128 + s * 40, row(.552), 16, 26 * k, deep, .22)                          # under the cheekbone
            p.soft(128 + s * 8.5, row(.600), 3.5, 20 * k, deep, .30)                        # beside the nose
            p.soft(128 + s * 52, row(.640), 14, 26 * k, deep, .14)
            if spec["nose"] in ("small", "normal", "big"):
                w = {"small": .85, "normal": 1, "big": 1.3}[spec["nose"]]
                p.soft(128 + s * 6.5 * w, row(.5745), 4 * w, 6 * k, warm, .40)
                p.disc(128 + s * 4.2 * w, row(.5672), 2.3 * w, 2.4 * k, shade(skin, .30), .85)       # nostrils
        p.soft(128, row(.5655), 9, 6 * k, deep, .55)
        p.soft(128, row(.600), 2.2, 22 * k, shade(skin, 1.35), .32)
        p.soft(128, row(.660), 26, 20 * k, shade(skin, 1.25), .20)
        p.soft(128, row(.524), 14, 5 * k, deep, .34)                                        # under the lip
        p.soft(128, row(.488), 60, 10 * k, deep, .55)                                       # under the chin
        p.soft(128, row(.507), 9, 7 * k, shade(skin, 1.25), .20)
        if kind != "block":
            r = random.Random(spec["skin"] + spec["hairColor"])
            if sum(skin) > 520 and hair[0] > hair[2] + 60:                                  # freckles go with fair skin and red hair
                for _ in range(46):
                    p.disc(128 + r.gauss(0, 20), row(.590 + r.gauss(0, .008)), .8, 1.0 * k, shade(skin, .68), .5)
    elif kind in ("cat", "dog", "bear", "pig"):
        light, r = shade(skin, 1.4), random.Random(kind)
        p.soft(128, row(.53), 34, 26 * k, light, .55 if kind != "pig" else .2)
        for s in sides:
            p.soft(128 + s * 20, ey, 15, 17 * k, shade(skin, .55), .40)
            p.soft(128 + s * 21, ey - 18 * k, 9, 7 * k, light, .4)
        if kind != "pig":                                   # fur: short strokes, down and away from the middle
            for _ in range(900):
                x, y = r.uniform(4, 252), r.uniform(6, 246)
                p.line([(x, y), (x + (x - 128) * .018 + r.uniform(-.8, .8), y + r.uniform(5, 10) * k)], .9, shade(skin, r.choice((.72, .82, 1.18, 1.3))), .42)
        if kind == "cat":
            for s in sides:
                for j in range(3):
                    p.line([(128 + s * (62 + j * 3), row(.600 - j * .018)), (128 + s * (84 + j * 3), row(.606 - j * .022))], 5 * k, shade(skin, .6), .8)
    elif kind in ("alien", "frog"):
        r = random.Random(kind)
        for _ in range(34):
            x, y = r.uniform(6, 250), r.uniform(8, 120 if kind == "alien" else 150)
            size = r.uniform(3, 8)
            p.soft(x, y, size, size * 1.7 * k, shade(skin, .72), .45)
        p.soft(128, row(.515), 60, 24 * k, shade(skin, 1.35), .35)
    if kind == "robot":
        p.warp = None
        rim = shade(skin, .5)
        for y in (.700, .505):
            p.line([(0, row(y)), (256, row(y))], 1.4, rim)
        p.line([(64, 0), (64, 255)], 1.4, rim)
        p.line([(192, 0), (192, 255)], 1.4, rim)
        p.poly([(86, ey - 16 * k), (170, ey - 16 * k), (170, ey + 16 * k), (86, ey + 16 * k)], rim)
        p.poly([(88, ey - 14 * k), (168, ey - 14 * k), (168, ey + 14 * k), (88, ey + 14 * k)], (24, 28, 32))
        for y in range(-13, 14, 3):
            p.line([(88, ey + y * k), (168, ey + y * k)], .7, (40, 48, 54))
        glow = rgb(spec["eye"])
        for s in sides:
            p.soft(128 + s * 20, ey, 14, 14 * k, glow, .7)
            p.disc(128 + s * 20, ey, 9, 9 * k, shade(glow, .7))
            p.disc(128 + s * 20, ey, 7.4, 7.4 * k, glow)
            p.disc(128 + s * 20, ey, 3.6, 3.6 * k, white)
        p.poly([(100, my - 10 * k), (156, my - 10 * k), (156, my + 8 * k), (100, my + 8 * k)], (34, 38, 44))
        for x in range(104, 156, 7):
            p.line([(x, my - 8 * k), (x, my + 6 * k)], 2, (150, 158, 166))
    else:
        paint_eyes(p, spec, ey, k, skin, hair)
        if human or kind in ("alien", "frog"):
            paint_mouth(p, spec, my if kind != "frog" else row(.585), k * (1.5 if kind == "frog" else 1), dark, 2.1 if kind == "frog" else 1 if kind != "alien" else .5)
        elif kind == "cat":
            for s in sides:
                for j in (-1, 0, 1):
                    p.line(_arc([(128 + s * 22, row(.555) + j * 5 * k), (128 + s * 38, row(.557) + j * 7 * k), (128 + s * 56, row(.552) + j * 11 * k)]), 1.1, white)
            for j in (-1, 0, 1):
                p.line([(128 + j * 9, row(.70)), (128 + j * 7, row(.665))], 4, shade(skin, .6))
    if human:
        r = random.Random("stubble")
        if spec["beard"] != "none":                         # shadow where a beard grows
            much = .34 if spec["beard"] == "stubble" else .18
            for s in sides:
                p.poly(_arc([(128, row(.5575)), (128 + s * 14, row(.558)), (128 + s * 32, row(.545)), (128 + s * 50, row(.575)), (128 + s * 61, row(.612)), (128 + s * 63, row(.56)), (128 + s * 50, row(.515)), (128 + s * 30, 254), (128, 254)], 24), hair, much)
            p.disc(128, row(.540), 11, 8 * k, skin, .5)
            if spec["beard"] == "stubble":
                for _ in range(1500):
                    x, y = r.gauss(0, 30), r.uniform(.487, .600)
                    if abs(x) < 62 and y < _mix(.556, .610, max(0, (abs(x) - 30) / 32)) and not (abs(x) < 13 and .528 < y < .549):
                        p.disc(128 + x, row(y), .5, .8 * k, shade(hair, .7), .7)
        if spec["hair"] in ("buzz", "mohawk") and kind != "block" or spec["hair"] != "none" and kind == "block":
            much = .72 if spec["hair"] == "buzz" else .32
            for y in range(256):
                v = head.top - (y + .5) / 256 * (head.top - head.low)
                bare = [SHORT_LINE.x[i] for i in range(len(SHORT_LINE.x)) if SHORT_LINE.v[i][0] > v]
                start = 0.0
                for i in range(101):                        # how far round from the middle the hair starts at this height
                    a = i / 200
                    if SHORT_LINE(a)[0] <= v:
                        start = a
                        break
                else:
                    continue
                if v > .70:
                    start = 0.0
                ear = .578 < v < .630
                for s in sides:
                    runs = [(start, .5)] if not ear else [(start, .226), (_mix(.270, .315, (.630 - v) / .052), .5)]
                    for a, b in runs:
                        if b > a:
                            x0, x1 = 128 + s * a * 256, 128 + s * b * 256
                            p.span(min(x0, x1), max(x0, x1), y, hair, much)
            for _ in range(2200 if spec["hair"] == "buzz" else 0):
                a, v = r.uniform(0, .5), r.uniform(.545, .74)
                if SHORT_LINE(a)[0] < v and not (.225 < a < .30 and v < .632):
                    p.disc(128 + r.choice(sides) * a * 256, row(v), .6, 1.2 * k, shade(hair, r.choice((.6, .75, 1.25))), .6)
    if spec["eyewear"] == "mask":
        colour = rgb(spec["hatColor"])
        for y in range(int(row(.592)), 256):
            p.span(0, 256, y, shade(colour, .95 - .2 * (y / 256)))
        p.line([(40, row(.592)), (216, row(.592))], 3 * k, shade(colour, .6))
        for y, bend in ((.580, .006), (.560, .004), (.535, -.004), (.515, -.008)):
            for s in sides:
                p.line(_arc([(128 + s * 8, row(y)), (128 + s * 35, row(y + bend)), (128 + s * 70, row(y + bend * 3))]), 2 * k, shade(colour, .7), .6)
    p.warp = None


def paint_eyes(p, spec, ey, k, skin, hair):
    style, eye, black, white = spec["eyes"], rgb(spec["eye"]), (22, 18, 18), (240, 238, 232)
    if spec["head"] == "frog":
        return                                              # they stand on top of the head
    alien, human = spec["head"] == "alien", spec["head"] in PEOPLE or spec["head"] == "block"
    for s in (-1, 1):
        x = 128 + s * 20
        at = lambda points: [(x + s * a, ey + b * k) for a, b in points]        # a from the nose outwards
        if alien:
            big = _arc([(128 + s * 8, ey + 14 * k), (128 + s * 13, ey + 1 * k), (128 + s * 26, ey - 13 * k), (128 + s * 40, ey - 20 * k), (128 + s * 45, ey - 10 * k), (128 + s * 36, ey + 9 * k), (128 + s * 20, ey + 20 * k), (128 + s * 8, ey + 14 * k)], 28)
            colour = eye if style != "glow" else shade(eye, 1.4)
            p.poly([(128 + s * 26 + (a - 128 - s * 26) * 1.12, ey + (b - ey) * 1.14) for a, b in big], shade(skin, .5))
            p.poly(big, colour)
            p.only(big)
            p.soft(128 + s * 30, ey + 10 * k, 20, 10 * k, shade(colour, 1.45), .5)
            p.disc(128 + s * 34, ey - 9 * k, 4.4, 5 * k, white, .9)
            p.disc(128 + s * 24, ey + 6 * k, 2.2, 2.6 * k, white, .55)
            p.only(None)
            continue
        if style == "happy":
            p.line(at(_arc([(-10, 4), (-6, -2.5), (0, -5), (6, -2.5), (10, 4)])), 3.4 * k, black)
            p.line(at(_arc([(-8, 7.5), (0, 9), (8, 7.5)])), 1.4 * k, shade(skin, .55), .6)
            for a in (8, 10.5):
                p.line(at([(a - 1, 1 if a < 9 else 3), (a + 3, -3 if a < 9 else 0)]), 1.3 * k, black)
        elif style == "dots":
            p.soft(x, ey, 8, 13 * k, shade(skin, .45), .5)
            p.disc(x, ey, 5, 9 * k, black)
            p.soft(x, ey + 4 * k, 3.4, 4 * k, (90, 66, 50), .6)
            p.disc(x - 1.5, ey - 4 * k, 1.8, 2.8 * k, white)
            p.disc(x + 1.8, ey + 3.4 * k, .9, 1.3 * k, white, .6)
        elif style == "glow":
            p.soft(x, ey, 15, 16 * k, shade(eye, .9), .8)
            p.disc(x, ey, 8, 8 * k, eye)
            p.disc(x, ey, 5.5, 5.5 * k, shade(eye, 1.5))
            p.disc(x, ey, 3, 3 * k, (255, 255, 250))
        else:
            big = style == "big"
            up, down, wide = (13.5, 9.5, 11.5) if big else (7.6, 5.4, 10.2)
            shut = {"angry": .30, "sleepy": .52}.get(style, 0)
            lid = [(-wide, 2.6), (-wide * .62, -up * .62), (-1, -up), (wide * .55, -up * .78), (wide * .98, -.8)]
            if shut:                                        # the upper lid comes down: level when sleepy, towards the nose when angry
                lid = [(a, _mix(b, 1.0, shut) + (2.6 * (-a / wide) + 1 if style == "angry" and abs(a) < wide else 0)) for a, b in lid]
            under = [(wide * .98, -.8), (wide * .55, down * .80), (-1, down), (-wide * .60, down * .74), (-wide, 2.6)]
            upper, lower = _arc(lid, 16), _arc(under, 16)
            shape = at(upper + lower[1:])
            p.poly(shape, white)
            p.only(shape)
            ix, iy = x - s * .6, ey + (.6 if not shut else 1.4) * k
            r = 7.6 if big else 5.7                         # in rows: across it is half as many
            half = r * (.80 if big else .82)
            p.soft(x - s * wide * .95, ey + 2 * k, 3.4, 5 * k, (214, 130, 120), .6)
            p.disc(ix, iy, half * 1.06, r * 1.06 * k, shade(eye, .32))
            p.disc(ix, iy, half * .90, r * .90 * k, eye)
            p.soft(ix, iy + r * .42 * k, half * .74, r * .52 * k, shade(eye, 1.6), .75)
            for j in range(10):
                a = 2 * math.pi * j / 10 + .2
                p.line([(ix + half * .42 * math.cos(a), iy + r * .42 * k * math.sin(a)), (ix + half * .84 * math.cos(a), iy + r * .84 * k * math.sin(a))], .5, shade(eye, .6), .5)
            p.disc(ix, iy, half * .44, r * .44 * k, (10, 8, 10))
            p.disc(ix - half * .32, iy - r * .40 * k, half * .24, r * .24 * k, (255, 255, 255))
            p.disc(ix + half * .38, iy + r * .40 * k, half * .13, r * .13 * k, (255, 255, 255), .6)
            for j, much in enumerate((.42, .26, .14)):      # the lid's shadow on the eye
                p.line(at([(a, b + (1.0 + j * 1.3)) for a, b in upper]), 1.8 * k, (40, 24, 24), much)
            p.only(None)
            p.line(at([(a, b - .3) for a, b in upper]), (2.6 if big else 2.1) * k, (30, 18, 16))
            p.line(at([(wide * .80, -2.4 if not shut else -.4), (wide * 1.16, -3.6 if not shut else -1.0)]), 1.7 * k, (30, 18, 16))
            p.line(at(lower), 1.0 * k, shade(skin, .48), .75)
            fold = [(a * 1.04, b - (3.4 if not shut else 3.8 + 3 * shut)) for a, b in upper[1:-1]]
            p.line(at(fold), 1.3 * k, shade(skin, .50), .75)
            p.line(at([(a, b + 4.6) for a, b in lower[2:-2]]), 1.2 * k, shade(skin, .66), .40)
            if big:                                         # lashes
                for a, b in ((.35, -.92), (.62, -.76), (.86, -.45)):
                    p.line(at([(wide * a, up * b), (wide * a + 2.6, up * b - 3.6)]), 1.2 * k, (30, 18, 16))
        if human:
            r = random.Random(style)
            tilt = {"angry": 6, "sleepy": -2, "big": -2}.get(style, 0)
            up = 20 if style == "big" else 14.5
            brow = shade(hair, .72) if spec["hair"] != "none" or spec["beard"] != "none" else shade(skin, .42)
            curve = _arc([(-10.5, -up + tilt + 1.0), (-4, -up - 1.8 + tilt * .5), (4, -up - 3.0), (12.5, -up + 2.6 - tilt * .4)], 15)
            p.line(at(curve[:-3]), 3.6 * k, brow, .80)
            p.line(at(curve[-4:]), 2.0 * k, brow, .80)
            for j in range(34):                             # hair by hair
                a, b = curve[int(r.random() ** 1.1 * (len(curve) - 1))]
                p.line(at([(a - .4, b + r.uniform(.2, 2.4)), (a + r.uniform(.8, 2.4), b - r.uniform(.6, 2.4))]), .55, shade(brow, r.choice((.6, .8, 1.15))), .8)


def paint_mouth(p, spec, my, k, dark, wide):
    style, skin = spec["mouth"], rgb(spec["skin"])
    lip = blend(skin, (176, 58, 62), .52)
    under, black, white = blend(shade(lip, 1.18), skin, .15), (46, 18, 20), (244, 241, 232)
    at = lambda points: [(128 + a * wide, my + b * k) for a, b in points]
    ends = {"smile": -3.2, "grin": -3.5, "frown": 3.6, "calm": -.4, "fangs": -2.5}.get(style, 0)
    half = {"smile": 13, "calm": 11, "frown": 12, "grin": 15.5, "fangs": 15}.get(style, 0)
    if style in ("smile", "calm", "frown"):
        middle = _arc([(-half, ends), (-half * .5, ends * .25 + .4), (0, .2), (half * .5, ends * .25 + .4), (half, ends)], 16)
        top = _arc([(half, ends), (half * .55, -3.4 + ends * .25), (2.4, -5.4), (0, -4.2), (-2.4, -5.4), (-half * .55, -3.4 + ends * .25), (-half, ends)], 18)
        low = _arc([(half, ends), (half * .55, 4.6 + ends * .15), (0, 6.8), (-half * .55, 4.6 + ends * .15), (-half, ends)], 16)
        p.poly(at(middle + top[1:]), shade(lip, .84))
        p.poly(at(middle + low[1:]), under)
        p.soft(128, my + 3.6 * k, 5 * wide, 1.6 * k, shade(under, 1.5), .5)
        p.line(at(middle), 1.5 * k, shade(lip, .34))
        for s in (-1, 1):
            p.soft(128 + s * (half + .5) * wide, my + ends * k, 2 * wide, 2.6 * k, shade(skin, .45), .6)
            if style == "smile":
                p.line(at(_arc([(s * 12, -19), (s * 17, -12), (s * 18.5, -5)])), 1.4 * k, shade(skin, .62), .45)
    elif style == "open":
        p.disc(128, my + 2 * k, 10.4 * wide, 13.5 * k, lip)
        p.disc(128, my + 2 * k, 8 * wide, 11 * k, black)
        p.disc(128, my + 2 * k, 8 * wide, 11 * k, white, 1, -.92, -.48)
        for a in (-4, -1.4, 1.4, 4):
            p.line(at([(a, -8), (a, -3.4)]), .5, (176, 168, 160))
        p.disc(128, my + 9.4 * k, 5.4 * wide, 4.4 * k, (188, 74, 78))
        p.soft(128, my + 9 * k, 3 * wide, 2.4 * k, (230, 130, 130), .5)
        p.soft(128, my + 14 * k, 5 * wide, 1.4 * k, shade(under, 1.4), .5)
    elif style in ("grin", "fangs"):
        mouth = _arc([(-15, -6), (-8, -4.2), (0, -3.8), (8, -4.2), (15, -6), (12.5, 4), (6.5, 9.4), (0, 10.6), (-6.5, 9.4), (-12.5, 4), (-15, -6)], 30)
        p.poly([(128 + (a - 128) * 1.10, my + (b - my) * (1.42 if b < my else 1.30)) for a, b in at(mouth)], lip)
        p.poly(at(mouth), black)
        p.only(at(mouth))
        if style == "grin":
            p.poly(at([(-15, -7), (15, -7), (13, 3.2), (0, 4.6), (-13, 3.2)]), white)
            for a in (-11.4, -8.6, -5.6, -2.7, 0, 2.7, 5.6, 8.6, 11.4):
                p.line(at([(a, -7), (a * .98, 4.4)]), .45, (186, 178, 168))
            p.line(at(_arc([(-13, 3.2), (0, 4.6), (13, 3.2)])), 1.1 * k, (120, 60, 60), .8)
            p.disc(128, my + 10 * k, 7 * wide, 4 * k, (186, 74, 78))
        else:
            for a in (-7.5, -4.5, -1.5, 1.5, 4.5, 7.5):
                p.poly(at(_arc([(a - 1.4, -7), (a - 1.3, -1.0), (a, -.2), (a + 1.3, -1.0), (a + 1.4, -7)])), white)
            for s in (-1, 1):
                p.poly(at([(s * 8.8, -7), (s * 13, -7), (s * 10.6, 7.5)]), white)
                p.poly(at([(s * 6.0, 11), (s * 8.4, 11), (s * 7.4, 3.4)]), white)
            p.disc(128, my + 11 * k, 5 * wide, 3.6 * k, (150, 50, 54))
        p.only(None)
        for s in (-1, 1):
            p.line(at(_arc([(s * 13, -20), (s * 19, -13), (s * 20.5, -6)])), 1.6 * k, shade(skin, .58), .5)


def _print(p, rect, spec, main, trim, tight=1.0):
    """A pattern over a piece of clothing; the same everywhere it is used."""
    style, (x, y, w, h) = spec["print"], rect
    r = random.Random(style)
    if style == "stripes":
        step = 16 * tight
        for i in range(int(w / step) + 1):
            for row in range(int(h)):
                p.span(x + i * step, min(x + w, x + i * step + step * .3), y + row, trim, .85)
    elif style == "hoops":
        for row in range(int(h)):
            if row // max(4, int(h / 11)) % 2:
                p.span(x, x + w, y + row, trim, .85)
    elif style == "checks":
        step = int(24 * tight)
        for row in range(int(h)):
            if row % step < step * .45:
                p.span(x, x + w, y + row, trim, .4)
            if row % step == int(step * .72):
                p.span(x, x + w, y + row, shade(main, .5), .5)
            for i in range(0, int(w), step):
                p.span(x + i, min(x + w, x + i + step * .45), y + row, trim, .4)
                p.span(min(x + w - 1, x + i + step * .72), min(x + w, x + i + step * .72 + 1), y + row, shade(main, .5), .5)
    elif style == "camo":
        tones = (shade(main, .6), trim, shade(main, 1.25))
        for i in range(int(w * h / 420)):
            cx, cy = x + r.random() * w, y + r.random() * h
            for _ in range(4):
                rx, ry = r.uniform(3, 11) * tight, r.uniform(2, 7) * tight
                ox, oy = cx + r.uniform(-9, 9), cy + r.uniform(-5, 5)
                if x + rx < ox < x + w - rx and y + ry + 1 < oy < y + h - ry - 2:
                    p.disc(ox, oy, rx, ry, tones[i % 3], .9)
    elif style == "stars":
        for i in range(int(w * h / 1500)):
            size = r.uniform(4, 9) * tight
            cx, cy = x + r.uniform(size + 1, w - size - 1), y + r.uniform(size + 1, h - size - 2)
            star = lambda size: [(cx + size * (1 if j % 2 == 0 else .42) * math.sin(math.pi * j / 5) * .8, cy - size * (1 if j % 2 == 0 else .42) * math.cos(math.pi * j / 5)) for j in range(10)]
            p.poly(star(size), trim)
            p.poly(star(size * .5), shade(trim, 1.4), .6)
    elif style == "flames":
        for tall, colour in ((.66, shade(trim, .75)), (.54, trim), (.36, shade(trim, 1.4))):
            count = int(w / 22)
            top = []
            for i in range(count):                          # tongues that lean
                a, b, high = x + w * i / count, x + w * (i + 1) / count, h * tall * (.55 + .45 * r.random())
                lean = r.uniform(-6, 6) * tight
                top += _arc([(a, y + h - 1 - h * tall * .25), (_mix(a, b, .25), y + h - 1 - high * .6), (_mix(a, b, .5) + lean, y + h - 1 - high)], 8)[:-1]
                top += _arc([(_mix(a, b, .5) + lean, y + h - 1 - high), (_mix(a, b, .70), y + h - 1 - high * .55), (b, y + h - 1 - h * tall * .25)], 8)
            p.poly([(x, y + h - 1)] + [(max(x, min(x + w, a)), b) for a, b in top] + [(x + w, y + h - 1)], colour, .92)
    elif style == "halves":
        for row in range(int(h)):
            p.span(x + w * .5 if w > 200 else x, x + w, y + row, trim)


# each digit as lines on a 4 by 7 field
DIGITS = {"0": (((0, 0), (4, 0), (4, 7), (0, 7), (0, 0)),), "1": (((.9, 1.2), (2.2, 0), (2.2, 7)), ((.6, 7), (3.8, 7))), "2": (((0, 0), (4, 0), (4, 3.4), (0, 3.6), (0, 7), (4, 7)),), "3": (((0, 0), (4, 0), (4, 7), (0, 7)), ((.8, 3.5), (4, 3.5))),
          "4": (((0, 0), (0, 3.9), (4, 3.9)), ((3.2, 0), (3.2, 7))), "5": (((4, 0), (0, 0), (0, 3.4), (4, 3.4), (4, 7), (0, 7)),), "6": (((4, 0), (0, 0), (0, 7), (4, 7), (4, 3.5), (0, 3.5)),), "7": (((0, 0), (4, 0), (1.6, 7)),),
          "8": (((0, 0), (4, 0), (4, 7), (0, 7), (0, 0)), ((0, 3.5), (4, 3.5))), "9": (((4, 3.5), (0, 3.5), (0, 0), (4, 0), (4, 7), (0, 7)),)}


def _number(p, text, cx, cy, size, colour, left=0, right=UNIT):
    """A shirt number round (cx, cy), with a dark rim; what is past left and right is left out."""
    wide, r = len(text) * 5.6 - 1.6, .62
    rows = range(int((cy - 5.4 * size) * FINE), int((cy + 5.4 * size) * FINE))
    p.inside = {y: (left * FINE, right * FINE) for y in rows}
    for grow, c in ((.42, shade(colour, .22)), (0, colour)):
        for i, digit in enumerate(text):
            at = lambda q: (cx + (q[0] + i * 5.6 - wide / 2) * size, cy + (q[1] - 3.5) * size * 1.12)
            for line in DIGITS[digit]:
                for a, b in zip(line, line[1:]):
                    n = math.hypot(b[0] - a[0], b[1] - a[1])
                    e = (r + grow) / n
                    a, b = (a[0] - (b[0] - a[0]) * e, a[1] - (b[1] - a[1]) * e), (b[0] + (b[0] - a[0]) * e, b[1] + (b[1] - a[1]) * e)
                    p.line([at(a), at(b)], (r + grow) * 2 * size, c)
    p.inside = None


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
        _print(p, TORSO, spec, under, main if top in ("overalls", "vest") else shade(main, .45) if top == "flannel" else trim)
    for y in range(h):                                      # rounder: darker under the arms and at the sides
        for cx in (x0 + 64, x0 + 192):
            for half in (4, 8, 12, 16):
                p.span(cx - half, cx + half, y0 + y, (0, 0, 0), .04)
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
    elif top == "jersey":
        for s in (-1, 1):
            p.poly([(mid + s * 128, row(.42)), (mid + s * 60, row(.42)), (mid + s * 0, row(.27)), (mid + s * 0, row(.24)), (mid + s * 60, row(.375)), (mid + s * 128, row(.375))], trim)
            p.poly([(mid + s * 48, row(.30)), (mid + s * 78, row(.30)), (mid + s * 74, row(.0)), (mid + s * 56, row(.0))], trim)
        if spec["number"]:
            _number(p, spec["number"], mid, row(.145), 6 if len(spec["number"]) == 1 else 5, trim)
            for shift in (0, w):                            # the back is cut in two by the picture's edge
                _number(p, spec["number"], x0 + shift, row(.24), 9 if len(spec["number"]) == 1 else 7, trim, x0, x0 + w)
    elif top == "overalls":
        p.poly([(mid - 30, row(.32)), (mid + 30, row(.32)), (mid + 46, row(.12)), (mid - 46, row(.12))], main)
        p.poly([(mid - 14, row(.27)), (mid + 14, row(.27)), (mid + 13, row(.20)), (mid, row(.185)), (mid - 13, row(.20))], shade(main, .75))
        for y in range(int(row(.12)), y0 + h):
            p.span(x0, x0 + w, y, main, .95)
    elif top == "robe":
        for s in (-1, 1):
            p.poly([(mid + s * 5, y0), (mid + s * 15, y0), (mid + s * 9, y0 + h - 1), (mid - s * 0, y0 + h - 1)], trim)
        p.line([(x0, row(.05)), (x0 + w, row(.05))], 8, trim)
    elif top == "flannel":                                  # what is under the open shirt
        gap = int(OPEN * w) + 1
        for y in range(h):
            p.span(mid - gap, mid + gap, y0 + y, trim)
            for s in (-1, 1):
                for k in (2, 4, 7, 11):
                    p.span(min(mid + s * gap, mid + s * (gap - k)), max(mid + s * gap, mid + s * (gap - k)), y0 + y, (0, 0, 0), .06)
    elif top == "space":
        for y in (.37, .10):
            p.line([(x0, row(y)), (x0 + w, row(y))], 6, trim)
    if top in ("tee", "long", "tank", "hoodie", "sweat", "bare") and spec["number"] and top != "bare":
        _number(p, spec["number"], mid, row(.27), 5, trim)
        for shift in (0, w):
            _number(p, spec["number"], x0 + shift, row(.24), 7, trim, x0, x0 + w)
    bottom, lower, edge = spec["bottom"], rgb(spec["bottomColor"]), rgb(spec["bottomTrim"])
    weave = {"jeans": "denim", "baggy": "denim", "armor": "metal"}.get(bottom, "cloth")
    if top not in ("bare", "armor"):                        # folds, from the armpits and over the waist
        for s in (-1, 1):
            for a, b, c in (((62, .37), (44, .33), (30, .315)), ((64, .33), (48, .28), (36, .25)), ((66, .13), (40, .085), (14, .080)), ((64, .06), (44, .020), (20, .026))):
                for back in (0, 1):
                    side = lambda q: (mid + s * q[0] if not back else (x0 if s > 0 else x0 + w) + s * q[0] * .9, row(q[1]))
                    p.line(_arc([side(a), side(b), side(c)]), 5, (0, 0, 0), .05)
    if top not in ("robe", "overalls"):                     # the trousers reach the waist
        waist = int(row(HEMS.get(top, .030 if top == "bare" else -.02)))
        p.fill((x0, waist, w, y0 + h - waist), shade(lower, .96), weave)
        if bottom in ("jeans", "pants", "shorts", "baggy", "cargo"):          # the fly and the pockets
            p.line(_arc([(mid, waist), (mid + 1, row(-.09)), (mid, row(-.13))]), 1.4, shade(lower, .55), .8)
            for s in (-1, 1) if waist < row(-.042) else ():
                p.line(_arc([(mid + s * 34, waist), (mid + s * 42, row(-.045)), (mid + s * 60, row(-.060))]), 1.4, edge if bottom in ("jeans", "baggy") else shade(lower, .55), .8)
    # arms: down the picture is from the shoulder to the wrist
    ax, ay, aw, ah = ARM
    sleeve = SLEEVES[top]
    cloth = under if top != "bare" else skin
    p.fill(ARM, cloth if sleeve else skin, kind if sleeve and top != "bare" else "skin")
    if sleeve:
        cut = ay + int(ah * (sleeve + .05)) if sleeve < 1 else ay + ah
        if top not in ("armor", "space"):
            _print(p, (ax, ay, aw, cut - ay), spec, under, main if top in ("overalls", "vest") else shade(main, .45) if top == "flannel" else trim, .8)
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
        if sleeve == 1 and top in ("suit", "long"):
            p.line([(ax, ay + ah - 5), (ax + aw, ay + ah - 5)], 6, trim)
    # legs: from the hip to the ankle
    lx, ly, lw, lh = LEG
    length, _ = TROUSERS[bottom]
    if length:
        p.fill(LEG, lower, weave)
        if bottom in ("jeans", "baggy"):
            for cx in (lx + 32, lx + 96):
                p.line([(cx, ly), (cx, ly + lh - 1)], 1.6, edge, .8)
            for y, tall in ((ly + 34, 30), (ly + 88, 22)):  # worn in front
                p.soft(lx + 64, y, 17, tall, shade(lower, 1.45), .42)
            for cx in (lx + 32, lx + 96):
                p.line([(cx + 3, ly), (cx + 3, ly + lh - 1)], .6, edge, .7)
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
        if bottom != "armor":                               # folds behind the knee and at the ankle
            for t in (.455, .50, .54, .88, .92, .955):
                for cx, much in ((lx + 6, .16), (lx + lw - 6, .16), (lx + 64, .09)):
                    p.line(_arc([(max(lx, cx - 22), ly + lh * t), (cx, ly + lh * (t + .014)), (min(lx + lw, cx + 22), ly + lh * (t - .006))]), 1.8, (0, 0, 0), much)
        if length < 1:
            cut = ly + int(lh * (length + .045))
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
    if robe or bottom in ("long",):
        if robe:
            _print(p, DRAPE, spec, main, trim)
        elif spec["print"] in ("checks", "hoops", "stars"):
            _print(p, DRAPE, spec, lower, edge)
        for k in range(10):                                 # folds
            cx = dx + dw * (k + .5) / 10
            p.poly([(cx - 1, dy + 20), (cx + 1, dy + 20), (cx + 5, dy + dh - 1), (cx - 5, dy + dh - 1)], (0, 0, 0), .06)
        p.line([(dx, dy + dh - 6), (dx + dw, dy + dh - 6)], 9, trim if robe else edge)
        p.line([(dx, dy + 3), (dx + dw, dy + 3)], 7, trim if robe else shade(lower, .6))
        if robe:
            p.poly([(dx + 124, dy), (dx + 132, dy), (dx + 136, dy + dh - 1), (dx + 120, dy + dh - 1)], trim)


def picture(spec, mesh=None):
    p, mesh = Paint(), mesh or build(spec)
    p.fill((256, 256, 256, 256), (128, 128, 128), "cloth")
    for tone, light in enumerate((.70, 1, 1.12)):
        x, y, w, h = HAIR
        p.fill((x + w // 3 * tone, y, w // 3, h), shade(rgb(spec["hairColor"]), light), "hair")
    paint_face(p, spec)
    paint_clothes(p, spec)
    for (colour, kind), k in mesh.cells.items():
        x, y, size = mesh.square(k)
        p.fill((x, y, size, size), colour, "felt" if kind == "cloth" else kind)
    if mesh.shell:
        rider_wear.paint_helmet(p, spec, mesh.shell, mesh.shell_area())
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


import rider_wear  # noqa: E402  (it draws with what is above)

CHOICES.update(guard=rider_wear.GUARDS, peak=rider_wear.PEAKS, visor=rider_wear.VISORS, lens=rider_wear.LENSES, helmetPrint=rider_wear.PATTERNS, topper=rider_wear.TOPPERS)
