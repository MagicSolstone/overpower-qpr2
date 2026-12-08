"""Reads an original Xbox disc image (XDVDFS), whole or game partition only.

    py -3 tools\\xiso.py game.iso            list the files
    py -3 tools\\xiso.py game.iso folder     unpack them there
"""
import os
import struct
import sys

SECTOR = 2048
MAGIC = b"MICROSOFT*XBOX*MEDIA"
# Where the game partition starts: a trimmed image, then the full-disc layouts.
PARTITIONS = (0, 0x18300000, 0x0FD90000, 0x02080000)


class Disc:
    def __init__(self, path):
        self.file = open(path, "rb")
        for self.start in PARTITIONS:
            head = self.read(32 * SECTOR, 28)
            if head[:20] == MAGIC:
                self.root = struct.unpack_from("<II", head, 20)
                return
        raise ValueError("not an original Xbox disc image: %s" % path)

    def read(self, at, bytes_):
        self.file.seek(self.start + at)
        return self.file.read(bytes_)

    def files(self, table=None, folder=""):
        """(path, sector, size) of every file; folders end in '/', size 0."""
        sector, size = table or self.root
        data = self.read(sector * SECTOR, size)
        waiting, seen = [0], set()
        while waiting and size:
            at = waiting.pop()
            if at in seen or at + 14 > len(data):
                continue
            seen.add(at)
            left, right, start, length, attributes, letters = struct.unpack_from(
                "<HHIIBB", data, at)
            if left == 0xFFFF:                  # padding to the next sector
                continue
            waiting += [4 * side for side in (left, right) if side]
            name = data[at + 14:at + 14 + letters].decode("latin-1")
            if name in ("", ".", "..") or any(c in name for c in "/\\:\0"):
                raise ValueError("unsafe file name on the disc: %r" % name)
            if attributes & 0x10:
                yield folder + name + "/", start, 0
                if length:
                    yield from self.files((start, length), folder + name + "/")
            else:
                yield folder + name, start, length

    def contents(self, name):
        """One file's bytes, by its path on the disc (any letter case)."""
        for path, sector, size in self.files():
            if path.lower() == name.lower():
                return self.read(sector * SECTOR, size)
        return None

    def unpack(self, into, progress=None):
        entries = list(self.files())
        total, done = sum(size for _, _, size in entries) or 1, 0
        for path, sector, size in entries:
            target = os.path.join(into, *path.rstrip("/").split("/"))
            if path.endswith("/"):
                os.makedirs(target, exist_ok=True)
                continue
            os.makedirs(os.path.dirname(target), exist_ok=True)
            self.file.seek(self.start + sector * SECTOR)
            with open(target, "wb") as out:
                left = size
                while left:
                    part = self.file.read(min(left, 1 << 22))
                    if not part:
                        raise ValueError("the disc image is cut short at " + path)
                    out.write(part)
                    left -= len(part)
            done += size
            if progress:
                progress(done, total)
        return len(entries)


if __name__ == "__main__":
    if len(sys.argv) not in (2, 3):
        sys.exit(__doc__)
    disc = Disc(sys.argv[1])
    if len(sys.argv) == 3:
        print("%d entries unpacked" % disc.unpack(sys.argv[2]))
    else:
        for entry, _, length in disc.files():
            print("%12d  %s" % (length, entry))
