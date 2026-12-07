# PC renderer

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
| 2 | Translate the shaders to PC shaders | Every vertex and pixel shader seen compiles |
| 3 | Second window drawing the same geometry with those vertex shaders, flat colours | The track and riders have the right shape and move correctly |
| 4 | Textures, pixel shaders, blending and depth | A race looks nearly the same in both windows |
| 5 | Off-screen targets, visibility tests, menus and video | No visible differences in normal play |
| 6 | Turn off the chip emulator's drawing | Frame times measured against today's |

**Nothing gets faster before stage 6.** Until then both renderers run. The
earlier estimate of 20 to 50 sessions to a first race with errors still stands
and is low confidence.

## Reuse

The XboxRecomp toolkit (MIT) has translators for Xbox vertex shader programs and
register combiners in `third_party\xboxrecomp\src\d3d` (`d3d8_vsh.c`,
`d3d8_combiners.c`). Whether they handle this game's shaders is untested; that
is stage 2. Check the toolkit's `LICENSES` folder before copying any of its code
into this repo, as some parts may come from emulators under other licences.
