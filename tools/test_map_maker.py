"""The maps "Make me a map" works out (map_maker.js), made by the hundred and looked over. Runs in Node, or in a browser
without a window where there is no Node; skipped where there is neither."""
import html
import json
import math
import os
import re
import shutil
import subprocess
import tempfile
import unittest
from pathlib import Path

import watch_race

HERE = Path(__file__).parent
SCRIPTS = ["roads.js", "map_maker.js"]
LOOK = r"""
const M = MapMaker, wrong = [], count = {maps: 0};
let lone = 0, leaps = 0, boards = 0, hidden = 0, builds = 0, decks = 0, launches = 0;
const lerpOf = (a, b, t) => a + (b - a) * t;
const near = (a, b, c, d) => Math.hypot(a - c, b - d);
function look(choices) {
  const m = M.plan(choices), c = m.choices, tag = [c.setting, c.mode, c.size, c.land, c.route].join(" "), bad = (what, v) => wrong.push(tag + ": " + what + " " + v);
  count.maps++;
  const race = c.mode === "race", half = c.size / 2;
  for (const [n, {line, closed}] of m.lines.entries()) {
    const total = line[line.length - 1].s;
    let low = Infinity, sharp = 0, steep = 0, out = 0, apart = 0;
    line.forEach((p, i) => {
      low = Math.min(low, p.y); sharp = Math.max(sharp, Math.abs(p.bend)); out = Math.max(out, Math.abs(p.x), Math.abs(p.z));
      const q = line[i + 1];
      if (q && !p.jump && !q.jump) steep = Math.max(steep, Math.abs(q.y - p.y) / (q.s - p.s));
      apart = Math.max(apart, Math.abs(m.height(p.x, p.z) - p.y));
    });
    if (low < 1.5) bad("a road under water", low);
    if (race && c.peaks > 0 && c.lap >= 1500 && !m.peaks.length) lone++;
    if (sharp > 1 / 18) bad("a corner of radius", 1 / sharp);
    if (steep > (race ? 0.45 : 0.55)) bad("a road as steep as", steep);
    if (out > half - 60) bad("a road out at", out);
    if (race && apart > 1.5) bad("the ground off the road by", apart);
    if (!line.every(p => Number.isFinite(p.y))) bad("a road at", "no number");
  }
  if (race) {
    const loop = m.roads[0].points;
    if (m.roads.length !== 1 || !m.roads[0].route || !(m.lap > c.lap * 0.6 && m.lap < c.lap * 1.6)) bad("the lap is", m.lap);
    if (M.tightest(loop) < c.width + 8) bad("two parts of the road apart by", M.tightest(loop));
    if (m.spots.length) bad("stunt areas in a race", m.spots.length);
    for (const j of m.jumps) if (j.s < 100 || j.s + j.long > m.lap - 80) bad("a jump at the start", j.s);
  } else {
    m.spots.forEach((p, i) => {
      if (Math.max(Math.abs(p.x), Math.abs(p.z)) + p.r > half - 60) bad("an area over the edge", p.kind);
      m.spots.slice(i + 1).forEach(q => { if (near(p.x, p.z, q.x, q.z) < p.r + q.r + 40) bad("areas on each other", p.kind + " " + q.kind) });
      for (const j of p.jumps) if (!(j.tall > 0 && j.long > 5)) bad("a jump of", j.long);
      const [low, edge] = [p.x, p.x + p.r - 4].map(x => m.height(x, p.z));
      if (low < 0.8 && c.water) bad("water in", p.kind);
      if (!m.lines.some(l => [l.line[0], l.line.at(-1)].some(e => Math.abs(near(e.x, e.z, p.x, p.z) - p.r) < 14))) bad("no track to", p.kind);
    });
    if (!m.spots.length) bad("areas", 0);
    if (m.spots[0].find || m.spots[0].kind === "peak") bad("riders start at", m.spots[0].kind);
    // what is built stands level, its trail coming to its foot
    for (const b of m.builds) {
      builds++;
      const f = [Math.sin(b.turn), Math.cos(b.turn)], foot = b.kind === "deck" || b.kind === "perch" || b.kind === "ledge" ? [b.x, b.z] : [b.x - f[0] * 24, b.z - f[1] * 24];
      if (Math.abs(m.height(...foot) - b.y) > 0.8) bad(b.kind + " off the ground by", m.height(...foot) - b.y);
      if (b.kind === "deck") { if (m.height(b.x + f[0] * 34, b.z + f[1] * 34) > b.y - 1.5) decks++ }
      else if (b.kind === "perch" || b.kind === "ledge") {
        // up there only by the ramp: the gap before it is deep, the run-up level
        launches++;
        const at = u => m.height(b.x + f[0] * u, b.z + f[1] * u) - b.y;
        if (at(19) < -0.5 || at(47) < -0.5) bad(b.kind + " top not level", at(47));
        if (at(60) > -12 || Math.abs(at(73) + 6) > 1.5 || Math.abs(at(130) + 18) > 2) bad(b.kind + " ramp", [at(60), at(69), at(130)].join());
      }
      else if (!m.lines.some(l => [l.line[0], l.line.at(-1)].some(e => (e.x - b.x) * f[0] + (e.z - b.z) * f[1] < -0.8 * near(e.x, e.z, b.x, b.z) && near(e.x, e.z, b.x, b.z) < b.r + 14))) bad("no way in to", b.kind);
    }
  }
  leaps += m.jumps.some(j => j.kind === "leap") ? 1 : 0;
  if (m.objects.length > 4000) bad("objects", m.objects.length);
  for (const o of m.objects) {
    if (!(Math.abs(o.x) < half && Math.abs(o.z) < half && Number.isFinite(o.y) && o.part > 0)) { bad("an object at", o.x + " " + o.z); break }
    const on = m.lines.some(l => l.line.some(p => near(p.x, p.z, o.x, o.z) < p.half));
    if (on) { bad("on the road:", o.model); break }
  }
  // arrow boards: the one for the way the road turns, outside the turn, front to the riders, not sunk behind the bank
  for (const o of m.objects.filter(o => o.corner)) {
    boards++;
    const line = m.lines[0].line, n = line.length, i = line.reduce((b, p, k) => near(p.x, p.z, o.x, o.z) < near(line[b].x, line[b].z, o.x, o.z) ? k : b, 0);
    const p = line[i], q = line[(i + 1) % n], b = line[(i + n - Math.round(30 / (line[5].s / 5))) % n], later = line[(i + Math.round(12 / (line[5].s / 5))) % n];
    const l = near(p.x, p.z, q.x, q.z) || 1, ax = (q.x - p.x) / l, az = (q.z - p.z) / l, right = (x, z) => (x - p.x) * az - (z - p.z) * ax;
    const turnsRight = right(b.x, b.z) + right(later.x, later.z) > 0;
    if (/_right$/.test(o.model) !== turnsRight) { bad("an arrow the wrong way", o.model); break }
    if ((right(o.x, o.z) > 0) === turnsRight) { bad("an arrow inside its corner", o.model); break }
    if (Math.sin(o.turn) * (b.x - o.x) + Math.cos(o.turn) * (b.z - o.z) < 0.7 * near(b.x, b.z, o.x, o.z)) { bad("an arrow that faces away", o.turn); break }
    for (let t = 0.1; t < 1; t += 0.1) if (m.height(lerpOf(b.x, o.x, t), lerpOf(b.z, o.z, t)) > lerpOf(b.y + 1.6, o.y + 4.2, t) + 0.3 && !p.jump && !b.jump) { hidden++; break }
  }
  if (m.pads.length > 128) bad("boost pads", m.pads.length);
  if (!m.name || m.name.length > 32) bad("the name", m.name);
  return m;
}
const settings = Object.keys(M.SETTINGS);
settings.forEach((setting, k) => {
  for (let i = 1; i <= 6; i++) {
    look({setting, land: i * 17 + k, route: i * 5 + k, scenery: i, trees: 30});
    look({setting, land: i * 13 + k, route: i * 7 + k, scenery: i, trees: 30, hills: [0, 30, 60, 80, 100, 50][i - 1], twisty: [0, 100, 50, 80, 20, 60][i - 1], lap: [800, 1500, 2500, 3500, 1200, 3000][i - 1], width: [8, 24, 13, 16, 20, 10][i - 1], jumps: 100});
    if (i < 4) look({setting, mode: "freestyle", size: i === 3 ? 2048 : 4096, land: i * 19 + k, route: i * 3 + k, scenery: i, trees: 30, hills: 60, ramps: [0, 50, 100][i - 1], spots: [3, 7, 9][i - 1]});
  }
});
// the same choices make the same map, however finely; other dice another one
const one = look({land: 5, route: 6, scenery: 7}), two = look({land: 5, route: 6, scenery: 7}), other = look({land: 5, route: 8, scenery: 7});
if (JSON.stringify([one.roads, one.objects]) !== JSON.stringify([two.roads, two.objects])) wrong.push("the same dice, another map");
if (JSON.stringify(one.roads) === JSON.stringify(other.roads)) wrong.push("other dice, the same road");
if (one.height(300, 1) - 0 !== other.height(300, 1) && !one.lines[0].line.some(p => near(p.x, p.z, 300, 1) < 80) && !other.lines[0].line.some(p => near(p.x, p.z, 300, 1) < 80)) wrong.push("the land was to be kept");
const grids = [128, 256].map(n => { let g; for (g of M.fill(one, n)); return g });
if (grids[0].heights[129 * 64 + 64] !== grids[1].heights[257 * 128 + 128]) wrong.push("the preview is not the map");
if (![...grids[1].heights].every(y => Math.abs(y) < 500) || ![...grids[1].surfaces].every(v => v > 0 && v < 128)) wrong.push("ground out of range");
if (look({trees: 0, jumps: 0, peaks: 0}).objects.some(o => !/_sign_(left|right)$/.test(o.model)) || look({jumps: 0, peaks: 0}).jumps.length) wrong.push("none means none");
for (const areas of [[], ["bowl"], ["peak"], [...Object.keys(M.AREAS), "peak"]]) look({mode: "freestyle", size: 4096, areas, spots: 6, trees: 0});
Object.assign(count, {boards, hidden, lone, leaps, builds, decks, launches});
"""


def browser():
    places = [os.environ.get(v, "") + p for v in ("ProgramFiles", "ProgramFiles(x86)")
              for p in (r"\Google\Chrome\Application\chrome.exe", r"\Microsoft\Edge\Application\msedge.exe")]
    return next((p for p in places if p[1:2] == ":" and Path(p).is_file()), None) \
        or next(filter(None, map(shutil.which, ("chromium", "google-chrome", "chromium-browser"))), None)


PADS = """
const wrong = [], count = {}, pads = count;
for (const mode of ["race", "hill", "freestyle"]) {
  pads[mode] = [0, 0, 0, 0];
  for (let i = 1; i < 9; i++) for (const [at, many] of [0, 40, 100].entries()) {
    const m = MapMaker.plan({mode, land: i, route: i, scenery: i, size: mode === "freestyle" ? 4096 : 2048, pads: many});
    pads[mode][at] += m.pads.length; if (!at) pads[mode][3] += (m.boosts || []).length;
  }
}
"""


def run(script):
    """What the script leaves in `wrong` and `count`."""
    code = "\n".join((HERE / n).read_text("utf-8") for n in SCRIPTS) + "\n" + script
    node = shutil.which("node")
    if node:
        with tempfile.TemporaryDirectory() as folder:
            path = Path(folder) / "look.js"
            path.write_text(code + "\nconsole.log(JSON.stringify({wrong, count}));", "utf-8")
            return json.loads(subprocess.run([node, str(path)], capture_output=True, text=True, check=True).stdout)
    with tempfile.TemporaryDirectory(ignore_cleanup_errors=True) as folder:
        page = Path(folder) / "look.html"
        page.write_text("<!DOCTYPE html><meta charset=utf-8><pre id=out></pre><script>window.onerror=(m,u,l)=>{document.getElementById('out').textContent="
                        "JSON.stringify({wrong:[m+' line '+l],count:{}})};</script><script>" + code
                        + "\ndocument.getElementById('out').textContent=JSON.stringify({wrong,count});</script>", "utf-8")
        shown = subprocess.run([browser(), "--headless", "--disable-gpu", "--no-first-run", "--user-data-dir=" + folder + "/profile",
                                "--virtual-time-budget=1000", "--dump-dom", page.as_uri()], capture_output=True, timeout=240).stdout.decode("utf-8")
    return json.loads(html.unescape(re.search(r'<pre id="out">(.*?)</pre>', shown, re.S)[1]))


@unittest.skipUnless(shutil.which("node") or browser(), "needs Node or a browser")
class MapMaker(unittest.TestCase):
    def test_maps_by_the_hundred(self):
        found = run(LOOK)
        self.assertEqual(found["wrong"], [])
        count = found["count"]
        self.assertGreater(count["maps"], 90)
        self.assertGreater(count["boards"], 200)
        self.assertLess(count["hidden"], count["boards"] * .03)
        self.assertLess(count["lone"], 6)                      # races without a mountain that were to have one
        self.assertGreater(count["leaps"], 50)
        self.assertGreater(count["builds"], 60)
        self.assertGreater(count["launches"], 15)
        self.assertLess(count["decks"], 3)                      # with no drop under them


TOWER = r"""
const M = MapMaker, wrong = [], count = {courses: 0, full: 0, pieces: {}};
for (const [k, setting] of Object.keys(M.SETTINGS).entries()) for (const [i, narrow] of [0, 45, 70, 100].entries()) for (const steps of [3, 6, 12]) {
  const m = M.plan({mode: "tower", setting, narrow, steps, jumps: [20, 90, 60][(i + k) % 3], land: 5 * k + i + 1, route: 9 * k + 3 * i + steps, scenery: 2, trees: 30});
  const tag = [setting, narrow, steps].join(" "), bad = (what, v) => wrong.push(tag + ": " + what + " " + v), c = m.challenge, g = m.gates, b = m.builds;
  count.courses++; if (g.length === steps + 1) count.full++;
  if (g.length < 3) bad("only", g.length);
  if (!/ramp/.test(b[0].model) || !/goal/.test(b[b.length - 1].model)) bad("ends", b[0].model + b[b.length - 1].model);
  if (!(c.type === "tower" && c.medals[0] < c.medals[1] && c.medals[1] < c.medals[2] && c.medals[2] < c.time)) bad("times", c.medals + " " + c.time);
  if (Math.abs(m.height(b[0].x, b[0].z) - b[0].y) > 0.9) bad("the ramp is off the ground by", m.height(b[0].x, b[0].z) - b[0].y);
  if (Math.abs(m.height(m.start.x, m.start.z) - b[0].y) > 1.2) bad("the start is off", m.height(m.start.x, m.start.z));
  b.forEach((p, n) => {
    count.pieces[p.model] = (count.pieces[p.model] || 0) + 1;
    const s = Math.sin(p.turn), q = Math.cos(p.turn), end = [p.x + q * p.to[0] + s * p.to[1], p.z - s * p.to[0] + q * p.to[1], p.y + p.to[2]], next = b[n + 1];
    if (next && Math.hypot(next.x - end[0], next.z - end[1], next.y - end[2]) > 0.01) bad("a break after piece", n);
    if (n && m.height(end[0], end[1]) > p.y - 6) bad("ground too near piece", n);
    if (/gap/.test(p.model) && !/platform|wide run/.test(b[n - 1].model)) bad("no run-up", b[n - 1].model);
  });
  if (steps > 5 && m.choices.jumps === 90 && !b.some(p => /gap/.test(p.model))) bad("no gaps", "");
  if (Math.max(...b.map(p => p.y)) - b[0].y > 42) bad("higher than its posts", "");
  if (g.some((q, n) => n && !b.some(p => /platform|goal/.test(p.model) && Math.hypot(p.x - q.x, p.z - q.z) < 13 && Math.abs(p.y - q.y) < 0.1))) bad("a checkpoint off its platform", "");
}
"""

DARE = r"""
const M = MapMaker, wrong = [], count = {courses: 0, jumps: 0};
for (const mode of ["hill", "death"]) for (const [k, setting] of Object.keys(M.SETTINGS).entries()) for (const [i, twisty] of [0, 35, 70, 100].entries()) {
  const m = M.plan({mode, setting, twisty, size: i === 3 ? 4096 : 2048, peaks: [0, 50, 100][(k + i) % 3], clock: [0, 50, 100][i % 3], land: 7 * i + k + 1, route: 3 * k + i + 2, scenery: 3, trees: 10});
  const line = m.lines[0].line, c = m.challenge, g = m.gates, tag = [mode, setting, twisty].join(" "), bad = (what, v) => wrong.push(tag + ": " + what + " " + v), half = m.choices.size / 2;
  count.courses++; count.jumps += m.jumps.length;
  if (c.type !== mode || g.length < 3 || g.length > 64) bad("checkpoints", g.length);
  if (!(c.time >= 10 && c.time < 900)) bad("time", c.time);
  if (mode === "hill" ? !(c.medals[0] < c.medals[1] && c.medals[1] < c.medals[2] && c.medals[2] < c.time) : !(c.medals[0] > c.medals[1] && c.medals[1] > c.medals[2] && c.medals[2] > 0)) bad("medals", c.medals);
  if (mode === "death" && !(c.add[0] > 2 && c.add[1] > 0 && c.medals[0] < 400)) bad("seconds", c.add + " " + c.medals);
  let steep = 0;
  line.forEach((p, n) => { const q = line[n + 1]; if (q && !p.jump && !q.jump) steep = Math.max(steep, (q.y - p.y) / (q.s - p.s)); if (Math.max(Math.abs(p.x), Math.abs(p.z)) > half - 60) bad("a road out at", p.x) });
  if (steep > 0.6) bad("a climb of", steep);
  for (const [n, q] of g.entries()) {
    if (Math.abs(m.height(q.x, q.z) - q.y) > 2) bad("a checkpoint off the ground", m.height(q.x, q.z) - q.y);
    if (m.jumps.some(j => q.s > j.s && q.s < j.s + j.long) && !(mode === "hill" && n === g.length - 1)) count.air = (count.air || 0) + 1;
    if (!line.some(p => Math.hypot(p.x - q.x, p.z - q.z) < q.r)) bad("a checkpoint beside the road", n);
  }
  if (mode === "hill") {
    const top = g[g.length - 1];
    if (m.climb.tall < 60) bad("a hill of", m.climb.tall);
    if (line.some(p => !p.jump && p.y > top.y + 0.5)) bad("not the top", top.y);
  }
  if (m.objects.some(o => line.some(p => Math.hypot(p.x - o.x, p.z - o.z) < p.half))) bad("something on", "the road");
}
"""


@unittest.skipUnless(shutil.which("node") or browser(), "needs Node or a browser")
class Challenges(unittest.TestCase):
    def test_boost_pads_only_when_wanted(self):
        found = run(PADS)["count"]
        for mode in ("race", "hill", "freestyle"):
            none, some, lots, launch = found[mode]
            self.assertEqual(none, launch)              # only what a launch ramp needs
            self.assertLess(none, some)
            self.assertLess(some, lots)
        self.assertEqual(found["race"][0] + found["hill"][0], 0)
        self.assertGreater(found["freestyle"][0], 0)

    def test_hill_climbs_and_death_runs(self):
        found = run(DARE)
        self.assertEqual(found["wrong"], [])
        self.assertEqual(found["count"]["courses"], 48)
        self.assertGreater(found["count"]["jumps"], 200)
        self.assertLess(found["count"].get("air", 0), 120)     # few where riders fly over it: up to 25 m over it counts (challenges.c)


@unittest.skipUnless(shutil.which("node") or browser(), "needs Node or a browser")
class Towers(unittest.TestCase):
    def test_courses(self):
        found = run(TOWER)
        self.assertEqual(found["wrong"], [])
        self.assertGreater(found["count"]["full"], found["count"]["courses"] * .9)
        self.assertGreaterEqual(len(found["count"]["pieces"]), 15)         # every kind of piece comes up somewhere


class Watching(unittest.TestCase):
    def test_who_rode_and_who_stood_still(self):
        route = [(200 * math.cos(k * math.pi / 180), 200 * math.sin(k * math.pi / 180)) for k in range(360)]
        def at(t, rider, degrees, out=0):
            a = math.radians(degrees)
            return f"[RACE] {t}.0 {rider} {(200 + out) * math.cos(a):.1f} 1.0 {(200 + out) * math.sin(a):.1f} wheels 15"
        log = "\n".join([at(t, 1, 6 * t) for t in range(61)] + [at(t, 2, min(6 * t, 90), 10) for t in range(61)])
        rode, stood = watch_race.judge(log, route)
        self.assertAlmostEqual(rode["laps"], 1, delta=0.02)
        self.assertEqual((rode["stuck"], rode["back"], rode["off"]), ([], [], 0))
        self.assertAlmostEqual(stood["laps"], 0.25, delta=0.02)
        self.assertEqual(stood["off"], 10)
        self.assertGreater(len(stood["stuck"]), 5)


try:
    import models
    import track_editor
    DISC = track_editor.DISC if (track_editor.DISC / "Levels" / "Forest" / "Textures").is_dir() else None
except (ImportError, OSError, SystemExit):
    DISC = None


@unittest.skipUnless(DISC, "needs the disc's files")
class Textures(unittest.TestCase):
    def test_what_a_shared_model_wants_comes_along(self):
        """The fir is there for every track, its textures only for the forests: elsewhere it was made of flat boards."""
        for env, many in (("Dunes", 5), ("Forest", 0)):
            with tempfile.TemporaryDirectory() as folder:
                models.supply(DISC, Path(folder) / "none", Path(folder), env, ["cross_tree"])
                self.assertEqual(len(list(Path(folder).glob(f"Levels/{env}/Textures/Pine_*.bog"))), many)
                self.assertEqual(list(Path(folder).rglob("*.rom")), [])


if __name__ == "__main__":
    unittest.main()
