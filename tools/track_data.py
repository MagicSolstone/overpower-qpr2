"""The placed boxes in a track's world file (.row): checkpoints, start grid,
respawn spots, trick boxes and the like.

Each is 124 bytes: a 64-byte name, position (3 floats), size (3 floats) and a
3x3 rotation. They are found by their shape, since the rest of the file is not
decoded yet. Format notes: docs\\track-format.md.

    py -3 tools\\track_data.py <Track.row>     lists them
"""
import bisect
import itertools
import math
import re
import struct
import sys
from pathlib import Path

import track_view

SIZE = 124
NAME = re.compile(rb"[A-Za-z][A-Za-z0-9_ .\-]{1,62}\0{1,}")


def read_box(data, at):
    """The record at an offset, or None if the bytes there are not one."""
    raw = data[at:at + 64]
    end = raw.find(b"\0")
    if len(raw) < 64 or end < 2 or raw[end:].strip(b"\0") or not NAME.fullmatch(raw):
        return None
    if at + SIZE > len(data):
        return None
    values = struct.unpack_from("<15f", data, at + 64)
    if not all(abs(v) < 100000 for v in values):
        return None
    rows = [values[6:9], values[9:12], values[12:15]]
    if not all(abs(sum(c * c for c in row) - 1) < 0.02 for row in rows):
        return None
    if min(values[3:6]) < 0:
        return None
    return {"at": at, "name": raw[:end].decode("ascii"), "position": list(values[0:3]),
            "size": list(values[3:6]), "rotation": list(values[6:15])}


def boxes(data):
    found, at = [], 0
    # a name starts a record; records are packed, so jump over each one found
    for match in re.finditer(rb"[A-Za-z]", data):
        if match.start() < at:
            continue
        box = read_box(data, match.start())
        if box:
            found.append(box)
            at = match.start() + SIZE
    return found


def read_object(data, at):
    """A placed object (fence, hut, tree...): 32-byte name ending in .clm,
    position, scale, 3x3 rotation. None if the bytes there are not one."""
    raw = data[at:at + 32]
    end = raw.find(b"\0")
    if len(raw) < 32 or end < 5 or not raw[:end].lower().endswith(b".clm") or raw[end:].strip(b"\0"):
        return None
    if at + 92 > len(data):
        return None
    values = struct.unpack_from("<15f", data, at + 32)
    if not all(abs(v) < 100000 for v in values) or min(values[3:6]) <= 0:
        return None
    if not all(abs(sum(c * c for c in values[i:i + 3]) - 1) < 0.02 for i in (6, 9, 12)):
        return None
    return {"at": at, "name": raw[:end].decode("ascii"), "position": list(values[0:3]),
            "size": list(values[3:6]), "rotation": list(values[6:15])}


def objects(data):
    found = []
    for match in re.finditer(rb"\.[cC][lL][mM]\0", data):
        start = match.start()
        while start > 0 and 32 < data[start - 1] < 127 and match.start() - start < 28:
            start -= 1
        item = read_object(data, start)
        if item:
            found.append(item)
    return found


def materials(data):
    """Texture names of the world mesh, by number (140 bytes each)."""
    names = []
    for i in range(struct.unpack_from("<I", data, 0x10)[0]):
        raw = data[0x38 + 140 * i:0x38 + 140 * i + 64]
        names.append(raw.split(b"\0")[0].decode("ascii", "replace"))
    return names


# A chunk or patch header ends in three texture numbers for further layers (surf,
# wet sand, water), each -1 where there is none. Most parts have none.
LAYERS = re.compile(rb"(?=(?:\xff{4}|.\0{3}){3})", re.S)


def chunks(data):
    """The visible world mesh. Each chunk is a 44-byte header (flags, material,
    second material, -1, triangles, vertices, 0, 0, three layer materials or -1),
    then three 32-bit indices per triangle, then 52 bytes per vertex (position
    first). The sea, its surf and the beach's edge are the layered ones."""
    count = struct.unpack_from("<I", data, 0x10)[0]

    def read(start):
        material = struct.unpack_from("<I", data, start + 4)[0]
        triangles, vertices = struct.unpack_from("<2I", data, start + 16)
        points = start + 44 + 12 * triangles
        stop = points + 52 * vertices
        if not (0 < triangles < 65536 and 0 < vertices < 65536 and stop <= len(data)):
            return None
        indices = struct.unpack_from(f"<{3 * triangles}I", data, start + 44)
        if max(indices) >= vertices:
            return None
        return {"at": start, "material": material, "indices": indices,
                "points": [points + 52 * i for i in range(vertices)], "end": stop}

    marker = b"\0" * 8 + b"\xff" * 12
    found, end, at = [], 0, data.find(marker)
    while at != -1:
        start = at - 24
        at = data.find(marker, at + 1)
        chunk = read(start) if start >= end else None
        if chunk:
            found.append(chunk)
            end = chunk["end"]
    spans = sorted((c["at"], c["end"]) for c in found)
    starts = [a for a, _ in spans]
    end = 0
    for match in re.finditer(rb"(?=\0{8}(?:\xff{4}|.\0{3}){3})", data, re.S):
        start = match.start() - 24
        if start < end or start < 0 or data[start + 12:start + 16] != b"\xff" * 4:
            continue
        head = struct.unpack_from("<11i", data, start)
        if not (0 <= head[1] < count and all(-1 <= v < count for v in (head[2], *head[8:]))):
            continue
        chunk = read(start)
        if not chunk:
            continue
        before = bisect.bisect_right(starts, start) - 1
        if (before >= 0 and start < spans[before][1]) or (before + 1 < len(spans) and chunk["end"] > starts[before + 1]):
            continue
        found.append(chunk)
        end = chunk["end"]
    return sorted(found, key=lambda c: c["at"])


PATCH = 604     # three words, x[16], y[16], z[16], 3 x 16 pairs of UVs, 4 colours


def patches(data):
    """The curved part of the world mesh, much of the ground. A chunk is the
    same 44-byte header with no triangles or vertices and one or two patch
    counts, then 604 bytes per patch: 4x4 Bezier control points. The first four
    UV pairs belong to control points 0, 12, 15 and 3."""
    count = struct.unpack_from("<I", data, 0x10)[0]
    found, end = [], 0
    for match in LAYERS.finditer(data):
        start = match.start() - 32
        if start < end or start < 0 or start + 44 > len(data):
            continue
        head = struct.unpack_from("<11i", data, start)
        if head[3] != -1 or head[4] or head[5] or not 0 <= head[1] < count:
            continue
        if not all(-1 <= v < count for v in (head[2], *head[8:])):
            continue
        number = head[6] + head[7]
        stop = start + 44 + PATCH * number
        if head[6] < 0 or head[7] < 0 or not 0 < number < 4096 or stop > len(data):
            continue
        found += [{"at": start + 44 + PATCH * i, "material": head[1]} for i in range(number)]
        end = stop
    return found


def patch_mesh(data, at, steps=4):
    """A patch as ([(position, uv)], [(a, b, c)]) with steps x steps squares."""
    floats = struct.unpack_from("<48f", data, at + 12)
    corners = [struct.unpack_from("<2f", data, at + 204 + 8 * i) for i in range(4)]
    weights = []
    for n in range(steps + 1):
        t = n / steps
        weights.append(((1 - t) ** 3, 3 * t * (1 - t) ** 2, 3 * t * t * (1 - t), t ** 3))
    verts = []
    for r, rows in enumerate(weights):
        for c, columns in enumerate(weights):
            position = tuple(sum(rows[i] * columns[j] * floats[16 * axis + 4 * i + j]
                                 for i in range(4) for j in range(4)) for axis in range(3))
            s, t = r / steps, c / steps
            uv = tuple((1 - s) * (1 - t) * corners[0][k] + s * (1 - t) * corners[1][k]
                       + s * t * corners[2][k] + (1 - s) * t * corners[3][k] for k in (0, 1))
            verts.append((position, uv))
    tris, row = [], steps + 1
    for r in range(steps):
        for c in range(steps):
            a = r * row + c
            tris += [(a, a + row, a + row + 1), (a, a + row + 1, a + 1)]
    return verts, tris


def point(data, at):
    return struct.unpack_from("<3f", data, at)


def centre(points):
    return [sum(p[a] for p in points) / len(points) for a in range(3)]


def turned(v, cos, sin):
    """A vector turned about the upright axis, the way the editor turns boxes."""
    return (v[0] * cos + v[2] * sin, v[1], v[2] * cos - v[0] * sin)


def arches(row, kdt):
    """The inflatable arches, which are part of the world mesh rather than
    placed objects. For each: the mesh chunks drawn with the inflatable
    material, grouped where they overlap, and the collision triangles lying on
    them. Pass the disc's files: edits are measured from these."""
    names = materials(row)
    groups = []
    for chunk in chunks(row):
        if chunk["material"] >= len(names) or "inflate" not in names[chunk["material"]].lower():
            continue
        points = [point(row, at) for at in chunk["points"]]
        low = [min(p[a] for p in points) - 1 for a in range(3)]
        high = [max(p[a] for p in points) + 1 for a in range(3)]
        group = {"at": list(chunk["points"]), "low": low, "high": high}
        for other in [g for g in groups if all(g["low"][a] <= high[a] and low[a] <= g["high"][a] for a in range(3))]:
            groups.remove(other)
            group["at"] += other["at"]
            group["low"] = [min(group["low"][a], other["low"][a]) for a in range(3)]
            group["high"] = [max(group["high"][a], other["high"][a]) for a in range(3)]
        groups.append(group)

    near = {}               # half-unit cell -> [(vertex, group number)]
    for number, group in enumerate(groups):
        points = [point(row, at) for at in group["at"]]
        group["centre"] = centre(points)
        group["size"] = [max(p[a] for p in points) - min(p[a] for p in points) for a in range(3)]
        group["triangles"] = []
        for p in points:
            near.setdefault(tuple(int(c // 0.5) for c in p), []).append((p, number))

    def owner(p):
        cell = [int(c // 0.5) for c in p]
        for step in itertools.product((-1, 0, 1), repeat=3):
            for q, number in near.get(tuple(cell[a] + step[a] for a in range(3)), ()):
                if sum((p[a] - q[a]) ** 2 for a in range(3)) < 0.01:
                    return number
        return None

    for i in range(struct.unpack_from("<I", kdt)[0]):
        box = struct.unpack_from("<6f", kdt, 4 + 92 * i + 64)
        if not any(all(g["low"][a] <= box[a] and box[a + 3] <= g["high"][a] for a in range(3)) for g in groups):
            continue
        corners = corners_of(kdt, i)
        if corners:
            owners = {owner(p) for p in corners}
            if len(owners) == 1 and None not in owners:
                groups[owners.pop()]["triangles"].append(i)
    return groups


def corners_of(kdt, i):
    f = struct.unpack_from("<16f", kdt, 4 + 92 * i)
    face, e1, e2, e3 = f[0:4], f[4:8], f[8:12], f[12:16]
    found = (track_view.meet(face, e1, e2), track_view.meet(face, e1, e3), track_view.meet(face, e2, e3))
    return None if None in found else found


def arch_state(disc_row, row, arch):
    """Where an arch is in a (maybe edited) file: centre and turn in degrees."""
    # records added or removed ahead of the mesh move all of it by this much
    shift = len(row) - len(disc_row)
    now = [point(row, at + shift) for at in arch["at"]]
    middle = centre(now)
    along = across = 0.0
    for at, p in zip(arch["at"], now):
        old = point(disc_row, at)
        ax, az = old[0] - arch["centre"][0], old[2] - arch["centre"][2]
        bx, bz = p[0] - middle[0], p[2] - middle[2]
        along += ax * bx + az * bz
        across += bx * az - bz * ax
    return middle, math.degrees(math.atan2(across, along))


def move_arch(disc_row, disc_kdt, row, kdt, arch, position, degrees):
    """Put an arch at a position and turn, writing into bytearrays of the world
    and collision files. Always worked out from the disc's copy, so repeated
    saves do not drift. Call refit() on the collision file afterwards."""
    cos, sin = math.cos(math.radians(degrees)), math.sin(math.radians(degrees))
    old = arch["centre"]

    def moved(p):
        v = turned([p[a] - old[a] for a in range(3)], cos, sin)
        return [v[a] + position[a] for a in range(3)]

    shift = len(row) - len(disc_row)
    for at in arch["at"]:
        struct.pack_into("<3f", row, at + shift, *moved(point(disc_row, at)))
        struct.pack_into("<3f", row, at + shift + 12, *turned(point(disc_row, at + 12), cos, sin))
    for i in arch["triangles"]:
        base = 4 + 92 * i
        for plane in range(base, base + 64, 16):
            *normal, d = struct.unpack_from("<4f", disc_kdt, plane)
            new = turned(normal, cos, sin)
            d += sum(normal[a] * old[a] - new[a] * position[a] for a in range(3))
            struct.pack_into("<4f", kdt, plane, *new, d)
        corners = corners_of(disc_kdt, i)
        box = struct.unpack_from("<6f", disc_kdt, base + 64)
        points = [moved(p) for p in corners]
        low = [min(p[a] for p in points) + box[a] - min(p[a] for p in corners) for a in range(3)]
        high = [max(p[a] for p in points) + box[a + 3] - max(p[a] for p in corners) for a in range(3)]
        struct.pack_into("<6f", kdt, base + 64, *low, *high)


def refit(kdt):
    """The collision file ends in a four-way tree of boxes over the triangles.
    Redo every box, so that moved triangles are still found."""
    start = 4 + 92 * struct.unpack_from("<I", kdt)[0]
    count = struct.unpack_from("<I", kdt, start)[0]
    if start + 4 + 48 * count != len(kdt):
        raise ValueError("the collision tree is not laid out as expected")

    def walk(node):
        at = start + 4 + 48 * node
        *children, held, first = struct.unpack_from("<6i", kdt, at)
        if children[0] == -1:
            boxes = [struct.unpack_from("<6f", kdt, 4 + 92 * i + 64) for i in range(first, first + held)]
        else:
            boxes = [walk(child) for child in children]
        box = [min(b[a] for b in boxes) for a in range(3)] + [max(b[a] for b in boxes) for a in range(3, 6)]
        struct.pack_into("<6f", kdt, at + 24, *box)
        return box

    walk(0)


def cover(kdt, points, margin=30.0):
    """Grow the collision tree's outer box sideways until it holds every point
    (the placed objects); True if it grew. The game makes its grid of objects,
    cells of 30 m, from that one box, and an object outside the grid froze the
    first physics step (docs\\bigger-maps.md). The disc's tracks all hold their
    objects; new ground smaller than the old world did not."""
    start = 4 + 92 * struct.unpack_from("<I", kdt)[0]
    box = list(struct.unpack_from("<6f", kdt, start + 4 + 24))
    grown = list(box)
    for point in points:
        for axis in (0, 2):
            if point[axis] < box[axis]:
                grown[axis] = min(grown[axis], point[axis] - margin)
            if point[axis] > box[axis + 3]:
                grown[axis + 3] = max(grown[axis + 3], point[axis] + margin)
    if grown == box:
        return False
    struct.pack_into("<6f", kdt, start + 4 + 24, *grown)
    return True


# kind of table: (bytes per record, header offset of its count, reader)
TABLES = {"box": (SIZE, 0x18, boxes), "object": (128, 0x24, objects)}


def new_object(model):
    """A fresh object record for a model name, with nothing special about it."""
    text = (model + ".clm").encode("ascii")
    if len(text) > 31:
        raise ValueError(f"model name too long: {model}")
    record = bytearray(128)
    record[:len(text)] = text
    struct.pack_into("<15fI", record, 32, 0, 0, 0, 1, 1, 1, 1, 0, 0, 0, 1, 0, 0, 0, 1, 0xFFFFFFFF)
    return record


def restructure(data, added, removed):
    """Add records and take records out, keeping the header counts.
    added: values as for write_box, with "copy" the offset of the record to
    copy, or for a new object "model", the model's name. removed: offsets.
    Offsets refer to data as it is now; apply other edits first, since the
    file's layout changes."""
    for table in ("object", "box"):         # objects lie after the boxes
        size, counter, reader = TABLES[table]
        present = {item["at"] for item in reader(bytes(data))}
        new = [a for a in added if (a.get("kind") == "object") == (table == "object")]
        gone = sorted((at for at in removed if at in present), reverse=True)
        if not new and not gone:
            continue
        copies = []
        for item in new:
            if table == "object" and item.get("model"):
                copies.append(new_object(item["name"][:-4]))
            elif table == "box" and item.get("kind") == "water" and item.get("copy") not in present:
                record = item["name"].encode("ascii").ljust(64, b"\0")
                copies.append(record + struct.pack("<15f", *item["position"], *item["size"], *item["rotation"]))
            elif item.get("copy") in present:
                copies.append(bytearray(data[item["copy"]:item["copy"] + size]))
            else:
                raise ValueError(f"nothing to copy for {item['name']}")
        # an emptied table could not be found again: keep one, far underground
        if table == "object" and gone and len(present) + len(new) == len(gone):
            kept = gone.pop()
            struct.pack_into("<f", data, kept + 36, -5000.0)
        end = max(present) + size
        data[end:end] = b"".join(copies)
        for i, item in enumerate(new):
            write_box(data, dict(item, at=end + i * size))
        for at in gone:
            del data[at:at + size]
        count = struct.unpack_from("<I", data, counter)[0]
        struct.pack_into("<I", data, counter, count + len(new) - len(gone))


def write_box(data, box):
    """Put a box's or object's position, size and rotation back into a
    bytearray of the file. A box's name can change too; an object's cannot."""
    if box.get("kind") == "object":
        old = read_object(data, box["at"])
        if not old or old["name"] != box["name"]:
            raise ValueError(f"no object {box['name']} at {box['at']}")
        if min(box["size"]) <= 0:
            raise ValueError("an object's scale must be above zero")
        struct.pack_into("<15f", data, box["at"] + 32, *box["position"], *box["size"], *box["rotation"])
        return
    old = read_box(data, box["at"])
    if not old:
        raise ValueError(f"no record at {box['at']}: {box['name']}")
    if box["name"] != old["name"]:
        name = box["name"].encode("ascii").ljust(64, b"\0")
        if len(name) != 64 or not NAME.fullmatch(name):
            raise ValueError(f"name not usable: {box['name']!r}")
        data[box["at"]:box["at"] + 64] = name
    struct.pack_into("<15f", data, box["at"] + 64, *box["position"], *box["size"], *box["rotation"])


def kind(name):
    lower = name.lower()
    if lower.startswith("waterbox own"):        # added in the Studio (water.py); the disc's are "waterbox"
        return "water"
    for word, label in (("checkpoint", "checkpoint"), ("startpoint", "start line"), ("start", "grid"),
                        ("respot", "respawn"), ("tbox", "trick box")):
        if lower.startswith(word):
            return label
    return "other"


def driving_line(aid):
    """The computer riders' waypoints from a .aid file, as
    (position, [numbers of the points that follow], widths); see
    docs/track-format.md."""
    if aid[:8] != b"AID 1.02":
        raise ValueError("not a driving line file")
    count, size = struct.unpack_from("<2I", aid, 12)
    if size != 152 or 20 + count * size != len(aid):
        raise ValueError("driving line file of an unknown layout")
    found = []
    for at in range(20, len(aid), size):
        following = [n for n in struct.unpack_from("<4i", aid, at + 96) if 0 <= n < count]
        found.append((struct.unpack_from("<3f", aid, at + 32), following,
                      struct.unpack_from("<3f", aid, at + 68)))
    return found


def make_driving_line(points):
    """A .aid file from points as driving_line() returns them."""
    count = len(points)
    if count < 3:
        raise ValueError("a driving line needs at least three points")
    before = [[] for _ in points]
    for number, (_, following, _) in enumerate(points):
        if not following or len(following) > 4:
            raise ValueError(f"driving line point {number} must lead to one to four others")
        for other in following:
            if not 0 <= other < count or other == number:
                raise ValueError(f"driving line point {number} leads nowhere usable")
            before[other].append(number)
    out = bytearray(b"AID 1.02" + struct.pack("<3I", 0, count, 152))
    for number, (position, following, widths) in enumerate(points):
        if not before[number] or len(before[number]) > 4:
            raise ValueError(f"one to four points must lead to driving line point {number}")
        towards = [b - a for a, b in zip(position, points[following[0]][0])]
        length = math.sqrt(sum(v * v for v in towards)) or 1.0
        record = bytearray(152)
        struct.pack_into("<3f3f", record, 32, *position, *(v / length for v in towards))
        struct.pack_into("<f", record, 60, 1.0)
        struct.pack_into("<3f", record, 68, *widths)
        for at, links in ((80, before[number]), (96, following)):
            struct.pack_into("<4i", record, at, *(links + [-1] * (4 - len(links))))
        struct.pack_into("<i", record, 116, 1)
        out += record
    return bytes(out)


if __name__ == "__main__":
    if len(sys.argv) != 2:
        sys.exit(__doc__)
    for box in boxes(Path(sys.argv[1]).read_bytes()):
        print(f"{box['at']:#08x}  {box['name']:<28} at " + " ".join(f"{v:8.1f}" for v in box["position"])
              + "  size " + " ".join(f"{v:6.1f}" for v in box["size"]))
