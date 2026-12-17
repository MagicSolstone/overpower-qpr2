// Shaping the ground along a line: the Slope tool (two clicks) and "shape the
// ground" under a trail. Both use the page's own track, so this is loaded beside
// it, not alone.
"use strict";

// The ground as a grid of heights in metres, for either kind of map. load() must
// have finished for a box before its points are read or set.
function groundGrid() {
  const t = track.terrain;
  if (t.tiled) return Tiled.grid();
  const cells = 128, step = t.size / cells;
  return {x: t.x, z: t.z, step, cells, load: async () => {},
    get: (c, r) => t.heights[r * (cells + 1) + c],
    set: (c, r, h) => { t.heights[r * (cells + 1) + c] = h }};
}

// Sets the ground along `line`: [{x, z, y, half, lean, berm}], y the height
// wanted in the middle, half the half width kept at it, lean the rise per metre
// towards the right of travel, berm a ridge's height on the right (+) or left
// (-) edge. `soft` metres beyond the edge blend back into the ground.
async function shapeAlong(line, closed, soft) {
  const g = groundGrid(), boxes = [];
  for (let i = 0; i + 1 < line.length; i++) {
    const a = line[i], b = line[i + 1];
    const reach = Math.max(a.half, b.half) + Math.max(soft, a.berm || b.berm ? 4 : 0);
    boxes.push([Math.min(a.x, b.x) - reach, Math.min(a.z, b.z) - reach, Math.max(a.x, b.x) + reach, Math.max(a.z, b.z) + reach]);
  }
  await g.load(boxes);

  const near = new Map();                       // grid point -> the closest part of the line
  boxes.forEach(([x0, z0, x1, z1], i) => {
    const a = line[i], b = line[i + 1], dx = b.x - a.x, dz = b.z - a.z, long = Math.hypot(dx, dz);
    if (long < 0.01) return;
    const c1 = Math.min(g.cells, Math.floor((x1 - g.x) / g.step)), r1 = Math.min(g.cells, Math.floor((z1 - g.z) / g.step));
    for (let r = Math.max(0, Math.ceil((z0 - g.z) / g.step)); r <= r1; r++)
      for (let c = Math.max(0, Math.ceil((x0 - g.x) / g.step)); c <= c1; c++) {
        const px = g.x + c * g.step - a.x, pz = g.z + r * g.step - a.z;
        const u = (px * dx + pz * dz) / (long * long), t = Math.max(0, Math.min(1, u));
        const half = a.half + (b.half - a.half) * t;
        const offset = (px * dz - pz * dx) / long;                       // to the right of travel
        let away = Math.hypot(px - dx * t, pz - dz * t);
        // an open line ends square: past it the blend starts at once
        const past = !closed && i === 0 && u < 0 ? -u * long : !closed && i === line.length - 2 && u > 1 ? (u - 1) * long : 0;
        if (past) away = Math.max(Math.abs(offset), half + past);
        const key = r * (g.cells + 1) + c, was = near.get(key);
        if (!was || away - half < was.over) near.set(key, {c, r, over: away - half, half, offset, a, b, t});
      }
  });

  // what stands on the ground here rides up and down with it
  const at = p => groundAt(p[0], p[2]);
  const xs = line.map(p => p.x), zs = line.map(p => p.z);
  const reach = Math.max(...line.map(p => p.half)) + soft + 4;
  const standing = track.boxes.filter(b => {
    const [x, , z] = b.position;
    if (b.kind !== "object" && !ON_GROUND.includes(b.kind)) return false;
    return x > Math.min(...xs) - reach && x < Math.max(...xs) + reach && z > Math.min(...zs) - reach && z < Math.max(...zs) + reach;
  }).map(b => [b, at(b.position)]).filter(([b, y]) => Number.isFinite(y) && (b.kind !== "object" || Math.abs(b.position[1] - y) < 1));

  let changed = 0;
  for (const p of near.values()) {
    const mix = k => (p.a[k] || 0) + ((p.b[k] || 0) - (p.a[k] || 0)) * p.t;
    const now = g.get(p.c, p.r);
    if (now === null) continue;
    let weight = p.over <= 0 ? 1 : p.over >= soft ? 0 : 1 - p.over / soft;
    weight = weight * weight * (3 - 2 * weight);
    const target = mix("y") + mix("lean") * Math.max(-p.half, Math.min(p.half, p.offset));
    let height = now + (target - now) * weight;
    const berm = mix("berm");
    if (berm) {                                  // a ridge 8 m across, on the edge
      const from = Math.abs(p.offset - Math.sign(berm) * p.half);
      if (from < 4) height += Math.abs(berm) * Math.cos(from / 4 * Math.PI / 2) ** 2;
    }
    if (Math.abs(height - now) > 0.001) { g.set(p.c, p.r, height); changed++ }
  }
  for (const [b, was] of standing) {
    const now = at(b.position);
    if (Number.isFinite(now)) b.position[1] += now - was;
  }
  return changed;
}

// runs a shaping as one undo step
async function shapeStep(work) {
  remember();
  if (track.terrain.tiled) { past[past.length - 1].tiles = new Map(); Tiled.record(past[past.length - 1].tiles) }
  else track.terrainChanged = true;
  dirty = true;
  const changed = await work();
  View3D.groundChanged(); showBox(); redraw();
  return changed;
}

// ---- the slope tool ----------------------------------------------------------
const slope = {from: null, to: null, width: 20, soft: 12};

function slopeClick(at) {
  if (!slope.from || slope.to) { slope.from = [...at]; slope.to = null }
  else slope.to = [...at];
  showSlope();
  say(slope.to ? "Set the two heights, then Make the slope (Enter)." : "Now click where the slope ends.");
}

function showSlope() {
  const $s = id => document.querySelector("#" + id);
  for (const [id, end] of [["slfrom", slope.from], ["slto", slope.to]]) {
    $s(id).value = end ? +end[1].toFixed(1) : "";
    $s(id).disabled = !end;
    $s(id).onchange = () => { if (end && Number.isFinite(+$s(id).value)) { end[1] = +$s(id).value; showSlope(); View3D.redraw() } };
  }
  for (const [id, key] of [["slwidth", "width"], ["slsoft", "soft"]]) {
    $s(id).value = slope[key]; $s(id).nextElementSibling.textContent = slope[key];
    $s(id).oninput = () => { slope[key] = +$s(id).value; $s(id).nextElementSibling.textContent = slope[key]; View3D.redraw() };
  }
  const long = slope.to ? Math.hypot(slope.to[0] - slope.from[0], slope.to[2] - slope.from[2]) : 0;
  $s("slinfo").textContent = long ? `${Math.round(long)} m long, ${(100 * (slope.to[1] - slope.from[1]) / long).toFixed(0)}% grade.` : "";
  $s("slmake").disabled = !slope.to;
}

async function makeSlope() {
  const {from, to} = slope;
  if (!from || !to) return say("Click where the slope starts and where it ends first.");
  const long = Math.hypot(to[0] - from[0], to[2] - from[2]);
  if (long < 4) return say("The two ends are too close together.");
  const parts = Math.ceil(long / 8), line = [];
  for (let i = 0; i <= parts; i++) {
    const t = i / parts;
    line.push({x: from[0] + (to[0] - from[0]) * t, z: from[2] + (to[2] - from[2]) * t,
      y: from[1] + (to[1] - from[1]) * t, half: slope.width / 2});
  }
  await shapeStep(() => shapeAlong(line, false, slope.soft));
  say("Slope made. Ctrl+Z takes it back.");
}

// ---- the ground under a trail --------------------------------------------------
async function shapeTrail(trail, {raise, bank, berm, soft}) {
  if (!trail || trail.points.length < 2) return say("Pick a trail with two or more points first.");
  const curve = Roads.curve(trail), closed = !!trail.route, count = curve.length - (closed ? 1 : 0);
  await groundGrid().load(curve.map(p => [p[0], p[1], p[0], p[1]]));
  const at = i => closed ? (i % count + count) % count : Math.max(0, Math.min(count - 1, i));
  const ground = curve.slice(0, count).map(p => groundAt(p[0], p[1]) || 0);
  // how sharply it turns: 1 (or -1) where the corner's radius is 40 m or less
  const turns = curve.slice(0, count).map((p, i) => {
    const a = curve[at(i - 1)], b = curve[at(i + 1)];
    const before = Math.atan2(p[0] - a[0], p[1] - a[1]), after = Math.atan2(b[0] - p[0], b[1] - p[1]);
    const turned = Math.atan2(Math.sin(after - before), Math.cos(after - before));
    const long = (Math.hypot(p[0] - a[0], p[1] - a[1]) + Math.hypot(b[0] - p[0], b[1] - p[1])) / 2 || 1;
    return Math.max(-1, Math.min(1, turned / long * 40));
  });
  // bumps shorter than about 40 m are levelled out, hills stay; open ends stay put
  const smooth = (list, i) => {
    const reach = closed ? Math.min(6, count >> 2) : Math.min(6, i, count - 1 - i);
    let sum = 0;
    for (let k = -reach; k <= reach; k++) sum += list[at(i + k)];
    return sum / (2 * reach + 1);
  };
  const line = curve.map((p, n) => {
    const i = at(n), k = smooth(turns, i);
    // right of travel is inside a corner that turns right, so it goes down
    return {x: p[0], z: p[1], half: p[2] / 2, y: smooth(ground, i) + raise,
      lean: -k * Math.tan(bank * Math.PI / 180), berm: Math.abs(k) > 0.15 ? -k * berm : 0};
  });
  await shapeStep(() => shapeAlong(line, closed, soft));
  say("Ground shaped to the trail. Ctrl+Z takes it back.");
}
