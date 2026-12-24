// The "Make me a map" page: the choices, a turning preview of what map_maker.js
// works out from them, and "Make this map", which makes an ordinary large map of
// it with the page's own tools and saves it.
"use strict";

const MakerPage = (() => {
  const M = MapMaker, seed = () => 1 + Math.random() * 999999 | 0;
  let c = {...M.DEFAULTS, land: seed(), route: seed(), scenery: seed()}, map = null, grid = null, named = false, sized = false, busy = false, waiting = 0;
  let el = null, view = null;
  const TIMES = {"": "As the setting has it", "Clear day": "Clear day", "Sunset": "Sunset", "Dusk": "Dusk", "Night": "Night", "Foggy morning": "Foggy morning", "Overcast": "Overcast"};

  const STYLE = `
  #maker{position:fixed;inset:0;z-index:52;background:#0b0d10;display:none;grid-template:auto 1fr/370px 1fr}
  #maker .head{grid-column:1/-1;display:flex;gap:12px;align-items:center;padding:8px 14px;border-bottom:1px solid #2b3037;background:#101215}
  #maker .head h2{margin:0;font-size:17px;flex:1}
  #maker .side{overflow:auto;padding:12px 14px 20px;border-right:1px solid #2b3037;background:#101215}
  #maker h3{margin:16px 0 7px;font-size:12px;text-transform:uppercase;letter-spacing:.05em;color:#f0a050}#maker h3:first-child{margin-top:0}
  #maker .kinds{display:grid;grid-template-columns:1fr 1fr 1fr;gap:7px}
  #maker .kinds button{display:flex;flex-direction:column;gap:5px;padding:5px;text-align:left;background:#171a1f;font-size:12px}
  #maker .kinds button i{display:block;height:34px;border-radius:4px}
  #maker button.on{background:#2a1f12;color:#fff;border-color:#f08020}
  #maker .two{display:flex;flex-wrap:wrap;gap:7px}#maker .two button{flex:1 0 21%;padding:8px 4px}#maker .two.five button{flex-basis:29%}
  #maker .chips{display:flex;flex-wrap:wrap;gap:6px;margin-bottom:8px}#maker .chips button{font-size:12px;padding:5px 9px;border-radius:14px}
  #maker label{display:grid;grid-template-columns:92px 1fr 62px;align-items:center;gap:8px;margin:7px 0}
  #maker label.wide{grid-template-columns:92px 1fr}#maker label input[type=range]{width:100%;min-width:0}#maker label span{color:#9aa3ad;font-size:12px;text-align:right;white-space:nowrap}
  #maker label.keep{display:inline-flex;gap:6px;margin:0}#maker .keeps{display:flex;gap:16px;flex-wrap:wrap;margin:8px 0}
  #maker p{margin:6px 0;color:#8d96a0;font-size:12.5px;line-height:1.4}
  #maker .show{position:relative;overflow:hidden;min-width:0;min-height:0}#maker canvas.world{width:100%;height:100%;display:block;cursor:grab;touch-action:none}
  #maker .facts{position:absolute;left:14px;top:12px;padding:8px 12px;border-radius:8px;background:#0b0d10c8;pointer-events:none;max-width:60%}
  #maker .facts b{font-size:17px}#maker .facts div{color:#b9c1ca;font-size:13px;margin-top:3px}
  #maker .bar{position:absolute;left:0;right:0;bottom:16px;display:flex;justify-content:center;gap:10px;pointer-events:none}#maker .bar button{pointer-events:auto;font-size:15px;padding:10px 20px}
  #maker button.primary{background:#f08020;color:#111;border-color:#f08020;font-weight:600}
  #maker .work{position:absolute;inset:0;background:#0b0d10d8;display:none;flex-direction:column;align-items:center;justify-content:center;gap:12px;font-size:16px}
  #maker .work i{display:block;width:320px;height:8px;border-radius:4px;background:#262b32;overflow:hidden}#maker .work i b{display:block;height:100%;width:0;background:#f08020}
  @media(max-width:900px){#maker{grid-template-columns:300px 1fr}}`;

  function make(tag, props, ...inside) {
    const e = Object.assign(document.createElement(tag), props); e.append(...inside); return e;
  }

  // ---- the choices ---------------------------------------------------------------------------
  const percent = v => v < 1 ? "none" : v < 25 ? "few" : v < 50 ? "some" : v < 75 ? "many" : "lots";
  const SLIDERS = {
    land: [["hills", "Hills", 0, 100, 5, v => v < 15 ? "nearly flat" : v < 40 ? "gentle" : v < 65 ? "hilly" : v < 85 ? "steep" : "wild"],
      ["water", "Lakes", 0, 100, 5, v => v < 1 ? "none" : v < 40 ? "a few" : v < 75 ? "some" : "many", "", s => !s.sea && !s.shallow]],
    race: [["lap", "Lap", 800, 5000, 100, v => (v / 1000).toFixed(1) + " km"], ["twisty", "Corners", 0, 100, 5, v => v < 25 ? "flowing" : v < 60 ? "mixed" : v < 85 ? "twisty" : "wild"]],
    road: [["width", "Road width", 8, 24, 1, v => v + " m"], ["jumps", "Jumps", 0, 100, 5, percent],
      ["tall", "Jump size", 0, 100, 5, v => v < 25 ? "small" : v < 50 ? "medium" : v < 85 ? "big" : "huge"],
      ["feats", "Set pieces", 0, 100, 5, percent, "Cliff climbs with a drop, giant jumps, deep dips and rows of jumps"],
      ["peaks", "Mountains", 0, 100, 5, v => v < 5 ? "none" : v < 40 ? "low" : v < 75 ? "high" : "huge", "Real mountains with roads up them, and cliffs to leap off on the way down"],
      ["banks", "Banks", 0, 100, 5, v => v < 15 ? "flat" : v < 45 ? "low" : v < 80 ? "steep" : "walls", "How far corners lean, and the wall of dirt along their outside"],
      ["pads", "Boost pads", 0, 100, 5, percent, "Plates in the road that push you on. Launch ramps in freestyle worlds keep theirs: what is behind them cannot be reached without"]],
    dare: [["clock", "Time", 0, 100, 5, v => v < 15 ? "plenty" : v < 40 ? "easy" : v < 65 ? "fair" : v < 90 ? "tight" : "brutal", "How much time there is; the medals are made to fit the course"]],
    hill: [["twisty", "Way up", 0, 100, 5, v => v < 20 ? "straight" : v < 50 ? "curving" : v < 80 ? "winding" : "all round", "Straight up is short and steep; round the mountain is longer, with more jumps"]],
    tower: [["steps", "Platforms", 2, 16, 1, v => v, "Each has a checkpoint: whoever falls off is put back at the last"],
      ["narrow", "How narrow", 0, 100, 5, v => v < 15 ? "wide" : v < 40 ? "mostly wide" : v < 65 ? "narrow bits" : v < 90 ? "narrow, with beams" : "beams"],
      ["jumps", "Gaps to jump", 0, 100, 5, percent]],
    stunts: [["spots", "Stunt areas", 1, 14, 1, v => v],
      ["finds", "Places to find", 0, 100, 5, percent, "Towers to climb, decks out from mountainsides, boardwalks on stilts, hidden craters, buttes and stone rings, each at the end of a trail"], ["ramps", "Ramp size", 0, 100, 5, v => v < 25 ? "small" : v < 60 ? "medium" : v < 85 ? "big" : "huge"]],
    things: [["trees", "Scenery", 0, 100, 5, v => v < 1 ? "none" : v < 30 ? "sparse" : v < 65 ? "normal" : "thick"]],
  };

  function sliders(which) {
    return SLIDERS[which].filter(d => !d[7] || d[7](M.SETTINGS[c.setting])).map(([key, name, low, high, step, words, about]) => {
      const input = make("input", {type: "range", min: low, max: high, step, value: c[key]}), told = make("span", {textContent: words(c[key])});
      input.dataset.key = key;
      input.oninput = () => { c[key] = +input.value; told.textContent = words(c[key]); later() };
      return make("label", {title: about || ""}, name, input, told);
    });
  }
  const pick = (key, options) => {
    const s = make("select", {});
    for (const [value, text] of Object.entries(options)) s.add(new Option(text, value));
    s.value = c[key]; s.dataset.key = key;
    s.onchange = () => { c[key] = key === "size" ? +s.value : s.value; if (key === "size") sized = true; if (key === "size") fitLap(); show() };
    return s;
  };
  function fitLap() { const most = c.size === 2048 ? 3600 : 5000; if (c.lap > most) c.lap = most }

  // which kinds of stunt area there are to be
  function areas() {
    const box = make("div", {className: "chips"});
    for (const [id, a] of [...Object.entries(M.AREAS), ["peak", {name: "Mountain run", about: "A track with big jumps down from the highest hill"}]]) {
      const b = make("button", {textContent: a.name, title: a.about, className: c.areas.includes(id) ? "on" : ""});
      b.dataset.area = id;
      b.onclick = () => { c.areas = c.areas.includes(id) ? c.areas.filter(k => k !== id) : [...c.areas, id]; b.classList.toggle("on"); show() };
      box.append(b);
    }
    return box;
  }

  // what a challenge is about
  const DARES = {
    hill: "Get to the top before the time runs out. The checkpoints are taken in order; between them any way goes.",
    death: "Every checkpoint gives a few seconds more, and fewer each time. Round and round, until the time is gone: how far do you get?",
    tower: "High up over ramps, beams, corners and gaps to the golden gate at the end. Fall off, and you go on from the last platform while the clock runs."};

  // everything that makes a map tame or wild, at once
  const WILD = {
    Easy: {hills: 30, jumps: 35, tall: 25, feats: 15, peaks: 20, banks: 25, twisty: 25, ramps: 25, clock: 25, steps: 5, narrow: 10},
    Racy: {hills: 55, jumps: 70, tall: 60, feats: 60, peaks: 60, banks: 60, twisty: 55, ramps: 60, clock: 50, steps: 6, narrow: 45},
    Wild: {hills: 70, jumps: 90, tall: 80, feats: 85, peaks: 80, banks: 85, twisty: 75, ramps: 80, clock: 75, steps: 8, narrow: 70},
    Insane: {hills: 90, jumps: 100, tall: 100, feats: 100, peaks: 100, banks: 100, twisty: 100, ramps: 100, clock: 90, steps: 10, narrow: 100},
  };
  function wild() {
    const box = make("div", {className: "two"});
    for (const [name, all] of Object.entries(WILD)) {
      const b = make("button", {textContent: name, className: Object.entries(all).every(([k, v]) => c[k] === v) ? "on" : ""});
      b.dataset.wild = name; b.onclick = () => { Object.assign(c, all); side(); show() };
      box.append(b);
    }
    return box;
  }

  const keep = {land: false, route: false, scenery: false};
  function side() {
    const box = el.querySelector(".side"), at = box.scrollTop, dare = DARES[c.mode], hill = c.mode === "hill", tower = c.mode === "tower", race = c.mode === "race" || c.mode === "death";
    box.textContent = "";
    const kinds = make("div", {className: "kinds"});
    for (const [id, s] of Object.entries(M.SETTINGS)) {
      const swatch = make("i", {}); swatch.style.background = `linear-gradient(#9fc3dd 0 38%, ${s.colour} 38% 100%)`;
      const b = make("button", {className: c.setting === id ? "on" : "", title: s.about}, swatch, s.name);
      b.dataset.setting = id; b.onclick = () => { c.setting = id; side(); show() };
      kinds.append(b);
    }
    const mode = make("div", {className: "two five"});
    for (const [id, name, about] of [["race", "Race", "One closed road with checkpoints and computer riders"], ["freestyle", "Freestyle", "Stunt areas on several levels, joined by tracks with jumps, to ride as you like"],
      ["hill", "Hill climb", "A challenge: up one great mountain before the time runs out"], ["death", "Death run", "A challenge: a loop where every checkpoint gives a little more time, and always less"], ["tower", "Tower run", "A challenge: a course high up of ramps, beams and gaps, without falling off"]]) {
      const b = make("button", {textContent: name, title: about, className: c.mode === id ? "on" : ""});
      b.dataset.mode = id; b.onclick = () => {
        // riding about wants more land than a lap does, and more of hills
        if (c.mode !== id && !sized) { c.size = id === "freestyle" ? 4096 : 2048; }
        c.mode = id; side(); show();
      }; mode.append(b);
    }
    const name = make("input", {value: el.dataset.name || "", maxLength: 32, title: "Its name in the game and in your Map library"});
    name.id = "makername"; name.oninput = () => { named = !!name.value.trim(); el.dataset.name = name.value };
    const keeps = make("div", {className: "keeps"});
    for (const [key, text] of [["land", "the land"], ["route", tower ? "the course" : race || hill ? "the road" : "the tracks"], ["scenery", "the scenery"]]) {
      const box2 = make("input", {type: "checkbox", checked: keep[key]}); box2.dataset.keep = key;
      box2.onchange = () => keep[key] = box2.checked; keeps.append(make("label", {className: "keep"}, box2, text));
    }
    const roads = {"": "Fits the setting"}; for (const k of Roads.KINDS) roads[k.kind] = k.name;
    box.append(
      make("h3", {textContent: "For"}), mode, make("h3", {textContent: "Setting"}), kinds, make("p", {textContent: M.SETTINGS[c.setting].about + "."}),
      make("h3", {textContent: "How wild"}), wild(), make("h3", {textContent: "Land"}), make("label", {className: "wide"}, "Size", pick("size", {2048: "2 km", 4096: "4 km (a minute to make)", 8192: "8 km (some minutes to make)"})), ...sliders("land"),
      ...(dare ? [make("h3", {textContent: "Challenge"}), make("p", {textContent: dare}), ...sliders("dare"),
        ...(hill ? [make("label", {className: "wide", title: "The ring at the speedometer shows it: when it is empty, wait until the boost has cooled down"}, "Boost", pick("boost", {heat: "always there, but it overheats", tricks: "earned with tricks"}))] : [])] : []),
      ...(race || hill || tower ? [] : [make("h3", {textContent: "Stunts"}), areas(), ...sliders("stunts")]),
      ...(tower ? [make("h3", {textContent: "The course"}), ...sliders("tower")] : [make("h3", {textContent: race || hill ? "Road" : "Tracks between them"}), ...(race ? sliders("race") : hill ? sliders("hill") : []), ...sliders("road"), make("label", {className: "wide"}, "Made of", pick("road", roads))]),
      make("h3", {textContent: "Around it"}), ...sliders("things"), make("label", {className: "wide"}, "Time and sky", pick("look", TIMES)),
      make("h3", {textContent: "Keep when trying another"}), keeps,
      make("h3", {textContent: "Name"}), name, make("p", {textContent: "Everything can be changed afterwards: it becomes a normal map in the editor."}));
    box.scrollTop = at;
  }

  // ---- working it out ----------------------------------------------------------------------------
  function later() { clearTimeout(waiting); waiting = setTimeout(show, 160) }
  function show() {
    clearTimeout(waiting);
    if (busy) return;
    map = M.plan(c);
    for (const step of M.fill(map, 256)) grid = step;
    if (!named) { el.dataset.name = map.name; const n = el.querySelector("#makername"); if (n) n.value = map.name }
    const kinds = map.jumps.length;
    el.querySelector(".facts b").textContent = el.dataset.name;
    el.querySelector(".facts div").textContent = `${c.size / 1024} km ${map.setting.name.toLowerCase()} map, ` +
      (map.tower ? `${Math.round(map.tower.long)} m of ramps and beams up to ${Math.round(map.tower.tall)} m high, ${map.gates.length} checkpoints, ${map.challenge.time} seconds, ` : map.climb ? `${(map.climb.long / 1000).toFixed(1)} km up a mountain ${Math.round(map.climb.tall)} m high, ${map.challenge.time} seconds, ` : map.lap ? `${(map.lap / 1000).toFixed(1)} km a lap, ${map.gates ? `${map.gates.length} checkpoints, ` : ""}` : [[map.spots.filter(p => M.AREAS[p.kind]).length, "stunt area"], [map.spots.filter(p => M.FINDS[p.kind] || p.top).length, "place"], [map.peaks?.length, "mountain"], [map.roads.length, "trail"]]
        .filter(([n]) => n).map(([n, name]) => `${n} ${name}${n === 1 ? "" : "s"}${name === "place" ? " to find" : ""}, `).join("")) + (map.tower ? "" : `${kinds} jump${kinds === 1 ? "" : "s"}${kinds ? ` up to ${Math.round(Math.max(...map.jumps.map(j => j.tall)))} m high` : ""}, `) + `${map.objects.length.toLocaleString("en")} objects`;
    view.load(map, grid); view.draw(); telling(null);
  }
  function another() {
    if (busy) return;
    if (Object.values(keep).every(Boolean)) { keep.land = keep.route = keep.scenery = false; side() }
    for (const key of Object.keys(keep)) if (!keep[key]) c[key] = seed();
    show();
  }

  // ---- the preview -----------------------------------------------------------------------------------
  function preview(canvas) {
    const gl = canvas.getContext("webgl2", {antialias: true, preserveDrawingBuffer: true});
    if (!gl) return {load() {}, draw() {}, turned() {}, picture: () => null};
    const program = gl.createProgram();
    for (const [type, text] of [[gl.VERTEX_SHADER, `#version 300 es
      in vec3 at; in vec4 colour; uniform mat4 cam; out vec4 c; void main(){c=colour; gl_Position=cam*vec4(at,1.0);}`],
    [gl.FRAGMENT_SHADER, `#version 300 es
      precision mediump float; in vec4 c; out vec4 o; void main(){o=c;}`]]) {
      const s = gl.createShader(type); gl.shaderSource(s, text); gl.compileShader(s); gl.attachShader(program, s);
    }
    gl.bindAttribLocation(program, 0, "at"); gl.bindAttribLocation(program, 1, "colour"); gl.linkProgram(program);
    const cam = gl.getUniformLocation(program, "cam"), solid = gl.createBuffer(), clear = gl.createBuffer();
    let counts = [0, 0], size = 2048, middle = [0, 0, 0], tall = 1, reach = 1, areasSeen = [], closeUp = null, matrix = null;
    const eye = {turn: 0.6, tilt: 0.72, far: 1.05};

    const COLOURS = new Map(Tiled.KINDS.map(k => [k.surface, k.colour]));
    const ROADS = {sand: [176, 138, 84], dirt: [122, 88, 58], gravel: [150, 142, 130], snow: [120, 150, 180], mud: [70, 58, 42], tarmac: [74, 76, 80]};
    const TREES = [[/palm|yucca/i, [96, 140, 58]], [/rock|stalac/i, [120, 114, 108]], [/_sign_/i, [220, 50, 30]], [/log|roots/i, [104, 82, 60]], [/shrub/i, [128, 134, 74]], [/umbrella/i, [230, 60, 50]], [/./, [48, 84, 42]]];
    function load(map, grid) {
      size = map.choices.size;
      const n = 256, w = n + 1, step = size / n, half = size / 2, h = grid.heights, out = [], put = (x, y, z, col, light = 1, a = 1) => out.push(x, y, z, col[0] / 255 * light, col[1] / 255 * light, col[2] / 255 * light, a);
      tall = size > 4096 ? 2 : size > 2048 ? 1.5 : 1.2;
      const night = {Night: 0.5, Dusk: 0.72, Sunset: 0.95}[map.choices.look || map.setting.look] || 1;
      let sum = 0;
      for (let r = 0; r < n; r++) for (let i = 0; i < n; i++) {
        const k = r * w + i, a = h[k], b = h[k + 1], d = h[k + w], e = h[k + w + 1], x = i * step - half, z = r * step - half;
        sum += a;
        const nx = (a - b + d - e) / (2 * step), nz = (a - d + b - e) / (2 * step), light = night * M_light(nx, nz), col = COLOURS.get(grid.surfaces[r * n + i]) || [128, 128, 128];
        put(x, a * tall, z, col, light); put(x, d * tall, z + step, col, light); put(x + step, b * tall, z, col, light);
        put(x + step, b * tall, z, col, light); put(x, d * tall, z + step, col, light); put(x + step, e * tall, z + step, col, light);
      }
      // the stunt areas finer than the land round them, so that their ramps are seen
      const dirt = COLOURS.get(grid.surfaces[((map.spots[0]?.z + half) / step | 0) * n + ((map.spots[0]?.x + half) / step | 0)]) || [128, 100, 70];
      for (const p of map.spots) {
        const m = Math.round(p.r / 1.5), cell = p.r * 2 / m, ys = [], lift = size / 2048 * 1.2;
        for (let r = 0; r <= m; r++) for (let i = 0; i <= m; i++) ys.push(map.height(p.x - p.r + i * cell, p.z - p.r + r * cell));
        for (let r = 0; r < m; r++) for (let i = 0; i < m; i++) {
          const x = p.x - p.r + i * cell, z = p.z - p.r + r * cell;
          if (Math.hypot(x + cell / 2 - p.x, z + cell / 2 - p.z) > p.r) continue;
          const k = r * (m + 1) + i, [a, b, d, e] = [ys[k], ys[k + 1], ys[k + m + 1], ys[k + m + 2]], Y = v => v * tall + lift;
          const light = night * M_light((a - b + d - e) / (2 * cell), (a - d + b - e) / (2 * cell)), col = M.planksAt(map, x + cell / 2, z + cell / 2) ? [226, 160, 84] : dirt;
          for (const v of [[x, Y(a), z], [x, Y(d), z + cell], [x + cell, Y(b), z], [x + cell, Y(b), z], [x, Y(d), z + cell], [x + cell, Y(e), z + cell]]) put(...v, col, light);
        }
      }
      // the land's cut sides
      const deep = -30 * size / 2048, side = (a, b) => {
        const at = ([i, r]) => [i * step - half, h[r * w + i] * tall, r * step - half], [p, q] = [at(a), at(b)], col = [92, 74, 58];
        for (const v of [p, [p[0], deep, p[2]], q, q, [p[0], deep, p[2]], [q[0], deep, q[2]]]) put(...v, col, night * (a[0] === b[0] ? 0.8 : 0.62));
      };
      for (let i = 0; i < n; i++) { side([i, 0], [i + 1, 0]); side([i, n], [i + 1, n]); side([0, i], [0, i + 1]); side([n, i], [n, i + 1]) }
      const up = size / 2048 * 1.4;
      for (let l = 0; l < map.lines.length; l++) {
        const {line, closed} = map.lines[l], col = ROADS[map.roads[l].kind], wide = 1 + 0.35 * (size / 2048 - 1);
        for (let i = 0; i + (closed ? 0 : 1) < line.length; i += 1) {
          const p = line[i], q = line[(i + 1) % line.length], len = Math.hypot(q.x - p.x, q.z - p.z) || 1, sx = (q.z - p.z) / len * p.half * wide, sz = -(q.x - p.x) / len * p.half * wide;
          const shade = p.jump ? [240, 128, 32] : col, light = night * (p.jump ? 1 : 1.05);
          // a light rim under the road itself, so it is seen on ground of its own colour
          for (const [k, lift, paint] of [[1.45, 0, [250, 240, 214]], [1, 0.5 * up, shade]]) {
            const at = (o, side) => [o.x + sx * k * side, (o.y + M.across(o, side * o.half * k)) * tall + up + lift, o.z + sz * k * side], A = at(p, -1), B = at(p, 1), C = at(q, -1), D = at(q, 1);
            for (const v of [A, C, B, B, C, D]) put(...v, paint, light);
          }
        }
      }
      const cone = (x, y, z, r, high, col) => {
        const ring = [[r, 0], [0, r], [-r, 0], [0, -r]];
        ring.forEach((p, i) => { const q = ring[(i + 1) % 4], light = night * (0.75 + 0.15 * i); put(x + p[0], y, z + p[1], col, light); put(x, y + high, z, col, light * 1.15); put(x + q[0], y, z + q[1], col, light) });
      };
      for (const o of map.objects) {
        const m = library.get(o.model.toLowerCase()), high = m ? (m.high[1] - m.low[1]) * (m.size?.[1] ?? 1) * o.part : 4, wide = m ? (m.high[0] - m.low[0]) * (m.size?.[0] ?? 1) * o.part : 3;
        cone(o.x, o.y * tall, o.z, Math.max(1.4, Math.min(wide, high * 1.4) * 0.45), Math.max(2, high * tall), TREES.find(t => t[0].test(o.model))[1]);
      }
      const s = map.start, big = size / 2048 * 9;
      cone(s.x, (map.height(s.x, s.z) + 34) * tall, s.z, big, -26 * tall, [60, 220, 90]);
      for (const g of map.gates || []) for (const side of [-1, 1]) cone(g.x + Math.cos(g.turn) * g.r * side, (g.high ? g.y : map.height(g.x, g.z)) * tall, g.z - Math.sin(g.turn) * g.r * side, 5 * size / 2048, 26 * tall, [250, 90, 30]);
      // a tower's course: its decks, red where they are narrow, with a shadow on the ground to show how high they are
      for (const b of map.builds || []) if (b.kind === "course") {
        const s = Math.sin(b.turn), k = Math.cos(b.turn), [right, ahead, rise, quarter] = b.to, line = [];
        for (let i = 0; i <= 8; i++) { const t = i / 8, a = t * Math.PI / 2, u = quarter ? right * (1 - Math.cos(a)) : 0, v = quarter ? ahead * Math.sin(a) : ahead * t, h = quarter ? a * Math.sign(quarter) : 0; line.push([b.x + k * u + s * v, b.y + rise * t, b.z - s * u + k * v, b.turn + h]) }
        const gold = /goal/.test(b.model), colour = gold ? [250, 200, 60] : /platform/.test(b.model) ? [110, 190, 100] : b.half < 2 ? [214, 84, 60] : b.half < 3 ? [230, 150, 70] : [206, 164, 112];
        for (let i = 0; i < 8; i++) for (const [paint, y] of [[[40, 36, 34], null], [colour, 0]]) {
          if (/gap/.test(b.model) && (i === 4 || i === 3)) continue;
          const at = ([x, h, z, a], side) => [x + Math.cos(a) * b.half * side, y === null ? map.height(x, z) * tall + 0.6 : h * tall, z - Math.sin(a) * b.half * side], A = at(line[i], -1), B = at(line[i], 1), C = at(line[i + 1], -1), D = at(line[i + 1], 1);
          for (const v of [A, C, B, B, C, D]) put(...v, paint, night * 1.05);
        }
      } else cone(b.x, (b.y + 46) * tall, b.z, big * 0.7, -30 * tall, [250, 190, 40]);
      const glass = [];
      if (map.water) {
        const [r, g, b] = [1, 3, 5].map(i => parseInt(map.water.colour.slice(i, i + 2), 16) / 255 * night * 1.25);
        for (const [x, z] of [[-half, -half], [-half, half], [half, -half], [half, -half], [-half, half], [half, half]]) glass.push(x, map.water.level * tall, z, r, g, b, 0.72 + map.water.murk * 0.25);
      }
      middle = [0, sum / (n * n) * tall, 0]; reach = 1;
      closeUp = null; areasSeen = map.spots.map(p => ({at: [p.x, p.y * tall, p.z], r: p.r, name: (M.AREAS[p.kind] || M.FINDS[p.kind])?.name || (p.kind === "peak" ? "Top of the mountain run" : "Mountain top")}));
      if (map.tower) { middle = [0, (map.start && map.height(0, 0) + 10) * tall, 0]; reach = Math.min(1, map.tower.reach * 2.6 / size) }
      if (map.lap) {                             // a race: look at the lap, with some land round it
        const xs = map.lines[0].line.map(p => p.x), zs = map.lines[0].line.map(p => p.z), low = [Math.min(...xs), Math.min(...zs)], high = [Math.max(...xs), Math.max(...zs)];
        middle = [(low[0] + high[0]) / 2, map.lines[0].line.reduce((t, p) => t + p.y, 0) / xs.length * tall, (low[1] + high[1]) / 2];
        reach = Math.min(1, Math.max(high[0] - low[0], high[1] - low[1]) * 1.75 / size);
      }
      gl.bindBuffer(gl.ARRAY_BUFFER, solid); gl.bufferData(gl.ARRAY_BUFFER, new Float32Array(out), gl.STATIC_DRAW);
      gl.bindBuffer(gl.ARRAY_BUFFER, clear); gl.bufferData(gl.ARRAY_BUFFER, new Float32Array(glass), gl.STATIC_DRAW);
      counts = [out.length / 7, glass.length / 7];
      sky = SKIES[map.choices.look || map.setting.look] || SKIES[""];
    }
    const SKIES = {"": [0.62, 0.75, 0.86], "Sunset": [0.85, 0.58, 0.42], "Dusk": [0.36, 0.3, 0.48], "Night": [0.05, 0.07, 0.14], "Foggy morning": [0.76, 0.79, 0.81], "Overcast": [0.6, 0.63, 0.66], "Swamp haze": [0.55, 0.62, 0.48]};
    let sky = SKIES[""];
    const M_light = (nx, nz) => Math.max(0.42, Math.min(1.35, (0.83 + nx * -0.35 - nz * 0.62) / Math.hypot(nx, 1, nz) * 1.1 + 0.1));
    function draw() {
      const w = canvas.clientWidth * devicePixelRatio | 0, h = canvas.clientHeight * devicePixelRatio | 0;
      if (!w || !h) return;
      if (canvas.width !== w || canvas.height !== h) { canvas.width = w; canvas.height = h }
      paint(w, h);
    }
    function paint(w, h) {
      const far = closeUp ? closeUp.r * 4.2 * eye.far : size * eye.far * reach, dir = [Math.sin(eye.turn) * Math.cos(eye.tilt), Math.sin(eye.tilt), Math.cos(eye.turn) * Math.cos(eye.tilt)];
      const from = (closeUp ? closeUp.at : middle).map((v, k) => v + dir[k] * far), f = dir.map(v => -v), l = Math.hypot(f[0], f[2]) || 1, r = [-f[2] / l, 0, f[0] / l];
      const u = [r[1] * f[2] - r[2] * f[1], r[2] * f[0] - r[0] * f[2], r[0] * f[1] - r[1] * f[0]], dot = (a, b) => a[0] * b[0] + a[1] * b[1] + a[2] * b[2];
      const near = far / 60, end = size * 4, s = 1 / Math.tan(0.42), sx = s / Math.max(0.6, w / h), A = (end + near) / (near - end), B = 2 * end * near / (near - end);
      const V = [[...r, -dot(r, from)], [...u, -dot(u, from)], [-f[0], -f[1], -f[2], dot(f, from)]];
      const m = new Float32Array(16);
      for (let k = 0; k < 4; k++) { m[k * 4] = V[0][k] * sx; m[k * 4 + 1] = V[1][k] * s; m[k * 4 + 2] = V[2][k] * A + (k === 3 ? B : 0); m[k * 4 + 3] = -V[2][k] }
      matrix = m;
      gl.viewport(0, 0, w, h); gl.clearColor(...sky, 1); gl.clear(gl.COLOR_BUFFER_BIT | gl.DEPTH_BUFFER_BIT);
      gl.useProgram(program); gl.uniformMatrix4fv(cam, false, m); gl.enable(gl.DEPTH_TEST);
      [solid, clear].forEach((buffer, i) => {
        if (!counts[i]) return;
        if (i) { gl.enable(gl.BLEND); gl.blendFunc(gl.SRC_ALPHA, gl.ONE_MINUS_SRC_ALPHA) } else gl.disable(gl.BLEND);
        gl.bindBuffer(gl.ARRAY_BUFFER, buffer); gl.enableVertexAttribArray(0); gl.enableVertexAttribArray(1);
        gl.vertexAttribPointer(0, 3, gl.FLOAT, false, 28, 0); gl.vertexAttribPointer(1, 4, gl.FLOAT, false, 28, 12);
        gl.drawArrays(gl.TRIANGLES, 0, counts[i]);
      });
    }
    // a click on a stunt area looks at it closely, another click goes back
    function look(x, y) {
      const box = canvas.getBoundingClientRect();
      let best = null, near = 90;
      if (!closeUp) for (const a of areasSeen) {
        const [X, Y, , W] = [0, 1, 2, 3].map(i => matrix[i] * a.at[0] + matrix[4 + i] * a.at[1] + matrix[8 + i] * a.at[2] + matrix[12 + i]);
        const d = Math.hypot((X / W + 1) / 2 * box.width - (x - box.left), (1 - Y / W) / 2 * box.height - (y - box.top));
        if (W > 0 && d < near) { near = d; best = a }
      }
      closeUp = best; eye.far = closeUp ? 1 : 1.05; draw(); telling(best);
    }
    let held = null, pressed = null;
    canvas.addEventListener("pointerup", e => { if (pressed && Math.hypot(e.clientX - pressed[0], e.clientY - pressed[1]) < 5) look(e.clientX, e.clientY); pressed = null });
    canvas.onpointerdown = e => { held = [e.clientX, e.clientY]; pressed = held; canvas.setPointerCapture(e.pointerId) };
    canvas.onpointerup = canvas.onpointercancel = () => held = null;
    canvas.onpointermove = e => {
      if (!held) return;
      eye.turn -= (e.clientX - held[0]) * 0.006; eye.tilt = Math.max(0.15, Math.min(1.55, eye.tilt + (e.clientY - held[1]) * 0.005));
      held = [e.clientX, e.clientY]; draw();
    };
    canvas.addEventListener("wheel", e => { e.preventDefault(); eye.far = Math.max(0.2, Math.min(2, eye.far * Math.exp(e.deltaY * 0.001))); draw() }, {passive: false});
    // a square picture of it, for the map's card in the game
    const picture = () => {
      const was = [canvas.width, canvas.height], far = eye.far;
      const near = closeUp; closeUp = null;
      canvas.width = canvas.height = 512; eye.far = 0.92; paint(512, 512);
      const out = document.createElement("canvas"); out.width = out.height = 256; out.getContext("2d").drawImage(canvas, 0, 0, 256, 256);
      [canvas.width, canvas.height] = was; eye.far = far; closeUp = near; draw();
      return out;
    };
    return {load, draw, picture, eye, look};
  }

  // the line under the map's name: what an area is, or what may be done
  function telling(area) {
    const a = area && Object.values({...M.AREAS, ...M.FINDS}).find(a => a.name === area.name);
    el.querySelector(".facts p").textContent = area ? `${area.name}${a ? ": " + a.about.toLowerCase() : ""}. Click again to go back.`
      : (map.spots.length && !map.challenge ? "Click an area or a place to see it closely. " : "") + "Drag to turn, wheel to zoom.";
  }

  // ---- making it -------------------------------------------------------------------------------------------
  const breathe = () => new Promise(done => setTimeout(done));
  function base64(bytes) {
    let text = "";
    for (let i = 0; i < bytes.length; i += 8192) text += String.fromCharCode(...bytes.subarray(i, i + 8192));
    return btoa(text);
  }
  // the ground's tiles, as tiled.py keeps them
  async function sendTiles(key, map, told) {
    const N = 64, P = N + 1, tiles = map.choices.size / 128, cells = tiles * N, wide = cells + 1;
    let whole;
    for (const step of M.fill(map, cells, 32)) { whole = step; told(step.done * 0.7); await breathe() }
    const {heights, surfaces} = whole, all = [];
    for (let tz = 0; tz < tiles; tz++) for (let tx = 0; tx < tiles; tx++) {
      const h = new Int16Array(P * P), bytes = new Uint8Array(2 * P * P + N * N);
      for (let r = 0; r < P; r++) for (let i = 0; i < P; i++)
        h[r * P + i] = Math.max(-32767, Math.min(32767, Math.round(heights[(tz * N + r) * wide + tx * N + i] * 64)));
      bytes.set(new Uint8Array(h.buffer));
      for (let r = 0; r < N; r++) bytes.set(surfaces.subarray((tz * N + r) * cells + tx * N, (tz * N + r) * cells + tx * N + N), 2 * P * P + r * N);
      all.push({x: tx, z: tz, bytes});
    }
    for (let i = 0; i < all.length; i += 256) {
      await api("/api/tiles/" + key, {tiles: all.slice(i, i + 256).map(t => ({x: t.x, z: t.z, data: base64(t.bytes)}))});
      told(0.7 + 0.3 * Math.min(1, (i + 256) / all.length));
    }
  }

  let sections = {};                  // of what is built: {name: [{model, at: [x, z]}]} (world_pieces.py)
  function furnish(map) {
    const turnOf = a => { const k = Math.cos(a), s = Math.sin(a); return [k, 0, -s, 0, 1, 0, s, 0, k] };
    const under = (x, z) => map.height(x, z);
    // the race, or the place a freestyle rider starts at
    for (const b of track.boxes.filter(b => b.kind === "respawn")) forget(b);
    if (map.choices.mode !== "race") {
      const grid = track.boxes.filter(b => b.kind === "grid"), {x, z, ahead} = map.start;
      grid.forEach((g, i) => {
        const back = -6 * (i >> 1), side = i % 2 ? 3 : -3, px = x + ahead[0] * back + ahead[1] * side, pz = z + ahead[1] * back - ahead[0] * side;
        g.position = [px, under(px, pz) + 1.5, pz]; turn(g, Math.atan2(ahead[0], ahead[1]) * 180 / Math.PI);
      });
      for (const p of linePoints()) p.position[1] = under(p.position[0], p.position[2]);
    }
    if (map.water) {
      const deep = 40;
      track.boxes.push({kind: "water", name: waterName(), position: [0, map.water.level - deep / 2, 0], size: [map.choices.size - 4, deep, map.choices.size - 4], rotation: turnOf(0)});
      track.water = {...track.water, colour: map.water.colour, murk: map.water.murk};
    }
    // a challenge: its checkpoints, and at each side of every one a smoking barrel, to be seen from afar
    let solid = 0;
    if (map.challenge) {
      challengeFrom({...map.challenge, gates: map.gates.map(g => [g.x, g.high ? g.y : under(g.x, g.z), g.z, g.r, g.turn * 180 / Math.PI])});
      const drum = library.get("oildrum"), size = (drum?.size || [1, 1, 1]).map(v => v * DRUM);
      if (drum) for (const g of map.gates) for (const side of [-1, 1]) {
        const x = g.x + Math.cos(g.turn) * (g.half + 2.5) * side, z = g.z - Math.sin(g.turn) * (g.half + 2.5) * side;
        solid += drum.triangles || 0;
        track.boxes.push({kind: "object", model: true, name: "oildrum.clm", position: [x, (g.high ? g.y : under(x, z)) + 0.78 * size[0], z].map(v => +v.toFixed(2)), size: [...size], rotation: [1, 0, 0, 0, 1, 0, 0, 0, 1]});
      }
    }
    for (const b of map.builds || []) {
      const c = Math.cos(b.turn), s = Math.sin(b.turn);
      for (const part of sections[b.model] || [{model: b.model, at: [0, 0]}]) {
        const m = library.get("mod_" + part.model.toLowerCase().replace(/ /g, "_")), [u, v] = part.at;
        if (!m) throw new Error("the " + b.model + " could not be built");
        solid += m.triangles || part.tris;
        track.boxes.push({kind: "object", model: true, name: m.name + ".clm", position: [b.x + c * u + s * v, b.y, b.z - s * u + c * v].map(v => +v.toFixed(3)), size: [1, 1, 1], rotation: turnOf(b.turn)});
      }
    }
    for (const o of map.objects) {
      const m = library.get(o.model.toLowerCase());
      if (!m || solid + (m.triangles || 0) > MOST_SOLID) continue;
      solid += m.triangles || 0;
      const sink = (o.slope || 0) * Math.min(2, (m.high[0] - m.low[0]) * (m.size?.[0] ?? 1) * o.part * 0.15);     // no gap under the downhill side
      track.boxes.push({kind: "object", model: true, name: m.name + ".clm", position: [o.x, o.y - sink, o.z].map(v => +v.toFixed(2)),
        size: (m.size || [1, 1, 1]).map(v => +(v * o.part).toFixed(4)), rotation: turnOf(o.turn)});
    }
    if (map.pads.length) for (const p of map.pads) {
      const f = [p.dx * 3, under(p.x + p.dx * 3, p.z + p.dz * 3) - under(p.x - p.dx * 3, p.z - p.dz * 3), p.dz * 3], w = [p.dz * 2, under(p.x + p.dz * 2, p.z - p.dx * 2) - under(p.x - p.dz * 2, p.z + p.dx * 2), -p.dx * 2];
      f[0] *= 2; f[2] *= 2; w[0] *= 2; w[2] *= 2;
      const unit = v => { const l = Math.hypot(...v); return v.map(k => k / l) }, cross = (a, b) => [a[1] * b[2] - a[2] * b[1], a[2] * b[0] - a[0] * b[2], a[0] * b[1] - a[1] * b[0]];
      const F = unit(f), U = unit(cross(F, w));
      track.boxes.push({kind: "object", model: true, name: "mod_Boost_pad.clm", position: [p.x, under(p.x, p.z) + 0.04, p.z], size: [1, 1, 1], rotation: [...cross(U, F), ...U, ...F]});
    }
    // the flight over the start before the race
    const {x, z, ahead: [fx, fz]} = map.start;
    (track.intro || []).forEach((shot, i) => {
      const s = i % 2 ? -1 : 1, at = (along, across, up) => {
        const px = x + fx * along + fz * across * s, pz = z + fz * along - fx * across * s;
        return [px, Math.max(under(px, pz), under(x, z)) + up, pz].map(v => +v.toFixed(1));
      };
      shot.camera = at(-75, 32, 26); shot.node = at(-26, 13, 9); shot.focus = at(20, 0, 3); track.introChanged = true;
    });
  }

  async function build() {
    if (busy || !map) return;
    if (dirty && !confirm("Discard unsaved changes to the open map?")) return;
    const name = (el.dataset.name || map.name).trim(), work = el.querySelector(".work"), bar = work.querySelector("b"), what = work.querySelector("span");
    const told = (text, part) => { what.textContent = text; bar.style.width = Math.round(part * 100) + "%" };
    let key = null;
    busy = true; work.style.display = "flex"; told("Making room for the map...", 0.02);
    try {
      const wanted = map, skies = (await api("/api/choices")).pick.mSkyFilename, sky = skies.find(s => s.toLowerCase().includes(wanted.setting.sky.toLowerCase())) || skies[0];
      if (wanted.pads.length) await api("/api/pads", {});
      if (wanted.builds?.length) sections = (await api("/api/world", {course: !!wanted.tower})).made;
      if (wanted.pads.length || wanted.builds?.length) await loadLibrary();
      key = (await api("/api/blank", {name, mode: wanted.choices.mode === "race" ? "race" : "freestyle", size: wanted.choices.size, sky})).key;
      await sendTiles(key, wanted, part => told("Shaping the land...", 0.05 + 0.65 * part));
      told("Opening it...", 0.72); await breathe();
      dirty = false;
      await refreshList(); await openTrack(key, false);
      told("Laying the road and planting...", 0.8); await breathe();
      const look = $("#look"); showLooks(); look.value = wanted.choices.look || wanted.setting.look; showLooks(); $("#lookapply").click();
      track.terrain.roads = wanted.roads.map(r => ({...r, points: r.points.map(p => [...p])}));
      // tires and the dirt on the vehicles, as the original tracks of that kind have them
      const [tyre, dirt] = {sand: ["Sand", "sand"], snow: ["Snow", "snow"]}[wanted.setting.road] || ["Road", "mud"];
      Object.assign(track.settings, {mTyreType: tyre, mVehicleDirtTexture: `GEN_quad${dirt}_01`});
      if (wanted.setting.sea) track.settings.mDrawDistance = "2000.0";       // else the sea ends before the sky begins
      furnish(wanted);
      if (wanted.choices.mode === "race") { await layCourse(); track.settings.mLength = String(Math.round(wanted.lap)) }
      told("Saving...", 0.9); await breathe();
      dirty = true; await save();
      if (dirty) throw new Error($("#status").textContent);
      past = []; future = [];
      told("Drawing its picture...", 0.97);
      const card = view.picture(); if (card) await setCard(card);
      await refreshList();
      const s = wanted.start, startAt = [s.x, wanted.height(s.x, s.z), s.z];
      if (View3D.visible()) View3D.focus(startAt, 70);
      close(); $("#library").style.display = "none"; closeNew();
      say(wanted.challenge ? `Made "${name}". Test in game rides it; in the game it is under Challenge and Freestyle, and in split screen.` : `Made "${name}". Test in game rides it; everything on it can be changed here.`);
    } catch (error) {
      console.error(error);
      if (key) try { dirty = false; await api("/api/delete/" + key, {}); await refreshList() } catch (again) { console.error(again) }
      work.style.display = "none";
      alert("The map was not made: " + error.message);
    } finally { busy = false; work.style.display = "none" }
  }

  // ---- opening and closing -------------------------------------------------------------------------------------
  function open(choices) {
    if (!el) {
      document.head.append(make("style", {textContent: STYLE}));
      el = make("div", {id: "maker"});
      el.innerHTML = `<div class="head"><h2>Make me a map</h2><button id="makerclose">Close</button></div><div class="side"></div>
        <div class="show"><canvas class="world"></canvas><div class="facts"><b></b><div></div><p></p></div>
        <div class="bar"><button id="makeranother" title="New dice for all that is not kept (Space)">&#8635; Another one</button><button id="makerbuild" class="primary">Make this map</button></div>
        <div class="work"><span></span><i><b></b></i></div></div>`;
      document.body.append(el);
      view = preview(el.querySelector("canvas.world"));
      el.querySelector("#makerclose").onclick = close; el.querySelector("#makeranother").onclick = another; el.querySelector("#makerbuild").onclick = build;
      addEventListener("resize", () => { if (isOpen()) view.draw() });
      // nothing typed here reaches the editor behind
      addEventListener("keydown", e => {
        if (!isOpen()) return;
        e.stopImmediatePropagation();
        if (/^(INPUT|SELECT)$/.test(e.target.tagName) && e.target.type !== "range") return;
        if (e.key === "Escape") close();
        if (e.key === " " && e.target.tagName !== "BUTTON") { e.preventDefault(); another() }
      }, true);
    }
    if (choices) Object.assign(c, choices);
    el.style.display = "grid"; side(); show();
  }
  const isOpen = () => !!el && el.style.display !== "none";
  function close() { if (!busy || el.querySelector(".work").style.display === "flex" && !dirty) el.style.display = "none" }

  return {open, close, build, another, isOpen, get map() { return map }, get choices() { return c }, get view() { return view }, get busy() { return busy }};
})();
