// Lamps in the Studio: things of the map like any other, so that they are selected, moved, copied and undone alike.
// Only a save tells them apart: they go to the map's track.json, not to the game's own files (set_lights()).

const MOST_LAMPS = 64;                  // the game's own limit (vk_renderer.h TRACK_LAMPS)
const LAMP_UP = 5;                      // how high over the ground a new one hangs
// what the next new lamp is like: the last one in hand
const lampLook = {color: "#ffb060", radius: 25, intensity: 2, up: LAMP_UP};

const lamps = () => track.boxes.filter(b => b.kind === "lamp");
const lampReach = b => b.size[0];       // kept as its size, so the Scale handles set it

function lampName() {
  const taken = new Set(lamps().map(b => b.name));
  for (let n = 1; ; n++) if (!taken.has("Lamp " + n)) return "Lamp " + n;
}
const newLamp = (name, position, look) => ({kind: "lamp", name, position: [...position], size: Array(3).fill(look.radius),
  rotation: [...IDENTITY], color: look.color, intensity: look.intensity});

// as they are in track.json, and back
const lampsFrom = list => (list || []).map((l, i) => newLamp("Lamp " + (i + 1), [l.x, l.y, l.z], {radius: 20, intensity: 1, color: "#ffb060", ...l}));
const lampsForSaving = () => lamps().map(b => ({x: b.position[0], y: b.position[1], z: b.position[2],
  color: b.color, radius: lampReach(b), intensity: b.intensity}));

// `list` without the lamps this map cannot take: over the game's limit, or not a map of your own
function withinLamps(list) {
  let room = track.custom ? MOST_LAMPS - lamps().length : 0;
  return list.filter(b => b.kind !== "lamp" || room-- > 0);
}
const noLamps = () => track.custom ? `A map can have ${MOST_LAMPS} lamps, and this one has them all.`
  : "Lamps can only be added to your own maps. Copy this track in the Map library first.";

function placeLamp(position, more) {
  const lamp = newLamp(lampName(), [position[0], position[1] + lampLook.up, position[2]], lampLook);
  if (!withinLamps([lamp]).length) return say(noLamps());
  remember(); track.boxes.push(lamp); picked = lamp; reveal("lamp"); dirty = true;
  if (!more) setTool("select");
  showBox(); redraw();
  say("Lamp placed. Set its colour, reach and strength on the right; copies keep them.");
}

// only its place and its reach are its own
function levelLamp(b) {
  b.rotation.splice(0, 9, ...IDENTITY);
  b.size.fill(Math.round(Math.max(1, Math.min(200, b.size[0])) * 10) / 10);
}

function lampFields(el, b, n) {
  const all = View3D.selection().filter(q => q.kind === "lamp");
  const y = heightAt(b.position[0], b.position[2], b.position[1]);
  Object.assign(lampLook, {color: b.color, radius: lampReach(b), intensity: b.intensity});
  if (y !== null && b.position[1] > y) lampLook.up = b.position[1] - y;
  // what is typed for the light goes to every lamp selected
  const number = (text, value, min, max, put) => {
    const same = new Set(all.map(value)).size === 1, i = field(el, text, same ? n(value(b)) : "", v => {
      if (v !== "" && isFinite(+v)) for (const q of all) put(q, Math.max(min, Math.min(max, +v)));
      showBox();
    }, "number");
    i.min = min; i.max = max; if (!same) i.placeholder = "differs";
  };
  field(el, "Colour", b.color, v => { for (const q of all) q.color = v; showBox() }, "color");
  number("Reach (m)", lampReach, 1, 200, (q, v) => q.size.fill(v));
  number("Strength (0 to 8)", q => q.intensity, 0, 8, (q, v) => q.intensity = v);
  ["X", "Height", "Z"].forEach((t, i) => field(el, t, n(b.position[i]), v => { b.position[i] = +v; showBox() }, "number"));
  if (y !== null) field(el, "Above ground (m)", n(b.position[1] - y), v => { b.position[1] = y + +v; showBox() }, "number");
  const p = document.createElement("p");
  p.textContent = (all.length > 1 ? `Colour, reach and strength go to all ${all.length} lamps selected. ` : "") +
    `Copies keep its settings, and the next new lamp takes them too. ${lamps().length} of ${MOST_LAMPS} lamps used.`;
  el.append(p);
}
