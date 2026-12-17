"""A large map's trails: checked, turned into short straight pieces and written
as ground.roads for the game (src/render/roads.h). roads.js draws the same
curve in the Studio."""
import math
import struct

KINDS = ("sand", "dirt", "gravel", "snow", "mud", "tarmac")     # in roads.h's order
MOST_TRAILS, MOST_POINTS, MOST_PIECES = 200, 2000, 100000
PIECE = 4.0                                                     # metres, about


def check(trails, x0, z0, size):
    """The trails as they are kept: [{kind, width, points: [[x, z], ...]}]."""
    if not isinstance(trails, list) or len(trails) > MOST_TRAILS:
        raise ValueError(f"at most {MOST_TRAILS} trails")
    out = []
    for trail in trails:
        kind, width = trail.get("kind"), float(trail.get("width", 0))
        points = [[float(p[0]), float(p[1])] for p in trail.get("points", [])]
        if kind not in KINDS or not 2 <= width <= 40 or len(points) > MOST_POINTS:
            raise ValueError("a trail has a kind, a width of 2 to 40 m and points")
        if any(not (x0 <= x <= x0 + size and z0 <= z <= z0 + size) for x, z in points):
            raise ValueError("a trail point is off the map")
        if len(points) >= 2:
            out.append({"kind": kind, "width": round(width, 1), "points": [[round(x, 2), round(z, 2)] for x, z in points]})
    return out


def curve(points):
    """A smooth line through the points (Catmull-Rom), in steps of about PIECE."""
    out = [points[0]]
    for i in range(len(points) - 1):
        a, b, c, d = (points[max(0, i - 1)], points[i], points[i + 1], points[min(len(points) - 1, i + 2)])
        steps = max(1, math.ceil(math.dist(b, c) / PIECE))
        for n in range(1, steps + 1):
            t = n / steps
            out.append([0.5 * (2 * b[k] + (c[k] - a[k]) * t + (2 * a[k] - 5 * b[k] + 4 * c[k] - d[k]) * t * t
                               + (3 * b[k] - a[k] - 3 * c[k] + d[k]) * t * t * t) for k in (0, 1)])
    return out


def write(path, trails):
    """ground.roads for checked trails; no file when there are none."""
    pieces = []
    for number, trail in enumerate(trails):
        line, along = curve(trail["points"]), 0.0
        for a, b in zip(line, line[1:]):
            length = math.dist(a, b)
            if length > 0.01:
                pieces.append(struct.pack("<6f2I", a[0], a[1], b[0], b[1], along, trail["width"] / 2,
                                          KINDS.index(trail["kind"]), number))
                along += length
    if len(pieces) > MOST_PIECES:
        raise ValueError("the trails are too long altogether")
    if pieces:
        path.write_bytes(b"QRD1" + struct.pack("<I", len(pieces)) + b"".join(pieces))
    elif path.exists():
        path.unlink()
