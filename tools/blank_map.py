"""A blank race map: flat ground of your own, a start, checkpoints and a driving
line on an oval loop, and nothing of the track it takes its textures from.

Only layout is worked out here; track_editor.blank_track writes the files.
Lengths are metres, y is up.
"""
import math

import terrain
import track_data

HEIGHT = 20.0               # of the flat ground
SPACING = 16.0              # between driving line points, as on the disc
ROOM = 10.0                 # to each side of the driving line
OUTSIDE = 40.0              # how far beyond the loop the respawn walls stand
# grass, the track round the loop (a darker texture, made to drive as dirt),
# then two to paint with
TEXTURES = [{"game": "Forest/FO_grass1"}, {"game": "Dunes/DU_newRock_plain", "surface": "Dirt"},
            {"game": "Dunes/DU_sand_smooth"}, {"game": "Forest/FO_track2"}]


def ground(size):
    """A flat terrain description of `size` metres, centred on 0, 0."""
    cells, step = terrain.CELLS, size / terrain.CELLS
    loop = loop_for(size)
    paint = [0] * cells ** 2
    for d in range(0, int(loop.length), max(1, int(step / 2))):
        (x, z), (fx, fz) = loop.at(d)
        for across in range(-int(ROOM), int(ROOM) + 1, max(1, int(step / 2))):
            column, row = int((x + fz * across + size / 2) / step), int((z - fx * across + size / 2) / step)
            if 0 <= column < cells and 0 <= row < cells:
                paint[row * cells + column] = 1
    return {"size": size, "x": -size / 2, "z": -size / 2, "heights": [HEIGHT] * (cells + 1) ** 2,
            "paint": paint, "textures": [dict(texture) for texture in TEXTURES],
            "blocky": False, "mountains": None}


class Loop:
    """An oval of half widths rx and rz round 0, 0, driven anticlockwise from the
    middle of its near side (heading +x). `at` takes the distance driven."""

    def __init__(self, rx, rz, steps=2048):
        self.points = []
        for i in range(steps + 1):
            a = 2 * math.pi * i / steps - math.pi / 2
            self.points.append((rx * math.cos(a), rz * math.sin(a)))
        self.upto = [0.0]
        for p, q in zip(self.points, self.points[1:]):
            self.upto.append(self.upto[-1] + math.dist(p, q))
        self.length = self.upto[-1]

    def at(self, distance):
        """((x, z), (forward x, forward z)) after driving `distance`."""
        distance %= self.length
        low, high = 0, len(self.upto) - 1
        while high - low > 1:
            middle = (low + high) // 2
            low, high = (middle, high) if self.upto[middle] <= distance else (low, middle)
        p, q = self.points[low], self.points[high]
        step = self.upto[high] - self.upto[low]
        t = (distance - self.upto[low]) / step
        forward = ((q[0] - p[0]) / step, (q[1] - p[1]) / step)
        return (p[0] + (q[0] - p[0]) * t, p[1] + (q[1] - p[1]) * t), forward


def loop_for(size):
    return Loop(size * 0.3, size * 0.22)


def heading(forward):
    """The rotation of a box whose third row, the way it faces, is `forward`."""
    fx, fz = forward
    return [fz, 0.0, -fx, 0.0, 1.0, 0.0, fx, 0.0, fz]


def layout(boxes, size, walls=True):
    """What to do with the track's placed boxes: (boxes moved onto the loop,
    offsets of the boxes to remove). The checkpoints keep their names and their
    order, the grid keeps its shape behind the start line.

    A respawn box is a wall that puts back whoever drives through it, so four
    stand outside the loop, along it, or none without `walls`."""
    loop = loop_for(size)
    start = next((b for b in boxes if track_data.kind(b["name"]) == "start line"), None)
    checkpoints = sorted((b for b in boxes if track_data.kind(b["name"]) == "checkpoint"),
                         key=lambda b: int(b["name"].split()[1]))
    if not start or not checkpoints:
        raise ValueError("this track has no start line or checkpoints to build from")
    was = (start["rotation"][6], start["rotation"][8])
    length = math.hypot(*was)
    was = (was[0] / length, was[1] / length)

    moved, removed = [], []
    respawns = 0

    def put(box, x, z, forward, above, box_size=None):
        moved.append(dict(box, position=[x, HEIGHT + above, z], rotation=heading(forward),
                          size=box_size or box["size"]))

    begin, ahead = loop.at(20.0)
    for box in boxes:
        kind = track_data.kind(box["name"])
        if kind == "start line":
            put(box, *begin, ahead, 10.0, [24.0, 30.0, 0.7])
        elif kind == "grid":
            dx = box["position"][0] - start["position"][0]
            dz = box["position"][2] - start["position"][2]
            along = dx * was[0] + dz * was[1]           # behind the line when negative
            across = dx * was[1] - dz * was[0]
            put(box, begin[0] + along * ahead[0] + across * ahead[1],
                begin[1] + along * ahead[1] - across * ahead[0], ahead, 1.5)
        elif kind == "checkpoint":
            number = checkpoints.index(box) + 1
            (x, z), forward = loop.at(20.0 + number * loop.length / (len(checkpoints) + 1))
            put(box, x, z, forward, 10.0, [30.0, 30.0, 0.5])
        elif kind == "respawn" and walls and respawns < 4:
            (x, z), _ = loop.at((respawns + 0.5) * loop.length / 4)
            respawns += 1
            out_x, out_z = x / (size * 0.3) ** 2, z / (size * 0.22) ** 2     # the oval's outward normal
            long = math.hypot(out_x, out_z)
            out_x, out_z = out_x / long, out_z / long
            put(box, x + out_x * OUTSIDE, z + out_z * OUTSIDE, (out_x, out_z), 10.0, [40.0, 30.0, 0.7])
        else:
            removed.append(box["at"])
    return moved, removed


def driving_line(size):
    """Driving line points, as track_data.make_driving_line takes them."""
    loop = loop_for(size)
    count = max(8, round(loop.length / SPACING))
    points = []
    for i in range(count):
        (x, z), _ = loop.at(20.0 + i * loop.length / count)
        points.append(((x, HEIGHT, z), [(i + 1) % count], (-ROOM, ROOM, -ROOM)))
    return points


def flyover(size, shots):
    """Camera shots over the start, one per shot the track has."""
    loop = loop_for(size)
    (x, z), (fx, fz) = loop.at(20.0)
    out = []
    for i in range(shots):
        side = -1 if i % 2 else 1
        out.append({"camera": [x - fx * 70 + fz * 30 * side, HEIGHT + 28, z - fz * 70 - fx * 30 * side],
                    "node": [x - fx * 25 + fz * 12 * side, HEIGHT + 9, z - fz * 25 - fx * 12 * side],
                    "focus": [x + fx * 20, HEIGHT + 3, z + fz * 20]})
    return out
