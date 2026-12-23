// Two things the Studio builds from a line or a brush stroke: a race laid out
// along a trail, and objects scattered over the ground. Both use the page's own
// track, so this is loaded beside it, not alone.
"use strict";

// ---- the race from a trail --------------------------------------------------
const courseTrail = () => isRace() ? trails().find(t => t.route && t.points.length >= 3) : null;
let coursePending = null;
// after the route trail has changed; the change and the new race are one undo step
function courseChanged() {
  clearTimeout(coursePending);
  if (courseTrail()) coursePending = setTimeout(() => layCourse().catch(err => say("The race was not laid out: " + err.message)), 150);
}

const DRUM = 1.5;                   // how much bigger than the game's own barrel
const isDrum = b => b.kind === "object" && /^oildrum\.clm$/i.test(b.name);
async function layCourse() {
  const trail = courseTrail();
  if (!trail) return say("Tick Race route on a trail with three or more points.");
  const line = Roads.curve(trail), at = [0];
  for (let i = 1; i < line.length; i++) at.push(at[i - 1] + Math.hypot(line[i][0] - line[i - 1][0], line[i][1] - line[i - 1][1]));
  const length = at[at.length - 1];
  if (length < 100) return say("The route is too short for a race: make the loop at least 100 m.");
  for (const p of line) await Tiled.ready(p[0], p[1]);
  // the spot `s` metres round the loop, `side` metres to the right of its middle
  const spot = (s, side = 0) => {
    s = (s % length + length) % length;
    let i = 1;
    while (i < line.length - 1 && at[i] < s) i++;
    const a = line[i - 1], b = line[i], t = (s - at[i - 1]) / (at[i] - at[i - 1] || 1);
    const dx = b[0] - a[0], dz = b[1] - a[1], long = Math.hypot(dx, dz) || 1, ahead = [dx / long, dz / long];
    return {x: a[0] + dx * t + ahead[1] * side, z: a[1] + dz * t - ahead[0] * side, ahead,
      width: a[2] + (b[2] - a[2]) * t, degrees: Math.atan2(ahead[0], ahead[1]) * 180 / Math.PI};
  };
  const stand = (box, place, above) => {
    box.position = [place.x, groundAt(place.x, place.z) + above, place.z];
    turn(box, place.degrees);
  };
  const of = kind => track.boxes.filter(b => b.kind === kind);
  // the smoking barrels of the race as it was laid before
  const gates = [...of("start line"), ...of("checkpoint")];
  for (const drum of track.boxes.filter(isDrum)) if (gates.some(g => {
    const dx = drum.position[0] - g.position[0], dz = drum.position[2] - g.position[2], r = g.rotation;
    return Math.abs(dx * r[6] + dz * r[8]) < 2.5 && Math.abs(dx * r[0] + dz * r[2]) < g.size[0] / 2 + 6;
  })) forget(drum);

  // the start: the line at the first point, the grid behind it in the shape it had
  const start = of("start line")[0], grid = of("grid");
  if (!start) return say("This map has no start line to move.");
  const was = [start.rotation[6], start.rotation[8]], long = Math.hypot(...was) || 1;
  const old = grid.map(g => {
    const dx = g.position[0] - start.position[0], dz = g.position[2] - start.position[2];
    return [(dx * was[0] + dz * was[1]) / long, (dx * was[1] - dz * was[0]) / long];
  });
  const spread = Math.max(0.1, ...old.map(o => Math.abs(o[1]))), narrow = Math.min(1, spot(0).width * 0.4 / spread);
  grid.forEach((g, i) => stand(g, spot(old[i][0], old[i][1] * narrow), 1.5));
  stand(start, spot(0), 10);
  start.size = [spot(0).width + 8, 30, start.size[2]];

  // As on the original tracks a smoking barrel stands at each side of every checkpoint. The smoke is the model's own.
  function drums(s, width) {
    const size = (library.get("oildrum")?.size || [1, 1, 1]).map(v => v * DRUM);
    for (const side of [-1, 1]) {
      const at = spot(s, side * (width / 2 + 2.5));
      track.boxes.push({kind: "object", model: true, name: "oildrum.clm", position: [at.x, groundAt(at.x, at.z) + 0.78 * size[0], at.z], size: [...size], rotation: [1, 0, 0, 0, 1, 0, 0, 0, 1]});
    }
  }
  drums(0, spot(0).width);

  // as many of a kind as are wanted: spare ones go, missing ones are copied
  const exactly = (kind, count) => {
    const have = of(kind);
    if (!have.length) return [];
    for (const extra of have.slice(count)) forget(extra);
    while (of(kind).length < count) copyOf(have[0]);
    return of(kind).slice(0, count);
  };
  // checkpoint 1 is the start itself; the rest about every 100 m
  const count = Math.max(3, Math.min(30, Math.round(length / 100) - 1));
  const checkpoints = exactly("checkpoint", count);
  checkpoints.forEach((c, i) => {
    // near where it falls due, off any jump or cliff: riders are put back at it, and its barrels stand level
    const due = (i + 1) * length / (count + 1), rough = s => {
      let most = 0;
      for (let k = -18; k < 18; k += 6) { const a = spot(s + k), b = spot(s + k + 6); most = Math.max(most, Math.abs(groundAt(a.x, a.z) - groundAt(b.x, b.z)) / 6) }
      return most;
    };
    let at = due, least = Infinity;
    for (let d = 0; d <= Math.min(40, length / (count + 1) * 0.35); d += 8) for (const s of d ? [due - d, due + d] : [due]) {
      const cost = Math.max(0.12, rough(s)) + d / 400;
      if (cost < least) { least = cost; at = s }
    }
    const place = spot(at);
    drums(at, place.width);
    c.name = c.name.replace(/\d+/, i + 2);
    stand(c, place, 10);
    c.size = [Math.max(16, place.width + 8), 30, c.size[2]];
  });
  track.settings.Checkpoints = [1, ...checkpoints.map((_, i) => i + 2), 1].join(",");
  // a respawn box is a wall that puts back whoever drives through it: none may
  // stand across the road, and those elsewhere are yours to keep
  const road = line.map((p, i) => [p, line[(i + 1) % line.length], p[2] / 2]);
  for (const wall of wallsAcross(road)) forget(wall);

  // the computer riders' line, keeping to the middle three quarters of the trail
  track.boxes = track.boxes.filter(b => b.kind !== "AI line");
  const points = Math.max(8, Math.round(length / 12));
  for (let i = 0; i < points; i++) {
    const place = spot(i * length / points), half = +(place.width * 0.375).toFixed(2);
    track.boxes.push(linePoint(i + 1, [place.x, groundAt(place.x, place.z), place.z], [(i + 1) % points + 1], [-half, half, 0]));
  }
  picked = null; View3D.choose([]); dirty = true; showBox(); showSettings(); redraw(); View3D.redraw();
  say(`Race laid out: ${Math.round(length)} m a lap, ${count + 1} checkpoints. Save to keep it.`);
}

// ---- the scatter brush ------------------------------------------------------
const scatter = {models: new Set(), spacing: 6, small: 80, large: 130, clear: true, erase: false};
// The game is given room for 4200 things to draw on a whole map, however far apart
// (src/decomp/object_room.c); this leaves some for riders, gates and the ground.
const MOST_OBJECTS = 4000;
// And for this many triangles of solid shape in all (SOLID_ROOM there): every object
// standing on the map has its own copy. What comes after can be driven through.
const MOST_SOLID = 90000;
const solidTriangles = b => {
  const key = b.name.slice(0, -4).toLowerCase(), m = library.get(key);
  return !m ? 0 : (track.solid || []).includes(key) ? m.made || m.triangles || 0 : m.triangles || 0;
};
const solidInAll = () => track.boxes.reduce((sum, b) => b.kind === "object" ? sum + solidTriangles(b) : sum, 0);

// how far (x, z) is inside a trail: more than 0 on it
function onTrail(x, z) {
  let inside = -1;
  for (const trail of trails()) {
    if (trail.points.length < 2) continue;
    for (const p of Roads.curve(trail)) inside = Math.max(inside, p[2] / 2 + 2 - Math.hypot(p[0] - x, p[1] - z));
  }
  return inside;
}

// one dab of the brush at a point of the ground
function scatterAt(at, erase) {
  const R = brush.radius, near = track.boxes.filter(b => b.kind === "object" &&
    Math.hypot(b.position[0] - at[0], b.position[2] - at[2]) < R + scatter.spacing);
  const mine = b => scatter.models.has(b.name.slice(0, -4));
  if (erase) {
    for (const b of near) if (mine(b) && Math.hypot(b.position[0] - at[0], b.position[2] - at[2]) <= R) { forget(b); dirty = true }
    return;
  }
  const names = [...scatter.models];
  if (!names.length) return say("Choose what to scatter first: click models in the list.");
  let count = track.boxes.filter(b => b.kind === "object").length, solid = solidInAll();
  // a few tries for each place the circle has room for
  const tries = Math.min(60, Math.ceil(3 * R * R / (scatter.spacing * scatter.spacing)));
  for (let i = 0; i < tries; i++) {
    const far = R * Math.sqrt(Math.random()), way = Math.random() * 2 * Math.PI;
    const x = at[0] + far * Math.cos(way), z = at[2] + far * Math.sin(way);
    if (near.some(b => Math.hypot(b.position[0] - x, b.position[2] - z) < scatter.spacing)) continue;
    if (scatter.clear && onTrail(x, z) > 0) continue;
    const y = track.terrain ? groundAt(x, z) : heightAt(x, z, at[1]);
    if (y === null || y === undefined) continue;
    if (count >= MOST_OBJECTS) return say(`That is ${MOST_OBJECTS} objects: the game would not show more.`);
    if (solid >= MOST_SOLID) return say("The solid objects on this map are as detailed as the game has memory for. More of them could be driven through.");
    const name = names[Math.random() * names.length | 0];
    const part = (scatter.small + Math.random() * Math.max(0, scatter.large - scatter.small)) / 100;
    const turned = Math.random() * 2 * Math.PI, c = Math.cos(turned), s = Math.sin(turned);
    const object = {kind: "object", model: true, name: name + ".clm", position: [x, y, z],
      size: (library.get(name.toLowerCase())?.size || [1, 1, 1]).map(v => v * part),
      rotation: [c, 0, -s, 0, 1, 0, s, 0, c]};
    track.boxes.push(object); near.push(object); count++; solid += solidTriangles(object); dirty = true;
  }
}

function showScatter() {
  const el = document.querySelector("#scatterchosen");
  el.textContent = el.title = scatter.models.size ? "Scattering: " + [...scatter.models].join(", ") : "Nothing chosen yet.";
  for (const [id, key] of [["sradius", null], ["sspacing", "spacing"], ["ssmall", "small"], ["slarge", "large"]]) {
    const input = document.querySelector("#" + id), value = key ? scatter[key] : brush.radius;
    input.value = value; input.nextElementSibling.textContent = value;
    input.oninput = () => { if (key) scatter[key] = +input.value; else brush.radius = +input.value;
      input.nextElementSibling.textContent = input.value; View3D.redraw() };
  }
  const clear = document.querySelector("#sclear"), erase = document.querySelector("#serase");
  clear.checked = scatter.clear; clear.onchange = () => scatter.clear = clear.checked;
  erase.checked = scatter.erase; erase.onchange = () => scatter.erase = erase.checked;
}
