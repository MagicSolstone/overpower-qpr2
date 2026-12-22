// Run by test_trail_shape.py: the height view's sums (profile.js) on a made-up 256 m ground.
"use strict";
const fs = require("fs"), vm = require("vm"), assert = require("assert"), path = require("path");
const CELLS = 128, SIDE = CELLS + 1, STEP = 2;
const page = {console, structuredClone, say() {}, remember() { page.past.push({}) }, past: [], dirty: false,
  View3D: {groundChanged() {}, redraw() {}}, showBox() {}, redraw() {}, ON_GROUND: ["checkpoint"], track: null, list: []};
page.trails = () => page.list;
page.groundAt = (x, z) => {
  const h = page.track.terrain.heights, u = Math.min(CELLS - 1e-9, Math.max(0, x / STEP)), v = Math.min(CELLS - 1e-9, Math.max(0, z / STEP)), c = u | 0, r = v | 0, a = u - c, b = v - r;
  return (h[r * SIDE + c] * (1 - a) + h[r * SIDE + c + 1] * a) * (1 - b) + (h[(r + 1) * SIDE + c] * (1 - a) + h[(r + 1) * SIDE + c + 1] * a) * b;
};
vm.createContext(page);
for (const f of ["roads.js", "shape.js", "profile.js"]) vm.runInContext(fs.readFileSync(path.join(__dirname, f), "utf8")
  + ({"roads.js": "\nthis.Roads = Roads;", "profile.js": "\nthis.Profile = Profile;"}[f] || ""), page);
const P = page.Profile;
function fresh(f) {
  const heights = [];
  for (let r = 0; r < SIDE; r++) for (let c = 0; c < SIDE; c++) heights.push(f(c * STEP, r * STEP));
  page.track = {terrain: {x: 0, z: 0, size: CELLS * STEP, heights}, boxes: []};
}
const close = (a, b, by, why) => assert.ok(Math.abs(a - b) <= by, `${why}: ${a}, not ${b}`);
const ground = (x, z) => page.groundAt(x, z);

(async () => {
  const straight = {kind: "dirt", width: 10, points: [[20, 100], [120, 100], [220, 100]]};
  const hills = (x, z) => 20 + 2 * Math.sin(x / 9) + (z - 100) * 0.1;          // bumps, and a bank from side to side
  page.list = [straight];

  // the row of places
  fresh(hills);
  let p = P.measure(straight);
  close(p.length, 200, 0.01, "length"); close(p.marks[1], 100, 0.01, "the middle point"); assert.equal(p.count, 101); close(p.y[50], hills(120, 100), 0.05, "height");

  // a pull: the wanted rise at the pointer, nothing beyond the reach, the bank kept
  await P.shape(straight, p, P.pulled(p, 100, 5, 30, "round", null), {soft: 6});
  close(ground(120, 100) - hills(120, 100), 5, 0.1, "pulled up"); close(ground(120, 104) - ground(120, 100), 0.4, 0.05, "the bank stays");
  close(ground(88, 100), hills(88, 100), 0.06, "beyond the reach"); close(ground(152, 100), hills(152, 100), 0.06, "beyond the reach");
  close(ground(120, 114), hills(120, 114), 0.01, "beside the trail"); assert.equal(page.past.length, 1, "one step to take back");
  close(P.measure(straight).y[50], p.y[50] + 5, 0.1, "and it reads back what was asked");

  // each kind: full height at the pointer, down to nothing at the reach; a kicker drops off after it
  for (const [kind, k] of Object.entries(P.PULLS)) { close(k.at(0), 1, 1e-9, kind); close(k.at(-1), 0, 1e-9, kind); close(k.at(1), 0, 1e-9, kind) }
  assert.ok(P.PULLS.kicker.at(-0.5) > 0.3 && P.PULLS.kicker.at(0.3) === 0);

  // an even slope between two places, what is outside kept
  fresh(hills); p = P.measure(straight);
  await P.shape(straight, p, P.straightened(p, [40, 160], "even"));
  const a = hills(60, 100), b = hills(180, 100);
  for (let x = 60; x <= 180; x += 10) close(ground(x, 100), a + (b - a) * (x - 60) / 120, 0.12, "even at " + x);
  close(ground(50, 100), hills(50, 100), 0.05, "before it"); close(ground(100, 104) - ground(100, 100), 0.4, 0.05, "banked still");
  // and flat from side to side when asked
  fresh(hills); p = P.measure(straight);
  await P.shape(straight, p, P.straightened(p, [40, 160], "even"), {flat: true});
  close(ground(110, 104) - ground(110, 96), 0, 0.02, "flat across");

  // smooth takes bumps out, not the ends; level is level, with ramps that are no steps
  fresh((x, z) => hills(x, z) + Math.sin(x / 2.5)); p = P.measure(straight);
  const rough = y => y.slice(25, 75).reduce((s, v, i, l) => i ? s + Math.abs(v - l[i - 1]) : 0, 0), was = rough(p.y);
  await P.shape(straight, p, P.straightened(p, [20, 180], "smooth"));
  assert.ok(rough(P.measure(straight).y) < was * 0.75, "smoother");
  fresh(x => x * 0.1); p = P.measure(straight);
  await P.shape(straight, p, P.straightened(p, [80, 120], "level"));
  const flat = P.measure(straight).y;
  for (let i = 41; i < 60; i++) close(flat[i], 12, 0.1, "level");
  for (let i = 1; i < flat.length; i++) assert.ok(Math.abs(flat[i] - flat[i - 1]) < 1, "a step at place " + i);

  // drawn: the line asked for, met softly at both ends
  fresh(() => 10); p = P.measure(straight);
  const wanted = new Map(); for (let i = 30; i <= 60; i++) wanted.set(i, 10 + 4 * Math.sin((i - 30) / 30 * Math.PI));
  await P.shape(straight, p, P.drawn(p, wanted));
  const now = P.measure(straight).y; close(now[45], 14, 0.15, "drawn"); close(now[20], 10, 0.01, "not drawn");

  // a race route: a pull over its first point goes round the end; both sides of the seam rise alike
  const loop = {kind: "dirt", width: 10, route: true, points: [[60, 60], [200, 60], [200, 200], [60, 200]]};
  page.list = [loop]; fresh(() => 10); p = P.measure(loop);
  assert.ok(p.closed);
  await P.shape(loop, p, P.pulled(p, p.length - 1, 4, 30, "round", null));
  const ring = P.measure(loop).y; close(ring[ring.length - 1], 14, 0.25, "before the seam"); close(ring[1], 14, 0.4, "after it"); close(ring[ring.length >> 1], 10, 0.01, "the far side");
  // and all of it at once
  fresh(() => 10); p = P.measure(loop);
  await P.shape(loop, p, P.pulled(p, 0, 3, 30, "round", [0, p.length - p.step]));
  for (const y of P.measure(loop).y) close(y, 13, 0.02, "the whole route");

  // another trail close by keeps its ground, and what stands on the road rides up with it
  const other = {kind: "mud", width: 6, points: [[20, 112], [220, 112]]};
  page.list = [straight, other]; fresh(() => 10); p = P.measure(straight);
  page.track.boxes = [{kind: "checkpoint", position: [120, 14, 100]}];
  await P.shape(straight, p, P.pulled(p, 100, 6, 40, "flat", null), {soft: 40});
  close(ground(120, 112), 10, 0.01, "the other trail"); close(page.track.boxes[0].position[1], 20, 0.1, "the checkpoint");

  // nothing asked, nothing done
  const steps = page.past.length; assert.equal(await P.shape(straight, p, new Array(p.count).fill(0)), 0); assert.equal(page.past.length, steps);
  console.log("ok");
})().catch(err => { console.error(err); process.exit(1) });
