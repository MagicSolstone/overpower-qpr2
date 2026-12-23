"""The things that are built on a made freestyle map and stand up off its ground: a tower to climb, a boardwalk on stilts, a
deck out from a mountainside, a ring of stones. Each is one of the user's own shapes (models.make), solid, made when first
wanted. y = 0 is the ground, metres; map_maker.js (FINDS) says where they go and which way they look."""
import json

import models

VERSION = 3                     # raise it when a piece changes: those already made are made again


def box(low, high):
    (a, b, c), (d, e, f) = low, high
    return [models._face(p, n) for p, n in (
        ([[a, e, c], [d, e, c], [d, e, f], [a, e, f]], [0, 1, 0]), ([[a, b, c], [d, b, c], [d, b, f], [a, b, f]], [0, -1, 0]),
        ([[a, b, c], [d, b, c], [d, e, c], [a, e, c]], [0, 0, -1]), ([[a, b, f], [d, b, f], [d, e, f], [a, e, f]], [0, 0, 1]),
        ([[a, b, c], [a, b, f], [a, e, f], [a, e, c]], [-1, 0, 0]), ([[d, b, c], [d, b, f], [d, e, f], [d, e, c]], [1, 0, 0]))]


def way(points, half, thick=.6, rails=(True, True), rail=.9):
    """A deck along +z through [(z, y)], 2 * half wide, with a low rail along its left (-x) and right (+x) side."""
    faces, strips = [], [(-half, half, 0, thick)]
    strips += [(-half, -half + .35, rail, -.02)] if rails[0] else []
    strips += [(half - .35, half, rail, -.02)] if rails[1] else []
    for x0, x1, up, deep in strips:
        for (z0, y0), (z1, y1) in zip(points, points[1:]):
            top, low = [[x0, y0 + up, z0], [x1, y0 + up, z0], [x1, y1 + up, z1], [x0, y1 + up, z1]], [[x0, y0 - deep, z0], [x1, y0 - deep, z0], [x1, y1 - deep, z1], [x0, y1 - deep, z1]]
            faces += [models._face(top, [0, 1, 0]), models._face(low, [0, -1, 0])]
            faces += [models._face([top[i], top[j], low[j], low[i]], [side, 0, 0]) for i, j, side in ((0, 3, -1), (1, 2, 1))]
        for i, side in ((0, -1), (-1, 1)):
            z, y = points[i]
            faces.append(models._face([[x0, y + up, z], [x1, y + up, z], [x1, y - deep, z], [x0, y - deep, z]], [0, 0, side]))
    return faces


def turned(faces, quarter, dx=0, dz=0):
    """Faces turned by quarters, +z towards +x, then moved."""
    for _ in range(quarter % 4):
        faces = [[[p[2], p[1], -p[0]] for p in f] for f in faces]
    return [[[p[0] + dx, p[1], p[2] + dz] for p in f] for f in faces]


def lip(start, end, y, high, steps=5):
    """The last metres of a deck, curving up to throw a rider."""
    return [(start + (end - start) * i / steps, y + high * (i / steps) ** 1.8) for i in range(steps + 1)]


TOWER = {"side": 24, "half": 6.5, "rise": 6.2, "flights": 5}


def tower():
    """Ridden into from -z at x = -24: five flights round a square, then a level run-up and a lip off the top, towards +x."""
    h, half, rise = TOWER["side"], TOWER["half"], TOWER["rise"]
    faces, inner = [], h - half
    for n in range(TOWER["flights"] + 1):
        low, last = rise * n, n == TOWER["flights"]
        high = low if last else low + rise
        line = [(-inner - .05, low), (inner + .05, high)]
        if n == 0:
            line = [(-inner - 9, -.5), (-inner, .15), (inner + .05, high)]
        if last:
            line = [(-inner - .05, low), (inner + half * 2, low)] + lip(inner + half * 2, inner + half * 2 + 15, low, 2.6)[1:]
        faces += turned(way(line, half, rails=(True, not last)), n, *((-h, 0), (0, h), (h, 0), (0, -h))[n % 4])
        if not last:                # the corner it comes to: level, railed on its two outer sides
            x, z = ((-h, h), (h, h), (h, -h), (-h, -h))[n % 4]
            corner = box([-half, high - .6, -half], [half, high, half]) + box([-half, high, half - .35], [half, high + .9, half]) + box([-half, high, -half], [-half + .35, high + .9, half])
            faces += turned(corner, n, x, z)
    top = rise * TOWER["flights"]
    for x, z in ((-h, h), (h, h), (h, -h), (-h, -h)):
        for ox in (-half + .5, half - .5):
            for oz in (-half + .5, half - .5):
                if x == -h and z == -h and oz < 0:
                    continue        # the way in
                faces += box([x + ox - .4, -4, z + oz - .4], [x + ox + .4, top - (.5 if z == h else rise + .5), z + oz + .4])
    return faces


def posts(points, half, down, every=11):
    faces, at = [], points[0][0] + 3
    height = lambda z: next(y0 + (y1 - y0) * (z - z0) / ((z1 - z0) or 1) for (z0, y0), (z1, y1) in zip(points, points[1:]) if z <= z1)
    while at < points[-1][0]:
        if height(at) > 1.2 or down > 6:
            for x in (-half + .6, half - .6):
                faces += box([x - .35, -down, at - .35], [x + .35, height(at) - .3, at + .35])
        at += every
    return faces


def skywalk():
    """Up a ramp and along on stilts, over two gaps, each with its lip, and down again: 150 m along z."""
    runs = [[(-75, -.4), (-50, 6)] + [(-32, 6)] + lip(-32, -24, 6, 1.5)[1:],
            [(-12, 5.6), (-2, 5.6), (8, 7.6), (18, 7.6)] + lip(18, 27, 7.6, 1.9)[1:],
            [(42, 6.4), (54, 5.6), (75, -.4)]]
    return [f for run in runs for f in way(run, 4.8) + posts(run, 4.8, 3)]


def deck():
    """Out from a mountainside, towards +z, with a lip at the end; the posts go far down, the land falls away under it."""
    line = [(-6, -.25), (0, .1), (20, .1)] + lip(20, 32, .1, 2.4)[1:]
    return way(line, 6) + posts([(2, .1)] + line[2:], 6, 46, 9)


def stones():
    """A ring of tall stones, some with one laid across: ten metres high."""
    import math
    faces = []
    for i in range(12):
        if i % 6 == 3:
            continue                # two ways in, at -z and +z
        a = math.pi * 2 * i / 12
        turn = lambda f, a=a: [[[(p[0] + 25) * math.cos(a) - p[2] * math.sin(a), p[1], (p[0] + 25) * math.sin(a) + p[2] * math.cos(a)] for p in g] for g in f]
        faces += turn(box([-1.2, -3, -1.8], [1.2, 9.8 if i % 4 != 2 else 7.6, 1.8]))
    for i in (0, 4, 7):
        a = math.pi * 2 * (i + .5) / 12
        faces += [[[(p[0] + 24.1) * math.cos(a) - p[2] * math.sin(a), p[1], (p[0] + 24.1) * math.sin(a) + p[2] * math.cos(a)] for p in g] for g in box([-1.1, 9.8, -7.6], [1.1, 11.2, 7.6])]
    return faces


def prize():
    """What stands at a place that is hard to reach: a tall pillar with a cube on its corner over it, all gold."""
    faces, c, y, a = box([-2, -1, -2], [2, .8, 2]) + box([-.7, .8, -.7], [.7, 7, .7]), [0, 10, 0], 10, 2.6
    points = [[a, y, 0], [0, y, a], [-a, y, 0], [0, y, -a]]
    for i in range(4):
        p, q = points[i], points[(i + 1) % 4]
        for tip in (y + a * 1.25, y - a * 1.25):
            faces.append(models._face([p, q, [0, tip, 0]], [p[0] + q[0], (tip - y), p[2] + q[2]]))
    return faces


def planks(size=64):
    """Boards eight to the picture, each its own brown, with a dark joint."""
    seed, out = 7, bytearray()
    shades = [0, 12, -8, 6, -14, 9, -3, 15]
    for y in range(size):
        for x in range(size):
            seed = (seed * 1103515245 + 12345) & 0x7FFFFFFF
            board = y * 8 // size
            k = shades[board] + (seed >> 16) % 13 - 6 - (46 if y % (size // 8) == 0 or x == board * 23 % size else 0)
            out += bytes(max(0, min(255, c + k)) for c in (150, 112, 74))
    return models.write_bog(bytes(out), size, size)


PIECES = {"World tower": (tower, planks, 6), "World skywalk": (skywalk, planks, 6), "World deck": (deck, planks, 6),
          "World stones": (stones, lambda: models.flat_texture((128, 124, 116), 16), 5),
          "World prize": (prize, lambda: models.flat_texture((255, 190, 40), 16), 5)}


REACH = 29                      # metres


def sections(faces):
    """A piece cut into parts, each to be an object of its own: [(faces about its own middle, (x, z) of that)]. The game keeps an
    object in the one 30 m square its middle is in (0x00071670), and looks for what a quad touches in the squares next to
    its own: whatever is further than REACH from the middle can be driven through."""
    if all((p[0] ** 2 + p[2] ** 2) ** .5 <= REACH for f in faces for p in f):
        return [(faces, (0, 0))]
    size = 30
    while True:
        cells = {}
        for f in faces:
            x, z = (sum(p[k] for p in f) / len(f) for k in (0, 2))
            cells.setdefault((round(x / size), round(z / size)), []).append(f)
        out = []
        for _, part in sorted(cells.items()):
            x, z = ((min(p[k] for f in part for p in f) + max(p[k] for f in part for p in f)) / 2 for k in (0, 2))
            out.append(([[[p[0] - x, p[1], p[2] - z] for p in f] for f in part], (x, z)))
        if all((p[0] ** 2 + p[2] ** 2) ** .5 <= REACH for part, _ in out for f in part for p in f):
            return out
        size -= 2
        if size < 8:
            raise ValueError("a face of this piece is too large to be cut")


def make(disc, folder):
    """All of them as shapes of the user's own; {label: [{"model": its section, "at": [x, z], "tris": n}]}."""
    made = {}
    for label, (shape, picture, tile) in PIECES.items():
        parts = sections(shape())
        for n, (faces, at) in enumerate(parts, 1):
            name = label if len(parts) == 1 else f"{label} {n}"
            made.setdefault(label, []).append({"model": name, "at": at, "tris": sum(len(f) - 2 for f in faces)})
            try:
                if json.loads((folder / name / "model.json").read_text("utf-8")).get("version") == VERSION:
                    continue
            except (OSError, ValueError):
                pass
            models.make(disc, folder, name, models.mesh_from_faces(faces, tile), picture(), True, {"shape": "world", "version": VERSION})
    return made
