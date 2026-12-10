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
| `QPR2_FRAME_RATE` (30, 60, 120, 144) | Holds menus and races to this rate and turns the runtime's 60 fps limit off. Above 60 with our Vulkan renderer, see Smooth motion below |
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

Uncapped is not offered yet. It needs `0x000A1340` rewritten so that short
frames are not rounded up.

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

Choosing 120 or 144 with our Vulkan renderer now leaves the game at 60 frames and
60 steps a second, so jumps, handling and the AI are the console's.
`src\render\smooth.c` draws the extra pictures: each is a blend of the game's
last two frames. The tables above about higher step rates apply only without it
(another renderer, or `QPR2_SMOOTH=0`).

- The picture is up to one game frame (17 ms) behind what the game has computed.
- Draws are paired between frames by model, textures and shaders. Each pass's
  camera is the matrix many draws share; it gives where anything else is on the
  track, and a draw is paired only with one that was within 1 m of there. Every
  quad has the same tyres, and a looser rule put tyres between quads.
- The display over the race and the name markers are not blended: they move 60
  times a second.
- Spinning wheels blend their position only.

Measured in a scripted split-screen race at 144 on an RTX 5070: about 720
pictures every 5 s, none skipped; the blending costs under 1 ms a game frame; in
the moving player's view all but at most one draw of about 530 moved between
frames. Not checked: other tracks, weather, replays, menus, Direct3D (not
smoothed), Linux.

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
