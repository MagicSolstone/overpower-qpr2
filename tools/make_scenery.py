"""Scatter test trees over a track, for the renderer's own world layer.

  python tools\\make_scenery.py Dunes1 [--count 10000] [--clear 14] [--out mods\\scenery]

Writes <out>\\<track>.scenery, which the game draws when QPR2_SCENERY names that
folder. The trees are only a picture: the quads drive through them. Ground comes
from your own copy of the track's collision file, and trees keep --clear metres
away from the line joining the checkpoints in order (roughly the course).
"""
import argparse
import colorsys
import math
import random
import struct
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).parent))
import track_data
import track_view

ROOT = Path(__file__).resolve().parent.parent
LEVELS = ROOT / "recomp" / "game" / "ATV" / "Levels"
WATER = {20, 21, 22}    # surface types drawn blue by the viewer; taken to be water


def number(name):
    digits = "".join(c for c in name if c.isdigit())
    return int(digits) if digits else 0


def course(track):
    """The checkpoints' (x, z) in order of their numbers."""
    row = LEVELS / track / "World" / f"{track}.row"
    found = [b for b in track_data.boxes(row.read_bytes()) if track_data.kind(b["name"]) == "checkpoint"]
    found.sort(key=lambda b: number(b["name"]))
    return [(b["position"][0], b["position"][2]) for b in found]


def distance(p, a, b):
    ax, az, dx, dz = a[0], a[1], b[0] - a[0], b[1] - a[1]
    length = dx * dx + dz * dz
    t = max(0.0, min(1.0, ((p[0] - ax) * dx + (p[1] - az) * dz) / length)) if length else 0.0
    return math.hypot(p[0] - ax - t * dx, p[1] - az - t * dz)


def scatter(track, count, clear, seed=1):
    ground, weights = [], []
    for corners, normal, surface in track_view.triangles(LEVELS / track / "Kdt" / f"{track}.kdt"):
        a, b, c = corners
        # flat enough to stand on, seen from above
        area = abs((b[0] - a[0]) * (c[2] - a[2]) - (c[0] - a[0]) * (b[2] - a[2])) / 2
        if surface not in WATER and abs(normal[1]) > 0.8 and area > 0.5:
            ground.append(corners)
            weights.append(area)
    line = course(track)
    segments = list(zip(line, line[1:] + line[:1]))
    chance = random.Random(seed)
    trees, tries = [], 0
    while len(trees) < count and tries < count * 20:
        for a, b, c in chance.choices(ground, weights, k=count):
            tries += 1
            u, v = chance.random(), chance.random()
            if u + v > 1:
                u, v = 1 - u, 1 - v
            p = [a[k] + u * (b[k] - a[k]) + v * (c[k] - a[k]) for k in range(3)]
            if any(distance((p[0], p[2]), s, e) < clear for s, e in segments):
                continue
            colour = colorsys.hsv_to_rgb(chance.uniform(0.22, 0.38), chance.uniform(0.55, 0.8),
                                         chance.uniform(0.3, 0.6))
            trees.append((*p, chance.uniform(3.0, 7.0), chance.uniform(0, math.tau), *colour))
            if len(trees) == count:
                break
    return trees


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("track", help="folder name under Levels, e.g. Dunes1")
    parser.add_argument("--count", type=int, default=10000)
    parser.add_argument("--clear", type=float, default=14.0)
    parser.add_argument("--out", default=str(ROOT / "mods" / "scenery"))
    args = parser.parse_args()
    trees = scatter(args.track, args.count, args.clear)
    out = Path(args.out)
    out.mkdir(parents=True, exist_ok=True)
    path = out / f"{args.track}.scenery"
    path.write_bytes(b"QSC1" + struct.pack("<I", len(trees)) + b"".join(struct.pack("<8f", *t) for t in trees))
    print(f"{len(trees)} trees -> {path}")


if __name__ == "__main__":
    main()
