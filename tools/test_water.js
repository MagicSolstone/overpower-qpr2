// Water and boost pads in the Studio: placed, laid on the ground, edited, checked and saved. The real page in a browser
// with a made-up map (no game files). Run: node tools/test_water.js (needs Playwright with Chromium)
const fs = require("fs"), path = require("path"), assert = require("assert");
let chromium;
try { ({chromium} = require("playwright")) } catch { console.log("skipped: no Playwright"); process.exit(0) }

const CELLS = 128, SIZE = 256, ROW = CELLS + 1, STEP = SIZE / CELLS;
const ground = (x, z) => 0.3 * x - 0.1 * z + (Math.hypot(x, z - 60) < 25 ? -4 : 0);      // a slope with a pit in it
const heights = [];
for (let k = 0; k < ROW; k++) for (let i = 0; i < ROW; i++) heights.push(ground(i * STEP - SIZE / 2, k * STEP - SIZE / 2));
const box = (name, at, x, z, more = {}) => ({name, at, kind: "grid", position: [x, ground(x, z), z], size: [1, 1, 1], rotation: [1, 0, 0, 0, 1, 0, 0, 0, 1], ...more});
const track = {
  boxes: [box("Start1", 1, 100, 100)],
  settings: {}, colours: {}, intro: [], introOriginal: [], custom: {name: "Test", mode: "race", base: "Dunes1", water: {colour: "#806040", murk: 0.8}}, base: "Dunes1", env: "Dunes",
  line: [], passable: [], solid: [], triangles: [], shades: [], lights: [],
  terrain: {x: -SIZE / 2, z: -SIZE / 2, size: SIZE, heights, paint: Array(CELLS * CELLS).fill(0), textures: [{colour: "#a0a0a0"}], blocky: false},
};
const answers = {
  "/api/tracks": {original: [], custom: [], modes: {race: ["Dunes1"], freestyle: ["Stadium1"], challenge: ["Stadium2"]}}, "/api/choices": {pick: {}, hint: {}}, "/api/world/": {groups: {}}, "/api/prefabs": {prefabs: []}, "/api/models": {models: [], shapes: {}, textures: []}, "/api/sky/": {groups: {}},
  "/api/mesh/mod_": {low: [-2, -.25, -3], high: [2, .14, 3], groups: {"": [-2, .14, 3, 0, 0, 2, .14, 3, 1, 0, 2, .14, -3, 1, 1]}},
  "/api/keep/": {}, "/api/card": {}, "/api/shadows/": {}, "/api/versions/": {versions: []}, "/api/picture/": {},
  "/api/track/": track,
};
const saved = [];
(async () => {
  const browser = await chromium.launch({args: ["--use-gl=angle", "--use-angle=swiftshader", "--enable-unsafe-swiftshader"]});
  const page = await browser.newPage({viewport: {width: 1200, height: 800}}), wrong = [];
  page.on("pageerror", e => wrong.push(e.message));
  page.on("console", m => { if (/GL_INVALID|too many errors/i.test(m.text())) wrong.push(m.text()) });
  await page.route("**/*", route => {
    const at = new URL(route.request().url()).pathname;
    const file = at === "/" ? "track_editor.html" : /^\/\w+\.js$/.test(at) ? at.slice(1) : null;
    if (file) return route.fulfill({contentType: file.endsWith("js") ? "text/javascript" : "text/html; charset=utf-8",
      body: fs.readFileSync(path.join(__dirname, file))});
    const key = Object.keys(answers).find(k => at.startsWith(k));
    if (at === "/api/pads") {
      answers["/api/models"].models = ["Boost pad", "Strong boost pad"].map(label => ({name: "mod_" + label.replace(/ /g, "_"), label, groups: ["My shapes"], solid: false, triangles: 2}));
      return route.fulfill({json: {made: {}}});
    }
    if (at.startsWith("/api/track/") && route.request().method() === "POST") { saved.push(route.request().postDataJSON()); return route.fulfill({json: {saved: ["x"]}}) }
    if (!key) wrong.push("asked for "+at); return route.fulfill(key ? {json: answers[key]} : {status: 404, json: {error: "not in the test"}});
  });
  await page.goto("http://studio.test/");
  await page.waitForTimeout(500);
  await page.evaluate(() => openTrack("@test"));
  await page.waitForTimeout(700);
  const say = f => page.evaluate(f), near = (a, b, by, what) => assert(Math.abs(a - b) < by, `${what}: ${a}, not ${b}`);

  // water: chosen in the Add panel and placed by a click
  await say(() => { openAdd(true); $("#group").value = "Water and boost pads"; showPalette() });
  assert.deepStrictEqual(await say(() => [...document.querySelectorAll("#palette button")].map(b => b.textContent)), ["Water", "Boost pad", "Strong boost pad"]);
  await page.click("#palette button:nth-child(1)");
  assert.strictEqual(await say(() => placing), "water:");
  await say(() => { View3D.focus([0, -10, 60], 90); View3D.redraw() }); await page.waitForTimeout(200);
  const over = await page.locator("#over").boundingBox();
  await page.mouse.move(over.x + over.width / 2, over.y + over.height / 2); await page.waitForTimeout(100);
  await page.mouse.down(); await page.mouse.up();
  const pool = await say(() => ({...picked, top: waterTop(picked), under: heightAt(picked.position[0], picked.position[2], 0), tool}));
  assert.strictEqual(pool.kind, "water"); assert.strictEqual(pool.name, "WaterBox own 1"); assert.strictEqual(pool.tool, "select");
  near(pool.top, pool.under + 0.6, 1e-6, "just over the ground clicked");

  // its fields: the level, the size, the look of all the map's water
  const type = async (title, value) => { const i = page.locator(`#box input[title="${title}"]`); await i.evaluate((e, v) => { e.value = v; e.onchange() }, value) };
  await type("Water level", "-3"); await type("Width", "60"); await type("Murky (0 clear, 100 mud)", "20"); await type("Colour of all this map's water", "#2040ff");
  assert.deepStrictEqual(await say(() => [waterTop(picked), picked.size, track.water]), [-3, [60, 4, 40], {colour: "#2040ff", murk: 0.2}]);
  const blue = () => say(() => {
    const seen = View3D.overhead({x: 0, z: 60, scale: 4}, 400, 400), c = document.createElement("canvas"); c.width = c.height = 400;
    const g = c.getContext("2d"); g.drawImage(seen, 0, 0); const d = g.getImageData(200, 200, 1, 1).data; return d[2] - d[0];
  });
  assert(await blue() > 40, "drawn in its colour in the pit");
  await say(() => undo()); await say(() => undo());
  assert.deepStrictEqual(await say(() => track.water), {colour: "#806040", murk: 0.8});
  assert(await blue() < 0, "the colour undone");
  await say(() => { redo(); redo() });
  await say(() => { picked.rotation.splice(0, 9, .8, .6, 0, -.6, .8, 0, 0, 0, 1); levelWater(picked) });
  assert.deepStrictEqual((await say(() => picked.rotation)).map(v => Math.round(v * 1e6) / 1e6 + 0), [1, 0, 0, 0, 1, 0, 0, 0, 1]);
  assert.strictEqual(await say(() => copyOf(track.boxes.find(b => b.kind === "water")).name), "WaterBox own 2");
  await say(() => { track.boxes.pop(); picked = null });

  // a boost pad lies along the slope, pointing away from the view
  await say(() => openAdd(true)); await page.click("#palette button:nth-child(3)"); await page.waitForTimeout(500);
  assert.strictEqual(await say(() => placing), "mod_Strong_boost_pad");
  await say(() => placeObject(placing, [-60, heightAt(-60, -50, 0), -50], false));
  const pad = await say(() => ({b: picked, way: View3D.heading(), h: heading(picked)}));
  near(pad.h, Math.atan2(...pad.way) * 180 / Math.PI, 2.5, "away from you");
  const up = [-.3, 1, .1].map(v => v / Math.hypot(.3, 1, .1));
  up.forEach((v, i) => near(pad.b.rotation[3 + i], v, .002, "square to the slope"));
  near(pad.b.position[1], ground(-60, -50) + .02, .01, "on it");
  const r = pad.b.rotation, det = r[0] * (r[4] * r[8] - r[5] * r[7]) - r[1] * (r[3] * r[8] - r[5] * r[6]) + r[2] * (r[3] * r[7] - r[4] * r[6]);
  near(det, 1, 1e-4, "not mirrored");
  await type("Heading (degrees)", "90");
  near(await say(() => heading(picked)), 90, .01, "turned"); near(await say(() => picked.rotation[3]), up[0], .002, "and laid again");

  // the checks
  const told = () => say(() => checkTrack().map(p => p.text).filter(t => /water|pad/i.test(t)));
  assert.deepStrictEqual(await told(), []);
  await say(() => { const w = track.boxes.find(b => b.kind === "water"), g = structuredClone(track.boxes[0]); g.position = [0, heightAt(0, 60, 0), 60]; g.name = "Start2"; track.boxes.push(g); w.position[1] = 0 });
  assert.deepStrictEqual(await told(), ["The start is in the water."]);
  await say(() => { track.boxes.pop(); for (let i = 0; i < 129; i++) track.boxes.push(structuredClone(picked)) });
  assert.match((await told()).join(), /130 boost pads/);
  await say(() => track.boxes.splice(-129));

  // and all of it goes to be saved
  page.on("dialog", d => d.accept());
  await say(() => { document.querySelector("#shadows").checked = false; return save() }); await page.waitForTimeout(300);
  assert.strictEqual(saved.length, 1, await say(() => (document.querySelector("#status")||document.querySelector("#msg")).textContent));
  assert.deepStrictEqual(saved[0].added.map(b => [b.kind, b.name]), [["water", "WaterBox own 1"], ["object", "mod_Strong_boost_pad.clm"]]);
  assert.deepStrictEqual(saved[0].water, {colour: "#2040ff", murk: 0.2});
  // the game's own tracks are not to be flooded
  await say(() => { track.custom = null; placeObject("water:", [0, 0, 0]); placeObject("mod_Boost_pad", [0, 0, 0]) });
  assert.strictEqual(await say(() => track.boxes.length), 1);                  // only the start it was opened with again
  assert.deepStrictEqual(wrong, []);
  await browser.close();
  console.log("OK");
})().catch(e => { console.error(e); process.exit(1) });
