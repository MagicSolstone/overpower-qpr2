# PC renderer

Current plan: [native-renderer.md](native-renderer.md). Measurements:
[render-plan.md](render-plan.md). This page keeps the earlier attempt and what was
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

## Measured 2026-12-07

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

## What the game asks for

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

### What the recording does not show

- State the game writes straight into the library's memory instead of calling it
  (see [graphics-interface.md](graphics-interface.md)). Texture filtering and
  wrapping are likely among these. A renderer has to read them at draw time.
- Anything only used in other tracks, weather, crashes, pack racing, replays or
  split screen. Record those before relying on the counts.

## Stages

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

## Stage 2: shaders

To save the shaders the game creates, set a folder before starting it. The files
are game data and stay in the ignored `logs\` folder.

```powershell
New-Item -ItemType Directory -Force logs\shaders; $env:QPR2_D3D_SHADERS = "$PWD\logs\shaders"
```

One scripted run saved 12 different vertex shaders and 39 different pixel
shaders (more than it selected for drawing).

### Vertex shaders (done 2026-12-07)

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

### Pixel shaders (next)

The 39 use 1 to 8 combiner stages. Textures are nearly all plain 2D; a few use
special texture modes. The runtime's `nv2a_combiner.c` can serve as the test
reference.

## Reuse

The XboxRecomp toolkit (MIT) has translators in
`third_party\xboxrecomp\src\d3d`. **Its vertex translator (`d3d8_vsh.c`) reads
instruction fields from the wrong words**, compared with the interpreter that
runs this game, so it is not used. Its combiner translator (`d3d8_combiners.c`)
is unchecked. Check the toolkit's `LICENSES` folder before copying any of its
code into this repo, as some parts may come from emulators under other licences.
