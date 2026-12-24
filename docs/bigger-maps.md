# Bigger maps (survey, December 2026)

What limits the size of a map, what was tried, and a plan. Everything "tried" below ran
on the Linux harness (software display, a private build), starting from a copy of
Dunes1 in Single Race. **Nothing was run on Windows.**

## Short answer

- **Size in metres is not the problem.** The game stores positions as floats, and the
  disc's own tracks are already up to about 1.4 x 1.4 km (Forest). A 4 km and an 8 km
  ground raced at 60 fps, with 16 to 64 m between height points.
- **Detail is the problem.** The game has a 48 MB heap, and every ground cell costs
  about 0.5 KB of it. 256 x 256 cells almost fills it; 512 x 512 does not fit.
- **A freeze found on the way is fixed:** new ground smaller than the old world froze
  the race at its start (below).

## Where "256 to 1024 m, 128 x 128 cells" comes from

Only from our own generator. `tools/terrain.py` has `CELLS = 128`, `SIZES`, a
collision tree of exactly 64 x 64 leaves (2 x 2 cells each) and 8 x 8 ground models.
The sculpt tools repeat 128 / 129 (`tools/editor3d.js`, `tools/track_editor.html`).
No game format asks for any of these numbers.

## The disc's tracks, for comparison

| | Dunes | Forest | Glacier | Industrial | Stadium | Swamp |
|---|---|---|---|---|---|---|
| Collision extent x by z (m) | 1109 x 892 | 1437 x 1436 | 1177 x 514 | 1329 x 1432 | about 360 x 550 | 1370 x 1415 |
| Collision triangles | 31k | 24k | 38k | 30k | 15k to 23k | 34k |
| `.kdt` file | 3.0 MB | 2.4 MB | 3.6 MB | 2.9 MB | 1.4 to 2.3 MB | 3.3 MB |
| Placed objects | 436 to 540 | 621 to 663 | 63 to 80 | 263 to 279 | 46 to 197 | 485 to 599 |
| AI line points | 111 to 195 | 113 to 189 | 121 to 201 | 141 to 189 | 25 to 66 | 135 to 136 |
| Lap length along the AI line (km) | 2.1 to 2.7 | 2.2 to 2.7 | 2.2 to 2.8 | 4.0 to 4.9 | 0.7 | 3.5 to 4.3 |
| Draw distance (m, `Tracks.xml`) | 600 to 700 | 600 | 600 | 600 | 600 | 450 |

They work because they are coarse (about 30,000 collision triangles over a square
kilometre) and only draw what is within 450 to 700 m.

## Hard limits (need code to lift)

| Limit | Value | Where | What happens past it |
|---|---|---|---|
| Guest heap | 48 MB of the console's 64 MB | runtime, `xbox_memory_layout.c` | `xbox_HeapAlloc: out of memory`, black screen |
| Objects in the world grid | 1024; **4400 since 1.0.14 test 11** | grid made at `0x000A0FAE` (`push 0x400`), taken at `0x00071900` | the free list is popped without a check: the game goes on with address 0 (seen in its own code, run by itself) |
| Things to draw | 1000; **4200 since test 11** | list made by `0x000EEC10`, called at `0x0001588A` | objects left out of the race: the "about 900" of older versions |
| Triangles of solid objects | **90,000 in the Studio; in the game as many as leave 18 MB free** (at most 130,000) | counted at `0x000F9FF0` | about 110 bytes of the guest heap each; past it an object is drawn but not solid |
| Occupied grid cells | the smaller of the cell count and 1024 | `0x00071530` | the same, by reading (`0x00071380`) |
| Box search | 128 tree leaves | `0x001DAF08`, `0x000D2C80` | ground left out of the answer (now logged; not seen) |

The **world grid** (`0x001DA004`) was not known before. It is built from the collision
file's root box, with cells of about 30 x 30 m (120 x 60 in one game mode;
an object is only in the cell its middle is in, so parts more than some 30 m from there are driven through: seen
2026-12-23 with a boardwalk of 150 m), and the
physics step uses it to pair objects (`0x000709B0`). Dunes1 has a 36 x 29 grid with 626
objects in it, so a bigger map with proportionally more trees meets 1024 quickly. A
4 km map is 136 x 136 cells, an 8 km one 273 x 273; both ran. Both limits are raised by
`src/decomp/object_room.c`; see "4000 objects" below.

**More guest memory is not a switch.** `xbox_SetTotalRam(128 MB)` (tried in a private
build) logs `contiguous window at 0x80000000 ... failed` at boot and the game exits.
The runtime's address layout would need work first, and code or GPU paths that assume
26-bit addresses would need checking.

## Soft limits (our own code or settings)

| Limit | Now | Note |
|---|---|---|
| Ground size and cell count | 256 / 512 / 1024 m, 128 cells | constants, see above |
| Draw distance | a `Tracks.xml` value per track | fog start and end are fractions of it; the camera far plane was not traced |
| Distant mountains | ring at 0.78 x size | beyond the draw distance on a large map, so invisible |
| Editor 3D view far plane | 6000 m | `editor3d.js`; clips a map of 4 km or more seen whole |
| Collision tree depth | 64 x 64 leaves | the game walks any depth; box search and line test are recursive |
| Float precision | 0.5 mm at 4 km, 2 mm at 16 km | no concern below about 16 km (arithmetic, not tried) |
| AI line points | no count limit seen | records have up to 4 links each way |

Not investigated: the checkpoint count limit, the `.nin` / `.viz` visibility files,
texture streaming, respawn and out-of-bounds rules.

## Experiments

Made with the Studio's own functions, with `SIZES` (and for more cells `CELLS`) raised
in a throwaway script. Heights flat near the start with 6 m waves further out, two
colour textures, the original objects, route and AI line left in place. "Heap peak" is
out of 49,664 KB.

| Ground | Cells (spacing) | `.kdt` | Ground models | Heap peak | Result |
|---|---|---|---|---|---|
| 1024 m, Studio placement | 128 (8 m) | 3.2 MB | 5.7 MB | 39.5 MB | raced, 60 fps |
| 4096 m | 128 (32 m) | 3.2 MB | 5.7 MB | 39.5 MB | raced, 60 fps |
| 8192 m, draw distance 4000 | 128 (64 m) | 3.2 MB | 5.7 MB | 39.5 MB | raced, 60 fps; one frame showed the ground partly missing under the quad (not looked into) |
| 4096 m | 256 (16 m) | 12 MB | 23 MB | 48.4 MB | raced, 60 fps, 1.2 MB to spare |
| 1024 m | 512 (2 m) | 48 MB | 92 MB | | **out of memory** asking for 48.8 MB (the `.kdt`) |
| 512 m, Studio placement | 128 (4 m) | 3.2 MB | 5.7 MB | 39.5 MB | froze; races with the fix below |
| 256 m and 1024 m centred on the start | 128 | 3.2 MB | 5.7 MB | | froze; race with the fix |
| 1024 m centred on the start | 256 | 12 MB | 23 MB | 48.4 MB | froze (not run again since the fix) |

The quads were driven only for seconds, within about 600 m of the start. Far corners,
edges, long rays across the map and computer riders over a long route were not tested.

### The freeze (fixed)

The race loaded, then no frame followed: the first physics step never finished. It
hit the Studio's default 512 m ground on a Dunes1 copy, and 256 m and 1024 m placed
on the start.

**Cause.** The game makes its world grid from the collision file's outer box, and new
ground shrinks that box to the ground. The old track's objects stay where they were,
so many end up outside the grid. Shown with the Studio's 512 m map (204 of 514
objects outside), one change at a time:

| Change | Result |
|---|---|
| none | freezes |
| AI line points moved inside the ground | freezes |
| checkpoints and respawns moved inside | freezes |
| outside objects removed | races |
| only those with a solid surface (`.ink`, 82) removed | freezes |
| only those without one (122: plants, fences, signs) removed | races |
| **nothing moved, only the outer box enlarged to hold every object** | **races** |

All 19 disc tracks keep every object inside their box. Why an object outside the grid
stops the step, and why only those without a solid surface, was not known; see "The freeze off the map" below.

**Fix (Studio).** Every Save grows the collision file's outer box sideways to hold
every placed object (`track_data.cover`, `track_editor.cover_objects`), with 30 m to
spare. Nothing is moved or removed. It also covers an object dragged far outside an
original track. **A custom track that already freezes is repaired by opening it and
pressing Save once**; a pack already shared has to be saved and packed again.

After the fix these raced at the same time on the Linux harness: 256 m, 512 m,
1024 m (both placements), 4096 m, and an already frozen 512 m map saved once. Not
tried: Windows, other tracks than Dunes1, other modes than Single Race.

## Physics and riders

Physics runs on floats and a fixed step, so size alone changes nothing. What changes:

- The grid above: it must hold every object (the freeze above).
- New ground has walls around its edge; below the ground there is nothing.
- Computer riders follow the `.aid` line wherever it goes. A long circuit needs a
  longer line (points about 16 m apart on the disc), drawn or generated in the Studio.
- Lap times for riders and arcade timers in `Tracks.xml` assume the old length.

## The Studio

- Grid size is hard-coded in three files; the brushes and the ground mesh in the 3D
  view work on the whole grid. Speed at 256 or 512 cells was **not measured**.
- `terrain.collision` takes `max(heights)` and `min(heights)` inside its per-cell
  loops. At 512 cells the script did not finish in 10 minutes; computing them once it
  took 25 s for the whole save.
- File sizes by cells 128 / 256 / 512: `terrain.json` 0.35 / 1.4 / 5.5 MB; ground
  models 5.7 / 23 / 92 MB (every triangle has its own three vertices); collision
  3.2 / 12 / 48 MB. A shared track pack grows the same way.

## Recommended design

**Do not try to push a huge detailed map through the console's formats.** Use two
stages.

1. **Now, with the game's formats:** allow 2 km and 4 km at 128 cells (16 and 32 m
   spacing). That is open, rolling country, not tight motocross detail.
2. **For "huge and detailed":** keep the ground in PC memory, as `own_ground.c`
   already does for collision. The game's `.kdt` then holds only the edge walls (which
   also size the world grid), physics asks our height grid, and our renderer draws the
   ground in chunks with less detail far away. The heap no longer limits it.

Alternative to 2: give the guest 128 MB and keep the game's formats. Less code of our
own, but it only buys about four times the detail, and the runtime work is uncertain.

## Plan

Cost: S = a small change and a test run; M = several changes and new tests; L = a
project of its own.

| # | Step | Cost | Risk |
|---|---|---|---|
| 1 | Freeze on small ground: **done** (Studio side) | | tracks saved before the fix need one Save |
| 2 | `terrain.collision`: heights' max and min once; indexed ground meshes (about 4 x smaller) | S to M | the game's model reader must accept shared vertices (the disc's models are indexed) |
| 3 | Offer 2 km and 4 km: `SIZES`, the page, checker, draw distance default, editor far plane | S | coarse ground; far corners untested |
| 4 | Raise the two grid limits with a hook on `0x00071530` and its caller | S | memory per object; test with thousands of objects |
| 5 | Measure the editor at 256 cells; redraw only the chunk under the brush | M | |
| 6 | Native ground: height grid with a surface per cell, line test that steps along the line, checked against the original's answers | M to L | physics feel (now one surface per grid, and line tests visit the whole bounding rectangle) |
| 7 | Native ground drawing with the game's textures, fog, light and shadows, in chunks with levels of detail, on both renderers | L | matching the look; shadows on our ground are not there today |
| 8 | Riders and races at that scale: generated AI lines, checkpoints, times, respawns | M | unexplored limits |

## Blank maps and tiled ground (December 2026)

The direction chosen: very large maps with 2 m detail, the ground a grid of tiles in
PC memory, only the tiles near the camera drawn finely. Everything "tried" below ran
on the Linux harness (virtual display, software drawing, a private build). The changed
C files pass a syntax check with the Windows compiler; **nothing was run on Windows.**

### Done: blank maps

**Make a new track > Start from > Blank map** (race or freestyle; 256, 512 or 1024 m,
or one of the large maps below; any of the seven skies): flat ground of your own, a start grid, ten checkpoints and a
driving line on an oval loop painted as a dirt road. No scenery, objects, water,
weather or mountains (`tools/blank_map.py`). The settings and textures come from
Dunes1; its visibility culling is off and its camera boxes and bird places are moved
far underneath. The result is an ordinary custom track, so every Studio tool works on it.

**The beach seen outside new ground** was part of the original world mesh. World
pieces with extra texture layers (the sea, the surf, the wet sand, river edges) end
their header in texture numbers instead of -1, and the reader skipped them, so "new
ground" never emptied them: 137 of Dunes1's 1133 pieces, and a few on the Forest,
Swamp and Stadium tracks. `track_data.chunks` and `patches` now find them. A track
saved earlier loses them on its next Save.

### Large maps: tiled ground

A blank map of **2, 4 or 8 km** is made entirely by the Studio (`tools/tiled.py`): it
writes `files\ground.tiles` (rolling country, flat round the loop, 2 m between heights),
moves the Studio's own ground models far underneath and leaves the game's collision
file with only the edge walls, which still give the game the size of its world. The
start, ten checkpoints and the driving line are those of a 1 km blank map, in the
middle. Making an 8 km map takes about 10 s and 51 MB. Physics (`src/render/ground_grid.c`) reads a
tile the first time it is asked about it, and line tests walk the cells under the line
instead of the whole rectangle around it. The Vulkan renderer draws it as described
under "Drawing the tiled ground".

| Map (2 m spacing) | `ground.tiles` | Guest heap peak (of 49,664 KB) | Physics tiles read | Frame rate |
|---|---|---|---|---|
| blank 512 m, game's ground | none | 23.0 MB | none | 60 fps |
| tiled 2048 m | 3 MB | 19.7 MB, later 36.1 MB | 8 (98 KB) | 60 fps |
| tiled 8192 m | 51 MB | 19.7 MB | 9 (110 KB) | 60 fps, worst frame 22 ms in the race |

The later 16 MB on the 2 km run is one request made by the game while loading the
riders' vehicles; which vehicles are drawn is random, and the ground is not part of
it. The guest heap no longer depends on the map's size.

Only the middle of the map was driven: the game puts a quad back on the track once it
is a few hundred metres from the route. The computer riders stayed on the flat loop.

### Large maps in the Studio

- **Sculpt** and **Paint** work on the tiles under the brush (brush up to 300 m). A
  large map is painted with what the game can draw and drive: grass, dirt, loose
  dirt, sand, loose sand, gravel (rock). Undo and redo cover the strokes. Save writes
  only the tiles that changed, in place.
- The 3D view draws every height within two tiles of the point looked at, every 4th to
  six, and the rest of the map from every 8th point, fetched once (`tools/tiled.js`).
  Tiles are fetched as they come into view. The zoom goes out to 14 km. The Map view
  is a picture from the coarse points.
- Objects, start, checkpoints and driving line are placed and moved anywhere on it, and
  **Test in game** works as on other tracks.
- A large map keeps its ground: no blocks, mountains, textures of your own or "back to
  the original ground". **Copy as** copies the tiles; a shared pack carries them.

Tried in the Studio's page in the desktop app's browser (GeForce RTX 5070), 8 km map:
a brush step under 1 ms, a picture of the 3D view about 10 ms close up and 3 ms from
far off, a save of 13 changed tiles with the reload 3 s. Coarse and fine parts of the
3D view can show small gaps where they meet.

### Renderers

Only **Vulkan** draws the tiled ground. The track is chosen in the game, after the
renderer has started, so while any installed track is a large map the launcher starts
Vulkan even if Direct3D 11 is chosen, and says so. If Vulkan will not start (or the
program is started some other way), a warning box appears when the track loads, before
the race. Windows only; neither was run on Windows.

### File format (`ground.tiles`)

Little-endian, metres, y up. Header, 40 bytes: `"QGT1"`, u32 n (cells along a tile,
64 written), u32 tiles along x, u32 tiles along z, f32 x0, f32 z0 (the low corner),
f32 spacing, f32 y0, f32 y_step, u32 0. Then a u32 file offset per tile, rows along x
(0: no tile there). A tile: i16 heights[n+1][n+1] (y = y0 + value x y_step; -32768: no
ground), then u8 surface[n][n] (the game's surface numbers). A tile holds its far edge
too and neighbours store the same numbers there, so there are no seams and a tile can
be read alone. 8 km at 2 m is 4096 tiles of 12.5 KB.

The game looks for `files\ground.tiles` in the chosen custom track.

### Drawing the tiled ground

**How the game draws its own ground** (read off the draws of Dunes1 and of a blank
map, Linux harness): a texture, times a vertex colour, times two, then fog blended by
the distance along the view, from half the draw distance (350 m) to all of it (700 m),
in the colour `4C4C4C`. New ground from the Studio is lit by the game's shader as well:
the track's ambient plus sun x max(normal . (-0.175, 0.827, -0.535), 0), over a colour
the Studio has already shaded. That is why sand on it looked washed out (from 1.0.14 on
that colour is the same all over; a map made before needs saving again). The original
ground is mostly drawn with its light already in the vertex colours.

**What ours does** (`ground_mesh.c`, `vulkan/vk_scenery.inc`):

- One disc texture for each kind of surface: sand (10, 11) `Dunes/DU_sand_smooth`,
  grass (9) `Forest/FO_grass1`, dirt (5, 6) `Swamp/Dry_Mud_track`, anything else
  `Dunes/DU_newRock_plain`. They are read from the disc as the game reads them, so a
  custom track that brings a file of that name changes it. Blended across cell edges.
- No visible repeat: each texture is laid in triangular patches taken from random
  places in it (nothing in it repeats at any map size), and two sizes of noise make
  far ground uneven in tone. Steep ground is textured from the sides too, so it does
  not stretch.
- Light: the ambient and sun colours of the track, read from where the game keeps them
  (`Track_Light`: ambient at `0x001DE7A8`, sun at `0x001DE6A0`; blue, green, red), on smooth
  normals. They do not change in a race. Until 1.0.14 test 5 they were followed from the constants
  of the lit draws (101, 102), but the game multiplies those by the colour of what it draws, and
  puts plain white in 101 for what is not lit: the ground grew brighter and darker with what was in view. Under those of
  Dunes1 flat ground comes out as bright as its texture, which is close to the
  original Dunes sand; a darker or brighter track light darkens or brightens it as it
  does the quads. A shadow, baked or a quad's, takes away the sun's part of it.
- Fog: the game's own start, end and colour for the view.
- Levels of detail: every height within two tiles of the camera's, every 4th to four,
  every 8th to six, every 16th to sixteen, every 32nd beyond. They go over into each other
  without a step; see "Levels without steps" below.

Beyond the fog's end the ground is one dark grey, as the game's own would be: on open
country it shows as a dull band under the sky if ground reaches that far.

| Map (2 m spacing), with the drawing above | Guest heap peak | Frame rate in the race |
|---|---|---|
| tiled 2048 m | 19.7 MB of 48 | 59.4 to 60 fps, worst frame 36 ms |
| tiled 8192 m | 19.7 MB of 48 | 59.2 to 60 fps, worst frame 32 ms |

Frame rates are software drawing on the harness, at 640x480; not a real graphics card.
Rebuilding the mesh when the camera enters a new tile (328,704 vertices) took
10 to 30 ms (median 13), on the drawing thread; the textures add about 8 MB of
graphics memory.

Seen and not explained: one far rider drawn solid black in one frame of one run.
The flyover before the race can pass under a hill on a tiled map (it is laid for
flat ground).

### Stage plan

| # | Stage | State |
|---|---|---|
| 1 | Blank map | done |
| 2 | Tiled physics ground, file format | prototype done |
| 3 | Renderer: textures, light, fog, joined levels of detail | done for Vulkan; see below |
| 4 | Studio: create a tiled map, edit it tile by tile, paint, place objects on it | done |
| 5 | Races across it: draw a long route, driving line and checkpoints following the hills; respawns; lap times | not started |
| 6 | Objects at scale: the limits of the world grid and the draw list (above) | done, to 4000; objects are not kept per tile |

### Renderer work remaining

- **Direct3D 11.** Our Direct3D 11 renderer (`renderer.c`, the launcher's "Direct3D 11")
  draws no ground of ours at all, so a large map is run on Vulkan instead (above).
  The older renderer (`world_layer.c`) draws it in flat colours by surface, without
  textures or fog; it was not run.
- Shadows of quads and riders: the game's own do not show on our ground, since
  it makes them from the track's surfaces. Ours are drawn in their place, and
  hills and objects cast their own (track-format.md, "Cast shadows"), checked in
  tests only since they became a shadow map (`tools/test_quad_shadows.py`).
- One buffer per tile, culled to the view. The near ground is rebuilt whole when the
  camera enters another tile, but on a thread of its own (`maker` in `scenery.c`), and
  put on the card 6 MB a picture while the old one is still drawn (`bring_ground`), so
  no picture waits for it.
- Levels of detail change as a step: morphing.
- Dust and spray on our ground: not looked at.
- Which textures a large map uses cannot be chosen: one for each kind of surface.

## Looking at it again

`QPR2_WORLD_DEBUG=1` logs each track's collision (triangles, nodes, extent), where the
line tests start (every five seconds) and any box search that hit 128 leaves
(`src/decomp/recomp_glue.c`). With the variable unset nothing changes.

## The camera for the drawn ground

The camera is c96 to c99 of the first unlit draw after the sky that holds a camera-like matrix, whether or not
its shader reads them. Lit draws are riders and quads, placed by their own
model matrix: far from the objects of a track the rider is drawn first, and taking that matrix turned the ground
upside down with the quad (beta9, 8 km map). Facing away from the course far out, nothing solid of the game's
follows the sky; only see-through effects do, so the ground is placed just before the first of them.

Reported after that (beta10, 8 km map, a fast quad): the ground vanishes in the air and is back on landing. Not
reproduced on the test harness, where every view had a draw with the camera, airborne ones included. Two ways the
code could do it are closed (`ground_camera.h`): the sky is the camera turned about the vertical by an angle of its
own (3.458 rad on the test map, learnt from the good draws), so it now refuses a draw that faces another way (a
quad's matrix left in the constants), and a view with no usable draw is placed from the
sky's directions and the camera's last travel, for up to 5 s. The game's log says when either happens:
`[WORLD] a draw that does not look the way the sky does` and `[WORLD] no draw gave the camera`.

Reported again (beta12): far out, in the air, the ground no longer vanishes but stops moving until landing; once the
on-screen display vanished too, and came back. **Not reproduced** (2026-12-16, Linux, a freestyle map whose start
drops off the ground 2.5 km out): for about 2500 views of the fall a draw gave a camera that followed it, so a long
fall alone does not do it. Not tried: a jump off a ramp that lands, the Windows build. Two paths that could explain
it, neither shown to happen: a draw accepted with a camera left over from before the take-off (the ground would
stand still), and `scenery_view_end` drawing the ground after the display (it would cover it). Next: the game's log
from a session where it happens, saved before the game is started again.

**Found and fixed (2026-12-16).** The user's log from a session with several freezes: at least 301 views with no draw
carrying the camera, none refused. So the freeze was the fallback, which carried on in a straight line from the last
two good views (and stood still when they were alike). The game's camera object (the one `Camera_ModeStep`, `0x7EC80`,
is called on) keeps its world position at `+0x78`, matching the matrices of its draws to millimetres. A view without
a camera is now placed at the last good place plus how far that object has moved since, with the sky's directions, and
for as long as it takes (`ground_camera.c`, `Cameras_Read` in `decomp\trace.c`).

Tested (Linux, every good draw hidden on purpose for 6000 views): within 0.65 m of the drawn camera, apart from one
single view at what looked like a camera cut, and a few metres while falling very fast. Not tried: split screen, a
ramp jump, Windows.

**Still open (2026-12-16, beta13).** The user, at 100 to 150 mph with a modified quad, saw what looked like a second
map, and the ground vanishing. Their log shows 14% or so of views without a camera in the draws, but nothing about
what was on screen. A minute of flat-out driving on the same map with the standard quad (Linux) did not show it. The
log now records it: `[WORLD] the ground's camera jumped ...` (where from, and how far from the game's camera),
`[WORLD] ground not placed ...`, and every 600 views how many came from a draw, the game's camera, or were held.
One known weak point, not shown to be the cause: a draw is not compared with the game's camera before it is believed
(only the sky's direction, and in some cases the last place). Fixed since: see "The second map" below.

**The speedometer vanishing: found and fixed (2026-12-16, beta14).** The game draws its display depth-tested,
see-through, so ours took it for an effect and, in a view where no draw had brought the camera (in the air), waited
and painted the ground at the end of the view, over the display and the effects. The ground now goes in at the first
see-through draw in every view. Reproduced on Linux by hiding the camera from the ground. The user's log of that
session: camera within about 1 m of the game's throughout, four jumps, all cuts; and in a test the stand-in camera
projected exactly as the draws' own. Whether the "second terrain" the user saw in big jumps is the same fault is
not known: it was not reproduced.

**The ground gone in big jumps: found and fixed (2026-12-23).** When draws disagree with the game's camera for a while, the ground
follows the draws, for a second view we do not know of. In a long jump over empty country the first thing drawn is the vehicle's own smoke or trail,
view after view, and its place moves as another camera's would: the ground went as far off as the vehicle was from the middle of the map, until it
landed. Another camera is now believed only while the game's own stands still, and when the draw's place is nowhere near them
(`src/render/ground_camera.c`; `tools/ground_camera_test.c` has the case).

**Edge walls and Flatten (2026-12-16).** A large map's ground ranges from -512 to 512 m, and its edge walls ran
only from -80 to 120 m. They now run from -600 to 700 m; a map saved before gets them at its next Save. Flatten
used to stop a few centimetres short of the level (more at the brush's edge); it now ends exactly on it out to 0.7
of the brush and blends from there.

**Starts, gates and respawns go with the ground (2026-12-16).** The game puts a rider back at a respawn box's own
height, so one left under raised ground drops the quad through it (seen in a test race: put back at a respawn under
a slope, it fell without end). Sculpting in the Studio now moves start positions, the start line, checkpoints,
respawns and driving line points by as much as the ground under them, and Save puts any that are more than half a
metre under the ground back on it.

**Snow, mud and tarmac (2026-12-16).** A large map had six paints. It now also has Snow (surface type 16), Mud (13)
and Tarmac (2), each with a game texture, and they drive as those types do on the original tracks. Our renderer
draws seven pictures: the ground mesh carries snow, mud and tarmac in the vertex fields that were padding.

**Trails (2026-12-16).** The original tracks' ground is a modelled mesh whose pictures are laid along the course;
a tiled ground holds only a surface per 2 m cell, so its paint runs one way everywhere. A large map can now have
trails: lines of points (Studio, Road tool), curved through (tools/roads.py), saved as `ground.roads` beside the
tiles. The pixel shader finds the trail pieces near a pixel and lays their picture along them, twice as long as
wide, over the painted ground: no geometry, so nothing to sink into the ground or flicker at a distance, and the
ground's shape is left to the sculpting brushes. The collision records of cells under the middle 85 % of a trail's
width carry its surface type (src/render/roads.c).

**Point widths, the race route and scattering (2026-12-16).** A trail point can have its own width; the game reads the
new `ground.roads` form ("QRD2", a width at each end of a piece) and still the old one. One trail of a race map can be
its route: a closed loop from which the Studio places the start line and grid, checkpoints about every 100 m, respawns
and the computer riders' line (tools/course.js), again after each change to the trail. The Scatter brush places chosen
models at random with a minimum spacing, turn and size, keeping trails clear; at most 4000 objects a map since 1.0.14 test 11, 900 before (see track-format.md).

**Shaping tools (2026-12-16).** Sculpt, then Slope: two clicks and two heights give an even grade with a width and
a soft edge. Road, with a trail point chosen: the ground under the trail is levelled side to side, bumps shorter than
about 40 m taken out, optionally raised or dug, banked in corners (full below 40 m radius) and given berms on the
outside (tools/shape.js). Race boxes, and objects standing within 1 m of the ground, move with it. One undo step.

**Shaping part of a trail (2026-12-22).** Shape the ground now changes only a part: around the point in hand (from the
point before to the one after), a stretch (Shift+click a second point; on a route it may run over the start), or the
whole trail. The shaping comes in and goes out over "Blend the ends", and the rest of the trail and other trails keep
their ground, also inside the soft edge. "Keep jumps and bumps" adds raise, bank and berms to the ground as it is
instead of levelling it. "Replace my last try" takes the last press back first when it was for the same part. Moving
trail points does not move ground already shaped. Checked by tools/test_trail_shape.py and in a browser with a
made-up map; not in the game.

**Jump stamps (2026-12-16).** Sculpt, then Jump: kicker, tabletop, double or whoops, with height, length and width,
pressed and dragged the way it is ridden. The height is added to the ground (tools/shape.js); one undo step.

**Far view (2026-12-16).** The large-map ground was drawn 6 tiles (768 m) out whatever the fog. It now reaches
where the view's fog ends (the track's draw distance and the View distance setting), to 40 tiles (5 km), with two
coarser levels: every 16th height past 768 m, every 32nd past 2 km. Split screen stays at 6 tiles.

**Split screen (2026-12-16).** One ground was kept for the whole screen. In a two-player race with the players
apart, the second view was drawn with none (reproduced in the Linux harness), and each frame rebuilt it. Each part
of the screen now has its own, rebuilt only when its own camera changes tile.

**The second map (2026-12-22, test 11).** Found by reading, and made to happen in a test, not in a race. The ground takes
its camera from the first draws of a view. An object that is not turned or resized, drawn first after the sky, has just
the camera's directions, but its matrix also holds its place on the map: the ground was then drawn moved by that much, for
as long as such an object came first. That is a second map beside the first, or no ground at all. What is in view, and so
what comes first, changes most at speed and in jumps. Every draw is now held against where the game's own camera is
(`GroundCamera_Accepts`), which is recorded with each frame and moved between frames like everything else
(`CAPTURE_CAMERAS`, `blend_cameras`). Before, the stand-in camera used without a good draw was read while the game was
moving it, in steps of 60 a second. A camera we do not know is believed once it has moved 3 m against the known ones.
Tests: `ground_camera_test.c` (things come first at 150 mph, cuts, an unknown camera), `smooth_test.c` (cameras between
frames within 1 mm). The log still says `[WORLD] ground not placed ...`, now with the distance from the game's camera.

**Shaking ground and a jumping sun (2026-12-22).** Reported with a quad of 100 to 180 mph far from the middle of a large
map. Found by driving such a quad on that map and noting what the smoothing took for the camera:

- *The wrong camera* (most of it). The pictures between the game's frames need the camera, and it was guessed: the matrix
  most draws share. The ground of a large map is not among the game's draws, so with little in view the player's own quad
  won, in 67 of 431 and 78 of 433 frames of two drives, now and then for one frame. Sky, ground and sun were then moved as if they
  hung on that quad: 0.6 m off at 100 mph and 1.35 m at 150 in the test. The game's own matrix is now recorded
  (`note_eye` in `src/render/capture.c`) and used (`find_cameras` in `src/render/smooth.c`); it was that of some draw to
  the last bit in every frame of the race. On a small map (the ground is the game's draws) the guess was always right.
- *The ground placed two ways.* In the user's log 535 of 600 views at speed were placed by the game's camera object instead of
  a draw. By the end of a frame that object is a step ahead (1.3 m at 180 mph), so each change between the two moved the
  ground. The place the game draws from (`0x1DE75C`) is now noted with the matrix, and both agree to the millimetre.
- *The sun's own trembling.* It hangs 0.54 m before the camera, at places on the track. A float there has steps of 0.25 mm
  from 2 km out and 0.5 mm from 4 km: a pixel or two, others in each frame. The way to it and the size of its cards
  are now the mean of the frames before, and it is hung 2.5 m away (`steady_cards` in `src/render/smooth.c`).

Tests: "on ground of ours" and the sun far out in `smooth_test.c`.

**Levels without steps (2026-12-22, test 11).** Each corner of the ground also holds its height, light and surfaces on the
next coarser level, and goes over to them with its distance from the camera, along x or z, whichever is more. A tile has
gone over wholly before it can change level, and has not begun where it touches a finer one, so nothing steps and nothing
parts (`FADE` in `ground_mesh.c`, `ground_code` in `vk_scenery.inc`). The full detail reaches two tiles instead of one.
Corners are shared between triangles now: with 16 tiles drawn, 246,000 triangles in 11 MB, where it was 111,000 in 27 MB,
and a new mesh takes 7 to 12 ms instead of 15 to 29 (this container's processor). `ground_test.c` checks for gaps at nine
places in a tile and that crossing a tile's edge moves nothing by 2 mm; `hidden_test.c` compares pictures from 1 cm to
each side of an edge: at most 0.03 % of values change by more than 8 of 255, against up to 1.1 % before. The graphics
card draws about twice the triangles for it; not measured on a real one. The older renderer (`world_layer.c`) shows the
levels without going over; it was not run.

**4000 objects (2026-12-22, test 11).** `src/decomp/object_room.c` gives the game a draw list of 4200 and a world grid of
4400. Tried with the game's own code run by itself, without a race: 4200 things taken and given back, 4300 objects put in an
8 km map's grid and all found again; with the old size the game went on with address 0 at the 1024th. Solid objects also
cost the game's memory, about 110 bytes a triangle, so they stop at 130,000 triangles in all (less since test 16, see below): past it an object is still
drawn, but quads go through it. The Studio counts both, stops the Scatter brush there and says which model costs most.
The log says at the start of a race `[WORLD] ... things to draw ... solid triangles`. Smoothing above 60 fps grows with what
is in view: 991 draws take 0.9 ms a picture, 4091 take 5.5. Not tried: a race with this many.

**Memory left for the riders (2026-12-22, test 16).** 130,000 triangles were too many: they take 14 MB, a race's heap has about
29 MB free without them, and the game asks for one block of 16 MB while it loads the riders' quads. It does not look whether
it got it. On your own maps an object is now made solid only while 18 MB stay free in one piece (`LEFT_FOR_THE_GAME`, measured with
`xbox_HeapRoom`, `patches/xboxrecomp-heap-room.patch`), and the Studio stops at 90,000. The log says what is free after a
map's objects are made. The game keeps those 16 MB from the first race on, so from the second map in a run only 3 MB must stay free (`LEFT_LATER`, when
`xbox_HeapHeld` finds the block): until 1.0.17 all objects of such a map were drawn but not solid. The missing leaves, text and riders of tests 11 to 16 had another cause: the ground's indices, `vulkan.md`.

**The freeze off the map (2026-12-23).** The grid is asked for the square a thing is in (`0x00071670`), each time it moves. For a place
outside, the answer was none, and the caller (`0x00071900`) then forgot the thing's place in the list without taking it out of the square it had been
in. The list later led back into itself and the race step (`0x000709B0`) never ended: caught with a debugger in a race where a
quad was thrown off the map. A place outside now gets the square at the edge nearest to it (`keep_on_the_grid` in `object_room.c`).

What threw it were our boost pads: they took the direction a quad points in (`+0xA0`, 1 long) for its speed, and its speed (`+0x18` -> `+0x60`,
m/s) for the direction, so the push grew with the speed and had no end. All eight riders started on pads were thrown; now they are boosted.
