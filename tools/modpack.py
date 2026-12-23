"""Mod packs: one .qpr2mod file that carries a custom track to another PC, or
one .qpr2setup file that carries everything you made and your game save.

A pack is a zip with a small manifest next to the track folder's own files:

    mod.json      {"format": 1, "kind": "track", "name", "author", "description"}
    track.json    the track's name, mode and base track (as the editor writes it)
    files/        the game files the track changes (see docs/track-format.md)
    terrain.json  the new ground, when the track has any
    models/       your own shapes placed on it (mods/models/<name>), so the
                  Studio on the other PC knows them too

Installing unpacks it into the tracks folder the game reads (mods/tracks/<name>),
after checking that nothing in it can land outside that folder. Nothing here
touches the game's own files, and a pack holds only what the track changes, not
the game's data.

A .qpr2setup holds the whole mods folder (SETUP below): mod.json with kind
"everything", then the folders and files under their own names, and the game
save under save/ (SAVES below, from the runtime's hdd folder). Importing it
replaces what is there, after moving that to mods-backups/<date> beside mods.
A file without a save or without custom map records leaves yours in place.
Some of it is the game's own data with your changes in it (sound banks, setup
files), so it is for your own machines, not for giving away.

    py -3 tools/modpack.py list  [--tracks DIR]
    py -3 tools/modpack.py pack  FOLDER OUT.qpr2mod [--author NAME] [--about TEXT]
    py -3 tools/modpack.py install PACK.qpr2mod [--tracks DIR] [--replace]
    py -3 tools/modpack.py remove NAME [--tracks DIR]
    py -3 tools/modpack.py export OUT.qpr2setup [--mods DIR] [--saves DIR]
    py -3 tools/modpack.py import PACK.qpr2setup [--mods DIR] [--saves DIR]
"""
import argparse
import json
import os
import re
import shutil
import sys
import time
import zipfile

FORMAT = 1
EXTENSION = ".qpr2mod"
MOST_BYTES = 768 * 1024 * 1024          # unpacked
MOST_FILES = 20000
MOST_NAME = 64
SETUP_EXTENSION = ".qpr2setup"
# What the Studio and the game write in the mods folder. Anything else there is left alone.
SETUP = ("files", "tracks", "library", "prefabs", "models", "rider_icons", "textures",
         "records", "vehicle_cards.json", "vehicle_riders.json", "rider_looks.json", "vehicle_tires.json",
         "vehicle_parts.json", "vehicle_engines.json", "part_models", "my_parts.json", "sounds.json")
# Exports made before records were carried lack them; yours then stay where they are.
KEPT_IF_ABSENT = ("records",)
# The player's part of the runtime's hdd folder: saves and title data. The partition
# images and caches beside them are made again by the game.
SAVES = ("UDATA", "TDATA")
SETUP_MOST_BYTES = 8 * 1024 ** 3        # many maps and songs
SETUP_MOST_FILES = 200000
UNFINISHED = (".installing", ".unpacking", "__pycache__")


class PackError(Exception):
    """Something a person can fix; the message says what."""


def clean_name(text):
    """A folder name: letters, digits, spaces, dots, dashes and underscores."""
    name = re.sub(r"[^A-Za-z0-9 ._-]", "", text or "").strip(" .")[:MOST_NAME]
    return name


def _safe(member):
    """True when a zip entry stays inside the folder it is unpacked into."""
    path = member.replace("\\", "/")
    if path.startswith("/") or re.match(r"^[A-Za-z]:", path):
        return False
    return ".." not in path.split("/")


def _open_checked(pack, most_files, most_bytes):
    """The pack as an open zip and its manifest, after checking every entry."""
    try:
        z = zipfile.ZipFile(pack)
    except (OSError, zipfile.BadZipFile) as e:
        raise PackError("This is not a mod pack (%s)." % e)
    try:
        names = z.namelist()
        if len(names) > most_files:
            raise PackError("The pack holds too many files (%d)." % len(names))
        total = 0
        for info in z.infolist():
            if not _safe(info.filename):
                raise PackError("The pack has a file that would leave its folder: " + info.filename)
            if (info.external_attr >> 16) & 0o170000 == 0o120000:
                raise PackError("The pack contains a link, which is not allowed: " + info.filename)
            total += info.file_size
        if total > most_bytes:
            raise PackError("The pack is too big when unpacked (%d MB)." % (total >> 20))
        if "mod.json" not in names:
            raise PackError("The pack has no mod.json.")
        try:
            manifest = json.loads(z.read("mod.json").decode("utf-8"))
        except (ValueError, UnicodeDecodeError):
            raise PackError("The pack's mod.json cannot be read.")
        if not isinstance(manifest, dict) or manifest.get("format") != FORMAT:
            raise PackError("The pack is a newer or unknown kind (format %r); update the game."
                            % (manifest.get("format") if isinstance(manifest, dict) else None))
    except BaseException:
        z.close()
        raise
    return z, manifest


def read_manifest(pack):
    """A track pack's manifest as a dict, after checking the whole file."""
    z, manifest = _open_checked(pack, MOST_FILES, MOST_BYTES)
    with z:
        names = z.namelist()
        if manifest.get("kind") == "everything":
            raise PackError("This file holds everything, not one track: use Import all.")
        if manifest.get("kind") != "track":
            raise PackError("This is not a track pack.")
        if "track.json" not in names or not any(n.startswith("files/") for n in names):
            raise PackError("The pack is missing track.json or files/.")
        if not clean_name(manifest.get("name", "")):
            raise PackError("The pack has no usable name.")
    return manifest


def _move(old, new):
    """os.rename, waiting out Windows: a virus scanner holds what was just written."""
    for wait in range(20):
        try:
            return os.rename(old, new)
        except PermissionError:
            if wait == 19:
                raise
            time.sleep(0.1)


def _keep(tracks, folder, why):
    """A version to go back to (backups.py), before a track is taken away."""
    import backups
    try:
        backups.beside(tracks).keep(folder, why)
    except (OSError, ValueError) as e:
        raise PackError("Nothing was changed: \"%s\" could not be backed up first (%s)." % (folder, e)) from e


def _own_models(folder):
    """(path on disk, name in the pack) of your own shapes that are on the track:
    those whose model the track's files carry. A track folder is mods/tracks/<name>
    and the shapes are in mods/models/<shape>."""
    placed = {f.lower() for base, _, files in os.walk(os.path.join(folder, "files"))
              if os.path.basename(base).lower() == "models" for f in files}
    shapes = os.path.join(os.path.dirname(os.path.dirname(folder)), "models")
    for label in sorted(os.listdir(shapes)) if os.path.isdir(shapes) else []:
        where = os.path.join(shapes, label)
        try:
            with open(os.path.join(where, "model.json"), encoding="utf-8") as f:
                stem = json.load(f)["file"]
        except (OSError, ValueError, KeyError, TypeError):
            continue
        if (stem + ".rom").lower() in placed:
            for file in sorted(os.listdir(where)):
                if os.path.isfile(os.path.join(where, file)):
                    yield os.path.join(where, file), "models/%s/%s" % (label, file)


def install(pack, tracks, replace=False):
    """Unpacks a pack into `tracks`; returns the folder name it went to."""
    manifest = read_manifest(pack)
    name = clean_name(manifest["name"])
    target = os.path.join(tracks, name)
    if os.path.exists(target):
        if not replace:
            raise PackError("A track called \"%s\" is already installed." % name)
        _keep(tracks, name, "Before a track pack replaced it")
        shutil.rmtree(target)
    os.makedirs(tracks, exist_ok=True)
    staging = target + ".installing"
    shutil.rmtree(staging, ignore_errors=True)
    try:
        with zipfile.ZipFile(pack) as z:
            for info in z.infolist():
                if info.filename == "mod.json" or info.filename.endswith("/"):
                    continue
                out = os.path.normpath(os.path.join(staging, *info.filename.split("/")))
                if not out.startswith(os.path.normpath(staging) + os.sep):
                    raise PackError("Unsafe path in the pack: " + info.filename)
                os.makedirs(os.path.dirname(out), exist_ok=True)
                with z.open(info) as src, open(out, "wb") as dst:
                    shutil.copyfileobj(src, dst)
        # the track's own name inside track.json must match its folder
        path = os.path.join(staging, "track.json")
        with open(path, encoding="utf-8") as f:
            track = json.load(f)
        track["name"] = name
        track["author"] = manifest.get("author", "")
        track["about"] = manifest.get("description", "")
        with open(path, "w", encoding="utf-8") as f:
            json.dump(track, f, indent=1)
        # the shapes go beside your others; one you already have by that name stays
        carried = os.path.join(staging, "models")
        if os.path.isdir(carried):
            shapes = os.path.join(os.path.dirname(os.path.abspath(tracks)), "models")
            os.makedirs(shapes, exist_ok=True)
            for label in os.listdir(carried):
                if not os.path.exists(os.path.join(shapes, label)):
                    _move(os.path.join(carried, label), os.path.join(shapes, label))
            shutil.rmtree(carried)
        _move(staging, target)
    except Exception:
        shutil.rmtree(staging, ignore_errors=True)
        raise
    return name


def pack(folder, out, author="", about=""):
    """Writes a pack from a custom track's folder."""
    folder = os.path.abspath(folder)
    try:
        with open(os.path.join(folder, "track.json"), encoding="utf-8") as f:
            track = json.load(f)
    except (OSError, ValueError):
        raise PackError("%s is not a custom track folder (no readable track.json)." % folder)
    if not os.path.isdir(os.path.join(folder, "files")):
        raise PackError("The track has no files folder.")
    name = clean_name(track.get("name") or os.path.basename(folder))
    manifest = {"format": FORMAT, "kind": "track", "name": name,
                "author": author or track.get("author", ""),
                "description": about or track.get("about", "")}
    if not out.lower().endswith(EXTENSION):
        out += EXTENSION
    with zipfile.ZipFile(out, "w", zipfile.ZIP_DEFLATED) as z:
        z.writestr("mod.json", json.dumps(manifest, indent=1))
        for base, dirs, files in os.walk(folder):
            dirs[:] = [d for d in dirs if not d.endswith(".installing")]
            for file in sorted(files):
                full = os.path.join(base, file)
                z.write(full, os.path.relpath(full, folder).replace(os.sep, "/"))
        for full, inside in _own_models(folder):
            z.write(full, inside)
    read_manifest(out)                  # what was written must install
    return out


def listing(tracks):
    """The installed tracks: dicts with name, mode, base, author, megabytes."""
    found = []
    if not os.path.isdir(tracks):
        return found
    for entry in sorted(os.listdir(tracks), key=str.lower):
        path = os.path.join(tracks, entry)
        try:
            with open(os.path.join(path, "track.json"), encoding="utf-8") as f:
                track = json.load(f)
        except (OSError, ValueError):
            continue
        size = sum(os.path.getsize(os.path.join(b, f)) for b, _, fs in os.walk(path) for f in fs)
        found.append({"folder": entry, "name": track.get("name", entry),
                      "mode": track.get("mode", "race"), "base": track.get("base", ""),
                      "author": track.get("author", ""), "megabytes": round(size / 1048576, 1)})
    return found


def remove(tracks, folder):
    """Deletes one installed track; the name must be a folder directly inside."""
    if folder != os.path.basename(folder) or folder in ("", ".", ".."):
        raise PackError("Not a track name.")
    target = os.path.join(tracks, folder)
    if not os.path.isfile(os.path.join(target, "track.json")):
        raise PackError("No such track: " + folder)
    _keep(tracks, folder, "Before deleting")
    shutil.rmtree(target)


def _setup_files(mods):
    """(path on disk, name in the pack) of everything an export carries."""
    for top in SETUP:
        path = os.path.join(mods, top)
        if os.path.isfile(path):
            yield path, top
        for base, dirs, files in os.walk(path):
            dirs[:] = sorted(d for d in dirs if not d.endswith(UNFINISHED))
            for file in sorted(files):
                full = os.path.join(base, file)
                yield full, os.path.relpath(full, mods).replace(os.sep, "/")


def _save_files(saves):
    """(path on disk, name in the pack) of the game save."""
    for top in SAVES:
        for base, dirs, files in os.walk(os.path.join(saves, top)):
            dirs.sort()
            for file in sorted(files):
                full = os.path.join(base, file)
                yield full, "save/" + os.path.relpath(full, saves).replace(os.sep, "/")


def export_setup(mods, out, saves=None):
    """Writes the mods folder and the game save to one file; returns (path, files)."""
    found = list(_setup_files(mods))
    if saves:
        found += _save_files(saves)
    if not found:
        raise PackError("There is nothing to export yet: no changes and no game save.")
    if len(found) >= SETUP_MOST_FILES or sum(os.path.getsize(f) for f, _ in found) > SETUP_MOST_BYTES:
        raise PackError("There is too much to put in one file (over 8 GB or %d files)." % SETUP_MOST_FILES)
    if not out.lower().endswith(SETUP_EXTENSION):
        out += SETUP_EXTENSION
    part = out + ".part"                # an earlier export stays until this one is whole
    try:
        with zipfile.ZipFile(part, "w", zipfile.ZIP_DEFLATED, compresslevel=3) as z:
            z.writestr("mod.json", json.dumps({"format": FORMAT, "kind": "everything"}, indent=1))
            for full, name in found:
                z.write(full, name)
        os.replace(part, out)
    finally:
        if os.path.exists(part):
            os.remove(part)
    return out, len(found)


def import_setup(pack, mods, saves=None):
    """Puts an export's contents in the mods folder, and its game save in `saves`,
    in place of what is there, which is moved aside; returns the folder it was
    moved to, or None."""
    mods = os.path.abspath(mods)
    z, manifest = _open_checked(pack, SETUP_MOST_FILES, SETUP_MOST_BYTES)
    staging = mods + ".importing"
    with z:
        if manifest.get("kind") != "everything":
            raise PackError("This file holds one track: use Install.")
        entries = [i for i in z.infolist() if i.filename != "mod.json" and not i.filename.endswith("/")]
        tops, saved = set(), set()      # what the file carries
        for info in entries:
            parts = info.filename.replace("\\", "/").split("/")
            if parts[0] in SETUP:
                tops.add(parts[0])
            elif parts[0] == "save" and len(parts) > 2 and parts[1] in SAVES:
                saved.add(parts[1])
            else:
                raise PackError("The file holds something that does not belong in mods: " + info.filename)
        os.makedirs(mods, exist_ok=True)
        need = sum(i.file_size for i in entries)
        if shutil.disk_usage(mods).free < need + (64 << 20):
            raise PackError("Not enough free disk space: the import needs %d MB." % (need >> 20))
        shutil.rmtree(staging, ignore_errors=True)
        try:
            for info in entries:
                out = os.path.normpath(os.path.join(staging, *info.filename.split("/")))
                if not out.startswith(staging + os.sep):
                    raise PackError("Unsafe path in the file: " + info.filename)
                os.makedirs(os.path.dirname(out), exist_ok=True)
                with z.open(info) as src, open(out, "wb") as dst:
                    shutil.copyfileobj(src, dst)
        except BaseException:
            shutil.rmtree(staging, ignore_errors=True)
            raise
    backup = os.path.join(os.path.dirname(mods), "mods-backups", time.strftime("%Y-%m-%d_%H%M%S"))
    while os.path.exists(backup):
        backup += "x"
    moved = []                          # (where it went, where it was)
    swaps = [(mods, staging, top) for top in SETUP if top in tops or top not in KEPT_IF_ABSENT]
    if saves:
        swaps += [(os.path.abspath(saves), os.path.join(staging, "save"), top)
                  for top in SAVES if top in saved]
    try:
        for here, new, top in swaps:
            kept = backup if here == mods else os.path.join(backup, "save")
            for old, target in ((os.path.join(here, top), kept), (os.path.join(new, top), here)):
                if os.path.exists(old):
                    os.makedirs(target, exist_ok=True)
                    os.rename(old, os.path.join(target, top))
                    moved.append((os.path.join(target, top), old))
    except OSError as e:                # a file held open: put everything back
        for now, was in reversed(moved):
            _move(now, was)
        raise PackError("Nothing was changed: a file is in use. Close the game and the editor. (%s)" % e)
    finally:
        shutil.rmtree(staging, ignore_errors=True)
    return backup if os.path.isdir(backup) else None


def default_tracks():
    here = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
    return os.path.join(here, "mods", "tracks")


def default_saves():
    """Where a Windows source install keeps the save: the game runs from recomp."""
    return os.path.join(os.path.dirname(os.path.dirname(default_tracks())), "recomp", "hdd")


def main(argv):
    ap = argparse.ArgumentParser(description="Share custom tracks, or everything, as one file.")
    sub = ap.add_subparsers(dest="cmd", required=True)
    for name in ("list", "pack", "install", "remove"):
        p = sub.add_parser(name)
        p.add_argument("--tracks", default=default_tracks())
        if name == "pack":
            p.add_argument("folder")
            p.add_argument("out")
            p.add_argument("--author", default="")
            p.add_argument("--about", default="")
        elif name == "install":
            p.add_argument("pack")
            p.add_argument("--replace", action="store_true")
        elif name == "remove":
            p.add_argument("name")
    for name in ("export", "import"):
        p = sub.add_parser(name)
        p.add_argument("--mods", default=os.path.dirname(default_tracks()))
        p.add_argument("--saves", default=default_saves())
        p.add_argument("pack")
    args = ap.parse_args(argv)
    try:
        if args.cmd == "export":
            print("wrote %s (%d files)" % export_setup(args.mods, args.pack, args.saves))
        elif args.cmd == "import":
            print("imported; what was there is in", import_setup(args.pack, args.mods, args.saves))
        elif args.cmd == "list":
            for t in listing(args.tracks):
                print("%-30s %-10s %6.1f MB  %s" % (t["name"], t["mode"], t["megabytes"], t["author"]))
        elif args.cmd == "pack":
            print("wrote", pack(args.folder, args.out, args.author, args.about))
        elif args.cmd == "install":
            print("installed", install(args.pack, args.tracks, args.replace))
        else:
            remove(args.tracks, args.name)
            print("removed", args.name)
    except PackError as e:
        print("Error:", e, file=sys.stderr)
        return 1
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
