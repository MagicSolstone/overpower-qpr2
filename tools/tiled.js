// A large map's ground in the track editor: tiles fetched from tiled.py as they
// are looked at or changed, a coarse picture of the whole map for far away, the
// brushes, their undo, and saving only the tiles that changed.
"use strict";

const Tiled = (() => {
  const N = 64, P = N + 1, HEIGHTS = P * P, BYTES = 2 * HEIGHTS + N * N, EVERY = 8, PER = N / EVERY;
  // the surfaces a large map can be painted with, and the picture the game gives each
  const KINDS = [
    {name: "Grass", surface: 9, game: "Forest/FO_grass1", colour: [86, 112, 54]},
    {name: "Dirt", surface: 5, game: "Swamp/Dry_Mud_track", colour: [128, 96, 66]},
    {name: "Loose dirt", surface: 6, game: "Swamp/Dry_Mud_track", colour: [146, 112, 80]},
    {name: "Sand", surface: 10, game: "Dunes/DU_sand_smooth", colour: [186, 160, 110]},
    {name: "Loose sand", surface: 11, game: "Dunes/DU_sand_smooth", colour: [202, 178, 130]},
    {name: "Gravel (rock)", surface: 8, game: "Dunes/DU_newRock_plain", colour: [128, 122, 116]},
    {name: "Snow", surface: 16, game: "Glacier/GL_snow_flat_01", colour: [232, 236, 240]},
    {name: "Mud", surface: 13, game: "Swamp/Big_Tracks_Mud", colour: [78, 74, 60]},
    {name: "Tarmac", surface: 2, game: "Stadium/ST_asphalt", colour: [104, 106, 108]},
    {name: "Loose mud", surface: 14, game: "Swamp/Big_Tracks_Mud", colour: [92, 88, 70]},
    {name: "Loose snow", surface: 17, game: "Glacier/GL_snow_flat_01", colour: [216, 224, 234]},
    {name: "Ice", surface: 19, game: "Glacier/GL_snow_ice_black", colour: [150, 180, 200]},
    {name: "Wood planks", surface: 21, game: "Stadium/ST_wood_plank2", colour: [144, 104, 64]},
    {name: "Sand bank", surface: 12, game: "Dunes/DU_sand_grass2", colour: [160, 160, 112]},
    // from 64 the number is only a look: ground_grid.c's Ground_Drive says how it drives
    {name: "Rock face", surface: 64, game: "Forest/FO_rockface", colour: [112, 104, 96]},
    {name: "Moss", surface: 65, game: "Forest/FO_moss", colour: [80, 104, 48]},
    {name: "Forest gravel", surface: 66, game: "Forest/FO_gravel", colour: [136, 128, 112]},
    {name: "Concrete", surface: 67, game: "Stadium/ST_concrete_001", colour: [160, 160, 160]},
    {name: "Rocky snow", surface: 68, game: "Glacier/GL_rocks_snow_01", colour: [192, 200, 208]}];
  let map = null, serial = 0;
  let arrived = () => {};

  const kindOf = surface => KINDS.find(k => k.surface === surface) || KINDS[5];   // rock

  async function binary(url) {
    const r = await fetch(url);
    if (!r.ok) throw new Error((await r.json()).error || r.status);
    return r.arrayBuffer();
  }

  // spec: terrain.json's description of a large map
  async function open(key, spec) {
    const mine = ++serial;
    map = null;
    const data = await binary(`/api/tiles/${key}/overview`);
    if (mine !== serial) return;
    const tiles = spec.tiles, wide = tiles * PER + 1;
    map = {key, spec, tiles, cells: tiles * N, wide,
      far: new Int16Array(data.slice(0, 2 * wide * wide)), kinds: new Uint8Array(data.slice(2 * wide * wide)),
      loaded: new Map(), asked: new Set(), queue: [], versions: new Uint32Array(tiles * tiles),
      changed: new Set(), record: null};
  }
  function close() { serial++; map = null }

  // ---- tiles ---------------------------------------------------------------
  // the tile if it is here; else it is asked for, with whatever else is wanted now
  function tile(tx, tz) {
    if (!map || tx < 0 || tz < 0 || tx >= map.tiles || tz >= map.tiles) return null;
    const at = tz * map.tiles + tx, found = map.loaded.get(at);
    if (found) return found;
    if (!map.asked.has(at)) {
      map.asked.add(at); map.queue.push(at);
      if (map.queue.length === 1) setTimeout(fetchQueued);
    }
    return null;
  }
  async function fetchQueued() {
    const m = map;
    while (m && m === map && m.queue.length) {
      const some = m.queue.splice(0, 64);
      try {
        const data = await binary(`/api/tiles/${m.key}?t=` + some.map(at => `${at % m.tiles}.${at / m.tiles | 0}`).join(","));
        some.forEach((at, i) => {
          const from = i * BYTES;
          m.loaded.set(at, {at, height: new Int16Array(data.slice(from, from + 2 * HEIGHTS)),
            surface: new Uint8Array(data.slice(from + 2 * HEIGHTS, from + BYTES)), mesh: null, dirty: false});
        });
      } catch (error) {
        for (const at of some) m.asked.delete(at);
        console.error(error);
        return;
      }
      if (m === map) arrived();
    }
  }

  // waits for the full tile under a point; false where the map has none
  async function ready(x, z) {
    if (!map) return false;
    const s = map.spec, across = s.spacing * N, tx = Math.floor((x - s.x) / across), tz = Math.floor((z - s.z) / across);
    if (tx < 0 || tz < 0 || tx >= map.tiles || tz >= map.tiles) return false;
    for (let i = 0; i < 100 && !tile(tx, tz); i++) await new Promise(done => setTimeout(done, 50));
    if (!tile(tx, tz)) throw new Error("the ground there could not be read");
    return true;
  }

  // ---- what is where --------------------------------------------------------
  // the height in metres at a point of the map, from the full tile where it is
  // loaded (split into triangles as the game splits it), else from the far view
  function height(x, z) {
    if (!map) return null;
    const s = map.spec, gx = (x - s.x) / s.spacing, gz = (z - s.z) / s.spacing;
    if (gx < 0 || gz < 0 || gx > map.cells || gz > map.cells) return null;
    const i = Math.min(map.cells - 1, gx | 0), k = Math.min(map.cells - 1, gz | 0);
    const t = map.loaded.get((k / N | 0) * map.tiles + (i / N | 0));
    if (t) {
      const n = (k % N) * P + (i % N), h = t.height, fx = gx - i, fz = gz - k;
      const a = h[n], b = h[n + 1], c = h[n + P], d = h[n + P + 1];
      return s.y0 + s.yStep * (fx + fz <= 1 ? a + (b - a) * fx + (c - a) * fz : d + (c - d) * (1 - fx) + (b - d) * (1 - fz));
    }
    const fi = gx / EVERY, fk = gz / EVERY, a = Math.min(map.wide - 2, fi | 0), b = Math.min(map.wide - 2, fk | 0);
    const u = fi - a, v = fk - b, n = b * map.wide + a, h = map.far;
    return s.y0 + s.yStep * ((h[n] * (1 - u) + h[n + 1] * u) * (1 - v) + (h[n + map.wide] * (1 - u) + h[n + map.wide + 1] * u) * v);
  }

  // every tile holding grid point (c, r): two along a shared edge, four at a corner
  function holding(c, r, visit) {
    const last = map.tiles - 1;
    for (let tz = Math.max(0, (r - 1) / N | 0); tz <= Math.min(last, r / N | 0); tz++)
      for (let tx = Math.max(0, (c - 1) / N | 0); tx <= Math.min(last, c / N | 0); tx++)
        visit(tx, tz, (r - tz * N) * P + (c - tx * N));
  }
  function raw(c, r) {                  // the stored value; the tiles are loaded
    c = Math.max(0, Math.min(map.cells, c)); r = Math.max(0, Math.min(map.cells, r));
    const tx = Math.min(map.tiles - 1, c / N | 0), tz = Math.min(map.tiles - 1, r / N | 0);
    const t = map.loaded.get(tz * map.tiles + tx);
    return t ? t.height[(r - tz * N) * P + (c - tx * N)] : null;
  }

  // ---- changing it ------------------------------------------------------------
  function touched(t) {
    if (map.record && !map.record.has(t.at))
      map.record.set(t.at, {height: t.height.slice(), surface: t.surface.slice()});
    t.dirty = true; map.versions[t.at]++; map.changed.add(t.at);
  }
  function setHeight(c, r, value) {
    value = Math.max(-32767, Math.min(32767, Math.round(value)));
    holding(c, r, (tx, tz, n) => {
      const t = map.loaded.get(tz * map.tiles + tx);
      if (t.height[n] === value) return;
      touched(t); t.height[n] = value;
    });
    if (c % EVERY === 0 && r % EVERY === 0) map.far[(r / EVERY) * map.wide + c / EVERY] = value;
  }
  function setSurface(c, r, surface) {
    const t = map.loaded.get((r / N | 0) * map.tiles + (c / N | 0)), n = (r % N) * N + (c % N);
    if (t.surface[n] !== surface) { touched(t); t.surface[n] = surface }
    if (c % EVERY === 0 && r % EVERY === 0) map.kinds[(r / EVERY) * (map.wide - 1) + c / EVERY] = surface;
  }

  // one step of a brush round (x, z); false while the tiles it needs are on the way
  function brush(x, z, b, dt, level) {
    if (!map) return false;
    const s = map.spec, R = b.radius, step = s.spacing;
    const low = v => Math.max(0, Math.floor((v - R) / step)), high = (v, top) => Math.min(top, Math.ceil((v + R) / step));
    const c0 = low(x - s.x), c1 = high(x - s.x, map.cells), r0 = low(z - s.z), r1 = high(z - s.z, map.cells);
    let here = true;
    for (let tz = Math.max(0, (r0 - 2) / N | 0); tz <= Math.min(map.tiles - 1, (r1 + 1) / N | 0); tz++)
      for (let tx = Math.max(0, (c0 - 2) / N | 0); tx <= Math.min(map.tiles - 1, (c1 + 1) / N | 0); tx++)
        if (!tile(tx, tz)) here = false;
    if (!here) return false;
    if (b.tool === "paint") {
      const surface = KINDS[b.kind].surface, reach = Math.max(R, step * 0.6);
      for (let r = r0; r <= Math.min(r1, map.cells - 1); r++)
        for (let c = c0; c <= Math.min(c1, map.cells - 1); c++)
          if (Math.hypot(s.x + (c + 0.5) * step - x, s.z + (r + 0.5) * step - z) <= reach) setSurface(c, r, surface);
      return true;
    }
    // smoothing reads the neighbours as they were before this step
    const width = c1 - c0 + 3, old = b.mode === "smooth" ? new Int16Array(width * (r1 - r0 + 3)) : null;
    if (old) for (let r = r0 - 1; r <= r1 + 1; r++) for (let c = c0 - 1; c <= c1 + 1; c++)
      old[(r - r0 + 1) * width + (c - c0 + 1)] = raw(c, r);
    const unit = 1 / s.yStep, target = (level - s.y0) * unit;
    for (let r = r0; r <= r1; r++)
      for (let c = c0; c <= c1; c++) {
        const d = Math.hypot(s.x + c * step - x, s.z + r * step - z) / R;
        if (d >= 1) continue;
        const w = (1 - d * d) ** 2, now = raw(c, r);
        if (now === -32768) continue;
        if (b.mode === "raise") setHeight(c, r, now + b.strength * 1.5 * w * dt * unit);
        else if (b.mode === "lower") setHeight(c, r, now - b.strength * 1.5 * w * dt * unit);
        else if (b.mode === "flatten") {
          // full strength out to 0.7 of the brush, and never less than one step of the
          // stored height, so the ground ends exactly on the level and not a little off
          const goal = Math.round(target), diff = goal - now;
          let move = diff * Math.min(1, (d < 0.7 ? 1 : w / 0.2601) * dt * b.strength);
          // (not at the rim, which has to stay a slope however long the brush is held)
          if (d < 0.7 && Math.abs(move) < 1) move = Math.sign(diff) * Math.min(1, Math.abs(diff));
          setHeight(c, r, now + move);
        }
        else if (b.mode === "cliff") setHeight(c, r, target + b.strength * unit);
        else {
          const n = (r - r0 + 1) * width + (c - c0 + 1);
          const around = (old[n - 1] + old[n + 1] + old[n - width] + old[n + width]) / 4;
          setHeight(c, r, now + (around - now) * Math.min(1, w * dt * b.strength * 1.25));
        }
      }
    return true;
  }

  // ---- for shaping along a line (shape.js) ----------------------------------------
  // the heights as a grid in metres; load() waits for the tiles under some boxes
  // [x0, z0, x1, z1]
  function grid() {
    const s = map.spec;
    return {x: s.x, z: s.z, step: s.spacing, cells: map.cells,
      async load(boxes) {
        const wanted = new Set(), side = N * s.spacing, last = map.tiles - 1;
        const part = v => Math.max(0, Math.min(last, Math.floor(v / side)));
        for (const [x0, z0, x1, z1] of boxes)
          for (let tz = part(z0 - s.z - 2 * s.spacing); tz <= part(z1 - s.z + 2 * s.spacing); tz++)
            for (let tx = part(x0 - s.x - 2 * s.spacing); tx <= part(x1 - s.x + 2 * s.spacing); tx++) wanted.add(tz * map.tiles + tx);
        for (let i = 0; i < 600; i++) {
          if ([...wanted].filter(at => !tile(at % map.tiles, at / map.tiles | 0)).length === 0) return;
          await new Promise(done => setTimeout(done, 50));
        }
        throw new Error("the ground there could not be read");
      },
      get(c, r) { const v = raw(c, r); return v === null || v === -32768 ? null : s.y0 + v * s.yStep },
      set(c, r, h) { setHeight(c, r, (h - s.y0) / s.yStep) }};
  }

  // ---- undo and saving ----------------------------------------------------------
  // from now on each tile is kept in `into` as it was before its first change
  function record(into) { if (map) map.record = into }
  // put kept tiles back; returns them as they were, for redo
  function swap(kept) {
    const now = new Map();
    if (!map) return now;
    for (const [at, was] of kept) {
      const t = map.loaded.get(at);
      now.set(at, {height: t.height.slice(), surface: t.surface.slice()});
      t.height.set(was.height); t.surface.set(was.surface);
      t.dirty = true; map.versions[at]++; map.changed.add(at);
      const tx = at % map.tiles, tz = at / map.tiles | 0;
      for (let r = 0; r <= PER; r++) for (let c = 0; c <= PER; c++)
        map.far[(tz * PER + r) * map.wide + tx * PER + c] = t.height[r * EVERY * P + c * EVERY];
      for (let r = 0; r < PER; r++) for (let c = 0; c < PER; c++)
        map.kinds[(tz * PER + r) * (map.wide - 1) + tx * PER + c] = t.surface[r * EVERY * N + c * EVERY];
    }
    map.record = null;
    return now;
  }

  const base64 = bytes => {
    let text = "";
    for (let i = 0; i < bytes.length; i += 8192) text += String.fromCharCode(...bytes.subarray(i, i + 8192));
    return btoa(text);
  };
  // send the changed tiles, 256 at a time; returns how many there were
  async function save(post) {
    if (!map) return 0;
    const changed = [...map.changed];
    for (let i = 0; i < changed.length; i += 256) {
      await post(`/api/tiles/${map.key}`, {tiles: changed.slice(i, i + 256).map(at => {
        const t = map.loaded.get(at), bytes = new Uint8Array(BYTES);
        bytes.set(new Uint8Array(t.height.buffer)); bytes.set(t.surface, 2 * HEIGHTS);
        return {x: at % map.tiles, z: at / map.tiles | 0, data: base64(bytes)};
      })});
      for (const at of changed.slice(i, i + 256)) map.changed.delete(at);
    }
    return changed.length;
  }

  // ---- triangles for the 3D view -------------------------------------------------
  // x, y, z, u, v per corner, one list for each picture
  function add(groups, kind, x0, z0, x1, z1, a, b, c, d) {
    const out = groups.get(kind.game) || groups.set(kind.game, []).get(kind.game);
    const put = (x, y, z) => out.push(x, y, z, x / 8, -z / 8);
    put(x0, a, z0); put(x0, c, z1); put(x1, b, z0); put(x1, b, z0); put(x0, c, z1); put(x1, d, z1);
  }
  // a loaded tile, every `step`th height
  function tileTriangles(t, step) {
    const s = map.spec, groups = new Map(), h = t.height, y = v => s.y0 + v * s.yStep;
    const left = s.x + (t.at % map.tiles) * N * s.spacing, top = s.z + (t.at / map.tiles | 0) * N * s.spacing;
    for (let r = 0; r < N; r += step) for (let c = 0; c < N; c += step) {
      const n = r * P + c, a = h[n], b = h[n + step], d = h[n + step * P], e = h[n + step * P + step];
      if (a === -32768 || b === -32768 || d === -32768 || e === -32768) continue;
      add(groups, kindOf(t.surface[r * N + c]), left + c * s.spacing, top + r * s.spacing,
        left + (c + step) * s.spacing, top + (r + step) * s.spacing, y(a), y(b), y(d), y(e));
    }
    return groups;
  }
  // tiles of the far view, all but those drawn in full
  function farTriangles(tiles) {
    const s = map.spec, groups = new Map(), h = map.far, side = EVERY * s.spacing, y = v => s.y0 + v * s.yStep;
    for (const at of tiles) {
      const tx = at % map.tiles, tz = at / map.tiles | 0;
      for (let r = tz * PER; r < (tz + 1) * PER; r++) for (let c = tx * PER; c < (tx + 1) * PER; c++) {
        const n = r * map.wide + c;
        add(groups, kindOf(map.kinds[r * (map.wide - 1) + c]), s.x + c * side, s.z + r * side,
          s.x + (c + 1) * side, s.z + (r + 1) * side, y(h[n]), y(h[n + 1]), y(h[n + map.wide]), y(h[n + map.wide + 1]));
      }
    }
    return groups;
  }

  // the whole map from above, one pixel for each cell of the far view
  function picture() {
    if (!map) return null;
    const n = map.wide - 1, c = document.createElement("canvas");
    c.width = c.height = n;
    const g = c.getContext("2d"), data = g.createImageData(n, n), h = map.far, unit = map.spec.yStep;
    for (let r = 0; r < n; r++) for (let col = 0; col < n; col++) {
      const at = r * map.wide + col, colour = kindOf(map.kinds[r * n + col]).colour;
      const light = Math.max(0.55, Math.min(1.45, 1 + (h[at] - h[at + 1]) * unit * 0.06 + (h[at] * unit - 20) * 0.008));
      const o = ((n - 1 - r) * n + col) * 4;
      for (let k = 0; k < 3; k++) data.data[o + k] = colour[k] * light;
      data.data[o + 3] = 255;
    }
    g.putImageData(data, 0, 0);
    return c;
  }

  return {N, KINDS, open, close, tile, ready, height, brush, grid, record, swap, save, tileTriangles, farTriangles, picture,
    get map() { return map },
    get changed() { return map ? map.changed.size : 0 },
    onArrived(fn) { arrived = fn },
  };
})();
