# Goals and roadmap

## End goal (stated 2026-12-07)

A rebuild that feels like the original but is a modern game: fast, better
looking, free of the Xbox's memory and processor limits, with 4 players, more
riders, bigger maps, and room to mod in maps, vehicles and more.

## Phases

Each phase leaves the game playable. Sizes are rough guesses, low confidence.

| Phase | What you get | Main work | Size |
|---|---|---|---|
| 1. Sharper | High-resolution textures, button pictures, fonts | Texture swap in the renderer | Days |
| 2. Smooth | Steady 60, then 120+; better lighting | Our own renderer, fed by the game's graphics calls instead of emulating the graphics chip | Months |
| 3. Moddable | New and edited tracks and vehicles | Work out the file formats; viewer, then editor; decompile the loading code | Weeks to months |
| 4. Bigger | More riders, 4 players, larger maps | Decompile the race update, physics, AI, cameras, HUD and their fixed limits | Months |
| 5. Native | No emulated console at all | Decompile the rest; replace audio, input, files and memory | Likely over a year in total |

Phases 2 to 4 can overlap. The Xbox limits go away piece by piece: code that is
still recompiled uses the console's memory layout.

## Goals

1. A fully working game that can be extended: 4-player split screen, high frame
   rates, better graphics, shadows and lighting.
2. Modded maps: a tool that reads, edits and saves maps, with custom maps in the
   in-game select screen as races (with waypoints), freeroam trick maps or
   challenge maps.
3. A launcher for settings, and support for different controllers with Xbox,
   PlayStation or Nintendo button pictures and layouts.
4. Downloadable releases: Windows, Linux and later Android (stated 2026-12-08;
   see [docs/releases.md](docs/releases.md)).

## Decision: settings live in the launcher

The recomp already has a launcher (`recomp\QPR2 Launcher.bat`). Adding menus
inside the game means understanding its UI code first. Revisit after that.

Its settings list already includes internal resolution up to 5x, native 16:9,
experimental ray-traced sun shadows, button remapping, stick settings and
vibration. None of these has been tested here yet. Its Xbox/PlayStation prompt
choice applies to the launcher only; there is no Nintendo option.

## Order of work

| # | Milestone | Depends on |
|---|---|---|
| 1 | Boot to menus and finish a race reliably | |
| 2 | Try the launcher: resolution, widescreen, shadows, controllers | 1 |
| 3 | First function rewritten in readable C and verified in game (done 2026-12-07; see [PROGRESS.md](PROGRESS.md)) | 1 |
| 4 | Map formats documented, then a read-only map viewer | |
| 5 | Map editing and saving; replace an existing track | 4 |
| 6 | In-game button pictures per controller type | 4 (texture formats) |
| 7 | Custom maps as new entries in the select screen | 3, 5 |
| 8 | 4-player split screen | 3 |
| 9 | Frame rate choices: 30, 60, 120, 144 and uncapped, with lower rates for possible Android devices. All but uncapped are in as of 2026-12-07 (experimental) | 3 |
| 10 | Further graphics and lighting work | 1 |

## Profiling result (2026-12-07, one race, Benchmark build with PC sampling)

Run `20261207-132101`, with all the recomp's build-specific fixes applied.
Ryzen 7 5800XT, RTX 5070, original resolution. The build is instrumented, so the
normal build may be somewhat faster (not measured).

- 3,810 race frames, about 49 fps on average: 39% on time (17.5 ms or less),
  28% up to 22 ms, 33% slower.

| Per frame (mean) | On time | Over 22 ms |
|---|---|---|
| Frame time | 16.7 ms | 26.0 ms |
| Graphics-chip emulation (`fifo_ms`) | 15.6 ms | 25.5 ms |
| Draw requests | 718 | 1,474 |

- The game thread was about 30% busy in a sampled window, and mostly waiting.
  The graphics-emulation thread was about 78% busy in the same window.
- The recomp and its runtime were at the newest upstream commit.
- The launcher warns that local shader programs are incomplete. This run shows
  no draws on that shader path, so it is unlikely to matter here (unconfirmed).

Where the graphics time goes in race frames of that run:

| Per frame (mean) | On time | Over 22 ms |
|---|---|---|
| Waiting for the graphics card (`completion_map_ms`) | 3.2 ms | 5.5 ms |
| Other timed steps (upload, submit, target, readback) | 3.1 ms | 6.1 ms |
| Not covered by those timers | 9.3 ms | 13.8 ms |
| Waits per frame (`completion_markers`) | 12 | 19 |

Sampling (`tools\profile_game.ps1`, 2026-12-07, one scripted race) shows the
uncovered time is **not** mainly command translation: the command decoder itself
was about 1% of samples. The thread was blocked waiting for the graphics card in
about half of them, mostly in `nv_gpu_sync_completion` (game progress markers)
and `gpu_pending_drain_n` (copying drawn images back). No other function stood
out. The sampler slowed the game from 60 to about 40 fps, so treat the shares as
rough; the unsampled logs put marker waits near 20% of that thread's time.

The recomp's experimental `RECOMP_GPU_COMPLETION_ASYNC=1` (off by default;
launcher: "Release fences without waiting for the GPU") cut marker waits from
about 1,000 to 80 ms per 5 s, but copy-back waits rose from about 280 to 750 ms.
Net saving about 1.5 ms a frame in that scripted race, which was at the 60 fps
cap either way.

Two played races in a pack (2026-12-07, Benchmark mode), switch off then on,
grouped by draw requests per frame:

| Draw requests | Off | On | Off, within 17.5 ms | On, within 17.5 ms |
|---|---|---|---|---|
| 1000–1300 | 56 fps | 59 fps | 50% | 90% |
| 1300–1600 | 48 fps | 55 fps | 9% | 36% |
| 1600 and up | 41 fps (18 frames) | 51 fps | 0% | 4% |

Copy-back waits did not grow in these races (1.0 ms a frame in both). Visual
glitches with the switch on have not been confirmed either way. With it on,
frames of 1,300 draws or more averaged 18.6 ms; the timed steps cover under 5 ms
of that, and the rest is spread per-draw work to be sampled next.

### Higher resolution (2026-12-07)

The no-wait switch is now on by default. Tried 16:9 fullscreen on a 2560x1440
screen (RTX 5070) with the launcher's internal resolution setting. 5x captures
of the starting grid looked clean; the user found the race sharp and smooth and
the menus blurry (original 2D art, stretched). Same scripted run, Benchmark
mode, frames of 1,300–1,700 draw requests:

| Internal resolution | Average frame | Within 17.5 ms | Copy-back wait |
|---|---|---|---|
| 1x (640x480) | 17.0 ms | 80% | 1.0 ms |
| 3x (1920x1440) | 17.3 ms | 76% | 1.4 ms |
| 5x (3200x2400) | 19.2 ms | 15% | 3.0 ms |

One run each, mostly the grid and track preview, not a pack race, and runs may
have been closed early. A 4K screen was not available. The first launch at a new
resolution compiles shaders and stutters.

Conclusion: rewriting game logic will not fix the dips. The lever is the graphics
path: either optimise the emulation, or replace the game's calls into the Xbox
D3D library with PC graphics calls (see
[docs/feasibility.md](docs/feasibility.md)).

## Textures

Replacement works at any size (2026-12-07), drawn by the renderer from PC
memory. PlayStation button pictures show in the menus. Next candidates are the
three fonts, the logos, the menu art and the track surfaces. A launcher choice
for the button style is still to do. See [docs/textures.md](docs/textures.md).

## Tracks

Started 2026-12-07. A 3D browser editor places any game object or your own
shapes, builds, sculpts and paints new ground up to 1 km across, and gives
custom tracks their own name and picture on the game's track card. They are
switched in the menus with LB / RB. Still to do: computer riders on new tracks,
bigger (city-sized) maps, vehicles. Steps are in
[docs/track-format.md](docs/track-format.md).

## PC renderer

Measured and re-planned 2026-12-07: see
[docs/render-plan.md](docs/render-plan.md). The plan is our own renderer for the
world beside the current one, so large maps are possible; replacing the rest of
the graphics comes later. This reorders phases 2 and 4 above. Its first stage is
done: test trees of our own stand in a running race. The earlier replacement
attempt is in [docs/renderer.md](docs/renderer.md).

## Graphics interface

The 64 library functions the game calls are named, and the first 26 functions of
the game's own graphics layer are in C. See
[docs/graphics-interface.md](docs/graphics-interface.md). Next: the drawing and
shader-constant functions in the same area (`0x000E3000` to `0x000E9FFF`).

## Known constraints

- Flickering dots (reported 2026-12-07 on terrain, wheels and the rider). A
  diagnostic build painted pixels that the graphics card covered but the pixel
  shader rejected: up to 53 per race frame at 640x480, in those places. Fixed in
  `patches\xboxrecomp-renderer.patch`; confirmed gone in play. Mipmaps, added
  first, did not remove them.
- Mipmaps first cost about 12 fps in a busy stretch (46 against 58) because
  textures were recreated on every change. Refilling them removed the gap
  (58 against 58 in the same scripted run).
- Above 60 fps the race runs fast: it steps at 1/refresh rate and rounds short
  frames up to a whole step. Found and measured 2026-12-07; see
  [docs/frame-timing.md](docs/frame-timing.md). A step rate of 120 gave correct
  speed at 120 fps; handling at that rate is untested. It can now be chosen in
  the launcher.
- Split screen: public sources disagree on whether the Xbox original supports 2
  or 4 players. Check the in-game menu with four controllers.
- Map data: the archive unpacks to `recomp\game\ATV\`. It holds `Levels\` and
  files such as `.row`, `.kdt`, `.aid`, `.cam` (19 of each) and `.bog`. Their
  meanings are not yet known.
- HawKDesigns mentioned an unreleased level viewer/editor. Ask before
  duplicating it.
