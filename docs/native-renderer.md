# Our own PC renderer: plan

Written 2026-12-08, after tuning the recomp's renderer stopped paying off
(measurements in [render-plan.md](render-plan.md)). Stage 1 passed, recorded
frames match (stages 2 and 3), and our renderer now draws the game live in a
second window (stage 4); the game itself still draws with the recomp's renderer.

**Goal:** draw the game from what it asks the graphics library to do, with PC
graphics calls, with no emulated graphics chip and no copying pictures back into
console memory. Needed for a locked 120 fps and, later, big maps.

## How it fits

```
game code -> library functions -> our recorder -> our draw thread -> Direct3D 11
                                   (state, constants, model and texture data)
```

- **Replace only drawing.** Our versions take over the state and draw functions.
  Presenting, fences, vertical blank and loading stay with the library and the
  emulator, whose command stream then carries almost nothing to draw. This avoids
  rewriting the game's timing, the riskiest part. A related test (the game
  issuing no model draws) kept running.
- **The current renderer stays**, chosen at startup. The game is playable at every
  stage.
- **Direct3D 11 behind a small interface of our own**, so Vulkan or another system
  can replace it later.

## Stages

Each ends in something to look at, and the first two can stop the project cheaply.
Session counts are guesses with AI help.

| # | You get | Work | Sessions |
|---|---|---|---|
| 1 | **A speed answer:** one recorded race frame replayed by a small program of ours, timed | Record a frame's draws, buffers and shader constants at the library; replay with our translated vertex shaders and flat colours | 2 to 4 |
| 2 | That frame as a still picture beside the original | Textures and palettes, pixel shaders, blending, depth, the state the game writes straight into library memory | 5 to 12 |
| 3 | A set of recorded frames from other places matching | Water, shadows and reflections (off-screen passes), other tracks and weather, menus, video | 5 to 15 |
| 4 | The race drawn live by our renderer in a second window | Recorder to draw thread without stalls; data the game rewrites each frame (riders, effects) | 5 to 12 |
| 5 | **Play on our renderer, frame rate measured** | Take over the game window; stop sending draws to the emulator; visibility tests, screen effects | 5 to 15 |
| 6 | Normal play with no visible differences | Whatever play testing finds: crashes, replays, split screen | 10 to 30 |

About 30 to 90 sessions in total. Confidence is low beyond stage 2.

**Nothing in the game gets faster before stage 5.**

## Go or stop

- **After stage 1:** go on if recording and submitting the frame takes under
  about 2 ms of processor time. The emulator takes about 10 ms for the same
  scene. The 2 ms figure is our target, not a measurement.
- **After stage 2:** go on if the picture can be matched without emulating chip
  behaviour that costs the speed back.

## Stage 1 result (2026-12-08): go

One frame of the frozen race scene, recorded in the game and drawn by
`tools\replay.c` at 1920x1440. The replay's shapes match the game's screenshot:
track, hills, quads, riders and the on-screen display.

| | Median | 95th percentile |
|---|---|---|
| Submitting the frame to Direct3D (processor) | 0.70 ms | 1.4 ms |
| Handing the frame over from the game's thread (processor, lower bound) | 0.11 ms | 0.14 to 0.19 ms |
| Graphics card | 0.15 ms | |

The frame: about 1,200 draws, 73,000 triangles, 5 vertex shaders, 4 render
targets, about 60 textures, 150 KB of vertex data rewritten each frame.

What these figures leave out, so the finished renderer will cost more:

- Surfaces are flat tints. Real textures and pixel shaders add mostly graphics
  card time, and some processor time to track texture changes.
- The hand-over timing copies data only. Reading library state and noticing
  rewritten buffers are not in it.
- Draws are not merged, and one frame was replayed repeatedly.

To repeat it:

```powershell
$env:QPR2_CAPTURE = "$PWD\logs\capture\frozen.qpr2"; powershell -ExecutionPolicy Bypass -File tools\bench_race.ps1 -Frozen
```

```powershell
Remove-Item Env:QPR2_CAPTURE; powershell -ExecutionPolicy Bypass -File tools\replay.ps1
```

## Stage 2 so far (2026-12-08): one frame matches closely

The same frozen scene, now with the game's textures and pixel shader setups
(`src\render\texture_format.c`, `src\render\psh_hlsl.c`). Side by side the two
are very hard to tell apart.

| Replay against the game's screenshot | |
|---|---|
| Average difference per colour | 7.5 of 255, no overall tint |
| Pixels more than 24 apart | 8.7% |

What differs is outlines and fine grain. The likely causes are that only the
largest size of each texture is used and the two pictures are scaled
differently; neither is confirmed.

```powershell
py -3 tools\compare_frames.py <game screenshot>.bmp logs\capture\replay.bmp logs\capture\difference.bmp
```

With textures and shaders the replay takes 0.7 to 0.8 ms of processor time
(median, 1.7 ms at the 95th percentile) and 0.2 ms on the graphics card.

Fog, the smaller texture sizes, your replacement textures and quad lists were
added in stage 3 below.

## Stage 3 so far (2026-12-08): other places match

`tools\record_frames.ps1` records frames at chosen times of an automated run,
with the game's own pictures of the same moment, then replays and compares each:

```powershell
powershell -ExecutionPolicy Bypass -File tools\record_frames.ps1 -Name demo -Demo -At "12,40,65,90,115"
```

| Recorded | Average difference per colour (of 255) |
|---|---|
| Intro videos | 0.2 to 8.8 |
| Menus, vehicle and track selection, loading | 5.7 to 10.1 |
| Single race, different camera positions | 2.6 to 5.9 |
| Demo races: day, night, rain, water, three tracks or more | 3.2 to 6.3 |

Processor time to submit those frames: 0.4 to 1.2 ms median, 2.4 ms at the
worst 95th percentile. Side by side, no large object is missing or wrong.

Known gaps:

- One night scene shows a dark angular patch on a far hill that the game does
  not have. Cause not yet found.
- Drawing done with `Begin` and `End` (up to 11 times in a frame) is not
  recorded. It may be why a few small flying bits differ at night; not checked.
- Stencil, cube and volume textures, and the game's filter settings.
- Moving scenes are compared with the nearest saved picture, which may be a
  frame apart.
- Not yet seen: split screen, replays, pause and results screens, other modes
  and the remaining tracks.

## Stage 4 (2026-12-08): the game drawn live

Start the game with `QPR2_LIVE=1` and a second window shows our renderer's
picture of it, while the game's own window carries on as before:

```powershell
$env:QPR2_LIVE = "1"; powershell -ExecutionPolicy Bypass -File recomp\rebuild-and-run.ps1 -Mode Play
```

`QPR2_LIVE_SCALE` sets the drawing size (default 2, that is 1280x960). Closing
the second window stops it; the game goes on.

- `src\render\capture.c` notes down each frame on the game's thread and never
  waits. Model data and textures are sent once, then again only when they change.
- `src\render\live.c` draws them on a thread of its own. If it is still busy, a
  frame is left out.
- `src\render\renderer.c` does the drawing, for the window and for
  `tools\replay.c` alike.

| Measured | |
|---|---|
| Ten pictures from a demo run against the game's | 3.1 to 6.2 of 255 in nine; 11.1 in a rainy one |
| Added to the game's thread | 0.9 ms in the frozen race; at most 1.1 ms median, 1.7 ms at the 95th percentile, 3.6 ms worst in a demo run |
| Drawing a frame, our thread | 0.4 to 1.8 ms median |
| Frozen race frame, window off and on | 9.7 to 9.9 ms, 10.2 to 10.5 ms |

The game gets slower with the window open, as it draws everything twice.

To compare the two pictures during an automated run:

```powershell
powershell -ExecutionPolicy Bypass -File tools\record_frames.ps1 -Name live -Demo -Live -At "40,90,140"
```

Two things that cost time until measured: the game locks some 26 textures every
frame without changing them, and looking over model data at every draw was the
dearest part of recording (now every sixteenth frame). So model data or a texture
rewritten without a lock can be up to that many frames late in our window.

Not done: `Begin` and `End` drawing (up to about 11 times a frame), and one rainy
shot showed small dark patches on the ground that the game does not have (11 of
255), probably the same fault as the patch below. Only automated demo and frozen
races have been run, not a person playing.

## Facts the recorder depends on

- The library keeps a copy of all 192 vertex shader constants at `001A5398`,
  stream strides and buffers at `001A60B8`, and the base vertex in the device
  object.
- A resource's data field is a graphics card address. The processor sees those
  bytes at that address plus `0x80000000`.
- The game frees a shader's source after creating it, so it has to be copied
  during the create call.
- Fog on and type are at `001A5268` and `001A526C`, then start, end and density.
  The game leaves the type at none, so the vertex shader's fog output is the
  strength itself.
- Texture stage settings (edge repeat among them) are at `001A2EA0`, 32 words a
  stage. Alpha test, blending and colour write are at `001A51E0` onward, and the
  blend operation at `001A5220`. The game writes some of these directly, so they
  are read at each draw. The scene's ground shadow is a subtracting blend.

## What this should give, and what it will not

Estimates until stage 5 measures them:

- Drawing at a few hundred draws a frame should stop being the limit.
- The game's own thread then sets the pace. It took about 4 to 4.5 ms a frame in
  typical race frames, and about 6 to 10 ms in the slowest ones. So typical
  frames would have wide margin at 120 fps, while the worst moments may still
  need work on the game's own code.
- It does not by itself give big maps: those also need our own world drawing and
  collision (see [render-plan.md](render-plan.md)).

## Already in place

| Piece | State |
|---|---|
| The 64 graphics library functions | Named ([symbols/graphics.csv](../symbols/graphics.csv)), hooked, calls counted |
| Vertex shaders | 12 translated and checked against the emulator (`src\render\vsh_hlsl.c`) |
| Model drawing function | Decompiled (`src\decomp\mesh.c`); issues most race draws |
| Drawing into the game's scene | Works (`src\render\world_layer.c`) |
| Repeatable test scene and screenshot comparison | `tools\bench_race.ps1 -Frozen` |
| Pixel shaders, texture formats | The recomp's renderer handles them; usable as reference, or reused |

The recomp toolkit is under the MIT licence. Its `NOTICE` lists some files under
another licence (taken from an emulator); do not copy those. Check it again
before copying anything.

## Risks

- **State outside the function calls.** The game writes 39 library addresses
  directly ([graphics-interface.md](graphics-interface.md)). Missing one shows up
  as a wrong picture.
- **Data changed without notice.** Vertex, texture or palette memory written
  without a lock call would go stale in our copies.
- **Small differences that are slow to find**, such as fog, depth precision,
  texture edges and the order of see-through things.
- **Mixed ordering.** Anything the emulator still draws must appear in the right
  order with ours. Stage 5 moves whole frames over for that reason.

Recorded frames contain game data: they stay in `logs\`, never in the repo.
