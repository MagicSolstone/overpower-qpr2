# Releases: Windows, Linux, Android

Stated as a goal on 2026-12-08: downloadable releases, alongside the work on
speed and graphics. Nothing is published yet.

## First Windows package (2026-12-08)

`py -3 tools\make_release.py v0.1.0` makes `dist\qpr2-v0.1.0-windows.zip` from
what is committed: launcher, map editor, setup and `install-tools.cmd`. No game
files. Pushing a `v*` tag runs the same on GitHub and makes a prerelease
(`.github\workflows\release.yml`, not yet run).

Tried from the zip in an empty folder on the development PC, over Remote Desktop:
setup with the GitHub download took under 6 minutes, the game ran (slow on the
first start, see [vulkan.md](vulkan.md); then 120 fps), and the map editor opened
and saved. Not tried: `install-tools.cmd` on a PC without the tools, clicking
the launcher's buttons by hand (a script pressed them), and Linux.

Linux: setup needs Windows. To try Proton, build on Windows, copy the whole
folder over and run `sh play-linux.sh`. **Never run on Linux.** On Windows only
its settings were checked (`sh play-linux.sh --check`); it has not started the
game even there. There is no Linux download of its own until it has.

## Linux package check (2026-12-08)

The release zip, unpacked on Ubuntu 24.04, fetched the recomp, applied the five
patches, unpacked the disc, translated it with Capstone 5 and built, and
`play-linux.sh` started the game.

## v0.1.0 (2026-12-08)

Tagged and pushed to the private repo, which starts the release workflow. Whether
that run succeeded has not been checked. Before tagging, the same zip was set up
from an empty folder (about 5 minutes) and played into a training lesson from its
launcher at 120, picture seen.

## Second package test (2026-12-08)

A zip of the working tree, unpacked into an empty folder: setup finished in
under 6 minutes with Vulkan, copying the recomp from a local folder (no
download). Play in its launcher drew with Vulkan and held 120 in the menus by
its log. Its picture was not seen: the PC was locked, which leaves screenshots
white.

Before a public release: `install-tools.cmd` on a PC without the tools, a
person playing with real controllers, Linux, and deciding about `src\decomp\`
(functions decompiled from the game), which the zip includes.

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

## Our launcher window (2026-12-08)

`launcher.pyw`: its own window (no browser), pages for graphics, sound, controls
and game files, and a Play button. It needs only the Python that setup already
needs. The volume setting is ours (`patches\xboxrecomp-audio-volume.patch`).

Tried through the window on the development PC, over Remote Desktop: set up,
play at 120 fps, 16:9 (seen on the intro video only), and closing the game.
Not yet tried:

- Volume and the other sound settings: the remote session has no audio device.
- The control settings with a controller.
- Play speed was uneven over Remote Desktop (120 fps in one run, 3 to 17 fps in
  others, also with `play.cmd`). The cause is not known.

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
- Our launcher still expects Python and the developer tools to be installed. A
  release has to bring them or fetch them. Never ship
  `recomp\launcher\.ui-profile`, which holds a browser profile.

## Platforms, in order

| # | Target | What it takes | Size (guess) |
|---|---|---|---|
| 1 | **Windows package** | Finish our renderer; one folder with a launcher that needs no developer tools; try it on a PC that has never built the game; publish with GitHub Releases | Weeks |
| 2 | **Linux and Steam Deck through Proton** | Run the Windows package under Proton, which turns Direct3D into Vulkan. **Not tried** | Days, if it works |
| 3 | **Native Linux** ([vulkan.md](vulkan.md)) | The recomp already builds for Linux x86-64, but draws in software at 1 to 2 fps (its `docs/LINUX.md`). Needs our renderer in Vulkan; window, sound and controllers already go through SDL there. Our patches and live code are Windows-only today | Months |
| 4 | **Android (APK)** | Native Linux's work, plus an ARM64 build (the recomp's build refuses it), phone graphics, touch or controller input, and a way to import disc files | Months more |

## What this changes now

- Vulkan is to be the only renderer ([vulkan.md](vulkan.md)). It is built behind
  `src\render\renderer.h`, without touching how the game is recorded.
- New Windows-only code stays out of the recorder (`capture.c`) where it can. It
  uses some Windows calls already.
