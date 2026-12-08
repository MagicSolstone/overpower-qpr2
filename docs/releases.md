# Releases: Windows, Linux, Android

Stated as a goal on 2026-12-08: downloadable releases, alongside the work on
speed and graphics. No release is built yet.

## Done so far: disc image to playable (2026-12-08)

`tools\setup_from_iso.py` goes from a project copy and a disc image to a built
game; `play.cmd` starts it with our renderer. Tried in an empty folder on the
development PC: built in 5.5 minutes and ran at 120 fps in the demo.

Not covered by that test:

- A PC without the tools already installed. Setup lists what is missing but does
  not install it.
- The download from GitHub: the test copied the recomp from a local folder.
- The first-ever start of our renderer on a PC. With the recomp's renderer, a
  new copy ran at 3 to 10 fps for the first minutes while shaders were built.
- The launcher window (choose disc image, set up, play), as other
  recompilations have: not started.

## First: what a release may contain

Game files are never included; players bring their own disc. The harder part is
that the program itself is built from the game: the recompiled code is the
game's code translated to C, and `src\decomp\` is rewritten from it. Two routes:

| Route | For players | Risk |
|---|---|---|
| **Builds on your own PC** from your disc | Slow first install; needs compilers | Low: we publish only our own code and patches |
| **Ready-made program**, you add your disc's files | Download and play | Higher: the download holds code translated from the game. Some recompilation projects do this anyway |

Not legal advice. The choice also concerns HawKDesigns, whose recomp this builds
on.

**Decided 2026-12-08:** aim for the first route. The release carries no game
files or code taken from the game; the player gives their own disc image (ISO),
and setup unpacks it and builds on their PC.

Open points:

- `src\decomp\` is rewritten from the game. To keep a release clean it would have
  to build without it, leaving the translations made from the player's disc.
  Untried.
- A compiler that setup can bring along (Microsoft's may not be passed on).
  Untried.
- The recomp's launcher is Windows PowerShell shown in an Edge or Chrome window,
  and expects developer tools. A release wants a small one of our own: pick the
  ISO, set up, play. Never ship `recomp\launcher\.ui-profile`, which holds a
  browser profile.

## Platforms, in order

| # | Target | What it takes | Size (guess) |
|---|---|---|---|
| 1 | **Windows package** | Finish our renderer; one folder with a launcher that needs no developer tools; try it on a PC that has never built the game; publish with GitHub Releases | Weeks |
| 2 | **Linux and Steam Deck through Proton** | Run the Windows package under Proton, which turns Direct3D into Vulkan. **Not tried** | Days, if it works |
| 3 | **Native Linux** | The recomp already builds for Linux x86-64, but draws in software at 1 to 2 fps (its `docs/LINUX.md`). Needs our renderer in Vulkan; window, sound and controllers already go through SDL there. Our patches and live code are Windows-only today | Months |
| 4 | **Android (APK)** | Native Linux's work, plus an ARM64 build (the recomp's build refuses it), phone graphics, touch or controller input, and a way to import disc files | Months more |

## What this changes now

- The renderer stays behind `src\render\renderer.h`, so a Vulkan version can
  replace it without touching how the game is recorded.
- New Windows-only code stays out of the recorder (`capture.c`) where it can. It
  uses some Windows calls already.
