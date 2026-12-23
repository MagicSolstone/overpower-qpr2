# How the game keeps time

Worked out 2026-12-07 on the target build from the disassembly, then checked in
the running game. Addresses are for that build only.

## The pieces

| Address | What it does |
|---|---|
| `0x000F5980` | Frame timer: seconds since the last frame, from the processor clock. The first frame uses 1 / refresh rate. Timer object pointer at `0x001DC340`; frame time at `+8`, frames per second at `+0x1C` |
| `0x000188B0` | Waits until at least 1/120 s has passed, then returns the elapsed time, at most 0.1 s |
| `0x00018C00` | Main loop: passes that time to the active screen and adds it to a total at `0x001D3F10` |
| `0x000A0B50` | Race setup: sets the step rate at `0x001DA024` from the display's refresh rate (60 on this release) |
| `0x000A1340` | Race simulation, in fixed steps |

## The race simulation (`0x000A1340`)

With `step = 1 / rate`:

1. A frame longer than 0.1 s counts as 0.1 s.
2. **A frame shorter than `step` counts as a whole step**, and the leftover is
   discarded.
3. Add the leftover from last time (`0x001DA028`), run as many whole steps as
   fit, and keep the remainder. Steps run are counted at `0x001DA02C`.

Rule 2 is why races run fast above 60 fps.

## Measured

Frame limit off, scripted race, quiet scene, with `tools\game_speed.ps1`:

| Step rate | Frame rate | Simulation speed |
|---|---|---|
| 60 | about 120 | 2.00x |
| 120, written while running | about 120 | 1.00x |

This measures the simulation clock only.

## Options for 120 fps

| Option | Effect | Open questions |
|---|---|---|
| Step rate 120 | Correct speed at any frame rate up to 120, and each frame shows new positions | Whether handling, jumps and AI behave the same with half-size steps |
| Keep 60 and remove rule 2 | Physics unchanged | Positions only change 60 times a second, so 120 fps looks like 60 unless the renderer blends between steps |

Above 120 fps also needs the 1/120 s wait in `0x000188B0` changed.

## The rate settings

Added 2026-12-07. `0x000188B0` is now C (`src\decomp\timing.c`, matched against
the original), and `src\decomp\rates.c` adds two optional settings, also in the
launcher under Performance, Frame rate. Unset, the game behaves as before.

| Setting | Effect |
|---|---|
| `QPR2_FRAME_RATE` (30, 60, 120, 144, 240, screen) | Holds menus and races to this rate and turns the runtime's 60 fps limit off. Above 60 with our Vulkan renderer, see Smooth motion below |
| `QPR2_PHYSICS_RATE` (120, 144) | Race steps per second, written to `0x001DA024` each frame |

The physics rate is raised to the frame rate when that is higher. No frame may
be shorter than the target: a first version that allowed slightly short frames
ran the race at 0.96x at 144 fps, because of rule 2.

Measured with `tools\game_speed.ps1`, one scripted run each, rider at the start:

| Frame setting | Physics setting | Frames per second | Simulation speed |
|---|---|---|---|
| unset | unset | 60 | 1.00x |
| unset | 120 | 60 | 1.00x |
| 30 | unset | 30 | 1.00x |
| 120 | unset | about 119.5 | 1.00x |
| 144 | unset | about 137 | 1.00x |

The game itself is not run uncapped: that needs `0x000A1340` rewritten so that short
frames are not rounded up, and its physics change with the step. The pictures are
(`QPR2_FRAME_RATE=screen`, below).

## What a higher step rate changes (2026-12-08)

At 120 or 144 steps a second the race runs at the right speed, but the quads do
not behave as they did at 60.

**Charge jump (fixed).** The game calls it "preload" (`PRELOAD*` in each quad's
`.params` file; right trigger). Releasing it adds its force for one step only,
so shorter steps gave less push: 42% of it at 144. `src\decomp\physics.c` now
enlarges that one-step force by rate / 60, which leaves 60 unchanged
(`tools\physics_oracle.c` matches the original).

Standing jump at full charge, one scripted run each:

| | Rise |
|---|---|
| 60 steps | 0.37 m |
| 144 steps, before | 0.11 m |
| 144 steps, fixed | 0.34 m |

**Still different at 144, cause not found:**

- The quad rests about 9 cm higher on its wheels.
- It pulls away more weakly: 6.4 m/s after 0.5 s against 8.7, and 11.7 after 1 s
  against 13.7 (measured from the first step over 1 m/s). Later acceleration is
  about the same.
- Less air off ramps and harder hill climbs are reported from play; not measured.

Gravity itself is not the cause: it is gathered as a force and applied times the
step length like the others.

## Smooth motion: 60 steps, 120 or 144 pictures (2026-12-08)

Choosing more than 60 with our Vulkan renderer now leaves the game at 60 frames and
60 steps a second, so jumps, handling and the AI are the console's.
`src\render\smooth.c` draws the extra pictures: each is a blend of the game's
last two frames. The tables above about higher step rates apply only without it
(another renderer, or `QPR2_SMOOTH=0`).

- The picture is up to one game frame (17 ms) behind what the game has computed.
- Draws are paired between frames by model, textures and shaders, and by how they were moving (below).
- What the game gives in a model's own axes (the sun's way, the way to the eye, the shine's
  picture; constants 100, 103 to 110, lamps from 122) is blended on the track and turned back
  into the model. Blended as plain numbers it shrank and turned over on a fast wheel,
  which can leave half a tyre dark.
- Draws placed by the very same numbers (a tyre and the mud over it) keep to the same
  motion (`keep_together`), also when one of them has no partner in the frame before.
- The game's own quad shadows (256 x 256 pictures laid on the track, up to four a draw,
  constants 122 on) are matched by picture (`lay_shadows`); the pictures themselves are
  shown as drawn.
- What the race is seen by is the game's own matrix, recorded before each view's sky (`CAPTURE_RACE_VIEW`). Until 1.0.14
  it was guessed: the matrix most draws share. On a large map of ours the ground is not among the draws, and the player's quad has
  more parts than all else in view: it was taken for the camera whenever little else was.
- The sun hangs 0.54 m before the camera in the game. Its cards go with the camera of the moment,
  and its spots on the lens move as it does (`smooth_the_sun`).
- A lamp, a flame or another rider near by can make the game draw a whole quad and its rider with other shaders, or in
  another level of detail, from one frame to the next. No part then has a partner drawn just the same; each used to stay at
  the game's 60 a second for that frame, a shudder of the whole rider. The game's own record of where each quad was
  (`CAPTURE_RIDERS`, `Quads_Read`) goes with every frame now. A part finds the same shape drawn another way
  (`follow_loosely`), or else goes the way its quad went; nothing on a quad is paired further from there than its springs allow.
- `keep_together` takes the motion that fits best, not the first: one part mispaired would take its rider along.
- The game hands the shadow pictures out anew as riders near and part. A shadow whose picture was another quad's a frame
  ago is laid by its own quad's step (`lay_shadows`), and how dark each is is the game's of now, not blended.
- The display over the race is not blended: it moves 60
  times a second.

Measured in a scripted split-screen race at 144 on an RTX 5070: about 720
pictures every 5 s, none skipped; the blending costs under 1 ms a game frame; in
the moving player's view all but at most one draw of about 530 moved between
frames. Not checked: other tracks, weather, replays, menus, Direct3D (not
smoothed), Linux.

### Where things are, not the numbers that draw them (2026-12-22)

A draw's matrix is the camera's times the model's own place on the track. The old blend took the matrix as
sixteen numbers. Now the camera is divided out (`src/render/motion.c`), and the camera's place and turn and the model's are
blended separately and put together again, so the result is what the game would have drawn at that moment. Wheels turn
between frames too, also more than half way round.

Alike draws are told apart by their motion: each is paired with the one that would be here had it kept its speed. Something
new in view takes the step that the parts round it agree on. Pairing with the nearest, as before, fails at speed: front
and rear tyres are about 1.3 m apart, and a quad goes 0.45 m a frame at 60 mph and 1.1 m at 150.

A camera counts as cut when its place or direction jumps. Before, the numbers of its matrix were compared: 3 km or
more from a map's middle an ordinary turn changes those by tens of metres, so nothing was blended while turning.

`tools/smooth_test.c` rides made-up races whose every position is known. The worst distance of any point of a part
from where it truly was, in pictures between frames:

| Ride | Before: tyres / quads / ground | Now |
|---|---|---|
| 60 mph, bends | 1.7 m / 0 / 3 mm | 3 mm at most |
| 150 mph, six quads close together | 2.6 m / 2.3 m / 7 mm | 6 mm at most |
| 100 mph, 4 km out on a large map | 2.3 m / 0.1 m / 1.0 m | 4 mm at most |

| 100 mph, side by side, drawn differently from frame to frame | 1.9 m / 0.8 m / 1 mm | 4 mm at most |

It costs about 0.3 ms more a game frame with 1000 draws. **Not yet seen in the game**: the test's quads are its own idea
of how the game draws them.

### Which moment a picture shows, and matching the screen (2026-12-22)

`src/render/pace.c` follows the game's frames and the screen's pictures as two steady clocks. A frame is shown to its end
before the next is taken, and when the game's frames come unevenly the pictures wait up to 6 ms longer, so that a late one is still in time.

`QPR2_FRAME_RATE=screen` (launcher and F1: Match my screen) begins a picture whenever the screen has taken the last,
at most 360 a second. With V-Sync that is the screen's own rate; on a screen with a variable rate, or when the card
cannot keep up, it is whatever comes, and each picture shows its own moment. Choosing 60 in the options screen while the
smoothing runs now shows the game's frames as they are.

`tools/pace_test.c` plays an uneven game on made-up screens of 60 to 240 Hz and one of variable rate: 0.05 to 0.3 ms off
an even motion on the whole, 0.95 on the variable one (0.08 to 0.38, and 0.97, before), and the worst moments about half
of what they were. The real drawing loop was run with a stand-in game on a software Vulkan: it kept 120, 240 and 360 a second,
changed between them while running, and lost no game frame after its start. Not tried: a real screen, G-Sync or FreeSync.

## Not yet checked

- Things updated per frame outside the simulation. Several functions move a value
  a fixed fraction each time (constant 0.02), which would speed up with the frame
  rate if they are called once per frame.
- Functions that count frames (timer `+0x18`) instead of reading the time.
- Replays, ghosts and lap records at a different step rate.

## Things that are not blended keep up with the camera (2026-12-09)

Above 60 fps the ground and scenery move with the camera of the moment, but a draw
that is not blended (no partner in the last frame, a jump, a shape whose vertices
moved too far, or `QPR2_SMOOTH_OBJECTS=0`) used to keep the game's own
model-view-projection rows, which contain the camera of the game's frame. It then
moved against the ground by the camera's step, sixty times a second: the jitter and
popping seen above 60 fps, with Smooth moving things on or off.

Those draws now stay where the game put them but are seen from the interpolated
camera: `camera(t) * inverse(camera) * rows` (`rebase_rows` in `render/smooth.c`),
using the camera of the draw's own pass. Checked only that a scripted race still
draws the rider and quad in place on Linux (llvmpipe); the judgement of the
motion is by eye, in play.

## Pictures must not overlap on the card (2026-12-09)

Reported on an Intel Iris Xe at 130 and 144 fps, fine at 60: the sky, wheels,
shadows and riders jumped about and textures seemed to resize. The pacing log
(`QPR2_SMOOTH_LOG`) showed even timing, so it was not the clock. Each picture is
its own command buffer, and nothing ordered it after the one before, though they
share the screen, shadow targets and textures. At 60 a second the card is idle
between pictures; at 144 a picture takes 4-10 ms of a 6.9 ms gap, so the next began
while the last was still being drawn. Every command buffer now starts with an
all-commands barrier (`begin_commands` in vk_renderer.c). The software renderer used
for tests runs pictures one at a time and cannot show the fault; confirmed only that
nothing else changed.

## Race speed check (QPR2_STEP_LOG)

`QPR2_STEP_LOG=1` prints once a second in a race how many steps ran against the time that passed. A 40 second race
from the first frame on Linux (60 fps setting): 60 steps a second throughout, including the start (the first,
partial second is the loading frame). So the simulation is not sped up at the start of a race; a fast feel there is
the game's own (countdown, boost, camera).

## Boosting above 60 (2026-12-22)

Reported: an odd flicker of the display at times above 60 fps, at its worst in a boost, when "an overlay" distorts the picture.
In a boost the game copies the screen into a small texture (`001173E0`) and lays it over the far part of the picture on three
nets, half see-through (`001175D0`); each point's place in the picture is pulled aside by up to 0.005 at random, anew each
frame (`00117210`). With made-up frames of the same kind (`boost` in `tools/smooth_test.c`) the old smoothing showed three faults:

- **The flame ran away from the quad**, by up to 0.7 m at 100 mph. Its texture and size change each frame, so it had no
  partner and stayed where the game drew it, while quad and camera were in between. A see-through shape on a quad that nothing
  in the frame before looks like now goes with the quad. Dust does not: it is there in numbers, and was there before.
- **Pieces of the display changed places.** What is drawn straight onto the screen does not use the four rows that place a
  model; they hold what the last draw left. The smoothing took them for its place on the track. Now a draw whose vertex program does not
  read those rows (`note_program`) is shown as the game drew it.
- **The nets trembled in 60 steps a second** over a track that moved in 144. Halfway between two random pulls would be a
  weaker one, so it would throb; the one is turned into the other instead (`warp`), as strong at every moment.

## The last picture over this one (2026-12-23)

Reported: at times a double display in a boost, and at times a square shadow at the bottom of the screen. One cause. In a boost the
game also lays its last finished picture over the whole screen, as a see-through sheet of eight strips. A matrix without perspective
places it, and unlike the display it is tested against depth and writes it, as a part of a quad does.

- **The square shadow.** The quads' shadows (`vk_quad_shadows.inc`) took the sheet for a part of a quad when the camera was
  within 4 m of one: a plate two metres wide, a metre before the eye. Its shadow fell at the bottom of the screen.
- **The double display.** The last picture has the display on it, and the smoothing took the sheet for a thing near a quad and
  slid it along. The sheet now stays as the game drew it, and shows the scene without the display (`scene_for` in `vk_renderer.c`).
- On a large map our ground goes in before the first see-through draw. The sheet did not count as one, so without dust or
  smoke before it the ground would have been hidden. It counts now.

`is_flat` tells such draws, here and in `smooth.c`. The old code fails `boost` in `tools/smooth_test.c` and "under a boost's sheet" in
`tools/quad_shadow_test.c`.

## Smoke that skipped (2026-12-22)

Smoke and dust stood still for a game frame and then jumped, above 60 fps. The game draws many puffs as one draw, four
corners each, made anew every frame. In a logged race a puff was added or gone in 110 of 112 frames; the draw then had another
size, and so no partner. Each puff is now followed on its own (`follow_puffs`): the game keeps them in order, and a puff keeps
its picture and its grey while it grows and thins out, so the cheapest way to line up the two lists in order tells
which is which. A new puff grows from its middle. `smoke` in `tools/smooth_test.c` holds every puff to where it truly was.

## A quad's shadow that grew or twisted for a moment (2026-12-22)

Reported on the game's own tracks above 60 fps, every five seconds or so. The game lines each shadow's picture up with the way
its quad points, square to the sun (`000A6880`: that way crossed with the sun's, made one long; `00103EE0` makes the two
rows). When the quad pitches steeply the result can turn half round from one frame to the next. Picture and rows turn together, so
the game's own frames are right. The smoothing blended the rows: halfway between two opposite ways a row is almost nothing, which
lays the picture enormously large. In a made-up ride rows came out at 12 % of their length.

`lay_shadows` now blends the rows only if they turn and size the picture nearly alike (`laid_alike`, within 12 %). Otherwise
they are the later frame's, moved by the quad's step. `tools/smooth_test.c` measures "a shadow's size".
