"""Writes a tiled ground (QGT1, src\\render\\ground_grid.h) into a custom track,
in place of its own ground: rolling country of any size, held in PC memory.

    py -3 tools\\make_tiles.py mods\\tracks\\<name> --size 4096 --spacing 2

The track should be a blank map (the Studio's "Blank map"): its start,
checkpoints and driving line are on flat ground at 20 m, which stays flat here
round that loop. The game's collision file is left with only the walls round the
edge, which also give the game the size of its world.
"""
import argparse
import json
import math
import struct
import sys
from array import array
from pathlib import Path

import terrain

TILE = 64                       # cells along a tile
Y_STEP = 1 / 64                 # metres per unit of height: -512 to 512 m
HOLE = -32768
SAND, GRASS, DIRT = 10, 9, 5


def write(path, tiles_x, tiles_z, x0, z0, spacing, height, surface, y0=0.0, y_step=Y_STEP, n=TILE):
    """height(column, row) in metres or None; surface(column, row) of a cell."""
    head = struct.pack("<4s3I5fI", b"QGT1", n, tiles_x, tiles_z, x0, z0, spacing, y0, y_step, 0)
    at = len(head) + 4 * tiles_x * tiles_z
    size = 2 * (n + 1) ** 2 + n * n
    offsets = array("I", (at + size * i for i in range(tiles_x * tiles_z)))
    with open(path, "wb") as f:
        f.write(head)
        f.write(offsets.tobytes())
        for tz in range(tiles_z):
            for tx in range(tiles_x):
                values = array("h")
                for r in range(tz * n, (tz + 1) * n + 1):
                    for c in range(tx * n, (tx + 1) * n + 1):
                        y = height(c, r)
                        values.append(HOLE if y is None else
                                      max(-32767, min(32767, round((y - y0) / y_step))))
                f.write(values.tobytes())
                f.write(bytes(surface(c, r) for r in range(tz * n, (tz + 1) * n)
                              for c in range(tx * n, (tx + 1) * n)))


def country(size, spacing, flat_rx, flat_rz, base):
    """(height, surface) functions: flat round the race loop (an oval of half
    widths flat_rx, flat_rz), hills of up to 25 m further out."""
    half = size / 2
    cache = {}

    def height(c, r):
        key = (c, r)
        y = cache.get(key)
        if y is None:
            x, z = c * spacing - half, r * spacing - half
            # how far outside the loop's oval, in metres (roughly)
            out = (math.hypot(x / flat_rx, z / flat_rz) - 1) * min(flat_rx, flat_rz)
            rise = max(0.0, min(1.0, (out - 40) / 160))
            waves = (9 * math.sin(x / 61) * math.cos(z / 83) + 14 * math.sin((x + 2 * z) / 347)
                     + 1.5 * math.sin(x / 11) * math.sin(z / 13))
            y = cache[key] = base + rise * waves
        return y

    def surface(c, r):
        x, z = c * spacing - half, r * spacing - half
        if abs(math.hypot(x / flat_rx, z / flat_rz) - 1) * min(flat_rx, flat_rz) < 12:
            return DIRT
        return GRASS if math.sin(x / 190) * math.cos(z / 150) > 0.2 else SAND

    return height, surface


def walls(x0, z0, size, low, high):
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


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("track", type=Path, help="the custom track's folder")
    ap.add_argument("--size", type=int, default=4096, help="metres along each side")
    ap.add_argument("--spacing", type=float, default=2.0, help="metres between heights")
    a = ap.parse_args()
    import blank_map
    import track_data

    info = json.loads((a.track / "track.json").read_text("utf-8"))
    spec_file = a.track / "terrain.json"
    if not info.get("blank") or not spec_file.exists():
        sys.exit("make a blank map in the Studio first")
    tiles = math.ceil(a.size / a.spacing / TILE)
    size = tiles * TILE * a.spacing
    if not 64 <= size <= 16384 or a.spacing < 0.5:
        sys.exit("size 64 to 16384 m, spacing 0.5 m or more")
    loop = blank_map.loop_for(json.loads(spec_file.read_text("utf-8"))["size"])
    rx = max(abs(p[0]) for p in loop.points)
    rz = max(abs(p[1]) for p in loop.points)
    height, surface = country(size, a.spacing, rx, rz, blank_map.HEIGHT)
    write(a.track / "files" / "ground.tiles", tiles, tiles, -size / 2, -size / 2, a.spacing, height, surface)

    # the game's own ground goes: its models stand far underneath
    base = info["base"]
    kdt = a.track / "files" / "Levels" / base / "Kdt" / f"{base}.kdt"
    kdt.write_bytes(walls(-size / 2, -size / 2, size, blank_map.HEIGHT - 100, blank_map.HEIGHT + 100))
    row_file = a.track / "files" / "Levels" / base / "World" / f"{base}.row"
    row = bytearray(row_file.read_bytes())
    for item in track_data.objects(bytes(row)):
        if item["name"].startswith(terrain.PREFIX):
            item["position"][1] = -5000.0
            item["kind"] = "object"
            track_data.write_box(row, item)
    row_file.write_bytes(row)
    print(f"{size:.0f} m, {tiles} x {tiles} tiles: "
          f"{(a.track / 'files' / 'ground.tiles').stat().st_size / 1e6:.0f} MB")


if __name__ == "__main__":
    main()
