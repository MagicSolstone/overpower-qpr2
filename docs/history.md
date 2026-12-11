# History: how the renderer came about (2026-12-07 and 08)

Kept for the numbers and reasoning behind the design; none of it is a to-do list. What the project
does now is in [native-renderer.md](native-renderer.md), [vulkan.md](vulkan.md) and the
[roadmap](../ROADMAP.md). This page joins four earlier pages: the feasibility study, the render
plan, the profiling history of the first renderer and the first renderer attempt.

## Feasibility study

Assessed 2026-12-07 on the USA disc. Static analysis only unless noted.

### Verdict

Feasible, and unusually favourable on the graphics side. Replace the game piece
by piece inside the working recomp. Do the graphics boundary and the frame
timing first; a complete decomp is a long-term result, not a prerequisite.

### Size

| Section | Functions | Notes |
|---|---|---|
| `.text` | 7,428 (1.23 MB) | Game and engine, plus the C runtime and Xbox system library code linked into it |
| `D3D`, `D3DX`, `XGRPH` | 739 | Microsoft graphics libraries |
| `DSOUND`, `XMV`, `XPP` | 763 | Microsoft audio, video, USB |

About 69% of `.text` functions are under 128 bytes. The 547 functions over 512
bytes hold nearly half the code. Function counts come from automatic discovery
and are approximate.

### What helps

- **`ATV.exe` on the disc** is the linker output from 2002-12-18. After rebasing,
  the first 64 KB of `.text` aligns 98% with the retail code and `D3D` matches
  byte for byte at the same offsets. It keeps a relocation table (40,911
  entries) that tells pointers from numbers. The recomp's author already uses it.
- **Direct calls can be replaced.** The lifter's `--manual-functions` option
  routes them to hand-written code; the recomp uses it for 10 functions.
- Libraries are identified: XDK 5120 (from the `.XBLD` section of `ATV.exe`).

### What does not

- No symbols, class type names or source file paths survive in either executable.
- The graphics library is `D3D8LTCG`: link-time code generation gives functions
  custom register calling conventions, so each replacement needs its own adapter.

### Graphics boundary

| | |
|---|---|
| Distinct `D3D` functions called from `.text` | 58 |
| Call sites | 578 |
| `.text` functions calling graphics libraries | 189 (81 KB) |
| `D3DX` / `XGRPH` functions called | 3 / 3 |

A simple scan found no game code building graphics-chip commands itself and no
direct access to the library's globals. The scan only recognises constant
command headers and absolute addresses, so treat this as likely, not proven.
Indirect calls into `D3D` were not counted.

XboxRecomp ships a D3D8-to-D3D11 layer (`third_party\xboxrecomp\src\d3d`). It is
described around COM vtable calls, while this game calls the library directly.
Its shader and combiner code may be reusable. Its coverage of what QPR2 needs
has not been checked.

### Rough effort

Low-confidence estimates, in evening sessions with AI help.

| Work | Estimate |
|---|---|
| Name the 58 graphics functions and their arguments | 3-8 sessions |
| First race drawn natively, with visible errors | 20-50 sessions |
| Native drawing matching the original | Several months more |
| Frame timing independent of frame rate | Unknown until the update loop is read |
| Readable source for the whole game | Hundreds of sessions, likely over a year |

### Before committing

The first FPS profile was taken on a build missing the recomp's build-specific
fixes. The repeat on the fixed build (2026-12-07, see
[ROADMAP.md](../ROADMAP.md)) points the same way: graphics emulation is what
misses 60 fps. Native drawing is also the expected route to 120+.

### Order

1. Replay and re-profile the fixed build (done).
2. Name the graphics functions. Needed for any renderer work, and real decomp.
3. Replace one small function with readable C and verify it in game (done).
4. Read the frame update loop and size the timing work.
5. Native renderer behind a switch, so the current one stays available.

## Rendering rework: measurements and plan

Written 2026-12-07. Ryzen 7 5800XT, RTX 5070. Target: a 10 km free-roam map
(taken here as 10 x 10 km), thousands of objects, up to 4 riders in split
screen, high frame rate and detail, Android later if possible.

Frame rate requirement (stated 2026-12-07): locked 120 fps or better with no
noticeable dips, also with more riders on a big map. That is 8.3 ms a frame,
about half of what a crowded race takes now.

### Summary

- Crowded races are limited by the processor, not the graphics card (about 20 to 30%
  busy). Each extra draw costs about 7 to 12 microseconds.
- Today's ordinary pack race is about 1,000 draws. The target is several times
  that, which no amount of tuning the current renderer is likely to reach.
- **Recommendation:** do not rewrite the whole renderer yet. Add our own PC
  renderer for the *world* (ground, scenery, objects) beside the current one.
  Replace the rest of the graphics later, which is also what Android needs.
- A renderer only shows the big world. Driving on it needs the game's collision
  code replaced.

### Measurements

All runs use the game's demo mode (computer riders) or earlier played races, in
the instrumented Benchmark build. To repeat:

```powershell
powershell -ExecutionPolicy Bypass -File tools\bench_race.ps1 -Demo
```

#### Crowded race on Dunes Lagoon, 3x resolution

Frames of 1,000 to 1,299 draws, means per frame:

| | Demo run | Played pack race |
|---|---|---|
| Frame time | 16.5 ms | 17.2 ms |
| Renderer thread (time taken) | 15.0 ms | 16.7 ms |
| Game thread (processor time) | 5.6 ms | 6.2 ms |
| Helper threads (processor time) | 9.3 ms | 10.3 ms |
| Graphics card busy | 27% | 31% |

The demo is a good stand-in for this scene. It is not the same as playing: the
camera is the demo's, and there is no input or HUD.

#### How the cost grows

| Scene | Draws | Frame | Rate |
|---|---|---|---|
| Dunes demo, race average (3x) | 855 | 14.0 ms | 71 fps |
| Played pack race, average (3x) | 1,056 | 16.0 ms | 62 fps |
| Swamp demo (3x) | 3,110 | 34.4 ms | 29 fps |
| Forest demo (1x) | 3,864 | 43.0 ms | 23 fps |

The swamp and forest runs show what several thousand draws does today.
Resolution changes little (Dunes at 1x: 14.7 ms against 16.5 ms at 3x for
1,000 to 1,299 draws). Without the instrumentation the Dunes demo averaged about
81 fps against 74 with it (one run each).

#### The per-draw work

The renderer times about 1 draw in 64. Dunes demo, 1,000 to 1,299 draws:

| Step | ms per frame | Would a renderer fed by the game's calls need it? |
|---|---|---|
| Find the model and check it has not changed | 2.2 | Mostly no: it can watch for buffer locks instead |
| Check it is on screen | 0.6 | No |
| Upload changed models | 1.0 | Yes |
| Change render target, keep console memory in step | 2.6 | Mostly no |
| Look up textures | 0.8 | Partly |
| Check for pending copy-backs | 0.7 | No |
| State and queueing | 0.8 | Yes |
| **Timed per-draw work, as measured in total** | **8.1** | |

The rows come from separate samples, so they add to a little more than that.

About 34% of draws find no matching model and build one, and 22% upload one.

The other half of the renderer thread's time is command decoding, clears,
copy-backs, waiting on the graphics card and the graphics driver. Those timers
overlap, so they are not added up here. Sampling that thread: waiting 27% of the
time; of its working samples, about 20% were in the graphics driver.

The game thread spends most of its time waiting for the renderer. Its top
function by samples (`0x00196CF0`, 22%) is in the graphics library and appears
to be that wait, spinning.

### The three options

| | A. Tune the current renderer | B. Replace the game's graphics calls | C. Our own world renderer beside it |
|---|---|---|---|
| What changes | The recomp's D3D11 renderer | The 64 library functions (and direct state writes) drive PC graphics | We draw ground and objects from PC memory with the game's camera |
| Expected gain | Perhaps 10 to 25% on Dunes | Perhaps 2 to 3 times cheaper draws | Thousands of objects for a few draws; no change to the original tracks |
| Size | 3 to 8 sessions | 40 to 100+ to match the original | 5 to 10 to a large visible world |
| First visible result | Soon | At the very end | In 2 to 4 sessions |
| Helps Android | No | Yes, if written on a portable layer | Yes for the world part |
| Confidence in the gain | Low | Low (not measured) | Medium to high |

- **A** cannot reach the target. The renderer is already heavily tuned, and what
  is left is spread out.
- **B** is the real way to end the emulation, but it still draws one object at a
  time because the game asks that way, so it does not alone give thousands of
  objects.
- **C** sidesteps the per-draw cost for the part that grows with the map. Riders,
  quads, effects, menus and HUD stay as they are.

C is possible because the recomp's renderer now draws into an ordinary colour
and depth buffer (`nv2a_gpu_hardware.inc`), so our draws can share them. Stage 1
(below) shows that this works.

#### Android

The recompiled code is C, and the toolkit says its runtime builds for Linux on
Arm (not tried with this game). The fast renderer is Windows D3D11 only; the
Linux build draws in software at 1 to 2 fps. So Android needs a new renderer
(Vulkan or similar) for everything: that is B. C keeps this open if its drawing
sits behind a small interface of our own. A does not help. Speed on a phone is
unknown.

### What a renderer can and cannot do

It can draw a 10 km world with level of detail, culling, long views and any
amount of texture, all from PC memory. It cannot make the quad touch any of it.

| Also needed for the target | What is known |
|---|---|
| **Collision** | The biggest item. The game's format is 92 bytes per triangle: at the editor's present 8 m spacing, 10 x 10 km is about 290 MB, far over the console's 64 MB. We must replace the code that asks "what is under this point" with our own height map and object shapes. Those functions are not found yet |
| **World loading and streaming** | Track load is around `0x00094A10`, the visible world is read by `0x001047F0`. The original world can stay nearly empty while ours streams |
| **Culling** | The game draws 450 to 700 m ahead (`mDrawDistance`) and has its own hiding data (`.nin`, `.viz`; `0x00031740`). Our world does its own |
| **Memory** | The most graphics memory logged was about 34 MB of 64 MB. Keeping new content in PC memory avoids the limit. The runtime has a 128 MB mode, untried |
| **Cameras** | The game uses camera boxes placed around each track. What it does far outside them is untested |
| **Float precision** | 32-bit positions are 0.5 mm apart at 5 km from the centre and 1 mm at 10 km. With the map centred on zero this should be fine (untested). Far-off flicker from depth precision is the likelier problem |
| **Fixed limits seen** | 64 checkpoints per route (`0x000ABD20`); fixed-size lists for lights, impostors, texture animations and simple shadows; 8 riders per track. Others are likely |
| **Computer riders** | Need their driving data (`.aid`), not decoded |
| **4 riders** | Whether the game's split screen goes to 4 is unknown. Each view repeats the riders and effects, and on original tracks the whole scene: four times 1,000 draws is about 22 fps at today's cost |

So the target splits in two. **Big custom maps** come mainly from C plus
collision. **4-player at high frame rate on the original tracks** needs B.

### Stages

Each ends in something to look at or play, behind a switch. Sizes are sessions
with AI help.

| # | You get | Main work | Size | Confidence |
|---|---|---|---|---|
| 0 | A repeatable race measurement (done) | `bench_race.ps1`, fuller report | Done | |
| 1 | Thousands of test objects standing in a real race, hidden correctly behind hills (done) | Take the camera from the renderer; instanced drawing into its buffers | Done | |
| 2 | A 10 km landscape to the horizon around a custom track (look only) | Terrain with level of detail, fog and depth matching | 3 to 5 | Medium |
| 3 | **Drive anywhere on it** | Find and replace the collision queries; check camera, respawn, boundaries | 8 to 20 | Low to medium |
| 4 | A filled free-roam map you build in the editor | Streaming, object collision, editor for large maps | 8 to 15 | Low to medium |
| 5 | Split screen with more riders on screen | Find the split-screen code and limits | 5 to 30 | Low |
| 6 | Everything drawn by our renderer, original tracks at high frame rate, Android possible | Option B | 40 to 100+ | Low |

Suggested order after stage 1, given the frame rate requirement (not yet
agreed):

1. Prove the quad can ride on ground of our own (the core of stage 3). **Done
   2026-12-07:** quads rode up a test hill that exists only in PC memory. The
   rest of stage 3 remains; see "How the game searches it" in
   [track-format.md](track-format.md).
2. Draw quads and riders with our renderer, an early part of stage 6. One traced
   frame suggests a nearby quad and rider cost roughly 200 draws, shadow
   included, or about 2 ms.
3. Then terrain, the original tracks and effects.

Smaller speed-ups to the current renderer (option A) can be slotted in anywhere,
best aimed at the render target copy-backs and the model checks, the two largest
rows above.

### Speed work on the current renderer (2026-12-07 to 08)

**Fixed: freezes when the model memory filled.** The renderer keeps copies of
models in graphics memory (120 MiB). In a 10 minute demo, once that filled on one
track, picking which model to throw out took up to 58% of the renderer's time and
single frames reached 400 ms. The fix is in `xboxrecomp-renderer.patch`.

| | Before | After |
|---|---|---|
| Model memory shrunk to 64 MiB to force it: frames of 700 to 999 draws | 41.0 ms | 14.4 ms |
| Same runs: worst frame | 1,062 ms | 51 ms |
| Normal 10 minute demo: worst frame in a race | 411 ms | 62 ms |

With memory not full it makes no difference (three runs each, 11.98 against
11.93 ms). One run each for the first three rows.

**Profile-guided build** (`tools\train_pgo.ps1`): about 1 ms (8%) faster in the
frozen crowded scene (about 1,200 draws; three alternating runs each: 11.9 to
12.5 ms against 10.9 to 11.2 ms).

**Smaller:** the check for a one-colour render target now tests 16 pixels at a
time, from 3.1% of the renderer's samples to about 1.3% (too small to see in
frame times).

**Left over:** after the fix a 10 minute demo had 18 hitches over 40 ms and 173
over 25 ms. Most come as runs of consecutive frames when the view gets heavier.
A later 15 minute demo, a 5 minute demo with the test trees and a 4 minute driven
race ran without errors but still had a few single frames of 100 to 620 ms in
which the renderer was not busy. Their cause is unknown (the whole program, or
the PC, may have paused).

Tried with no gain: the renderer's handoff compose, clear preparation, helper
thread count, mesh cache size, skipping the model comparison (an upper bound),
and keeping render target copies queued across report resets. About five target
copies a frame still go back to console memory, costing roughly 1.2 ms of
waiting and 0.6 ms of copying; they are forced by the shadow passes sharing the
main depth buffer and by clears done on the processor.

Still true: a crowded race takes 11 to 20 ms a frame here, so 120 fps is not
reached.

**Fixed: coarse Windows timers outside benchmarks** (2026-12-08). Windows rounds
short waits up to about 15.6 ms unless a program asks for 1 ms. A normal launch
never asked; benchmark runs got 1 ms by accident, because the processor sampler
asks for it. The game now asks at startup (`src\decomp\rates.c`).

| Profiling off, three runs each | Coarse | 1 ms |
|---|---|---|
| Time spent in long frames during the startup screens | 21 s | 7 s |
| Races | no clear difference | |

So this is not shown to help dips while racing. `bench_race.ps1 -Light` switches
the extra profiling off, to measure something closer to a normal launch. One
10 minute demo that way had no unexplained frame over 55 ms and no pause of the
whole PC (watched by a second program), so the 100 to 620 ms frames above may
come with the profiling. One run is not proof.

#### Joining strips (2026-12-08)

The game draws most models as many short triangle strips and changes nothing
between them: in 13 traced demo frames, 55% of all draws followed another strip
that way. The renderer now holds a strip back and appends the next one to it
(`xboxrecomp-renderer.patch`; `RECOMP_PB_JOIN_STRIPS=0` turns it off). In the
frozen crowded scene about six strips become one draw.

| Frozen crowded scene, three alternating runs each | Off | On |
|---|---|---|
| Draws a frame | about 1,200 | about 390 |
| Median frame | 11.0 to 11.4 ms | 9.6 to 10.1 ms |

| 10 minute demo, profiling off | Off (one run) | On (two runs) |
|---|---|---|
| Median race frame | 11.5 ms | 9.6 and 10.3 ms |
| 99th percentile | 23.0 ms | 20.7 and 21.0 ms |
| Frames over 16.7 ms | 3,667 | 2,574 and 2,094 |
| Frames over 25 ms | 230 | 70 and 167 |
| Frames over 40 ms | 3 | 5 and 3 |

Demo races differ from run to run, so the second table is rougher than the first.
Frames far above their neighbours are counted more often with joining on, partly
because the neighbours are now quicker.

Pictures of the frozen scene differ from the unjoined ones no more than two
unjoined runs differ from each other. Demo screenshots of several tracks looked
right, apart from one frame with large translucent wedges around a pole at water
level, taken to be spray at the camera (not confirmed).

The gain is far smaller than the old per-draw cost suggested. With fewer draws,
the largest costs left are waiting for the graphics card and copying render
targets back into console memory. Draw counts from before this change cannot be
compared with later ones.

#### Two things that did not help (2026-12-08)

Both were timed on the frozen crowded scene with temporary switches, three
alternating runs each, and neither was kept.

**Buffer lock waits.** The game thread spends about 8.4 ms of a 9.9 ms frame
waiting for the graphics emulation, most of it inside `D3DPalette_Lock2` and
`D3DVertexBuffer_Lock2`, which wait until the buffer is no longer in use. With
those waits skipped, the game thread waited just as long near the end of the
frame instead and frames were no faster. The renderer sets the pace, so removing
waits from the game's side gains nothing until the renderer is quicker.

**The recomp's switched-off wait skips** (skip overwritten depth writes, skip
read-only depth and full-clear waits, reuse GPU completion). All four on: medians
of 9.55 and 9.64 ms against 9.60 to 9.85 ms off, which is within run-to-run
variation. Pictures were not checked, and they stay off.

The first run after a rebuild was about 1 ms slower in both tests (10.9 to
11.0 ms), so it is left out above.

#### Where the model drawing time goes (2026-12-08)

**Game logic is not the limit.** In live demo races the game thread's own work
(physics, AI, collision and issuing draws) was about 4 to 4.5 ms a frame, against
10 to 11 ms on the graphics emulation thread running beside it.

**One game function issues 97% of the draws** in the frozen crowded scene:
`0x0011B510`, now `MeshPart_Draw` in `src\decomp\mesh.c`. A model part holds a
triangle list and two runs of equal-length strips.

Upper limits, from temporary switches, three alternating runs each. The game is
capped at 120 fps, so 8.33 ms means "at the cap":

| Frozen scene | Frame | Graphics thread |
|---|---|---|
| Normal | 9.8 to 11.5 ms | 9.7 to 11.4 ms |
| Emulator reads the commands but draws nothing at all | 8.33 ms | 1.5 ms |
| Game draws no model parts | 8.33 ms | 4.0 to 4.7 ms |

- Reading the Xbox command stream is cheap: about 1.5 ms.
- Model parts account for roughly 5 to 7 ms of the graphics thread. Skipping
  them also skips the graphics card's work, so this is more than any replacement
  could save.
- About 4 ms remains without them: clears, copy-backs, effects and the HUD.

Within the per-draw work no single step stands out. Comparing each model's data
with the cached copy, for instance, is only about 0.3 ms.

**Handing each part over as one draw did not help** and was removed. It gave the
same triangles in the same order, but the draw count stayed near 390 (most parts
hold only one kind of group, which strip joining already covered), and timings
overlapped. It did show that many submitted triangles are empty: about 95,000 a
frame, of which about 72,000 have any area (joining strips adds a few thousand of
the empty ones; the rest are in the game's own strips).

Timings of the frozen scene fell into two groups on this day, about 9.5 and
11.2 ms, for the same build and settings. The cause is unknown, so differences
smaller than that need many alternating runs.

#### What a model draw costs, and copy-backs (2026-12-08)

**A "keep models on the graphics card" path is not needed: the recomp's renderer
already does it.** In the frozen scene it found 99% of models already uploaded.
Its own sampled timers, per frame at about 390 draws (overlapping, so they do not
add up exactly):

| Step | ms per frame |
|---|---|
| Change render target (includes copy-back waits) | 1.35 |
| Submit the queued draws to Direct3D | 1.6 |
| Find the model and check it | 0.55 |
| Look up textures | 0.46 |
| Pre-checks, dependency checks, queueing, on-screen test | about 1.2 |

**Copy-backs** of render targets into console memory were about 1.85 ms a frame,
five copies. No page fault showed the game or the renderer reading them.

- A screen clear done on the processor forces a full synchronisation once a
  frame. `RECOMP_GPU_CLEAR_PREPARE=1` (with `RECOMP_GPU_READONLY_DEPTH=1` and
  `RECOMP_GPU_MIRRORED_DEPTH_CLEAR=1`) removed that, but the copies still
  happened and frames were no faster. Left off.
- Dropping the copies with a temporary switch made frames slower (10.5 to
  12.5 ms against 9.6 to 10.1): the renderer fell back to copies it waits for
  directly. So the possible gain is still unmeasured, and getting it means
  changing how the renderer tracks which picture owns which memory.

**Where this leaves the speed work.** No single switch or step in the emulator
gives the missing time. The remaining route is replacing the renderer's tracking
of console memory for the game's few off-screen passes with our own, which is
renderer work of several sessions with a real risk of picture faults.

#### Stage 1: done

`src\render\world_layer.c` draws test trees into a running race. In screenshots
of the Dunes Lagoon demo they stay put as the camera moves, hills, riders and
fences hide them correctly, dust and sun glare draw over them, and menus have
none. To see it, see "Our own objects in a race" in the [developer notes](DEVELOPING.md).

How it works:

- The game draws a frame in this order: shadows (off screen), quads and riders,
  sky, ground and scenery, see-through effects, HUD.
- The camera is the transform of the first solid draw after the sky. In 34
  traced frames it matched the transform of the see-through effects every time.
  "The transform with the most triangles", tried first, often picked a quad.
- We draw once per view, just before the first see-through draw, into the
  renderer's own colour and depth buffers. The renderer hook is in
  `patches\xboxrecomp-renderer.patch`.
- Some demo races (roughly one run in four here) render four views in every
  frame, with different cameras, into the same picture. Our objects are drawn
  into each.

Cost, Dunes demo at 3x, instrumented build:

| Trees | Mean frame time (menus included) | Frames of 700 to 999 draws |
|---|---|---|
| None (two runs) | 12.9 and 12.4 ms | 14.2 and 15.0 ms |
| 10,000 | 12.9 ms | 14.3 ms |
| 100,000 | 12.3 ms | 13.8 ms |

The difference is smaller than the variation between runs. The graphics card was
under 30% busy in all of them. Each tree is 28 triangles with flat colours, so
this says little about detailed, textured models.

The runs with several views per frame are left out of the table. They had about
three times the draws and took up to 35 ms a frame. The swamp, forest and Dunes
measurements above were not checked for it.

An earlier version of this section said only the last view is seen. That is in
doubt: in one traced frame (2026-12-08) the four views' geometry fell mostly in
four different quarters of the screen, which suggests four-player split screen.
No screenshot of such a frame, or record of the screen region of each view, has
been captured, so neither reading is proven. The renderer's own one-frame trace
(`RECOMP_FRAME_TRACE`, with `RECOMP_FRAME_TRACE_METHODS` for the regions) would
settle it the next time one turns up.

Not done yet:

- No culling or level of detail: every tree is sent to the graphics card each
  frame.
- No fog or shadows, and the lighting does not match the game's.
- Same view distance as the game.
- The trees have nothing to collide with. Added ground does (see above).
- A view without a sky draw shows no objects. Other tracks, custom tracks and
  split screen are not tried.
- The test trees keep clear of straight lines between checkpoints, not of the
  actual course, so riders pass through some.

## Profiling history

Measurements of the recomp's own renderer, kept from the old roadmap. They led to our
own renderer ([render-plan.md](#history)); the numbers describe the old path.

### Profiling result (2026-12-07, one race, Benchmark build with PC sampling)

Run `20261207-132101`, with all the recomp's build-specific fixes applied.
Ryzen 7 5800XT, RTX 5070, original resolution. The build is instrumented, so the
normal build may be somewhat faster (not measured).

- 3,810 race frames, about 49 fps on average: 39% on time (17.5 ms or less),
  28% up to 22 ms, 33% slower.

| Per frame (mean) | On time | Over 22 ms |
|---|---|---|
| Frame time | 16.7 ms | 26.0 ms |
| Graphics-chip emulation (`fifo_ms`) | 15.6 ms | 25.5 ms |
| Draw requests | 718 | 1,474 |

- The game thread was about 30% busy in a sampled window, and mostly waiting.
  The graphics-emulation thread was about 78% busy in the same window.
- The recomp and its runtime were at the newest upstream commit.
- The launcher warns that local shader programs are incomplete. This run shows
  no draws on that shader path, so it is unlikely to matter here (unconfirmed).

Where the graphics time goes in race frames of that run:

| Per frame (mean) | On time | Over 22 ms |
|---|---|---|
| Waiting for the graphics card (`completion_map_ms`) | 3.2 ms | 5.5 ms |
| Other timed steps (upload, submit, target, readback) | 3.1 ms | 6.1 ms |
| Not covered by those timers | 9.3 ms | 13.8 ms |
| Waits per frame (`completion_markers`) | 12 | 19 |

Sampling (`tools\profile_game.ps1`, 2026-12-07, one scripted race) shows the
uncovered time is **not** mainly command translation: the command decoder itself
was about 1% of samples. The thread was blocked waiting for the graphics card in
about half of them, mostly in `nv_gpu_sync_completion` (game progress markers)
and `gpu_pending_drain_n` (copying drawn images back). No other function stood
out. The sampler slowed the game from 60 to about 40 fps, so treat the shares as
rough; the unsampled logs put marker waits near 20% of that thread's time.

The recomp's experimental `RECOMP_GPU_COMPLETION_ASYNC=1` (off by default;
launcher: "Release fences without waiting for the GPU") cut marker waits from
about 1,000 to 80 ms per 5 s, but copy-back waits rose from about 280 to 750 ms.
Net saving about 1.5 ms a frame in that scripted race, which was at the 60 fps
cap either way.

Two played races in a pack (2026-12-07, Benchmark mode), switch off then on,
grouped by draw requests per frame:

| Draw requests | Off | On | Off, within 17.5 ms | On, within 17.5 ms |
|---|---|---|---|---|
| 1000–1300 | 56 fps | 59 fps | 50% | 90% |
| 1300–1600 | 48 fps | 55 fps | 9% | 36% |
| 1600 and up | 41 fps (18 frames) | 51 fps | 0% | 4% |

Copy-back waits did not grow in these races (1.0 ms a frame in both). Visual
glitches with the switch on have not been confirmed either way. With it on,
frames of 1,300 draws or more averaged 18.6 ms; the timed steps cover under 5 ms
of that, and the rest is spread per-draw work to be sampled next.

#### Higher resolution (2026-12-07)

The no-wait switch is now on by default. Tried 16:9 fullscreen on a 2560x1440
screen (RTX 5070) with the launcher's internal resolution setting. 5x captures
of the starting grid looked clean; the user found the race sharp and smooth and
the menus blurry (original 2D art, stretched). Same scripted run, Benchmark
mode, frames of 1,300–1,700 draw requests:

| Internal resolution | Average frame | Within 17.5 ms | Copy-back wait |
|---|---|---|---|
| 1x (640x480) | 17.0 ms | 80% | 1.0 ms |
| 3x (1920x1440) | 17.3 ms | 76% | 1.4 ms |
| 5x (3200x2400) | 19.2 ms | 15% | 3.0 ms |

One run each, mostly the grid and track preview, not a pack race, and runs may
have been closed early. A 4K screen was not available. The first launch at a new
resolution compiles shaders and stutters.

Conclusion: rewriting game logic will not fix the dips. The lever is the graphics
path: either optimise the emulation, or replace the game's calls into the Xbox
D3D library with PC graphics calls (see
[docs/feasibility.md](#history)).

### Other things found on the way

### Known constraints

- Flickering dots (reported 2026-12-07 on terrain, wheels and the rider). A
  diagnostic build painted pixels that the graphics card covered but the pixel
  shader rejected: up to 53 per race frame at 640x480, in those places. Fixed in
  `patches\xboxrecomp-renderer.patch`; confirmed gone in play. Mipmaps, added
  first, did not remove them.
- Mipmaps first cost about 12 fps in a busy stretch (46 against 58) because
  textures were recreated on every change. Refilling them removed the gap
  (58 against 58 in the same scripted run).
- Above 60 fps the race runs fast: it steps at 1/refresh rate and rounds short
  frames up to a whole step. Found and measured 2026-12-07; see
  [docs/frame-timing.md](docs/frame-timing.md). A step rate of 120 gave correct
  speed at 120 fps; handling at that rate is untested. It can now be chosen in
  the launcher.
- Split screen: public sources disagree on whether the Xbox original supports 2
  or 4 players. Check the in-game menu with four controllers.
- Map data: the archive unpacks to `recomp\game\ATV\`. It holds `Levels\` and
  files such as `.row`, `.kdt`, `.aid`, `.cam` (19 of each) and `.bog`. Their
  meanings are not yet known.

## The first renderer attempt

Current plan: [native-renderer.md](native-renderer.md). Measurements:
[render-plan.md](#history). This page keeps the earlier attempt and what was
learnt from it.

> **Paused 2026-12-07: most of the stages below already exist.** The recomp's
> renderer (`third_party\xboxrecomp\src\kernel\nv2a_gpu_*`) already does these,
> by default:
>
> - Builds a PC pixel shader for each of the game's materials ("state
>   programs"). In a logged run, 24,481 draws used one and 0 used the general
>   shader.
> - Runs eligible vertex programs on the graphics card.
> - Uses the card's own rasterizer, depth test and blending.
> - Renders above the original resolution, with optional ray-traced shadows.
>
> So stages 2 to 5 would largely rebuild it, and `vsh_hlsl.c` duplicates work it
> already has. What a renderer built on the library calls would still avoid is
> the chip emulation around the drawing: reading the command stream, keeping the
> console's memory up to date with copy-backs, and fence waits. How much of a
> slow frame that is has not been measured well enough to justify the work.
> **Measure that before resuming.**

### Measured 2026-12-07

A played pack race (3x resolution, 120 target) with `tools\measure_race.ps1`:
frames of 1,000 to 1,299 draws averaged 17.2 ms. The renderer thread worked
about 14 ms of that, the graphics card was about 30% busy and the game's own
thread worked about 6 ms.

Sampling that thread on the busy starting view (`tools\profile_game.ps1`, 47 to
66 fps) found no single hot spot. Rough shares of its working time:

| Work | Share |
|---|---|
| Issuing draws, including the graphics driver | about 60% |
| of which checking and re-uploading models | about 15% |
| Keeping the console's memory in step (clears, copy-backs) | about 20% |

The shares overlap and sampling slows the game, so they do not give a reliable
figure for what a rewrite would save.

Started 2026-12-07. Goal: draw the game with PC graphics calls instead of
emulating the Xbox graphics chip, as the route to 4K at 120+ fps and better
lighting. The current renderer stays available behind a switch.

### What the game asks for

Recorded with hooks on the 64 library functions (`src\render\`). To repeat it,
set a report file before starting the game:

```powershell
$env:QPR2_D3D_TRACE = "$PWD\logs\d3d_census.txt"
```

The report holds game-derived values, so keep it out of the repo.

One scripted run: intro video, menus, then a race with the rider left at the
start. 3,300 frames; the per-frame figures are averages over all of them.

| Item | Seen |
|---|---|
| Library functions the game called | 59 of 64 |
| Draws per frame | 568 indexed, 37 plain |
| Primitive types | Triangle lists and strips only |
| Vertex shaders selected | 6 |
| Pixel shaders selected | 15 |
| Texture stages | 4 |
| Vertex streams | Up to 5 at once, split by attribute |
| Vertex buffers locked for rewriting | 81 per frame |
| Vertex shader constant writes | About 1,000 per frame |
| Render target changes | 5 per frame, onto many off-screen surfaces |
| Visibility (pixel count) tests | 1.7 per frame |
| Immediate-mode drawing | Under 1 batch per frame |
| Render states set by GPU command number | 15 commands: blend, alpha test, depth, stencil, colour mask |
| Other | Paletted textures with palettes rewritten in the race; YUV video |

The small number of shaders is the good news: they are the part with no direct
PC equivalent.

#### What the recording does not show

- State the game writes straight into the library's memory instead of calling it
  (see [graphics-interface.md](graphics-interface.md)). Texture filtering and
  wrapping are likely among these. A renderer has to read them at draw time.
- Anything only used in other tracks, weather, crashes, pack racing, replays or
  split screen. Record those before relying on the counts.

### Stages

| # | Stage | Done when |
|---|---|---|
| 1 | Record what the game uses | Done |
| 2 | Translate the shaders to PC shaders | Vertex shaders done; pixel shaders to do |
| 3 | Second window drawing the same geometry with those vertex shaders, flat colours | The track and riders have the right shape and move correctly |
| 4 | Textures, pixel shaders, blending and depth | A race looks nearly the same in both windows |
| 5 | Off-screen targets, visibility tests, menus and video | No visible differences in normal play |
| 6 | Turn off the chip emulator's drawing | Frame times measured against today's |

**Nothing gets faster before stage 6.** Until then both renderers run. The
earlier estimate of 20 to 50 sessions to a first race with errors still stands
and is low confidence.

### Stage 2: shaders

To save the shaders the game creates, set a folder before starting it. The files
are game data and stay in the ignored `logs\` folder.

```powershell
New-Item -ItemType Directory -Force logs\shaders; $env:QPR2_D3D_SHADERS = "$PWD\logs\shaders"
```

One scripted run saved 12 different vertex shaders and 39 different pixel
shaders (more than it selected for drawing).

#### Vertex shaders (done 2026-12-07)

`src\render\vsh_hlsl.c` translates them. All 12 gave the same outputs as the
runtime's interpreter, within 0.1%, over 32,768 random vertices each on an RTX
5070. Dropping one detail on purpose made 5 of them fail, so the test does
catch mistakes.

```powershell
powershell -ExecutionPolicy Bypass -File tools\test_shaders.ps1
```

Not yet checked: that the programs the game hands to the library are exactly
what reaches the chip. Stage 3 will show it.

For drawing, two things remain: the programs output screen pixels, which a PC
vertex shader has to convert back, and they read the viewport from constants 58
and 59, which the library sets itself.

#### Pixel shaders (next)

The 39 use 1 to 8 combiner stages. Textures are nearly all plain 2D; a few use
special texture modes. The runtime's `nv2a_combiner.c` can serve as the test
reference.

### Reuse

The XboxRecomp toolkit (MIT) has translators in
`third_party\xboxrecomp\src\d3d`. **Its vertex translator (`d3d8_vsh.c`) reads
instruction fields from the wrong words**, compared with the interpreter that
runs this game, so it is not used. Its combiner translator (`d3d8_combiners.c`)
is unchecked. Check the toolkit's `LICENSES` folder before copying any of its
code into this repo, as some parts may come from emulators under other licences.
