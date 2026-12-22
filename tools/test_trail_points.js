// Run by test_trail_shape.py: which points of a trail are in hand (track_editor.html), and what Delete and the width do to them.
"use strict";
const fs = require("fs"), vm = require("vm"), assert = require("assert"), path = require("path");
const html = fs.readFileSync(path.join(__dirname, "track_editor.html"), "utf8"), nothing = () => {};
const take = name => { const at = html.search(new RegExp(`^(async )?function ${name}\\(`, "m")); assert(at >= 0, name); const end = html.indexOf("\n}", at), line = html.indexOf("\n", at);
  return html.slice(at, html.slice(at, line).endsWith("}") ? line : end + 2) };
const page = {list: [], steps: 0, laid: 0, dirty: false, remember() { page.steps++ }, say: nothing, showTrails: nothing, showBox: nothing, courseChanged() { page.laid++ }, View3D: {choose: nothing, redraw: nothing}};
vm.createContext(page);
vm.runInContext(`let tool="select", trailPick=null; const trails=()=>list;\n` + html.match(/^let trailScope=.*\nconst trailHand=.*\nconst trailStretch=.*$/m)[0] + "\n"
  + ["trailNodes", "pickTrail", "deleteTrail", "setNodeWidth"].map(take).join("\n"), page);
const run = code => JSON.parse(vm.runInContext(`JSON.stringify(${code})`, page) ?? "null");
const fresh = route => { page.list = [{kind: "dirt", width: 8, points: [0, 1, 2, 3, 4, 5].map(i => [i * 10, 0]), ...(route ? {route: true} : {})}]; };
const xs = () => page.list[0].points.map(p => p[0] / 10);

fresh(); assert.deepStrictEqual(run("trailNodes()"), []);
run("pickTrail(0,4)"); assert.deepStrictEqual(run("trailNodes()"), [4]);
run("pickTrail(0,2,true)"); assert.deepStrictEqual(run("[trailScope,trailNodes()]"), ["stretch", [2, 3, 4]], "backwards along an open trail");
run("setNodeWidth(20)"); assert.deepStrictEqual(page.list[0].points.map(p => p[2] || 0), [0, 0, 20, 20, 20, 0]);
run("setNodeWidth(null)"); assert(page.list[0].points.every(p => p.length === 2));
run("deleteTrail(true)"); assert.deepStrictEqual(xs(), [0, 1, 5]); assert.deepStrictEqual(run("trailNodes()"), [1], "the one before is in hand");
fresh(true); run("pickTrail(0,4)"); run("pickTrail(0,1,true)");
assert.deepStrictEqual(run("trailNodes()"), [4, 5, 0, 1], "on over the join of a race route");
run("deleteTrail(true)"); assert.deepStrictEqual(xs(), [2, 3]); assert(!page.list[0].route, "two points are no loop"); assert(page.laid > 0);
fresh(); run("pickTrail(0,3)"); run("pickTrail(0,3,true)"); assert.deepStrictEqual(run("[trailScope,trailNodes()]"), ["point", [3]], "itself is no stretch");
vm.runInContext('trailScope="all"', page); assert.strictEqual(run("trailNodes()").length, 6);
run("deleteTrail(true)"); assert.deepStrictEqual(page.list, [], "all its points: the trail goes");
fresh(); run("pickTrail(0,3)"); vm.runInContext('tool="sculpt"', page); run("deleteTrail(true)"); assert.strictEqual(page.list[0].points.length, 6, "not in hand with another tool");
console.log("trail points right");
