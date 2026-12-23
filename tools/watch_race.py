"""How the riders got on: watch_race.py LOG TRACK_FOLDER

LOG is a game's output with QPR2_RACE_LOG=1 (once a second, where each vehicle is). Tells for each how far
round the map's race road it got, how fast, how often it stood still and how often the game put it back."""
import json
import math
import re
import sys
from pathlib import Path

import roads

LINE = re.compile(r"\[RACE\] ([\d.]+) (\d+)(p?) (-?[\d.]+) (-?[\d.]+) (-?[\d.]+) wheels (-?\d+)")
STILL, BACK = 4.0, 55.0         # m in 3 s: stuck; m in 1 s: no vehicle rides that, the game moved it


def route_of(folder):
    trails = json.loads((Path(folder) / "terrain.json").read_text("utf-8")).get("roads") or []
    trail = next((t for t in trails if t.get("route")), None)
    if trail is None:
        raise SystemExit("this map has no race road, so there is nothing to measure riders against")
    return [(p[0], p[1]) for p in roads.curve(trail)]


def judge(text, route):
    """[{rider, player, seconds, metres, laps, speed, stuck: [(x, z)], back: [(x, z)], off: the most metres from the middle}]"""
    count, along = len(route), [0.0]
    for a, b in zip(route, route[1:] + route[:1]):
        along.append(along[-1] + math.dist(a, b))
    lap, seen = along[-1], {}
    for t, i, player, x, _, z, _ in LINE.findall(text):
        seen.setdefault((int(i), bool(player)), []).append((float(t), float(x), float(z)))
    out = []
    for (rider, player), places in sorted(seen.items()):
        done, last, off, stuck, back, progress = 0.0, None, 0.0, [], [], []
        for n, (t, x, z) in enumerate(places):
            near = min(range(count), key=lambda k: (route[k][0] - x) ** 2 + (route[k][1] - z) ** 2)
            off = max(off, math.dist(route[near], (x, z)))
            if last is not None:
                step = (along[near] - last + lap / 2) % lap - lap / 2
                done += step if abs(step) < 150 else 0
            last = along[near]
            progress.append(done)
            if n and math.dist(places[n - 1][1:], (x, z)) > BACK:
                back.append((round(x), round(z)))
            if n > 8 and n % 3 == 0 and done - progress[n - 3] < STILL:
                stuck.append((round(x), round(z)))
        seconds = places[-1][0] - places[0][0]
        out.append({"rider": rider, "player": player, "seconds": round(seconds), "metres": round(done), "laps": round(done / lap, 2),
                    "speed": round(done / max(1, seconds), 1), "stuck": stuck, "back": back, "off": round(off)})
    return out


if __name__ == "__main__":
    for r in judge(Path(sys.argv[1]).read_text("latin1"), route_of(sys.argv[2])):
        print("rider %d%s: %d m in %d s, %.2f laps, %.1f m/s, at most %d m from the road's middle, stuck %s, put back %s" % (
            r["rider"], " (player)" if r["player"] else "", r["metres"], r["seconds"], r["laps"], r["speed"], r["off"], r["stuck"], r["back"]))
