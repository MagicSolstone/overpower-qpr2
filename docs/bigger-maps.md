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
- **There is a bug today:** some shipped ground sizes hang the race (below). Fix that
  before adding sizes.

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
| Objects in the world grid | 1024 | grid made at `0x000A0FAE` (`push 0x400`), taken at `0x00071900` | the free list is popped without a check: memory corruption (read, not run into) |
| Occupied grid cells | the smaller of the cell count and 1024 | `0x00071530` | the same, by reading (`0x00071380`) |
| Box search | 128 tree leaves | `0x001DAF08`, `0x000D2C80` | ground left out of the answer (now logged; not seen) |

The **world grid** (`0x001DA004`) was not known before. It is built from the collision
file's root box, with cells of about 30 x 30 m (120 x 60 in one game mode), and the
physics step uses it to pair objects (`0x000709B0`). Dunes1 has a 36 x 29 grid with 626
objects in it, so a bigger map with proportionally more trees meets 1024 quickly. A
4 km map is 136 x 136 cells, an 8 km one 273 x 273; both ran. Both limits are one
constant and one comparison in one function, so they are cheap to raise with a hook.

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
| 512 m, Studio placement | 128 (4 m) | 3.2 MB | 5.7 MB | | **hang** (below) |
| 256 m and 1024 m centred on the start | 128 | 3.2 MB | 5.7 MB | | **hang** |
| 1024 m centred on the start | 256 | 12 MB | 23 MB | 48.4 MB | **hang** |

The quads were driven only for seconds, within about 600 m of the start. Far corners,
edges, long rays across the map and computer riders over a long route were not tested.

### The hang

The race loads, then no frame follows: the first physics step never finishes (sampled
in the object-pair pass `0x000709B0`; on one 256 m run, in the guest memory allocator,
which points to memory corruption). Each ground that hung leaves part of Dunes1's
original route and objects outside the new ground; each that covers them raced. That
is a correlation, **the cause is not known**. Ruled out: a cycle in the object lists,
and the grid's record pool running out (enlarging it did not help).

It was seen only on Linux with a private build of the current tree, and not on a
release build or on Windows. "512 m, Studio placement" is the Studio's default size
on a Dunes1 copy, so users can probably meet it.

## Physics and riders

Physics runs on floats and a fixed step, so size alone changes nothing. What changes:

- The grid above: objects outside the collision root box are not in it at all.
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
| 1 | Find and fix the hang. Until then, have the Studio's checker refuse ground that leaves objects, route or AI line outside it | M (checker alone: S) | cause unknown |
| 2 | `terrain.collision`: heights' max and min once; indexed ground meshes (about 4 x smaller) | S to M | the game's model reader must accept shared vertices (the disc's models are indexed) |
| 3 | Offer 2 km and 4 km: `SIZES`, the page, checker, draw distance default, editor far plane | S | coarse ground; far corners untested |
| 4 | Raise the two grid limits with a hook on `0x00071530` and its caller | S | memory per object; test with thousands of objects |
| 5 | Measure the editor at 256 cells; redraw only the chunk under the brush | M | |
| 6 | Native ground: height grid with a surface per cell, line test that steps along the line, checked against the original's answers | M to L | physics feel (now one surface per grid, and line tests visit the whole bounding rectangle) |
| 7 | Native ground drawing with the game's textures, fog, light and shadows, in chunks with levels of detail, on both renderers | L | matching the look; shadows on our ground are not there today |
| 8 | Riders and races at that scale: generated AI lines, checkpoints, times, respawns | M | unexplored limits |

## Looking at it again

`QPR2_WORLD_DEBUG=1` logs each track's collision (triangles, nodes, extent), where the
line tests start (every five seconds) and any box search that hit 128 leaves
(`src/decomp/recomp_glue.c`). With the variable unset nothing changes.
