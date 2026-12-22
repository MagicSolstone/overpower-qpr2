// The Studio's 3D view: its shadows and lamps against what the game shows. The real page in a browser, with
// a made-up map (no game files): where the shadows lie is compared with castShadows(), which makes the ones the game
// reads, and a lamp's light with the sums of src/render/vulkan/vk_lamps.inc.
// Run: node tools/test_view_light.js (needs Playwright with Chromium; without it the test is skipped)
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
  "/api/tracks": {original: [], custom: [], modes: {race: ["Dunes1"], freestyle: ["Stadium1"], challenge: ["Stadium2"]}}, "/api/choices": {pick: {}, hint: {}}, "/api/world/": {groups: {}}, "/api/prefabs": {prefabs: []}, "/api/models": {models: [], shapes: {}, textures: []}, "/api/sky/": {groups: {}},
  "/api/mesh/tower": {low: [-3, 0, -2], high: [3, 30, 2], groups: {"": tower}},
  "/api/mesh/bigtree": {low: [-6, 0, -6], high: [6, 14, 6], groups: {}},           // one that cannot be read
  "/api/mesh/mod_tr_x": {low: [-3, 0, -2], high: [3, 30, 2], groups: {"": tower}},
  "/api/track/": track,
};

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
    if (!key) wrong.push("asked for "+at); return route.fulfill(key ? {json: answers[key]} : {status: 404, json: {error: "not in the test"}});
  });
  await page.goto("http://studio.test/");
  await page.waitForTimeout(500);
  await page.evaluate(() => openTrack("@test"));
  await page.waitForTimeout(700);
  // the brightness of the map from above, 4 pixels a metre
  await page.evaluate(() => {
    window.fromAbove = () => {
      const side = 1024, seen = View3D.overhead({x: 0, z: 0, scale: 4}, side, side), c = document.createElement("canvas");
      c.width = c.height = side; const g = c.getContext("2d"); g.drawImage(seen, 0, 0);
      const d = g.getImageData(0, 0, side, side).data;
      return (x, z) => { const o = ((Math.round((128 - z) * 4 - .5)) * side + Math.round((x + 128) * 4 - .5)) * 4; return [d[o], d[o + 1], d[o + 2]] };
    };
    window.lit = on => { document.querySelector("#litview").checked = on; document.querySelector("#litview").onchange({target: {checked: on}}) };
  });
  const shadows = await page.evaluate(async () => {
    const baked = await castShadows(), out = {same: 0, darkMissing: 0, darkExtra: 0, dark: 0, edge: 0, share: []};
    const pick = track.boxes; const shaded = fromAbove(); lit(false); const open = fromAbove(); lit(true);
    // away from an object itself, which is in the view from above, and from the edge of a shadow
    const near = (x, z) => pick.some(b => b.kind === "object" && Math.hypot(x - b.position[0], z - b.position[2]) < 8);
    for (let z = -120; z < 120; z += .5) for (let x = -120; x < 120; x += .5) {
      if (near(x, z)) continue;
      const around = [-1.25, 0, 1.25].flatMap(a => [-1.25, 0, 1.25].map(b => baked.at(x + a, z + b)));
      const want = Math.min(...around) > 250 ? 1 : Math.max(...around) < 5 ? 0 : null;
      if (want === null) { out.edge++; continue }
      const o = open(x, z)[0], s = shaded(x, z)[0];
      const sky = 160 * .4 / 1.0633; if (want && o < sky + 4) continue;            // the sun hardly reaches it anyway
      out.dark += want;
      const got = (o - s) / Math.max(o - sky, 4);                                  // how much of the sun is gone
      if (want && got < .8) out.darkMissing++;
      else if (!want && got > .2) out.darkExtra++;
      else { out.same++; if (want) out.share.push(got) }
    }
    out.share = out.share.reduce((a, b) => a + b, 0) / out.share.length;
    return out;
  });
  console.log("shadows", JSON.stringify(shadows));
  assert(shadows.dark > 300, "the hill and the things shade the ground");
  assert(shadows.darkMissing < shadows.dark * .02, "shadow missing");
  assert(shadows.darkExtra < shadows.same * .002, "shadow where the game has none");
  assert(Math.abs(shadows.share - 1) < .05, "as dark as the game's");

  const same = (a, b) => page.evaluate(([a, b]) => {
    const was = eval(a)(), first = fromAbove(), pts = [];
    for (let z = -120; z < 120; z += 3) for (let x = -120; x < 120; x += 3) pts.push([x, z, ...first(x, z)]);
    eval(b)(); const then = fromAbove();
    return pts.filter(([x, z, r, g, b]) => { const n = then(x, z); return Math.abs(n[0] - r) + Math.abs(n[1] - g) + Math.abs(n[2] - b) > 6 }).length;
  }, [a, b]);
  assert.strictEqual(await same("()=>lit(true)", "()=>{}"), 0);
  assert(await same("()=>0", "()=>{track.boxes[1].position[0]-=40}") > 5, "a moved thing's shadow goes with it");
  assert(await same("()=>0", "()=>{track.terrain.heights=track.terrain.heights.map((h,i)=>i%129>90&&i%129<100?h+15:h); View3D.groundChanged()}") > 30, "new ground shades");
  assert(await same("()=>0", "()=>{document.querySelector('#shadows').checked=false}") > 30, "the map's own tick");
  assert.strictEqual(await same("()=>{lit(true)}", "()=>lit(false)"), 0, "nothing left to take away");

  // a lamp over even ground, sunk to night so that nothing is at full brightness
  const lamp = await page.evaluate(() => {
    lit(true); track.terrain.heights = track.terrain.heights.map(() => 0); View3D.groundChanged();
    const c = (R, G, B) => ({A: "1", R: "" + R, G: "" + G, B: "" + B});
    track.colours = {mAmbientColour: c(.1, .1, .15), mSunColour: c(.05, .05, .1)}; track.boxes.length = 1;
    const l = {x: 10, y: 5, z: -20, color: "#ff8040", radius: 25, intensity: .8}, before = fromAbove();
    track.boxes.push(...lampsFrom([l])); const after = fromAbove(); let worst = 0, brightest = 0;
    for (let z = -50; z < 10; z += 1.5) for (let x = -20; x < 40; x += 1.5) {
      const d = Math.hypot(x - l.x, l.y, z - l.z), was = before(x, z), is = after(x, z);
      const fall = Math.max(0, 1 - d / l.radius) ** 2 * (.35 + .65 * l.y / d);
      [1, 128 / 255, 64 / 255].forEach((k, i) => {
        const add = fall * k * l.intensity, want = Math.min(255, was[i] * (1 + 1.4 * add) + .35 * add * 255);
        worst = Math.max(worst, Math.abs(want - is[i])); brightest = Math.max(brightest, is[i] - was[i]);
      });
    }
    return {worst, brightest};
  });
  console.log("lamp", JSON.stringify(lamp));
  assert(lamp.brightest > 40 && lamp.worst <= 4, "as vk_lamps.inc");

  // in the 3D view a lamp can be taken by its dot and dragged over the ground
  await page.evaluate(() => { setView(false); track.boxes.length = 1; track.boxes.push(...lampsFrom([{x: 0, y: 6, z: 0, color: "#ffb060", radius: 25, intensity: 2}])); setTool("select"); View3D.focus([0, 6, 0], 60) });
  await page.waitForTimeout(300);
  const at = await page.evaluate(() => { const r = document.querySelector("#over").getBoundingClientRect(); return [r.x + r.width / 2, r.y + r.height / 2] });
  await page.mouse.move(...at); await page.mouse.down(); await page.mouse.move(at[0] + 60, at[1], {steps: 5}); await page.mouse.up();
  const moved = await page.evaluate(() => lampsForSaving()[0]);
  console.log("dragged", JSON.stringify(moved));
  assert(Math.hypot(moved.x, moved.z) > 3 && Math.abs(moved.y - 6) < .11, "over the ground, at its height");
  await page.evaluate(() => undo());
  assert.deepStrictEqual(await page.evaluate(() => [lampsForSaving()[0].x, lampsForSaving()[0].z]), [0, 0]);
  await page.evaluate(() => { track.terrain = null; View3D.redraw() }); await page.waitForTimeout(200);   // the game's own ground
  assert.deepStrictEqual(wrong, []);
  await browser.close();
  console.log("OK");
})().catch(e => { console.error(e); process.exit(1) });
