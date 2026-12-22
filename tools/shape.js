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

// Race boxes, and objects standing on the ground, in an area about to change:
// call what this returns afterwards and they ride up or down with it.
function standingIn(x0, z0, x1, z1) {
  const standing = track.boxes.filter(b => {
    const [x, , z] = b.position;
    return (b.kind === "object" || b.kind === "lamp" || ON_GROUND.includes(b.kind)) && x > x0 && x < x1 && z > z0 && z < z1;
  }).map(b => [b, groundAt(b.position[0], b.position[2])])
    .filter(([b, y]) => Number.isFinite(y) && (b.kind !== "object" || Math.abs(b.position[1] - y) < 1));
  return () => {
    for (const [b, was] of standing) {
      const now = groundAt(b.position[0], b.position[2]);
      if (Number.isFinite(now)) b.position[1] += now - was;
    }
  };
}

// Sets the ground along `line`: [{x, z, y, half, lean, berm}], y the height
// wanted in the middle, half the half width kept at it, lean the rise per metre
// towards the right of travel, berm a ridge's height on the right (+) or left
// (-) edge, fade how much of all this is done there (1 if not given). `soft` metres
// beyond the edge blend back into the ground. With `add`, y is added to the ground as it
// is instead of replacing it. `keep` is roads to leave alone: [[x, z, width], [x, z, width],
// whether it is more of the line's own road].
async function shapeAlong(line, closed, soft, {add = false, keep = []} = {}) {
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

  // how far each of those grid points is from the edge of a road to leave alone
  const clear = 5;
  for (const [a, b, own] of keep) {
    const dx = b[0] - a[0], dz = b[1] - a[1], long = dx * dx + dz * dz, wide = Math.max(a[2], b[2]) / 2 + clear;
    const c0 = Math.max(0, Math.ceil((Math.min(a[0], b[0]) - wide - g.x) / g.step)), c1 = Math.min(g.cells, Math.floor((Math.max(a[0], b[0]) + wide - g.x) / g.step));
    const r0 = Math.max(0, Math.ceil((Math.min(a[1], b[1]) - wide - g.z) / g.step)), r1 = Math.min(g.cells, Math.floor((Math.max(a[1], b[1]) + wide - g.z) / g.step));
    for (let r = r0; r <= r1; r++) for (let c = c0; c <= c1; c++) {
      const p = near.get(r * (g.cells + 1) + c);
      if (!p) continue;
      const px = g.x + c * g.step - a[0], pz = g.z + r * g.step - a[1], t = long ? Math.max(0, Math.min(1, (px * dx + pz * dz) / long)) : 0;
      const beyond = Math.hypot(px - dx * t, pz - dz * t) - (a[2] + (b[2] - a[2]) * t) / 2;
      p.free = Math.min(p.free ?? clear, beyond);
      if (own && beyond <= 0 && beyond < p.over) p.other = true;      // on the same trail, but past the stretch
    }
  }
  const ease = v => { v = Math.max(0, Math.min(1, v)); return v * v * (3 - 2 * v) };

  const xs = line.map(p => p.x), zs = line.map(p => p.z);
  const reach = Math.max(...line.map(p => p.half)) + soft + 4;
  const carry = standingIn(Math.min(...xs) - reach, Math.min(...zs) - reach, Math.max(...xs) + reach, Math.max(...zs) + reach);

  let changed = 0;
  for (const p of near.values()) {
    const mix = k => (p.a[k] || 0) + ((p.b[k] || 0) - (p.a[k] || 0)) * p.t;
    const now = g.get(p.c, p.r);
    if (now === null) continue;
    // done in part near the ends of a stretch, and beside a road that is to stay (all of it on the line's own)
    let part = (p.a.fade ?? 1) + ((p.b.fade ?? 1) - (p.a.fade ?? 1)) * p.t;
    if (p.free !== undefined) part *= 1 - (1 - ease(p.free / clear)) * ease(p.over / 2);
    if (part <= 0 || p.other) continue;
    const weight = (p.over <= 0 ? 1 : ease(1 - p.over / soft)) * part;
    const target = (add ? now : 0) + mix("y") + mix("lean") * Math.max(-p.half, Math.min(p.half, p.offset));
    let height = now + (target - now) * weight;
    const berm = mix("berm");
    if (berm) {                                  // a ridge 8 m across, on the edge
      const from = Math.abs(p.offset - Math.sign(berm) * p.half);
      if (from < 4) height += part * Math.abs(berm) * Math.cos(from / 4 * Math.PI / 2) ** 2;
    }
    if (Math.abs(height - now) > 0.001) { g.set(p.c, p.r, height); changed++ }
  }
  carry();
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
// Which part of a trail to shape: [from, to] places in its curve, `to` past the end of
// the list where a route's stretch runs over its first point; null for all of it.
// "stretch" is from the point in hand to the one Shift+clicked, the way the trail runs;
// "point" from the point before the one in hand to the one after.
function trailSpan(trail, pick, scope) {
  const count = trail.points.length, loop = !!trail.route && count >= 3;
  if (scope === "all" || count < 2 || !pick) return null;
  let from = pick.point, to = pick.to;
  if (scope === "stretch") {
    if (to === undefined || to === from || !trail.points[to]) return null;
    if (!loop && to < from) [from, to] = [to, from];
  } else if (loop) [from, to] = [(from + count - 1) % count, (from + 1) % count];
  else [from, to] = [Math.max(0, from - 1), Math.min(count - 1, from + 1)];
  const marks = Roads.marks(trail), whole = marks[marks.length - 1];
  return [marks[from], marks[to] + (loop && to <= from ? whole : 0)];
}

// `span` as trailSpan gives it. Only that part of the ground is changed: the shaping
// comes in over the first `ends` metres and goes out over the last, and the rest of the
// trail, and other trails, keep the ground they have. `bumps` leaves jumps and bumps in.
async function shapeTrail(trail, {raise, bank, berm, soft, span = null, ends = 12, bumps = false}) {
  if (!trail || trail.points.length < 2) return say("Pick a trail with two or more points first.");
  const curve = Roads.curve(trail), closed = !!trail.route && trail.points.length >= 3, count = curve.length - (closed ? 1 : 0);
  if (span && closed && span[1] - span[0] >= count) span = null;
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
  const [first, last] = span || [0, curve.length - 1], along = [0], line = [];
  for (let n = first; n <= last; n++) {
    const i = at(n), p = curve[i], k = smooth(turns, i);
    if (n > first) along.push(along[along.length - 1] + Math.hypot(p[0] - curve[at(n - 1)][0], p[1] - curve[at(n - 1)][1]));
    // right of travel is inside a corner that turns right, so it goes down
    line.push({x: p[0], z: p[1], half: p[2] / 2, y: (bumps ? 0 : smooth(ground, i)) + raise,
      lean: -k * Math.tan(bank * Math.PI / 180), berm: Math.abs(k) > 0.15 ? -k * berm : 0});
  }
  const keep = [], length = along[along.length - 1];
  if (span) {
    const reach = Math.max(0.01, Math.min(ends, length * 0.4)), ease = v => { v = Math.max(0, Math.min(1, v)); return v * v * (3 - 2 * v) };
    line.forEach((p, n) => {                       // a trail's own two ends have nothing after them to meet
      p.fade = Math.min(!closed && first === 0 ? 1 : ease(along[n] / reach), !closed && last === count - 1 ? 1 : ease((length - along[n]) / reach));
    });
    for (let n = 0; n + 1 < curve.length; n++)
      if (!(n >= first && n < last || closed && n + count >= first && n + count < last)) keep.push([curve[n], curve[n + 1], true]);
    for (const other of trails()) if (other !== trail && other.points.length > 1) {
      const c = Roads.curve(other);
      for (let n = 0; n + 1 < c.length; n++) keep.push([c[n], c[n + 1]]);
    }
  }
  await shapeStep(() => shapeAlong(line, closed && !span, soft, {add: bumps, keep}));
  say(`${span ? `${Math.round(length)} m of the trail` : "The whole trail"} shaped. Ctrl+Z takes it back.`);
  return true;
}

// ---- jump stamps ---------------------------------------------------------------
// Each is a height added to the ground along the way it is ridden, so it sits on
// slopes and banks as they are. (The ground has a height every 2 m: lips come
// out a little rounded.)
const JUMPS = {
  kicker: {name: "Kicker", height: 2.5, length: 14, width: 10},
  tabletop: {name: "Tabletop", height: 3, length: 32, width: 12},
  double: {name: "Double", height: 3, length: 40, width: 12},
  whoops: {name: "Whoops", height: 1, length: 48, width: 12},
};
const jump = {kind: "kicker", ...JUMPS.kicker};

// how long it is altogether, and its height `u` metres in
function jumpShape() {
  const H = jump.height, L = jump.length, rise = t => H * t ** 1.5;
  if (jump.kind === "kicker") {
    const back = Math.max(4, H * 1.2);
    return {total: L + back, at: u => u <= L ? rise(u / L) : H * (1 - (u - L) / back)};
  }
  if (jump.kind === "tabletop")
    return {total: L, at: u => u < L * 0.3 ? rise(u / (L * 0.3)) : u <= L * 0.65 ? H : H * (L - u) / (L * 0.35)};
  if (jump.kind === "double") {                   // a lip, a gap, a landing
    const lip = L * 0.3, back = L * 0.1, land = L * 0.62, top = L * 0.7;
    return {total: L, at: u => u <= lip ? rise(u / lip) : u < lip + back ? H * (1 - (u - lip) / back) :
      u < land ? 0 : u <= top ? H * (u - land) / (top - land) : H * (L - u) / (L - top)};
  }
  const count = Math.max(1, Math.round(L / Math.max(8, H * 7)));
  return {total: L, at: u => H * Math.sin(Math.PI * count * u / L) ** 2};
}

// how much of the height is left `v` metres to the side of the middle
function jumpSide(v) {
  const past = (Math.abs(v) - jump.width / 2) / Math.max(3, jump.height * 1.5);
  const t = Math.max(0, Math.min(1, 1 - past));
  return t * t * (3 - 2 * t);
}

// stamps the chosen jump starting at `from`, ridden towards `way` ([x, z], length 1)
async function stampJump(from, way) {
  const shape = jumpShape(), [dx, dz] = way, reach = jump.width / 2 + Math.max(3, jump.height * 1.5);
  const corners = [[0, -reach], [0, reach], [shape.total, -reach], [shape.total, reach]]
    .map(([u, v]) => [from[0] + dx * u + dz * v, from[2] + dz * u - dx * v]);
  const box = [Math.min(...corners.map(c => c[0])), Math.min(...corners.map(c => c[1])),
    Math.max(...corners.map(c => c[0])), Math.max(...corners.map(c => c[1]))];
  await shapeStep(async () => {
    const g = groundGrid();
    await g.load([box]);
    const carry = standingIn(...box);
    const c1 = Math.min(g.cells, Math.floor((box[2] - g.x) / g.step)), r1 = Math.min(g.cells, Math.floor((box[3] - g.z) / g.step));
    for (let r = Math.max(0, Math.ceil((box[1] - g.z) / g.step)); r <= r1; r++)
      for (let c = Math.max(0, Math.ceil((box[0] - g.x) / g.step)); c <= c1; c++) {
        const px = g.x + c * g.step - from[0], pz = g.z + r * g.step - from[2];
        const u = px * dx + pz * dz, v = px * dz - pz * dx;
        if (u < 0 || u > shape.total) continue;
        const add = shape.at(u) * jumpSide(v), now = g.get(c, r);
        if (add > 0.001 && now !== null) g.set(c, r, now + add);
      }
    carry();
  });
  say(`${JUMPS[jump.kind].name} stamped. Ctrl+Z takes it back.`);
}

function showJump() {
  const $j = id => document.querySelector("#" + id);
  const el = $j("jumpkinds"); el.textContent = "";
  for (const [kind, j] of Object.entries(JUMPS)) {
    const b = document.createElement("button");
    b.textContent = j.name; b.className = kind === jump.kind ? "on" : "";
    b.onclick = () => { Object.assign(jump, {kind}, j); showJump(); View3D.redraw() };
    el.append(b);
  }
  for (const [id, key] of [["jheight", "height"], ["jlength", "length"], ["jwidth", "width"]]) {
    $j(id).value = jump[key]; $j(id).nextElementSibling.textContent = jump[key];
    $j(id).oninput = () => { jump[key] = +$j(id).value; $j(id).nextElementSibling.textContent = jump[key]; View3D.redraw() };
  }
}
