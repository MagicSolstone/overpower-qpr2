# Moving to Vulkan

**Decided 2026-12-08:** Vulkan is to be the one renderer, on Windows, Linux and
Android. Direct3D 11 stays only until Vulkan has taken over, and so does the
recomp's older renderer.

## Order of work

| # | Step | Done when |
|---|---|---|
| 1 | Shared code out of the Direct3D renderer: **done** (`src\render\draw_common.c`) | Replayed frames unchanged |
| 2 | Shaders to SPIR-V: **done** (`tools\spirv.ps1`) | Every shader of the recorded frames builds |
| 3 | A Vulkan renderer in `tools\replay.c` | Its pictures match Direct3D's, apart from rounding |
| 4 | Vulkan in the game window | 120+ fps with no dips in races and split screen |
| 5 | Delete Direct3D 11, then the old renderer | Nothing draws with them |
| 6 | Native Linux: our code and patches without Windows calls | Builds and plays on Linux |
| 7 | Android: ARM64 build, touch and controllers, importing disc files | Plays on a phone |

Besides the main renderer, two more places draw with Direct3D and move in step 4:
the picture's way into the window (`src\render\live.c`) and the extra objects of
big maps (`src\render\world_layer.c`).

Vulkan is only part of steps 6 and 7. The recomp already builds for Linux x86-64
(drawing in software at 1 to 2 fps) and refuses ARM64.

## Shaders

The game's shaders are translated to HLSL, and that stays: Vulkan takes them as
SPIR-V. The compiler has to travel with the game, because shaders are built from
the player's disc. **Chosen: glslang**, which reads HLSL and builds for all three
systems. Tried on 2026-12-08 with SDK 1.4.363.0: all 21 shaders of 14 recordings
(7 vertex, 14 pixel) built and passed `spirv-val`. Microsoft's DXC built 16: it
refuses `?:` on a vector, which the translated vertex shaders use. Whether the
built shaders draw the right picture is only known after step 3.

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
