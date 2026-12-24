// "Make me a map": works a whole large map out from a few choices. Nothing here
// touches the page or the disc: plan(choices) gives the roads, jumps, water and
// scenery and a function for the ground's height, fill(plan, cells) the ground as
// grids. map_maker_page.js shows it and hands it to the editor. The same choices
// and seeds always give the same map, at any fineness, so the preview is the map.
//
// Lengths are metres, y is up, water lies at y = 0. Right of a rider going
// (fx, fz) is (fz, -fx).
"use strict";

const MapMaker = (() => {
  const clamp = (v, low, high) => Math.max(low, Math.min(high, v));
  const ease = t => { t = clamp(t, 0, 1); return t * t * (3 - 2 * t) };
  const lerp = (a, b, t) => a + (b - a) * t;
  const WATER = 0, DRY = 2.2;           // the water's level, and how high a road at least lies

  function random(seed) {
    let a = (seed * 2654435761) >>> 0;
    return () => {
      a = (a + 0x6D2B79F5) >>> 0;
      let t = Math.imul(a ^ a >>> 15, 1 | a);
      t = t + Math.imul(t ^ t >>> 7, 61 | t) ^ t;
      return ((t ^ t >>> 14) >>> 0) / 4294967296;
    };
  }

  // smooth random hills about -1 to 1, one bump for each unit
  function makeNoise(seed) {
    const rnd = random(seed), p = new Uint8Array(512), gx = new Float32Array(256), gz = new Float32Array(256);
    for (let i = 0; i < 256; i++) { p[i] = i; const a = rnd() * 2 * Math.PI; gx[i] = Math.cos(a) * 1.5; gz[i] = Math.sin(a) * 1.5 }
    for (let i = 255; i > 0; i--) { const j = rnd() * (i + 1) | 0, t = p[i]; p[i] = p[j]; p[j] = t }
    for (let i = 0; i < 256; i++) p[i + 256] = p[i];
    const one = (x, z) => {
      const i = Math.floor(x), k = Math.floor(z), u = x - i, v = z - k, a = i & 255, b = k & 255;
      const s = u * u * u * (u * (u * 6 - 15) + 10), t = v * v * v * (v * (v * 6 - 15) + 10);
      const q = p[a] + b, r = p[a + 1] + b;
      const n00 = p[q], n01 = p[q + 1], n10 = p[r], n11 = p[r + 1];
      const near = lerp(gx[n00] * u + gz[n00] * v, gx[n10] * (u - 1) + gz[n10] * v, s);
      const far = lerp(gx[n01] * u + gz[n01] * (v - 1), gx[n11] * (u - 1) + gz[n11] * (v - 1), s);
      return near + (far - near) * t;
    };
    const many = (x, z, times) => {
      let sum = 0, part = 1;
      for (let i = 0; i < times; i++) { sum += one(x + i * 17.3, z - i * 9.1) * part; x *= 2; z *= 2; part *= 0.5 }
      return sum;
    };
    return {one, many};
  }

  // ---- the settings -------------------------------------------------------------
  // land(n, k): the height at a point, k how hilly (1 usual). `ground` the surface
  // number (tiled.js KINDS) from height, slope and a slow random. `plants`: what
  // stands there: [model, share, smallest and largest part of its size, {clump: likes company,
  // low/high: heights, steep: most slope, gap: metres kept from the next one}]
  const SETTINGS = {
    dunes: {
      name: "Dunes", about: "Long sand waves, palms and dry scrub", look: "Clear day", sky: "DU_sky", road: "sand",
      colour: "#c9ad78", water: ["#1f7f8f", 0.2], sign: "dunes",
      land: (n, k) => (x, z) => {
        const along = (x * 0.8 + z * 0.6 + 70 * n.one(x / 420, z / 420)) / 150, u = along - Math.floor(along);
        const wave = u < 0.68 ? ease(u / 0.68) : ease((1 - u) / 0.32), tall = 0.3 + 0.7 * ease(n.one(x / 520 + 9, z / 520) + 0.5);
        return 7 + 15 * k * wave * tall + 24 * k * n.many(x / 760, z / 760, 3) + 0.3 * n.one(x / 24, z / 24);
      },
      ground: (y, slope, r) => slope > 0.85 ? 8 : y < 2.5 ? 10 : r > 0.25 ? 12 : r < -0.35 ? 11 : 10,
      plants: [["Gen_Palm1", 3, 0.35, 0.6, {clump: 1, high: 26, steep: 0.35, gap: 5}], ["Gen_Yucca", 3, 0.7, 1.4, {clump: 1, steep: 0.5}],
        ["GEN_shrub", 4, 0.6, 1.2, {steep: 0.6}], ["rocks02", 0.5, 0.25, 0.8, {gap: 12}]],
    },
    forest: {
      name: "Forest", about: "Green hills under tall pines and redwoods", look: "Clear day", sky: "skydomeday", road: "dirt",
      colour: "#5c7a3c", water: ["#24505a", 0.4], sign: "forest",
      land: (n, k) => (x, z) => 13 + 34 * k * n.many(x / 640, z / 640, 4) + 13 * k * (1 - 2 * Math.abs(n.one(x / 290, z / 290 + 4)))
        + 0.5 * n.one(x / 30, z / 30),
      ground: (y, slope, r) => slope > 0.8 ? 64 : y < 1.2 ? 13 : slope > 0.55 ? 66 : r > 0.3 ? 65 : 9,
      plants: [["cross_tree", 9, 0.35, 0.75, {clump: 1, steep: 0.6, gap: 5}], ["Redwood", 2, 0.22, 0.42, {clump: 1, steep: 0.5, gap: 9}],
        ["Gen_bush", 4, 0.5, 1.1, {steep: 0.6}], ["GEN_Bush_temp", 3, 0.6, 1.2, {steep: 0.6}], ["SW_Fern", 2, 0.25, 0.5, {clump: 1, steep: 0.6}],
        ["rock_obstruction", 0.7, 0.6, 1.8, {gap: 8}], ["Log_A", 0.3, 0.6, 1, {steep: 0.3, gap: 14}]],
    },
    snow: {
      name: "Snowy mountains", about: "High ridges, deep valleys, pines in the snow", look: "Snowy bright", sky: "GL_sky", road: "snow",
      colour: "#dfe8ee", water: ["#2f6f8c", 0.15], sign: "glac",
      land: (n, k) => (x, z) => {
        const r = 1 - Math.abs(n.one(x / 720, z / 720)) * 1.7, crest = Math.max(0, r) ** 2;
        return 8 + 95 * k * crest * (0.45 + 0.55 * ease(n.one(x / 1100 + 3, z / 1100) + 0.5)) + 20 * k * n.many(x / 310, z / 310, 3)
          + 0.4 * n.one(x / 30, z / 30);
      },
      ground: (y, slope, r) => slope > 0.95 ? 64 : slope > 0.65 ? 68 : y < 0.8 ? 19 : r > 0.3 ? 17 : 16,
      plants: [["cross_tree", 9, 0.3, 0.7, {clump: 1, high: 75, steep: 0.6, gap: 5}], ["rocks", 0.6, 0.2, 0.7, {gap: 14}],
        ["rock_obstruction", 1, 0.6, 2, {gap: 8}], ["Stalactite_01", 0.3, 0.5, 1, {clump: 1, gap: 14, steep: 0.4}]],
    },
    canyon: {
      name: "Canyon", about: "Flat-topped cliffs in steps, with dry valleys between", look: "Sunset", sky: "DU_sky", road: "dirt",
      colour: "#a86f45", water: ["#5a6a4c", 0.6], sign: "dunes",
      land: (n, k) => (x, z) => {
        const steps = 3, v = clamp((n.many(x / 700, z / 700, 4) + 0.42) * 1.15, 0, 1) * steps, whole = Math.floor(v);
        const cliff = ease((v - whole - 0.62) / 0.3);
        return 5 + 78 * k * (whole + cliff) / steps + 9 * (v - whole) + 5 * k * n.many(x / 210, z / 210, 2) + 0.4 * n.one(x / 26, z / 26);
      },
      ground: (y, slope, r) => slope > 0.62 ? 64 : slope > 0.42 ? 8 : r > 0.2 ? 5 : r < -0.3 ? 12 : 6,
      plants: [["GEN_shrub", 5, 0.6, 1.2, {steep: 0.5}], ["Gen_Yucca", 3, 0.7, 1.5, {clump: 1, steep: 0.5}], ["rocks02", 1.4, 0.2, 0.9, {gap: 12}],
        ["rock_obstruction", 2, 0.7, 2.4, {gap: 6}], ["Mangrove_Dead_Roots", 0.5, 0.5, 0.8, {steep: 0.3, gap: 16}]],
    },
    islands: {
      name: "Islands", about: "Beaches and green hills with the sea all round", look: "Clear day", sky: "DU_sky", road: "sand", sea: true,
      colour: "#4fa3b8", water: ["#157a90", 0.12], sign: "dunes",
      land: (n, k, size) => (x, z) => {
        const far = Math.max(0, Math.hypot(x, z) / (size / 2) - 0.45) / 0.45;
        const v = n.many(x / 560, z / 560, 4) + 0.3 - far * far * 1.3;
        return v > 0 ? 1.2 + 62 * k * v ** 1.6 + 6 * v + 0.3 * n.one(x / 28, z / 28) * ease(v * 6) : Math.max(-14, 1.2 + 55 * v);
      },
      ground: (y, slope, r) => slope > 0.75 ? 64 : y < 4 ? 10 : r > 0.15 && y < 9 ? 12 : r < -0.35 ? 65 : 9,
      plants: [["Gen_Palm1", 6, 0.35, 0.65, {clump: 1, high: 14, steep: 0.35, gap: 5}], ["Gen_Yucca", 3, 0.7, 1.4, {clump: 1, steep: 0.5}],
        ["Gen_bush", 4, 0.5, 1.1, {low: 5, steep: 0.6}], ["SW_Fern", 2, 0.25, 0.5, {low: 5, clump: 1, steep: 0.5}], ["rocks02", 0.6, 0.25, 0.8, {gap: 12}],
        ["DU_umbrella", 0.25, 1, 1, {high: 3.4, steep: 0.12, gap: 9}]],
    },
    swamp: {
      name: "Swamp", about: "Mud flats, shallow pools and twisted trees", look: "Swamp haze", sky: "SW_sky", road: "mud", shallow: true,
      colour: "#5a6640", water: ["#3c4a2a", 0.8], sign: "swamp",
      land: (n, k) => (x, z) => Math.max(-0.7, 1.3 + 3.2 * n.many(x / 170, z / 170, 3))
        + 24 * k * ease((n.one(x / 430, z / 430 + 7) - 0.12) * 1.6) + 0.25 * n.one(x / 19, z / 19),
      ground: (y, slope, r) => slope > 0.6 ? 66 : y < 0.5 ? 14 : y < 1.6 ? 13 : r > 0.1 ? 65 : 9,
      plants: [["Swamp_tree_More_Poly", 5, 0.11, 0.24, {clump: 1, low: -1, steep: 0.5, gap: 6}], ["Generic_Tree", 3, 0.2, 0.38, {clump: 1, low: 0.4, steep: 0.5, gap: 6}],
        ["Mangrove_Dead_Roots", 2, 0.5, 1, {low: -1, high: 3, gap: 7}], ["SW_Fern", 5, 0.25, 0.55, {clump: 1, low: 0.5}], ["SW_Plant2", 4, 0.3, 0.6, {low: 0.2}],
        ["SW_reeds_patch", 3, 0.4, 0.7, {low: -0.7, high: 1, clump: 1}], ["Log2", 0.5, 0.5, 0.9, {steep: 0.25, gap: 14}]],
    },
  };

  const DEFAULTS = {mode: "race", setting: "forest", size: 2048, hills: 55, water: 30, trees: 55, jumps: 70, tall: 60, feats: 60, peaks: 60, finds: 60, banks: 60, pads: 0, boost: "heat", steps: 6, narrow: 45,
    lap: 2400, twisty: 55, width: 14, clock: 50, road: "", look: "", land: 1, route: 1, scenery: 1,
    spots: 7, ramps: 60, areas: ["arena", "terraces", "tower", "bowl", "lines", "halfpipe", "park", "peak"]};

  // ---- the ground without roads -----------------------------------------------------
  function landOf(c) {
    const s = SETTINGS[c.setting], n = makeNoise(c.land), slow = makeNoise(c.land + 7001), k = 0.12 + c.hills / 50, half = c.size / 2;
    const raw = s.land(n, k, c.size), lakes = s.sea || s.shallow ? 0 : c.water / 100;
    // the most of the slow random that is a lake
    const shore = 0.62 - lakes * 0.55;
    const height = (x, z) => {
      let y = raw(x, z);
      const edge = half - Math.max(Math.abs(x), Math.abs(z));
      if (s.sea) return y;
      if (!s.shallow) {                         // no puddles where no lake is wanted
        y = 0.5 * (y + DRY + Math.sqrt((y - DRY) ** 2 + 9));
        if (lakes > 0) {
          const v = slow.many(x / 620, z / 620, 2) - shore;
          if (v > -0.3) y = lerp(y, -6, ease((v + 0.3) / 0.36) * ease((edge - 200) / 160));
        }
      }
      if (edge < 230) y += (1 - ease(edge / 230)) * (38 + 30 * (slow.one(x / 160, z / 160) + 0.5));      // hills hide the world's edge
      return y;
    };
    return {height, tone: (x, z) => slow.many(x / 90 + 40, z / 90, 3)};
  }

  // Mountains stand on the land where a road is to go over them. `of(x, z)`: how many metres one adds there.
  function withPeaks(ground, peaks, seed) {
    if (!peaks.length) return ground;
    const n = makeNoise(seed + 601);
    const raised = (x, z) => {
      let sum = 0;
      for (const p of peaks) {
        const dx = x - p.x, dz = z - p.z, d = Math.hypot(dx, dz);
        if (d >= p.r * 1.3) continue;
        // spurs and gullies down its sides, and no two sides alike
        const t = d / p.r * (1 + 0.24 * n.one(x / 210, z / 210) + 0.12 * n.one(x / 75 + 9, z / 75)) + 0.02;
        // flat on top for a mesa; a crater has a bowl there
        const flat = p.form === "mesa" ? 0.24 : p.form === "crater" ? 0.2 : 0, u = flat ? Math.max(0, (t - flat) / (1 - flat)) : t;
        const bowl = p.form === "crater" ? Math.min(30, p.tall * 0.3) * (1 - ease(d / (p.r * 0.17))) : 0;
        if (flat && t < 1) sum = Math.max(sum, p.tall * (1 - ease(u) * 0.55 - u * 0.45) * (1 + 0.14 * n.one(x / 60, z / 60 + 5) * Math.min(1, u * 4)) - bowl);
        else if (t < 1) sum = Math.max(sum, p.tall * (1 - ease(t) * 0.55 - t * 0.45) * (1 + 0.14 * n.one(x / 60, z / 60 + 5) * Math.min(1, t * 4)));
      }
      return sum;
    };
    return {...ground, raised, height: (x, z) => ground.height(x, z) + raised(x, z)};
  }

  // ---- finding a way for a road --------------------------------------------------------
  // A grid of what it costs to go somewhere, and the cheapest way over it: round the hills, not over them.
  function wayfinder(height, size, cell, shy = 2.5) {
    const n = Math.round(size / cell), half = size / 2, y = new Float32Array(n * n), used = new Float32Array(n * n);
    for (let r = 0; r < n; r++) for (let c = 0; c < n; c++) y[r * n + c] = height((c + 0.5) * cell - half, (r + 0.5) * cell - half);
    const toCell = (x, z) => [clamp(Math.floor((x + half) / cell), 0, n - 1), clamp(Math.floor((z + half) / cell), 0, n - 1)];
    const toPlace = i => [(i % n + 0.5) * cell - half, ((i / n | 0) + 0.5) * cell - half];
    const margin = Math.ceil(170 / cell);
    const cost = (i, c, r) => {
      let v = 1 + used[i];
      if (y[i] < WATER + 0.8) v += y[i] < -1 ? 14 : 3;
      if (Math.min(c, r, n - 1 - c, n - 1 - r) < margin) v += 60;
      return v;
    };
    const cost0 = new Float32Array(n * n), from = new Int32Array(n * n), best = new Float32Array(n * n);
    const STEPS = [[1, 0], [-1, 0], [0, 1], [0, -1], [1, 1], [1, -1], [-1, 1], [-1, -1], [2, 1], [2, -1], [-2, 1], [-2, -1], [1, 2], [1, -2], [-1, 2], [-1, -2]];
    function find(a, b) {
      for (let r = 0; r < n; r++) for (let c = 0; c < n; c++) cost0[r * n + c] = cost(r * n + c, c, r);
      best.fill(Infinity); from.fill(-1);
      const [ac, ar] = toCell(...a), [bc, br] = toCell(...b), goal = br * n + bc, heap = [], keys = [];
      const push = (i, key) => {
        let at = heap.length; heap.push(i); keys.push(key);
        while (at) { const up = (at - 1) >> 1; if (keys[up] <= key) break; heap[at] = heap[up]; keys[at] = keys[up]; at = up }
        heap[at] = i; keys[at] = key;
      };
      const pop = () => {
        const top = heap[0], i = heap.pop(), key = keys.pop();
        if (heap.length) {
          let at = 0;
          for (;;) {
            let down = 2 * at + 1;
            if (down >= heap.length) break;
            if (down + 1 < heap.length && keys[down + 1] < keys[down]) down++;
            if (keys[down] >= key) break;
            heap[at] = heap[down]; keys[at] = keys[down]; at = down;
          }
          heap[at] = i; keys[at] = key;
        }
        return top;
      };
      best[ar * n + ac] = 0; push(ar * n + ac, 0);
      while (heap.length) {
        const i = pop();
        if (i === goal) break;
        const c = i % n, r = i / n | 0;
        for (const [dc, dr] of STEPS) {
          const c2 = c + dc, r2 = r + dr;
          if (c2 < 0 || r2 < 0 || c2 >= n || r2 >= n) continue;
          const j = r2 * n + c2, long = Math.hypot(dc, dr), grade = Math.max(0, Math.abs(Math.max(y[j], 1) - Math.max(y[i], 1)) / (long * cell) - 0.04) / 0.1;
          const total = best[i] + long * (cost0[j] + shy * grade * grade);
          if (total < best[j] - 1e-4) { best[j] = total; from[j] = i; push(j, total + Math.hypot(c2 - bc, r2 - br)) }
        }
      }
      const out = [];
      for (let i = goal; i >= 0; i = from[i]) out.push(toPlace(i));
      return out.reverse();
    }
    // makes going near these places again dear
    function use(points, reach, much) {
      const R = Math.ceil(reach / cell);
      for (const [x, z] of points) {
        const [c, r] = toCell(x, z);
        for (let k = Math.max(0, r - R); k <= Math.min(n - 1, r + R); k++) for (let i = Math.max(0, c - R); i <= Math.min(n - 1, c + R); i++) {
          const near = 1 - Math.hypot(i - c, k - r) * cell / reach;
          if (near > 0) used[k * n + i] = Math.max(used[k * n + i], much * near);
        }
      }
    }
    // the closest dry, fairly level place
    function settle(x, z, reach = 400) {
      const [c, r] = toCell(x, z), R = Math.ceil(reach / cell);
      let found = [x, z], least = Infinity;
      for (let k = Math.max(margin, r - R); k <= Math.min(n - 1 - margin, r + R); k++) for (let i = Math.max(margin, c - R); i <= Math.min(n - 1 - margin, c + R); i++) {
        const at = k * n + i, rough = Math.abs(y[at + 1] - y[at - 1]) + Math.abs(y[at + n] - y[at - n]);
        const score = Math.hypot(i - c, k - r) * cell + (y[at] < 1.5 ? 900 : 0) + rough * 14 + used[at] * 25;
        if (score < least) { least = score; found = toPlace(at) }
      }
      return found;
    }
    return {find, use, settle};
  }

  // ---- lines -----------------------------------------------------------------------------
  const long2 = (a, b) => Math.hypot(b[0] - a[0], b[1] - a[1]);
  function lengthOf(points, closed) {
    let sum = 0;
    for (let i = 1; i < points.length; i++) sum += long2(points[i - 1], points[i]);
    return closed ? sum + long2(points[points.length - 1], points[0]) : sum;
  }
  // the line again with a point every `gap` or so
  function evenly(points, gap, closed) {
    const all = closed ? [...points, points[0]] : points, total = lengthOf(all, false);
    const count = Math.max(closed ? 8 : 1, Math.round(total / gap)), out = [];
    let i = 1, before = 0, here = long2(all[0], all[1]);
    for (let k = 0; k < (closed ? count : count + 1); k++) {
      const want = total * k / count;
      while (i < all.length - 1 && before + here < want) { before += here; i++; here = long2(all[i - 1], all[i]) }
      const t = here ? clamp((want - before) / here, 0, 1) : 0;
      out.push([lerp(all[i - 1][0], all[i][0], t), lerp(all[i - 1][1], all[i][1], t)]);
    }
    return out;
  }
  function smoothed(points, times, closed, only) {
    const count = points.length;
    for (let t = 0; t < times; t++) {
      const old = points;
      points = old.map((p, i) => {
        if (!closed && (i === 0 || i === count - 1) || only && !only(old, i)) return p;
        const a = old[(i + count - 1) % count], b = old[(i + 1) % count];
        return [p[0] / 2 + (a[0] + b[0]) / 4, p[1] / 2 + (a[1] + b[1]) / 4];
      });
    }
    return points;
  }
  // how sharply a line turns at a point: 1 / radius, to the right more than 0
  function bend(points, i, closed, reach = 1) {
    const count = points.length, at = k => points[closed ? (k + count) % count : clamp(k, 0, count - 1)];
    const a = at(i - reach), b = at(i), c = at(i + reach), long = (long2(a, b) + long2(b, c)) / 2;
    if (!long) return 0;
    const turned = Math.atan2(c[0] - b[0], c[1] - b[1]) - Math.atan2(b[0] - a[0], b[1] - a[1]);
    return Math.atan2(Math.sin(turned), Math.cos(turned)) / long;
  }
  // no corner tighter than `radius`
  function rounded(points, radius, closed) {
    const sharp = (old, i) => { for (let k = -2; k <= 2; k++) if (Math.abs(bend(old, i + k, closed)) > 1 / radius) return true; return false };
    for (let t = 0; t < 60; t++) {
      if (!points.some((_, i) => (closed || i && i < points.length - 1) && Math.abs(bend(points, i, closed)) > 1 / radius)) break;
      points = evenly(smoothed(points, 3, closed, sharp), 16, closed);
    }
    return points;
  }
  // the least room between two parts of a loop that are not neighbours
  function tightest(points) {
    const count = points.length, gap = lengthOf(points, true) / count, apart = Math.ceil(130 / gap);
    let least = Infinity;
    for (let i = 0; i < count; i++) for (let k = i + apart; k < count && count - k + i >= apart; k++) least = Math.min(least, long2(points[i], points[k]));
    return least;
  }

  function raceLoop(c, ground, rnd) {
    const half = c.size / 2, twist = c.twisty / 100, room = half - 210, bends = makeNoise(c.route + 503);
    let kept = null, worst = Infinity;
    for (let go = 0; go < 14; go++) {
      const find = wayfinder(ground.height, c.size, c.size > 4096 ? 24 : 16, lerp(2.5, 0.9, c.peaks / 100));
      const count = Math.round(4 + twist * 3 + rnd() * 1.5), reach = Math.min(room, c.lap / (2 * Math.PI * (1.12 + 0.3 * twist)));
      const free = Math.max(0, Math.min(room - reach * 1.2, half * 0.45)), cx = (rnd() * 2 - 1) * free, cz = (rnd() * 2 - 1) * free;
      const first = rnd() * 2 * Math.PI, way = rnd() < 0.5 ? 1 : -1, squash = 0.65 + 0.35 * rnd(), lean = rnd() * Math.PI;
      const stops = [];
      for (let i = 0; i < count; i++) {
        const a = first + way * 2 * Math.PI * (i + (rnd() - 0.5) * 0.5 * twist) / count, far = reach * (1 + (rnd() - 0.5) * (0.25 + 0.7 * twist));
        const u = Math.cos(a) * far, v = Math.sin(a) * far * squash;
        const at = find.settle(clamp(cx + u * Math.cos(lean) - v * Math.sin(lean), -room, room), clamp(cz + u * Math.sin(lean) + v * Math.cos(lean), -room, room), reach * 0.3);
        stops.push(at);
      }
      let line = [];
      for (let i = 0; i < count; i++) {
        const part = find.find(stops[i], stops[(i + 1) % count]).slice(0, -1);
        line.push(...part);
        const clear = part.slice(2, -2);
        find.use(clear, 90, 9);
      }
      line = evenly(smoothed(evenly(line, 16, true), 9, true), 16, true);
      // a wiggle of its own on top of what the land asks for
      const long = lengthOf(line, true), wide = 26 * twist, m = line.length;
      line = line.map((p, i) => {
        const a = line[(i + m - 1) % m], b = line[(i + 1) % m], l = long2(a, b) || 1, t = i / m * 2 * Math.PI, turnsOf = long / 1100;
        const off = wide * bends.one(Math.cos(t) * turnsOf + 5, Math.sin(t) * turnsOf + 5) * 2;
        return [p[0] + (b[1] - a[1]) / l * off, p[1] - (b[0] - a[0]) / l * off];
      });
      line = rounded(evenly(line, 16, true), 24, true);
      const room2 = tightest(line), size = lengthOf(line, true), wrong = Math.abs(Math.log(size / c.lap)) + (room2 < c.width + 24 ? 3 + (c.width + 24 - room2) / 10 : 0);
      if (wrong < worst) { worst = wrong; kept = line }
      if (wrong < 0.22) break;
    }
    if (worst > 3) {                              // nothing went round without meeting itself: a plain loop does
      const r = Math.min(room, c.lap / 6.2);
      kept = [];
      for (let i = 0; i < 90; i++) { const a = i / 90 * 2 * Math.PI, far = r * (0.85 + 0.12 * Math.sin(3 * a + c.route)); kept.push([Math.cos(a) * far, Math.sin(a) * far * 0.8]) }
      kept = rounded(evenly(kept, 16, true), 24, true);
    }
    return kept;
  }

  // Straights to jump on and corners worth the name: stretches of the loop are drawn straight, and what lies between two of
  // them swings out to a side. What would bring two parts of the road too near each other is left as it was.
  function drawnOut(c, loop, rnd) {
    const twist = c.twisty / 100, much = c.jumps / 100, tight = lerp(36, 23, twist), room = c.size / 2 - 120;
    let line = evenly(loop, 16, true);
    const gap = lengthOf(line, true) / line.length, least = c.width + 30;
    let end = line.length - Math.ceil(120 / gap);
    const fits = now => lengthOf(now, true) > 0.78 * c.lap && now.every(p => Math.max(Math.abs(p[0]), Math.abs(p[1])) < room) && tightest(now) > Math.min(least, tightest(line) - 0.01);
    // from a to b by way of a hairpin: a quarter turn, out, half a circle, back and a quarter turn
    const hairpin = (a, b, side, out) => {
      const l = long2(a, b), r = l / 4, fx = (b[0] - a[0]) / l, fz = (b[1] - a[1]) / l, now = [];
      const add = (u, v) => now.push([a[0] + fx * u + fz * side * v, a[1] + fz * u - fx * side * v]);
      for (let k = 1; k <= 3; k++) add(r * Math.sin(k * Math.PI / 6), r * (1 - Math.cos(k * Math.PI / 6)));
      for (let v = 14; v < out - 6; v += 14) add(r, r + v);
      for (let k = 0; k <= 6; k++) add(2 * r - r * Math.cos(k * Math.PI / 6), r + out + r * Math.sin(k * Math.PI / 6));
      for (let v = out - 14; v > 6; v -= 14) add(3 * r, r + v);
      for (let k = 3; k >= 1; k--) add(4 * r - r * Math.sin(k * Math.PI / 6), r * (1 - Math.cos(k * Math.PI / 6)));
      return now;
    };
    let at = Math.ceil(125 / gap);
    while (at < end) {
      const want = rnd() < 0.15 + 0.25 * much + 0.25 * c.feats / 100 ? 250 + 130 * rnd() : 120 + 110 * rnd(), zone = Math.max(4, Math.round(lerp(190, 70, much) * (0.8 + 0.5 * rnd()) / gap));
      let done = 0;
      for (let long = Math.min(Math.round(want / gap), end - at); long * gap >= 85 && !done; long -= 2) {
        const a = line[at], b = line[at + long], l = long2(a, b) || 1;
        let off = 0;
        for (let i = at; i <= at + long; i++) off = Math.max(off, Math.abs((line[i][0] - a[0]) * (b[1] - a[1]) - (line[i][1] - a[1]) * (b[0] - a[0])) / l);
        if (off > 12 + 0.2 * long * gap || l < 0.7 * long * gap) continue;
        const now = line.map((p, i) => i > at && i < at + long ? [lerp(a[0], b[0], (i - at) / long), lerp(a[1], b[1], (i - at) / long)] : p);
        if (off < 2 || fits(now)) { line = now; done = long }
      }
      at += done || 2;
      if (!done) continue;
      const wide = (8 + 62 * twist) * (0.6 + 0.4 * rnd()), first = rnd() < 0.5 ? 1 : -1, stop = Math.min(at + zone, end);
      let turned = false;
      if (rnd() < 0.85 * twist - 0.15) for (const side of [first, -first, first, -first]) {
        const wantR = tight + 3 + 10 * rnd(), a = line[at];
        let j = at + 3;
        while (j < end && long2(a, line[j]) < 4 * wantR) j++;
        if (j >= end || long2(a, line[j]) > 5.5 * wantR) break;
        const now = [...line.slice(0, at + 1), ...hairpin(a, line[j], side, 55 * twist * rnd()), ...line.slice(j)];
        if (fits(now)) { end += now.length - line.length; at += now.length - line.length + j - at; line = now; turned = true; break }
      }
      if (turned) continue;
      if (twist > 0.15 && stop - at >= 4) for (const side of [first, -first]) {
        const a = line[at], b = line[stop], l = long2(a, b) || 1;
        const now = line.map((p, i) => { if (i <= at || i >= stop) return p; const off = side * wide * Math.sin(Math.PI * (i - at) / (stop - at)) ** 2; return [p[0] + (b[1] - a[1]) / l * off, p[1] - (b[0] - a[0]) / l * off] });
        if (fits(now)) { line = now; break }
      }
      at = stop;
    }
    const out = rounded(evenly(line, 16, true), tight, true);
    return tightest(out) > c.width + 12 && lengthOf(out, true) > 0.7 * c.lap ? out : loop;
  }

  // Where a race's mountains stand: beside a place of the loop far from its start, with a straight way down behind it. The road
  // goes over a shoulder of it, and the top is beside the road.
  function racePeaks(c, loop, rnd) {
    const out = [], high = c.peaks / 100, count = loop.length, total = lengthOf(loop, true), gap = total / count, edge = c.size / 2 - 60;
    if (high <= 0) return out;
    const start = []; for (let s = -90; s <= 130; s += 20) start.push(loop[(Math.round(s / gap) + count) % count]);
    const many = total > 2700 && high > 0.5 ? 2 : 1;
    for (let n = 0; n < many; n++) {
      let best = null, most = -Infinity;
      for (let i = 0; i < count; i += 2) {
        const p = loop[i], s = i * gap;
        if (s < 330 || s > total - 330) continue;
        const room = Math.min(...start.map(q => long2(p, q))) - 40, near = Math.min(1e4, ...out.map(q => long2(p, [q.x, q.z]) - q.r * 0.75));
        const r = Math.min(lerp(260, 460, high), room, near / 0.75);
        if (r < 170) continue;
        // how much of the way down is straight
        let bent = 0, m = 0;
        for (let k = 40; k < r * 0.95; k += gap) { bent += Math.min(0.03, Math.abs(bend(loop, (i + Math.round(k / gap)) % count, true))); m++ }
        const score = r / 100 - bent / m * 130 + rnd() * 0.7;
        if (score > most) { most = score; best = {i, r} }
      }
      if (!best) break;
      const {i, r} = best, p = loop[i], q = loop[(i + 2) % count], l = long2(p, q) || 1, side = rnd() < 0.5 ? 1 : -1, off = r * 0.13 * side;
      out.push({x: clamp(p[0] + (q[1] - p[1]) / l * off, -edge, edge), z: clamp(p[1] - (q[0] - p[0]) / l * off, -edge, edge), r, tall: Math.min(lerp(45, 190, high), r * 0.44), s: i * gap});
    }
    return out;
  }

  // ---- how a road lies in the land -------------------------------------------------------------
  // [{x, z, y, half, lean, soft, bend, s}] about every 3 m
  function lay(points, closed, width, ground, {steepest = 0.15, banks = 0.3} = {}) {
    const line = Roads.curve({points, width, route: closed, kind: "dirt"}), fine = [];
    for (let i = 0; i + 1 < line.length; i++) {
      const a = line[i], b = line[i + 1];
      fine.push([a[0], a[1]], [(a[0] + b[0]) / 2, (a[1] + b[1]) / 2]);
    }
    if (!closed) fine.push(line[line.length - 1].slice(0, 2));
    const count = fine.length, at = i => closed ? (i % count + count) % count : clamp(i, 0, count - 1);
    const step = fine.map((p, i) => long2(p, fine[at(i + 1)]) || 0.01), under = fine.map(p => ground(p[0], p[1]));
    const mean = (list, reach) => list.map((_, i) => {
      let sum = 0;
      for (let k = -reach; k <= reach; k++) sum += list[at(i + k)];
      return sum / (2 * reach + 1);
    });
    let y = mean(mean(under, 9), 7);
    const turns = mean(fine.map((_, i) => clamp(bend(fine, i, closed, 4), -0.05, 0.05)), 3);
    // how steeply it may fall: gently on the 60 m before a tight corner and through it, or riders are too fast to get round
    const fall = turns.map(() => steepest), mild = Math.min(steepest, 0.13);
    turns.forEach((v, i) => {
      const tight = ease((Math.abs(v) - 1 / 60) / (1 / 34 - 1 / 60));
      if (tight > 0) for (let k = 0, far = 0; far < 60 && (closed ? k < count : i - k >= 0); k++) { const h = at(i - k); fall[h] = Math.min(fall[h], lerp(steepest, mild, tight * (1 - ease((far - 35) / 25)))); far += step[h] }
    });
    // no steeper than it may be: half cut from the hill, half filled up beside it
    for (let t = 0; t < 4; t++) {
      const low = y.slice(), high = y.slice();
      for (let pass = 0; pass < 2; pass++) {
        for (let i = closed ? -count : 1; i < count; i++) { const h = at(i), g = at(i - 1); low[h] = Math.min(low[h], low[g] + steepest * step[g]); high[h] = Math.max(high[h], high[g] - fall[g] * step[g]) }
        for (let i = closed ? 2 * count : count - 2; i >= 0; i--) { const h = at(i), g = at(i + 1); low[h] = Math.min(low[h], low[g] + fall[h] * step[h]); high[h] = Math.max(high[h], high[g] - steepest * step[h]) }
      }
      y = low.map((v, i) => (v + high[i]) / 2);
    }
    y = mean(y.map(v => Math.max(v, DRY)), 6);
    const sharps = turns.map(v => clamp(Math.abs(v) * 32, 0, 1)), raised = mean(sharps.map(v => v * lerp(0.08, 0.42, banks) * width * 0.3), 6);     // the low side stays above the land
    // the wall of dirt outside a corner; it runs on past the end of it, where riders come out wide
    const walls = sharps.map(v => Math.max(0, lerp(-1, 4.6, banks) * ease((v - 0.25) / 0.6))), sides = turns.map(v => Math.sign(v) || 1);
    for (let i = 1; i < count * (closed ? 2 : 1); i++) {
      const h = at(i), g = at(i - 1), left = walls[g] - step[g] * 4.6 / 60;
      if (left > walls[h]) { walls[h] = left; sides[h] = sides[g] }
    }
    let s = 0;
    return fine.map((p, i) => {
      // leaning into a corner, and the more so a wall of dirt along its outside to ride up on
      const sharp = sharps[i], lean = -Math.sign(turns[i]) * sharp * lerp(0.08, 0.42, banks), berm = walls[i];
      const out = {x: p[0], z: p[1], y: y[i] + raised[i], under: under[i], half: width / 2, lean, berm, wall: sides[i], bend: turns[i], s, soft: 9};
      out.soft = softOf(out);
      s += step[i];
      return out;
    });
  }
  // over how many metres beside it the land comes to the road
  const softOf = p => clamp(9 + 1.7 * Math.abs(p.y - p.under) + 1.5 * p.berm, 9, 52);
  const BERM = 5;                       // metres beyond the road's edge the wall goes on
  // over the road's middle, `side` metres to the right of it
  function across(p, side) {
    const out = -side * p.wall, u = p.berm ? clamp((out / (p.half + BERM) - 0.3) / 0.7, 0, 1) : 0;
    return p.lean * clamp(side, -p.half, p.half) + p.berm * u * u;
  }

  // ---- jumps --------------------------------------------------------------------------------------
  // a height for every metre along; `pad` a boost pad before it
  // The game's own jumps rise 5 to 12 m at 20 to 33 degrees, and fall away right behind the lip: gravity is strong, so that at
  // racing speed a rider flies only 15 to 25 m, and on a long flat top lands on it. `fly`: the part that
  // has to be straight, as shares of its length.
  const JUMPS = {
    tabletop: {name: "tabletop", long: 42, tall: 4.6, at: u => u < 0.34 ? (u / 0.34) ** 1.5 : u < 0.52 ? 1 : ease((1 - u) / 0.48)},
    double: {name: "double", long: 54, tall: 4.8, at: u => u < 0.27 ? (u / 0.27) ** 1.5 : u < 0.6 ? 1 - 0.6 * Math.sin(Math.PI * (u - 0.27) / 0.33) ** 2 : ease((1 - u) / 0.4)},
    kicker: {name: "kicker", long: 31, tall: 4.2, at: u => u < 0.5 ? (u / 0.5) ** 1.6 : ease((1 - u) / 0.5)},
    rollers: {name: "row of bumps", long: 64, tall: 1.6, at: u => Math.sin(Math.PI * 4 * u) ** 2},
    hump: {name: "hump", long: 46, tall: 4.8, at: u => Math.sin(Math.PI * u) ** 2},
    big: {name: "big jump", long: 66, tall: 8, at: u => u < 0.35 ? (u / 0.35) ** 1.5 : u < 0.46 ? 1 : ease((1 - u) / 0.54)},
    // the set pieces
    rhythm: {name: "row of jumps", long: 150, tall: 5.2, at: u => Math.sin(Math.PI * 4 * u) ** 2 * (0.8 + 0.2 * Math.sin(Math.PI * u))},
    cliff: {name: "cliff climb and drop", long: 220, tall: 21, fly: [0.5, 1], at: u => u < 0.42 ? ease(u / 0.42) : u < 0.55 ? 1 : u < 0.62 ? 1 + 0.17 * ((u - 0.55) / 0.07) ** 1.5 : 1.17 * ease((1 - u) / 0.38)},
    dip: {name: "deep dip", long: 128, tall: 10, fly: [0.5, 1], at: u => u < 0.42 ? -ease(u / 0.42) : u < 0.76 ? -1 + 1.32 * ((u - 0.42) / 0.34) ** 1.5 : 0.32 * ease((1 - u) / 0.24)},
    giant: {name: "giant jump", long: 94, tall: 12, at: u => u < 0.34 ? (u / 0.34) ** 1.5 : u < 0.44 ? 1 : ease((1 - u) / 0.56)},
  };
  // A leap: a road that comes down a mountain runs level to a lip, the ground falls away under it, and a ramp far below catches
  // it. Its height over where it lands, as shares: u along, 1 at the start and 0 at the end.
  const LEAP = [0.36, 0.43, 0.8], LIP = 0.09;
  const leapAt = u => u < 0.26 ? 1 : u < LEAP[0] ? 1 + LIP * ((u - 0.26) / (LEAP[0] - 0.26)) ** 1.5
    : u < LEAP[1] ? 1 + LIP - (0.45 + LIP) * ease((u - LEAP[0]) / (LEAP[1] - LEAP[0]) * 0.75) / ease(0.75)
      : u < LEAP[2] ? 0.55 * (1 - (u - LEAP[1]) / (LEAP[2] - LEAP[1])) ** 1.35 : 0;
  const PIECES = ["cliff", "giant", "dip", "rhythm"];
  // ---- stunt areas ------------------------------------------------------------------------------------
  // What a freestyle map is ridden for. Each is a round place, level at its edge where the tracks come in, with a
  // shape in it: at(u, v, R, k) the metres over its edge, u and v from its middle, R how far the shape may go, k how big
  // the ramps are. jumps(R, k) stand in it: {u, v: the middle of the take-off, way: 1 along u or -1, kind, tall, long, half}.
  // `sunk`: how far it goes below its edge.
  const wall = (over, slope, tall) => clamp(over * slope, 0, tall);
  const longer = k => 0.55 + 0.45 * k;     // a jump k times as tall is this much longer: bigger ones are steeper too
  const jump = (kind, u, v, way, k, half = 7) => ({kind, u, v, way, half, tall: JUMPS[kind].tall * k, long: JUMPS[kind].long * longer(k)});
  const AREAS = {
    arena: {
      name: "Arena", about: "Like the game's own freestyle stadium: tall blocks with ramps up every side to jump between, and high walls along both sides", r: 128,
      at(u, v, R, k) {
        const g = R / 114, wide = 9 * g, a = Math.abs(v);
        let y = 0;
        for (const [bu, bv, tall] of [[-58, -30, 5.4], [0, -30, 7.8], [58, -30, 5.4], [-58, 30, 5.4], [0, 30, 7.8], [58, 30, 5.4]]) {
          const p = Math.abs(u - bu * g) - wide, q = Math.abs(v - bv * g) - wide, high = tall * k;
          if (p > 24 * g || q > 24 * g) continue;
          const ramp = (over, side) => high - Math.max(0, over) * 0.52 - Math.max(0, side + 1.5) * 1.3;
          y = Math.max(y, Math.min(high, Math.max(ramp(p, q), ramp(q, p))));
        }
        const foot = 70 * g, rise = 20 * g, high = 11 * k, out = a - foot;
        if (out > 0) y = Math.max(y, (out < rise ? high * (out / rise) ** 1.9 : Math.max(0, high - Math.max(0, out - rise - 5) * 0.6)) * ease((R - 6 - Math.hypot(u, v) * 0.96) / 22));
        return y;
      },
      jumps: () => [],
    },
    terraces: {
      name: "Terraces", about: "Three levels: ramps up on one side, step-up jumps in the middle, drops to ride off", r: 110,
      at(u, v, R, k) {
        const tall = 5.4 * k, side = 36;
        const level = slope => {
          let y = 0;
          for (const step of [-0.6, -0.14, 0.32]) y += wall(u - step * R, slope, tall);
          return Math.min(y, Math.max(0, (R - u) * 0.5));                  // and a long way down at the back
        };
        const left = ease((v + 13) / 5), right = ease((v - 9) / 5);
        const y = lerp(lerp(level(0.26), level(1.1), left), level(0.5), right);
        return Math.max(0, y - Math.max(0, Math.abs(v) - side) * 0.7);
      },
      jumps: (R, k) => [-0.6, -0.14, 0.32].map(step => { const j = jump("kicker", 0, -2, 1, 0.8 * k, 7); j.u = step * R - j.long - 5; return j }),
    },
    tower: {
      name: "Stacked hill", about: "A hill on a hill: four ramps to each level, steep sides to launch off, a ridge on top", r: 104,
      at(u, v, R, k) {
        const d = Math.hypot(u, v), low = 6.4 * k, high = 7 * k, r1 = R - low / 0.36 - 1, r2 = r1 - high / 0.4 - 12;
        const ramp = turned => { const c = Math.cos(turned), s = Math.sin(turned), a = u * c + v * s, b = v * c - u * s; return 1 - ease((Math.min(Math.abs(a), Math.abs(b)) - 8) / 4) };
        const first = clamp(low - (d - r1) * lerp(0.85, 0.36, ramp(0)), 0, low), second = clamp(high - (d - r2) * lerp(0.85, 0.4, ramp(Math.PI / 4)), 0, high);
        return first + second + (d < r2 ? 2.6 * k * ease(1 - Math.abs(u) / 7) * ease((r2 - d) / 6) : 0);
      },
      jumps: () => [],
    },
    bowl: {
      name: "Bowl", about: "A big round bowl with walls to carve and fly out of, and a cone in the middle", r: 100, sunk: 9,
      at(u, v, R, k) {
        const d = Math.hypot(u, v), deep = 9, lip = 2 * k, out = d - (R - 9), t = clamp((d - (R - 9 - 25)) / 25, 0, 1);
        const y = out > 0 ? lip * (1 - ease(out / 9)) : -deep + (deep + lip) * t ** 2.1;
        return y + 6 * k * ease((22 - d) / 17);
      },
      jumps: (R, k) => [jump("tabletop", -26, 36, 1, 0.75 * k), jump("tabletop", 26, -36, -1, 0.75 * k)],
    },
    lines: {
      name: "Jump lines", about: "Three rows of jumps side by side: small, middle and big, the middle one coming back", r: 128,
      at: () => 0,
      jumps(R, k) {
        const out = [], row = (v, way, size, kinds, half) => {
          let at = -R + 4;
          for (const kind of kinds) {
            const j = jump(kind, at, v, 1, size * k, half);
            if (at + j.long > R - 4) break;
            if (way < 0) { j.u = -at; j.way = -1 }
            out.push(j); at += j.long + 8 + 8 * size * k;
          }
        };
        row(-36, 1, 0.6, ["hump", "tabletop", "rollers", "tabletop", "hump"], 7); row(0, -1, 0.95, ["tabletop", "double", "tabletop", "kicker", "hump"], 8); row(38, 1, 1.05, ["big", "big", "big", "kicker"], 9);
        return out;
      },
    },
    halfpipe: {
      name: "Half-pipe", about: "A long gully between two banks, for going up one side and across to the other", r: 112,
      at(u, v, R, k) {
        const tall = 9.5 * k, a = Math.abs(v), flat = 10, rise = 23, top = flat + rise;
        const y = a < flat ? 0 : a < top ? tall * ((a - flat) / rise) ** 1.9 : Math.max(0, tall - Math.max(0, a - top - 5) * 0.55);
        return y * ease((R - 4 - Math.abs(u)) / 20);
      },
      jumps: (R, k) => [jump("tabletop", -R * 0.72, 0, 1, 0.8 * k, 6), jump("tabletop", R * 0.72, 0, -1, 0.8 * k, 6)],
    },
    park: {
      name: "Ramp park", about: "Ramps every way round an open middle, to cross as you like", r: 112,
      at: () => 0,
      jumps(R, k) {
        const out = [], kinds = ["big", "kicker", "tabletop", "kicker", "hump", "tabletop"];
        for (let i = 0; i < 6; i++) {
          const a = i / 6 * 2 * Math.PI, j = jump(kinds[i], 0, 0, 1, 0.85 * k, 8);
          out.push({...j, turned: a, u: -j.long / 2, v: R * 0.68});
        }
        return out;
      },
    },
  };
  // Places to come upon at the end of a trail. `model`: what is built there (world_pieces.py), its front (z) `facing` the way the
  // trail comes from (-1 away from it), or down the mountain. `at` as in AREAS, u towards the trail.
  const FINDS = {
    deck: {name: "Cliff deck", about: "A deck out from the mountainside, to jump off down the slope", r: 24, model: "World deck", tris: 252, on: "side"},
    lookout: {name: "Tower", about: "Ride up round it, five floors, and jump off the top", r: 50, model: "World tower", tris: 656, facing: -1},
    crater: {name: "Hidden crater", about: "A ring of hills with one way in, to ride round the inside of and fly out of", r: 66, find: true,
      at(u, v, R) {
        const d = Math.hypot(u, v), top = R * 0.66, y = d < top ? 13 * clamp((d - 14) / (top - 14), 0, 1) ** 2 : 13 * ease((R + 8 - d) / (R + 8 - top));
        return y * (u > 0 ? ease((Math.abs(v) - 7) / 13) : 1);
      }},
    skywalk: {name: "Boardwalk", about: "A long walk of planks on stilts, with two gaps to jump", r: 84, model: "World skywalk", tris: 708, facing: -1},
    butte: {name: "Butte", about: "A table of rock with one ramp up, and sheer sides to leap off", r: 74,
      at(u, v, R) {
        const d = Math.hypot(u, v), side = clamp(17 - (d - 27) * 1.5, 0, 17), ramp = u > 0 ? clamp(17 - (u - 24) * (17 / (R - 26)), 0, 17) * ease(1 - (Math.abs(v) - 7) / 6) : 0;
        return Math.max(side, ramp) + (u < 0 && Math.abs(v) < 7 && d < 28 ? 2.2 * clamp((-u - 14) / 13, 0, 1) ** 1.8 : 0);
      }},
    stones: {name: "Stone ring", about: "Tall old stones in a ring", r: 40, model: "World stones", tris: 168, facing: -1},
  };
  // a table of rock with sheer sides, and a ramp aimed at its top which only a boosted jump gets across to
  const PERCH = {tall: 18, at: -51, r: 31, from: 32, to: 2};
  const perch = (u, v) => {
    const d = Math.hypot(u - PERCH.at, v), s = clamp(PERCH.from - u, 0, PERCH.from - PERCH.to);     // the ramp bends up for 20 m, then runs straight at 32 degrees: 12 m high
    return Math.max(PERCH.tall * clamp(1 - (d - PERCH.r) / 4.5, 0, 1), u < PERCH.to ? 0 : (s < 20 ? 0.0155 * s * s : 6.2 + (s - 20) * 0.62) * ease(1 - (Math.abs(v) - 8) / 5));
  };
  const LAUNCH = {r: 100, at: perch, model: "World prize", tris: 44, facing: 1, out: PERCH.at - 19, up: PERCH.tall, pads: [60, 40]};
  FINDS.perch = {name: "Rock table", about: "Sheer all round: only a boosted launch off the ramp gets up there", ...LAUNCH};
  FINDS.ledge = {name: "Mountain ledge", about: "A ledge on a mountainside, reached by a boosted launch across to it", ...LAUNCH, on: "foot"};
  const kindOf = kind => AREAS[kind] || FINDS[kind];
  // a jump's height at a place of its area, and whether that is its take-off (which is laid with planks)
  const TAKE_OFF = {tabletop: 0.34, double: 0.27, kicker: 0.5, big: 0.35, giant: 0.34};
  function overJump(j, u, v) {
    if (j.turned) { const c = Math.cos(j.turned), s = Math.sin(j.turned), a = u * c + v * s; v = v * c - u * s; u = a }
    const along = (u - j.u) * j.way / j.long;
    if (along <= 0 || along >= 1) return null;
    const off = Math.abs(v - j.v) - j.half, side = Math.max(3, j.tall * 1.4);
    if (off >= side) return null;
    return {y: j.tall * JUMPS[j.kind].at(along) * ease(1 - off / side), planks: off < 0.5 && along < TAKE_OFF[j.kind]};
  }
  const inside = (p, x, z) => { const dx = x - p.x, dz = z - p.z; return [dx * p.c + dz * p.s, dz * p.c - dx * p.s] };
  function overArea(p, x, z) {
    if (!p.kind || p.kind === "peak") return 0;
    const [u, v] = inside(p, x, z), R = p.r - 14;
    if (Math.hypot(u, v) >= p.r) return 0;
    let most = 0;
    const at = kindOf(p.kind)?.at;
    for (const j of p.jumps) { const o = overJump(j, u, v); if (o) most = Math.max(most, o.y) }
    return ((at ? at(u, v, R, p.k) : 0) + most) * ease((p.r - Math.hypot(u, v)) / 9);
  }
  // the surface something built there has, or 0
  function planksAt(map, x, z) {
    for (const p of map.spots) {
      if (!p.jumps || Math.hypot(x - p.x, z - p.z) > p.r) continue;
      const [u, v] = inside(p, x, z);
      if (p.jumps.some(j => overJump(j, u, v)?.planks)) return 21;
    }
    return 0;
  }

  // Puts jumps on a road that is laid; they are part of its heights from then on. The set pieces first, then as many others as
  // are wanted wherever it is straight enough to land on it again. `much` 0 to 1 how many, `feats` how many set pieces, `k` the size.
  function jumpsOn(line, closed, much, rnd, {from = 0, to = Infinity, k = 1, feats = 0, pieces = PIECES, steepest = 0.7, leaps = 0} = {}) {
    const out = [], count = line.length, total = line[count - 1].s + 3, stop = Math.min(total, to), metre = total / count;
    if (much <= 0) return out;
    const index = s => { let i = clamp(Math.round(s / metre), 0, count - 1); while (i > 0 && line[i].s > s) i--; while (i < count - 1 && line[i].s < s) i++; return i };
    // how far the road leaves the straight line between two of its places
    const strays = (a, b) => {
      const p = line[a], q = line[b], l = Math.hypot(q.x - p.x, q.z - p.z) || 1;
      let most = 0;
      for (let i = a + 1; i < b; i++) most = Math.max(most, Math.abs((line[i].x - p.x) * (q.z - p.z) - (line[i].z - p.z) * (q.x - p.x)) / l);
      return most;
    };
    function put(kind, start, size) {
      const jump = JUMPS[kind], tall = jump.tall * size, long = jump.long * longer(size), last = start + long, piece = PIECES.includes(kind);
      if (start < from || last + 18 > stop) return null;
      const a = index(start), b = index(last), clear = index(last + 16), lead = index(start - 10), [f0, f1] = jump.fly || [0, 1];
      if (strays(jump.fly ? index(start + long * f0) : lead, index(start + long * f1 + 14)) > 2 + line[a].half * 0.4) return null;
      for (let i = lead; i <= clear; i++) if (line[i].jump || Math.abs(line[i].bend) > 1 / 42) return null;
      // the land's own ups and downs are taken out under it, but not its slope
      const now = [], even = s => lerp(line[a].y, line[b].y, clamp((s - start) / long, 0, 1));
      for (let i = a; i <= b; i++) now.push(even(line[i].s) + tall * jump.at(clamp((line[i].s - start) / long, 0, 1)));
      for (let i = 0; i < now.length; i++) {
        if (now[i] < DRY - 0.4) return null;
        const up = i ? (now[i] - now[i - 1]) / (line[a + i].s - line[a + i - 1].s) : 0;
        if (up > steepest || up < -steepest) return null;
      }
      // on a slope down there is no take-off, and up a hill nothing to land on
      const base = (line[b].y - line[a].y) / long;
      if (base > 0.19 || base < (piece ? -0.08 : -0.32)) return null;
      for (let i = index(start - (base < -0.03 ? 45 : 30)); i < lead; i++) if (Math.abs(line[i].bend) > 1 / 36) return null;     // and out of one first
      for (let i = clear; i <= index(last + (base < -0.1 ? 48 : 28)); i++) if (Math.abs(line[i].bend) > (line[i].s < last + 24 ? 1 / 58 : 1 / 40)) return null;     // no tight corner to land in
      now.forEach((y, i) => { const p = line[a + i]; p.y = y; p.jump = true; p.soft = Math.max(p.soft, softOf(p)); p.berm = 0 });
      for (let i = index(start - 22); i <= index(last + 22); i++) { const p = line[i], off = Math.max(start - p.s, p.s - last, 0); p.lean *= ease(off / 22); p.berm *= ease(off / 22) }
      const before = line[lead], next = line[Math.min(count - 1, lead + 1)], l = Math.hypot(next.x - before.x, next.z - before.z) || 1;
      const j = {kind, s: start, long, tall, x: line[a].x, z: line[a].z,
        pad: (piece && kind !== "rhythm" || kind === "big" || rnd() < 0.25) && start > 60 ? {x: before.x, z: before.z, dx: (next.x - before.x) / l, dz: (next.z - before.z) / l} : null};
      out.push(j);
      return j;
    }
    // down a mountain
    function leap(start, long) {
      const last = start + long;
      if (start < from || last + 14 > stop) return null;
      const a = index(start), b = index(last), high = line[a].y, low = line[b].y, down = high - low;
      if (down < 15 || down > 58 || down / long < 0.13) return null;
      if (strays(index(start + long * 0.14), index(start + long * 0.84)) > 2 + line[a].half * 0.45) return null;
      for (let i = a; i <= b; i++) if (line[i].jump || Math.abs(line[i].bend) > 1 / 42) return null;
      for (let i = b; i <= index(last + 65); i++) if (Math.abs(line[i].bend) > 1 / 48) return null;     // room to slow down
      for (let i = a; i <= b; i++) {
        const p = line[i];
        p.y = low + down * leapAt(clamp((p.s - start) / long, 0, 1)); p.jump = true; p.soft = Math.max(p.soft, softOf(p)); p.berm = 0;
      }
      for (let i = index(start - 22); i <= index(last + 22); i++) { const p = line[i], off = Math.max(start - p.s, p.s - last, 0); p.lean *= ease(off / 22); p.berm *= ease(off / 22) }
      const j = {kind: "leap", s: start, long, tall: down, x: line[a].x, z: line[a].z, pad: null};
      out.push(j);
      return j;
    }
    if (leaps > 0) for (let s = from; s < stop;) {
      let made = null;
      for (const long of [165, 140, 115, 95]) if ((made = leap(s, long))) break;
      s += made ? made.long + 20 + 40 * rnd() : 6;
    }
    const roll = (list) => { list = [...list]; for (let i = list.length - 1; i > 0; i--) { const j = rnd() * (i + 1) | 0; [list[i], list[j]] = [list[j], list[i]] } return list };
    // set pieces, each kind once before any comes twice
    const many = feats > 0 ? Math.max(1, Math.round(total / lerp(2600, 480, feats))) : 0, bag = [];
    const places = [];
    for (let at = from; at < stop; at += 9) places.push(at);
    for (let n = 0; n < many; n++) {
      if (!bag.length) bag.push(...roll(pieces));
      const size = k * lerp(0.7, 1, feats) * (0.85 + 0.25 * rnd()), tries = roll(places);
      // the kind whose turn it is, or else the next there is room for
      const goes = part => { for (let i = bag.length - 1; i >= 0; i--) if (tries.some(at => put(bag[i], at, size * part))) { bag.splice(i, 1); return true } return false };
      if (![1, 0.8, 0.62].some(goes)) break;
    }
    const gap = lerp(260, 12, much ** 0.6), kinds = ["tabletop", "tabletop", "double", "double", "kicker", "hump", "rollers", "big", "big"];
    let next = from + gap * rnd();
    while (next < stop) {
      let made = null;
      for (const kind of roll(kinds)) if ((made = put(kind, next, k * (0.8 + 0.4 * rnd())) || put(kind, next, k * 0.6))) break;
      next += made ? made.long + gap * (0.8 + 0.6 * rnd()) : 7;
    }
    return out.sort((a, b) => a.s - b.s);
  }

  // boost pads up a long climb, one about every 90 m
  function climbPads(line, jumps) {
    const out = [];
    let last = -1e9;
    for (let i = 0; i + 14 < line.length; i++) {
      const p = line[i], q = line[i + 14], n = line[i + 1], l = Math.hypot(n.x - p.x, n.z - p.z) || 1;
      if (p.s < 120 || p.s - last < 90 || (q.y - p.y) / (q.s - p.s) < 0.17 || Math.abs(p.bend) > 1 / 60) continue;
      if (p.jump || q.jump || jumps.some(j => j.pad && Math.hypot(j.pad.x - p.x, j.pad.z - p.z) < 40)) continue;
      out.push({x: p.x, z: p.z, dx: (n.x - p.x) / l, dz: (n.z - p.z) / l}); last = p.s;
    }
    return out;
  }
  const HEAT = [4, 7];                  // seconds of boost until it is too hot, and to cool down again (challenges.h)
  const sizeOf = tall => lerp(0.55, 1.45, tall / 100);

  // ---- all of it but the ground's grids -----------------------------------------------------------
  function plan(choices) {
    const c = {...DEFAULTS, ...choices}, s = SETTINGS[c.setting] || SETTINGS.forest, race = c.mode === "race" || c.mode === "death";
    let ground = landOf(c); const rnd = random(c.route + 90001), kind = c.road || s.road;
    const out = {choices: c, setting: s, roads: [], lines: [], jumps: [], pads: [], spots: [], start: null, water: null};
    if (s.sea || s.shallow || c.water > 0) out.water = {level: WATER, colour: s.water[0], murk: s.water[1]};

    if (race) {
      let loop = raceLoop(c, ground, rnd);
      // the start where it is straightest and most level for a good way
      const count = loop.length, gap = lengthOf(loop, true) / count, before = Math.ceil(70 / gap), after = Math.ceil(100 / gap);
      let least = Infinity, first = 0;
      for (let i = 0; i < count; i++) {
        let sum = 0;
        for (let k = -before; k <= after; k++) {
          const p = loop[(i + k + count) % count], q = loop[(i + k + 1 + count) % count];
          sum += Math.abs(bend(loop, i + k, true)) * 900 + Math.abs(ground.height(...p) - ground.height(...q)) + (ground.height(...p) < 1 ? 2 : 0);
        }
        if (sum < least) { least = sum; first = i }
      }
      loop = [...loop.slice(first), ...loop.slice(0, first)];
      loop = drawnOut(c, loop, rnd);
      const peaks = racePeaks(c, loop, rnd), land = withPeaks(ground, peaks, c.land);
      out.peaks = peaks; ground = land;
      const points = evenly(loop, 20, true).map(p => p.map(v => +v.toFixed(2)));
      out.roads.push({kind, width: c.width, route: true, points});
      const line = lay(points, true, c.width, ground.height, {steepest: Math.max(lerp(0.14, 0.26, c.feats / 100), peaks.length ? 0.33 : 0), banks: c.banks / 100});
      out.lap = line[line.length - 1].s;
      out.jumps = jumpsOn(line, true, c.jumps / 100, rnd, {from: 110, to: out.lap - 90, k: sizeOf(c.tall), feats: c.feats / 100, leaps: c.peaks});
      out.climbs = climbPads(line, out.jumps);
      out.lines.push({line, closed: true});
      const p = line[0], q = line[2], l = Math.hypot(q.x - p.x, q.z - p.z);
      out.start = {x: p.x, z: p.z, ahead: [(q.x - p.x) / l, (q.z - p.z) / l]};
      if (c.mode === "death") deathRun(c, out);
    } else if (c.mode === "hill") ground = hillClimb(c, ground, rnd, kind, out);
    else if (c.mode === "tower") ground = towerRun(c, ground, rnd, out);
    else ground = freestyle(c, ground, rnd, kind, out);

    // as many of the pads as wanted; those a launch ramp needs to be of any use stay
    const some = random(c.route + 4711);
    out.pads = [...out.boosts || [], ...[...out.climbs || [], ...out.jumps.filter(j => j.pad).map(j => j.pad)].filter(() => some() * 100 < c.pads)].slice(0, 100);
    out.height = shaped(ground.height, out);
    out.tone = ground.tone; out.raised = ground.raised;
    out.objects = scenery(c, s, out);
    out.name = nameOf(c);
    return out;
  }

  // ---- challenges: gates to go through against a clock (src/decomp/challenges.h) -----------------------------
  // How long a rider takes from one metre of a road to another, at `speed` on the level: slower uphill and round corners.
  function rideTime(line, from, to, speed) {
    let sum = 0;
    for (let i = 1; i < line.length; i++) {
      const p = line[i - 1], q = line[i], long = q.s - p.s;
      if (q.s <= from || p.s >= to || long <= 0) continue;
      const up = Math.max(0, p.jump || q.jump ? 0 : (q.y - p.y) / long);
      sum += long / (speed * clamp(1 - 0.9 * up, 0.4, 1) * clamp(1 - Math.abs(p.bend) * 7, 0.6, 1));
    }
    return sum;
  }
  const GOOD = {gold: 21, silver: 18.5, bronze: 16};             // metres a second on the level
  const gateAt = (line, s, half) => {
    const p = line.reduce((b, q) => Math.abs(q.s - s) < Math.abs(b.s - s) ? q : b);
    return {x: p.x, y: p.y, z: p.z, r: +(half + 5).toFixed(1), s: p.s, half, turn: 0};
  };
  // each gate looks along the road; and none of them where riders are in the air over it
  function lookAhead(line, gates) {
    for (const g of gates) {
      const i = Math.min(line.length - 2, line.findIndex(p => p.s === g.s)), p = line[i], q = line[i + 1];
      g.turn = Math.atan2(q.x - p.x, q.z - p.z);
    }
  }
  const clearOf = (jumps, s, step) => {
    for (let d = 0; d <= step; d += 4) for (const t of [s + d, s - d]) if (!jumps.some(j => t > j.s - 6 && t < j.s + j.long + 22)) return t;
    return s;
  };

  // Round and round a loop, each checkpoint giving a few seconds more, and fewer each time. The seconds are such that a good
  // rider lasts some laps; medals are how far riders of three speeds get.
  function deathRun(c, out) {
    const line = out.lines[0].line, count = clamp(Math.round(out.lap / 110), 4, 60), gap = out.lap / count;
    out.gates = [];
    for (let i = 1; i < count; i++) out.gates.push(gateAt(line, clearOf(out.jumps, i * gap, gap * 0.35), c.width / 2));
    out.gates.push({...gateAt(line, 0, c.width / 2)});
    lookAhead(line, out.gates);
    const tight = c.clock / 100, each = v => rideTime(line, 0, out.lap, v) / count, one = each(GOOD.silver);
    const time = Math.round(one * 2.5), add = +(one * lerp(1.8, 1.25, tight)).toFixed(1), last = Math.max(count, Math.round(count * lerp(2.6, 1.3, tight)));
    const less = Math.max(0.01, +(2 * (time + last * (add - one)) / (last * (last - 1))).toFixed(2)), least = 1;
    const far = v => { let left = time, n = 0; const t = each(v); while (n < 2000 && (left -= t) > 0) left += Math.max(least, add - less * n++); return n };
    out.challenge = {type: "death", time, add: [add, less, least], medals: [far(GOOD.gold), far(GOOD.silver), far(GOOD.bronze)]};
    const m = out.challenge.medals; m[1] = Math.min(m[1], m[0] - 1); m[2] = Math.max(1, Math.min(m[2], m[1] - 1));
  }

  // One great mountain and a road up it in steps, from its foot to its top. The more it winds, the longer and the less steep.
  function hillClimb(c, ground, rnd, kind, out) {
    const half = c.size / 2, r = Math.min(half - 220, lerp(330, 640, c.peaks / 100) * (c.size > 2048 ? 1.3 : 1)), wind = lerp(0.12, 1.05, c.twisty / 100), tall = r * lerp(0.3, 0.42, c.peaks / 100) * lerp(0.9, 1.15, Math.min(1, wind * 1.5));
    out.peaks = [{x: 0, z: 0, r, form: "point", tall}];
    const land = withPeaks(ground, out.peaks, c.land), way = rnd() < 0.5 ? 1 : -1, first = rnd() * 2 * Math.PI;
    // a spiral with a few swings in it, that does not cross itself
    const outer = r * 1.06, swings = 2 + 3 * wind + rnd() * 2, wide = Math.min(26, outer / (wind + 1) * 0.12), phase = rnd() * 6, points = [];
    for (let i = 0; i <= 200; i++) {
      const t = i / 200, d = outer * (1 - t) + 14, a = first + way * (2 * Math.PI * wind * t + wide * Math.sin(phase + t * swings * 2 * Math.PI) * Math.min(1, t * 6) * Math.min(1, (1 - t) * 4) / Math.max(60, d));
      points.push([Math.cos(a) * d, Math.sin(a) * d]);
    }
    const road = evenly(rounded(smoothed(evenly(points, 16), 4), 30), 26).map(p => p.map(v => +v.toFixed(2)));
    const line = lay(road, false, c.width, land.height, {steepest: 0.5, banks: c.banks / 100}), total = line[line.length - 1].s;
    // in steps: a level stretch to get up speed and jump on, then a climb, never steeper than a quad gets up
    const most = lerp(0.42, 0.56, c.hills / 100), steps = Math.max(2, Math.round(total / 150)), base = line.map(p => p.y), at = s => { const i = line.findIndex(p => p.s >= s); return base[i < 0 ? base.length - 1 : i] };
    for (const p of line) {
      const n = Math.min(steps - 1, Math.floor(p.s / total * steps)), a = n * total / steps, b = (n + 1) * total / steps, up = (at(b) - at(a)) / (b - a);
      const level = clamp(1 - Math.max(0, up) / most, 0, 0.55), u = (p.s - a) / (b - a);
      if (up <= 0.05) continue;
      const v = clamp((u - level) / (1 - level), 0, 1);
      p.y = lerp(at(a), at(b), u < level ? 0.06 * u / (level || 1) : 0.06 + 0.94 * v);
    }
    for (let t = 0; t < 2; t++) { const y = line.map(p => p.y); line.forEach((p, i) => { let sum = 0, n = 0; for (let k = -2; k <= 2; k++) if (y[i + k] !== undefined) { sum += y[i + k]; n++ } p.y = sum / n }) }
    // and nowhere steeper than that: what is too high is cut away, from the foot up
    for (let i = 1; i < line.length; i++) line[i].y = Math.min(line[i].y, line[i - 1].y + (most + 0.02) * (line[i].s - line[i - 1].s));
    for (const p of line) p.y = Math.min(p.y, line[line.length - 1].y);       // the top is the top
    for (const p of line) { const t = ease(Math.min(p.s, total - p.s) / 26); p.lean *= t; p.berm *= t; p.y = Math.max(p.y, DRY); p.soft = softOf(p) }
    const top = line[line.length - 1], foot = line[0];
    out.spots.push({x: foot.x, z: foot.z, y: foot.y, r: 26, kind: "", soft: 45, k: 1, c: 1, s: 0, jumps: []}, {x: 0, z: 0, y: top.y, r: 22, kind: "peak", soft: 36, k: 1, c: 1, s: 0, jumps: []});
    out.jumps = jumpsOn(line, false, c.jumps / 100, rnd, {from: 70, to: total - 30, k: sizeOf(c.tall) * 0.85, feats: c.feats / 100 * 0.6, pieces: ["giant", "rhythm"]});
    out.climbs = climbPads(line, out.jumps);
    out.roads.push({kind, width: c.width, points: road}); out.lines.push({line, closed: false});
    const count = clamp(Math.round(total / 130), 3, 40);
    out.gates = [];
    for (let i = 1; i < count; i++) out.gates.push(gateAt(line, clearOf(out.jumps, i * total / count, 40), c.width / 2));
    lookAhead(line, out.gates);
    out.gates.push({x: 0, y: top.y, z: 0, r: 16, s: total, half: 12, turn: Math.atan2(-top.x, -top.z)});
    const times = Object.values(GOOD).map(v => rideTime(line, 0, total, v) + 1.5), time = Math.ceil(times[1] * lerp(1.7, 1.12, c.clock / 100));
    out.climb = {long: total, tall: top.y - foot.y};
    out.challenge = {type: "hill", ...(c.boost === "heat" ? {boost: [...HEAT]} : {}), time, medals: [+times[0].toFixed(1), +times[1].toFixed(1), +((times[1] + time) / 2).toFixed(1)]};
    const q = line[3], l = Math.hypot(q.x - foot.x, q.z - foot.z) || 1;
    out.start = {x: foot.x, z: foot.z, ahead: [(q.x - foot.x) / l, (q.z - foot.z) / l]};
    return land;
  }

  // A course high up, of pieces that follow on each other from platform to platform, each with a checkpoint: whoever falls off
  // is put back at the last. The pieces are world_pieces.py's COURSE: how far each leads (to the right, ahead, up, quarters turned
  // to the right), how many triangles, half its deck's width, and how fast a good rider takes it (metres a second).
  const COURSE = {
    "Course ramp": {to: [0, 36, 10, 0], tris: 156, half: 5, speed: 12},
    "Course platform": {to: [0, 14, 0, 0], tris: 44, half: 7, speed: 12},
    "Course goal": {to: [0, 20, 0, 0], tris: 116, half: 8, speed: 12},
    "Course wide run": {to: [0, 24, 0, 0], tris: 12, half: 4, speed: 15},
    "Course narrow run": {to: [0, 24, 0, 0], tris: 12, half: 2.5, speed: 12},
    "Course beam": {to: [0, 24, 0, 0], tris: 12, half: 1.5, speed: 8},
    "Course wide climb": {to: [0, 26, 5, 0], tris: 44, half: 4, speed: 13},
    "Course narrow climb": {to: [0, 26, 5, 0], tris: 44, half: 2.5, speed: 11},
    "Course wide right": {to: [14, 14, 0, 1], tris: 120, half: 4, speed: 9},
    "Course wide left": {to: [-14, 14, 0, -1], tris: 120, half: 4, speed: 9},
    "Course narrow right": {to: [14, 14, 0, 1], tris: 120, half: 2.5, speed: 7},
    "Course narrow left": {to: [-14, 14, 0, -1], tris: 120, half: 2.5, speed: 7},
    "Course bumps": {to: [0, 30, 0, 0], tris: 164, half: 4, speed: 11},
    "Course slalom": {to: [0, 30, 0, 0], tris: 48, half: 5.5, speed: 6},
    "Course gap": {to: [0, 36, 0, 0], tris: 72, half: 4, speed: 14},
    "Course big gap": {to: [0, 42, 0, 0], tris: 72, half: 4, speed: 15},
  };
  function towerRun(c, ground, rnd, out) {
    const slim = c.narrow / 100, air = c.jumps / 100, steps = clamp(Math.round(c.steps), 2, 16);
    // what may come between two platforms, and how often; the narrow and the far only when it is to be hard
    const straight = [["wide run", 2 - 1.8 * slim], ["narrow run", 2.4 * slim], ["beam", Math.max(0, slim - 0.4) * 3], ["wide climb", 2 - slim], ["narrow climb", 1.6 * slim],
      ["bumps", 0.7], ["slalom", 0.25 + 0.7 * slim], ["gap", 2.2 * air], ["big gap", Math.max(0, air - 0.55) * 3]];
    const corners = narrow => rnd() < 0.5 ? [narrow + " right", narrow + " left"] : [narrow + " left", narrow + " right"];
    const pickOne = (list, last) => {
      const open = list.filter(([n]) => n !== last), all = open.reduce((s, q) => s + q[1], 0); let k = rnd() * all;
      return (open.find(q => (k -= q[1]) <= 0) || open[0])[0];
    };
    let best = null;
    for (let go = 0; go < 60 && !(best && best.gates.length === steps + 1); go++) {
      const parts = [], gates = [], seen = []; let x = 0, z = 0, y = 0, turn = 0, stuck = false;
      const put = name => {
        const label = "Course " + name, p = COURSE[label], [right, ahead, up, quarter] = p.to, s = Math.sin(turn * Math.PI / 2), k = Math.cos(turn * Math.PI / 2);
        const at = (u, v) => [x + k * u + s * v, z - s * u + k * v], own = [];
        for (let i = 1; i <= 6; i++) {              // along its middle; a corner bends
          const t = i / 6, a = t * Math.PI / 2, [px, pz] = quarter ? at(right * (1 - Math.cos(a)), ahead * Math.sin(a)) : at(0, ahead * t);
          own.push([px, pz, p.half, parts.length]);
        }
        // nothing over or under what is there already: posts go all the way down
        if (own.some(q => seen.some(o => o[3] < parts.length - 1 && Math.hypot(o[0] - q[0], o[1] - q[1]) < o[2] + q[2] + 5))) return false;
        parts.push({label, x, z, y, turn, long: quarter ? 22 : ahead}); seen.push(...own);
        [x, z] = at(right, ahead); y += up; turn += quarter;
        return true;
      };
      const stop = name => {
        const from = [x, z, turn];
        if (!put(name)) return false;
        const p = parts[parts.length - 1], t = from[2] * Math.PI / 2, far = name === "goal" ? 12 : 7;
        gates.push({x: from[0] + Math.sin(t) * far, z: from[1] + Math.cos(t) * far, up: p.y, r: name === "goal" ? 9 : 8, turn: t, half: 3.4, s: parts.length});
        return true;
      };
      put("ramp"); stop("platform");
      for (let n = 1; n <= steps && !stuck; n++) {
        let count = 2 + (rnd() < 0.35 + 0.3 * slim ? 1 : 0), bendAt = rnd() < 0.8 ? Math.floor(rnd() * count) : -1, last = "", owed = "";
        for (let i = 0; i < count && !stuck; i++) {
          const kind = rnd() < slim * 1.1 - 0.1 ? "narrow" : "wide";
          if (owed && i === bendAt) bendAt++;
          let ways = owed ? [owed] : i === bendAt ? corners(kind) : [pickOne(y > 34 ? straight.filter(q => !/climb/.test(q[0])) : straight, last)]      /* as high as its posts are long */;
          owed = "";
          if (/gap/.test(ways[0]) && i && last !== "wide run") { owed = ways[0]; ways = ["wide run"]; count++ }      // room to get up speed first
          stuck = !ways.some(put) && !corners(kind).some(put);
          last = stuck ? "" : parts[parts.length - 1].label.slice(7);
        }
        stuck = stuck || !stop(n === steps ? "goal" : "platform");
      }
      if (!stuck && gates.length === steps + 1 || !best || gates.length > best.gates.length) best = {parts, gates, done: !stuck, seen};
    }
    if (!best.done) {                               // no room for all of it: it ends at the last platform there was
      const last = best.gates[best.gates.length - 1].s;
      best.parts = best.parts.slice(0, last); best.parts[last - 1].label = "Course goal";
    }
    // in the middle of the map, over a level floor
    const xs = best.seen.map(p => p[0]), zs = best.seen.map(p => p[1]), mx = (Math.min(...xs) + Math.max(...xs)) / 2, mz = (Math.min(...zs) + Math.max(...zs)) / 2;
    const reach = Math.max(...best.seen.map(p => Math.hypot(p[0] - mx, p[1] - mz))) + 45;
    let sum = 0, n = 0;
    for (let a = 0; a < 6.2; a += 0.4) for (const d of [0.3, 0.7, 1]) { sum += ground.height(Math.cos(a) * reach * d, Math.sin(a) * reach * d); n++ }
    const floor = Math.max(DRY + 0.8, sum / n), land = ground.height;
    ground = {...ground, height: (px, pz) => { const y0 = land(px, pz), t = ease((Math.hypot(px, pz) - reach) / 130); return lerp(floor + clamp((y0 - floor) * 0.05, -0.6, 0.6), y0, t) }};
    out.builds = []; out.gates = []; let good = 0;
    for (const p of best.parts) {
      const q = COURSE[p.label];
      out.builds.push({model: p.label, x: p.x - mx, z: p.z - mz, y: p.y + floor, turn: p.turn * Math.PI / 2, tris: q.tris, r: 13 + Math.abs(q.to[1]) / 2, half: q.half, to: q.to, kind: "course"});
      good += p.long / q.speed;
    }
    for (const g of best.gates) out.gates.push({x: g.x - mx, z: g.z - mz, y: g.up + floor, high: true, r: g.r, turn: g.turn, half: g.half, s: g.s});
    const top = Math.max(...best.parts.map(p => p.y)), long = best.parts.reduce((s, p) => s + p.long, 0);
    good += 2;
    out.tower = {long, tall: top, reach};
    out.challenge = {type: "tower", time: Math.ceil(good * lerp(5, 2.2, c.clock / 100)), fall: [5, 0], medals: [+good.toFixed(1), +(good * 1.35).toFixed(1), +(good * 1.8).toFixed(1)]};
    out.start = {x: -mx, z: -mz - 24, ahead: [0, 1]};
    return ground;
  }

  // a freestyle map: stunt areas over the land, tracks with jumps that flow from each to the next, and a run down from
  // the highest hill
  function freestyle(c, ground, rnd, kind, out) {
    const half = c.size / 2, room = half - 330, ways = () => wayfinder(ground.height, c.size, c.size > 4096 ? 32 : c.size > 2048 ? 20 : 16);
    let find = c.peaks > 0 ? null : ways();
    const k = 0.7 + 0.7 * c.ramps / 100, grow = lerp(0.95, 1.4, c.ramps / 100), gap = clamp(1.1 * room / Math.sqrt(c.spots) - 190, 200, 750), spots = out.spots, apart = (a, b) => long2([a.x, a.z], [b.x, b.z]) - a.r - b.r;
    // every kind that is wanted once before any comes twice
    const wanted = c.areas.filter(a => AREAS[a]);
    let bag = [];
    const nextKind = () => {
      if (!bag.length) { bag = [...wanted]; for (let i = bag.length - 1; i > 0; i--) { const j = rnd() * (i + 1) | 0; [bag[i], bag[j]] = [bag[j], bag[i]] } }
      return bag.pop() || "";
    };
    const place = (x, z, kind2, r) => {
      const area = AREAS[kind2], turned = rnd() * 2 * Math.PI, p = {x, z, r, kind: kind2, k, c: Math.cos(turned), s: Math.sin(turned), soft: 70, jumps: area ? area.jumps(r - 14, k) : []};
      let sum = 0;
      for (let i = 0; i < 48; i++) sum += ground.height(x + Math.cos(i) * r * (i % 6 + 1) / 6, z + Math.sin(i) * r * (i % 6 + 1) / 6);
      p.y = Math.max(DRY + 0.3 + (area?.sunk || 0), sum / 48);
      return p;
    };
    if (c.areas.includes("peak") || !wanted.length) {              // the highest place there is room on
      let best = null, high = -Infinity;
      for (let i = 0; i < 900; i++) {
        const x = (rnd() * 2 - 1) * room, z = (rnd() * 2 - 1) * room, y = ground.height(x, z);
        if (y > high) { high = y; best = [x, z] }
      }
      if (c.peaks > 0) {
        const high2 = c.peaks / 100, most = lerp(240, 430, high2) * (c.size > 4096 ? 1.25 : 1), free = (x, z) => half - 90 - Math.max(Math.abs(x), Math.abs(z));
        const add = (x, z, r, form) => out.peaks.push({x, z, r, form, tall: Math.min(lerp(40, 180, high2) * (c.size > 4096 ? 1.2 : 1), r * 0.45)});
        out.peaks = [];
        add(...best, Math.min(most, free(...best)), "point");
        // the others well apart, each of another form
        const many = Math.max(1, Math.round((c.size / 4096) ** 1.3 * lerp(1.6, 5, high2)));
        for (let n = 1; n < many; n++) {
          const r = most * (0.72 + 0.28 * rnd());
          let at = null, far = 0;
          for (let t = 0; t < 200; t++) {
            const x = (rnd() * 2 - 1) * (half - 90 - r), z = (rnd() * 2 - 1) * (half - 90 - r), d = Math.min(...out.peaks.map(p => long2([x, z], [p.x, p.z]) - (p.r + r) * 0.92));
            if (d > far) { far = d; at = [x, z] }
          }
          if (at) add(...at, r, ["crater", "mesa", "point"][(n - 1) % 3]);
        }
        ground = withPeaks(ground, out.peaks, c.land); high = ground.height(...best);
      }
      find = find || ways();
      const p = place(...best, "peak", 24);
      p.y = Math.max(DRY, high); p.soft = 45; spots.push(p); find.use([best], 150, 40);
      for (const q of (out.peaks || []).slice(1)) { spots.push({...(q.form === "mesa" ? place(q.x, q.z, "stones", 40) : place(q.x, q.z, "summit", 26)), soft: 45, find: true, top: true}); find.use([[q.x, q.z]], 100, 40) }
    }
    find = find || ways();
    for (let i = 0; i < c.spots; i++) {
      const kind2 = nextKind(), r = Math.round((AREAS[kind2]?.r || 50) * grow);
      let best = null, most = -Infinity;
      for (let t = 0; t < 26; t++) {              // near the others, but with room between; the first in the middle
        const want = i || t ? [(rnd() * 2 - 1) * room, (rnd() * 2 - 1) * room] : [0, 0], [x, z] = find.settle(...want, 200), at = {x, z, r};
        const near = Math.min(...spots.filter(p => p.kind !== "peak" && !p.find).map(p => apart(p, at)), 1e4), any = Math.min(...spots.map(p => apart(p, at)), 1e4);
        if (any < 120 || Math.max(Math.abs(x), Math.abs(z)) + r > half - 75) continue;
        if ((out.peaks || []).some(p => long2([x, z], [p.x, p.z]) < p.r * 0.95 + r)) continue;
        const score = i ? -Math.abs(near - gap) : -Math.hypot(x, z);
        if (score > most) { most = score; best = at }
      }
      if (!best) continue;
      spots.push(place(best.x, best.z, kind2, r));
      find.use([[best.x, best.z]], r + 70, 40);
    }
    // places to come upon: wherever nothing else is near, and decks half way up the mountains
    const kinds = Object.keys(FINDS), finds = Math.round((c.size / 4096) ** 1.15 * 17 * c.finds / 100);
    for (let i = 0, turn = rnd() * kinds.length | 0; i < finds; i++) {
      const id = kinds[(i + turn) % kinds.length], f = FINDS[id], onSide = !!f.on, foot = f.on === "foot", list = out.peaks || [];
      if (onSide && !list.length) continue;
      let best = null, most = -Infinity;
      for (let t = 0; t < 30; t++) {
        let at;
        if (onSide) {
          const p = list[rnd() * list.length | 0], a = rnd() * 2 * Math.PI, d = p.r * (foot ? 0.72 + 0.3 * rnd() : 0.4 + 0.22 * rnd()), x = p.x + Math.cos(a) * d, z = p.z + Math.sin(a) * d;
          const e = 12, gx = ground.height(x + e, z) - ground.height(x - e, z), gz = ground.height(x, z + e) - ground.height(x, z - e), l = Math.hypot(gx, gz) || 1;
          at = {x, z, r: f.r, way: [-gx / l, -gz / l], steep: l / (2 * e)};
          if (at.steep < (foot ? 0.1 : 0.22) || at.steep > (foot ? 0.42 : 9) || ground.height(x, z) < (foot ? 5 : 14)) continue;
        } else {
          const [x, z] = find.settle((rnd() * 2 - 1) * (half - 170), (rnd() * 2 - 1) * (half - 170), 120);
          at = {x, z, r: f.r};
          if (list.some(p => long2([x, z], [p.x, p.z]) < p.r * 0.9 + f.r)) continue;
        }
        const near = Math.min(...spots.map(p => apart(p, at)), 1e4);
        if (near < 90 || Math.max(Math.abs(at.x), Math.abs(at.z)) + f.r > half - 75) continue;
        const score = Math.min(near, 500) + (at.steep || 0) * 300;
        if (score > most) { most = score; best = at }
      }
      if (!best) continue;
      spots.push({...place(best.x, best.z, id, f.r), soft: foot ? 45 : onSide ? 26 : 55, find: true, way: best.way});
      find.use([[best.x, best.z]], f.r + 40, 40);
      if (best.way) find.use((foot ? [-60, -90] : [60, 90, 120]).map(d => [best.x + best.way[0] * d, best.z + best.way[1] * d]), 34, 60);      // no trail where riders land
    }
    // riders start at an area, not up a mountain
    const first = Math.max(0, spots.findIndex(p => p.kind !== "peak" && !p.find));
    spots.unshift(...spots.splice(first, 1));
    // each joined to the nearest of those already joined, then more so that there are ways round
    const pairs = [], joined = [0], left = spots.map((_, i) => i).slice(1), centre = spots.map(p => [p.x, p.z]);
    while (left.length) {
      let near = Infinity, pick = null;
      for (const a of joined) for (const b of left) { const d = long2(centre[a], centre[b]); if (d < near) { near = d; pick = [a, b] } }
      pairs.push(pick); joined.push(pick[1]); left.splice(left.indexOf(pick[1]), 1);
    }
    for (let i = 0; i < spots.length; i++) {
      const order = spots.map((p, n) => [long2(centre[n], centre[i]), n]).sort((a, b) => a[0] - b[0]).slice(1, 4);
      const has = n => pairs.filter(q => q.includes(n)).length;
      for (const [, n] of order) if (!pairs.some(([a, b]) => a === i && b === n || a === n && b === i) && (has(i) < (spots[i].find && !spots[i].top ? 1 : 2) || rnd() < (spots[i].find ? 0.12 : 0.35))) pairs.push([i, n]);
    }
    const flat = shaped(ground.height, {spots: spots.map(p => ({...p, kind: ""})), lines: []});
    for (const [a, b] of pairs) {
      const A = spots[a], B = spots[b];
      let way = find.find(centre[a], centre[b]);
      // a climb too short for its height goes round by one side
      const need = Math.abs(A.y - B.y) / 0.34 + A.r + B.r, has = lengthOf(rounded(smoothed(evenly(way, 16), 10), 22), false);
      if (has < need) {
        const l = long2(centre[a], centre[b]) || 1, [dx, dz] = [(centre[b][0] - centre[a][0]) / l, (centre[b][1] - centre[a][1]) / l], far = Math.sqrt(Math.max(0, need * need - l * l)) / 2 + 20;
        const sides = [-1, 1, -1.35, 1.35, -0.75, 0.75].map(k => [(centre[a][0] + centre[b][0]) / 2 - dz * far * k, (centre[a][1] + centre[b][1]) / 2 + dx * far * k]).filter(q => Math.max(Math.abs(q[0]), Math.abs(q[1])) < half - 110);
        const free = q => Math.min(...spots.filter(p => p !== A && p !== B).map(p => long2(q, [p.x, p.z]) - p.r), 60);
        const by = sides.sort((p, q) => free(q) - free(p))[0];
        if (by) way = [...find.find(centre[a], by), ...find.find(by, centre[b]).slice(1)];
      }
      find.use(way.slice(8, -8), 80, 6);
      way = smoothed(evenly(way, 16), 10);
      // from edge to edge: what is inside belongs to the area
      let i = 0, j = way.length - 1;
      while (i < j && long2(way[i], centre[a]) < A.r) i++;
      while (j > i && long2(way[j], centre[b]) < B.r) j--;
      if (j - i < 2) continue;
      const edge = (p, at) => { const l = long2([p.x, p.z], at) || 1, far = Math.max(2, p.r - 8) / l; return [p.x + (at[0] - p.x) * far, p.z + (at[1] - p.z) * far] };
      way = evenly(rounded(evenly([edge(A, way[i]), ...way.slice(i, j + 1), edge(B, way[j])], 16), 22), 34).map(p => p.map(v => +v.toFixed(2)));
      if (way.length < 3) continue;
      const small = A.find || B.find, down = [A, B].some(p => p.top || p.kind === "peak" || p.kind === "deck"), wide = Math.max(7, c.width * (small ? 0.6 : down ? 1 : 0.85));
      const line = lay(way, false, wide, flat, {steepest: down ? 0.32 : 0.24, banks: c.banks / 100}), total = line[line.length - 1].s;
      // level with the areas where it comes in, and what that takes spread over as much of the track as it needs
      for (const [goal, from] of [[A.y, p => p.s], [B.y, p => total - p.s]]) {
        const off = goal - (from(line[0]) ? line[line.length - 1] : line[0]).y, reach = clamp(Math.abs(off) * 11, 45, total * 0.9);
        for (const p of line) { const t = from(p) / reach; if (t < 1) p.y += off * (1 - ease(t)) }
      }
      // and no steeper than need be between the two: halfway between the lowest and the highest road that keeps to that
      const most = Math.max(0.4, Math.abs(A.y - B.y) / total * 1.03), low = [], high = [], end = line.length - 1;
      line.forEach((p, i) => { p.y = clamp(p.y, Math.max(line[0].y - most * p.s, line[end].y - most * (total - p.s)), Math.min(line[0].y + most * p.s, line[end].y + most * (total - p.s))); low.push(p.y); high.push(p.y) });
      for (let i = 1; i <= end; i++) { const d = most * (line[i].s - line[i - 1].s); low[i] = Math.min(low[i], low[i - 1] + d); high[i] = Math.max(high[i], high[i - 1] - d) }
      for (let i = end - 1; i >= 0; i--) { const d = most * (line[i + 1].s - line[i].s); low[i] = Math.min(low[i], low[i + 1] + d); high[i] = Math.max(high[i], high[i + 1] - d) }
      line.forEach((p, i) => p.y = (low[i] + high[i]) / 2);
      for (const p of line) { const t = ease(Math.min(p.s, total - p.s) / 26); p.lean *= t; p.berm *= t }          // comes in level
      for (const p of line) { p.y = Math.max(p.y, DRY - 0.3); p.soft = Math.max(p.soft, softOf(p)) }
      // ridden from the peak down, and the others from their first end
      const jumps = jumpsOn(line, false, c.jumps / 100 * (small ? 0.55 : 1), rnd, {from: 26, to: total - 4, k: sizeOf(c.tall) * (small ? 0.8 : 1), feats: c.feats / 100 * (small ? 0 : down ? 1 : 0.8), steepest: 0.72, leaps: c.peaks, pieces: down ? ["giant", "rhythm", "giant", "cliff"] : PIECES});
      out.roads.push({kind, width: +wide.toFixed(1), points: way});
      out.jumps.push(...jumps); out.lines.push({line, closed: false});
    }
    // each find turned to the trail that comes to it, and what is built there
    out.builds = []; out.boosts = [];
    const now = shaped(ground.height, {spots, lines: out.lines});
    for (const p of spots) {
      const f = FINDS[p.kind];
      if (!f) continue;
      const end = out.lines.flatMap(l => [l.line[0], l.line[l.line.length - 1]]).sort((a, b) => long2([a.x, a.z], [p.x, p.z]) - long2([b.x, b.z], [p.x, p.z]))[0] || {x: p.x + 1, z: p.z};
      const l = Math.hypot(end.x - p.x, end.z - p.z) || 1, to = p.way || [(end.x - p.x) / l, (end.z - p.z) / l];
      [p.c, p.s] = to;
      if (!f.model) continue;
      const k = f.facing || 1, off = f.out ?? (p.way ? p.r - 6 : 0);
      for (const u of f.pads || []) out.boosts.push({x: p.x + to[0] * u, z: p.z + to[1] * u, dx: -to[0], dz: -to[1]});
      if (f.on === "side") {                    // the way with the longest drop that has no trail under it
        const base = Math.atan2(p.way[0], p.way[1]);
        let best = null, most = 7;
        for (let i = -9; i <= 9; i++) {
          const a = base + i * 0.13, f0 = [Math.sin(a), Math.cos(a)], at = d => { const about = {}, y = now(p.x + f0[0] * d, p.z + f0[1] * d, about) - p.y; return {y, over: about.over} };
          if (Math.abs(at(off).y) > 0.4 || Math.abs(at(off - 8).y) > 0.4) continue;
          if ([14, 22, 30, 38, 52, 66, 80].some(d => { const q = at(off + d); return q.over < 6 || q.y > (d > 20 ? -2 : 0.5) })) continue;
          const drop = -at(off + 60).y - Math.abs(i) * 0.6;
          if (drop > most) { most = drop; best = f0 }
        }
        if (!best) { p.kind = "summit"; continue }
        to[0] = best[0]; to[1] = best[1]; p.c = best[0]; p.s = best[1];
      }
      out.builds.push({model: f.model, x: p.x + to[0] * off, z: p.z + to[1] * off, y: p.y + (f.up || 0), turn: Math.atan2(to[0] * k, to[1] * k), tris: f.tris, r: p.kind === "deck" ? 44 : p.r, kind: p.kind});
    }
    for (const p of spots) for (const j of p.jumps) out.jumps.push({kind: j.kind, tall: j.tall, long: j.long, area: p.kind});
    // the start: where the first track comes to the first area, looking at it
    const p = spots[0], end = out.lines.flatMap(l => [l.line[0], l.line[l.line.length - 1]]).sort((a, b) => long2([a.x, a.z], centre[0]) - long2([b.x, b.z], centre[0]))[0];
    const at = end || {x: p.x + p.r - 6, z: p.z}, l = Math.hypot(p.x - at.x, p.z - at.z) || 1;
    out.start = {x: at.x, z: at.z, ahead: [(p.x - at.x) / l, (p.z - at.z) / l]};
    return ground;
  }

  // the land with the level places, roads and jumps in it: height(x, z)
  function shaped(land, {spots, lines}) {
    const box = 32, grid = new Map(), key = (i, k) => i * 65536 + k;
    lines.forEach(({line, closed}) => {
      for (let i = 0; i < line.length - (closed ? 0 : 1); i++) {
        const a = line[i], b = line[(i + 1) % line.length], reach = a.half + Math.max(a.soft, b.soft) + 1 + (a.berm || b.berm ? BERM : 0);
        const x1 = Math.floor((Math.max(a.x, b.x) + reach) / box), z1 = Math.floor((Math.max(a.z, b.z) + reach) / box);
        for (let c = Math.floor((Math.min(a.x, b.x) - reach) / box); c <= x1; c++) for (let r = Math.floor((Math.min(a.z, b.z) - reach) / box); r <= z1; r++) {
          const at = key(c + 32768, r + 32768);
          (grid.get(at) || grid.set(at, []).get(at)).push(a, b);
        }
      }
    });
    const height = (x, z, about) => {
      let y = land(x, z);
      for (const p of spots) {
        const d = Math.hypot(x - p.x, z - p.z);
        if (d < p.r + p.soft) y = lerp(p.y, y, ease((d - p.r) / p.soft)) + (d < p.r ? overArea(p, x, z) : 0);
      }
      const near = grid.get(key(Math.floor(x / box) + 32768, Math.floor(z / box) + 32768));
      let over = 1e9;
      if (near) {
        // the closest road decides; where two meet they are mixed by how near each is
        let sum = 0, weight = 0, most = 0;
        const seen = [];
        for (let i = 0; i < near.length; i += 2) {
          const a = near[i], b = near[i + 1], dx = b.x - a.x, dz = b.z - a.z, l2 = dx * dx + dz * dz || 1, px = x - a.x, pz = z - a.z;
          const t = clamp((px * dx + pz * dz) / l2, 0, 1), soft = lerp(a.soft, b.soft, t);
          const side = (px * dz - pz * dx) / Math.sqrt(l2), raw = Math.hypot(px - dx * t, pz - dz * t) - a.half, d = raw - (side * a.wall < 0 ? BERM * Math.min(1, lerp(a.berm, b.berm, t)) : 0);
          if (d >= soft) continue;
          const had = seen.find(q => q.line === a.of);
          over = Math.min(over, d);
          if (had && had.raw <= raw) continue;
          const now = had || (seen.push({line: a.of}), seen[seen.length - 1]);
          now.raw = raw; now.w = d <= 0 ? 1 : ease(1 - d / soft);
          now.goal = lerp(a.y, b.y, t) + lerp(across(a, side), across(b, side), t);
        }
        for (const q of seen) { const w = q.w ** 3 + 1e-6; sum += q.goal * w; weight += w; most = Math.max(most, q.w) }
        if (weight) y = lerp(y, sum / weight, most);
      }
      if (about) about.over = over;
      return y;
    };
    lines.forEach((l, i) => l.line.forEach(p => p.of = i));
    return height;
  }

  // ---- what stands on it ---------------------------------------------------------------------------
  const MOST_THINGS = 3600;               // course.js: the game has room for 4000
  function scenery(c, s, map) {
    const rnd = random(c.scenery + 40009), clumps = makeNoise(c.scenery + 11), out = [], half = c.size / 2 - 40;
    const near = new Map(), box = 16, taken = (x, z, gap) => {
      const i = Math.floor(x / box), k = Math.floor(z / box);
      for (let a = i - 1; a <= i + 1; a++) for (let b = k - 1; b <= k + 1; b++) for (const q of near.get(a * 65536 + b) || [])
        if (Math.hypot(q[0] - x, q[1] - z) < Math.max(gap, q[2])) return true;
      return false;
    };
    const put = (model, x, z, part, turn, gap, more) => {
      const at = Math.floor(x / box) * 65536 + Math.floor(z / box);
      (near.get(at) || near.set(at, []).get(at)).push([x, z, gap]);
      out.push({model, x, z, y: map.height(x, z), part, turn, ...more});
    };
    // The game's own arrow boards, on the outside of sharp corners where a rider coming in looks: on top of the bank, not behind
    // it. As on the original tracks a "right" board stands where the road turns right, its front (z) towards the riders.
    for (const {line, closed} of map.lines) {
      if (!closed) continue;
      const n = line.length, gap = (line[n - 1].s - line[0].s) / (n - 1) || 1, on = k => line[((k % n) + n) % n], many = m => Math.round(m / gap);
      const way = i => Math.abs(on(i).bend) < 1 / 52 ? 0 : Math.sign(on(i).bend);
      for (let i = 0; i < n; i++) {
        const side = way(i);
        if (!side || way(i - 1) === side) continue;
        let long = 1;
        while (long < n && way(i + long) === side) long++;
        if (long * gap < 14) continue;
        for (let s = Math.min(22, long * gap * 0.7), k = 0; k < 4 && s <= long * gap + 1; s += 27, k++) {
          const p = on(i + many(s)), q = on(i + many(s) + 1), from = on(i + many(s - 34)), l = Math.hypot(q.x - p.x, q.z - p.z) || 1;
          // right of the way ahead is (ahead z, -ahead x); the outside is the other side from the turn
          const ox = -(q.z - p.z) / l * side, oz = (q.x - p.x) / l * side, edge = p.half + (p.berm > 0.5 ? BERM : 1.5);
          const x = p.x + ox * (edge + 2), z = p.z + oz * (edge + 2), about = {};
          let top = map.height(x, z, about);
          if (about.over < 1.5) continue;
          for (const d of [edge - 1, edge, edge + 1]) top = Math.max(top, map.height(p.x + ox * d, p.z + oz * d) - 0.3);
          put(`GEN_${map.setting.sign}_sign_${side > 0 ? "right" : "left"}`, x, z, 1.15, Math.atan2(from.x - x, from.z - z), 5, {corner: side, y: top});
        }
      }
    }
    const wanted = Math.round(MOST_THINGS * (c.trees / 100) ** 1.4 * clamp((c.size / 4096) ** 0.8 * 1.3, 0.72, 1));
    if (!wanted) return out;
    const share = s.plants.reduce((sum, p) => sum + p[1], 0), roads = map.lines.flatMap(l => l.line.filter((_, i) => i % 8 === 0));
    const before = out.length;
    for (let t = 0; t < wanted * 14 && out.length - before < wanted; t++) {
      let x, z;
      if (rnd() < 0.62 && roads.length) {       // most of it where it is seen from the road
        const p = roads[rnd() * roads.length | 0], a = rnd() * 2 * Math.PI, far = p.half + 6 + 150 * rnd() ** 1.6;
        x = p.x + Math.cos(a) * far; z = p.z + Math.sin(a) * far;
      } else { x = (rnd() * 2 - 1) * half; z = (rnd() * 2 - 1) * half }
      if (Math.abs(x) > half || Math.abs(z) > half) continue;
      let pick = rnd() * share, k = 0;
      while ((pick -= s.plants[k][1]) > 0 && k < s.plants.length - 1) k++;
      const [model, , small, large, how] = s.plants[k];
      if (how.clump && clumps.many(x / 95, z / 95, 2) < rnd() * 0.5 - 0.18) continue;
      const about = {}, y = map.height(x, z, about), gap = how.gap || 2.5;
      if (about.over < 5 + gap * 0.3 || y < (how.low ?? 0.9) || y > (how.high ?? 1e9)) continue;
      if (map.spots.some(p => Math.hypot(p.x - x, p.z - z) < p.r + 6)) continue;
      if ((map.builds || []).some(b => Math.hypot(b.x - x, b.z - z) < b.r)) continue;
      const slope = Math.hypot(map.height(x + 3, z) - y, map.height(x, z + 3) - y) / 3;
      if (slope > (how.steep ?? 0.8) || taken(x, z, gap)) continue;
      put(model, x, z, lerp(small, large, rnd()), rnd() * 2 * Math.PI, gap, {slope});
    }
    return out;
  }

  // ---- the ground as the editor and the game hold it --------------------------------------------------
  // heights (cells + 1)², surfaces cells²; `rows` rows at a time, so a page can show how far it is
  function* fill(map, cells, rows = 64) {
    const c = map.choices, step = c.size / cells, half = c.size / 2, wide = cells + 1, s = map.setting, about = {};
    const heights = new Float32Array(wide * wide), surfaces = new Uint8Array(cells * cells), over = new Float32Array(wide * wide);
    for (let r = 0; r < wide; r++) {
      for (let i = 0; i < wide; i++) { heights[r * wide + i] = map.height(i * step - half, r * step - half, about); over[r * wide + i] = about.over }
      if (r % rows === rows - 1) yield {done: r / wide, heights, surfaces};
    }
    const shoulder = {sand: 11, dirt: 6, gravel: 8, snow: 17, mud: 14, tarmac: 8}[map.roads[0]?.kind] || 6;
    for (let r = 0; r < cells; r++) for (let i = 0; i < cells; i++) {
      const n = r * wide + i, a = heights[n], b = heights[n + 1], d = heights[n + wide], e = heights[n + wide + 1];
      const slope = Math.hypot(b + e - a - d, d + e - a - b) / (2 * step), x = (i + 0.5) * step - half, z = (r + 0.5) * step - half, tone = map.tone(x, z);
      const spot = map.spots.some(p => Math.hypot(p.x - x, p.z - z) < p.r + tone * 14);
      surfaces[r * cells + i] = planksAt(map, x, z) || (over[n] < 1.2 + tone * 5 || spot ? shoulder : slope > 0.5 + tone * 0.2 && map.raised && map.raised(x, z) > 12 ? (map.setting.road === "snow" ? (slope > 0.75 ? 64 : 68) : 64) : s.ground((a + b + d + e) / 4, slope, tone));
    }
    yield {done: 1, heights, surfaces};
  }

  const NAMES = {
    dunes: [["Amber", "Golden", "Dusty", "Lost", "Scorpion", "Burning", "Silent", "Camel"], ["Dunes", "Sands", "Drift", "Ridge", "Waves", "Mile"]],
    forest: [["Timber", "Mossy", "Wolf", "Cedar", "Hollow", "Elk", "Misty", "Raven"], ["Run", "Ridge", "Woods", "Creek", "Trail", "Valley"]],
    snow: [["Frozen", "White", "Avalanche", "Bitter", "Polar", "Crystal", "Howling", "Silver"], ["Pass", "Peak", "Summit", "Gulch", "Slopes", "Ridge"]],
    canyon: [["Red", "Copper", "Rattlesnake", "Broken", "Vulture", "Rusty", "Devil's", "Thunder"], ["Canyon", "Mesa", "Gorge", "Cliffs", "Gulch", "Butte"]],
    islands: [["Coral", "Pirate", "Turtle", "Palm", "Castaway", "Blue", "Parrot", "Lagoon"], ["Isle", "Bay", "Key", "Cove", "Shores", "Beach"]],
    swamp: [["Gator", "Murky", "Bullfrog", "Rotten", "Cypress", "Foggy", "Leech", "Bayou"], ["Bog", "Swamp", "Mire", "Hollow", "Flats", "Marsh"]],
  };
  function nameOf(c) {
    const rnd = random(c.land * 31 + c.route), [a, b] = NAMES[c.setting];
    return a[rnd() * a.length | 0] + " " + b[rnd() * b.length | 0];
  }

  return {SETTINGS, DEFAULTS, JUMPS, AREAS, FINDS, COURSE, planksAt, plan, fill, across, bend, tightest, lengthOf};
})();
