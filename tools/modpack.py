"""Mod packs: one .qpr2mod file that carries a custom track to another PC.

A pack is a zip with a small manifest next to the track folder's own files:

    mod.json      {"format": 1, "kind": "track", "name", "author", "description"}
    track.json    the track's name, mode and base track (as the editor writes it)
    files/        the game files the track changes (see docs/track-format.md)
    terrain.json  the new ground, when the track has any

Installing unpacks it into the tracks folder the game reads (mods/tracks/<name>),
after checking that nothing in it can land outside that folder. Nothing here
touches the game's own files, and a pack holds only what the track changes, not
the game's data.

    py -3 tools/modpack.py list  [--tracks DIR]
    py -3 tools/modpack.py pack  FOLDER OUT.qpr2mod [--author NAME] [--about TEXT]
    py -3 tools/modpack.py install PACK.qpr2mod [--tracks DIR] [--replace]
    py -3 tools/modpack.py remove NAME [--tracks DIR]
"""
import argparse
import json
import os
import re
import shutil
import sys
import zipfile

FORMAT = 1
EXTENSION = ".qpr2mod"
MOST_BYTES = 768 * 1024 * 1024          # unpacked
MOST_FILES = 20000
MOST_NAME = 64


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


def read_manifest(pack):
    """The pack's manifest as a dict, after checking the whole file."""
    try:
        z = zipfile.ZipFile(pack)
    except (OSError, zipfile.BadZipFile) as e:
        raise PackError("This is not a mod pack (%s)." % e)
    with z:
        names = z.namelist()
        if len(names) > MOST_FILES:
            raise PackError("The pack holds too many files (%d)." % len(names))
        total = 0
        for info in z.infolist():
            if not _safe(info.filename):
                raise PackError("The pack has a file that would leave its folder: " + info.filename)
            if (info.external_attr >> 16) & 0o170000 == 0o120000:
                raise PackError("The pack contains a link, which is not allowed: " + info.filename)
            total += info.file_size
        if total > MOST_BYTES:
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
        if manifest.get("kind") != "track":
            raise PackError("Only track packs are supported so far.")
        if "track.json" not in names or not any(n.startswith("files/") for n in names):
            raise PackError("The pack is missing track.json or files/.")
        if not clean_name(manifest.get("name", "")):
            raise PackError("The pack has no usable name.")
    return manifest


def install(pack, tracks, replace=False):
    """Unpacks a pack into `tracks`; returns the folder name it went to."""
    manifest = read_manifest(pack)
    name = clean_name(manifest["name"])
    target = os.path.join(tracks, name)
    if os.path.exists(target):
        if not replace:
            raise PackError("A track called \"%s\" is already installed." % name)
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
        os.rename(staging, target)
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
    shutil.rmtree(target)


def default_tracks():
    here = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
    return os.path.join(here, "mods", "tracks")


def main(argv):
    ap = argparse.ArgumentParser(description="Share custom tracks as one file.")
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
    args = ap.parse_args(argv)
    try:
        if args.cmd == "list":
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
