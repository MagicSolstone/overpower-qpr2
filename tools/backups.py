"""Earlier versions of your own maps.

A map is a folder (track.json and files\\). Each version is a small list of its
files in map-backups\\<map>\\versions, their contents cut into pieces that are kept
once however many versions hold them (map-backups\\<map>\\pieces): saving a stroke
on an 8 km map adds the piece it is in, not the map again.

The folder is beside mods, so exports do not carry it and an import does not
replace it. Python 3 standard library only.
"""
import hashlib
import json
import os
import re
import shutil
import threading
import time
import zlib
from pathlib import Path

PIECE = 256 << 10
NEWEST = 30             # kept whatever their age; then one a day, then one a week
DAYS, WEEKS = 30, 26
STAMP = re.compile(r"\d{8}-\d{6}-\d{3}")
LOCK = threading.RLock()        # the Studio's server answers several requests at once


class Backups:
    def __init__(self, home, tracks):
        self.home, self.tracks = Path(home), Path(tracks)

    # ---- where things are

    def _place(self, folder):
        if folder != os.path.basename(folder) or folder in ("", ".", ".."):
            raise ValueError("not a map's name")
        return self.home / folder

    def _versions(self, folder):
        where = self._place(folder) / "versions"
        return sorted(p for p in where.glob("*.json") if STAMP.fullmatch(p.stem)) if where.is_dir() else []

    def _read(self, folder, version):
        if not STAMP.fullmatch(str(version)):
            raise ValueError("no such version")
        try:
            return json.loads((self._place(folder) / "versions" / (version + ".json")).read_text("utf-8"))
        except (OSError, ValueError):
            raise ValueError("no such version") from None

    @staticmethod
    def _put(path, data):
        """All of a file or none of it."""
        path.parent.mkdir(parents=True, exist_ok=True)
        part = path.with_name(path.name + ".part")
        with open(part, "wb") as f:
            f.write(data)
            f.flush()
            os.fsync(f.fileno())
        os.replace(part, path)

    def _piece(self, folder, name):
        return self._place(folder) / "pieces" / name[:2] / name

    # ---- keeping

    def keep(self, folder, why, name=None, spare=None):
        """Keeps the map as it is now, unless the newest version is the same.
        Returns the version that holds it, or None for a map that is not there.
        spare: a version not to be thinned out by this."""
        with LOCK:
            source = self.tracks / os.path.basename(folder)
            self._place(folder)
            if not (source / "track.json").is_file():
                return None
            newest = self._versions(folder)
            last = self._read(folder, newest[-1].stem) if newest else {"files": {}}
            files = {}
            for path in sorted(p for p in source.rglob("*") if p.is_file()):
                key = path.relative_to(source).as_posix()
                about = path.stat()
                before = last["files"].get(key)
                if before and before["size"] == about.st_size and before["time"] == about.st_mtime_ns:
                    files[key] = before             # not written to since
                    continue
                pieces, size = [], 0
                with open(path, "rb") as f:
                    while data := f.read(PIECE):
                        digest = hashlib.sha256(data).hexdigest()
                        kept = self._piece(folder, digest)
                        if not kept.exists():
                            self._put(kept, zlib.compress(data, 1))
                        pieces.append(digest)
                        size += len(data)
                files[key] = {"size": size, "time": about.st_mtime_ns, "pieces": pieces}
            if newest and self._same(files, last["files"]):
                if name:
                    self.rename(folder, newest[-1].stem, name)
                return newest[-1].stem
            now = time.time()
            while True:                             # two in one millisecond, or the clock set back
                stamp = time.strftime("%Y%m%d-%H%M%S", time.localtime(now)) + "-%03d" % (now * 1000 % 1000)
                if not newest or stamp > newest[-1].stem:
                    break
                late = time.mktime(time.strptime(newest[-1].stem[:15], "%Y%m%d-%H%M%S")) + int(newest[-1].stem[16:]) / 1000
                now = max(now, late) + 0.002
            title = json.loads((source / "track.json").read_text("utf-8")).get("name", folder)
            version = {"map": title, "why": why, "when": int(time.time()), "files": files}
            if name:
                version["name"] = name
            self._put(self._place(folder) / "versions" / (stamp + ".json"), json.dumps(version).encode())
            self._thin(folder, spare)
            return stamp

    @staticmethod
    def _same(a, b):
        return a.keys() == b.keys() and all(a[k]["pieces"] == b[k]["pieces"] for k in a)

    def _thin(self, folder, spare):
        """Drops old versions that were not named, and the pieces nothing holds any more."""
        found = self._versions(folder)
        if len(found) <= NEWEST:
            return
        stay, days, weeks = set(found[-NEWEST:]), set(), set()
        for path in reversed(found[:-NEWEST]):      # the last of each day, then of each week
            when = time.strptime(path.stem[:8], "%Y%m%d")
            day, week = path.stem[:8], time.strftime("%G-%V", when)
            if path.stem == spare or "name" in json.loads(path.read_text("utf-8")):
                stay.add(path)
            elif day not in days and len(days) < DAYS:
                days.add(day)
                stay.add(path)
            elif day not in days and week not in weeks and len(weeks) < WEEKS:
                weeks.add(week)
                stay.add(path)
        gone = [p for p in found if p not in stay]
        if not gone:
            return
        for path in gone:
            path.unlink()
        used = {piece for path in stay for f in json.loads(path.read_text("utf-8"))["files"].values() for piece in f["pieces"]}
        for piece in (self._place(folder) / "pieces").glob("*/*"):
            if piece.name not in used:
                piece.unlink()

    # ---- looking

    def listing(self, folder):
        """The versions, newest first, with what each changed."""
        with LOCK:
            out, before = [], None
            for path in self._versions(folder):
                try:
                    v = json.loads(path.read_text("utf-8"))
                except ValueError:
                    continue
                out.append({"id": path.stem, "when": v["when"], "why": v["why"], "name": v.get("name", ""), "map": v["map"],
                            "bytes": sum(f["size"] for f in v["files"].values()),
                            "changed": _changed(before, v["files"]) if before is not None else []})
                before = v["files"]
            return out[::-1]

    def deleted(self):
        """Maps that are gone but have versions."""
        with LOCK:
            out = []
            for place in sorted(self.home.iterdir()) if self.home.is_dir() else []:
                if (self.tracks / place.name / "track.json").is_file():
                    continue
                found = self._versions(place.name)
                if found:
                    v = self._read(place.name, found[-1].stem)
                    out.append({"folder": place.name, "id": found[-1].stem, "map": v["map"], "when": v["when"]})
            return sorted(out, key=lambda d: -d["when"])

    def rename(self, folder, version, name):
        """A version with a name stays until the name is taken off."""
        with LOCK:
            v = self._read(folder, version)
            name = " ".join(str(name or "").split())[:60]
            v.pop("name", None)
            if name:
                v["name"] = name
            self._put(self._place(folder) / "versions" / (version + ".json"), json.dumps(v).encode())

    # ---- going back

    def restore(self, folder, version):
        """Puts the map back as it was. What is there now is kept first, and stays
        in place until the old version has been written whole and checked."""
        with LOCK:
            wanted = self._read(folder, version)
            target = self.tracks / folder
            if target.exists():
                self.keep(folder, "Before going back to an earlier version", spare=version)
            made, aside = self.home / (".restoring-" + folder), self.home / (".replaced-" + folder)
            for left in (made, aside):
                if left.exists():
                    shutil.rmtree(left)
            made.mkdir(parents=True)
            self.tracks.mkdir(parents=True, exist_ok=True)      # deleting the last map takes it away
            try:
                for key, about in wanted["files"].items():
                    parts = key.split("/")
                    if any(p in ("", ".", "..") or ":" in p or "\\" in p for p in parts):
                        raise ValueError("this version holds a file name that cannot be used")
                    path = made.joinpath(*parts)
                    path.parent.mkdir(parents=True, exist_ok=True)
                    with open(path, "wb") as f:
                        for digest in about["pieces"]:
                            data = zlib.decompress(self._piece(folder, digest).read_bytes())
                            if hashlib.sha256(data).hexdigest() != digest:
                                raise ValueError("this version is damaged; your map was left as it is")
                            f.write(data)
                if target.exists():
                    os.rename(target, aside)
                try:
                    os.rename(made, target)
                except OSError:
                    if aside.exists():
                        os.rename(aside, target)
                    raise
            except zlib.error:
                shutil.rmtree(made, ignore_errors=True)
                raise ValueError("this version is damaged; your map was left as it is") from None
            except BaseException:
                shutil.rmtree(made, ignore_errors=True)
                raise
            shutil.rmtree(aside, ignore_errors=True)
            self.keep(folder, "Went back to an earlier version")

    def taken(self, folder):
        """Whether a deleted map's versions hold this folder name: a new map takes another."""
        return bool(self._versions(folder))


KINDS = (("track.json", "details"), ("ground.tiles", "ground"), ("ground.shadow", "shadows"), ("ground.roads", "trails"),
         ("water.txt", "water"), ("boost.txt", "boost pads"), (".kdt", "solid ground"), (".aid", "driving line"), (".row", "objects and gates"), ("tracks.xml", "settings"))


def beside(tracks):
    """The versions of the maps in this tracks folder (mods\\tracks)."""
    tracks = Path(tracks)
    return Backups(tracks.parent.parent / "map-backups", tracks)


def _changed(old, new):
    found = []
    for key in sorted(old.keys() | new.keys()):
        if old.get(key, {}).get("pieces") != new.get(key, {}).get("pieces"):
            word = next((what for end, what in KINDS if key.lower().endswith(end)), "pictures and models")
            if word not in found:
                found.append(word)
    return found
