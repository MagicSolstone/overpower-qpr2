// Lamps in the Studio as things of the map: placed, copied with their settings, repeated, kept in groups, undone and
// saved. The real page in a browser with a made-up map (no game files). Run: node tools/test_lamps.js (needs Playwright)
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
  settings: {}, colours: {}, intro: [], introOriginal: [], custom: {name: "Test", mode: "race", base: "Dunes1", lights: [{x: 10, y: 9, z: -20, color: "#3060ff", radius: 40, intensity: 3}]}, base: "Dunes1", env: "Dunes",
  line: [], passable: [], solid: [], triangles: [], shades: [],
  terrain: {x: -SIZE / 2, z: -SIZE / 2, size: SIZE, heights, paint: Array(CELLS * CELLS).fill(0), textures: [{colour: "#a0a0a0"}], blocky: false},
};
const answers = {
  "/api/tracks": {original: [], custom: [], modes: {race: ["Dunes1"], freestyle: ["Stadium1"], challenge: ["Stadium2"]}}, "/api/choices": {pick: {}, hint: {}}, "/api/world/": {groups: {}}, "/api/prefabs": {prefabs: []}, "/api/models": {models: [], shapes: {}, textures: []}, "/api/sky/": {groups: {}},
  "/api/mesh/mod_": {low: [-2, -.25, -3], high: [2, .14, 3], groups: {"": [-2, .14, 3, 0, 0, 2, .14, 3, 1, 0, 2, .14, -3, 1, 1]}},
  "/api/mesh/Post": {low: [-1, 0, -1], high: [1, 8, 1], groups: {"": [-1, 0, 0, 0, 0, 1, 0, 0, 1, 0, 0, 8, 0, 1, 1]}},
  "/api/keep/": {}, "/api/card": {}, "/api/shadows/": {}, "/api/versions/": {versions: []}, "/api/picture/": {},
  "/api/track/": track,
};
const saved = [], groups = [];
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
    const key = at === "/api/prefabs" ? at : Object.keys(answers).find(k => at.startsWith(k));
    if (at === "/api/prefab") { groups.push(route.request().postDataJSON()); answers["/api/prefabs"].prefabs = groups; return route.fulfill({json: {}}) }
    if (at.startsWith("/api/track/") && route.request().method() === "POST") { saved.push(route.request().postDataJSON()); return route.fulfill({json: {saved: ["x"]}}) }
    if (!key) wrong.push("asked for "+at); return route.fulfill(key ? {json: answers[key]} : {status: 404, json: {error: "not in the test"}});
  });
  await page.goto("http://studio.test/");
  await page.waitForTimeout(500);
  await page.evaluate(() => openTrack("@test"));
  await page.waitForTimeout(700);
  const say = (f, a) => page.evaluate(f, a), near = (a, b, by, what) => assert(Math.abs(a - b) < by, `${what}: ${a}, not ${b}`);
  const type = async (title, value) => { const i = page.locator(`#box input[title="${title}"]`); await i.evaluate((e, v) => { e.value = v; e.onchange() }, value) };
  const look = b => [b.color, b.radius, b.intensity], all = () => say(() => lampsForSaving()), told = () => say(() => (document.querySelector("#status") || document.querySelector("#msg")).textContent);

  // a map made before opens as it was, with nothing to save
  assert.deepStrictEqual(await all(), track.custom.lights);
  assert.strictEqual(await say(() => JSON.stringify(lampsForSaving()) === track.lightsWas), true);

  // chosen in the Add panel and hung by a click
  await say(() => { openAdd(true); $("#group").value = SPECIAL; showPalette(); View3D.focus([0, heightAt(0, -40, 0), -40], 90) });
  await page.click("#palette button:nth-child(1)");
  assert.strictEqual(await say(() => placing), "lamp:");
  const over = await page.locator("#over").boundingBox(), mid = [over.x + over.width / 2, over.y + over.height / 2];
  await page.mouse.move(...mid); await page.waitForTimeout(200);
  await page.mouse.down(); await page.mouse.up();
  const first = await say(() => ({kind: picked.kind, name: picked.name, up: picked.position[1] - heightAt(picked.position[0], picked.position[2], 0), tool, title: $("#ititle").textContent}));
  assert.deepStrictEqual([first.kind, first.name, first.tool, first.title], ["lamp", "Lamp 2", "select", "Lamp 2"]); near(first.up, 5, 1e-6, "above the ground clicked");

  // its settings, and copies that keep them: Ctrl+C and Ctrl+V, then a click puts it down
  await type("Colour", "#20ff40"); await type("Reach (m)", "60"); await type("Strength (0 to 8)", "4.5"); await type("Above ground (m)", "8");
  const mine = ["#20ff40", 60, 4.5];
  assert.deepStrictEqual(look((await all())[1]), mine);
  await page.keyboard.press("Control+c"); await page.keyboard.press("Control+v");
  await page.mouse.move(mid[0] + 150, mid[1] + 20, {steps: 4}); await page.waitForTimeout(100); await page.mouse.down(); await page.mouse.up();
  let now = await all();
  assert.strictEqual(now.length, 3); assert.deepStrictEqual(look(now[2]), mine, "the copy is as it was");
  assert(Math.hypot(now[2].x - now[1].x, now[2].z - now[1].z) > 5, "moved"); assert.strictEqual(await say(() => picked.name), "Lamp 3");
  near(await say(() => picked.position[1] - heightAt(picked.position[0], picked.position[2], 0)), 8, .02, "as high over the ground");
  await say(() => undo()); await say(() => undo()); assert.strictEqual((await all()).length, 2, "undone"); await say(() => { redo(); redo() }); assert.deepStrictEqual(await all(), now);
  await page.keyboard.press("Control+d"); assert.deepStrictEqual(look((await all())[3]), mine, "duplicated");
  await page.keyboard.press("Delete"); assert.strictEqual((await all()).length, 3);
  // the next new one is like the last in hand
  await say(() => placeObject("lamp:", [30, heightAt(30, 30, 0), 30])); assert.deepStrictEqual(look((await all())[3]), mine);

  // several at once
  await say(() => { View3D.choose(lamps().slice(0, 2)); showBox() });
  assert.strictEqual(await page.locator('#box input[title="Reach (m)"]').getAttribute("placeholder"), "differs");
  await type("Colour", "#ffffff"); now = await all();
  assert.deepStrictEqual(now.map(l => l.color), ["#ffffff", "#ffffff", "#20ff40", "#20ff40"]); assert.deepStrictEqual(now.map(l => l.radius), [40, 60, 60, 60], "only what was typed");

  // the Scale handles set the reach, within what the game takes
  await say(() => { View3D.choose([lamps()[0]]); View3D.start("scale") }); await page.keyboard.type("1.5"); await page.keyboard.press("Enter");
  assert.strictEqual((await all())[0].radius, 60);
  await say(() => View3D.start("scale")); await page.keyboard.type("9"); await page.keyboard.press("Enter");
  assert.strictEqual((await all())[0].radius, 200); await say(() => undo()); await say(() => undo()); assert.strictEqual((await all())[0].radius, 40);

  // a row of them, each as high over its own ground
  await say(() => { View3D.choose([lamps()[1]]); showBox(); $("#arrayn").value = 4; $("#arraygap").value = 12; repeatPicked() }); now = (await all()).slice(4);
  assert.strictEqual(now.length, 3); now.forEach(l => { near(l.y - ground(l.x, l.z), 8, .3, "over its ground"); assert.strictEqual(l.radius, 60) });
  near(Math.hypot(now[1].x - now[0].x, now[1].z - now[0].z), 12, .01, "the gap"); await say(() => undo());
  await say(() => { View3D.choose([lamps()[1]]); $("#arraygap").value = 0; repeatPicked() }); now = (await all()).slice(4);
  near(Math.hypot(now[1].x - now[0].x, now[1].z - now[0].z), 60, .01, "never all in one place"); await say(() => undo());

  // a street light: kept in the library with its post, and placed again
  await say(() => { window.prompt = () => "Street light"; const l = lamps()[1];
    track.boxes.push({kind: "object", model: true, name: "Post.clm", position: [l.position[0], l.position[1] - 8, l.position[2]], size: [1, 1, 1], rotation: [...IDENTITY]});
    View3D.choose([track.boxes.at(-1), l]); return keepPicked() });
  assert.deepStrictEqual(groups[0].items[1].lamp, {color: "#ffffff", radius: 60, intensity: 4.5});
  await say(() => { placeObject("prefab:Street light", [50, 20, 50]) }); now = await all();
  assert.deepStrictEqual(look(now.at(-1)), ["#ffffff", 60, 4.5]); near(now.at(-1).y, 28, .01, "on its post");
  await say(() => undo());

  // in the Layers tab like the rest; in the flat view too
  await say(() => { showTab("layers"); openLayers.add("Lamps"); showThings() });
  assert.deepStrictEqual(await say(() => [...document.querySelectorAll("#things .thing")].map(e => e.textContent)), ["Lamp 1", "Lamp 2", "Lamp 3", "Lamp 4"]);
  await say(() => { showTab("tool"); setView(true); View3D.choose([lamps()[0]]); redraw() }); await page.waitForTimeout(200); await say(() => setView(false));

  // no more than the game takes, however they are added
  await say(() => { View3D.choose(lamps()); for (let i = 0; i < 5; i++) { copyToClipboard(); pasteClipboard(); View3D.stop?.(); View3D.choose(lamps()) } });
  assert.strictEqual((await all()).length, 64); assert.match(await told(), /of \d+ \(A map can have 64 lamps|64 lamps, and this one has them all/);
  await say(() => { copyPicked(); placeObject("lamp:", [0, 0, 0]) }); assert.strictEqual((await all()).length, 64);
  await page.keyboard.press("Escape"); await say(() => { track.boxes = track.boxes.filter(b => b.kind !== "lamp" || lamps().indexOf(b) < 4); View3D.choose([lamps()[1]]); copyToClipboard() });

  // and they are saved with the map, never among the game's own records
  page.on("dialog", d => d.accept());
  await say(() => { document.querySelector("#shadows").checked = false; track.boxes = track.boxes.filter(b => b.name !== "Post.clm"); return save() }); await page.waitForTimeout(300);
  assert.strictEqual(saved.length, 1, await told());
  assert.strictEqual(saved[0].lights.length, 4); assert.deepStrictEqual(look(saved[0].lights[1]), ["#ffffff", 60, 4.5]);
  assert.deepStrictEqual([...saved[0].added, ...saved[0].boxes].filter(b => b.kind === "lamp"), []); assert.deepStrictEqual(saved[0].removed, []);

  // carried to another map of your own, but not to one of the game's
  await say(() => { track.name = "@other"; pasteClipboard() }); await page.keyboard.press("Enter");
  now = await all(); assert.strictEqual(now.length, 2); assert.deepStrictEqual(look(now[1]), ["#ffffff", 60, 4.5]);
  await say(() => { track.boxes = track.boxes.filter(b => b.kind !== "lamp"); track.custom = null; pasteClipboard(); placeObject("lamp:", [0, 0, 0]) });
  assert.strictEqual((await all()).length, 0); assert.match(await told(), /your own maps/);
  assert.deepStrictEqual(wrong, []);
  await browser.close();
  console.log("OK");
})().catch(e => { console.error(e); process.exit(1) });
