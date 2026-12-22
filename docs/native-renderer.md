# Our own PC renderer: plan

Written 2026-12-08, after tuning the recomp's renderer stopped paying off
(measurements in [history.md](history.md)). Stage 1 passed, recorded
frames match (stages 2 and 3), and our renderer now draws the game live in a
second window (stage 4). It can now also be the only renderer drawing, in the
game's own window (stage 5, in progress); by default the game still draws with the
recomp's renderer.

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

- A dark patch on a far hill at night, and drawing done with `Begin` and `End`:
  both since fixed (below).
- Stencil, cube and volume textures, and the game's filter settings.
- Moving scenes are compared with the nearest saved picture, which may be a
  frame apart.
- Not yet seen: replays, pause and results screens, other modes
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
| Ten pictures from a demo run against the game's | 2.5 to 6.0 of 255 |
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

Only automated demo and frozen races have been run, not a person playing.

Added since: drawing done corner by corner (`Begin` and `End`), and fixes for the
two kinds of dark patch.

- **Far hills:** a pixel shader with no final stage gets one from the library,
  which adds the fog.
- **Water drops and splashes:** they use the last finished screen as a texture.

## Stage 5 so far (2026-12-08): ours alone, in the game's window

With `QPR2_LIVE_ONLY=1` the recomp's renderer reads each draw and drops it, and
the game's own window shows our picture. Keyboard, resizing and fullscreen stay
with that window. The drawing size follows the launcher's resolution setting
unless `QPR2_LIVE_SCALE` is set. If the window cannot show our picture, the
recomp's renderer draws again.

```powershell
$env:QPR2_LIVE_ONLY = "1"; powershell -ExecutionPolicy Bypass -File recomp\rebuild-and-run.ps1 -Mode Play
```

Our draw thread copies each finished frame into a texture shared with the
window's presenter. Pictures taken of the window during a demo run showed menus
and races, with no second window.

In the game's window at 1920x1440, demo seconds 30 to 158: median 8.3 ms, 99th
percentile 9.0 ms, 26 of 15,335 frames over 10 ms (18 over 16.7 ms, worst 39 ms).

Frame times with the limit at 120 fps (8.3 ms), earlier automated runs with ours
in a second window:

| | Old renderer | Ours only |
|---|---|---|
| Frozen race, median | 10.4 to 11.4 ms | 8.3 ms (95th percentile 8.5) |
| Demo, seconds 30 to 240: frames over 10 ms | 8,067 of 21,156 | 38 of 25,167 |
| Demo, night races after second 270: median | 22 to 28 ms | 8.3 ms |
| Demo, after second 270: frames over 16.7 ms | 2,851 of 2,883 | 9 of 10,785 |

The game's own speed is unchanged (59.9 ticks a second in both). The two demo
runs did not show the same scenes, so compare them as a whole only. Loading
screens run unpaced, as they did before, only faster.

**Visibility tests** (the game counts how many pixels of a shape reach the
screen, for glare): our renderer now does the counting, because the old one
counts nothing while it is not drawing. With both drawing, the two agreed to
within about a pixel on average. On large maps our ground is drawn before the first
test of a frame (`visibility`): the test is itself no reason to draw it, and the sun
used to be counted as seen through hills in some frames and not in others. No flare has yet been seen in a picture with
ours alone.

**Start-up:** our first frame could be ready before the game window, and we then
gave up and left the old renderer drawing (3 of 17 starts). It now waits up to
10 s. Only 4 starts have been run with this fix.

Still to do in stage 5:

- One freeze, unexplained: in one ours-only run the recomp's graphics thread
  stuck in its parallel fill during loading and the game waited on it for good.
  It did not recur in the 20 starts that followed.
- First time only: a new shader pauses the picture while it is built (21 in a
  demo run, the slowest frame 0.27 s). Each is now saved in `qpr2-shaders`
  beside the program and read back after that; in the next run the slowest frame
  was 43 ms, around where a race loads. Those files come from the game's shaders,
  so they are not passed on.
- The recomp's own screenshot dumps show nothing useful in this mode.
- Not yet tried: a person playing, fullscreen, and videos the console shows
  through its overlay hardware, if the game has any.

## Split screen (2026-12-08)

The game draws split screen itself: each player's view goes to a quarter of the
screen, with a clear before it. Ours first let every view spill over the whole
screen and cleared all of it each time, so only the last player was seen. Draws
and clears are now held to the viewport. A four-player Dunes Lagoon race (four
scripted controllers) shows four views, each with its own camera and display;
recorded single-player frames replay unchanged, pixel for pixel. The game is
told about as many controllers as are plugged in when it starts.

Not tried: real second to fourth controllers, two or three players, other
tracks, frame rate above 60 with four views. The recomp's own renderer
(`play.cmd old`) still shows only one view.

## A frame from someone else's map (2026-12-22)

F8 in the game (`Capture_KeepFrame`, `capture.c`) makes the recorder start over, so that the next frame holds every program, texture
and block it uses, and writes it as `logs/frame-<when>.qpr2` with the renderer's own picture beside it as `.bmp`. `tools/replay_vk.c`
draws it again. `[FRAME]` lines in the log count its draws by kind, what the game's own list holds, and the free game memory.
The launcher's Save a report packs the newest one with the log into `logs/report.zip`. Such a file holds parts of the game:
it is for the person who looks into the fault and never belongs in the repository or a download.

Draws that are lost are counted with the reason: `[LIVE] ... draws left out` by the recorder, `[VULKAN] not drawn in the last ...`
by the renderer. No such line means that what is missing was never drawn by the game.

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

- Vertex buffers the game has ever locked may change at any time, so they go with every frame, in 16 MB of room
  (`VERTEX_PASSING`). On maps with many objects, those it only locked to fill them took all of it, and what is made anew
  each frame and drawn last (leaves, text, the cards of riders put back) was left out without a word. Now, once a frame
  asks for more than 4 MB, buffers that did not change are kept on the card, and a block that finds no room goes to the
  kept part. The log says `draws left out for want of room` if any still are (`tools\test_capture_room.py`).

## What this should give, and what it will not

Estimates until stage 5 measures them:

- Drawing at a few hundred draws a frame should stop being the limit.
- The game's own thread then sets the pace. It took about 4 to 4.5 ms a frame in
  typical race frames, and about 6 to 10 ms in the slowest ones. So typical
  frames would have wide margin at 120 fps, while the worst moments may still
  need work on the game's own code.
- It does not by itself give big maps: those also need our own world drawing and
  collision (see [history.md](history.md)).

## Already in place

| Piece | State |
|---|---|
| The 64 graphics library functions | Named ([symbols/graphics.csv](../symbols/graphics.csv)), hooked, calls counted |
| Vertex shaders | 12 translated and checked against the emulator (`src\render\vsh_hlsl.c`) |
| Model drawing function | Decompiled (`src\decomp\mesh.c`); issues most race draws |
| Drawing into the game's scene | Works (`src\render\scenery.c`, drawn by Vulkan and the old renderer) |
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
