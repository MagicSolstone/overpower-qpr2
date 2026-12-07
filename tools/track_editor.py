"""Edit the game's tracks in your web browser.

    py -3 tools\\track_editor.py            then open http://127.0.0.1:8137

Moves, resizes and turns checkpoints, grid slots, respawns, trick boxes,
placed objects and other boxes, moves and turns the inflatable arches, and
edits the track's settings. Saving writes to
mods\\files\\, which the game reads in place of the disc files; the disc files
are never changed. "Remove my changes" undoes a track. Everything in mods\\ is
made from game data: keep it out of the repo.
"""
import json
import math
import os
import re
import sys
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
from pathlib import Path

import track_data
import track_view

ROOT = Path(__file__).resolve().parent.parent
GAME = ROOT / "recomp" / "game"
DISC = GAME / "ATV"                 # loose copy of what the game's archive holds
MODS = ROOT / "mods" / "files"
PAGE = Path(__file__).with_name("track_editor.html")
PORT = int(os.environ.get("PORT") or 8137)


def track_names():
    return sorted(p.stem for p in DISC.glob("Levels/*/World/*.row"))


def current(relative):
    """The modded copy of a disc file if there is one, else the disc's."""
    modded = MODS / relative
    return modded if modded.exists() else DISC / relative


def row_path(track):
    return Path("Levels") / track / "World" / f"{track}.row"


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


def kdt_path(track):
    return Path("Levels") / track / "Kdt" / f"{track}.kdt"


def arch_boxes(track, data):
    """The arches as editor boxes: rotation is how far each has been turned."""
    disc_row = (DISC / row_path(track)).read_bytes()
    disc_kdt = (DISC / kdt_path(track)).read_bytes()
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


def load(track):
    data = current(row_path(track)).read_bytes()
    settings, colours = read_settings(current(Path("Setup/Tracks.xml")).read_text("latin-1"), track)
    arches, own = arch_boxes(track, data)
    # the arches' own surfaces are drawn with the arches, so that they move
    mesh = [t for t in track_view.triangles(DISC / kdt_path(track)) if t[0] not in own]
    mesh.sort(key=lambda t: max(p[1] for p in t[0]))          # lowest first, for painting
    boxes = track_data.boxes(data)
    for box in boxes:
        box["kind"] = track_data.kind(box["name"])
    boxes += [dict(item, kind="object") for item in track_data.objects(data)]
    boxes += arches
    return {"boxes": boxes, "settings": settings, "colours": colours,
            "modded": (MODS / row_path(track)).exists(),
            "triangles": [[round(v, 1) for p in corners for v in p] for corners, _, _ in mesh],
            "shades": ["#" + track_view.shade(normal, kind).hex() for _, normal, kind in mesh]}


def use_loose_files():
    """The game only looks for loose files when user.xml says so."""
    text = (GAME / "user.xml").read_text("latin-1")
    MODS.mkdir(parents=True, exist_ok=True)
    (MODS / "user.xml").write_text(text.replace('mUseArchive="1"', 'mUseArchive="0"'), "latin-1", newline="")


def save(track, changes):
    done = []
    data = bytearray(current(row_path(track)).read_bytes())
    before = bytes(data)
    moved = []
    for box in changes.get("boxes", []):
        if box.get("kind") == "arch":
            moved.append(box)
        else:
            track_data.write_box(data, box)
    if moved:
        disc_row = (DISC / row_path(track)).read_bytes()
        disc_kdt = (DISC / kdt_path(track)).read_bytes()
        kdt = bytearray(current(kdt_path(track)).read_bytes())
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
            (MODS / kdt_path(track)).parent.mkdir(parents=True, exist_ok=True)
            (MODS / kdt_path(track)).write_bytes(kdt)
            done.append(str(kdt_path(track)))
    if bytes(data) != before:
        (MODS / row_path(track)).parent.mkdir(parents=True, exist_ok=True)
        (MODS / row_path(track)).write_bytes(data)
        done.append(str(row_path(track)))

    relative = Path("Setup/Tracks.xml")
    text = current(relative).read_bytes().decode("latin-1")
    new = write_settings(text, track, changes.get("settings", {}), changes.get("colours", {}))
    if new != text:
        (MODS / relative).parent.mkdir(parents=True, exist_ok=True)
        (MODS / relative).write_bytes(new.encode("latin-1"))
        done.append(str(relative))
    if done:
        use_loose_files()
    return done


def revert(track):
    (MODS / row_path(track)).unlink(missing_ok=True)
    (MODS / kdt_path(track)).unlink(missing_ok=True)
    modded = MODS / "Setup" / "Tracks.xml"
    if modded.exists():
        original = (DISC / "Setup" / "Tracks.xml").read_bytes().decode("latin-1")
        text = modded.read_bytes().decode("latin-1")
        match = block(text, track)
        text = text[:match.start()] + block(original, track).group(0) + text[match.end():]
        if text == original:
            modded.unlink()
        else:
            modded.write_bytes(text.encode("latin-1"))
    if MODS.exists():
        for folder in sorted((p for p in MODS.rglob("*") if p.is_dir()), reverse=True):
            if not any(folder.iterdir()):
                folder.rmdir()
        if [p.name for p in MODS.iterdir()] == ["user.xml"]:
            (MODS / "user.xml").unlink()
            MODS.rmdir()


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

    def track(self, prefix):
        name = self.path[len(prefix):]
        return name if self.path.startswith(prefix) and name in track_names() else None

    def do_GET(self):
        if not self.local():
            return self.reply({"error": "refused"}, status=403)
        if self.path == "/":
            return self.reply(PAGE.read_bytes(), "text/html; charset=utf-8")
        if self.path == "/api/tracks":
            return self.reply(track_names())
        if self.track("/api/track/"):
            return self.reply(load(self.track("/api/track/")))
        return self.reply({"error": "not found"}, status=404)

    def do_POST(self):
        if not self.local() or self.headers.get("Content-Type") != "application/json":
            return self.reply({"error": "refused"}, status=403)
        try:
            changes = json.loads(self.rfile.read(int(self.headers.get("Content-Length", 0))) or b"{}")
            if self.track("/api/track/"):
                return self.reply({"saved": save(self.track("/api/track/"), changes)})
            if self.track("/api/revert/"):
                revert(self.track("/api/revert/"))
                return self.reply({"reverted": True})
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
