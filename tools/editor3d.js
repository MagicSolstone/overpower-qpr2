// The track editor's 3D view: the track's scenery, placed objects and boxes,
// moving things with the mouse, and sculpting and painting ground of your own.
// Uses the editor page's state (track, picked, library, tool, brush).
"use strict";

const View3D = (() => {
  const CELLS = 128, TILE_METRES = 8;
  const cam = {x: 0, y: 0, z: 0, yaw: 0, pitch: 0.55, dist: 90};
  let cv, over, gl, ctx, program, loc, unit, world = [], ground = [], meshes = new Map(), textures = new Map();
  let held = null, mouse = [0, 0], keys = new Set(), dirtyFrame = true, groundStale = true, generation = 0;
  let plain = false;            // drawing a picture: only the track itself

  // ---- GL ---------------------------------------------------------------
  const VS = `#version 300 es
  layout(location=0) in vec3 pos; layout(location=1) in vec2 uv;
  uniform mat4 view, model; out vec2 t; out vec3 w;
  void main(){ vec4 p=model*vec4(pos,1.); w=p.xyz; t=uv; gl_Position=view*p; }`;
  const FS = `#version 300 es
  precision highp float; in vec2 t; in vec3 w; out vec4 colour;
  uniform sampler2D image; uniform vec4 tint; uniform float flatness; uniform vec3 eye, haze;
  void main(){
    vec4 c = flatness>0.5 ? tint : texture(image,t)*tint;
    if(c.a<0.35) discard;
    if(flatness<0.5){
      vec3 n=normalize(cross(dFdx(w),dFdy(w)));
      c.rgb*=0.62+0.5*abs(dot(n,normalize(vec3(0.35,0.85,0.4))));
    }
    float far=clamp((length(w-eye)-250.)/1400.,0.,0.75);
    colour=vec4(mix(c.rgb,haze,far),1.);
  }`;

  function shader(kind, source) {
    const s = gl.createShader(kind); gl.shaderSource(s, source); gl.compileShader(s);
    if (!gl.getShaderParameter(s, gl.COMPILE_STATUS)) throw new Error(gl.getShaderInfoLog(s));
    return s;
  }

  function buffer(data, mode) {        // data: x,y,z,u,v per vertex
    const vao = gl.createVertexArray(), vbo = gl.createBuffer();
    gl.bindVertexArray(vao); gl.bindBuffer(gl.ARRAY_BUFFER, vbo);
    gl.bufferData(gl.ARRAY_BUFFER, new Float32Array(data), gl.STATIC_DRAW);
    gl.enableVertexAttribArray(0); gl.vertexAttribPointer(0, 3, gl.FLOAT, false, 20, 0);
    gl.enableVertexAttribArray(1); gl.vertexAttribPointer(1, 2, gl.FLOAT, false, 20, 12);
    return {vao, vbo, count: data.length / 5, mode: mode === undefined ? gl.TRIANGLES : mode};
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
  function viewMatrix(a, aspect) {
    const near = 0.5, far = 6000, sx = 1 / (FOV * aspect), sy = 1 / FOV;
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
    const t = track.terrain, step = t.size / CELLS, row = CELLS + 1;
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
      for (let t = 1; t < 3000; t += Math.max(1, t * 0.01)) {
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
    if (!t) return;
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
        if (!j || mine !== generation) return;
        m.low = j.low; m.high = j.high;
        for (const [texName, data] of Object.entries(j.groups))
          if (data.length) m.parts.push({...buffer(data), image: texName ? texture(textureUrl(texName)) : null});
        if (!m.parts.length) m.parts.push({...buffer(boxData(j.low, j.high)), image: null});
        redraw();
      });
    }
    return m;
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
    if (!track || !cv.clientWidth) return;
    if (groundStale) buildGround();
    const w = cv.clientWidth, h = cv.clientHeight, ratio = window.devicePixelRatio || 1;
    if (cv.width !== Math.round(w * ratio) || cv.height !== Math.round(h * ratio)) {
      cv.width = Math.round(w * ratio); cv.height = Math.round(h * ratio);
    }
    over.width = w; over.height = h;
    const a = axes(), sky = [0.55, 0.68, 0.82];
    gl.viewport(0, 0, cv.width, cv.height);
    gl.clearColor(sky[0], sky[1], sky[2], 1);
    gl.clear(gl.COLOR_BUFFER_BIT | gl.DEPTH_BUFFER_BIT);
    gl.enable(gl.DEPTH_TEST);
    gl.useProgram(program);
    gl.uniformMatrix4fv(loc.view, false, viewMatrix(a, w / h));
    gl.uniform3fv(loc.eye, a.eye); gl.uniform3fv(loc.haze, sky);
    const identity = modelMatrix([0, 0, 0], UPRIGHT, ONE), white = [1, 1, 1, 1];
    // new ground replaces the original scenery, also before it is saved
    if (!track.terrain) for (const part of world) paint(part, identity, white);
    for (const part of ground) paint(part, identity, white);
    for (const b of track.boxes) {
      if (b.kind !== "object" || !shown.has("object")) continue;
      const m = mesh(b.name.slice(0, -4));
      const tint = b === picked && !plain ? [1.5, 1.35, 0.7, 1] : white;
      for (const part of m.parts) paint(part, modelMatrix(b.position, b.rotation, b.size), part.image ? tint : [0.7, 0.6, 0.45, 1]);
    }
    if (plain) return;
    if (tool === "place" && placing && held === null) {
      const at = groundHit(...mouse);
      if (at) for (const part of mesh(placing).parts) paint(part, modelMatrix(at, UPRIGHT, ONE), [0.7, 1.3, 0.8, 1]);
    }
    // boxes as outlines
    for (const b of track.boxes) {
      if (b.kind === "object" || b.kind === "arch" || !shown.has(b.kind)) continue;
      const colour = b === picked ? [1, 1, 1] : rgb(COLOURS[b.kind]);
      paint(unit, modelMatrix(b.position, b.rotation, b.size.map(v => Math.max(0.2, v))), [...colour, 1], true);
      const front = [0, 1, 2].map(i => b.position[i] + b.rotation[6 + i] * (b.size[2] / 2 + 2.5));
      paint(line(b.position, front), identity, [...colour, 1], true);
    }
    if (tool === "sculpt" || tool === "paint") drawBrush(identity);
    labels();
  }
  let spare = null;
  function line(p, q) {
    if (spare) drop([spare]);
    spare = buffer([...p, 0, 0, ...q, 0, 0], gl.LINES);
    return spare;
  }
  let ring = null;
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
    gl.disable(gl.DEPTH_TEST); paint(ring, identity, [1, 0.9, 0.2, 1], true); gl.enable(gl.DEPTH_TEST);
  }
  function labels() {
    ctx.clearRect(0, 0, over.width, over.height);
    ctx.font = "12px system-ui"; ctx.textAlign = "left";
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
  }
  function redraw() { dirtyFrame = true }

  // ---- picking and editing -------------------------------------------------
  function pickAt(x, y) {
    let best = null, dist = 14;
    for (const b of track.boxes) {
      if (b.kind === "object" || b.kind === "arch" || !shown.has(b.kind)) continue;
      const s = project(b.position);
      if (s && Math.hypot(s[0] - x, s[1] - y) < dist) { best = b; dist = Math.hypot(s[0] - x, s[1] - y) }
    }
    if (best || !shown.has("object")) return best;
    const r = ray(x, y);
    let nearest = Infinity;
    for (const b of track.boxes) {
      if (b.kind !== "object") continue;
      const m = mesh(b.name.slice(0, -4)), from = sub(r.o, b.position);
      let enter = 0, leave = Infinity;
      for (let axis = 0; axis < 3; axis++) {
        const row = [b.rotation[axis * 3], b.rotation[axis * 3 + 1], b.rotation[axis * 3 + 2]];
        const o = dot(from, row) / b.size[axis], d = dot(r.d, row) / b.size[axis];
        const pad = Math.max(0, 0.6 - (m.high[axis] - m.low[axis])) / 2;
        let t0 = (m.low[axis] - pad - o) / d, t1 = (m.high[axis] + pad - o) / d;
        if (t0 > t1) [t0, t1] = [t1, t0];
        enter = Math.max(enter, t0); leave = Math.min(leave, t1);
      }
      if (enter <= leave && enter < nearest) { nearest = enter; best = b }
    }
    return best;
  }

  function stroke(dt) {
    const t = track.terrain, at = groundHit(...mouse);
    if (!at) return;
    const step = t.size / CELLS, row = CELLS + 1, R = brush.radius;
    const from = v => Math.max(0, Math.floor((v - R) / step)), to = (v, top) => Math.min(top, Math.ceil((v + R) / step));
    if (tool === "paint") {
      for (let k = from(at[2] - t.z); k <= to(at[2] - t.z, CELLS - 1); k++)
        for (let i = from(at[0] - t.x); i <= to(at[0] - t.x, CELLS - 1); i++)
          if (Math.hypot(t.x + (i + 0.5) * step - at[0], t.z + (k + 0.5) * step - at[2]) <= Math.max(R, step * 0.6))
            t.paint[k * CELLS + i] = brush.texture;
    } else {
      const old = brush.mode === "smooth" ? t.heights.slice() : t.heights;
      for (let k = from(at[2] - t.z); k <= to(at[2] - t.z, CELLS); k++)
        for (let i = from(at[0] - t.x); i <= to(at[0] - t.x, CELLS); i++) {
          const d = Math.hypot(t.x + i * step - at[0], t.z + k * step - at[2]) / R;
          if (d >= 1) continue;
          const n = k * row + i, w = (1 - d * d) ** 2;
          if (brush.mode === "raise") t.heights[n] += brush.strength * 1.5 * w * dt;
          else if (brush.mode === "lower") t.heights[n] -= brush.strength * 1.5 * w * dt;
          else if (brush.mode === "flatten") t.heights[n] += (held.level - t.heights[n]) * Math.min(1, w * dt * 8);
          else if (brush.mode === "cliff") t.heights[n] = held.level + brush.strength;
          else {
            const around = (old[k * row + Math.max(0, i - 1)] + old[k * row + Math.min(CELLS, i + 1)] +
              old[Math.max(0, k - 1) * row + i] + old[Math.min(CELLS, k + 1) * row + i]) / 4;
            t.heights[n] += (around - t.heights[n]) * Math.min(1, w * dt * 10);
          }
        }
    }
    groundStale = true; track.terrainChanged = true; dirty = true; redraw();
  }

  function pointerDown(e) {
    mouse = [e.offsetX, e.offsetY];
    over.setPointerCapture(e.pointerId);
    if (e.button === 2) { held = {orbit: true, x: e.clientX, y: e.clientY}; return }
    if (e.button === 1) { held = {pan: true, x: e.clientX, y: e.clientY}; e.preventDefault(); return }
    if ((tool === "sculpt" || tool === "paint") && track.terrain) {
      const at = groundHit(...mouse);
      if (!at) return;
      remember(); held = {stroke: true, level: at[1], time: performance.now()};
      stroke(0.05); return;
    }
    if (tool === "place" && placing) {
      const at = groundHit(...mouse);
      if (at) placeObject(placing, at, e.shiftKey);
      redraw(); return;
    }
    const b = pickAt(...mouse);
    if (b) {
      picked = b; showBox();
      const at = groundHit(...mouse), under = heightAt(b.position[0], b.position[2], b.position[1]);
      held = {box: b, x: e.clientX, y: e.clientY, moved: false,
        offset: at ? [b.position[0] - at[0], b.position[2] - at[2]] : [0, 0],
        above: under === null ? null : b.position[1] - under, height: b.position[1]};
    } else held = {pan: true, x: e.clientX, y: e.clientY, deselect: true};
    redraw();
  }
  function pointerMove(e) {
    mouse = [e.offsetX, e.offsetY];
    if (!held) { if (tool !== "select") redraw(); return }
    const dx = e.clientX - (held.x || 0), dy = e.clientY - (held.y || 0);
    if (held.orbit) {
      cam.yaw += dx * 0.006; cam.pitch = Math.max(-0.2, Math.min(1.55, cam.pitch + dy * 0.006));
      held.x = e.clientX; held.y = e.clientY;
    } else if (held.pan) {
      if (Math.abs(dx) + Math.abs(dy) > 2) held.deselect = false;
      const k = cam.dist * 0.0017, a = axes(), flat = [Math.sin(cam.yaw), 0, Math.cos(cam.yaw)];
      cam.x += -a.r[0] * dx * k + flat[0] * dy * k; cam.z += -a.r[2] * dx * k + flat[2] * dy * k;
      held.x = e.clientX; held.y = e.clientY;
    } else if (held.box) {
      if (!held.moved && Math.abs(dx) + Math.abs(dy) < 4) return;
      if (!held.moved) remember();
      held.moved = true; dirty = true;
      const p = held.box.position;
      if (e.shiftKey) {                         // up and down
        p[1] = held.height - dy * cam.dist * 0.0015;
        const under = heightAt(p[0], p[2], p[1]);
        held.above = under === null ? null : p[1] - under;
      } else {
        const at = groundHit(...mouse);
        if (at) {
          p[0] = at[0] + held.offset[0]; p[2] = at[2] + held.offset[1];
          const under = heightAt(p[0], p[2], at[1]);
          if (under !== null && held.above !== null) p[1] = under + held.above;
          held.height = p[1]; held.y = e.clientY;
        }
      }
      showBox();
    }
    redraw();
  }
  function pointerUp() {
    if (held && held.deselect) { picked = null; showBox() }
    held = null; redraw();
  }

  function tick(now) {
    if (visible()) {
      const speed = cam.dist * 0.012, flat = [Math.sin(cam.yaw), Math.cos(cam.yaw)];
      const move = (x, z) => { cam.x += x * speed; cam.z += z * speed; redraw() };
      if (keys.has("w")) move(flat[0], flat[1]);
      if (keys.has("s")) move(-flat[0], -flat[1]);
      if (keys.has("d")) move(flat[1], -flat[0]);
      if (keys.has("a")) move(-flat[1], flat[0]);
      if (held && held.stroke) { stroke(Math.min(0.1, (now - held.time) / 1000)); held.time = now }
      if (dirtyFrame && track) { dirtyFrame = false; render() }
    }
    requestAnimationFrame(tick);
  }
  const visible = () => cv && cv.style.display !== "none";

  return {
    redraw,
    visible,
    // the middle square of the view without the editing marks, for track art
    capture() {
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
      if (!gl) return false;
      program = gl.createProgram();
      gl.attachShader(program, shader(gl.VERTEX_SHADER, VS));
      gl.attachShader(program, shader(gl.FRAGMENT_SHADER, FS));
      gl.linkProgram(program);
      loc = {};
      for (const n of ["view", "model", "tint", "flatness", "eye", "haze"]) loc[n] = gl.getUniformLocation(program, n);
      const corner = i => [i & 1 ? 0.5 : -0.5, i & 2 ? 0.5 : -0.5, i & 4 ? 0.5 : -0.5];
      const edges = [];
      for (let i = 0; i < 8; i++) for (const bit of [1, 2, 4]) if (!(i & bit)) edges.push(...corner(i), 0, 0, ...corner(i | bit), 0, 0);
      unit = buffer(edges, gl.LINES);
      over.onpointerdown = pointerDown; over.onpointermove = pointerMove; over.onpointerup = pointerUp;
      over.oncontextmenu = e => e.preventDefault();
      over.onwheel = e => {
        e.preventDefault();
        cam.dist = Math.max(4, Math.min(2500, cam.dist * Math.exp(e.deltaY * 0.0012))); redraw();
      };
      addEventListener("keydown", e => { if (!e.ctrlKey && !/INPUT|SELECT|TEXTAREA/.test(document.activeElement.tagName)) keys.add(e.key.toLowerCase()) });
      addEventListener("keyup", e => keys.delete(e.key.toLowerCase()));
      addEventListener("blur", () => keys.clear());
      addEventListener("resize", redraw);
      requestAnimationFrame(tick);
      return true;
    },
    // a track has been opened: fetch its scenery and look at the start
    async load(keepCamera) {
      const mine = ++generation;
      drop(world); world = [];
      for (const m of meshes.values()) drop(m.parts);
      meshes.clear(); groundStale = true; redraw();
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
