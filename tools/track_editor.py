"""Edit the game's tracks and make new ones, in your web browser.

    py -3 tools\\track_editor.py            then open http://127.0.0.1:8137

Moves, resizes, turns, copies and deletes checkpoints, grid slots, respawns,
trick boxes and placed objects, moves and turns the inflatable arches, and
edits the track's settings.

Editing an original track writes to mods\\files\\, which the game reads in place
of the disc files. A custom track is its own folder in mods\\tracks\\, chosen in
the game with the switch on the menus. The disc files are never changed.
Everything in mods\\ is made from game data: keep it out of the repo.
"""
import json
import math
import os
import re
import shutil
import sys
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
from pathlib import Path

import track_data
import track_view

ROOT = Path(__file__).resolve().parent.parent
GAME = ROOT / "recomp" / "game"
DISC = GAME / "ATV"                 # loose copy of what the game's archive holds
MODS = ROOT / "mods" / "files"
TRACKS = ROOT / "mods" / "tracks"
PAGE = Path(__file__).with_name("track_editor.html")
PORT = int(os.environ.get("PORT") or 8137)
SETTINGS = Path("Setup/Tracks.xml")

# mode: the slots the game plays it on, and the tracks a new one may start from
RACE_SLOTS = [f"{place}{n}" for place in ("Dunes", "Forest", "Glacier", "Industrial", "Swamp") for n in (1, 2, 3)]
STADIUMS = ["Stadium1", "Stadium2", "Stadium3", "Stadium4"]
MODES = {
    "race": {"slots": RACE_SLOTS, "from": RACE_SLOTS},
    "freestyle": {"slots": ["Stadium1"], "from": STADIUMS + RACE_SLOTS},
    "challenge": {"slots": ["Stadium2"], "from": STADIUMS},
}


def track_names():
    return sorted(p.stem for p in DISC.glob("Levels/*/World/*.row"))


def custom_tracks():
    found = []
    for path in sorted(TRACKS.glob("*/track.json")):
        info = json.loads(path.read_text("utf-8"))
        found.append({"key": "@" + path.parent.name, **info})
    return found


def row_path(track):
    return Path("Levels") / track / "World" / f"{track}.row"


def kdt_path(track):
    return Path("Levels") / track / "Kdt" / f"{track}.kdt"


class Target:
    """What is being edited: an original track, or a custom one ("@folder")."""

    def __init__(self, key):
        if key.startswith("@"):
            custom = next((t for t in custom_tracks() if t["key"] == key), None)
            if not custom:
                raise ValueError(f"no custom track {key}")
            self.custom = custom
            self.base = custom["base"]
            self.folder = TRACKS / key[1:] / "files"
            self.layers = [self.folder, MODS, DISC]
            self.slots = MODES[custom["mode"]]["slots"]
        else:
            if key not in track_names():
                raise ValueError(f"no track {key}")
            self.custom = None
            self.base = key
            self.folder = MODS
            self.layers = [MODS, DISC]
            self.slots = [key]

    def find(self, relative):
        """The copy of a file this track uses."""
        return next((layer / relative for layer in self.layers if (layer / relative).exists()),
                    DISC / relative)

    def write(self, relative, data):
        (self.folder / relative).parent.mkdir(parents=True, exist_ok=True)
        (self.folder / relative).write_bytes(data)

    def edited(self):
        return (self.folder / row_path(self.base)).exists()


def block(text, track):
    match = re.search(rf"<{track}\s.*?</{track}>", text, re.S)
    if not match:
        raise ValueError(f"{track} is not in Tracks.xml")
    return match


def read_settings(text, track):
    body = block(text, track).group(0)
    head = body[:body.index(">")]
    settings = dict(re.findall(r'(\w+)="([^"]*)"', head))
    colours = {name: dict(re.findall(r'(\w)="([^"]*)"', rest))
               for name, rest in re.findall(r"<(m\w*Colour)\s([^>]*)/>", body)}
    return settings, colours


def write_settings(text, track, settings, colours):
    match = block(text, track)
    body = match.group(0)
    end = body.index(">")
    head = body[:end]
    for key, value in settings.items():
        if not re.fullmatch(r"\w+", key) or not re.fullmatch(r'[^"<>&\r\n]*', value):
            raise ValueError(f"setting not usable: {key}={value!r}")
        head = re.sub(rf'(\s{key}=)"[^"]*"', lambda m: f'{m.group(1)}"{value}"', head)
    body = head + body[end:]
    old = read_settings(text, track)[1]
    for name, channels in colours.items():
        values = {c: float(channels[c]) for c in "ARGB"}
        if name not in old or all(abs(float(old[name][c]) - v) < 1e-6 for c, v in values.items()):
            continue            # leave unchanged lines exactly as they were
        line = f"<{name} " + " ".join(f'{c}="{v}"' for c, v in values.items()) + "/>"
        body = re.sub(rf"<{re.escape(name)}\s[^>]*/>", lambda m: line, body)
    return text[:match.start()] + body + text[match.end():]


def put_block(text, slot, body):
    """Give a slot another track's settings block, keeping its own unlock flags."""
    old = block(text, slot)
    tag = re.match(r"<(\w+)", body).group(1)
    body = f"<{slot}" + body[len(tag) + 1:-len(tag) - 3] + f"</{slot}>"
    for key in ("mAvailable", "mAvailableForDemo"):
        value = re.search(rf'\s{key}="([^"]*)"', old.group(0)).group(1)
        body = re.sub(rf'(\s{key}=)"[^"]*"', lambda m: f'{m.group(1)}"{value}"', body, count=1)
    return text[:old.start()] + body + text[old.end():]


def arch_boxes(target, data):
    """The arches as editor boxes: rotation is how far each has been turned."""
    disc_row = (DISC / row_path(target.base)).read_bytes()
    disc_kdt = (DISC / kdt_path(target.base)).read_bytes()
    found, own = [], set()
    for number, arch in enumerate(track_data.arches(disc_row, disc_kdt)):
        middle, degrees = track_data.arch_state(disc_row, data, arch)
        cos, sin = math.cos(math.radians(degrees)), math.sin(math.radians(degrees))
        shape = []
        for i in arch["triangles"]:
            corners = track_data.corners_of(disc_kdt, i)
            shape.append([round(p[a] - arch["centre"][a], 2) for p in corners for a in (0, 2)])
            own.add(corners)
        found.append({"at": number, "name": f"Arch {number + 1}", "kind": "arch", "position": middle,
                      "size": arch["size"], "rotation": [cos, 0, -sin, 0, 1, 0, sin, 0, cos], "shape": shape})
    return found, own


def flat_area(corners):
    """A triangle's area seen from above."""
    a, b, c = corners
    return abs((b[0] - a[0]) * (c[2] - a[2]) - (c[0] - a[0]) * (b[2] - a[2])) / 2


def load(key):
    target = Target(key)
    data = target.find(row_path(target.base)).read_bytes()
    settings, colours = read_settings(target.find(SETTINGS).read_bytes().decode("latin-1"), target.slots[0])
    arches, own = arch_boxes(target, data)
    # the arches' own surfaces are drawn with the arches, so that they move
    # also left out: the vast flat catch floor under some tracks, which would
    # colour everything around them
    mesh = [t for t in track_view.triangles(DISC / kdt_path(target.base))
            if t[0] not in own and not (t[1][1] > 0.99 and flat_area(t[0]) > 10000)]
    mesh.sort(key=lambda t: max(p[1] for p in t[0]))          # lowest first, for painting
    boxes = track_data.boxes(data)
    for box in boxes:
        box["kind"] = track_data.kind(box["name"])
    boxes += [dict(item, kind="object") for item in track_data.objects(data)]
    boxes += arches
    return {"boxes": boxes, "settings": settings, "colours": colours,
            "custom": target.custom, "base": target.base, "modded": target.edited(),
            "triangles": [[round(v, 1) for p in corners for v in p] for corners, _, _ in mesh],
            "shades": ["#" + track_view.shade(normal, kind).hex() for _, normal, kind in mesh]}


def use_loose_files():
    """The game only looks for loose files when user.xml says so, from start."""
    text = (GAME / "user.xml").read_text("latin-1")
    MODS.mkdir(parents=True, exist_ok=True)
    (MODS / "user.xml").write_text(text.replace('mUseArchive="1"', 'mUseArchive="0"'), "latin-1", newline="")


def save(key, changes):
    """changes: boxes (edited), added (copies), removed (offsets), settings, colours."""
    target = Target(key)
    base, done = target.base, []
    data = bytearray(target.find(row_path(base)).read_bytes())
    before = bytes(data)
    moved = []
    for box in changes.get("boxes", []):
        if box.get("kind") == "arch":
            moved.append(box)
        else:
            track_data.write_box(data, box)
    if moved:
        disc_row = (DISC / row_path(base)).read_bytes()
        disc_kdt = (DISC / kdt_path(base)).read_bytes()
        kdt = bytearray(target.find(kdt_path(base)).read_bytes())
        old_kdt = bytes(kdt)
        arches = track_data.arches(disc_row, disc_kdt)
        for box in moved:
            if not 0 <= int(box["at"]) < len(arches):
                raise ValueError(f"no arch {box['name']}")
            position = [float(v) for v in box["position"]]
            degrees = math.degrees(math.atan2(box["rotation"][6], box["rotation"][8]))
            track_data.move_arch(disc_row, disc_kdt, data, kdt, arches[int(box["at"])], position, degrees)
        track_data.refit(kdt)
        if bytes(kdt) != old_kdt:
            target.write(kdt_path(base), kdt)
            done.append(str(kdt_path(base)))
    track_data.restructure(data, changes.get("added", []), changes.get("removed", []))
    if bytes(data) != before:
        target.write(row_path(base), data)
        done.append(str(row_path(base)))

    text = target.find(SETTINGS).read_bytes().decode("latin-1")
    new = write_settings(text, target.slots[0], changes.get("settings", {}), changes.get("colours", {}))
    if new != text:
        for slot in target.slots[1:]:
            new = put_block(new, slot, block(new, target.slots[0]).group(0))
        target.write(SETTINGS, new.encode("latin-1"))
        done.append(str(SETTINGS))
    if done:
        use_loose_files()
    return done


def new_track(name, mode, source):
    """A custom track starting as a copy of a track, original or custom."""
    name = " ".join(str(name).split())
    if not re.fullmatch(r"[A-Za-z0-9 '!&.,()\-]{1,32}", name):
        raise ValueError("name: 1 to 32 letters, digits, spaces and ' ! & . , ( ) -")
    if mode not in MODES:
        raise ValueError("mode must be race, freestyle or challenge")
    origin = Target(source)
    if origin.base not in MODES[mode]["from"]:
        raise ValueError(f"a {mode} track cannot start from {origin.base}")
    stem = re.sub(r"[^a-z0-9]+", "-", name.lower()).strip("-") or "track"
    folder, n = TRACKS / stem, 2
    while folder.exists():
        folder, n = TRACKS / f"{stem}-{n}", n + 1

    row = origin.find(row_path(origin.base)).read_bytes()
    kdt = origin.find(kdt_path(origin.base)).read_bytes()
    body = block(origin.find(SETTINGS).read_bytes().decode("latin-1"), origin.slots[0]).group(0)
    # the settings must name the track whose files they go with
    body = re.sub(r'(\smTrackName=)"[^"]*"', lambda m: f'{m.group(1)}"{origin.base}"', body, count=1)
    current = MODS / SETTINGS if (MODS / SETTINGS).exists() else DISC / SETTINGS
    text = current.read_bytes().decode("latin-1")
    for slot in MODES[mode]["slots"]:
        text = put_block(text, slot, body)

    folder.mkdir(parents=True)
    (folder / "track.json").write_text(
        json.dumps({"name": name, "mode": mode, "base": origin.base}, indent=1) + "\n", "utf-8")
    key = "@" + folder.name
    target = Target(key)
    target.write(row_path(origin.base), row)
    target.write(kdt_path(origin.base), kdt)
    target.write(SETTINGS, text.encode("latin-1"))
    use_loose_files()
    return key


def tidy():
    """Remove emptied folders, and the loose-file switch once no mod is left."""
    if not MODS.exists():
        return
    for folder in sorted((p for p in MODS.rglob("*") if p.is_dir()), reverse=True):
        if not any(folder.iterdir()):
            folder.rmdir()
    if [p.name for p in MODS.iterdir()] == ["user.xml"] and not custom_tracks():
        (MODS / "user.xml").unlink()
        MODS.rmdir()


def revert(key):
    """Undo the changes to an original track."""
    target = Target(key)
    if target.custom:
        raise ValueError("delete a custom track instead")
    (MODS / row_path(key)).unlink(missing_ok=True)
    (MODS / kdt_path(key)).unlink(missing_ok=True)
    modded = MODS / SETTINGS
    if modded.exists():
        original = (DISC / SETTINGS).read_bytes().decode("latin-1")
        text = modded.read_bytes().decode("latin-1")
        match = block(text, key)
        text = text[:match.start()] + block(original, key).group(0) + text[match.end():]
        if text == original:
            modded.unlink()
        else:
            modded.write_bytes(text.encode("latin-1"))
    tidy()


def delete(key):
    if not Target(key).custom:
        raise ValueError("only custom tracks can be deleted")
    shutil.rmtree(TRACKS / key[1:])
    if not any(TRACKS.iterdir()):
        TRACKS.rmdir()
    tidy()


class Server(ThreadingHTTPServer):
    allow_reuse_address = False         # on Windows, reuse lets two editors share a port


class Handler(BaseHTTPRequestHandler):
    def reply(self, body, kind="application/json", status=200):
        data = body if isinstance(body, bytes) else json.dumps(body).encode()
        self.send_response(status)
        self.send_header("Content-Type", kind)
        self.send_header("Content-Length", str(len(data)))
        self.send_header("Cache-Control", "no-store")
        self.end_headers()
        self.wfile.write(data)

    def local(self):
        """Refuse requests made by other web sites through your browser."""
        hosts = (f"127.0.0.1:{PORT}", f"localhost:{PORT}")
        origin = self.headers.get("Origin")
        return self.headers.get("Host") in hosts and (not origin or origin.split("//")[-1] in hosts)

    def key(self, prefix):
        """The track named in the address, if it is one that exists."""
        name = self.path[len(prefix):]
        known = track_names() + [t["key"] for t in custom_tracks()]
        return name if self.path.startswith(prefix) and name in known else None

    def do_GET(self):
        if not self.local():
            return self.reply({"error": "refused"}, status=403)
        if self.path == "/":
            return self.reply(PAGE.read_bytes(), "text/html; charset=utf-8")
        if self.path == "/api/tracks":
            return self.reply({"original": track_names(), "custom": custom_tracks(),
                               "modes": {mode: rules["from"] for mode, rules in MODES.items()}})
        if self.key("/api/track/"):
            return self.reply(load(self.key("/api/track/")))
        return self.reply({"error": "not found"}, status=404)

    def do_POST(self):
        if not self.local() or self.headers.get("Content-Type") != "application/json":
            return self.reply({"error": "refused"}, status=403)
        try:
            changes = json.loads(self.rfile.read(int(self.headers.get("Content-Length", 0))) or b"{}")
            if self.path == "/api/new":
                return self.reply({"key": new_track(changes["name"], changes["mode"], changes["from"])})
            if self.key("/api/track/"):
                return self.reply({"saved": save(self.key("/api/track/"), changes)})
            if self.key("/api/revert/"):
                revert(self.key("/api/revert/"))
                return self.reply({"reverted": True})
            if self.key("/api/delete/"):
                delete(self.key("/api/delete/"))
                return self.reply({"deleted": True})
        except (ValueError, KeyError, TypeError, OSError) as error:
            return self.reply({"error": str(error)}, status=400)
        return self.reply({"error": "not found"}, status=404)

    def log_message(self, *args):
        pass


if __name__ == "__main__":
    if not DISC.is_dir():
        sys.exit(f"No game files at {DISC}")
    try:
        server = Server(("127.0.0.1", PORT), Handler)
    except OSError:
        sys.exit(f"Port {PORT} is busy: is another track editor still running?")
    print(f"Track editor: http://127.0.0.1:{PORT}   (Ctrl+C to stop)", flush=True)
    server.serve_forever()
