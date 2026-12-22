// Run by test_object_room.py: how many objects the Scatter brush and the check allow (course.js, track_editor.html).
"use strict";
const fs = require("fs"), vm = require("vm"), assert = require("assert"), path = require("path");
const read = f => fs.readFileSync(path.join(__dirname, f), "utf8");
const page = {console, Math, track: null, library: new Map(), brush: {radius: 200}, dirty: false, said: "", trails: () => [], groundAt: () => 0};
page.say = text => { page.said = text };
vm.createContext(page);
const html = read("track_editor.html"), from = html.indexOf("function tooMany(){");
vm.runInContext(read("course.js") + "\n" + html.slice(from, html.indexOf("\n}\n", from) + 3)
  + "\nthis.scatter = scatter; this.limits = [MOST_OBJECTS, MOST_SOLID];", page);
const [objects, triangles] = page.limits;

page.library = new Map([["palm", {triangles: 0, made: 90}], ["hut", {triangles: 700, made: 0, label: "Hut"}]]);
function fill(name, solid = []) {
  page.track = {boxes: [], terrain: {}, solid}; page.said = "";
  page.scatter.models = new Set([name]); page.scatter.spacing = 0.01;
  for (let i = 0; i < 5000 && !page.said; i++) page.scatterAt([i * 500, 0, 0], false);
  return page.track.boxes.length;
}
assert.equal(fill("palm"), objects);
assert.match(page.said, /objects/);
assert.equal(page.tooMany(), "");
page.track.boxes.push({...page.track.boxes[0]});
assert.match(page.tooMany(), /4001 objects/);
// solid shapes run out first; a passable model counts once the map makes it solid
assert.equal(fill("hut"), Math.ceil(triangles / 700));
assert.match(page.said, /driven through/);
assert.match(page.tooMany(), /Hut makes up 100%/);
page.track.boxes.pop();
assert.equal(page.tooMany(), "");
assert.equal(fill("palm", ["palm"]), Math.ceil(triangles / 90));
console.log("ok");
