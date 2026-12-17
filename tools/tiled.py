"""The Studio's large maps: a ground of tiles held in PC memory (QGT1, the file
src\\render\\ground_grid.h reads), made here and changed one tile at a time.

A custom track of this kind has files\\ground.tiles for its ground and a
terrain.json that only says how big it is. The game's collision file then holds
nothing but walls round the edge, which also give the game the size of its world.
"""
import math
import struct
from array import array

import terrain

N = 64                          # cells along a tile
SPACING = 2.0                   # metres between heights
SIZES = (2048, 4096, 8192)      # metres along each side; whole tiles of 128 m
Y_STEP = 1 / 64                 # metres per unit of height: -512 to 512 m
HOLE = -32768
HEAD = struct.Struct("<4s3I5fI")
TILE_BYTES = 2 * (N + 1) ** 2 + N * N
WALL_LOW, WALL_HIGH = -600.0, 700.0  # the edge walls: past the lowest and the highest ground
OVERVIEW_EVERY = 8              # cells between the points of the far view
LOOP_SIZE = 1024                # the start, route and driving line lie as on a 1 km blank map
SAND, GRASS, DIRT = 10, 9, 5


def spec(size):
    """What terrain.json says of a tiled ground."""
    tiles = round(size / SPACING / N)
    side = tiles * N * SPACING
    return {"tiled": True, "size": side, "x": -side / 2, "z": -side / 2, "spacing": SPACING,
            "tiles": tiles, "n": N, "y0": 0.0, "yStep": Y_STEP, "textures": []}


def create(path, size, flat_rx, flat_rz, base):
    """A new ground: rolling country, flat at `base` metres round the race loop (an
    oval of half widths flat_rx and flat_rz) with a dirt track on it, hills of up
    to 25 m further out. 8 km is 16 million heights, so whole rows are worked
    out at once, from parts that depend only on x or only on z."""
    if size not in SIZES:
        raise ValueError(f"size must be one of {SIZES}")
    tiles = spec(size)["tiles"]
    cells = tiles * N
    half = cells * SPACING / 2
    xs = [c * SPACING - half for c in range(cells + 1)]
    wave_a = [9 * math.sin(x / 61) for x in xs]
    wave_b = [14 * math.sin(x / 347) for x in xs]
    wave_c = [14 * math.cos(x / 347) for x in xs]
    wave_d = [1.5 * math.sin(x / 11) for x in xs]
    across = [(x / flat_rx) ** 2 for x in xs]
    grass = [math.sin(x / 190) for x in xs[:cells]]
    least = min(flat_rx, flat_rz)
    full = (1 + 200 / least) ** 2       # beyond this oval the hills are whole
    band = (1 + 12 / least) ** 2
    inner = max(0.0, 1 - 12 / least) ** 2
    scale = 1 / Y_STEP

    def heights(r):
        z = r * SPACING - half
        ca, cb, cc, cd = math.cos(z / 83), math.cos(2 * z / 347), math.sin(2 * z / 347), math.sin(z / 13)
        waves = [a * ca + b * cb + c * cc + d * cd for a, b, c, d in zip(wave_a, wave_b, wave_c, wave_d)]
        zz = (z / flat_rz) ** 2
        if zz < full:
            waves = [w if xx + zz >= full else
                     w * max(0.0, min(1.0, ((math.sqrt(xx + zz) - 1) * least - 40) / 160))
                     for w, xx in zip(waves, across)]
        return array("h", [round((base + w) * scale) for w in waves])

    def surfaces(r):
        z = r * SPACING - half
        cz = math.cos(z / 150)
        row = bytearray(GRASS if g * cz > 0.2 else SAND for g in grass)
        zz = (z / flat_rz) ** 2
        if zz < band:
            for c, xx in enumerate(across[:cells]):
                if inner < xx + zz < band:
                    row[c] = DIRT
        return row

    head = HEAD.pack(b"QGT1", N, tiles, tiles, -half, -half, SPACING, 0.0, Y_STEP, 0)
    start = len(head) + 4 * tiles * tiles
    offsets = array("I", (start + TILE_BYTES * i for i in range(tiles * tiles)))
    with open(path, "wb") as f:
        f.write(head)
        f.write(offsets.tobytes())
        edge = heights(0)               # two tiles share the row between them
        for tz in range(tiles):
            rows = [edge] + [heights(r) for r in range(tz * N + 1, (tz + 1) * N + 1)]
            kinds = [surfaces(r) for r in range(tz * N, (tz + 1) * N)]
            edge = rows[-1]
            for tx in range(tiles):
                for row in rows:
                    f.write(row[tx * N:tx * N + N + 1].tobytes())
                for row in kinds:
                    f.write(row[tx * N:tx * N + N])


def _header(f):
    magic, n, tiles_x, tiles_z = HEAD.unpack(f.read(HEAD.size))[:4]
    if magic != b"QGT1" or n != N or not 0 < tiles_x <= 256 or not 0 < tiles_z <= 256:
        raise ValueError("this is not a tiled ground the Studio can edit")
    offsets = array("I")
    offsets.frombytes(f.read(4 * tiles_x * tiles_z))
    if len(offsets) != tiles_x * tiles_z:
        raise ValueError("the ground file is cut short")
    return tiles_x, tiles_z, offsets


def _at(tiles_x, tiles_z, offsets, tx, tz):
    if not (0 <= tx < tiles_x and 0 <= tz < tiles_z) or not offsets[tz * tiles_x + tx]:
        raise ValueError(f"no tile {tx}, {tz}")
    return offsets[tz * tiles_x + tx]


def read(path, wanted):
    """The tiles (tx, tz) of `wanted`, their bytes one after another."""
    out = bytearray()
    with open(path, "rb") as f:
        head = _header(f)
        for tx, tz in wanted:
            f.seek(_at(*head, tx, tz))
            out += f.read(TILE_BYTES)
    if len(out) != TILE_BYTES * len(wanted):
        raise ValueError("the ground file is cut short")
    return bytes(out)


def write(path, changed):
    """changed: {(tx, tz): a tile's bytes}; each goes back where it was."""
    with open(path, "r+b") as f:
        head = _header(f)
        places = [(_at(*head, tx, tz), data) for (tx, tz), data in changed.items()]
        if any(len(data) != TILE_BYTES for _, data in places):
            raise ValueError("a tile has the wrong size")
        for at, data in places:         # nothing is written unless all of it can be
            f.seek(at)
            f.write(data)


def overview(path):
    """Every 8th height of the whole map (int16, rows along x), then the surface
    at the same points short of the far edges: what the Studio shows far off."""
    every = OVERVIEW_EVERY
    with open(path, "rb") as f:
        tiles_x, tiles_z, offsets = _header(f)
        per = N // every
        width = tiles_x * per + 1
        heights = array("h", [HOLE]) * (width * (tiles_z * per + 1))
        kinds = bytearray((width - 1) * tiles_z * per)
        for tz in range(tiles_z):
            for tx in range(tiles_x):
                if not offsets[tz * tiles_x + tx]:
                    continue
                f.seek(offsets[tz * tiles_x + tx])
                tile = f.read(TILE_BYTES)
                values = array("h")
                values.frombytes(tile[:2 * (N + 1) ** 2])
                surface = tile[2 * (N + 1) ** 2:]
                for r in range(per + 1):
                    row = r * every * (N + 1)
                    at = (tz * per + r) * width + tx * per
                    heights[at:at + per + 1] = values[row:row + N + 1:every]
                for r in range(per):
                    at = (tz * per + r) * (width - 1) + tx * per
                    kinds[at:at + per] = surface[r * every * N:r * every * N + N:every]
    return heights.tobytes() + bytes(kinds)


def walls(x0, z0, size, low=WALL_LOW, high=WALL_HIGH):
    """A .kdt with walls round the square and nothing else: the game's tree of
    64 x 64 leaves, each wall piece in the leaf it stands in."""
    step = size / 64
    leaves = [[] for _ in range(64 * 64)]
    for i in range(64):
        a, b = x0 + i * step, x0 + (i + 1) * step
        c, d = z0 + i * step, z0 + (i + 1) * step
        for leaf, p, q, inward in (((0, i), (a, z0), (b, z0), (0, 0, 1)),
                                   ((63, i), (a, z0 + size), (b, z0 + size), (0, 0, -1))):
            leaves[leaf[0] * 64 + leaf[1]] += _wall(p, q, inward, low, high)
        for leaf, p, q, inward in (((i, 0), (x0, c), (x0, d), (1, 0, 0)),
                                   ((i, 63), (x0 + size, c), (x0 + size, d), (-1, 0, 0))):
            leaves[leaf[0] * 64 + leaf[1]] += _wall(p, q, inward, low, high)
    # every leaf of the disc's files holds something: a speck far underneath
    for z in range(64):
        for x in range(64):
            if not leaves[z * 64 + x]:
                px, pz = x0 + (x + 0.5) * step, z0 + (z + 0.5) * step
                leaves[z * 64 + x].append(terrain._triangle(
                    [[px, -5000.0, pz], [px, -5000.0, pz + 1], [px + 1, -5000.0, pz]], terrain.WALL_TYPE))
    return terrain.tree(leaves)


def _wall(p, q, inward, low, high):
    quad = terrain.models._face([[p[0], low, p[1]], [q[0], low, q[1]], [q[0], high, q[1]],
                                 [p[0], high, p[1]]], inward)
    return [terrain._triangle([quad[0], quad[1], quad[2]], terrain.WALL_TYPE),
            terrain._triangle([quad[0], quad[2], quad[3]], terrain.WALL_TYPE)]
