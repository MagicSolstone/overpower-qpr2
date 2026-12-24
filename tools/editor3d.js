// The track editor's 3D view: the track's scenery, placed objects and boxes,
// moving, turning and scaling things with handles or the G, R and S keys, and
// sculpting and painting ground of your own.
// Uses the editor page's state (track, picked, library, tool, brush, snapping).
"use strict";

const View3D = (() => {
  const CELLS = 128, TILE_METRES = 8;
  const cam = {x: 0, y: 0, z: 0, yaw: 0, pitch: 0.55, dist: 90};
  let cv, over, gl, ctx, program, loc, unit, world = [], ground = [], meshes = new Map(), textures = new Map();
  let hover = null;
  let held = null, mouse = [0, 0], keys = new Set(), dirtyFrame = true, groundStale = true, generation = 0;
  let plain = false;            // drawing a picture: only the track itself
  let op = null;                // the move, turn or scale in progress
  let gizmo = "move";           // which handles the selection wears
  let extras = [], owner = null;      // selected besides `picked`

  // ---- GL ---------------------------------------------------------------
  const VS = `#version 300 es
  layout(location=0) in vec3 pos; layout(location=1) in vec2 uv;
  uniform mat4 view, model; out vec2 t; out vec3 w;
  void main(){ vec4 p=model*vec4(pos,1.); w=p.xyz; t=uv; gl_Position=view*p; }`;
  const FS = `#version 300 es
  precision highp float; in vec2 t; in vec3 w; out vec4 colour;
  uniform sampler2D image; uniform vec4 tint; uniform float flatness, ceiling; uniform vec3 eye, haze, fog, light, ambient, sun;
  // the sun's shadows, on the ground alone as in the game: three maps, each wider than the one before
  uniform highp sampler2DArrayShadow shade; uniform mat4 toShade[3]; uniform float shaded;
  uniform vec4 lampAt[64], lampColour[64]; uniform int lamps;       // place and reach, colour
  float sunGone(vec3 p){
    for(int i=0;i<3;i++){
      vec3 q=(toShade[i]*vec4(p,1.)).xyz;
      if(max(abs(q.x),abs(q.y))>0.99) continue;
      q=q*.5+.5; float lit=0.;
      for(int k=0;k<9;k++) lit+=texture(shade,vec4(q.xy+vec2(k%3-1,k/3-1)/2048.,float(i),q.z));
      return 1.-lit/9.;
    }
    return 0.;
  }
  void main(){
    if(w.y>ceiling) discard;
    vec4 c = flatness>0.5 ? tint : texture(image,t)*tint;
    if(c.a<0.2) discard;
    vec3 n=normalize(cross(dFdx(w),dFdy(w))); if(n.y<0.) n=-n;
    if(flatness<0.5){
      float facing=max(0.,dot(n,vec3(-0.1751,0.8267,-0.5348)));
      if(shaded>0.5&&facing>0.) facing*=1.-sunGone(w);
      c.rgb*=(ambient+sun*facing)/1.0633;   // as the game lights it (vk_scenery.inc)
    }
    float far=fog.z*clamp((length(w-eye)-fog.x)/max(fog.y-fog.x,1.),0.,1.);
    c.rgb=mix(c.rgb,haze,far);
    for(int i=0;i<lamps;i++){               // vk_lamps.inc, but for what stands in a lamp's way
      vec3 to=lampAt[i].xyz-w; float d=length(to);
      if(d>=lampAt[i].w) continue;
      float fall=1.-d/lampAt[i].w;
      vec3 lit=lampColour[i].rgb*(fall*fall*(.35+.65*abs(dot(n,to/max(d,.001)))));
      c.rgb=min(c.rgb*(1.+1.4*lit)+.35*lit,1.);
    }
    colour=vec4(c.rgb*light,flatness>0.5?c.a:1.);
  }`;

  // what the sun sees, for the shadows
  const SHADE_VS = `#version 300 es
  layout(location=0) in vec3 pos; uniform mat4 view, model;
  void main(){ gl_Position=view*(model*vec4(pos,1.)); }`;
  const SHADE_FS = `#version 300 es
  precision mediump float; void main(){}`;

  // For a card that will not take the program above: no shadows and no lamps, but the map is there.
  const SIMPLE_FS = `#version 300 es
  precision highp float; in vec2 t; in vec3 w; out vec4 colour;
  uniform sampler2D image; uniform vec4 tint; uniform float flatness, ceiling; uniform vec3 eye, haze, fog, light, ambient, sun;
  void main(){
    if(w.y>ceiling) discard;
    vec4 c = flatness>0.5 ? tint : texture(image,t)*tint;
    if(c.a<0.2) discard;
    if(flatness<0.5){
      vec3 n=normalize(cross(dFdx(w),dFdy(w))); if(n.y<0.) n=-n;
      c.rgb*=(ambient+sun*max(0.,dot(n,vec3(-0.1751,0.8267,-0.5348))))/1.0633;
    }
    c.rgb=mix(c.rgb,haze,fog.z*clamp((length(w-eye)-fog.x)/max(fog.y-fog.x,1.),0.,1.));
    colour=vec4(c.rgb*light,flatness>0.5?c.a:1.);
  }`;

  // ---- when something will not draw ---------------------------------------
  // The view must never just be blank: each part of it is drawn on its own, so that one that fails takes nothing else
  // along, and what went wrong is said in the view (viewNote, in the page).
  let simple = false, lost = false, drawn = 0, reason = "";
  const troubles = new Set();
  function piece(what, work) {
    try { return work() } catch (err) {
      if (!troubles.has(what)) { troubles.add(what); console.error(what, err); viewNote(`Not everything here could be drawn (${what}: ${err.message}).`) }
    }
  }
  function giveUp(why) {               // the flat map does without the card
    console.error("3D view:", why); lost = true; reason = why;
    setView(true); tellWhy();
  }
  function tellWhy() {
    viewNote(`The 3D view does not work in this browser just now (${reason}). This is the flat map: you can edit on it as usual. Turning on hardware acceleration in the browser's settings, or another browser, brings 3D back.`);
  }

  let stamp = 0;                       // numbers the buffers: tells whether a picture has the same ones
  function shader(kind, source) {
    const s = gl.createShader(kind); gl.shaderSource(s, source); gl.compileShader(s);
    if (!gl.getShaderParameter(s, gl.COMPILE_STATUS)) throw new Error(gl.getShaderInfoLog(s) || "a shader was refused");
    return s;
  }

  function buffer(data, mode) {        // data: x,y,z,u,v per vertex
    const vao = gl.createVertexArray(), vbo = gl.createBuffer();
    gl.bindVertexArray(vao); gl.bindBuffer(gl.ARRAY_BUFFER, vbo);
    gl.bufferData(gl.ARRAY_BUFFER, new Float32Array(data), gl.STATIC_DRAW);
    gl.enableVertexAttribArray(0); gl.vertexAttribPointer(0, 3, gl.FLOAT, false, 20, 0);
    gl.enableVertexAttribArray(1); gl.vertexAttribPointer(1, 2, gl.FLOAT, false, 20, 12);
    return {vao, vbo, stamp: ++stamp, count: data.length / 5, mode: mode === undefined ? gl.TRIANGLES : mode};
  }
  function drop(list) { for (const m of list) { gl.deleteBuffer(m.vbo); gl.deleteVertexArray(m.vao) } }

  function pixelTexture(rgba, width = 1, height = 1) {
    const t = gl.createTexture(); gl.bindTexture(gl.TEXTURE_2D, t);
    gl.texImage2D(gl.TEXTURE_2D, 0, gl.RGBA, width, height, 0, gl.RGBA, gl.UNSIGNED_BYTE, new Uint8Array(rgba));
    gl.generateMipmap(gl.TEXTURE_2D); return t;
  }

  // a texture by game name; grey until it has arrived
  function texture(url) {
    let t = textures.get(url);
    if (!t) {
      t = {id: pixelTexture([150, 150, 150, 255])}; textures.set(url, t);
      const image = new Image();
      image.onload = () => {
        if (lost || textures.get(url) !== t) return;           // of a card that is gone
        gl.bindTexture(gl.TEXTURE_2D, t.id);
        gl.texImage2D(gl.TEXTURE_2D, 0, gl.RGBA, gl.RGBA, gl.UNSIGNED_BYTE, image);
        gl.generateMipmap(gl.TEXTURE_2D); redraw();
      };
      // a texture that can't be shown: leave its surfaces out
      image.onerror = () => { t.missing = true; redraw() };
      image.src = url;
    }
    return t;
  }
  const textureUrl = name => `/api/png/${track.env}/${encodeURIComponent(name)}`;

  // ---- vectors and the camera ---------------------------------------------
  const dot = (a, b) => a[0] * b[0] + a[1] * b[1] + a[2] * b[2];
  const sub = (a, b) => [a[0] - b[0], a[1] - b[1], a[2] - b[2]];
  const cross = (a, b) => [a[1] * b[2] - a[2] * b[1], a[2] * b[0] - a[0] * b[2], a[0] * b[1] - a[1] * b[0]];
  const FOV = Math.tan(30 * Math.PI / 180);

  // left handed like the game: x right, y up, z forward
  function axes() {
    const cy = Math.cos(cam.yaw), sy = Math.sin(cam.yaw), cp = Math.cos(cam.pitch), sp = Math.sin(cam.pitch);
    const f = [sy * cp, -sp, cy * cp], r = [cy, 0, -sy], u = cross(f, r);
    const eye = [cam.x - f[0] * cam.dist, cam.y - f[1] * cam.dist, cam.z - f[2] * cam.dist];
    return {f, r, u, eye};
  }
  const large = () => !!(track && track.terrain && track.terrain.tiled);
  function viewMatrix(a, aspect) {
    const near = large() ? 1.5 : 0.5, far = large() ? 30000 : 6000, sx = 1 / (FOV * aspect), sy = 1 / FOV;
    const k = (far + near) / (far - near), m = -2 * far * near / (far - near);
    const out = new Float32Array(16);
    for (let i = 0; i < 3; i++) {
      out[i * 4] = a.r[i] * sx; out[i * 4 + 1] = a.u[i] * sy; out[i * 4 + 2] = a.f[i] * k; out[i * 4 + 3] = a.f[i];
    }
    const t = [-dot(a.r, a.eye), -dot(a.u, a.eye), -dot(a.f, a.eye)];
    out[12] = t[0] * sx; out[13] = t[1] * sy; out[14] = t[2] * k + m; out[15] = t[2];
    return out;
  }
  function modelMatrix(position, rotation, size) {
    const m = new Float32Array(16);
    for (let axis = 0; axis < 3; axis++) for (let i = 0; i < 3; i++) m[axis * 4 + i] = rotation[axis * 3 + i] * size[axis];
    m[12] = position[0]; m[13] = position[1]; m[14] = position[2]; m[15] = 1;
    return m;
  }
  const UPRIGHT = [1, 0, 0, 0, 1, 0, 0, 0, 1], ONE = [1, 1, 1];

  function ray(x, y) {
    const a = axes(), w = cv.clientWidth, h = cv.clientHeight;
    const nx = (2 * x / w - 1) * FOV * w / h, ny = (1 - 2 * y / h) * FOV;
    const d = [0, 1, 2].map(i => a.f[i] + a.r[i] * nx + a.u[i] * ny), length = Math.hypot(...d);
    return {o: a.eye, d: d.map(v => v / length)};
  }
  function project(p) {
    const a = axes(), v = sub(p, a.eye), z = dot(v, a.f);
    if (z < 0.5) return null;
    const w = cv.clientWidth, h = cv.clientHeight;
    return [w / 2 + dot(v, a.r) / z / FOV * h / 2, h / 2 - dot(v, a.u) / z / FOV * h / 2, z];
  }

  // ---- the ground ---------------------------------------------------------
  function terrainHeight(x, z) {
    const t = track.terrain;
    if (t.tiled) return Tiled.height(x, z);
    const step = t.size / CELLS, row = CELLS + 1;
    const gx = (x - t.x) / step, gz = (z - t.z) / step;
    if (gx < 0 || gz < 0 || gx > CELLS || gz > CELLS) return null;
    const i = Math.min(CELLS - 1, Math.floor(gx)), k = Math.min(CELLS - 1, Math.floor(gz));
    if (t.blocky) return level(t, i, k);
    const fx = gx - i, fz = gz - k, h = t.heights;
    const a = h[k * row + i], b = h[k * row + i + 1], c = h[(k + 1) * row + i], d = h[(k + 1) * row + i + 1];
    return fz >= fx ? a + (d - c) * fx + (c - a) * fz : a + (b - a) * fx + (d - b) * fz;
  }
  // a block's height, in steps of half a cell (as terrain.py builds it)
  function level(t, i, k) {
    const row = CELLS + 1, h = t.heights, half = t.size / CELLS / 2;
    const total = h[k * row + i] + h[k * row + i + 1] + h[(k + 1) * row + i] + h[(k + 1) * row + i + 1];
    return Math.round(total / 4 / half) * half;
  }

  // where the pointer's ray meets the ground
  function groundHit(x, y) {
    const r = ray(x, y);
    if (track.terrain) {
      let before = 0;
      for (let t = 1; t < (large() ? 30000 : 3000); t += Math.max(1, t * 0.01)) {
        const h = terrainHeight(r.o[0] + r.d[0] * t, r.o[2] + r.d[2] * t);
        if (h !== null && r.o[1] + r.d[1] * t < h) {
          let low = before, high = t;
          for (let n = 0; n < 16; n++) {
            const mid = (low + high) / 2, m = terrainHeight(r.o[0] + r.d[0] * mid, r.o[2] + r.d[2] * mid);
            if (m !== null && r.o[1] + r.d[1] * mid < m) high = mid; else low = mid;
          }
          return [0, 1, 2].map(i => r.o[i] + r.d[i] * high);
        }
        before = t;
      }
      return null;
    }
    let best = Infinity;
    for (const v of track.triangles) {
      const a = [v[0], v[1], v[2]], e1 = [v[3] - v[0], v[4] - v[1], v[5] - v[2]], e2 = [v[6] - v[0], v[7] - v[1], v[8] - v[2]];
      const p = cross(r.d, e2), det = dot(e1, p);
      if (Math.abs(det) < 1e-7) continue;
      const s = sub(r.o, a), u = dot(s, p) / det;
      if (u < 0 || u > 1) continue;
      const q = cross(s, e1), w = dot(r.d, q) / det;
      if (w < 0 || u + w > 1) continue;
      const t = dot(e2, q) / det;
      if (t > 0 && t < best) best = t;
    }
    return best === Infinity ? null : [0, 1, 2].map(i => r.o[i] + r.d[i] * best);
  }

  function terrainTexture(choice) {
    if (choice.game) {
      const [env, name] = choice.game.split("/");
      return texture(`/api/png/${env}/${encodeURIComponent(name)}`);
    }
    const key = JSON.stringify(choice).slice(0, 200);
    let t = textures.get(key);
    if (!t) {
      if (choice.image) {
        const rgb = atob(choice.image), rgba = [];
        for (let i = 0; i < rgb.length; i += 3) rgba.push(rgb.charCodeAt(i), rgb.charCodeAt(i + 1), rgb.charCodeAt(i + 2), 255);
        t = {id: pixelTexture(rgba, choice.width, choice.height)};
      } else {
        const c = choice.colour || "#808080";
        t = {id: pixelTexture([1, 3, 5].map(i => parseInt(c.slice(i, i + 2), 16)).concat(255))};
      }
      textures.set(key, t);
    }
    return t;
  }

  // the terrain as the game will show it, one mesh for each painted texture
  function buildGround() {
    drop(ground); ground = []; groundStale = false;
    const t = track.terrain;
    if (!t || t.tiled) return;                  // a large map is drawn by tiles
    const step = t.size / CELLS, row = CELLS + 1, groups = t.textures.map(() => []);
    for (let k = 0; k < CELLS; k++) for (let i = 0; i < CELLS; i++) {
      const out = groups[t.paint[k * CELLS + i]] || groups[0];
      const x0 = t.x + i * step, z0 = t.z + k * step, x1 = x0 + step, z1 = z0 + step;
      const put = (x, y, z, wall) => out.push(x, y, z,
        wall ? (x + z) / TILE_METRES : x / TILE_METRES, wall ? -y / TILE_METRES : -z / TILE_METRES);
      if (!t.blocky) {
        const h = t.heights, a = h[k * row + i], b = h[k * row + i + 1], c = h[(k + 1) * row + i], d = h[(k + 1) * row + i + 1];
        put(x0, a, z0); put(x0, c, z1); put(x1, d, z1); put(x0, a, z0); put(x1, d, z1); put(x1, b, z0);
        continue;
      }
      const top = level(t, i, k);
      put(x0, top, z0); put(x0, top, z1); put(x1, top, z1); put(x0, top, z0); put(x1, top, z1); put(x1, top, z0);
      for (const [di, dk, ax, az, bx, bz] of [[-1, 0, x0, z0, x0, z1], [1, 0, x1, z0, x1, z1], [0, -1, x0, z0, x1, z0], [0, 1, x0, z1, x1, z1]]) {
        if (i + di < 0 || k + dk < 0 || i + di >= CELLS || k + dk >= CELLS) continue;
        const low = level(t, i + di, k + dk);
        if (low >= top) continue;
        put(ax, low, az, 1); put(bx, low, bz, 1); put(bx, top, bz, 1); put(ax, low, az, 1); put(bx, top, bz, 1); put(ax, top, az, 1);
      }
    }
    ground = groups.map((data, n) => data.length ? {...buffer(data), image: terrainTexture(t.textures[n])} : null).filter(Boolean);
  }

  // ---- a large map's ground, by tiles ---------------------------------------
  // Tiles near the point looked at are drawn with every height, further ones with
  // every fourth, and the rest of the map from the coarse picture, in blocks.
  const NEAR = 2, MIDDLE = 6, BLOCK = 8;
  let detailed = new Map(), blocks = new Map();        // tile or block number -> buffers
  function dropTiles() {
    for (const m of detailed.values()) drop(m.parts);
    for (const m of blocks.values()) drop(m.parts);
    detailed = new Map(); blocks = new Map();
  }
  const buffers = groups => [...groups].map(([game, data]) => ({...buffer(data), image: terrainTexture({game})}));
  // `look`: the point the tiles are detailed around, the tiles from it drawn with
  // every height, and those drawn at all (-1: the coarse picture only)
  function tileParts(look = {x: cam.x, z: cam.z, near: NEAR, reach: cam.dist > 1500 ? -1 : MIDDLE}) {
    const map = Tiled.map;
    const parts = [];
    if (!map) return parts;
    const s = map.spec, side = Tiled.N * s.spacing, across = map.tiles;
    const fx = Math.floor((look.x - s.x) / side), fz = Math.floor((look.z - s.z) / side);
    const covered = new Set();
    let budget = 4, more = false;              // tiles built in one picture
    const reach = look.reach;
    for (let tz = Math.max(0, fz - reach); tz <= Math.min(across - 1, fz + reach); tz++)
      for (let tx = Math.max(0, fx - reach); tx <= Math.min(across - 1, fx + reach); tx++) {
        const t = Tiled.tile(tx, tz);
        if (!t) continue;                      // on its way
        const step = Math.max(Math.abs(tx - fx), Math.abs(tz - fz)) <= look.near ? 1 : 4;
        let m = detailed.get(t.at);
        if (!m || m.step !== step || m.version !== map.versions[t.at]) {
          if (budget > 0) {
            budget--;
            if (m) drop(m.parts);
            m = {step, version: map.versions[t.at], parts: buffers(Tiled.tileTriangles(t, step))};
            detailed.set(t.at, m);
          } else more = true;
        }
        if (!m) continue;
        covered.add(t.at);
        parts.push(...m.parts);
      }
    for (const [at, m] of detailed) if (!covered.has(at)) { drop(m.parts); detailed.delete(at) }
    for (let bz = 0; bz * BLOCK < across; bz++) for (let bx = 0; bx * BLOCK < across; bx++) {
      const tiles = [];
      let sum = 0;
      for (let tz = bz * BLOCK; tz < Math.min(across, (bz + 1) * BLOCK); tz++)
        for (let tx = bx * BLOCK; tx < Math.min(across, (bx + 1) * BLOCK); tx++) {
          const at = tz * across + tx;
          if (!covered.has(at)) { tiles.push(at); sum += map.versions[at] }
        }
      const key = bz * 64 + bx, sign = tiles.join() + ":" + sum;
      let m = blocks.get(key);
      if (!m || m.sign !== sign) {
        if (m) drop(m.parts);
        m = {sign, parts: buffers(Tiled.farTriangles(tiles))};
        blocks.set(key, m);
      }
      parts.push(...m.parts);
    }
    if (more) requestAnimationFrame(redraw);
    return parts;
  }

  // ---- trails on a large map ----------------------------------------------
  const strips = new Map();                              // trail number -> {key, part}
  function drawTrails(identity, lit) {
    const map = Tiled.map, list = trails();
    let sum = 0;
    if (map) for (const v of map.versions) sum += v;
    for (const [n, m] of strips) if (n >= list.length) { drop([m.part]); strips.delete(n) }
    gl.enable(gl.POLYGON_OFFSET_FILL); gl.polygonOffset(-2, -8);
    list.forEach((trail, n) => {
      if (!map || trail.points.length < 2) return;
      const key = JSON.stringify(trail) + map.key + ":" + sum + ":" + map.loaded.size;
      let m = strips.get(n);
      if (!m || m.key !== key) {
        if (m) drop([m.part]);
        const [env, name] = Roads.kindOf(trail.kind).game.split("/");
        m = {key, part: {...buffer(Roads.strip(trail, Tiled.height)), image: texture(`/api/png/${env}/${encodeURIComponent(name)}`)}};
        strips.set(n, m);
      }
      paint(m.part, identity, lit);
    });
    gl.disable(gl.POLYGON_OFFSET_FILL);
  }
  const trailSpot = p => project([p[0], (Tiled.height(p[0], p[1]) || 0) + 0.3, p[1]]);
  function drawTrailPoints(ctx) {
    const nodes = new Set(trailNodes());
    trails().forEach((trail, n) => {
      const chosen = trailPick && trailPick.road === n;
      ctx.strokeStyle = chosen ? "#ffe040" : "rgba(255,255,255,0.55)"; ctx.lineWidth = chosen ? 2 : 1;
      ctx.beginPath();
      let pen = false;
      for (const p of Roads.curve(trail)) {
        const s = trailSpot(p);
        if (s) ctx[pen ? "lineTo" : "moveTo"](s[0], s[1]);
        pen = !!s;
      }
      ctx.stroke();
      if (chosen && trail.points.length > 1 && trailHand()) {     // what Shape the ground would change
        const line = Roads.curve(trail), count = line.length - 1;
        const [from, to] = trailSpan(trail, trailPick, trailScope) || [0, count];
        ctx.strokeStyle = "#ff8c1a"; ctx.lineWidth = 5; ctx.beginPath(); pen = false;
        for (let i = from; i <= to; i++) {
          const s = trailSpot(line[i > count ? i - count : i]);
          if (s) ctx[pen ? "lineTo" : "moveTo"](s[0], s[1]);
          pen = !!s;
        }
        ctx.stroke();
      }
      trail.points.forEach((p, i) => {
        const s = trailSpot(p);
        if (!s) return;
        ctx.beginPath(); ctx.arc(s[0], s[1], chosen && nodes.has(i) ? 7 : 5, 0, 7);
        ctx.fillStyle = chosen && trailPick.point === i ? "#ffe040" : chosen && nodes.has(i) ? "#ff8c1a" : "#fff"; ctx.fill();
        ctx.lineWidth = 2; ctx.strokeStyle = "#000"; ctx.stroke();
      });
    });
    Profile.mark(ctx, project);
  }
  // a press with the road tool: a point, the middle of a trail, the next point, or a new trail
  function trailNodeAt() {
    const list = large() ? trails() : [];
    for (let n = list.length - 1; n >= 0; n--)
      for (let i = 0; i < list[n].points.length; i++) {
        const s = trailSpot(list[n].points[i]);
        if (s && Math.hypot(s[0] - mouse[0], s[1] - mouse[1]) < 11) return {road: n, point: i};
      }
    return null;
  }
  // a press on a point takes it in hand; on one of several chosen, it may be the start of a drag of them all
  function pressNode(on, stretch) {
    const one = trailPick && trailPick.road === on.road && trailNodes().length > 1 && trailNodes().includes(on.point);
    showTab("tool");
    if (!one || stretch) pickTrail(on.road, on.point, stretch);
    if (!stretch) held = {trail: true, moved: false, on, one};
  }
  function pressTrail(stretch) {
    const list = trails(), on = trailNodeAt();
    if (on) return pressNode(on, stretch);
    if (stretch) return say("Shift+click a point of the same trail to choose the stretch between.");
    const at = groundHit(...mouse);
    if (!at) return;
    const here = [at[0], at[2]];
    remember(); dirty = true; trailScope = "point";
    held = {trail: true, moved: true};
    for (let n = list.length - 1; n >= 0; n--) {
      const points = list[n].points;
      for (let i = 0; i + (list[n].route ? 0 : 1) < points.length; i++) {
        const [a, b] = [points[i], points[(i + 1) % points.length]], dx = b[0] - a[0], dz = b[1] - a[1];
        const t = ((here[0] - a[0]) * dx + (here[1] - a[1]) * dz) / (dx * dx + dz * dz || 1);
        if (t > 0.05 && t < 0.95 && Math.hypot(a[0] + dx * t - here[0], a[1] + dz * t - here[1]) < list[n].width / 2) {
          points.splice(i + 1, 0, here); trailPick = {road: n, point: i + 1}; showTrails(); return;
        }
      }
    }
    const t = trailPick && list[trailPick.road];
    if (t) delete trailPick.to;                    // the points are about to be numbered anew
    if (t && (trailPick.point === 0 || trailPick.point === t.points.length - 1)) {
      if (trailPick.point === 0 && t.points.length > 1) t.points.unshift(here);
      else { t.points.push(here); trailPick.point = t.points.length - 1 }
    } else {
      list.push({kind: trailKind, width: trailWidth, points: [here]});
      trailPick = {road: list.length - 1, point: 0};
    }
    showTrails();
  }
  function dragTrail() {
    const at = groundHit(...mouse), t = trailPick && trails()[trailPick.road];
    if (!at || !t) return;
    const grabbed = held.on ? held.on.point : trailPick.point;
    if (!held.moved) {
      const s = trailSpot(t.points[grabbed]);
      if (s && Math.hypot(s[0] - mouse[0], s[1] - mouse[1]) < 4) return;
      remember(); held.moved = true; dirty = true;
    }
    const dx = at[0] - t.points[grabbed][0], dz = at[2] - t.points[grabbed][1];
    for (const i of trailNodes()) { const p = t.points[i]; t.points[i] = [p[0] + dx, p[1] + dz, ...p.slice(2)] }
  }

  // ---- models ------------------------------------------------------------
  function boxData(low, high) {       // a solid box as triangles
    const p = i => [i & 1 ? high[0] : low[0], i & 2 ? high[1] : low[1], i & 4 ? high[2] : low[2]];
    const data = [];
    for (const [a, b, c, d] of [[0, 1, 3, 2], [4, 6, 7, 5], [0, 4, 5, 1], [2, 3, 7, 6], [0, 2, 6, 4], [1, 5, 7, 3]])
      for (const i of [a, b, c, a, c, d]) data.push(...p(i), 0, 0);
    return data;
  }
  function mesh(name) {
    const key = name.toLowerCase();
    let m = meshes.get(key);
    if (!m) {
      m = {parts: [], low: [-0.5, 0, -0.5], high: [0.5, 1, 0.5]}; meshes.set(key, m);
      const mine = generation;
      fetch("/api/mesh/" + encodeURIComponent(name)).then(r => r.ok ? r.json() : null).then(j => {
        if (!j || mine !== generation || lost) return;
        m.low = j.low; m.high = j.high;
        m.corners = Object.values(j.groups).flatMap(d => d.filter((_, i) => i % 5 < 3));   // for clicking
        for (const [texName, data] of Object.entries(j.groups))
          if (data.length) m.parts.push({...buffer(data), image: texName ? texture(textureUrl(texName)) : null});
        if (!m.parts.length) m.parts.push({...buffer(boxData(j.low, j.high)), image: null});
        redraw();
      });
    }
    return m;
  }

  // ---- the sun's shadows ---------------------------------------------------
  // What the game shows once the map is saved (castShadows, ground_mesh.c), live: hills and placed objects shade the ground.
  // Three square maps round the point looked at, as the sun sees it, each five times as wide as the one before; made again only
  // when something in them, or the point, has changed.
  const SUN_WAY = [-0.1751, 0.8267, -0.5348], SHADE_SIDE = 2048;
  const SUN_RIGHT = (v => v.map(k => k / Math.hypot(...v)))(cross([0, 1, 0], SUN_WAY)), SUN_UP = cross(SUN_WAY, SUN_RIGHT);
  let shadeProgram, shadeLoc, shadeMap = null, shadeFrame = null, shadeKeys = [], shadeMatrices = new Float32Array(48), litOn = true;
  const shadowsOn = () => !!(litOn && !simple && track.custom && track.terrain && !track.terrain.blocky && document.querySelector("#shadows").checked);

  // a model's triangles whole, and for one that has none to be read a rounded stand-in, half as wide as its
  // outline, so that it does not shade like a house (the game's big trees)
  function solidCorners(m) {
    if (m.corners.length) return m.corners;
    const [lo, hi] = [m.low, m.high], mid = [0, 1, 2].map(k => (lo[k] + hi[k]) / 2);
    const rx = (hi[0] - lo[0]) / 4, rz = (hi[2] - lo[2]) / 4, out = [];
    for (let i = 0; i < 8; i++) {
      const around = a => [mid[0] + rx * Math.cos(a * Math.PI / 4), lo[1] + (hi[1] - lo[1]) * 0.65, mid[2] + rz * Math.sin(a * Math.PI / 4)];
      for (const end of [[mid[0], hi[1], mid[2]], [mid[0], lo[1], mid[2]]]) out.push(...end, ...around(i), ...around(i + 1));
    }
    return out;
  }
  function caster(m) {
    if (!m.corners) return null;                  // on its way
    if (!m.caster) {
      const from = solidCorners(m), data = new Float32Array(from.length / 3 * 5);
      for (let i = 0; i < from.length / 3; i++) data.set([from[i * 3], from[i * 3 + 1], from[i * 3 + 2]], i * 5);
      m.caster = buffer(data);
    }
    return m.caster;
  }

  // `parts`: the ground as it is about to be drawn; round `centre`, the nearest map `reach` metres to each side
  function castSun(parts, centre, reach) {
    if (!shadowsOn()) return false;
    if (!shadeMap) {
      shadeMap = gl.createTexture(); gl.activeTexture(gl.TEXTURE1); gl.bindTexture(gl.TEXTURE_2D_ARRAY, shadeMap);
      gl.texStorage3D(gl.TEXTURE_2D_ARRAY, 1, gl.DEPTH_COMPONENT24, SHADE_SIDE, SHADE_SIDE, 3);
      for (const [k, v] of [[gl.TEXTURE_MIN_FILTER, gl.LINEAR], [gl.TEXTURE_MAG_FILTER, gl.LINEAR], [gl.TEXTURE_WRAP_S, gl.CLAMP_TO_EDGE],
        [gl.TEXTURE_WRAP_T, gl.CLAMP_TO_EDGE], [gl.TEXTURE_COMPARE_MODE, gl.COMPARE_REF_TO_TEXTURE], [gl.TEXTURE_COMPARE_FUNC, gl.LEQUAL]])
        gl.texParameteri(gl.TEXTURE_2D_ARRAY, k, v);
      gl.activeTexture(gl.TEXTURE0);
      shadeFrame = gl.createFramebuffer();
    }
    // the things that cast, with their places in the sun's own view, and a number that changes with any of them
    const things = [];
    let sign = parts.length;
    const mix = v => { sign = Math.imul(sign ^ v, 16777619) ^ (sign >>> 13) };
    for (const p of parts) mix(p.stamp);
    if (shown.has("object")) for (const b of track.boxes) {
      if (b.kind !== "object" || /^mod_tr_/i.test(b.name)) continue;
      const m = mesh(b.name.slice(0, -4)), part = caster(m);
      if (!part) continue;
      const matrix = modelMatrix(b.position, b.rotation, drawnSize(b));
      for (const v of new Int32Array(matrix.buffer)) mix(v);
      mix(part.stamp);
      const mid = [0, 1, 2].map(k => (m.low[k] + m.high[k]) / 2), half = [0, 1, 2].map(k => (m.high[k] - m.low[k]) / 2);
      const at = [0, 1, 2].map(k => matrix[k] * mid[0] + matrix[4 + k] * mid[1] + matrix[8 + k] * mid[2] + matrix[12 + k]);
      const far = [0, 1, 2].reduce((sum, a) => sum + half[a] * Math.hypot(matrix[a * 4], matrix[a * 4 + 1], matrix[a * 4 + 2]), 0);
      things.push({part, matrix, far, right: dot(at, SUN_RIGHT), up: dot(at, SUN_UP)});
    }
    const identity = modelMatrix([0, 0, 0], UPRIGHT, ONE), before = gl.getParameter(gl.VIEWPORT);
    let begun = false;
    reach = 1.2 ** Math.ceil(Math.log(Math.max(20, reach)) / Math.log(1.2)) * 1.15;
    for (let i = 0; i < 3; i++, reach *= 5) {
      // moved in steps, so that a small move of the view leaves it as it is and edges do not crawl
      const step = reach / 8, right = Math.round(dot(centre, SUN_RIGHT) / step) * step, up = Math.round(dot(centre, SUN_UP) / step) * step;
      const near = Math.round(dot(centre, SUN_WAY) / step) * step, deep = reach + 1000;      // to the sun, and how far each way from there
      const key = [sign, right, up, near, reach].join();
      if (shadeKeys[i] === key) continue;
      shadeKeys[i] = key;
      const m = shadeMatrices.subarray(i * 16, i * 16 + 16);
      for (let k = 0; k < 3; k++) { m[k * 4] = SUN_RIGHT[k] / reach; m[k * 4 + 1] = SUN_UP[k] / reach; m[k * 4 + 2] = -SUN_WAY[k] / deep; m[k * 4 + 3] = 0 }
      m[12] = -right / reach; m[13] = -up / reach; m[14] = near / deep; m[15] = 1;
      if (!begun) {
        begun = true;
        gl.useProgram(shadeProgram); gl.bindFramebuffer(gl.FRAMEBUFFER, shadeFrame);
        gl.viewport(0, 0, SHADE_SIDE, SHADE_SIDE); gl.enable(gl.DEPTH_TEST); gl.enable(gl.POLYGON_OFFSET_FILL);
        gl.drawBuffers([gl.NONE]); gl.readBuffer(gl.NONE);
      }
      gl.framebufferTextureLayer(gl.FRAMEBUFFER, gl.DEPTH_ATTACHMENT, shadeMap, 0, i);
      gl.clear(gl.DEPTH_BUFFER_BIT);
      gl.uniformMatrix4fv(shadeLoc.view, false, m);
      // the ground a little deeper, more where it lies aslant, or it would shade itself
      gl.polygonOffset(3, 0.4 / (2 * deep) * 2 ** 24); gl.uniformMatrix4fv(shadeLoc.model, false, identity);
      for (const p of parts) { gl.bindVertexArray(p.vao); gl.drawArrays(p.mode, 0, p.count) }
      gl.polygonOffset(0, 0);
      for (const t of things) {
        if (Math.abs(t.right - right) > reach + t.far || Math.abs(t.up - up) > reach + t.far || t.far < reach / SHADE_SIDE) continue;
        gl.uniformMatrix4fv(shadeLoc.model, false, t.matrix); gl.bindVertexArray(t.part.vao); gl.drawArrays(gl.TRIANGLES, 0, t.part.count);
      }
    }
    if (begun) {
      gl.disable(gl.POLYGON_OFFSET_FILL); gl.bindFramebuffer(gl.FRAMEBUFFER, null);
      gl.viewport(...before);
    }
    return true;
  }
  // the main program again, with the shadows and the lamps (a card's picture is taken by plain day, without lamps)
  function lightUp(shades) {
    const next = nextLamp(), list = litOn && !plain && track.custom ? [...lamps(), ...(next ? [next] : [])] : [], at = [], colour = [];
    for (const l of list.slice(0, MOST_LAMPS)) {
      at.push(...l.position, lampReach(l)); colour.push(...rgb(l.color).map(v => v * l.intensity), 0);
    }
    gl.useProgram(program);
    gl.uniform1f(loc.shaded, 0);
    if (shades) gl.uniformMatrix4fv(loc.toShade, false, shadeMatrices);
    if (at.length) { gl.uniform4fv(loc.lampAt, at); gl.uniform4fv(loc.lampColour, colour) }
    gl.uniform1i(loc.lamps, at.length / 4);
  }
  // the lamps' places: a dot in the colour, a line down to the ground, and how far those in hand reach
  function drawLamps(ctx) {
    if (!shown.has("lamp") || !track.custom) return;
    const chosen = selection(), next = nextLamp();
    for (const b of next ? [...lamps(), next] : lamps()) {
      const [x, y, z] = b.position, s = project(b.position), on = chosen.includes(b), ground = track.terrain ? terrainHeight(x, z) : null;
      if (on || b === next) {
        ctx.beginPath();
        for (let i = 0, pen = false; i <= 48; i++) {
          const a = i * Math.PI / 24, px = x + lampReach(b) * Math.sin(a), pz = z + lampReach(b) * Math.cos(a);
          const p = project([px, (track.terrain ? terrainHeight(px, pz) : null) ?? y, pz]);
          if (p) ctx[pen ? "lineTo" : "moveTo"](p[0], p[1]);
          pen = !!p;
        }
        ctx.lineWidth = 1; ctx.strokeStyle = b.color; ctx.setLineDash([5, 5]); ctx.stroke(); ctx.setLineDash([]);
      }
      if (!s) continue;
      const foot = ground !== null && project([x, ground, z]);
      ctx.lineWidth = 1; ctx.strokeStyle = "rgba(255,255,255,0.6)";
      if (foot) { ctx.beginPath(); ctx.moveTo(s[0], s[1]); ctx.lineTo(foot[0], foot[1]); ctx.stroke() }
      ctx.beginPath(); ctx.arc(s[0], s[1], on || b === hover ? 8 : 6, 0, 7); ctx.fillStyle = b.color; ctx.fill();
      ctx.lineWidth = on ? 3 : 2; ctx.strokeStyle = b === picked ? "#ffe040" : "#fff"; ctx.stroke();
    }
  }
  // the lamp a click would hang now: it already shines
  function nextLamp() {
    if (tool !== "place" || placing !== "lamp:" || held !== null || !visible()) return null;
    const at = groundHit(...mouse);
    return at && newLamp("", [at[0], at[1] + lampLook.up, at[2]], lampLook);
  }

  // ---- drawing -------------------------------------------------------------
  function paint(part, matrix, tint, flat) {
    if (part.image && part.image.missing) return;
    gl.uniformMatrix4fv(loc.model, false, matrix);
    gl.uniform4fv(loc.tint, tint);
    gl.uniform1f(loc.flatness, flat || !part.image ? 1 : 0);
    if (part.image) gl.bindTexture(gl.TEXTURE_2D, part.image.id);
    gl.bindVertexArray(part.vao);
    gl.drawArrays(part.mode, 0, part.count);
  }
  const rgb = hex => [1, 3, 5].map(i => parseInt(hex.slice(i, i + 2), 16) / 255);

  function render() {
    if (!track || !cv.clientWidth || lost) return;
    if (groundStale) piece("the ground", buildGround);
    const w = cv.clientWidth, h = cv.clientHeight, ratio = window.devicePixelRatio || 1;
    if (cv.width !== Math.round(w * ratio) || cv.height !== Math.round(h * ratio)) {
      cv.width = Math.round(w * ratio); cv.height = Math.round(h * ratio);
    }
    over.width = w; over.height = h;
    const parts = [...ground, ...large() && piece("the ground", tileParts) || []];
    const shades = piece("the shadows", () => castSun(parts, [cam.x, cam.y, cam.z], cam.dist * 1.1));
    const a = axes(), env = piece("the sky", atmosphere);
    gl.bindFramebuffer(gl.FRAMEBUFFER, null);
    let sky = [0.55, 0.68, 0.82];
    if (env) sky = env.haze;
    gl.viewport(0, 0, cv.width, cv.height);
    gl.clearColor(...sky.map((v, i) => v * terrainLight[i] * skyLight[i]), 1);
    gl.clear(gl.COLOR_BUFFER_BIT | gl.DEPTH_BUFFER_BIT);
    gl.enable(gl.DEPTH_TEST);
    gl.useProgram(program);
    gl.uniform1f(loc.shaded, 0); gl.uniform1i(loc.lamps, 0);
    gl.uniformMatrix4fv(loc.view, false, viewMatrix(a, w / h));
    gl.uniform1f(loc.ceiling, 1e9);
    gl.uniform3fv(loc.eye, a.eye); gl.uniform3fv(loc.haze, sky);
    gl.uniform3fv(loc.fog, fogNow(env));
    gl.uniform3fv(loc.light, terrainLight);            // the track's lighting, on everything as in the game
    sunlight();
    const identity = modelMatrix([0, 0, 0], UPRIGHT, ONE), white = [1, 1, 1, 1];
    if (env) piece("the sky", () => drawSky(a, env));
    // new ground replaces the original scenery, also before it is saved
    piece("the lamps", () => lightUp(shades));
    if (!track.terrain) for (const part of world) paint(part, identity, white);
    gl.uniform1f(loc.shaded, shades ? 1 : 0);
    for (const part of parts) paint(part, identity, white);
    if (large()) piece("the trails", () => drawTrails(identity, white));
    gl.uniform1f(loc.shaded, 0);
    const chosen = new Set(selection());
    for (const b of track.boxes) {
      if (b.kind !== "object" || !shown.has("object")) continue;
      piece("the object " + b.name, () => {
        const m = mesh(b.name.slice(0, -4));
        const tint = chosen.has(b) && !plain ? [1.5, 1.35, 0.7, 1] : white;
        for (const part of m.parts) paint(part, modelMatrix(b.position, b.rotation, drawnSize(b)), part.image ? tint : [0.7, 0.6, 0.45, 1]);
      });
    }
    gl.uniform1i(loc.lamps, 0);
    piece("the water", () => drawWater(env));
    if (plain) return;
    piece("the marks", () => drawMarks(chosen, identity));
    if (drawn < 3) firstLook();
  }
  // Whether the first pictures arrived at all: a browser that has given up on 3D, or a card that takes the program and then
  // does not draw with it, leaves no other sign.
  function firstLook() {
    drawn++;
    const error = gl.getError(), corner = new Uint8Array(4);
    gl.readPixels(0, 0, 1, 1, gl.RGBA, gl.UNSIGNED_BYTE, corner);
    if (!error && corner[3]) return;
    const why = error ? "graphics error " + error : "the pictures come out empty";
    if (gl.isContextLost()) return;             // that has its own way back
    if (simple) return giveUp(why);
    console.error("3D view:", why, "- without shadows and lamps from here on");
    try { simple = true; makePrograms(); drawn = 0; redraw() } catch (err) { giveUp(err.message) }
  }
  function drawMarks(chosen, identity) {
    gl.uniform3fv(loc.light, [1, 1, 1]);                // the editor's own marks keep their colours
    if (tool === "place" && placing && held === null) {
      const at = groundHit(...mouse);
      if (at && placing === "water:") paint(unit, modelMatrix([at[0], at[1] + WATER_OVER / 2, at[2]], UPRIGHT, [40, WATER_OVER, 40]), [...rgb(COLOURS.water), 1], true);
      else if (at && placing !== "lamp:" && placing !== "gate:") for (const part of mesh(placing).parts) paint(part, modelMatrix(at, UPRIGHT, ONE), [0.7, 1.3, 0.8, 1]);
    }
    // boxes as outlines
    for (const b of track.boxes) {
      if (b.kind === "object" || b.kind === "arch" || b.kind === "AI line" || b.kind === "lamp" || !shown.has(b.kind)) continue;
      const colour = chosen.has(b) ? [1, 1, 1] : rgb(COLOURS[b.kind]);
      paint(unit, modelMatrix(b.position, b.rotation, b.size.map(v => Math.max(0.2, v))), [...colour, 1], true);
      const front = [0, 1, 2].map(i => b.position[i] + b.rotation[6 + i] * (b.size[2] / 2 + 2.5));
      paint(line(b.position, front), identity, [...colour, 1], true);
    }
    // a frame round every chosen model, and a thin one round the model under the pointer
    const frame = (b, colour) => {
      const m = mesh(b.name.slice(0, -4)), r = b.rotation, s = drawnSize(b);
      const mid = [0, 1, 2].map(k => (m.low[k] + m.high[k]) / 2 * s[k]);
      const centre = [0, 1, 2].map(i => b.position[i] + r[i] * mid[0] + r[3 + i] * mid[1] + r[6 + i] * mid[2]);
      const size = [0, 1, 2].map(k => Math.max(0.05, (m.high[k] - m.low[k]) * s[k]));
      paint(unit, modelMatrix(centre, r, size), [...colour, 1], true);
    };
    gl.disable(gl.DEPTH_TEST);
    for (const b of track.boxes)
      if (b.kind === "object" && shown.has("object") && chosen.has(b)) frame(b, b === picked ? [1, 0.75, 0.2] : [1, 0.55, 0.1]);
    if (hover && hover.kind === "object" && !chosen.has(hover) && track.boxes.includes(hover)) frame(hover, [0.6, 0.85, 1]);
    gl.enable(gl.DEPTH_TEST);
    if (tool === "sculpt" && brush.mode !== "slope" && brush.mode !== "jump" || tool === "paint" || tool === "scatter") drawBrush(identity);
    labels();
    drawLamps(over.getContext("2d"));
    if (large() && (tool === "road" || shown.has("trail"))) drawTrailPoints(over.getContext("2d"));
    if (tool === "sculpt" && brush.mode === "slope") drawSlope(over.getContext("2d"));
    if (tool === "sculpt" && brush.mode === "jump" && track.terrain) drawJump(over.getContext("2d"));
  }
  // The map view's picture: the same ground and models, seen straight down with no
  // perspective, so it lines up with the marks drawn over it at any zoom. Drawn
  // into the (hidden) 3D canvas, to be copied at once. null if 3D cannot draw.
  function overhead(look, width, height) {
    if (!gl || lost || gl.isContextLost() || !track || !width || !height) return null;
    dirtyFrame = false;
    if (groundStale) buildGround();
    cv.width = width; cv.height = height;
    const span = Math.max(width, height) / 2 / look.scale, map = large() ? Tiled.map : null;
    const across = map ? Math.ceil(span / (Tiled.N * map.spec.spacing)) : 0;
    const parts = [...ground, ...large() ? tileParts({x: look.x, z: look.z, near: across <= 5 ? across : -1, reach: across <= 12 ? across : -1}) : []];
    const shades = castSun(parts, [look.x, track.terrain ? terrainHeight(look.x, look.z) || 0 : 0, look.z], span * 1.1);
    const sx = 2 * look.scale / width, sy = 2 * look.scale / height;
    // world x goes right, z up the screen, and whatever is higher hides what is under it
    const straightDown = new Float32Array([sx, 0, 0, 0, 0, 0, -1 / 5000, 0, 0, sy, 0, 0, -look.x * sx, -look.z * sy, 0, 1]);
    gl.viewport(0, 0, width, height);
    gl.clearColor(0.07, 0.08, 0.1, 1);
    gl.clear(gl.COLOR_BUFFER_BIT | gl.DEPTH_BUFFER_BIT);
    gl.enable(gl.DEPTH_TEST);
    gl.useProgram(program);
    gl.uniformMatrix4fv(loc.view, false, straightDown);
    gl.uniform3fv(loc.eye, [look.x, 0, look.z]); gl.uniform3fv(loc.haze, [0, 0, 0]);
    gl.uniform3fv(loc.fog, [1e9, 2e9, 0]);
    gl.uniform3fv(loc.light, terrainLight);
    lightUp(shades);
    const identity = modelMatrix([0, 0, 0], UPRIGHT, ONE), white = [1, 1, 1, 1];
    // a stadium has a roof: cut its scenery off a little above the highest place raced or started on
    const roofed = !track.terrain && /^stadium/i.test(track.env);
    gl.uniform1f(loc.ceiling, roofed ? 12 + Math.max(...track.boxes.filter(b => b.kind === "grid" || b.kind === "AI line").map(b => b.position[1])) : 1e9);
    if (!track.terrain) for (const part of world) paint(part, identity, white);
    gl.uniform1f(loc.ceiling, 1e9);
    gl.uniform1f(loc.shaded, shades ? 1 : 0);
    for (const part of parts) paint(part, identity, white);
    if (large()) drawTrails(identity, white);
    gl.uniform1f(loc.shaded, 0);
    const chosen = new Set(selection());
    for (const b of track.boxes) {
      if (b.kind !== "object" || !shown.has("object")) continue;
      const tint = chosen.has(b) ? [1.5, 1.35, 0.7, 1] : [1, 1, 1, 1];
      for (const part of mesh(b.name.slice(0, -4)).parts)
        paint(part, modelMatrix(b.position, b.rotation, drawnSize(b)), part.image ? tint : [0.7, 0.6, 0.45, 1]);
    }
    drawWater(null);                    // the map's own
    // a browser that has given up on 3D leaves the picture empty, not even cleared
    const corner = new Uint8Array(4);
    gl.readPixels(0, 0, 1, 1, gl.RGBA, gl.UNSIGNED_BYTE, corner);
    return corner[3] ? cv : null;
  }

  // a large map is looked at from far off: the track's fog would hide it. While the
  // Look page is open the fog is what is being set, so it is drawn as the game has it
  const settingFog = () => tab === "map" &&
    document.querySelector('.page[data-name="looks"]').classList.contains("on");
  const fogNow = env => env && settingFog() ? [env.fog[0], env.fog[1], 1]
    : large() ? [1500, 14000, 0.7] : env ? env.fog : [250, 1650, 0.75];
  // ---- sky, fog and water, as the track's settings describe them ----------------
  let terrainLight = [1, 1, 1], skyLight = [1, 1, 1];
  // the track's own ambient and sun colours, which the game lights everything but the sky with
  function sunlight() {
    gl.uniform3fv(loc.ambient, (!plain && colourOf("mAmbientColour")) || [0.4, 0.4, 0.5]);
    gl.uniform3fv(loc.sun, (!plain && colourOf("mSunColour")) || [0.8, 0.8, 0.7]);
  }
  let sheet = null, atmoOn = true, skyFile = null, skyParts = [];
  const colourOf = name => {
    const c = track.colours && track.colours[name];
    return c ? [+c.R, +c.G, +c.B] : null;
  };
  function atmosphere() {
    if (!atmoOn || plain || !track.settings) return null;
    const s = track.settings, distance = Math.max(50, +s.mDrawDistance || 600);
    const start = Math.max(0, +s.mFogStartDistance || 0) * distance;
    const end = Math.max(start + 1, (+s.mFogEndDistance || 1) * distance);
    const file = s.mSkyFilename || "";
    if (file !== skyFile) {
      skyFile = file; drop(skyParts); skyParts = [];
      const mine = generation;
      fetch("/api/sky/" + encodeURIComponent(file)).then(r => r.ok ? r.json() : null).then(j => {
        if (!j || mine !== generation || file !== skyFile) return;
        const stem = file.replace(/^.*[\\/]/, "").replace(/\.rom$/i, "");
        for (const [name, data] of Object.entries(j.groups))
          if (data.length) skyParts.push({...buffer(data), image: texture("/api/png/sky/" + encodeURIComponent(name || stem))});
        redraw();
      });
    }
    return {haze: colourOf("mFogColour") || [0.6, 0.6, 0.6], fog: [start, end, 0.85],
            water: colourOf("mWaterColour") || [0.3, 0.5, 0.7], waterAlpha: +(track.colours.mWaterColour || {}).A || 0.6,
            offset: +s.mSkyYOffset || 0};
  }
  function drawSky(a, env) {
    if (!skyParts.length) return;
    gl.uniform3fv(loc.fog, [1e9, 2e9, 0]);              // the sky is not behind fog
    gl.disable(gl.DEPTH_TEST);
    const matrix = modelMatrix([a.eye[0], a.eye[1] + 0.3 * 2500 + env.offset * 0.2, a.eye[2]], UPRIGHT, [2500, 2500, 2500]);
    gl.uniform3fv(loc.ambient, [1.0633, 1.0633, 1.0633]); gl.uniform3fv(loc.sun, [0, 0, 0]);   // nor is it lit
    for (const part of skyParts) paint(part, matrix, [...skyLight, 1]);
    sunlight();
    gl.enable(gl.DEPTH_TEST);
    gl.uniform3fv(loc.fog, fogNow(env));
  }
  // the game's "waterbox" volumes: a see-through sheet at their top
  function drawWater(env) {
    const boxes = track.boxes.filter(b => b.kind === "water" || env && b.kind !== "object" && /water/i.test(b.name));
    if (!boxes.length) return;
    gl.enable(gl.BLEND); gl.blendFunc(gl.SRC_ALPHA, gl.ONE_MINUS_SRC_ALPHA); gl.depthMask(false);
    const theirs = env && [...env.water, Math.min(0.75, Math.max(0.35, env.waterAlpha * 0.8))];
    const own = [...rgb(track.water.colour), 0.5 + 0.45 * track.water.murk];
    for (const b of boxes) {
      const top = b.position.map((v, i) => v + b.rotation[3 + i] * b.size[1] / 2);
      const m = modelMatrix(top, b.rotation, [b.size[0], 0.05, b.size[2]]);
      sheet = sheet || buffer([-.5, 0, -.5, 0, 0, .5, 0, -.5, 0, 0, .5, 0, .5, 0, 0, -.5, 0, -.5, 0, 0, .5, 0, .5, 0, 0, -.5, 0, .5, 0, 0]);
      paint(sheet, m, b.kind === "water" ? own : theirs, true);
    }
    gl.depthMask(true); gl.disable(gl.BLEND);
  }
  let spare = null;
  function line(p, q) {
    if (spare) drop([spare]);
    spare = buffer([...p, 0, 0, ...q, 0, 0], gl.LINES);
    return spare;
  }
  let ring = null;
  // the slope to be made: its middle at the two heights, and its edges
  function drawSlope(ctx) {
    const a = slope.from, b = slope.to || (slope.from && groundHit(...mouse));
    if (!a) return;
    const long = b ? Math.hypot(b[0] - a[0], b[2] - a[2]) || 1 : 1;
    const side = b ? [(b[2] - a[2]) / long * slope.width / 2, -(b[0] - a[0]) / long * slope.width / 2] : [0, 0];
    const line = (from, to, off) => {
      const p = project([from[0] + side[0] * off, from[1], from[2] + side[1] * off]);
      const q = project([to[0] + side[0] * off, to[1], to[2] + side[1] * off]);
      if (p && q) { ctx.beginPath(); ctx.moveTo(p[0], p[1]); ctx.lineTo(q[0], q[1]); ctx.stroke() }
    };
    ctx.strokeStyle = "#ffe040"; ctx.lineWidth = 2;
    if (b) for (const off of [-1, 0, 1]) line(a, b, off);
    line(a, a, 0);
    for (const end of [a, slope.to]) {
      const s = end && project(end);
      if (s) { ctx.beginPath(); ctx.arc(s[0], s[1], 6, 0, 7); ctx.fillStyle = "#ffe040"; ctx.fill() }
    }
    if (b) { line(a, a, 1); line(a, a, -1); line(b, b, 1); line(b, b, -1) }
  }
  // the way a jump being placed is ridden: towards the drag, else away from the camera
  function jumpWay(from) {
    const to = groundHit(...mouse);
    let dx = to ? to[0] - from[0] : 0, dz = to ? to[2] - from[2] : 0;
    if (Math.hypot(dx, dz) < 3) [dx, , dz] = axes().f;
    const long = Math.hypot(dx, dz) || 1;
    return [dx / long, dz / long];
  }
  // the jump about to be stamped, as three lines over the ground
  function drawJump(ctx) {
    const from = held && held.jump || groundHit(...mouse);
    if (!from) return;
    const [dx, dz] = jumpWay(from), shape = jumpShape();
    ctx.strokeStyle = "#ffe040";
    for (const side of [-1, 0, 1]) {
      const v = side * jump.width / 2;
      ctx.lineWidth = side ? 1.5 : 2.5; ctx.beginPath();
      let pen = false;
      for (let i = 0; i <= 48; i++) {
        const u = shape.total * i / 48, x = from[0] + dx * u + dz * v, z = from[2] + dz * u - dx * v;
        const y = terrainHeight(x, z), p = y !== null && project([x, y + shape.at(u), z]);
        if (p) ctx[pen ? "lineTo" : "moveTo"](p[0], p[1]);
        pen = !!p;
      }
      ctx.stroke();
    }
  }
  function drawBrush(identity) {
    const at = track.terrain && groundHit(...mouse);
    if (!at) return;
    const data = [];
    for (let i = 0; i <= 64; i++) {
      const x = at[0] + Math.cos(i / 64 * 2 * Math.PI) * brush.radius, z = at[2] + Math.sin(i / 64 * 2 * Math.PI) * brush.radius;
      const y = terrainHeight(x, z);
      data.push(x, (y === null ? at[1] : y) + 0.4, z, 0, 0);
    }
    if (ring) drop([ring]);
    ring = buffer(data, gl.LINE_STRIP);
    // sculpting: green for a gentle brush through yellow to red for the strongest
    const hard = tool === "sculpt" ? (brush.strength - 1) / 29 : null;
    const colour = hard === null ? [1, 0.9, 0.2, 1] : [Math.min(1, hard * 2), Math.min(1, 2 - hard * 2) * 0.9, 0.15, 1];
    gl.disable(gl.DEPTH_TEST); paint(ring, identity, colour, true); gl.enable(gl.DEPTH_TEST);
  }
  function labels() {
    ctx.clearRect(0, 0, over.width, over.height);
    ctx.font = "12px system-ui"; ctx.textAlign = "left";
    if (shown.has("AI line")) drawAiLine();
    if (shown.has("checkpoint")) drawRoute();
    for (const b of track.boxes) {
      if (!shown.has(b.kind) || b.kind === "arch") continue;
      if (b !== picked && !["checkpoint", "start line", "grid"].includes(b.kind)) continue;
      const s = project(b.position);
      if (!s || (b !== picked && s[2] > 400)) continue;
      const short = b === picked ? b.name : b.name.replace(/ ?Arcade.*/i, "").replace("Checkpoint ", "CP ");
      ctx.lineWidth = 3; ctx.strokeStyle = "#000"; ctx.strokeText(short, s[0] + 5, s[1] - 4);
      ctx.fillStyle = b === picked ? "#fff" : COLOURS[b.kind]; ctx.fillText(short, s[0] + 5, s[1] - 4);
      ctx.fillRect(s[0] - 3, s[1] - 3, 6, 6);
    }
    if (tool === "select" || tool === "line") drawGizmo();
    if (held && held.band) {
      const [a, b] = held.band;
      ctx.strokeStyle = "#fff"; ctx.lineWidth = 1; ctx.setLineDash([5, 4]);
      ctx.strokeRect(a[0], a[1], b[0] - a[0], b[1] - a[1]); ctx.setLineDash([]);
    }
    if (op) readout();
  }
  function redraw() { dirtyFrame = true }

  // where the computer riders drive: the points, and which way they lead
  function drawAiLine() {
    const mine = linePoints(), seen = new Map(mine.map(b => [b.id, project(b.position)]));
    const chosen = new Set(selection()), far = tool === "line" ? 2500 : 600;
    if (showSides()) drawSides(mine, far);
    ctx.strokeStyle = ctx.fillStyle = COLOURS["AI line"]; ctx.lineWidth = 2;
    for (const p of mine) for (const n of p.next) {
      const a = seen.get(p.id), b = seen.get(n);
      if (!a || !b || Math.min(a[2], b[2]) >= far) continue;
      ctx.beginPath(); ctx.moveTo(a[0], a[1]); ctx.lineTo(b[0], b[1]); ctx.stroke();
      if (Math.min(a[2], b[2]) > 200 || Math.hypot(b[0] - a[0], b[1] - a[1]) < 24) continue;
      ctx.save(); ctx.translate((a[0] + b[0]) / 2, (a[1] + b[1]) / 2); ctx.rotate(Math.atan2(b[1] - a[1], b[0] - a[0]));
      ctx.beginPath(); ctx.moveTo(6, 0); ctx.lineTo(-4, 4); ctx.lineTo(-4, -4); ctx.fill(); ctx.restore();
    }
    for (const p of mine) {
      const s = seen.get(p.id), big = chosen.has(p) ? 8 : tool === "line" ? 6 : 3;
      if (!s || s[2] >= (tool === "line" ? 2500 : 250)) continue;
      ctx.fillStyle = chosen.has(p) ? "#fff" : NODE_COLOUR; ctx.strokeStyle = "#000"; ctx.lineWidth = 1.5;
      ctx.beginPath(); ctx.arc(s[0], s[1], big, 0, 7); ctx.fill(); ctx.stroke();
    }
    for (const h of roomHandles()) {
      ctx.fillStyle = "#fff"; ctx.strokeStyle = "#000"; ctx.lineWidth = 1.5;
      ctx.fillRect(h.s[0] - 6, h.s[1] - 6, 12, 12); ctx.strokeRect(h.s[0] - 6, h.s[1] - 6, 12, 12);
    }
  }
  // a point of the edges: on your own ground, else level with its line point
  // (searching an original track's triangles for every one of them is too slow)
  const onGround = ([x, z], y) => project([x, ((track.terrain ? terrainHeight(x, z) : null) ?? y) + 0.3, z]);
  // the room on each side of the line (teal) and where riders are put back (red)
  function drawSides(mine, far) {
    const sides = lineSides(), byId = new Map(mine.map(b => [b.id, b]));
    for (const [key, colour, dash] of [["room", "#40f0e0", []], ["reset", "#ff5050", [7, 5]]]) {
      ctx.strokeStyle = colour; ctx.lineWidth = 1.5; ctx.setLineDash(dash); ctx.beginPath();
      for (const p of mine) for (const n of p.next) for (const k of [0, 1]) {
        if (!byId.has(n)) continue;
        const a = onGround(sides.get(p.id)[key][k], p.position[1]), b = onGround(sides.get(n)[key][k], byId.get(n).position[1]);
        if (a && b && Math.min(a[2], b[2]) < far) { ctx.moveTo(a[0], a[1]); ctx.lineTo(b[0], b[1]) }
      }
      ctx.stroke();
    }
    ctx.setLineDash([]);
  }
  // the selected point's two room handles, on screen
  function roomHandles() {
    if (picked?.kind !== "AI line" || !showSides()) return [];
    return lineSides().get(picked.id).room.map((p, side) => ({side, s: onGround(p, picked.position[1])})).filter(h => h.s);
  }

  // the race route: a line through the checkpoints in the order they are driven
  function drawRoute() {
    const at = new Map();
    for (const b of track.boxes) {
      const n = b.kind === "checkpoint" && /^checkpoint (\d+)/i.exec(b.name);
      if (n && !at.has(+n[1])) at.set(+n[1], b.position);
    }
    const stops = order().map(n => at.get(n)).filter(Boolean);
    ctx.strokeStyle = ctx.fillStyle = "#ffcf40"; ctx.lineWidth = 2;
    for (let i = 0; i < stops.length && stops.length > 1; i++) {
      const a = project(stops[i]), b = project(stops[(i + 1) % stops.length]);
      if (!a || !b) continue;
      ctx.setLineDash([8, 6]); ctx.beginPath(); ctx.moveTo(a[0], a[1]); ctx.lineTo(b[0], b[1]); ctx.stroke();
      ctx.setLineDash([]);
      const angle = Math.atan2(b[1] - a[1], b[0] - a[0]);
      ctx.save(); ctx.translate((a[0] + b[0]) / 2, (a[1] + b[1]) / 2); ctx.rotate(angle);
      ctx.beginPath(); ctx.moveTo(8, 0); ctx.lineTo(-5, 6); ctx.lineTo(-5, -6); ctx.fill(); ctx.restore();
    }
  }

  // ---- the selection ---------------------------------------------------------
  // `picked` is the one the side panel shows; setting it elsewhere starts over
  function selection() {
    if (owner !== picked) { extras = []; owner = picked }
    return picked ? [picked, ...extras.filter(b => b !== picked && track.boxes.includes(b))] : [];
  }
  function choose(list) {
    picked = list[0] || null; extras = list.slice(1); owner = picked;
  }

  // ---- moving, turning and scaling -------------------------------------------
  const AXES = [[1, 0, 0], [0, 1, 0], [0, 0, 1]], AXIS_COLOURS = ["#ff5a5a", "#5ae06a", "#5a96ff"];
  const wrap = a => Math.atan2(Math.sin(a), Math.cos(a));
  const spin = (v, axis, angle) => {            // v turned about a unit axis
    const c = Math.cos(angle), s = Math.sin(angle), k = cross(axis, v), d = dot(axis, v) * (1 - c);
    return [0, 1, 2].map(i => v[i] * c + k[i] * s + axis[i] * d);
  };
  function middle(list) {
    return [0, 1, 2].map(i => list.reduce((sum, b) => sum + b.position[i], 0) / list.length);
  }
  // scaling goes along the thing's own sides; moving and turning along the world's
  function direction(axis, kind) {
    if (kind !== "scale" || !picked) return AXES[axis];
    const r = picked.rotation, v = [r[axis * 3], r[axis * 3 + 1], r[axis * 3 + 2]], n = Math.hypot(...v) || 1;
    return v.map(x => x / n);
  }
  // the handles on screen: for each axis the line or ring to draw and to grab
  function handles() {
    const chosen = selection().filter(b => shown.has(b.kind));
    if (!chosen.length || gizmo === "rotate" && chosen.every(b => b.kind === "lamp")) return [];
    const pivot = middle(chosen), centre = project(pivot);
    if (!centre) return [];
    const size = Math.hypot(...sub(pivot, axes().eye)) * 0.11, out = [];
    for (let axis = 0; axis < 3; axis++) {
      if (picked.kind === "arch" && (gizmo === "scale" || (gizmo === "rotate" && axis !== 1))) continue;
      const u = direction(axis, gizmo);
      let points;
      if (gizmo === "rotate") {
        const side = AXES[(axis + 1) % 3], other = cross(u, side);
        points = [];
        for (let i = 0; i <= 48; i++) {
          const a = i / 48 * 2 * Math.PI;
          points.push(project([0, 1, 2].map(k => pivot[k] + (side[k] * Math.cos(a) + other[k] * Math.sin(a)) * size)));
        }
      } else points = [centre, project([0, 1, 2].map(k => pivot[k] + u[k] * size))];
      if (points.every(Boolean)) out.push({axis, points});
    }
    return out;
  }
  function drawGizmo() {
    for (const {axis, points} of handles()) {
      const colour = op && op.axis === axis ? "#ffe040" : AXIS_COLOURS[axis];
      ctx.strokeStyle = ctx.fillStyle = colour; ctx.lineWidth = 3;
      ctx.beginPath(); points.forEach((p, i) => ctx[i ? "lineTo" : "moveTo"](p[0], p[1])); ctx.stroke();
      if (gizmo === "rotate") continue;
      const [a, b] = points, angle = Math.atan2(b[1] - a[1], b[0] - a[0]);
      ctx.save(); ctx.translate(b[0], b[1]); ctx.rotate(angle); ctx.beginPath();
      if (gizmo === "scale") ctx.rect(-5, -5, 10, 10);
      else { ctx.moveTo(10, 0); ctx.lineTo(-3, 7); ctx.lineTo(-3, -7) }
      ctx.fill(); ctx.restore();
    }
  }
  function handleAt(x, y) {
    let best = null, dist = 9;
    for (const {axis, points} of handles()) {
      for (let i = 1; i < points.length; i++) {
        const a = points[i - 1], b = points[i], dx = b[0] - a[0], dy = b[1] - a[1];
        // the middle of a straight handle is left free, to drag the thing itself
        const from = points.length === 2 ? 0.3 : 0;
        const t = Math.max(from, Math.min(1.15, ((x - a[0]) * dx + (y - a[1]) * dy) / (dx * dx + dy * dy || 1)));
        const d = Math.hypot(a[0] + dx * t - x, a[1] + dy * t - y);
        if (d < dist) { dist = d; best = axis }
      }
    }
    return best;
  }

  function begin(kind, axis, from, modal) {
    const chosen = selection();
    if (!chosen.length) return false;
    // a lamp is dragged by the ground below it, not by what shows behind it
    let lift = [0, 0];
    if (picked.kind === "lamp") {
      const [x, y, z] = picked.position, ground = heightAt(x, z, y), s = project(picked.position), foot = ground !== null && project([x, ground, z]);
      if (s && foot) lift = [foot[0] - s[0], foot[1] - s[1]];
    }
    op = {kind, axis, lift, from: [...from], at: [...from], modal, typed: "", changed: false, wasDirty: dirty,
      snap: snapping, pivot: middle(chosen),
      items: chosen.map(b => ({b, position: [...b.position], rotation: [...b.rotation], size: [...b.size]}))};
    redraw();
    return true;
  }
  function back() {
    for (const {b, position, rotation, size} of op.items) {
      b.position.splice(0, 3, ...position); b.rotation.splice(0, 9, ...rotation); b.size.splice(0, 3, ...size);
    }
  }
  function end(keep) {
    if (!op) return;
    if (!keep && op.changed) { back(); past.pop(); dirty = op.wasDirty }
    // a pad lies along the ground it was put on, unless it was lifted off it; water is always level
    if (keep && op.changed) for (const {b} of op.items) {
      if (isPad(b) && !(op.kind === "move" && op.axis === 1)) settlePad(b);
      if (b.kind === "water") levelWater(b);
      if (b.kind === "lamp") levelLamp(b);
      if (b.kind === "gate") levelGate(b);
    }
    op = null; showBox(); redraw();
  }
  // how far along an axis through the pivot the pointer is
  function along(u, at) {
    const r = ray(...at), w = sub(r.o, op.pivot), b = dot(u, r.d);
    return 1 - b * b < 0.02 ? 0 : (dot(u, w) - b * dot(r.d, w)) / (1 - b * b);
  }
  // the whole change is worked out from where things started, every time
  function apply() {
    if (!op.changed) { remember(); op.changed = true }
    back();
    const typed = parseFloat(op.typed), has = !Number.isNaN(typed);
    const step = (v, size) => op.snap && !has ? Math.round(v / size) * size : v;
    if (op.kind === "move") {
      if (op.axis === null && !has) {                   // along the ground
        const [a, c] = [op.from, op.at].map(p => groundHit(p[0] + op.lift[0], p[1] + op.lift[1]));
        if (a && c) for (const {b} of op.items) {
          const p = b.position, was = heightAt(p[0], p[2], p[1]);
          p[0] += step(c[0] - a[0], 0.5); p[2] += step(c[2] - a[2], 0.5);
          const now = was === null ? null : heightAt(p[0], p[2], was);
          if (now !== null) p[1] += now - was;
        }
      } else {
        const u = AXES[op.axis ?? 0];
        const d = has ? typed : step(along(u, op.at) - along(u, op.from), 0.5);
        for (const {b} of op.items) for (let i = 0; i < 3; i++) b.position[i] += u[i] * d;
      }
    } else if (op.kind === "rotate") {
      const axis = op.items.some(i => i.b.kind === "arch") ? 1 : op.axis ?? 1, u = AXES[axis];
      let angle;
      if (has) angle = typed * Math.PI / 180;
      else {
        const c = project(op.pivot), seen = a => Math.atan2(a[1] - c[1], a[0] - c[0]);
        const edgeOn = Math.abs(dot(u, ray(c[0], c[1]).d)) < 0.2;
        if (edgeOn) angle = (op.at[0] - op.from[0]) * 0.01;
        else {                          // which way on screen this axis turns
          const side = AXES[(axis + 1) % 3], reach = Math.hypot(...sub(op.pivot, axes().eye)) * 0.1;
          const p = v => project([0, 1, 2].map(i => op.pivot[i] + v[i] * reach));
          const a = p(side), b = p(spin(side, u, 0.1));
          const way = a && b && wrap(seen(b) - seen(a)) < 0 ? -1 : 1;
          angle = way * wrap(seen(op.at) - seen(op.from));
        }
        angle = step(angle, Math.PI / 12);
      }
      for (const {b} of op.items) {
        for (let row = 0; row < 9; row += 3) b.rotation.splice(row, 3, ...spin(b.rotation.slice(row, row + 3), u, angle));
        const turned = spin(sub(b.position, op.pivot), u, angle);
        for (let i = 0; i < 3; i++) b.position[i] = op.pivot[i] + turned[i];
      }
    } else {
      const c = project(op.pivot);
      let f = typed;
      if (!has) f = c ? step(Math.hypot(op.at[0] - c[0], op.at[1] - c[1]) /
        Math.max(8, Math.hypot(op.from[0] - c[0], op.from[1] - c[1])), 0.1) : 1;
      f = Math.max(0.05, f);
      for (const {b} of op.items) {
        if (b.kind === "arch") continue;
        for (let i = 0; i < 3; i++) {
          // a model of the game's has one size, whichever handle is pulled
          if (op.axis !== null && op.axis !== i && b.kind !== "lamp" && (b.kind !== "object" || ownShape(b))) continue;
          if (b.kind === "lamp") b.size[i] = Math.max(1, Math.min(200, b.size[i] * f));     // its reach
          else b.size[i] = Math.max(b.kind === "object" ? 0.002 : 0.2, b.size[i] * f);
        }
        if (op.axis === null) for (let i = 0; i < 3; i++) b.position[i] = op.pivot[i] + (b.position[i] - op.pivot[i]) * f;
      }
    }
    dirty = true; showBox(); redraw();
  }
  function readout() {
    const names = {move: "Move", rotate: "Turn", scale: "Scale"};
    const text = names[op.kind] + (op.axis === null ? "" : " along " + "XYZ"[op.axis]) +
      (op.typed ? ": " + op.typed : "") + (op.modal ? "   click or Enter keeps, Esc cancels" : "");
    ctx.font = "13px system-ui"; ctx.lineWidth = 3; ctx.strokeStyle = "#000"; ctx.fillStyle = "#ffe040";
    ctx.strokeText(text, 10, over.height - 44); ctx.fillText(text, 10, over.height - 44);
  }
  // keys while a G, R or S change follows the pointer
  function opKey(e) {
    const key = e.key.toLowerCase();
    if (key === "escape") return end(false);
    if (key === "enter") return end(true);
    if ("xyz".includes(key) && key.length === 1) {
      const axis = "xyz".indexOf(key);
      op.axis = op.axis === axis ? null : axis;
    } else if (/^[0-9.\-]$/.test(key)) op.typed += key;
    else if (key === "backspace") op.typed = op.typed.slice(0, -1);
    else return;
    apply();
  }

  // ---- picking and editing -------------------------------------------------
  function pickAt(x, y) {
    let best = null, dist = tool === "line" ? 18 : 14;        // the line's points are drawn large
    for (const b of track.boxes) {
      if (b.kind === "object" || b.kind === "arch" || !shown.has(b.kind)) continue;
      const s = project(b.position);
      if (s && Math.hypot(s[0] - x, s[1] - y) < dist) { best = b; dist = Math.hypot(s[0] - x, s[1] - y) }
    }
    if (best || !shown.has("object")) return best;
    const r = ray(x, y);
    let nearest = Infinity, close = null, smallest = Infinity;
    for (const b of track.boxes) {
      if (b.kind !== "object") continue;
      const m = mesh(b.name.slice(0, -4)), from = sub(r.o, b.position);
      let enter = 0, leave = Infinity;
      const start = [0, 0, 0], way = [0, 0, 0];       // the ray as the model sees it
      for (let axis = 0; axis < 3; axis++) {
        const row = [b.rotation[axis * 3], b.rotation[axis * 3 + 1], b.rotation[axis * 3 + 2]];
        const o = dot(from, row) / drawnSize(b)[axis], d = dot(r.d, row) / drawnSize(b)[axis];
        start[axis] = o; way[axis] = d;
        const pad = Math.max(0, 0.6 - (m.high[axis] - m.low[axis])) / 2;
        let t0 = (m.low[axis] - pad - o) / d, t1 = (m.high[axis] + pad - o) / d;
        if (t0 > t1) [t0, t1] = [t1, t0];
        enter = Math.max(enter, t0); leave = Math.min(leave, t1);
      }
      if (enter > leave) continue;
      // a near miss counts if no shape is hit: the smallest box wins
      const bulk = [0, 1, 2].reduce((v, i) => v * Math.max(0.3, (m.high[i] - m.low[i]) * drawnSize(b)[i]), 1);
      if (bulk < smallest) { smallest = bulk; close = b }
      if (enter >= nearest) continue;
      // inside its box: now the shape itself, so gaps can be clicked through
      const hit = m.corners && m.corners.length ? shapeHit(m.corners, start, way) : enter;
      if (hit < nearest) { nearest = hit; best = b }
    }
    return best || close;
  }

  // how far along the ray the first triangle is
  function shapeHit(v, o, d) {
    let best = Infinity;
    for (let n = 0; n + 8 < v.length; n += 9) {
      const e1 = [v[n + 3] - v[n], v[n + 4] - v[n + 1], v[n + 5] - v[n + 2]];
      const e2 = [v[n + 6] - v[n], v[n + 7] - v[n + 1], v[n + 8] - v[n + 2]];
      const p = cross(d, e2), det = dot(e1, p);
      if (Math.abs(det) < 1e-12) continue;
      const s = [o[0] - v[n], o[1] - v[n + 1], o[2] - v[n + 2]], u = dot(s, p) / det;
      if (u < 0 || u > 1) continue;
      const q = cross(s, e1), w = dot(d, q) / det;
      if (w < 0 || u + w > 1) continue;
      const t = dot(e2, q) / det;
      if (t > 0 && t < best) best = t;
    }
    return best;
  }

  function stroke(dt) {
    const t = track.terrain, at = groundHit(...mouse);
    if (!at) return;
    // what stands near the brush goes up and down with the ground
    const reach = brush.radius + 2 * (t.tiled ? t.spacing : t.size / CELLS);
    if (t.tiled) {
      const done = carryWith(at[0], at[2], reach, () => Tiled.brush(at[0], at[2], {tool, mode: brush.mode,
        radius: brush.radius, strength: brush.strength, kind: brush.texture}, dt, held.level));
      if (done) dirty = true;
      redraw(); return;
    }
    const step = t.size / CELLS, row = CELLS + 1, R = brush.radius;
    const from = v => Math.max(0, Math.floor((v - R) / step)), to = (v, top) => Math.min(top, Math.ceil((v + R) / step));
    if (tool === "paint") {
      for (let k = from(at[2] - t.z); k <= to(at[2] - t.z, CELLS - 1); k++)
        for (let i = from(at[0] - t.x); i <= to(at[0] - t.x, CELLS - 1); i++)
          if (Math.hypot(t.x + (i + 0.5) * step - at[0], t.z + (k + 0.5) * step - at[2]) <= Math.max(R, step * 0.6))
            t.paint[k * CELLS + i] = brush.texture;
    } else carryWith(at[0], at[2], reach, () => {
      const old = brush.mode === "smooth" ? t.heights.slice() : t.heights;
      for (let k = from(at[2] - t.z); k <= to(at[2] - t.z, CELLS); k++)
        for (let i = from(at[0] - t.x); i <= to(at[0] - t.x, CELLS); i++) {
          const d = Math.hypot(t.x + i * step - at[0], t.z + k * step - at[2]) / R;
          if (d >= 1) continue;
          const n = k * row + i, w = (1 - d * d) ** 2;
          if (brush.mode === "raise") t.heights[n] += brush.strength * 1.5 * w * dt;
          else if (brush.mode === "lower") t.heights[n] -= brush.strength * 1.5 * w * dt;
          else if (brush.mode === "flatten") {
            // full strength out to 0.7 of the brush, and the last centimetre in one
            // go, so the ground ends exactly on the level
            const diff = held.level - t.heights[n];
            if (Math.abs(diff) < 0.01) t.heights[n] = held.level;
            else t.heights[n] += diff * Math.min(1, (d < 0.7 ? 1 : w / 0.2601) * dt * brush.strength);
          }
          else if (brush.mode === "cliff") t.heights[n] = held.level + brush.strength;
          else {
            const around = (old[k * row + Math.max(0, i - 1)] + old[k * row + Math.min(CELLS, i + 1)] +
              old[Math.max(0, k - 1) * row + i] + old[Math.min(CELLS, k + 1) * row + i]) / 4;
            t.heights[n] += (around - t.heights[n]) * Math.min(1, w * dt * brush.strength * 1.25);
          }
        }
    });
    groundStale = true; track.terrainChanged = true; dirty = true; redraw();
  }

  function pointerDown(e) {
    mouse = [e.offsetX, e.offsetY];
    if (op && op.modal) { end(e.button === 0); held = null; return }
    over.setPointerCapture(e.pointerId);
    if (document.activeElement) document.activeElement.blur();
    if (e.button === 2) { held = {orbit: true, x: e.clientX, y: e.clientY}; return }
    if (e.button === 1) { held = {pan: true, x: e.clientX, y: e.clientY}; e.preventDefault(); return }
    if (tool === "road") { pressTrail(e.shiftKey); redraw(); return }
    if (tool === "scatter") {
      const at = groundHit(...mouse);
      if (!at) return;
      remember();
      held = {scatter: true, erase: e.shiftKey || scatter.erase, last: at};
      scatterAt(at, held.erase); showBox(); redraw(); return;
    }
    if ((tool === "sculpt" || tool === "paint") && track.terrain) {
      const at = groundHit(...mouse);
      if (!at) return;
      if (tool === "sculpt" && brush.mode === "slope") { slopeClick(at); redraw(); return }
      if (tool === "sculpt" && brush.mode === "jump") { held = {jump: at}; redraw(); return }
      remember();
      if (track.terrain.tiled) { past[past.length - 1].tiles = new Map(); Tiled.record(past[past.length - 1].tiles) }
      held = {stroke: true, level: at[1], time: performance.now()};
      stroke(0.05); return;
    }
    if (tool === "place" && placing) {
      const at = groundHit(...mouse);
      if (at) placeObject(placing, at, e.shiftKey);
      redraw(); return;
    }
    if (tool === "route") {
      const at = groundHit(...mouse);
      if (at) addCheckpoint(at);
      return;
    }
    const room = roomHandles().find(h => Math.hypot(h.s[0] - mouse[0], h.s[1] - mouse[1]) < 11);
    if (room) { remember(); held = {room: picked, side: room.side}; return }
    // drawing the driving line: a press on its own points or handles edits them,
    // a press anywhere else adds a point there
    if (tool === "line" && !e.shiftKey && handleAt(...mouse) === null) {
      const on = pickAt(...mouse);
      if (!on || on.kind !== "AI line") {
        const at = groundHit(...mouse);
        if (at) addLinePoint(at);
        return;
      }
      if (joinFork(on)) return;
    }
    const axis = handleAt(...mouse);
    if (axis !== null && begin(gizmo, axis, mouse, false)) { held = {op: true}; return }
    const node = tool === "select" && shown.has("trail") && trailNodeAt();
    if (node) { pressNode(node, e.shiftKey); redraw(); return }
    const b = pickAt(...mouse);
    // with Shift, a click and a dragged box are told apart on release
    if (e.shiftKey) held = {band: [[...mouse], [...mouse]], on: b};
    else if (b) {
      const chosen = selection();
      choose(chosen.includes(b) ? [b, ...chosen.filter(c => c !== b)] : [b]);
      held = {box: b, from: [...mouse]}; showTab("tool");
      showBox();
    } else held = {pan: true, x: e.clientX, y: e.clientY, deselect: true};
    redraw();
  }
  function pointerMove(e) {
    mouse = [e.offsetX, e.offsetY];
    if (op) {
      if (held && held.box) held = {op: true};
      op.at = [...mouse]; op.snap = snapping || e.ctrlKey; apply(); return;
    }
    if (!held) {
      if (tool === "select") {
        const node = shown.has("trail") && trailNodeAt(), h = node ? null : pickAt(...mouse);
        over.style.cursor = h || node ? "pointer" : "default";
        if (h !== hover) { hover = h; redraw() }
      } else redraw();
      return;
    }
    const dx = e.clientX - (held.x || 0), dy = e.clientY - (held.y || 0);
    if (held.orbit) {
      cam.yaw += dx * 0.006; cam.pitch = Math.max(-0.2, Math.min(1.55, cam.pitch + dy * 0.006));
      held.x = e.clientX; held.y = e.clientY;
    } else if (held.pan) {
      if (Math.abs(dx) + Math.abs(dy) > 2) held.deselect = false;
      const k = cam.dist * 0.0017, a = axes(), flat = [Math.sin(cam.yaw), 0, Math.cos(cam.yaw)];
      cam.x += -a.r[0] * dx * k + flat[0] * dy * k; cam.z += -a.r[2] * dx * k + flat[2] * dy * k;
      held.x = e.clientX; held.y = e.clientY;
    } else if (held.trail) dragTrail();
    else if (held.room) {
      const at = groundHit(...mouse);
      if (at) setRoom(held.room, held.side, at[0], at[2], e.shiftKey);
    }
    else if (held.jump) redraw();
    else if (held.scatter) {                       // a dab every third of the brush
      const at = groundHit(...mouse);
      if (at && Math.hypot(at[0] - held.last[0], at[2] - held.last[2]) > brush.radius / 3) { held.last = at; scatterAt(at, held.erase) }
    }
    else if (held.band) held.band[1] = [...mouse];
    else if (held.box) {                        // dragging a thing over the ground
      if (Math.hypot(mouse[0] - held.from[0], mouse[1] - held.from[1]) < 4) return;
      begin("move", null, held.from, false); held = {op: true};
      op.at = [...mouse]; op.snap = snapping || e.ctrlKey; apply();
    }
    redraw();
  }
  function pointerUp() {
    if (op && !op.modal) end(true);
    if (held && held.trail && held.moved) courseChanged();
    if (held && held.one && !held.moved) pickTrail(held.on.road, held.on.point);       // only a click: this one alone
    if (held && held.jump) stampJump(held.jump, jumpWay(held.jump)).catch(err => say("The jump was not made: " + err.message));
    if (held && held.band && Math.hypot(held.band[1][0] - held.band[0][0], held.band[1][1] - held.band[0][1]) < 4) {
      const b = held.on, chosen = selection();         // add it, or take it away
      if (b) { choose(chosen.includes(b) ? chosen.filter(c => c !== b) : [b, ...chosen]); showBox() }
    } else if (held && held.band) {
      const [a, b] = held.band, inside = (v, i) => v >= Math.min(a[i], b[i]) && v <= Math.max(a[i], b[i]);
      const found = track.boxes.filter(box => {
        if (!shown.has(box.kind) || box.kind === "arch" || (tool === "line" && box.kind !== "AI line")) return false;
        const s = project(box.position);
        return s && inside(s[0], 0) && inside(s[1], 1);
      });
      choose([...new Set([...selection(), ...found])]); showBox();
    }
    if (held && held.deselect) { choose([]); if (tool === "select") trailPick = null; showBox() }
    held = null; redraw();
  }

  function tick(now) {
    requestAnimationFrame(tick);         // first: whatever goes wrong below, there is a next picture
    piece("the view", () => step(now));
  }
  function step(now) {
    if (visible()) {
      const speed = cam.dist * 0.012, flat = [Math.sin(cam.yaw), Math.cos(cam.yaw)];
      const move = (x, z) => { cam.x += x * speed; cam.z += z * speed; redraw() };
      // letters fly the view only with the right button held, as they also edit
      const fly = held && held.orbit;
      if (keys.has("arrowup") || (fly && keys.has("w"))) move(flat[0], flat[1]);
      if (keys.has("arrowdown") || (fly && keys.has("s"))) move(-flat[0], -flat[1]);
      if (keys.has("arrowright") || (fly && keys.has("d"))) move(flat[1], -flat[0]);
      if (keys.has("arrowleft") || (fly && keys.has("a"))) move(-flat[1], flat[0]);
      if (fly && keys.has("e")) { cam.y += speed; redraw() }
      if (fly && keys.has("q")) { cam.y -= speed; redraw() }
      if (held && held.stroke) { stroke(Math.min(0.1, (now - held.time) / 1000)); held.time = now }
      if (dirtyFrame && track) { dirtyFrame = false; render() }
    } else if (dirtyFrame && track) { dirtyFrame = false; drawMap() }   // a picture or model has arrived
  }
  const visible = () => cv && cv.style.display !== "none";

  // ---- what is made on the card ---------------------------------------------
  function join(vs, fs) {
    const p = gl.createProgram();
    gl.attachShader(p, shader(gl.VERTEX_SHADER, vs)); gl.attachShader(p, shader(gl.FRAGMENT_SHADER, fs)); gl.linkProgram(p);
    if (!gl.getProgramParameter(p, gl.LINK_STATUS)) throw new Error(gl.getProgramInfoLog(p) || "a program was refused");
    return p;
  }
  function makePrograms() {
    program = join(VS, simple ? SIMPLE_FS : FS);
    if (!simple) {
      shadeProgram = join(SHADE_VS, SHADE_FS);
      shadeLoc = {view: gl.getUniformLocation(shadeProgram, "view"), model: gl.getUniformLocation(shadeProgram, "model")};
    }
    loc = {};
    for (const n of ["view", "model", "tint", "flatness", "ceiling", "eye", "haze", "fog", "light", "ambient", "sun", "shade", "toShade", "shaded", "lampAt", "lampColour", "lamps"]) loc[n] = gl.getUniformLocation(program, n);
    gl.useProgram(program); gl.uniform1i(loc.shade, 1);      // apart from the pictures, also while there are no shadows
  }
  function makeAll() {
    try { makePrograms() } catch (err) {
      if (simple || gl.isContextLost()) throw err;
      console.error("3D view:", err.message, "- without shadows and lamps from here on");
      simple = true; makePrograms();
    }
    const corner = i => [i & 1 ? 0.5 : -0.5, i & 2 ? 0.5 : -0.5, i & 4 ? 0.5 : -0.5];
    const edges = [];
    for (let i = 0; i < 8; i++) for (const bit of [1, 2, 4]) if (!(i & bit)) edges.push(...corner(i), 0, 0, ...corner(i | bit), 0, 0);
    unit = buffer(edges, gl.LINES);
  }
  function forget() {                    // nothing of the card before is good on this one
    world = []; ground = []; skyParts = []; skyFile = null; sheet = spare = ring = null;
    meshes.clear(); textures.clear(); strips.clear(); detailed = new Map(); blocks = new Map();
    shadeMap = shadeFrame = null; shadeKeys = []; groundStale = true;
  }

  return {
    heading: () => [Math.sin(cam.yaw), Math.cos(cam.yaw)],
    // where the view's camera is, and the point it looks at (for placing the flyover camera)
    viewPoint() { return {eye: axes().eye, target: [cam.x, cam.y, cam.z]} },
    redraw,
    overhead,
    visible,
    broken: () => lost,
    why: tellWhy,
    selection,
    choose,
    opKey,
    modal: () => !!(op && op.modal),
    flying: () => !!(held && held.orbit),
    // G, R and S: the change follows the pointer until a click
    start(kind) { gizmo = kind; return begin(kind, null, mouse, true) },
    setGizmo(kind) { gizmo = kind; redraw() },
    // look at the selection
    frame() {
      const chosen = selection();
      if (!chosen.length) return;
      const centre = middle(chosen);
      const reach = Math.max(...chosen.map(b => Math.hypot(...sub(b.position, centre))));
      this.focus(centre, Math.max(18, reach * 2.5));
    },
    // the middle square of the view without the editing marks, for track art
    capture() {
      if (lost || !gl) throw new Error("the 3D view does not work in this browser just now");
      const hidden = cv.style.display;
      cv.style.display = "block";
      plain = true; render(); plain = false;
      const side = Math.min(cv.width, cv.height), c = document.createElement("canvas");
      c.width = c.height = 256;
      c.getContext("2d").drawImage(cv, (cv.width - side) / 2, (cv.height - side) / 2, side, side, 0, 0, 256, 256);
      cv.style.display = hidden;
      redraw();
      return c;
    },
    groundChanged() { groundStale = true; redraw() },
    terrainHeight,
    spot: project,                      // where a place is in the view, in pixels
    // a model's triangles (x, y, z a corner), once they have arrived
    async corners(name) {
      const m = mesh(name);
      for (let i = 0; i < 100 && !m.corners; i++) await new Promise(done => setTimeout(done, 50));
      if (!m.corners) return [];
      return solidCorners(m);
    },
    // the middle of what is in view, for putting new things
    centre() { return groundHit(cv.clientWidth / 2, cv.clientHeight / 2) || [cam.x, cam.y, cam.z] },
    focus(position, distance) {
      cam.x = position[0]; cam.y = position[1]; cam.z = position[2];
      if (distance) cam.dist = distance;
      redraw();
    },
    init(canvas, overlay) {
      cv = canvas; over = overlay; ctx = over.getContext("2d");
      gl = cv.getContext("webgl2", {antialias: true});
      if (!gl) { giveUp("it offers no WebGL 2"); }
      else {
        try { makeAll() } catch (err) { giveUp(err.message) }
        // The card was taken away (a driver restart, sleep, too much in use): what was made on it is gone, and is made again.
        cv.addEventListener("webglcontextlost", e => {
          e.preventDefault(); lost = true;
          viewNote("The graphics card was taken from the 3D view. Waiting for it to come back...");
          setTimeout(() => { if (lost && gl.isContextLost()) giveUp("the graphics card did not come back") }, 4000);
        });
        cv.addEventListener("webglcontextrestored", () => {
          try { forget(); makeAll() } catch (err) { return giveUp(err.message) }
          lost = false; drawn = 0; viewNote(""); setView(false);
          if (track) piece("the scenery", () => this.load(true).catch(err => viewNote(`The scenery did not load: ${err.message}`)));
        });
      }
      over.onpointerdown = pointerDown; over.onpointermove = pointerMove; over.onpointerup = pointerUp;
      over.oncontextmenu = e => e.preventDefault();
      let altWheel = false;
      over.onwheel = e => {
        e.preventDefault();               // or Ctrl+wheel zooms the whole page
        if (e.ctrlKey || e.altKey) {
          altWheel = altWheel || e.altKey;
          const turn = e.deltaY || e.deltaX;
          if (turn && nudgeBrush(e.altKey ? "strength" : "radius", turn < 0 ? 1 : -1)) { redraw(); return }
          if (e.altKey) return;
        }
        cam.dist = Math.max(4, Math.min(large() ? 14000 : 2500, cam.dist * Math.exp(e.deltaY * 0.0012))); redraw();
      };
      addEventListener("keydown", e => { if (!e.ctrlKey && !(e.altKey && e.key.startsWith("Arrow")) && !/INPUT|SELECT|TEXTAREA/.test(document.activeElement.tagName)) keys.add(e.key.toLowerCase()) });
      addEventListener("keyup", e => {
        keys.delete(e.key.toLowerCase());
        // letting go of Alt after using it must not open the browser's menu
        if (e.key === "Alt" && altWheel) { e.preventDefault(); altWheel = false }
      });
      addEventListener("blur", () => keys.clear());
      addEventListener("resize", redraw);
      Tiled.onArrived(redraw);
      requestAnimationFrame(tick);
    },
    // a track has been opened: fetch its scenery and look at the start
    setAtmosphere(on) { atmoOn = on; redraw() },
    setLit(on) { litOn = on; redraw() },
    setTerrainLight(scene, sky) { terrainLight = scene; skyLight = sky || [1, 1, 1]; redraw() },
    async load(keepCamera) {
      const mine = ++generation;
      troubles.clear();
      if (gl && !lost) {
        drop(world); for (const m of meshes.values()) { drop(m.parts); if (m.caster) drop([m.caster]) }
        dropTiles();
      }
      world = []; skyFile = null; meshes.clear(); groundStale = true; redraw();
      if (!gl || lost) return;
      if (!keepCamera) {
        const start = track.boxes.find(b => b.kind === "grid") || track.boxes[0];
        if (start) {
          this.focus(start.position, 45);
          cam.yaw = Math.atan2(start.rotation[6], start.rotation[8]); cam.pitch = 0.45;
        }
      }
      const r = await fetch("/api/world/" + encodeURIComponent(track.name));
      if (!r.ok || mine !== generation) return;
      const j = await r.json();
      if (mine !== generation) return;
      for (const [name, data] of Object.entries(j.groups))
        if (data.length) world.push({...buffer(data), image: name ? texture(textureUrl(name)) : null});
      redraw();
    },
  };
})();
