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
| `QPR2_FRAME_RATE` (30, 60, 120, 144) | Holds menus and races to this rate and turns the runtime's 60 fps limit off |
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

## Not yet checked

- Things updated per frame outside the simulation. Several functions move a value
  a fixed fraction each time (constant 0.02), which would speed up with the frame
  rate if they are called once per frame.
- Functions that count frames (timer `+0x18`) instead of reading the time.
- Replays, ghosts and lap records at a different step rate.
