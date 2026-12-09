# Moving to Vulkan

**Decided 2026-12-08:** Vulkan is to be the one renderer, on Windows, Linux and
Android. Direct3D 11 stays only until Vulkan has taken over, and so does the
recomp's older renderer.

## Order of work

| # | Step | Done when |
|---|---|---|
| 1 | Shared code out of the Direct3D renderer: **done** (`src\render\draw_common.c`) | Replayed frames unchanged |
| 2 | Shaders to SPIR-V: **done** (`tools\spirv.ps1`) | Every shader of the recorded frames builds |
| 3 | A Vulkan renderer for recorded frames: **done** (`src\render\vulkan\`) | Its pictures match Direct3D's, apart from rounding |
| 4 | Vulkan in the game window: **drawing, still under test** | 120+ fps with no dips in races and split screen |
| 5 | Delete Direct3D 11, then the old renderer | Nothing draws with them |
| 6 | Native Linux: our code and patches without Windows calls | Builds and plays on Linux |
| 7 | Android: ARM64 build, touch and controllers, importing disc files | Plays on a phone |

The Direct3D 11 renderer and the old renderer are still there: the first takes
over if Vulkan will not start, or in a build made without the Vulkan SDK. Step 5
waits until Vulkan has been raced by hand.

Vulkan is only part of steps 6 and 7. The recomp already builds for Linux x86-64
(drawing in software at 1 to 2 fps) and refuses ARM64.

## Native Linux (2026-12-08)

The game builds on Ubuntu 24.04 with our Vulkan renderer in an SDL window, and
was driven from the intro movie through the menus into the first lesson, seen in
screenshots. This was Ubuntu under Windows (WSL) on a virtual display, with
Vulkan done by the processor (llvmpipe): 60 fps there, which says nothing about
a real graphics card.

- Off Windows, `renderer.c` and `world_layer.c` (Direct3D) are not built, and
  Vulkan is required.
- `RECOMP_EXT_VMA=1` is needed, or the game's memory collides with the system's
  libraries and it crashes at start.
- Translate with Capstone 5. Ubuntu's version 4 produces different code.
- Ubuntu's glslang has no C call to name a shader's entry point
  (`vk_entry_point.cpp`).
- Translated code copied from the Windows folder froze after the first movie;
  the same sources translated afresh did not. Why that copy differed is unknown.

Later the same day the release zip was set up on Ubuntu from scratch, translating
there with Capstone 5 (under 4 minutes), then started with `play-linux.sh` and
driven through a lesson at the 120 setting. Colours looked like Windows.

Not checked: a real graphics card, Wayland, sound, controllers, saves, a full
race, custom tracks. No custom-track banner, no F2 panel, no launcher.

## The Vulkan renderer (2026-12-08)

`tools\replay.ps1 -Vulkan` draws a recording without a window;
`tools\compare_pictures.py` compares the result with Direct3D's. It needs the
Vulkan SDK.

Measured on 17 recordings (single player, races, split screen) on the RTX 5070:

- At most 0.014% of a picture's pixels differ, nearly all by 1 or 2 of 255.
- No draws skipped, no complaints from Vulkan's validation, and the same answers
  to the game's visibility tests.
- Processor time for a four-player frame: 0.85 ms, against 1.85 ms for
  Direct3D, replaying one frame over and over. Not yet measured in the game.
- First frame with our caches emptied: 181 ms; afterwards 49 ms. The driver
  keeps a cache of its own, so a PC's very first run may take longer.

## In the game (2026-12-08)

The game is built with Vulkan where the Vulkan SDK is installed. The launcher's
default renderer is Vulkan; Direct3D can be picked there, and takes over by itself
if Vulkan is missing or will not start.

Vulkan has the whole window and presents to it itself, with a swapchain of its
own (mailbox with vsync, immediate without). The recomp's window thread keeps
the messages, keys, title and F2 statistics, and hands over the panel for us to
draw. `vulkan-1.dll` is loaded only when asked for, so the game still starts on
a PC without it. Resizing, maximizing, minimizing, full screen and the F2 panel
were tried by script.

Measured in a four-player race in a 1280x960 window on the RTX 5070:

| | Vulkan | Direct3D 11 |
|---|---|---|
| Our drawing thread, median | 1.7 ms | 2.4 ms |
| Frame rate late in the race | 114 to 118 | 107 to 112 |

Both fall to about 87 to 110 mid-race, with the drawing thread far from busy:
the limit is elsewhere. **The no-dips target is not met yet.**

The extra objects and ground of big maps (`src\render\scenery.c`) are drawn by
Vulkan too, in every view of a split screen. Tried with 10,000 test trees and
the test hill: nothing from Vulkan's validation, about 120 fps late in the race,
and the quads ride on the hill.

**Update, split screen (2026-12-08).** The same race run as the player would
(no profiling), 1280x960 window:

| Players | Frame rate over 5 s stretches | Our drawing thread |
|---|---|---|
| 1 | 120 throughout | 0.3 ms |
| 2 | 120 throughout | 0.7 to 0.8 ms |
| 4 before | 82 to 108 | 1.9 to 2.2 ms |
| 4 after (two runs) | 114 to 120 | 1.4 to 1.9 ms |

The cause: the old renderer, though not drawing, still cleared its own buffers on
its graphics thread, once or more per view. Clears are now skipped with the
draws. Still short of locked 120: the slowest frame was about 25 ms. In a sample
of the four-player race before the fix, recording the frame for our renderer was
about a fifth of the game thread's working time; that is the next place to look.
The older tables above include the benchmark profiling and the unfixed clears.

**Reliability (2026-12-08).**

- Textures now share 64 MB blocks of graphics memory (`spans.h`), instead of
  one allocation each, which a long session could run out of.
- Shaders and pipelines that take over 4 ms are logged. On a first-ever
  four-player race a few pipelines took 27 to 35 ms; on the next start one took
  5 ms. A list to prepare them ahead could not help the first play, so none.
- The old renderer no longer compiles its shaders ahead of time when ours
  draws. No difference measured in the first minute on this PC.
- Recording a frame costs the game's thread 1.4 ms (median, four players),
  3 ms at worst.
- The Vulkan SDK stays a build requirement (`install-tools.cmd` installs it):
  doing without means shipping about 145 MB of headers and libraries.

Fixed on the way: minimizing the window could make our renderer give up for good
and leave the old one drawing, with Direct3D as well.

**Not explained:** four Vulkan starts in a row ran the intro movie at about
10 fps instead of 30, with Direct3D starts in between at full speed. Five later
Vulkan starts were normal, the first of them on the same build. If it
comes back, keep that run's `run.stderr.log`.

### Left to do

- Race by hand, and listen: scripted runs do not judge how it feels.
- A window outside Windows: the surface, and the keys and messages around it.
- Building the game needs the Vulkan SDK for Vulkan, so `install-tools.cmd`
  installs it (not yet tried on a clean PC). Without it players get Direct3D.
- Model data sits in one 144 MB buffer; Vulkan only promises 128 MB, which
  matters for phones.

## Shaders

The game's shaders are translated to HLSL, and that stays: Vulkan takes them as
SPIR-V. The compiler has to travel with the game, because shaders are built from
the player's disc. **Chosen: glslang**, which reads HLSL and builds for all three
systems. Tried on 2026-12-08 with SDK 1.4.363.0: all 21 shaders of 14 recordings
(7 vertex, 14 pixel) built and passed `spirv-val`. Microsoft's DXC built 16: it
refuses `?:` on a vector, which the translated vertex shaders use. Whether the
built shaders draw the right picture was shown in step 3.

Slots, in one set: 0 the vertex shader's constants, 1 the per-draw values, 2 the
vertex data, 3 the four textures, 7 their four samplers.

### Should setup build them in advance?

Not for ours, as far as measured: a demo run builds about 21, the slowest frame
with a build was 0.27 s, and each is saved for next time. Vulkan adds a second
cost, the pipeline made from shaders and settings; keeping the driver's pipeline
cache on disk is the usual answer. Neither can be shipped to players: both come
from the game's shaders, and the cache also from the graphics driver.

### The slow first start

A new copy ran at about 10 to 12 fps for its first minute or more, and at full
speed from the second start (2026-12-08, measured from the release zip). Emptying
only the **old** renderer's `recomp\shader-cache` brought the slowness back. That
renderer still builds its shaders at start, on up to 12 threads, although ours
does the drawing. Fix: stop it doing so (step 5 removes it altogether).

## Custom maps, menus and view distance (2026-12-08)

- **White race pictures after a custom map:** the track code saved the menu's
  picture list before a race and wrote it back afterwards, but the menus load their
  pictures again after a race. It now puts back only what it put there, and loads
  the track's own picture again after a race.
- **Frozen ATV picture after a custom map:** the renderer kept every picture the
  game drew (a race's TV screen) for good and showed it for any texture later at the
  same address and size. A target is now dropped when new texture contents arrive at
  its address and it has not been drawn for 8 pictures (`overwritten` in
  `vk_renderer.c` and `renderer.c`).
- **`QPR2_VIEW_DISTANCE`:** multiplies each track's `mDrawDistance` (offset 0x0C of
  its settings record; the fog is a fraction of it). Off unless set. Dunes at 4x
  (2800 m) ran and drew far scenery that 700 m does not. Not yet known: whether
  riders far ahead are drawn, how the sky and depth precision cope, and the cost on
  other tracks. Linux (software Vulkan) only; not tried on Windows.
