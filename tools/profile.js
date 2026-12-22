// The height view: a trail seen from the side, its ground from start to end as a line
// to pull, draw or straighten. The ground is changed by shapeAlong() (shape.js), so
// this is loaded beside it, not alone. Heights and distances are in metres.
"use strict";

const Profile = (() => {
  const STEP = 2;               // between the places it knows; the ground has a height about as often
  const PULLS = {               // the height left at `u` of the reach from the pointer: before it (-) and after (+)
    round: {name: "Hill", at: u => 0.5 + 0.5 * Math.cos(Math.PI * Math.min(1, Math.abs(u)))},
    peak: {name: "Peak", at: u => Math.max(0, 1 - Math.abs(u))},
    flat: {name: "Flat top", at: u => { const v = Math.max(0, Math.min(1, (1 - Math.abs(u)) / 0.5)); return v * v * (3 - 2 * v) }},
    kicker: {name: "Kicker", at: u => u <= 0 ? Math.max(0, 1 + u) ** 1.5 : Math.max(0, 1 - 4 * u)},
  };
  const ease = v => { v = Math.max(0, Math.min(1, v)); return v * v * (3 - 2 * v) };

  // ---- the trail as a row of places ------------------------------------------------
  // {x, z, half, y: [...], count, step, length, closed, marks: how far along each point is}
  function measure(trail) {
    const curve = Roads.curve(trail), closed = !!trail.route && trail.points.length >= 3, far = [0];
    for (let i = 1; i < curve.length; i++) far.push(far[i - 1] + Math.hypot(curve[i][0] - curve[i - 1][0], curve[i][1] - curve[i - 1][1]));
    const length = far[far.length - 1], parts = Math.max(1, Math.round(length / STEP)), count = closed ? parts : parts + 1;
    const p = {x: [], z: [], half: [], y: [], count, step: length / parts, length, closed,
      marks: Roads.marks(trail).slice(0, trail.points.length).map(m => far[m])};
    for (let i = 0, n = 0; i < count; i++) {
      const d = i * p.step;
      while (n < curve.length - 2 && far[n + 1] < d) n++;
      const a = curve[n], b = curve[n + 1] || a, t = Math.max(0, Math.min(1, (d - far[n]) / (far[n + 1] - far[n] || 1)));
      p.x.push(a[0] + (b[0] - a[0]) * t); p.z.push(a[1] + (b[1] - a[1]) * t); p.half.push((a[2] + (b[2] - a[2]) * t) / 2);
    }
    read(p);
    return p;
  }
  function read(p) { p.y = p.x.map((x, i) => { const y = groundAt(x, p.z[i]); return Number.isFinite(y) ? y : null }) }
  // place i of the row; a race route goes on past its end, null beyond an open one
  const wrap = (p, i) => p.closed ? (i % p.count + p.count) % p.count : i >= 0 && i < p.count ? i : null;

  // ---- what to add at each place -----------------------------------------------------
  // the line pulled up by `by` at `from` metres; with `part` all of that goes, and the ground beyond it follows within the reach
  function pulled(p, from, by, reach, kind, part) {
    const add = new Array(p.count).fill(0), done = new Set(), [a, b] = part || [from, from];
    const first = Math.ceil((a - reach) / p.step), last = Math.floor((b + reach) / p.step);
    for (let i = first; i <= last; i++) {
      const n = wrap(p, i), d = i * p.step;
      if (n === null) continue;
      const weight = part ? (d < a ? ease(1 - (a - d) / reach) : d > b ? ease(1 - (d - b) / reach) : 1) : PULLS[kind].at((d - from) / reach);
      if (!done.has(n) || Math.abs(by * weight) > Math.abs(add[n])) add[n] = by * weight;
      done.add(n);
    }
    return add;
  }
  // a line drawn by hand, {place: height}, eased a little so that the hand does not show
  function drawn(p, heights) {
    const add = new Array(p.count).fill(0), keys = [...heights.keys()].sort((a, b) => a - b);
    for (const i of keys) {
      const n = wrap(p, i);
      if (n === null || p.y[n] === null) continue;
      let sum = 0, weight = 0;
      for (let k = -2; k <= 2; k++) { const v = heights.get(i + k); if (v !== undefined) { sum += v * (3 - Math.abs(k)); weight += 3 - Math.abs(k) } }
      add[n] = sum / weight - p.y[n];
    }
    // and meets the ground again at either end, over 6 m or more: the higher it is, the longer
    for (const [end, way] of keys.length ? [[keys[0], -1], [keys[keys.length - 1], 1]] : []) {
      const from = wrap(p, end), reach = from === null ? 0 : Math.round(Math.min(40, 6 + 3 * Math.abs(add[from])) / p.step);
      for (let k = 1; k < reach; k++) { const n = wrap(p, end + way * k); if (n !== null && from !== null && !add[n]) add[n] = add[from] * ease(1 - k / reach) }
    }
    return add;
  }
  // a part made even from end to end, level, or smoother
  function straightened(p, [a, b], how) {
    const add = new Array(p.count).fill(0), first = Math.round(a / p.step), last = Math.round(b / p.step), list = [];
    for (let i = first; i <= last; i++) { const n = wrap(p, i); if (n !== null && p.y[n] !== null) list.push([i, n]) }
    if (list.length < 3) return add;
    const from = list[0], to = list[list.length - 1], y = list.map(([, n]) => p.y[n]), mean = y.reduce((s, v) => s + v, 0) / y.length;
    let smooth = y;
    if (how === "smooth") for (let pass = 0; pass < 24; pass++)
      smooth = smooth.map((v, k) => k === 0 || k === smooth.length - 1 ? v : (smooth[k - 1] + 2 * v + smooth[k + 1]) / 4);
    list.forEach(([i, n], k) => {
      add[n] = (how === "even" ? p.y[from[1]] + (p.y[to[1]] - p.y[from[1]]) * (i - from[0]) / (to[0] - from[0]) : how === "level" ? mean : smooth[k]) - p.y[n];
    });
    if (how === "level") {                         // its ends come off the ground: ramps up to them
      const reach = Math.max(3, Math.round(Math.min(30, 6 + 4 * Math.max(Math.abs(add[from[1]]), Math.abs(add[to[1]]))) / p.step));
      for (const [[i, n], way] of [[from, -1], [to, 1]])
        for (let k = 1; k < reach; k++) { const m = wrap(p, i + way * k); if (m !== null && !add[m]) add[m] = add[n] * ease(1 - k / reach) }
    }
    return add;
  }

  // the stretches of places where something is added, each with a place of nothing at its ends: [[first, last]]
  function runs(p, add) {
    const on = i => { const n = wrap(p, i); return n !== null && Math.abs(add[n]) > 0.004 }, out = [];
    let start = 0;
    if (p.closed) { while (start < p.count && on(start)) start++; if (start === p.count) return [[0, p.count]] }
    for (let i = start; i < start + p.count; i++) {
      if (!on(i)) continue;
      const first = i;
      while (on(i + 1) && i + 1 < start + p.count) i++;
      out.push([wrap(p, first - 1) === null ? first : first - 1, wrap(p, i + 1) === null ? i : i + 1]);
    }
    return out;
  }

  // Changes the ground under the trail by `add`. Banks and what stands out to the sides stay,
  // unless `flat`: then the road is made level from side to side.
  async function shape(trail, p, add, {soft = 8, flat = false} = {}) {
    const parts = runs(p, add);
    if (!parts.length) return 0;
    await groundGrid().load(p.x.map((x, i) => [x, p.z[i], x, p.z[i]]));
    const others = [];
    for (const other of trails()) if (other !== trail && other.points.length > 1) {
      const c = Roads.curve(other);
      for (let n = 0; n + 1 < c.length; n++) others.push([c[n], c[n + 1]]);
    }
    const place = i => { const n = wrap(p, i); return [p.x[n], p.z[n], 2 * p.half[n]] };
    let changed = 0;
    await shapeStep(async () => {
      for (const [first, last] of parts) {
        const line = [], keep = [...others], whole = p.closed && last - first >= p.count;
        for (let i = first; i <= last; i++) {
          const n = wrap(p, i), y = p.y[n] ?? 0;
          line.push({x: p.x[n], z: p.z[n], half: p.half[n], y: flat ? y + add[n] : add[n],
            fade: flat && !whole ? Math.min(1, Math.min(i - first, last - i) * p.step / 6) : 1});
        }
        if (!whole) for (let n = 0; n < (p.closed ? p.count : p.count - 1); n++) {
          const inside = [n, n + p.count, n - p.count].some(i => i >= first && i < last);
          if (!inside) keep.push([place(n), place(n + 1), true]);
        }
        changed += await shapeAlong(line, whole, soft, {add: !flat, keep});
      }
    });
    return changed;
  }

  // ---- the panel ---------------------------------------------------------------------
  const el = id => document.querySelector("#" + id);
  let open = false, cv, ctx, trail = null, road = -1, p = null, sign = "", view = null, mode = "pull", kind = "round", reach = 30;
  let part = null, hover = null, drag = null, busy = false, scale = null;
  const LEFT = 46, BOTTOM = 18, TOP = 14;

  const chosen = () => { const t = tool === "road" && trailPick && trails()[trailPick.road]; return t && t.points.length > 1 ? t : null };
  const wide = () => cv.clientWidth - LEFT - 8, tall = () => cv.clientHeight - TOP - BOTTOM;
  const xOf = d => LEFT + (d - view[0]) / (view[1] - view[0]) * wide(), dOf = x => view[0] + (x - LEFT) / wide() * (view[1] - view[0]);
  const yOf = h => TOP + (scale[1] - h) / (scale[1] - scale[0]) * tall(), hOf = y => scale[1] - (y - TOP) / tall() * (scale[1] - scale[0]);
  function heightAtFar(d, add) {
    const i = d / p.step, a = wrap(p, Math.floor(i)), b = wrap(p, Math.ceil(i));
    if (a === null || b === null || p.y[a] === null || p.y[b] === null) return null;
    const y = n => p.y[n] + (add ? add[n] : 0);
    return y(a) + (y(b) - y(a)) * (i - Math.floor(i));
  }
  const grade = (d, add) => { const a = heightAtFar(d - 2, add), b = heightAtFar(d + 2, add); return a === null || b === null ? null : (b - a) / 4 };

  function fitHeights(add) {
    let low = Infinity, high = -Infinity;
    for (let i = Math.floor(view[0] / p.step); i <= Math.ceil(view[1] / p.step); i++) {
      const n = wrap(p, i); if (n === null || p.y[n] === null) continue;
      for (const y of add ? [p.y[n], p.y[n] + add[n]] : [p.y[n]]) { low = Math.min(low, y); high = Math.max(high, y) }
    }
    if (low > high) [low, high] = [0, 10];
    const room = Math.max(3, (high - low) * 0.2), least = Math.max(0, 12 - (high - low)) / 2;
    return [low - room - least, high + room + least];
  }
  function clampView() {
    const most = p.length, long = Math.max(20, Math.min(most, view[1] - view[0]));
    let from = view[0];
    if (p.closed) { const over = Math.floor(from / p.length) * p.length; from -= over; if (part) part = part.map(v => v - over) }
    else from = Math.max(0, Math.min(most - long, from));
    view = [from, from + long];
    if (part && p.closed) { while (part[1] < view[0]) part = part.map(v => v + p.length); while (part[0] > view[1]) part = part.map(v => v - p.length) }
  }

  // looks again at the trail and its ground; true when anything is not as it was
  function refresh() {
    const t = chosen();
    el("profile").style.display = open && t ? "flex" : "none";
    el("rheights").classList.toggle("on", open);
    if (!open || !t) { trail = null; sign = ""; return false }
    const next = measure(t), now = JSON.stringify([trailPick.road, trailPick.point, t.points, t.width, !!t.route]) + next.y.join();
    if (now === sign) return false;
    if (!p || road !== trailPick.road || Math.abs(next.length - p.length) > 0.01) {      // another trail, or laid otherwise
      if (!view || !p || road !== trailPick.road || view[1] - view[0] > p.length - 1) view = [0, next.length];
      part = null; road = trailPick.road;
      groundGrid().load(next.x.map((x, i) => [x, next.z[i], x, next.z[i]])).catch(err => say(err.message));
    }
    trail = t; p = next; sign = now; clampView(); showPart(); draw();
    return true;
  }

  function showPart() {
    for (const b of document.querySelectorAll("#profile [data-part]")) b.disabled = !part || busy;
    const from = part && heightAtFar(part[0]), to = part && heightAtFar(part[1]), long = part && part[1] - part[0];
    el("pfpart").textContent = part && from !== null && to !== null
      ? `${Math.round(long)} m: ${(to - from >= 0 ? "climbs " : "drops ") + Math.abs(to - from).toFixed(1)} m, ${(100 * (to - from) / long).toFixed(0)}%`
      : "Shift + drag chooses a part";
  }
  function change() {                              // what the drag so far would add
    if (!drag || !p) return null;
    if (drag.what === "pull") return drag.by ? pulled(p, drag.from, drag.by, reach, kind, drag.part) : null;
    return drag.what === "draw" && drag.heights.size > 1 ? drawn(p, drag.heights) : null;
  }

  const colour = g => g === null || Math.abs(g) < 0.2 ? "#c9d2dc" : Math.abs(g) < 0.45 ? "#ffd24a" : "#ff6b5a";
  function draw() {
    if (!open || !p || !view || !cv.clientWidth) return;
    const dots = devicePixelRatio || 1, w = cv.clientWidth, h = cv.clientHeight, add = change();
    if (cv.width !== Math.round(w * dots) || cv.height !== Math.round(h * dots)) { cv.width = Math.round(w * dots); cv.height = Math.round(h * dots) }
    ctx.setTransform(dots, 0, 0, dots, 0, 0); ctx.clearRect(0, 0, w, h);
    if (!drag || !scale) scale = fitHeights();
    else if (add) { const f = fitHeights(add); if (drag.what === "pull") scale = [Math.min(scale[0], f[0]), Math.max(scale[1], f[1])] }
    ctx.font = "11px system-ui,sans-serif"; ctx.textBaseline = "middle";
    const nice = (span, most) => { let s = 1; for (const m of [1, 2, 5, 10, 20, 50, 100, 200, 500, 1000]) { s = m; if (span / m <= most) break } return s };
    const rise = nice(scale[1] - scale[0], 6), run = nice(view[1] - view[0], 9);
    ctx.lineWidth = 1; ctx.strokeStyle = "#232931"; ctx.fillStyle = "#8d96a0";
    ctx.textAlign = "right";
    for (let y = Math.ceil(scale[0] / rise) * rise; y <= scale[1]; y += rise) {
      ctx.beginPath(); ctx.moveTo(LEFT, yOf(y)); ctx.lineTo(w - 8, yOf(y)); ctx.stroke(); ctx.fillText(`${y} m`, LEFT - 5, yOf(y));
    }
    ctx.textAlign = "center";
    for (let d = Math.ceil(view[0] / run) * run; d <= view[1]; d += run) {
      ctx.beginPath(); ctx.moveTo(xOf(d), TOP); ctx.lineTo(xOf(d), h - BOTTOM); ctx.stroke();
      ctx.fillText(`${Math.round(p.closed ? (d % p.length + p.length) % p.length : d)} m`, xOf(d), h - BOTTOM / 2);
    }
    ctx.save(); ctx.beginPath(); ctx.rect(LEFT, 0, w - LEFT - 8, h - BOTTOM + 1); ctx.clip();
    if (part) for (const k of p.closed ? [-1, 0, 1] : [0]) {
      const a = xOf(part[0] + k * p.length), b = xOf(part[1] + k * p.length);
      ctx.fillStyle = "rgba(240,128,32,0.16)"; ctx.fillRect(a, TOP, b - a, tall());
    }
    const first = Math.floor(view[0] / p.step), last = Math.ceil(view[1] / p.step), every = Math.max(1, Math.floor((last - first) / wide()));
    const path = add => { ctx.beginPath(); let pen = false; for (let i = first; i <= last; i += every) { const n = wrap(p, i); if (n === null || p.y[n] === null) { pen = false; continue }
      ctx[pen ? "lineTo" : "moveTo"](xOf(i * p.step), yOf(p.y[n] + (add ? add[n] : 0))); pen = true } };
    const from = Math.max(view[0], p.closed ? -Infinity : 0), to = Math.min(view[1], p.closed ? Infinity : p.length);
    path(add); ctx.lineTo(xOf(to), h); ctx.lineTo(xOf(from), h); ctx.closePath(); ctx.fillStyle = "rgba(120,95,65,0.35)"; ctx.fill();
    ctx.lineWidth = 2;                             // the ground now, by how steep it is
    for (let i = first; i < last; i += every) {
      const a = wrap(p, i), b = wrap(p, i + every); if (a === null || b === null || p.y[a] === null || p.y[b] === null) continue;
      ctx.strokeStyle = add ? "#6b747e" : colour((p.y[b] - p.y[a]) / (p.step * every));
      ctx.beginPath(); ctx.moveTo(xOf(i * p.step), yOf(p.y[a])); ctx.lineTo(xOf((i + every) * p.step), yOf(p.y[b])); ctx.stroke();
    }
    if (add) { path(add); ctx.strokeStyle = "#ff8c1a"; ctx.lineWidth = 3; ctx.stroke() }
    if (drag && drag.what === "draw") {
      ctx.strokeStyle = "#ffe040"; ctx.lineWidth = 1.5; ctx.beginPath();
      [...drag.heights.keys()].sort((a, b) => a - b).forEach((i, k) => ctx[k ? "lineTo" : "moveTo"](xOf(i * p.step), yOf(drag.heights.get(i)))); ctx.stroke();
    }
    for (const k of p.closed ? [-1, 0, 1] : [0]) p.marks.forEach((d, i) => {       // the trail's points
      const at = d + k * p.length, y = heightAtFar(at, add); if (y === null || at < view[0] - 1 || at > view[1] + 1) return;
      const mine = trailPick && trailPick.point === i;
      ctx.beginPath(); ctx.arc(xOf(at), yOf(y), mine ? 5 : 3.5, 0, 7); ctx.fillStyle = mine ? "#ffe040" : "#fff"; ctx.fill(); ctx.strokeStyle = "#000"; ctx.lineWidth = 1; ctx.stroke();
    });
    if (hover && !(drag && drag.what === "pan")) {
      const d = drag && drag.what === "pull" ? drag.from : hover.d, y = heightAtFar(d, add), g = grade(d, add);
      if (y !== null) {
        ctx.strokeStyle = "rgba(255,255,255,0.35)"; ctx.lineWidth = 1; ctx.beginPath(); ctx.moveTo(xOf(d), TOP); ctx.lineTo(xOf(d), h - BOTTOM); ctx.stroke();
        if (mode === "pull" && !drag && !(part && d >= part[0] && d <= part[1])) {      // what a pull here would take along
          ctx.strokeStyle = "rgba(255,140,26,0.5)"; ctx.setLineDash([4, 3]); ctx.beginPath();
          const show = pulled(p, d, (scale[1] - scale[0]) * 0.18, reach, kind, null); let pen = false;
          for (let i = Math.max(first, Math.floor((d - reach) / p.step)); i <= Math.min(last, Math.ceil((d + reach) / p.step)); i++) { const n = wrap(p, i); if (n === null || p.y[n] === null) continue; ctx[pen ? "lineTo" : "moveTo"](xOf(i * p.step), yOf(p.y[n] + show[n])); pen = true }
          ctx.stroke(); ctx.setLineDash([]);
        }
        const words = `${y.toFixed(1)} m high` + (drag && drag.by ? ` (${drag.by > 0 ? "+" : ""}${drag.by.toFixed(1)})` : "") + (g === null ? "" : `, ${Math.round(100 * g)}%`);
        const at = Math.max(LEFT + 60, Math.min(w - 74, xOf(d))), up = Math.max(TOP + 8, yOf(y) - 16);
        ctx.fillStyle = "#000c"; const box = ctx.measureText(words).width + 10; ctx.fillRect(at - box / 2, up - 9, box, 18); ctx.fillStyle = "#fff"; ctx.fillText(words, at, up);
      }
    }
    ctx.restore();
    View3D.redraw();                               // the marks there follow
  }

  // the place under the pointer, the part and the change to come, on the 3D view
  function mark(ctx, project) {
    if (!open || !p || !trail || !view) return;
    const add = change(), spot = (n, lift) => p.y[n] === null ? null : project([p.x[n], p.y[n] + lift + (add ? add[n] : 0), p.z[n]]);
    const along = (from, to, style, width, want) => {
      ctx.strokeStyle = style; ctx.lineWidth = width; ctx.beginPath(); let pen = false;
      for (let i = from; i <= to; i++) { const n = wrap(p, i), s = n !== null && want(n) ? spot(n, 0.4) : null; if (s) ctx[pen ? "lineTo" : "moveTo"](s[0], s[1]); pen = !!s }
      ctx.stroke();
    };
    if (part) along(Math.ceil(part[0] / p.step), Math.floor(part[1] / p.step), "rgba(255,140,26,0.8)", 4, () => true);
    if (add) along(0, p.count - (p.closed ? 0 : 1), "#ff8c1a", 4, n => Math.abs(add[n]) > 0.02);
    const at = hover && wrap(p, Math.round((drag && drag.what === "pull" ? drag.from : hover.d) / p.step)), s = at !== null && at !== undefined && hover ? spot(at, 0.4) : null;
    if (s) { ctx.beginPath(); ctx.arc(s[0], s[1], 8, 0, 7); ctx.strokeStyle = "#fff"; ctx.lineWidth = 3; ctx.stroke(); ctx.strokeStyle = "#ff8c1a"; ctx.lineWidth = 1.5; ctx.stroke() }
  }

  async function apply(add, words, flat) {
    if (busy || !add) return;
    busy = true; showPart();
    try {
      const changed = await shape(trail, p, add, {soft: +el("pfsoft").value, flat});
      say(changed ? words + " Ctrl+Z takes it back." : "That changes nothing here.");
    } catch (err) { say("The ground was not shaped: " + err.message) }
    finally { busy = false; refresh(); showPart(); draw() }
  }
  const PART = {
    even: () => apply(straightened(p, part, "even"), "One even slope.", el("pfflat").checked),
    smooth: () => apply(straightened(p, part, "smooth"), "Smoothed.", el("pfflat").checked),
    level: () => apply(straightened(p, part, "level"), "Level.", el("pfflat").checked),
    raise: () => { const by = +el("pfby").value; if (by) apply(pulled(p, 0, Math.max(-60, Math.min(60, by)), reach, kind, part), `${by > 0 ? "Raised" : "Lowered"} by ${Math.abs(by)} m.`, false) },
    clear: () => { part = null; showPart(); draw() },
  };

  function setReach(m) { reach = Math.max(4, Math.min(300, Math.round(m))); el("pfreach").value = reach; el("pfreachn").textContent = reach }
  function showTools() {
    for (const b of document.querySelectorAll("#profile [data-mode]")) b.classList.toggle("on", b.dataset.mode === mode);
    for (const b of document.querySelectorAll("#pfkinds button")) { b.classList.toggle("on", b.dataset.kind === kind); b.disabled = mode !== "pull" }
    cv.style.cursor = mode === "draw" ? "crosshair" : mode === "part" ? "ew-resize" : "ns-resize";
  }
  function point(e) { const r = cv.getBoundingClientRect(); return {x: e.clientX - r.left, y: e.clientY - r.top} }
  const keepIn = d => p.closed ? d : Math.max(0, Math.min(p.length, d));
  function sketch(at) {                            // the drawn line up to here, without gaps
    const i = Math.round(keepIn(dOf(at.x)) / p.step), h = hOf(at.y), was = drag.last;
    if (was) for (let k = 1, n = Math.abs(i - was[0]); k < n; k++) drag.heights.set(was[0] + Math.sign(i - was[0]) * k, was[1] + (h - was[1]) * k / n);
    if (p.closed && drag.heights.size >= p.count - 1) return;
    drag.heights.set(i, h); drag.last = [i, h];
  }
  function down(e) {
    if (!p || busy || drag) return;
    const at = point(e), d = keepIn(dOf(at.x));
    cv.setPointerCapture(e.pointerId);
    if (document.activeElement && document.activeElement.blur) document.activeElement.blur();
    if (e.button === 1 || e.button === 2) drag = {what: "pan", x: at.x, view: [...view]};
    else if (e.shiftKey || mode === "part") { drag = {what: "part", from: d}; part = null }
    else if (mode === "draw") { drag = {what: "draw", heights: new Map(), last: null}; sketch(at) }
    else drag = {what: "pull", from: d, y: at.y, by: 0, part: part && d >= part[0] && d <= part[1] ? part : null};
    e.preventDefault(); draw();
  }
  function move(e) {
    if (!p || !view) return;
    const at = point(e); hover = {d: keepIn(dOf(at.x))};
    if (drag && drag.what === "pan") { const by = (at.x - drag.x) / wide() * (drag.view[1] - drag.view[0]); view = [drag.view[0] - by, drag.view[1] - by]; if (!p.closed) clampView() }
    if (drag && drag.what === "part") { const ends = [drag.from, hover.d].sort((a, b) => a - b); part = ends[1] - ends[0] >= 3 * p.step ? [ends[0], Math.min(ends[1], ends[0] + p.length - p.step)] : null; showPart() }
    if (drag && drag.what === "draw") sketch(at);
    if (drag && drag.what === "pull") {
      // the scale can grow while pulling: what counts is how far the pointer went, not where it is
      const last = drag.at ?? drag.y; drag.by += (last - at.y) / tall() * (scale[1] - scale[0]) * (e.altKey ? 0.2 : 1); drag.at = at.y;
      drag.by = Math.max(-80, Math.min(80, drag.by));
    }
    draw();
  }
  function up() {
    if (!drag) return;
    const add = change(), was = drag.what;
    drag = null;
    if (was === "pan") clampView();
    if (add) apply(add, was === "draw" ? "Shaped as drawn." : "Shaped.", was === "draw" && el("pfflat").checked);
    draw();
  }

  function init() {
    cv = el("pfcanvas"); ctx = cv.getContext("2d");
    for (const [key, k] of Object.entries(PULLS)) {
      const b = document.createElement("button"); b.textContent = k.name; b.dataset.kind = key; b.onclick = () => { kind = key; showTools(); draw() }; el("pfkinds").append(b);
    }
    for (const b of document.querySelectorAll("#profile [data-mode]")) b.onclick = () => { mode = b.dataset.mode; showTools(); draw() };
    for (const b of document.querySelectorAll("#profile [data-part]")) b.onclick = () => part && !busy && PART[b.dataset.part]();
    el("pfreach").oninput = e => { setReach(+e.target.value); draw() };
    el("pfsoft").oninput = e => el("pfsoftn").textContent = e.target.value;
    el("pffit").onclick = () => { if (p) { view = [0, p.length]; clampView(); draw() } };
    el("rheights").onclick = el("pfclose").onclick = () => toggle();
    cv.onpointerdown = down; cv.onpointermove = move; cv.onpointerup = up;
    cv.onpointercancel = () => { drag = null; draw() };
    cv.onpointerleave = () => { hover = null; draw() };
    cv.oncontextmenu = e => e.preventDefault();
    cv.ondblclick = () => { const n = hover && p && wrap(p, Math.round(hover.d / p.step)); if (n !== null && n !== undefined && p.y[n] !== null) View3D.focus([p.x[n], p.y[n], p.z[n]]) };
    cv.onwheel = e => {
      e.preventDefault(); if (!p || drag) return;
      if (e.ctrlKey) { setReach(reach * (e.deltaY < 0 ? 1.15 : 1 / 1.15)); return draw() }
      const d = dOf(point(e).x), by = Math.exp(e.deltaY * 0.0014), long = Math.max(20, Math.min(p.length, (view[1] - view[0]) * by)), t = (d - view[0]) / (view[1] - view[0]);
      view = [d - long * t, d + long * (1 - t)]; clampView(); draw();
    };
    // Esc gives up the drag, or the part, before it means anything else
    addEventListener("keydown", e => {
      if (e.key !== "Escape" || !open || !p || !trail || !(drag || part)) return;
      if (drag) drag = null; else part = null;
      e.stopImmediatePropagation(); showPart(); draw();
    }, true);
    addEventListener("resize", draw);
    // whatever changes the trail or its ground (undo, the brushes, a point moved) shows here too
    setInterval(() => { if (open && !drag && !busy) refresh() }, 300);
    setReach(reach); showTools();
  }
  function toggle(on = !open) {
    open = on; sign = "";
    if (open && !chosen()) say("Click a point of a trail to see its heights.");
    refresh(); View3D.redraw();
  }

  return {init, toggle, mark, measure, pulled, drawn, straightened, runs, shape, PULLS};
})();
