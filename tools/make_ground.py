"""Make ground of our own for a track: by default one test hill past the start.

  python tools\\make_ground.py Dunes1 [--at X Z] [--height 4] [--radius 12] [--out mods\\scenery]

Writes <out>\\<track>.ground, a grid of heights the game draws and lets the quads
ride on when QPR2_SCENERY names that folder. The hill is laid over the track's
own ground, read from your copy of its collision file. Without --at it goes
--ahead metres from the middle of the starting grid.

File: "QGR1", columns, rows (u32), x0, z0, spacing (f32), surface type (u32),
then rows x columns heights (f32), x fastest; NaN where there is no ground.
"""
import argparse
import collections
import math
import struct
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).parent))
import track_data
import track_view

ROOT = Path(__file__).resolve().parent.parent
LEVELS = ROOT / "recomp" / "game" / "ATV" / "Levels"


def grid_slots(track):
    row = LEVELS / track / "World" / f"{track}.row"
    return {b["name"]: b["position"] for b in track_data.boxes(row.read_bytes())
            if track_data.kind(b["name"]) == "grid"}


def ahead_of_grid(slots, metres):
    """A point in front of the grid. The quads face from the second row to the
    first (slot 4 to slot 1)."""
    dx, dz = slots["Start1"][0] - slots["Start4"][0], slots["Start1"][2] - slots["Start4"][2]
    length = math.hypot(dx, dz)
    middle = [sum(p[i] for p in slots.values()) / len(slots) for i in range(3)]
    return middle[0] + dx / length * metres, middle[2] + dz / length * metres, middle[1]


def ground_at(triangles, x, z, below):
    """(height, surface type) of the highest walkable triangle under `below`."""
    best = None
    for (a, b, c), normal, surface in triangles:
        det = (b[2] - c[2]) * (a[0] - c[0]) + (c[0] - b[0]) * (a[2] - c[2])
        if abs(det) < 1e-9:
            continue
        u = ((b[2] - c[2]) * (x - c[0]) + (c[0] - b[0]) * (z - c[2])) / det
        v = ((c[2] - a[2]) * (x - c[0]) + (a[0] - c[0]) * (z - c[2])) / det
        if u < -1e-4 or v < -1e-4 or u + v > 1.0001:
            continue
        y = u * a[1] + v * b[1] + (1 - u - v) * c[1]
        if y < below and (best is None or y > best[0]):
            best = (y, surface)
    return best


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("track", help="folder name under Levels, e.g. Dunes1")
    parser.add_argument("--at", type=float, nargs=2, metavar=("X", "Z"), help="centre of the hill")
    parser.add_argument("--ahead", type=float, default=24.0)
    parser.add_argument("--height", type=float, default=4.0)
    parser.add_argument("--radius", type=float, default=12.0)
    parser.add_argument("--spacing", type=float, default=2.0)
    parser.add_argument("--out", default=str(ROOT / "mods" / "scenery"))
    args = parser.parse_args()

    slots = grid_slots(args.track)
    level = max(p[1] for p in slots.values())
    if args.at:
        cx, cz = args.at
    else:
        cx, cz, level = ahead_of_grid(slots, args.ahead)
    reach = args.radius + args.spacing
    near = [t for t in track_view.triangles(LEVELS / args.track / "Kdt" / f"{args.track}.kdt")
            if t[1][1] > 0.5
            and min(p[0] for p in t[0]) < cx + reach and max(p[0] for p in t[0]) > cx - reach
            and min(p[2] for p in t[0]) < cz + reach and max(p[2] for p in t[0]) > cz - reach]

    side = int(math.ceil(2 * args.radius / args.spacing)) + 1
    x0, z0 = cx - (side - 1) * args.spacing / 2, cz - (side - 1) * args.spacing / 2
    heights, types = [], collections.Counter()
    for j in range(side):
        for i in range(side):
            x, z = x0 + i * args.spacing, z0 + j * args.spacing
            found = ground_at(near, x, z, level + 8)
            r = math.hypot(x - cx, z - cz)
            if found is None or r >= args.radius + args.spacing:
                heights.append(float("nan"))
                continue
            types[found[1]] += 1
            rise = args.height * (0.5 + 0.5 * math.cos(math.pi * r / args.radius)) if r < args.radius else 0.0
            heights.append(found[0] + rise - 0.1)      # the rim sits just under the real ground

    if not types:
        sys.exit("no ground found there")
    out = Path(args.out)
    out.mkdir(parents=True, exist_ok=True)
    path = out / f"{args.track}.ground"
    surface = types.most_common(1)[0][0]
    path.write_bytes(b"QGR1" + struct.pack("<II3fI", side, side, x0, z0, args.spacing, surface)
                     + struct.pack(f"<{len(heights)}f", *heights))
    print(f"hill {args.height} m high at x {cx:.1f} z {cz:.1f}, surface type {surface} -> {path}")


if __name__ == "__main__":
    main()
