"""A large map's trails: checked, turned into short straight pieces and written
as ground.roads for the game (src/render/roads.h). roads.js draws the same
curve in the Studio."""
import math
import struct

KINDS = ("sand", "dirt", "gravel", "snow", "mud", "tarmac")     # in roads.h's order
MOST_TRAILS, MOST_POINTS, MOST_PIECES = 200, 2000, 100000
PIECE = 4.0                                                     # metres, about


def check(trails, x0, z0, size):
    """The trails as they are kept: [{kind, width, route, points: [[x, z] or [x, z, width], ...]}].
    A `route` trail is the race's course: a closed loop."""
    if not isinstance(trails, list) or len(trails) > MOST_TRAILS:
        raise ValueError(f"at most {MOST_TRAILS} trails")
    out = []
    for trail in trails:
        kind, width = trail.get("kind"), float(trail.get("width", 0))
        points = [[float(v) for v in p[:3]] for p in trail.get("points", [])]
        wide = [width] + [p[2] for p in points if len(p) > 2]
        if kind not in KINDS or not all(2 <= w <= 40 for w in wide) or len(points) > MOST_POINTS:
            raise ValueError("a trail has a kind, a width of 2 to 40 m and points")
        if any(not (x0 <= p[0] <= x0 + size and z0 <= p[1] <= z0 + size) for p in points):
            raise ValueError("a trail point is off the map")
        if len(points) >= 2:
            kept = {"kind": kind, "width": round(width, 1), "points": [[round(v, 2) for v in p] for p in points]}
            if trail.get("route") and len(points) >= 3:
                kept["route"] = True
            out.append(kept)
    return out


def curve(trail):
    """A smooth line through the trail's points (Catmull-Rom), in steps of about
    PIECE: [x, z, width], the width changing evenly from point to point."""
    points, closed = trail["points"], bool(trail.get("route"))
    count = len(points)

    def at(i):
        return points[i % count] if closed else points[max(0, min(count - 1, i))]

    def wide(p):
        return p[2] if len(p) > 2 else trail["width"]

    out = [[points[0][0], points[0][1], wide(points[0])]]
    for i in range(count if closed else count - 1):
        a, b, c, d = at(i - 1), at(i), at(i + 1), at(i + 2)
        steps = max(1, math.ceil(math.dist(b[:2], c[:2]) / PIECE))
        for n in range(1, steps + 1):
            t = n / steps
            out.append([0.5 * (2 * b[k] + (c[k] - a[k]) * t + (2 * a[k] - 5 * b[k] + 4 * c[k] - d[k]) * t * t
                               + (3 * b[k] - a[k] - 3 * c[k] + d[k]) * t * t * t) for k in (0, 1)]
                       + [wide(b) + (wide(c) - wide(b)) * t])
    return out


def write(path, trails):
    """ground.roads for checked trails; no file when there are none."""
    pieces = []
    for number, trail in enumerate(trails):
        line, along = curve(trail), 0.0
        # one length for the picture all along, so it does not slip where the width changes
        run = trail["width"] * (1 if trail["kind"] == "mud" else 2)
        for a, b in zip(line, line[1:]):
            length = math.dist(a[:2], b[:2])
            if length > 0.01:
                pieces.append(struct.pack("<8f2I", a[0], a[1], b[0], b[1], along, a[2] / 2, b[2] / 2, run,
                                          KINDS.index(trail["kind"]), number))
                along += length
    if len(pieces) > MOST_PIECES:
        raise ValueError("the trails are too long altogether")
    if pieces:
        path.write_bytes(b"QRD2" + struct.pack("<I", len(pieces)) + b"".join(pieces))
    elif path.exists():
        path.unlink()
