// The Studio's view when something goes wrong: it was once left blank, without a word. The real page in a browser, with a
// made-up map (no game files) and one thing broken at a time: each must still show the map, and say what is the matter.
// Run: node tools/test_view_failures.js (needs Playwright with Chromium; without it the test is skipped)
const fs = require("fs"), path = require("path"), assert = require("assert");
let chromium;
try { ({chromium} = require("playwright")) } catch { console.log("skipped: no Playwright"); process.exit(0) }

const CELLS = 128, SIZE = 256, ROW = CELLS + 1, STEP = SIZE / CELLS;
const ground = (x, z) => 40 * Math.exp(-((x + 40) ** 2 + (z - 40) ** 2) / 300) + 3 * Math.sin(x / 30);   // a steep hill, and a gentle roll
const heights = [];
for (let k = 0; k < ROW; k++) for (let i = 0; i < ROW; i++) heights.push(ground(i * STEP - SIZE / 2, k * STEP - SIZE / 2));
const box = (name, at, x, z, more = {}) => ({name, at, kind: "grid", position: [x, ground(x, z), z], size: [1, 1, 1], rotation: [1, 0, 0, 0, 1, 0, 0, 0, 1], ...more});
const turn = a => [Math.cos(a), 0, -Math.sin(a), 0, 1, 0, Math.sin(a), 0, Math.cos(a)];
const track = {
  boxes: [box("Start1", 1, 100, 100), box("tower.mod", 2, 30, 20, {kind: "object", rotation: turn(0.5)}), box("bigtree.mod", 3, 60, -40, {kind: "object"}),
          box("mod_tr_x.mod", 4, -80, -80, {kind: "object"})],
  settings: {}, colours: {}, intro: [], introOriginal: [], custom: {name: "Test", mode: "race", base: "Dunes1"}, base: "Dunes1", env: "Dunes",
  line: [], passable: [], solid: [], triangles: [], shades: [], lights: [],
  terrain: {x: -SIZE / 2, z: -SIZE / 2, size: SIZE, heights, paint: Array(CELLS * CELLS).fill(0), textures: [{colour: "#a0a0a0"}], blocky: false},
};
const tower = [];                         // 6 by 4 m and 30 high
const corner = i => [i & 1 ? 3 : -3, i & 2 ? 30 : 0, i & 4 ? 2 : -2];
for (const [a, b, c, d] of [[0, 1, 3, 2], [4, 6, 7, 5], [0, 4, 5, 1], [2, 3, 7, 6], [0, 2, 6, 4], [1, 5, 7, 3]])
  for (const i of [a, b, c, a, c, d]) tower.push(...corner(i), 0, 0);
const answers = {
  "/api/tracks": {original: ["Dunes1"], custom: [{key: "@test", name: "Test", mode: "race", base: "Dunes1"}], modes: {race: ["Dunes1"], freestyle: ["Stadium1"], challenge: ["Stadium2"]}}, "/api/choices": {pick: {}, hint: {}}, "/api/world/": {groups: {}}, "/api/prefabs": {prefabs: []}, "/api/models": {models: [], shapes: {}, textures: []}, "/api/sky/": {groups: {}},
  "/api/mesh/tower": {low: [-3, 0, -2], high: [3, 30, 2], groups: {"": tower}},
  "/api/mesh/bigtree": {low: [-6, 0, -6], high: [6, 14, 6], groups: {}},           // one that cannot be read
  "/api/mesh/mod_tr_x": {low: [-3, 0, -2], high: [3, 30, 2], groups: {"": tower}},
  "/api/track/": track,
};

// what is broken, in the page before it starts (`page`), in what the server answers (`answer`) or later (`later`), and what is to be seen
const cases = {
  "nothing": {flat: false, note: /^$/},
  "no WebGL 2": {flat: true, note: /does not work in this browser.*no WebGL 2/, page: () => {
    const was = HTMLCanvasElement.prototype.getContext;
    HTMLCanvasElement.prototype.getContext = function (kind, ...rest) { return kind === "webgl2" ? null : was.call(this, kind, ...rest) } }},
  "the shadows' program refused": {flat: false, note: /^$/, page: () => {
    const p = WebGL2RenderingContext.prototype, was = p.getShaderParameter;
    p.getShaderParameter = function (s, what) { return this.getShaderSource(s).includes("sampler2DArrayShadow") ? false : was.call(this, s, what) } }},
  "every program refused": {flat: true, note: /does not work in this browser/, page: () => {
    WebGL2RenderingContext.prototype.getProgramParameter = () => false }},
  "draws refused": {flat: false, note: /^$/, page: () => {       // until the simpler program is in use
    const p = WebGL2RenderingContext.prototype, link = p.linkProgram, error = p.getError; let programs = 0;
    p.linkProgram = function (x) { programs++; return link.call(this, x) };
    p.getError = function () { return programs < 4 ? 1282 : error.call(this) } }},
  "empty pictures": {flat: true, note: /come out empty/, page: () => { WebGL2RenderingContext.prototype.readPixels = () => {} }},
  "a model that fails": {flat: false, note: /object tower/, answer: {"/api/track/": {...track, boxes: track.boxes.map(b => b.name === "tower.mod" ? {...b, rotation: null} : b)}}},
  "no list of objects": {flat: false, note: /list of objects did not load/, answer: {"/api/models": null}},
  "a map that does not open": {empty: true, note: /Could not open @test.*Choose another map/, answer: {"/api/track/": null}},
  "the card taken away": {flat: false, note: /^$/, later: async page => {
    await page.evaluate(() => { window.lose = document.querySelector("#view").getContext("webgl2").getExtension("WEBGL_lose_context"); lose.loseContext() });
    await page.waitForTimeout(150);
    assert.match(await page.textContent("#viewnote span"), /Waiting for it to come back/);
    await page.evaluate(() => lose.restoreContext());
  }},
  "the card gone for good": {flat: true, note: /did not come back/, later: async page => {
    await page.evaluate(() => document.querySelector("#view").getContext("webgl2").getExtension("WEBGL_lose_context").loseContext());
    await page.waitForTimeout(4300);
  }},
};

// how much of the picture on screen is the made-up map's grey ground, and not one flat colour
const grey = page => page.evaluate(async () => {
  const flat = document.querySelector("#map").style.display !== "none", from = document.querySelector(flat ? "#map" : "#view");
  if (flat) redraw(); else { View3D.redraw(); await new Promise(done => requestAnimationFrame(() => requestAnimationFrame(done))) }
  const shot = flat ? from : View3D.capture(), d = shot.getContext("2d").getImageData(0, 0, shot.width, shot.height).data, tones = new Set();
  let ground = 0;
  for (let i = 0; i < d.length; i += 4) { tones.add(d[i] << 16 | d[i + 1] << 8 | d[i + 2]); ground += Math.abs(d[i] - d[i + 1]) < 40 && d[i] > 50 }
  return {flat, part: ground / (d.length / 4), tones: tones.size};
});

async function one(browser, name, c) {
  const page = await browser.newPage({viewport: {width: 1200, height: 800}}), wrong = [];
  page.on("pageerror", e => wrong.push(e.message));
  if (c.page) await page.addInitScript(c.page);
  await page.route("**/*", route => {
    const at = new URL(route.request().url()).pathname, all = {...answers, ...c.answer};
    const file = at === "/" ? "track_editor.html" : /^\/\w+\.js$/.test(at) ? at.slice(1) : null;
    if (file) return route.fulfill({contentType: file.endsWith("js") ? "text/javascript" : "text/html; charset=utf-8", body: fs.readFileSync(path.join(__dirname, file))});
    const key = Object.keys(all).find(k => at.startsWith(k));
    return route.fulfill(key && all[key] ? {json: all[key]} : {status: 500, json: {error: "broken on purpose"}});
  });
  await page.goto("http://studio.test/");
  await page.waitForTimeout(1200);
  if (c.later) { await c.later(page); await page.waitForTimeout(700) }
  assert.match(await page.textContent("#viewnote span"), c.note, name);
  assert.equal(await page.isVisible("#viewnote"), !c.note.test(""), name);
  if (!c.empty) {
    const seen = await grey(page);
    assert.equal(seen.flat, c.flat, name + ": which view");
    assert(seen.part > 0.1 && seen.tones > 4, `${name}: the map is not in the view (${JSON.stringify(seen)})`);
    await page.click("#to2d"); await page.waitForTimeout(100);         // and both buttons still do what they say
    assert.equal((await grey(page)).flat, true, name);
    await page.click("#to3d"); await page.waitForTimeout(100);
    assert.equal((await grey(page)).flat, c.flat, name + ": back to 3D");
  }
  assert.deepEqual(wrong, [], name);
  await page.close();
}

(async () => {
  const browser = await chromium.launch({args: ["--use-gl=angle", "--use-angle=swiftshader", "--enable-unsafe-swiftshader"]});
  const only = process.argv[2], todo = Object.entries(cases).filter(([name]) => !only || name === only);
  const failed = [];
  await Promise.all([0, 1, 2].map(async () => {
    while (todo.length) { const [name, c] = todo.shift(); await one(browser, name, c).catch(err => failed.push(`${name}: ${err.message}`)) }
  }));
  await browser.close();
  if (failed.length) { console.log(failed.join("\n\n")); process.exit(1) }
  console.log("ok");
})();
