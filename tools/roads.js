// A large map's trails in the Studio: the kinds, the same smooth curve roads.py
// writes for the game, and the strip that shows one on the ground.
"use strict";

const Roads = (() => {
  const PIECE = 4;
  // in roads.h's order; `square` pictures run up and down instead of across
  const KINDS = [
    {name: "Sand", kind: "sand", game: "Dunes/DU_sand_tracks"},
    {name: "Dirt", kind: "dirt", game: "Industrial/IN_tracks_05"},
    {name: "Gravel", kind: "gravel", game: "Forest/FO_track2"},
    {name: "Snow", kind: "snow", game: "Glacier/GL_snow_tracks"},
    {name: "Mud", kind: "mud", game: "Swamp/Big_Tracks_Mud", square: true},
    {name: "Tarmac", kind: "tarmac", game: "Industrial/IN_track_asphalt"}];
  const kindOf = kind => KINDS.find(k => k.kind === kind) || KINDS[1];

  const steps = (b, c) => Math.max(1, Math.ceil(Math.hypot(c[0] - b[0], c[1] - b[1]) / PIECE));
  // where in curve() each point of the trail is; a route's last entry is its first point again
  function marks(trail) {
    const points = trail.points, count = points.length, out = [0];
    for (let i = 0; i < (trail.route && count >= 3 ? count : count - 1); i++) out.push(out[i] + steps(points[i], points[(i + 1) % count]));
    return out;
  }

  // Catmull-Rom through the points, as roads.py's curve(): [x, z, width]; a race route closes
  function curve(trail) {
    const points = trail.points, count = points.length, closed = !!trail.route && count >= 3;
    const at = i => points[closed ? (i + count) % count : Math.max(0, Math.min(count - 1, i))];
    const wide = p => p[2] === undefined ? trail.width : p[2];
    const out = [[points[0][0], points[0][1], wide(points[0])]];
    for (let i = 0; i < (closed ? count : count - 1); i++) {
      const a = at(i - 1), b = at(i), c = at(i + 1), d = at(i + 2);
      const parts = steps(b, c);
      for (let n = 1; n <= parts; n++) {
        const t = n / parts;
        out.push([...[0, 1].map(k => 0.5 * (2 * b[k] + (c[k] - a[k]) * t + (2 * a[k] - 5 * b[k] + 4 * c[k] - d[k]) * t * t
          + (3 * b[k] - a[k] - 3 * c[k] + d[k]) * t * t * t)), wide(b) + (wide(c) - wide(b)) * t]);
      }
    }
    return out;
  }

  // triangles (x, y, z, u, v) lying on the ground; height(x, z) is null where it is not known yet
  function strip(trail, height) {
    const line = curve(trail), kind = kindOf(trail.kind);
    const across = Math.max(2, Math.ceil(Math.max(...line.map(p => p[2])) / 2)), run = kind.square ? trail.width : 2 * trail.width;
    const out = [];
    let along = 0, before = null;
    for (let i = 0; i < line.length; i++) {
      const a = line[Math.max(0, i - 1)], b = line[Math.min(line.length - 1, i + 1)];
      const long = Math.hypot(b[0] - a[0], b[1] - a[1]) || 1, side = [-(b[1] - a[1]) / long, (b[0] - a[0]) / long];
      if (i) along += Math.hypot(line[i][0] - line[i - 1][0], line[i][1] - line[i - 1][1]);
      const row = [];
      for (let k = 0; k <= across; k++) {
        const off = (k / across - 0.5) * line[i][2], x = line[i][0] + side[0] * off, z = line[i][1] + side[1] * off;
        const y = height(x, z), u = along / run, v = k / across;
        row.push(y === null || y === undefined ? null : [x, y + 0.12, z, ...(kind.square ? [v, u] : [u, v])]);
      }
      if (before) for (let k = 0; k < across; k++) {
        const q = [before[k], row[k], before[k + 1], row[k + 1]];
        if (q.every(p => p)) out.push(...q[0], ...q[1], ...q[2], ...q[2], ...q[1], ...q[3]);
      }
      before = row;
    }
    return out;
  }

  return {KINDS, kindOf, curve, marks, strip};
})();
