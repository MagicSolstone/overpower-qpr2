// Challenges on free-roam maps: gates to go through against a clock. A gate is a thing of the map like any other, so it is
// selected, moved, copied and undone alike; a save sends them with the times and medals (set_challenge() in
// track_editor.py), and the game reads files/challenge.txt (src/decomp/challenges.h).

const MOST_GATES = 64;                  // CHALLENGE_GATES there
const GATE_UP = 4, GATE_TALL = 8;       // its middle over the ground, and how tall it is shown
const CHALLENGES = {
  hill: {name: "Hill climb", about: "Get to the last checkpoint, the top, before the time runs out.", time: 60, medals: [30, 40, 50]},
  death: {name: "Death run", about: "Each checkpoint gives more time, a little less each time, round and round. How far do you get?", time: 20, add: [10, 0.3, 1], medals: [30, 20, 10]},
  tower: {name: "Tower run", about: "Along ramps, beams and platforms to the last checkpoint. Whoever falls off is put back at the last one, and the clock goes on.", time: 120, medals: [40, 55, 75], fall: [5, 0]}};
const timed = type => type !== "death";         // medals by seconds, not by checkpoints

const gateNumber = b => +(/\d+/.exec(b.name) || [0])[0];
const gates = () => track.boxes.filter(b => b.kind === "gate").sort((a, b) => gateNumber(a) - gateNumber(b));
// numbered 1, 2, 3 in the order they are taken, whatever was put in or taken out
function numberGates(list = gates()) { list.forEach((b, i) => b.name = "Gate " + (i + 1)); return list }
const newGate = (n, x, y, z, radius, degrees) => {
  const b = {kind: "gate", name: "Gate " + n, position: [x, y + GATE_UP, z], size: [radius * 2, GATE_TALL, 1], rotation: [...IDENTITY]};
  turn(b, degrees); return b;
};

// as it is in track.json, and back
function challengeFrom(saved) {
  track.challenge = saved ? {type: saved.type, time: saved.time, add: saved.add || [...CHALLENGES.death.add], medals: [...saved.medals], ...(saved.fall ? {fall: [...saved.fall]} : {}), ...(saved.boost ? {boost: [...saved.boost]} : {}), prizes: structuredClone(saved.prizes || [])} : null;
  if (saved) for (const [i, [x, y, z, r, turned]] of saved.gates.entries()) track.boxes.push(newGate(i + 1, x, y, z, r, turned || 0));
}
function challengeForSaving() {
  const c = track.challenge, list = numberGates();
  if (!c && !list.length) return null;
  const n = v => Math.round(v * 100) / 100;
  return {...(c || {type: "", time: 60, add: [10, 0.3, 1], medals: [0, 0, 0]}),
    gates: list.map(b => [n(b.position[0]), n(b.position[1] - GATE_UP), n(b.position[2]), n(b.size[0] / 2), n(heading(b))])};
}

function placeGate(position, more) {
  if (mapMode() !== "freestyle" || !track.custom) return say("Challenge checkpoints go on your own freestyle maps.");
  const list = numberGates(), last = list[list.length - 1];
  if (list.length >= MOST_GATES) return say(`A challenge can have ${MOST_GATES} checkpoints, and this one has them all.`);
  remember();
  if (!track.challenge) track.challenge = {type: "death", ...structuredClone(CHALLENGES.death)}, delete track.challenge.name, delete track.challenge.about;
  const [x, y, z] = position, away = last ? Math.atan2(x - last.position[0], z - last.position[2]) * 180 / Math.PI : 0;
  const gate = newGate(list.length + 1, x, y, z, last ? last.size[0] / 2 : 12, away);
  track.boxes.push(gate); picked = gate; reveal("gate"); dirty = true;
  if (!more) setTool("select");
  showBox(); redraw();
  say(`Checkpoint ${list.length + 1} placed. Riders go through them in the order of their numbers.`);
}
// upright, and as wide one way as it says
function levelGate(b) { const h = heading(b); b.rotation.splice(0, 9, ...IDENTITY); turn(b, h); b.size[0] = Math.max(4, Math.min(120, b.size[0])); b.size[1] = GATE_TALL; b.size[2] = 1 }

function gateFields(el, b, n) {
  const list = gates(), at = list.indexOf(b);
  const number = field(el, "Number", at + 1, v => {
    const to = Math.max(0, Math.min(list.length - 1, Math.round(+v) - 1)); list.splice(at, 1); list.splice(to, 0, b); numberGates(list); showBox();
  }, "number"); number.min = 1; number.max = list.length;
  field(el, "Reach (m)", n(b.size[0] / 2), v => { b.size[0] = 2 * Math.max(2, Math.min(60, +v || 12)); showBox() }, "number");
  ["X", "Height", "Z"].forEach((t, i) => field(el, t, n(b.position[i] - (i === 1 ? GATE_UP : 0)), v => { b.position[i] = +v + (i === 1 ? GATE_UP : 0); showBox() }, "number"));
  const p = document.createElement("p");
  p.textContent = `Checkpoint ${at + 1} of ${list.length} of the challenge. It counts for whoever comes this near to its middle from any side, in the order of the numbers.`;
  el.append(p);
}

// ---- working it out ---------------------------------------------------------------------
// The course from the start through the gates, ridden in seconds at `speed` metres a second: along a trail where one goes, else straight.
function legTimes(speed) {
  const start = track.boxes.find(b => b.kind === "grid"), stops = [...start ? [start] : [], ...gates()].map(b => [b.position[0], b.position[2]]), out = [];
  const lines = trails().filter(t => t.points.length > 1).map(t => Roads.curve(t));
  const near = (line, p) => line.reduce((best, q, i) => { const d = Math.hypot(q[0] - p[0], q[1] - p[1]); return d < best[0] ? [d, i] : best }, [1e9, 0]);
  const ride = points => { let sum = 0; for (let i = 1; i < points.length; i++) {
    const [a, b] = [points[i - 1], points[i]], long = Math.hypot(b[0] - a[0], b[1] - a[1]); if (!long) continue;
    const up = Math.max(0, ((groundAt(b[0], b[1]) || 0) - (groundAt(a[0], a[1]) || 0)) / long); sum += long / (speed * Math.max(0.4, 1 - 0.9 * up)) } return sum };
  if (track.challenge?.type === "death" && stops.length > 2) stops.push(stops[1]);         // and round to the first again
  for (let i = 1; i < stops.length; i++) {
    const a = stops[i - 1], b = stops[i], parts = 1 + Math.ceil(Math.hypot(b[0] - a[0], b[1] - a[1]) / 8);
    let way = Array.from({length: parts + 1}, (_, k) => [a[0] + (b[0] - a[0]) * k / parts, a[1] + (b[1] - a[1]) * k / parts]);
    for (const line of lines) {
      const [d0, i0] = near(line, a), [d1, i1] = near(line, b);
      if (d0 > 25 || d1 > 25 || i0 === i1) continue;
      const closed = Math.hypot(line[0][0] - line[line.length - 1][0], line[0][1] - line[line.length - 1][1]) < 12;
      way = i0 < i1 ? line.slice(i0, i1 + 1) : closed ? [...line.slice(i0), ...line.slice(0, i1 + 1)] : line.slice(i1, i0 + 1).reverse();
      break;
    }
    out.push(ride(way));
  }
  return out;
}
// times and medals such that a good rider gets silver
function workOut() {
  const c = track.challenge, list = gates(), r = v => Math.round(v * 10) / 10;
  if (!c || !list.length) return say("Put down some checkpoints first.");
  const speeds = (c.type === "tower" ? [10.5, 7.8, 5.8] : [21, 18.5, 16]).map(legTimes), all = speeds.map(legs => legs.reduce((a, b) => a + b, 1.5));
  remember();
  if (c.type === "tower") {
    c.time = Math.ceil(all[1] * 2.6); c.medals = all.map(r);
  } else if (c.type === "hill") {
    c.time = Math.ceil(all[1] * 1.4); c.medals = [r(all[0]), r(all[1]), r((all[1] + c.time) / 2)];
  } else {
    const loop = speeds.map(legs => legs.slice(1)), one = loop.map((legs, k) => legs.length ? legs.reduce((a, b) => a + b, 0) / legs.length : speeds[k][0]);
    const last = Math.max(8, Math.round(list.length * 2));
    c.time = Math.ceil(speeds[1][0] + one[1] * 1.5); c.add = [r(one[1] * 1.5), 0, 1];
    c.add[1] = Math.max(0.01, Math.round(200 * (c.time + last * (c.add[0] - one[1])) / (last * (last - 1))) / 100);
    c.medals = one.map((t, k) => { let left = c.time - speeds[k][0], n = 0; while (left > 0 && n < 2000) left += Math.max(c.add[2], c.add[0] - c.add[1] * n++) - t; return n });
    c.medals[1] = Math.min(c.medals[1], c.medals[0] - 1); c.medals[2] = Math.max(1, Math.min(c.medals[2], c.medals[1] - 1));
  }
  dirty = true; showRace();
  say("Times and medals set for this course. Ride it, and change them if they are too easy or too hard.");
}
// gates along a trail, about every 110 m and at its end
function gatesAlong(trail) {
  const line = Roads.curve(trail), at = [0], closed = !!trail.route;
  for (let i = 1; i < line.length; i++) at.push(at[i - 1] + Math.hypot(line[i][0] - line[i - 1][0], line[i][1] - line[i - 1][1]));
  const long = at[at.length - 1], count = Math.max(2, Math.min(MOST_GATES, Math.round(long / 110)));
  remember();
  for (const b of gates()) forget(b);
  // from the end the riders start at
  const start = track.boxes.find(b => b.kind === "grid"), far = p => start ? Math.hypot(p[0] - start.position[0], p[1] - start.position[2]) : 0;
  const back = !closed && far(line[line.length - 1]) < far(line[0]);
  for (let k = 1; k <= count; k++) {
    const s = back ? long - k * long / count : k * long / count; let i = 1;
    while (i < line.length - 1 && at[i] < s) i++;
    const a = line[i - 1], b = line[i], t = Math.max(0, Math.min(1, (s - at[i - 1]) / (at[i] - at[i - 1] || 1))), x = a[0] + (b[0] - a[0]) * t, z = a[1] + (b[1] - a[1]) * t;
    track.boxes.push(newGate(k, x, groundAt(x, z), z, (a[2] || 10) / 2 + 5, Math.atan2(b[0] - a[0], b[1] - a[1]) * 180 / Math.PI + (back ? 180 : 0)));
  }
  picked = null; View3D.choose([]); reveal("gate"); dirty = true;
  workOut();
}

// ---- the panel, when nothing is selected ---------------------------------------------------
function showChallenge(el) {
  if (mapMode() !== "freestyle" || !track.custom) return;
  const c = track.challenge, list = gates(), add = (tag, props, to = el) => { const e = Object.assign(document.createElement(tag), props); to.append(e); return e };
  add("h2", {textContent: "Challenge"});
  const type = add("select", {id: "challengekind"}, add("label", {textContent: "Kind "}));
  for (const [id, name] of [["", "None: just ride"], ...Object.entries(CHALLENGES).map(([k, d]) => [k, d.name])]) type.add(new Option(name, id));
  type.value = c?.type || "";
  type.onchange = () => {
    const v = type.value;
    remember();
    track.challenge = v ? {...structuredClone(CHALLENGES[v]), add: [...CHALLENGES.death.add], ...(c?.boost ? {boost: c.boost} : {}), prizes: c?.prizes || []} : null;
    if (v) { delete track.challenge.name; delete track.challenge.about; track.challenge.type = v; if (gates().length) workOut() }
    dirty = true; showBox(); redraw();
  };
  if (!c?.type) { add("p", {textContent: "Makes this map a hill climb, a death run or a tower run, for one player or in split screen, with medals and best results."}); return }
  add("p", {textContent: CHALLENGES[c.type].about});
  const number = (text, value, put, title) => { const i = field(el, text, value, v => { if (v !== "" && isFinite(+v)) put(Math.max(0, +v)); showRace() }, "number"); i.step = "any"; i.title = title || ""; return i };
  number("Seconds at the start", c.time, v => c.time = Math.max(5, Math.min(1800, v)));
  if (c.type === "death") {
    number("Seconds a checkpoint gives", c.add[0], v => c.add[0] = v);
    number("Fewer each time", c.add[1], v => c.add[1] = v, "Each checkpoint gives this much less than the one before");
  }
  if (c.type === "tower") {
    c.fall ||= [5, 0];
    number("Metres down that is a fall", c.fall[0], v => c.fall[0] = Math.max(1, Math.min(100, v)), "Measured from the lower of the last checkpoint and the next one");
    number("Falls allowed (0: any)", c.fall[1], v => c.fall[1] = Math.min(999, Math.round(v)), "One more than this ends the run");
  }
  const boost = add("select", {id: "challengeboost"}, add("label", {textContent: "Boost "}));
  boost.add(new Option("Earned with tricks", "")); boost.add(new Option("Always there, but it overheats", "heat")); boost.value = c.boost ? "heat" : "";
  boost.onchange = () => { remember(); if (boost.value) c.boost = [4, 7]; else delete c.boost; dirty = true; showBox() };
  if (c.boost) {
    number("Seconds until it is too hot", c.boost[0], v => c.boost[0] = Math.max(0.5, Math.min(60, v)));
    number("Seconds to cool down", c.boost[1], v => c.boost[1] = Math.max(0.5, Math.min(60, v)), "From the hottest. Once too hot, it works again after two thirds of that");
  }
  ["Gold", "Silver", "Bronze"].forEach((name, i) => number(`${name} (${timed(c.type) ? "seconds" : "checkpoints"})`, c.medals[i], v => c.medals[i] = v));
  const buttons = add("p", {}), button = (text, title, run) => { const b = add("button", {textContent: text, title}, buttons); b.onclick = run; buttons.append(" "); return b };
  button("Add checkpoints", "Then click the ground; Shift keeps placing", () => { openAdd(true); $("#group").value = SPECIAL; showPalette(); chooseSpecial(SPECIALS.find(s => s[0] === "gate:")) });
  const lines = trails().filter(t => t.points.length > 1);
  if (lines.length) button("Lay them along a trail", "Along the selected trail, or the longest one; those there are now go", () => {
    const long = t => Roads.curve(t).reduce((sum, p, i, all) => i ? sum + Math.hypot(p[0] - all[i - 1][0], p[1] - all[i - 1][1]) : 0, 0);
    gatesAlong(trailHand()?.trail || [...lines].sort((a, b) => long(b) - long(a))[0]) });
  if (list.length) {
    button("Work out times and medals", "From how long the course is and how much it climbs", workOut);
    button("Show", "Select all its checkpoints", () => { View3D.choose(list); picked = list[0]; showBox(); View3D.frame(); redraw() });
  }
  add("p", {textContent: list.length ? `${list.length} checkpoint${list.length === 1 ? "" : "s"}.` : "It needs at least one checkpoint."});
  showPrizes(c, add);
  const best = track.best || [];
  if (best.length) {
    add("h2", {textContent: "Best results"});
    for (const [i, b] of best.entries()) add("div", {textContent: `${i + 1}.  ${timed(c.type) ? `${Math.floor(b.value / 60)}:${(b.value % 60).toFixed(2).padStart(5, "0")}` : `${b.value} checkpoints`}   ${b.name}${b.medal ? "  (" + ["", "bronze", "silver", "gold"][b.medal] + ")" : ""}`});
    const again = add("button", {id: "clearresults", textContent: "Clear results", title: "The best results and medals of this map go, and what they opened is locked again"}, add("p", {}));
    again.onclick = async () => {
      if (!confirm("Delete the best results of this map? Its medals go too, so its prizes have to be won again. This cannot be undone.")) return;
      try { await api("/api/clear-results/" + encodeURIComponent($("#track").value), {}); track.best = []; showBox(); say("Results cleared.") } catch (error) { say(error.message) }
    };
  }
}
// what the medals open: a rider or vehicle you added, or another map of yours, which stay locked in the game until then
const PRIZES_MOST = 6, PRIZE_KINDS = {rider: "Riders", vehicle: "Vehicles", map: "Maps"};
const canWin = prize => (track.canWin?.[prize.kind] || []).some(([name]) => name === prize.name);
function showPrizes(c, add) {
  c.prizes ||= [];
  add("h2", {textContent: "Prizes"});
  const things = Object.entries(PRIZE_KINDS).flatMap(([kind, title]) => (track.canWin?.[kind] || []).map(([name, shown]) => ({kind, title, name, shown})));
  if (!things.length && !c.prizes.length) return add("p", {textContent: "A medal can unlock a rider or vehicle you added, or another freestyle map of yours. There are none yet."});
  add("p", {textContent: "What a medal unlocks. It stays locked in the game until someone wins it here."});
  const changed = () => { dirty = true; showBox() };
  c.prizes.forEach((prize, at) => {
    const row = add("p", {className: "prize"}), medal = add("select", {title: "This medal or a better one"}, row), thing = add("select", {}, row), out = add("button", {textContent: "Remove"}, row);
    [[1, "Bronze"], [2, "Silver"], [3, "Gold"]].forEach(([v, name]) => medal.add(new Option(name, v))); medal.value = prize.medal;
    medal.onchange = () => { remember(); prize.medal = +medal.value; changed() };
    for (const title of new Set(things.map(t => t.title))) {
      const group = add("optgroup", {label: title}, thing);
      for (const t of things.filter(t => t.title === title)) group.append(new Option(t.shown, t.kind + "/" + t.name));
    }
    if (!canWin(prize)) thing.add(new Option(prize.name + " (no longer there)", prize.kind + "/" + prize.name));
    thing.value = prize.kind + "/" + prize.name;
    thing.onchange = () => { remember(); const [, kind, name] = /^(\w+)\/(.*)$/.exec(thing.value); Object.assign(prize, {kind, name}); changed() };
    out.onclick = () => { remember(); c.prizes.splice(at, 1); changed() };
  });
  if (c.prizes.length < PRIZES_MOST && things.length) add("button", {id: "addprize", textContent: "Add a prize"}, add("p", {})).onclick = () => {
    remember();
    const t = things.find(t => !c.prizes.some(p => p.kind === t.kind && p.name === t.name)) || things[0];
    c.prizes.push({medal: 1, kind: t.kind, name: t.name}); changed();
  };
}
function checkChallenge(add) {
  const c = track.challenge, list = gates();
  if (list.length && !c?.type) add("warning", "There are challenge checkpoints but no kind of challenge is chosen.", list);
  if (!c?.type) return;
  if (!list.length) return add("error", "The challenge has no checkpoints.");
  if (list.length > MOST_GATES) add("error", `A challenge can have ${MOST_GATES} checkpoints; there are ${list.length}.`, list);
  for (const prize of c.prizes || []) if (!canWin(prize)) add("warning", `The prize ${prize.name} is no longer there.`);
  const [g, s, b] = c.medals;
  if (timed(c.type) ? g > s || s > b : g < s || s < b) add("warning", "The medals are not in order: gold should be the hardest.");
  if (timed(c.type) && b > c.time) add("warning", "Bronze is slower than the time allowed, so everyone who gets there has a medal.");
  if (c.type === "tower") return;                       // its checkpoints stand on things, not on the ground
  for (const q of list) { const y = groundAt(q.position[0], q.position[2]); if (y !== null && y !== undefined && Math.abs(q.position[1] - GATE_UP - y) > 11) add("warning", `${q.name} is ${Math.round(q.position[1] - GATE_UP - y)} m off the ground: it counts only within 12 m of its height.`, [q]) }
}
