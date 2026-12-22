# How a race picture is made, and what is still unknown

Started 2026-12-11, to find out why 120/144 fps flickers the sky and far riders while the game is held at 60
steps a second. Only what has been measured is listed as fact.

## What is known

- The game builds each picture as GPU commands (draws with a vertex stream, vertex-shader constants, textures).
  Our runtime captures them (`CaptureFrame`); `src\render\smooth.c` pairs each draw with one of the game frame
  before, and blends constants (placing matrices) and, for skinned shapes, vertex data.
- Racer world positions change on every game frame at any distance (`QPR2_ANIM_LOG`, see animation-format.md).
- Rider poses are stepped by the animation manager (`0x72450`, `0x209B0`, `0xEBA30`); far riders stepped at half
  rate or not at all in the original. Time is now caught up (`Character_QueryAnimUpdate`).
- At 144 fps the pictures are made at monotonic positions inside each game frame, are shown in order on the
  window's two images, and the blend itself looks steady in saved pictures. The Effects passes are not the cause.
- In a main picture about 4% of draws have no partner (mostly small 3 to 36 vertex pieces), and most skinned shape
  draws have no vertex data to blend ("no data").

## Not known (next experiments)

1. Which draws are the sky: the first draws logged in a race were small objects, not a dome. Find the sky draw
   (large, depth write off, drawn first or last) and log its constants over 60 game frames.
2. Whether a rider's shape vertex data changes every game frame or only when its skeleton steps (the `[SHAPES]`
   line: `still`, `moving`, `same`, `far`, `none`). With `QPR2_SMOOTH_LOG=5` it is printed for 60 game frames of
   every 30 s once a race has more than 300 draws.
3. Whether the game places far riders and the sky from a camera of the previous game frame (one frame behind the
   rest), which the smoother would then blend against the wrong camera.

If 2 or 3 is true, the clean fix is in the game's scene submission (blend the object and camera transforms
before drawing), not in matching draws afterwards.

## The camera: first map (2026-12-11, from the disassembly, not yet checked in a running game)

Found through the strings the game keeps (`recomp\analysis\disasm\strings.json`) and who uses them. Addresses are for
this build only; nothing here is decompiled yet.

| Address | What it seems to be |
|---|---|
| `0x00082760` | Reads `Setup\CameraDirector.xml`: the `PrimaryCamera` and `SecondaryCamera` entries; called from `0x000829F0`, which is called from `0x00015E90` and `0x00016040` |
| `0x0007EBE0` | Camera setup from a settings block (sets `+0xBC`, `+0x38/0x3C`, `+0x40..0x54`, calls `0x0007E350` and `0x0007DAC0`); called once from `0x0009E850`, itself called from `0x000A1D30` (next to the race simulation `0x000A1340`) |
| `0x00105730` | Registers the object with the render system under the name `RenderCamera`, once (flag at `+0x90`) |
| `0x00105770` | Camera object reset (matrix-like fields at `+0x3C..0x58`, `+0x8C`) |
| `0x0007EC80` | A per-frame step of a camera mode: counts a timer at `+0xD0` down, calls virtual functions, switches on the mode at `+0xCC` |
| `0x00086EF0`, `0x000874A0` | Read `CameraType` and `CameraZoom` from a track's camera objects; called from `0x00021E30` |
| `0x00013320` | Builds the track's cameras from `Camera%d`, `mNumCameras`, `mStartCamera` |

Next: find which function writes the camera's world position for the frame (it holds the matrix the game's draws
share), and whether it runs before or after the racers are moved in the same game frame. A one-frame lag would be
constant and harmless; a camera that is sometimes a frame behind would flicker. Cheapest check: hook the camera's
update (`0x0007EC80`) and the racer update (`0x00020970`) and log their order and the camera position each game
frame in a race.

### Why the camera is not hooked yet (2026-12-11)

A function in `functions.def` replaces the lifted one (`sub_<ADDR>` becomes a wrapper to our C), so the original
cannot be called from the hook and its whole body must be rewritten. `0x0007EC80` is 432 bytes of mode logic that
calls virtual functions; rewriting it would not show where the camera's position is written, only that it ran.
What is needed first is a tracing aid that logs a call (order, a few words of its object) without replacing the
function, in the lifter. Until then the camera order can only be inferred from the draws: the player's quad in the
camera's space, game frame by game frame (`[GAMEFRAME]` lines of the frame-pacing log), where a camera that is
sometimes a frame behind shows as a distance that alternates.

### The tracing aid (2026-12-11)

Built: `src\decomp\traces.def` lists `TRACE(address, name)` lines. The pipeline (`apply_function_traces` in
`recomp\tools\qpr2_pipeline.py`, part of `patches\qpr2-recomp.patch`) keeps the lifted body of each, renames it to
`trace_body_<address>` and makes `sub_<address>` a wrapper that calls `qpr2_trace_enter` / `qpr2_trace_leave`
(`src\decomp\trace.c`). With `QPR2_TRACE=1` each call is logged: `[TRACE] #n frame f enter 0007EC80 this <object>:`
followed by 16 words of the object, and our own hooks can add notes (`qpr2_trace_note`; the racer rate hook does).
Adding or changing `traces.def` re-lifts (it is in the lift key of both runners). Traced now: the camera mode step
`0x0007EC80` and the race simulation `0x000A1340`.

First result (Linux test run, software drawing, so only the order is meaningful): in every race update the game
runs `Race_Simulate`, then one `Camera_ModeStep`, then the racers' rate updates, always in that order (4906 of
4906). So the camera step does not run between racers. Not yet known: whether the camera reads the racers'
positions before or after the physics step inside `Race_Simulate`.

### Order inside one race update, and the camera's words (2026-12-11, Linux test, the pre-race flyover)

`traces.def` now also lists the ten parts `Race_Simulate` calls once each. One update, in order: `A0A20`, `33E30`,
`7D7D0`, `709B0`, `33B00`, `33B80`, then **the camera step `7EC80`**, then `AC920`, `9FFB0`, then the racers' rate
updates. `QPR2_TRACE=1` also logs three racers' positions at the start of the update (`sim-start`), at the camera
step (`camera-step`) and at the rate update, and the words of the camera object that the step changes
(`leave 0007EC80 changed: +24 ...`). In this run a racer's position at `camera-step` already differed from
`sim-start` (y 2.363 against 2.356), so the racers are moved before the camera step; the camera is not a frame
behind in order. The camera object's changed words in the flyover: `+24`, `+78`, `+7C`, `+80`, `+84`, `+8C..`:
the camera position is among them. A real race (chase camera) is still to be read.

### The sky was left unblended (2026-12-11) — found

The sky is draw 0 of the main picture: 165 vertices, depth test on with function ALWAYS, no depth write, no blend,
centred on the camera (its matrix is scaled by about 1000). `QPR2_SMOOTH_LOG=5` now prints its matrix rows
(`[SKY] frame ...`) and what the smoother did with it (`[SKY] outcome ...`). In the Linux test run it was left
unblended (`alone`, reason 2: an alike draw existed but "too far") in 54 of 120 frames: its placing, taken from the
matrix's translation, swings by metres when the camera turns, and the pairing allows 1 m. An unblended sky is shown
at the new game frame's state while everything else is in between: the whole sky jumps once per game frame, which
is what was reported at 120 and 144 fps. Fix: when exactly one alike draw exists and the draw has the sky's
signature, it is taken whatever the distance (`partner` in `smooth.c`). After the fix: paired in 118 of 120 frames
(the other two had nothing to pair with). To be confirmed on a real PC; the far riders may have the same cause
(reason 2 for riders when the player is fast), not yet looked at.
Also: "Save a report" now adds the lines of the test logs (`[TRACE] [SKY] [SEQ]` ...) of the newest run in full.

### Riders made the frame seem to have extra cameras (2026-12-11) — found

User report: the sky is steady until other riders come into view; then the sky and the riders flicker. The new
`[VIEWS]` lines (frame-pacing log) show why: with riders in view `find_cameras` found three "cameras" in the main
picture (uses 73, 865 and 70 draws) instead of one. A rider or quad is drawn in many parts that share one matrix, and
that matrix passes the "looks like a camera" test (a rigid motion times the camera). The draws before the first one
with its own camera (the sky among them) take the camera of the next one in the list, whose order changes from frame
to frame, so the sky and the riders were placed against the wrong camera. Fix: in one picture (same size and
viewport) only the matrix shared by most draws counts as the camera (`find_cameras`). The frame-pacing log's
`[SKY] 120 frames` line counts the sky's unblended frames with and without riders in view.

### Riders far away were flat cards (2026-12-22)

Every racer (constructor `0001F260`) owns an **impostor** at `+1008` (`000FDCC0`): a texture of 256 x 256 at `+120` with
the picture of rider and quad as seen from the camera, and a card of four corners that shows it in the world, facing the camera
(`000FDB80`, `000E63F0`: blending off, alpha tested, depth written). `000FD000` chooses for one impostor and one view:

| Mode, `[impostor+74][view]`, set each frame in `0001DC70` | Shown |
| --- | --- |
| 0 | the real models |
| 1 | the card, always (a rider who is see-through: put back on the track, a ghost) |
| 2 | the card from 16 m (`+88`) on, and for all but the nearest few |
| 3 | nothing |

`000F0DC0` lets **one** impostor per view have its picture made anew in a frame (`000FD150`), so with seven riders ahead each was
up to seven frames old. Two faults came of it:

- On maps of our own, the card passed for a solid part of the quad and was cast as one. It faces the camera and not the
  sun, so its shadow was a long smear that turned with the camera. Cards of six corners or fewer now cast nothing.
- A card has no shape to cast a shadow with. So mode 2 becomes 0 (`whole_riders` in `trace.c`): riders are models at any distance.
  Mode 1 stays, as it is how a rider is see-through. For those, the parts drawn into the picture cast the shadow: the
  recorder sends that picture's camera (`CAPTURE_VIEW`, from `001DE768`), which gives where each part is on the track.
  While the picture is not drawn anew the last cast is kept.

The rider is not drawn into the small texture itself. `000FD150` draws them close up on **the screen's own target** (`001DE580`), with
the view's own viewport, copies that into the texture, and the frame's clear wipes it. Test 7 looked for these draws in a target of
256 x 256, found none, and took them for parts seen by the race's camera: the shadow came out some four times too wide. What
marks them is the word at `001CF194`: 0 while `000FD150` draws, 1 at all other times (`000E4EB0` reads it to leave out the
widescreen correction). Our own ground and light are kept out of these draws, and the smoothing leaves them alone.

With all riders whole, a view at the start line has over a thousand draws of quads. The cast held 1024, so the riders drawn last had
no shadow (`CASTERS_MOST`, now 4096). A part drawn again for its mud or shine is cast once (`cast_already`).
Checked with made-up frames (`tools/quad_shadow_test.c`, "on a card"); in a real race only by the reports of players.
