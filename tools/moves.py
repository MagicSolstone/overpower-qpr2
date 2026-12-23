"""Your own animations: a few poses with times between them, made into the game's animation files.

What the Studio's Animations page keeps is a "move" (moves.json, one file for every vehicle and one for each vehicle
that has its own, beside the animations it makes):

    {"steps": [{"q": 31 rotations x y z w, "p": the hips' place, "time": seconds to get there, "stay": seconds there,
                "through": true when it keeps moving through the pose, "bike": {"tilt", "turn", "roll", "up"}}, ...],
     "mode": "hold" or "once", "rock": the step from which it goes back and forth while held (tricks),
     "back": seconds to sit down again ("once"), "title", "points", "hold", "level"}

Two kinds (docs/animation-format.md):
  tricks   in place of one of the game's 28: Stunts/<file>.cuban, Stunts/<trick>_vehicle.cuban and a line of tricks.txt
  riding   what the rider does on two wheels, in the air and so on: Riding/<situation>.cuban, played round and round
The game's side is src/decomp/moves_ext.c."""
import json
import math
import re

import anim

BONES = 31
TRICK_KEY = 0.025               # seconds between a trick's keys: speed 0.5 of the game's 0.05
TRICK_SPEED = 0.5
RIDING_KEY = 0.05               # moves_ext.c: KEYS_PER_SECOND
MOST_KEYS = 600
MOST_STEPS = 24
MOST_VEHICLE_TRICKS = 22        # moves_ext.c: BIKES

# the game's name of a trick: its file in Animations\\Stunts
TRICKS = {
    "Scissors": "leg_splt", "Split_X": "splits_X", "Can_Can": "double_can_can", "Superman": "Superman",
    "Bar_Hop": "barhop", "Nac_Nac": "nac_nac", "Seat_Grab": "seat_grab", "Saran_Wrap": "saran_wrap",
    "Surfer": "Surfer", "Rodeo": "rodeo", "Heart_Attack": "heartattack", "Clicker": "clicker",
    "Yogi": "Y", "Spin_Bike": "bike_spin", "Lazy_Boy": "lazy_boy", "Pendulum": "pendulum",
    "Cordova": "cordova", "Handstand_Spin": "handstand_spin", "Cliffhanger": "Cliffhanger", "Turn_Around": "turn_around",
    "Scarecrow": "crucifixtion", "Break_Spin": "Break_spin", "Reverse_Spin": "reverse_spin_grab", "Air_Walk": "airwalk",
    "Surfer_Flip": "Surfer_Spin", "Log_Run": "log_run", "Seat_Grab_Handstand": "Seatgrab_handstand",
    "Pommel_Horse": "pommel_horse"}
RIDING = ("wheelie", "two_wheels", "two_wheels_right", "nose", "air", "boost", "still")
BIKE = ("tilt", "turn", "roll", "up")


# ---- checking what the page sent ---------------------------------------------------------------------
def _number(value, low, high, what):
    try:
        value = float(value)
    except (TypeError, ValueError):
        raise ValueError(what + " is not a number") from None
    if not math.isfinite(value):
        raise ValueError(what + " is not a number")
    return min(max(value, low), high)


def _rotation(q):
    if not isinstance(q, (list, tuple)) or len(q) != 4:
        raise ValueError("a pose is not whole")
    q = [_number(v, -4, 4, "a rotation") for v in q]
    length = math.sqrt(sum(v * v for v in q))
    if length < 0.01:
        raise ValueError("a pose is not whole")
    return [round(v / length, 6) for v in q]


def clean(kind, sent):
    """The move as it is kept, or ValueError."""
    if not isinstance(sent, dict) or not isinstance(sent.get("steps"), list) or not sent["steps"]:
        raise ValueError("an animation needs at least one pose")
    if len(sent["steps"]) > MOST_STEPS:
        raise ValueError("an animation can have up to %d poses" % MOST_STEPS)
    out = {"steps": []}
    for step in sent["steps"]:
        if not isinstance(step, dict) or not isinstance(step.get("q"), list) or len(step["q"]) != BONES:
            raise ValueError("a pose is not whole")
        place = step.get("p")
        if not isinstance(place, list) or len(place) != 3:
            raise ValueError("a pose is not whole")
        kept = {"q": [_rotation(q) for q in step["q"]], "p": [round(_number(v, -5, 5, "a place"), 5) for v in place],
                "time": round(_number(step.get("time", 0.3), 0.05, 5, "a time"), 3),
                "stay": round(_number(step.get("stay", 0), 0, 5, "a time"), 3), "through": bool(step.get("through"))}
        if kind == "tricks":
            bike = step.get("bike") or {}
            kept["bike"] = {k: round(_number(bike.get(k, 0), -2 if k == "up" else -1440, 2 if k == "up" else 1440,
                                             "the vehicle's movement"), 3) for k in BIKE}
        out["steps"].append(kept)
    if kind == "tricks":
        out["mode"] = "once" if sent.get("mode") == "once" else "hold"
        last = len(out["steps"]) - 1
        out["rock"] = int(_number(sent.get("rock", last), 0, last, "a pose")) if out["mode"] == "hold" else last
        out["back"] = round(_number(sent.get("back", 0.3), 0.05, 5, "a time"), 3)
        out["title"] = re.sub(r"[^A-Za-z0-9 !?'.&-]", "", str(sent.get("title") or "")).strip()[:24]
        for key, most in (("points", 65000), ("hold", 65000), ("level", 7)):
            if sent.get(key) is not None:
                out[key] = int(_number(sent[key], 0, most, key))
    return out


# ---- between the poses ---------------------------------------------------------------------------------
def turned(tilt, turn, roll):
    """The rotation of three angles in degrees: tilt about x, then turn about y, then roll about z."""
    def about(axis, angle):
        q = [0.0, 0.0, 0.0, math.cos(math.radians(angle) / 2)]
        q[axis] = math.sin(math.radians(angle) / 2)
        return q
    return times(about(2, roll), times(about(1, turn), about(0, tilt)))


def times(a, b):
    return [a[3] * b[0] + a[0] * b[3] + a[1] * b[2] - a[2] * b[1],
            a[3] * b[1] - a[0] * b[2] + a[1] * b[3] + a[2] * b[0],
            a[3] * b[2] + a[0] * b[1] - a[1] * b[0] + a[2] * b[3],
            a[3] * b[3] - a[0] * b[0] - a[1] * b[1] - a[2] * b[2]]


def between(a, b, t):
    dot = sum(x * y for x, y in zip(a, b))
    sign = -1 if dot < 0 else 1
    dot = min(abs(dot), 1.0)
    if dot > 0.9995:
        out = [x * (1 - t) + sign * y * t for x, y in zip(a, b)]
    else:
        angle = math.acos(dot)
        s = math.sin(angle)
        out = [x * math.sin((1 - t) * angle) / s + sign * y * math.sin(t * angle) / s for x, y in zip(a, b)]
    length = math.sqrt(sum(v * v for v in out)) or 1.0
    return [v / length for v in out]


def eased(t, start, end):
    """0 to 1 over a stretch; `start`, `end`: it is moving there already (1) or at rest (0)."""
    return ((start + end - 2) * t + 3 - 2 * start - end) * t * t + start * t


REST = {k: 0.0 for k in BIKE}


def stops(kind, move, seat):
    """[(when, rotations, hips, vehicle, moving through)] of a move from beginning to end, and when the part that rocks
    back and forth begins. A trick starts sitting; a riding move ends where it began."""
    steps, out, now, rock = move["steps"], [], 0.0, None
    if kind == "tricks":
        out.append((0.0, seat["q"], seat["p"], REST, 0))
    for i, step in enumerate(steps):
        if kind == "tricks" or i:
            now += step["time"]
        last = i == len(steps) - 1
        through = 1 if step["through"] and not step["stay"] and not (kind == "tricks" and last and move["mode"] == "hold") else 0
        if kind == "tricks" and move["mode"] == "hold" and i == move["rock"]:
            rock = now
            through = 0                                 # it turns round here
        bike = step.get("bike") or REST
        out.append((now, step["q"], step["p"], bike, through))
        if step["stay"] and not (kind == "tricks" and last and move["mode"] == "hold"):
            now += step["stay"]
            out.append((now, step["q"], step["p"], bike, 0))
    if kind == "tricks" and move["mode"] == "once":
        whole = {k: 360.0 * round(steps[-1].get("bike", REST)[k] / 360) if k != "up" else 0.0 for k in BIKE}
        out.append((now + move["back"], seat["q"], seat["p"], whole, 0))
    elif kind == "riding" and len(steps) > 1:
        first = out[0]
        out.append((now + steps[0]["time"], first[1], first[2], first[3], first[4]))
    return out, rock


def at(points, when):
    """(rotations, hips, vehicle) at a time."""
    if when <= points[0][0]:
        return points[0][1:4]
    for a, b in zip(points, points[1:]):
        if when < b[0]:
            t = eased((when - a[0]) / (b[0] - a[0]), a[4], b[4])
            return ([between(x, y, t) for x, y in zip(a[1], b[1])], [x * (1 - t) + y * t for x, y in zip(a[2], b[2])],
                    {k: a[3][k] * (1 - t) + b[3][k] * t for k in BIKE})
    return points[-1][1:4]


def bake(kind, move, seat, rest):
    """{"rider": .cuban, "vehicle": .cuban or None, "keys", "loop"}. rest: each bone's place on its parent."""
    points, rock = stops(kind, move, seat)
    gap = TRICK_KEY if kind == "tricks" else RIDING_KEY
    keys = max(round(points[-1][0] / gap), 1 if kind == "riding" else 3) + 1
    if keys > MOST_KEYS:
        raise ValueError("this animation is too long: %.0f seconds at most" % (MOST_KEYS * gap))
    if kind == "riding" and len(move["steps"]) > 1:
        gap = points[-1][0] / (keys - 1)                # so that it ends exactly where it begins
    frames = [at(points, i * gap) for i in range(keys)]
    frames[-1] = points[-1][1:4]
    rider = {"bones": BONES, "keys": keys, "frames": keys, "flag": 0,
             "quaternions": [[f[0][b] for f in frames] for b in range(BONES)],
             "positions": [[f[1] for f in frames]] + [[list(rest[b])] * keys for b in range(1, BONES)]}
    vehicle = None
    if any(abs(f[2][k]) > 1e-4 for f in frames for k in BIKE):
        vehicle = anim.build_cuban({"bones": 1, "keys": keys, "frames": keys, "flag": 0,
                                    "quaternions": [[turned(f[2]["tilt"], f[2]["turn"], f[2]["roll"]) for f in frames]],
                                    "positions": [[(0.0, f[2]["up"], 0.0) for f in frames]]})
    loop = 0 if rock is None else min(keys - 1 - round(rock / gap), 255, keys - 2)
    return {"rider": anim.build_cuban(rider), "vehicle": vehicle, "keys": keys, "loop": max(loop, 0)}


def trick_line(name, move, baked):
    """The line of tricks.txt that goes with a trick."""
    flags = 1 if move["mode"] == "once" else 0x20 if baked["vehicle"] else 0
    words = [name, "speed=%g" % TRICK_SPEED, "flags=%d" % flags, "loop=%d" % baked["loop"], "loopexit=%d" % baked["loop"]]
    words += ["%s=%d" % (k, move[k]) for k in ("points", "hold", "level") if move.get(k) is not None]
    if baked["vehicle"]:
        words.append("bike=1")
    if move.get("title"):
        words.append("title=" + move["title"])
    return " ".join(words)


# ---- the files ---------------------------------------------------------------------------------------------
def read(folder):
    """{"tricks": {name: move}, "riding": {name: move}} kept in a folder of animations."""
    out = {"tricks": {}, "riding": {}}
    try:
        kept = json.loads((folder / "moves.json").read_text("utf-8"))
    except (OSError, ValueError):
        return out
    for kind, names in (("tricks", TRICKS), ("riding", RIDING)):
        for name, move in (kept.get(kind) or {}).items() if isinstance(kept, dict) else ():
            if name in names:
                try:
                    out[kind][name] = clean(kind, move)
                except ValueError:
                    pass
    return out


def files_of(folder, kind, name):
    if kind == "riding":
        return [folder / "Riding" / (name + ".cuban")]
    return [folder / "Stunts" / (TRICKS[name] + ".cuban"), folder / "Stunts" / (name + "_vehicle.cuban")]


def write(folder, kept, seat, rest, gone=()):
    """Makes every file of a folder's moves again. gone: [(kind, name)] whose files go away. Nothing is written when
    one of the moves cannot be made."""
    made, lines = {}, []
    for kind in ("tricks", "riding"):
        for name, move in kept[kind].items():
            baked = bake(kind, move, seat, rest)
            paths = files_of(folder, kind, name)
            made[paths[0]] = baked["rider"]
            if kind == "tricks":
                made[paths[1]] = baked["vehicle"]
                lines.append(trick_line(name, move, baked))
    if sum(" bike=1" in line for line in lines) > MOST_VEHICLE_TRICKS:
        raise ValueError("up to %d tricks can move the vehicle" % MOST_VEHICLE_TRICKS)
    for kind, name in gone:
        for path in files_of(folder, kind, name):
            path.unlink(missing_ok=True)
    for path, data in made.items():
        if data is None:
            path.unlink(missing_ok=True)
        else:
            path.parent.mkdir(parents=True, exist_ok=True)
            path.write_bytes(data)
    listing, source = folder / "tricks.txt", folder / "moves.json"
    if lines:
        folder.mkdir(parents=True, exist_ok=True)
        listing.write_text("\n".join(sorted(lines)) + "\n", "ascii")
    else:
        listing.unlink(missing_ok=True)
    if kept["tricks"] or kept["riding"]:
        folder.mkdir(parents=True, exist_ok=True)
        source.write_text(json.dumps(kept, separators=(",", ":")), "utf-8")
    else:
        source.unlink(missing_ok=True)


def seat_of(pose):
    """Sitting, from the lean back animation: its first key on top of its base pose."""
    last = pose["keys"] - 1
    return {"q": [times(row[0], row[last]) for row in pose["quaternions"]],
            "p": [a + b for a, b in zip(pose["positions"][0][0], pose["positions"][0][last])]}


def steps_from(pose, count=3):
    """A few poses out of one of the game's animations, to start from: evenly spread, the last one included."""
    keys, out = pose["frames"], []
    count = max(1, min(count, keys - 1))
    for i in range(1, count + 1):
        k = round((keys - 1) * i / count)
        out.append({"q": [list(row[k]) for row in pose["quaternions"]], "p": list(pose["positions"][0][k]),
                    "time": round(max((keys - 1) / count * 0.028, 0.05), 3), "stay": 0, "through": i < count, "bike": dict(REST)})
    return out
