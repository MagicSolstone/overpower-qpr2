// Run by test_layers.py: the Layers tab (layers.js), against a map made up here, and that nothing the page's own code
// reaches for by name was lost from it.
"use strict";
const fs = require("fs"), vm = require("vm"), assert = require("assert"), path = require("path");
const read = name => fs.readFileSync(path.join(__dirname, name), "utf8"), html = read("track_editor.html");

// every #name the scripts look up is on the page, or made by a script
const scripts = ["layers.js", "lamps.js", "editor3d.js", "profile.js", "shape.js", "roads.js", "course.js", "water.js", "shell.js"].map(read).join("\n") + html;
const there = new Set([...scripts.matchAll(/\bid ?= ?"([\w-]+)"/g), ...scripts.matchAll(/\.id ?= ?"([\w-]+)"/g)].map(m => m[1]));
const wanted = new Set([...scripts.matchAll(/(?:\$|querySelector)\("#([\w-]+)/g)].map(m => m[1]));
assert.deepStrictEqual([...wanted].filter(name => !there.has(name)), [], "looked up, but not on the page");
const ids = [...html.matchAll(/<[^>]*\sid="([\w-]+)"/g)].map(m => m[1]);
assert.deepStrictEqual(ids.filter((id, i) => ids.indexOf(id) !== i), [], "twice on the page");

class Element {
  constructor(tag) { this.tag = tag; this.children = []; this.style = {}; this.dataset = {}; this.value = ""; this.text = ""; this.classList = {toggle() {}}; }
  append(...more) { this.children.push(...more); }
  setAttribute() {}
  set textContent(text) { this.text = text; this.children = []; }
  get textContent() { return this.text + this.children.map(c => c.textContent ?? c).join(""); }
}
const on = {"#findthing": new Element(), "#things": new Element(), "#layers": new Element(), "#tooltab": new Element(), "#mapset": new Element()};
const box = (kind, name) => ({kind, name});
let chosen = [];
const page = {document: {createElement: tag => new Element(tag), querySelector: s => on[s], querySelectorAll: () => []},
  track: {name: "m", terrain: {tiled: true},
    boxes: [box("object", "tree10.clm"), box("object", "tree9.clm"), box("grid", "Start 1"), box("start line", "Line"), {...box("lamp", "Lamp 1"), color: "#ff0000"}, ...Array.from({length: 300}, (_, i) => box("object", "rock"))]},
  shown: new Set(["object", "grid", "start line", "arch", "trail"]), COLOURS: {}, picked: null, trailPick: null, listed: "", focused: 0,
  trails: () => [{kind: "dirt", points: [0, 1, 2]}], trailNodes: () => [], trailRows: () => [{text: "Trail 1: dirt", find: "Trail 1: dirt", click() {}}],
  View3D: {selection: () => chosen, choose(list) { chosen = list; }, frame() { page.focused++; }, redraw() {}}, showBox() {}, showVersions() {}, redraw() {}};
page.lamps = () => page.track.boxes.filter(b => b.kind === "lamp");
vm.createContext(page); vm.runInContext(read("layers.js"), page);
const rows = c => on["#things"].children.filter(e => e.className.split(" ")[0] === c), row = name => rows("layer").find(e => e.children[0].dataset.layer === name);

page.showTab("layers");
assert.strictEqual(rows("layer").length, 10); assert.strictEqual(rows("thing").length, 0, "closed at first");
assert(row("Objects").textContent.endsWith("302")); assert(row("Start line and positions").textContent.endsWith("2")); assert(row("Lamps").textContent.endsWith("1"));
row("Start line and positions").children[0].checked = false; row("Start line and positions").children[0].onchange();
assert(!page.shown.has("grid") && !page.shown.has("start line") && !page.shown.has("arch"), "one check hides all of a row");
row("Objects").children[2].onclick();
assert.strictEqual(rows("thing").length, 200, "not thousands of lines"); assert(rows("more")[0].textContent.includes("102 more"));
on["#findthing"].value = "TREE"; page.showThings();
assert.deepStrictEqual(rows("thing").map(e => e.textContent), ["tree9", "tree10"]); assert.strictEqual(rows("layer").length, 1);
rows("thing")[0].onclick({}); assert.strictEqual(chosen[0], page.track.boxes[1]);
rows("thing")[1].onclick({shiftKey: true}); assert.strictEqual(chosen.length, 2, "Shift adds"); assert.strictEqual(rows("thing").filter(e => e.className.endsWith(" on")).length, 2);
on["#findthing"].value = "lamp"; page.showThings(); assert(rows("thing")[0].style.boxShadow.includes("#ff0000"), "in its colour");
page.focused = 0; rows("thing")[0].onclick({}); assert.strictEqual(page.focused, 1); assert.strictEqual(chosen[0].kind, "lamp", "and selected like anything else"); assert(page.shown.has("lamp"), "what is gone to is shown");
page.reveal("grid"); assert(page.shown.has("grid") && page.shown.has("arch"));
page.track.terrain.tiled = false; on["#findthing"].value = ""; page.showThings(); assert(!row("Trails"), "trails are for large maps");
console.log("layers right");
