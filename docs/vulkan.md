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

Besides the main renderer, two more places use Direct3D. The game's window is
still the recomp's Direct3D 11 one (below); a Vulkan window comes with step 6.
The extra objects of big maps (`src\render\world_layer.c`) draw only through the
old renderer, so step 5 has to move them first.

Vulkan is only part of steps 6 and 7. The recomp already builds for Linux x86-64
(drawing in software at 1 to 2 fps) and refuses ARM64.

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

Vulkan draws our picture into the textures the recomp's window already shows
(`VK_KHR_win32_keyed_mutex`), so the window itself is unchanged.

Measured in a four-player race at 1440p on the RTX 5070:

| | Vulkan | Direct3D 11 |
|---|---|---|
| Our drawing thread, median | 1.6 ms | 2.3 ms |
| Handing the picture to the window | 0.34 ms | 0.17 ms |
| Frame rate | 120, with a stretch of 75 to 118 | 120, with a stretch of 79 to 118 |

The stretch below 120 comes at the same point of the race on both, with the
drawing thread far from busy: the limit is elsewhere. **The no-dips target is not
met yet.**

Fixed on the way: minimizing the window could make our renderer give up for good
and leave the old one drawing, with Direct3D as well.

**Not explained:** four Vulkan starts in a row ran the intro movie at about
10 fps instead of 30, with Direct3D starts in between at full speed. Five later
Vulkan starts were normal, the first of them on the same build. If it
comes back, keep that run's `run.stderr.log`.

### Left to do

- Race by hand, and listen: scripted runs do not judge how it feels.
- A window of Vulkan's own, for Linux and Android.
- Building the game needs the Vulkan SDK for Vulkan, unless the headers and
  glslang come with the project. To decide; without it players get Direct3D.
- Pipelines are made when first drawn, which can pause a race. Make the ones
  seen before at start.
- Each texture has its own piece of graphics memory; drivers limit how many
  there can be (often 4096). Share larger pieces.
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
