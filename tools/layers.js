// The Studio's right panel: its three tabs, and the Layers tab, which shows, hides and finds everything on the map.

const TABS = ["tool", "layers", "map"];
let tab = "tool";
function showTab(name) {
  tab = name;
  for (const b of document.querySelectorAll("#tabs button")) {
    b.classList.toggle("on", b.dataset.tab === name); b.setAttribute("aria-selected", b.dataset.tab === name);
  }
  document.querySelector("#tooltab").style.display = name === "tool" ? "flex" : "none";
  document.querySelector("#layers").style.display = name === "layers" ? "block" : "none";
  document.querySelector("#mapset").style.display = name === "map" ? "flex" : "none";
  if (name === "layers") showThings();
  if (name === "map") showVersions();
  if (track) View3D.redraw();
}

// what each row of the list holds; the first kind gives its colour
const LAYERS = [
  {name: "Trails", kinds: ["trail"]},
  {name: "Checkpoints", kinds: ["checkpoint"]},
  {name: "AI line", kinds: ["AI line"]},
  {name: "Start line and positions", kinds: ["grid", "start line", "arch"]},
  {name: "Objects", kinds: ["object"]},
  {name: "Water", kinds: ["water"]},
  {name: "Lamps", kinds: ["lamp"]},
  {name: "Respawn walls", kinds: ["respawn"]},
  {name: "Trick boxes", kinds: ["trick box"]},
  {name: "Other volumes", kinds: ["other"]}];
const MOST_ROWS = 200;                  // of one kind; a map can have thousands of objects
const openLayers = new Set();

// a kind that is about to be worked on is shown again
function reveal(kind) {
  for (const layer of LAYERS) if (layer.kinds.includes(kind)) for (const k of layer.kinds) shown.add(k);
  showThings();
}

// Everything on the map that `wanted` finds, as {text, on, indent, click}.
function layerItems(layer, wanted) {
  const found = text => !wanted || (text + " " + layer.name).toLowerCase().includes(wanted);
  if (layer.kinds[0] === "trail") return trailRows().filter(r => found(r.find));
  if (layer.kinds[0] === "lamp") return (track.lights || []).map((l, i) => ({text: `Lamp ${i + 1}`, colour: l.color, title: "Its settings are under Map, Look",
    click: () => View3D.focus([l.x, l.y, l.z], Math.max(30, l.radius * 2))})).filter(r => found(r.text));
  const chosen = new Set(View3D.selection()), name = b => b.name.replace(/\.clm$/i, "");
  return track.boxes.filter(b => layer.kinds.includes(b.kind) && found(name(b)))
    .sort((a, b) => a.kind.localeCompare(b.kind) || name(a).localeCompare(name(b), undefined, {numeric: true}))
    .map(b => ({text: name(b), on: chosen.has(b), click(e) {
      const now = View3D.selection();
      View3D.choose(e.shiftKey ? (now.includes(b) ? now.filter(c => c !== b) : [b, ...now]) : [b]);
      showBox(); if (!e.shiftKey) View3D.frame();
    }}));
}
const layerCount = layer => layer.kinds[0] === "trail" ? trails().length : layer.kinds[0] === "lamp" ? (track.lights || []).length
  : track.boxes.reduce((n, b) => n + layer.kinds.includes(b.kind), 0);

function showThings() {
  if (!track || tab !== "layers") { listed = ""; return }
  const wanted = document.querySelector("#findthing").value.trim().toLowerCase(), chosen = View3D.selection();
  const state = JSON.stringify([track.name, wanted, LAYERS.map(layerCount), [...openLayers], [...shown], chosen.length > 50 ? chosen.length : chosen.map(b => track.boxes.indexOf(b)),
    picked && picked.name, trailPick && [trailPick.road, ...trailNodes()], trails().map(t => [t.kind, t.points.length, !!t.route])]);
  if (state === listed) return;
  listed = state;
  const el = document.querySelector("#things"), top = document.querySelector("#layers").scrollTop; el.textContent = "";
  const make = (tag, className, text) => { const e = document.createElement(tag); e.className = className; if (text !== undefined) e.textContent = text; return e };
  let any = false;
  for (const layer of LAYERS) {
    if (layer.kinds[0] === "trail" && !track.terrain?.tiled) continue;
    const count = layerCount(layer), items = wanted || openLayers.has(layer.name) ? layerItems(layer, wanted) : [];
    if (wanted && !items.length) continue;
    any = true;
    const row = make("div", "layer" + (count ? "" : " none")), eye = document.createElement("input"), dot = document.createElement("i");
    eye.type = "checkbox"; eye.checked = shown.has(layer.kinds[0]); eye.title = "Show " + layer.name.toLowerCase(); eye.dataset.layer = layer.name;
    eye.onchange = () => { for (const k of layer.kinds) eye.checked ? shown.add(k) : shown.delete(k); showThings(); redraw() };
    dot.style.background = COLOURS[layer.kinds[0]];
    const open = make("button", "opens", (count ? (items.length || openLayers.has(layer.name) ? "\u25BE " : "\u25B8 ") : "") + layer.name);
    open.disabled = !count; open.append(make("small", "", wanted ? `${items.length} of ${count}` : count));
    open.onclick = () => { openLayers.has(layer.name) ? openLayers.delete(layer.name) : openLayers.add(layer.name); showThings() };
    row.append(eye, dot, open); el.append(row);
    for (const item of items.slice(0, MOST_ROWS)) {
      const line = make("div", "thing" + (item.on ? " on" : ""), item.text);
      line.style.paddingLeft = 34 + (item.indent || 0) + "px"; if (item.title) line.title = item.title;
      if (item.colour) line.style.boxShadow = `inset 3px 0 ${item.colour}`;
      line.onclick = e => { reveal(layer.kinds[0]); item.click(e); showTab("layers"); redraw() };       // the list stays open while it is used
      el.append(line);
    }
    if (items.length > MOST_ROWS) el.append(make("div", "more", `and ${items.length - MOST_ROWS} more: search to find one`));
  }
  if (!any) el.append(make("div", "more", "Nothing on this map has that name."));
  document.querySelector("#layers").scrollTop = top;
}
