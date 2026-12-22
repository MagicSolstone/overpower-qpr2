// Water and boost pads in the Studio: how they lie, their fields, and what is checked. tools/water.py writes them
// out for the game; the same numbers are there.

const WATER_OVER = 0.6;                 // how far over the ground clicked its surface is put
const WATER_LOOK = {colour: "#1d5a68", murk: 0.35};
const MOST_WATERS = 32, MOST_PADS = 128;
const PAD_WIDE = 4, PAD_LONG = 6;

const isPad = b => /^mod_(strong_)?boost_pad\.clm$/i.test(b.name);
const waterTop = b => b.position[1] + b.size[1] / 2;

function waterName() {
  const taken = new Set(track.boxes.map(b => b.name.toLowerCase()));
  for (let n = 1; ; n++) if (!taken.has("waterbox own " + n)) return "WaterBox own " + n;
}

// only its heading is kept
function levelWater(b) {
  const h = heading(b) * Math.PI / 180, c = Math.cos(h), s = Math.sin(h);
  b.rotation.splice(0, 9, c, 0, -s, 0, 1, 0, s, 0, c);
}

// Lays a pad along the ground under its ends and sides; false where there is no ground, or it stands well above it.
function settlePad(b) {
  const h = heading(b) * Math.PI / 180, fx = Math.sin(h), fz = Math.cos(h);
  const l = b.size[2] * PAD_LONG / 2, w = b.size[0] * PAD_WIDE / 2, [x, y, z] = b.position;
  const at = (on, side) => heightAt(x + fx * on + fz * side, z + fz * on - fx * side, y);
  const mid = at(0, 0), front = at(l, 0), back = at(-l, 0), right = at(0, w), left = at(0, -w);
  if ([mid, front, back, right, left].some(v => v === null || v === undefined)) return false;
  const unit = v => { const n = Math.hypot(...v); return v.map(k => k / n) };
  const cross = (p, q) => [p[1] * q[2] - p[2] * q[1], p[2] * q[0] - p[0] * q[2], p[0] * q[1] - p[1] * q[0]];
  const f = unit([fx * 2 * l, front - back, fz * 2 * l]), u = unit(cross(f, [fz * 2 * w, right - left, -fx * 2 * w]));
  b.rotation.splice(0, 9, ...cross(u, f), ...u, ...f);
  b.position[1] = Math.max(mid, (front + back) / 2, (left + right) / 2) + 0.02;
  return true;
}

// how deep the map's own water is over a point of the ground; 0 where it is dry
function waterDepth(x, y, z) {
  let deep = 0;
  for (const b of track.boxes) {
    if (b.kind !== "water") continue;
    const dx = x - b.position[0], dz = z - b.position[2], r = b.rotation;
    if (Math.abs(dx * r[0] + dz * r[2]) <= b.size[0] / 2 && Math.abs(dx * r[6] + dz * r[8]) <= b.size[2] / 2)
      deep = Math.max(deep, waterTop(b) - y);
  }
  return deep;
}

function waterFields(el, b, n) {
  field(el, "X", n(b.position[0]), v => b.position[0] = +v, "number");
  field(el, "Water level", n(waterTop(b)), v => b.position[1] = +v - b.size[1] / 2, "number");
  field(el, "Z", n(b.position[2]), v => b.position[2] = +v, "number");
  field(el, "Width", n(b.size[0]), v => b.size[0] = Math.max(1, +v), "number");
  field(el, "Length", n(b.size[2]), v => b.size[2] = Math.max(1, +v), "number");
  field(el, "Heading (degrees)", n(heading(b)), v => turn(b, +v), "number");
  const y = heightAt(b.position[0], b.position[2], b.position[1]);
  if (y !== null) {
    const p = document.createElement("label"), v = document.createElement("span");
    v.textContent = Math.max(0, waterTop(b) - y).toFixed(2) + " m"; p.append("Depth in the middle", v); el.append(p);
  }
  field(el, "Colour of all this map's water", track.water.colour, v => track.water.colour = v, "color");
  const murk = field(el, "Murky (0 clear, 100 mud)", Math.round(track.water.murk * 100),
    v => track.water.murk = Math.max(0, Math.min(100, +v)) / 100, "number");
  murk.min = 0; murk.max = 100;
  const p = document.createElement("p");
  p.textContent = "Riders splash through it, and come off where it is deeper than 1 m. It shows wherever the ground is below its level.";
  el.append(p);
}

function waterProblems(add, of) {
  const waters = of("water"), pads = track.boxes.filter(isPad);
  if (waters.length > MOST_WATERS) add("warning", `${waters.length} waters: the game draws ${MOST_WATERS}.`, waters);
  if (pads.length > MOST_PADS) add("warning", `${pads.length} boost pads: only the first ${MOST_PADS} work.`, pads);
  if (!waters.length) return;
  const deep = b => { const y = heightAt(b.position[0], b.position[2], b.position[1]); return y === null || y === undefined ? 0 : waterDepth(b.position[0], y, b.position[2]) };
  const start = [...of("grid"), ...of("start line")].filter(b => deep(b) > 0.1);
  if (start.length) add("warning", "The start is in the water.", start);
  const line = of("AI line").filter(b => deep(b) > 1);
  if (line.length) add("warning", `The driving line goes through water deeper than 1 m at ${line.length} point(s): riders come off there.`, line);
  const gates = of("checkpoint").filter(b => deep(b) > 1);
  if (gates.length) add("warning", `${gates.length} checkpoint(s) stand in water deeper than 1 m: riders come off there.`, gates);
}
