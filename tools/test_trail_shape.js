// Run by test_trail_shape.py: shape.js and roads.js on a made-up 1024 m ground.
"use strict";
const fs = require("fs"), vm = require("vm"), assert = require("assert"), path = require("path");
const CELLS = 128, SIDE = CELLS + 1, STEP = 8;
const page = {console, structuredClone, say() {}, remember() { page.past.push({}) }, past: [], dirty: false,
  View3D: {groundChanged() {}, redraw() {}}, showBox() {}, redraw() {}, ON_GROUND: [], track: null, list: []};
page.trails = () => page.list;
page.groundAt = (x, z) => {
  const h = page.track.terrain.heights, u = Math.min(CELLS - 1e-9, Math.max(0, x / STEP)), v = Math.min(CELLS - 1e-9, Math.max(0, z / STEP)), c = u | 0, r = v | 0, a = u - c, b = v - r;
  return (h[r * SIDE + c] * (1 - a) + h[r * SIDE + c + 1] * a) * (1 - b) + (h[(r + 1) * SIDE + c] * (1 - a) + h[(r + 1) * SIDE + c + 1] * a) * b;
};
vm.createContext(page);
for (const f of ["roads.js", "shape.js"]) vm.runInContext(fs.readFileSync(path.join(__dirname, f), "utf8") + (f === "roads.js" ? "\nthis.Roads = Roads;" : ""), page);

const bumpy = (x, z) => 20 + 2 * Math.sin(x / 13) + 2 * Math.cos(z / 17);
function fresh(f = bumpy) {
  const heights = [];
  for (let r = 0; r < SIDE; r++) for (let c = 0; c < SIDE; c++) heights.push(f(c * STEP, r * STEP));
  page.track = {terrain: {x: 0, z: 0, size: CELLS * STEP, heights}, boxes: []};
}
const loop = {kind: "dirt", width: 24, route: true, points: [[200, 200], [500, 160], [820, 200], [860, 500], [820, 820], [500, 860], [200, 820], [160, 500]]};
const how = {raise: 3, bank: 15, berm: 2, soft: 16, ends: 30};
const changed = before => { const out = []; page.track.terrain.heights.forEach((h, n) => { if (h !== before[n]) out.push([(n % SIDE) * STEP, (n / SIDE | 0) * STEP, h - before[n]]) }); return out };
const near = (x, z, segments, extra) => segments.some(([p, q]) => {
  const dx = q[0] - p[0], dz = q[1] - p[1], long = dx * dx + dz * dz;
  const t = long ? Math.max(0, Math.min(1, ((x - p[0]) * dx + (z - p[1]) * dz) / long)) : 0;
  return Math.hypot(x - p[0] - dx * t, z - p[1] - dz * t) <= p[2] / 2 + extra;
});

(async () => {
  page.list = [loop];
  const curve = page.Roads.curve(loop), marks = page.Roads.marks(loop), count = curve.length - 1;
  marks.forEach((m, i) => assert.ok(Math.hypot(curve[m][0] - loop.points[i % 8][0], curve[m][1] - loop.points[i % 8][1]) < 1e-9, "mark " + i));

  // one corner: only ground by that part changes, all along it, and the middle is raised
  for (const pick of [{point: 2}, {point: 0}, {point: 6, to: 1}]) {        // the last two run over the first point
    fresh(); const before = page.track.terrain.heights.slice(), scope = pick.to === undefined ? "point" : "stretch";
    const span = page.trailSpan(loop, pick, scope), part = [], rest = [];
    for (let n = 0; n < count; n++) (n >= span[0] && n < span[1] || n + count >= span[0] && n + count < span[1] ? part : rest).push([curve[n], curve[n + 1]]);
    await page.shapeTrail(loop, {...how, span});
    const did = changed(before);
    assert.ok(did.length > 50);
    for (const [x, z, by] of did) {
      assert.ok(near(x, z, part, 17), `${x}, ${z} is not by the part`);
      assert.ok(near(x, z, part, 0) || !near(x, z, rest, 0) || Math.abs(by) < 0.1, `${x}, ${z} is on the rest of the trail: ${by}`);
    }
    // no step where it begins and ends
    for (const n of span) for (const [x, z, by] of did) assert.ok(Math.hypot(x - curve[n % count][0], z - curve[n % count][1]) > 9 || Math.abs(by) < 1, "a step at the end");
  }

  // bumps kept: a jump on the road is still there, moved up by exactly Raise
  fresh((x, z) => x > 480 && x < 520 && z < 240 ? 26 : 20);
  const flat = page.track.terrain.heights.slice();
  await page.shapeTrail(loop, {...how, bank: 0, berm: 0, bumps: true, span: page.trailSpan(loop, {point: 1}, "point")});
  const at = (x, z) => page.track.terrain.heights[z / STEP * SIDE + x / STEP] - flat[z / STEP * SIDE + x / STEP];
  assert.ok(Math.abs(at(496, 160) - 3) < 1e-9 && Math.abs(at(440, 168) - 3) < 1e-9, "the jump moved with the road");
  fresh((x, z) => x > 480 && x < 520 && z < 240 ? 26 : 20);
  await page.shapeTrail(loop, {...how, raise: 0, bank: 0, berm: 0, span: page.trailSpan(loop, {point: 1}, "point")});
  assert.ok(at(496, 160) < -1, "without it the jump is levelled");

  // another trail close by, and another leg of the same one, keep their ground
  const hairpin = {kind: "dirt", width: 16, points: [[100, 400], [500, 400], [900, 400], [900, 432], [500, 432], [100, 432]]};
  const other = {kind: "mud", width: 16, points: [[300, 368], [700, 368]]};
  page.list = [hairpin, other];
  fresh(); const kept = page.track.terrain.heights.slice();
  await page.shapeTrail(hairpin, {...how, soft: 60, span: page.trailSpan(hairpin, {point: 1, to: 0}, "stretch")});
  for (const [x, z] of changed(kept)) assert.ok(!(z === 432 && x >= 100 && x <= 900 || z === 368 && x >= 300 && x <= 700), `the road beside it changed at ${x}, ${z}`);
  assert.ok(changed(kept).some(([, z]) => z === 400));

  // all of it still does all of it
  page.list = [loop]; fresh(); const all = page.track.terrain.heights.slice();
  await page.shapeTrail(loop, {...how, span: page.trailSpan(loop, {point: 1}, "all")});
  for (const p of loop.points) assert.ok(changed(all).some(([x, z]) => Math.hypot(x - p[0], z - p[1]) < 12));
  console.log("ok");
})().catch(err => { console.error(err); process.exit(1) });
