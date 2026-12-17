# Goals and roadmap

Updated 2026-12-09.

## End goal (stated 2026-12-07)

A rebuild that feels like the original but is a modern game: fast, better
looking, free of the Xbox's memory and processor limits, with 4 players, more
riders, bigger maps, and room to mod in maps, vehicles and more. The concrete
target: a 10 km free-roam map with thousands of objects and up to 4 riders at
once, at a locked 120+ fps.

## How the project works

The game's own logic stays as the recompiled original: that is what keeps it
feeling like the game. What gets replaced is everything around it, the places
where the game meets the Xbox:

| Edge | Replaced by | State |
|---|---|---|
| Graphics | Our Vulkan renderer (Direct3D 11 as a second choice), drawn from the game's own graphics calls | In use. [docs/vulkan.md](docs/vulkan.md) |
| Sound | Our mixer, with the game's own volume settings feeding it | In use. [docs/sound.md](docs/sound.md) |
| Timing | 60 game steps per second, motion smoothed to 120 or 144 pictures | In use. [docs/frame-timing.md](docs/frame-timing.md) |
| Files | Overlay folders for textures, tracks and files; the disc image unpacked by setup | In use |
| Input | A filter on the pad reports, for the track switch and settings | Partly |
| Memory and processor | Still the Xbox layout, recompiled | Not started |

Most of the speed so far came from these edges, not from decompiling logic. Logic
is decompiled only where measurement says it costs time, or where a goal needs
it: the first 41 functions (well under 1% of the game's code by size; a
progress counter was retired because the aim is not a full decompilation) are the graphics layer, math, collision, physics,
timing, strings and files.

What exists now and what comes next for mods: [docs/modding-roadmap.md](docs/modding-roadmap.md).

## Decisions

- **Releases are ready-built (2026-12-09).** Most recompilation projects ship the
  program and ask the player for their disc; ours now does too. The build-it-
  yourself route stays as a manual option. The repository is private, the
  program holds the game's translated code and parts of the runtime are under
  the LGPL, so sharing it needs the source released with it and, in courtesy,
  a word with HawKDesigns, whose recomp this builds on.
- **Settings move into the game (2026-12-09).** The launcher keeps the choices
  that need a restart. An options screen in the game takes the rest, first drawn
  by our renderer in the game's own look, later replacing the game's old
  pages. This replaces the earlier decision to keep settings only in the
  launcher.
- **Replace the edges, keep the core.** See above.

## Open questions

- Frame rate and handling at the higher physics rates are only partly tested
  ([docs/frame-timing.md](docs/frame-timing.md)).
- Whether the Xbox original had 2 or 4 player split screen: check the in-game
  menu with four controllers.
- Computer riders on custom tracks follow the original driving line.
- What the release may contain, and the licences, are open until you decide
  with HawKDesigns ([docs/releases.md](docs/releases.md)).

## History

Measurements of the old renderer, from before ours, are in
[docs/history.md](docs/history.md). The plan that led to
our renderer is [docs/history.md](docs/history.md) and
[docs/native-renderer.md](docs/native-renderer.md); the Direct3D library the
game calls is in [docs/graphics-interface.md](docs/graphics-interface.md).
