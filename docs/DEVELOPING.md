# Overpower Racing (qpr2-decomp): developer notes

(The player-facing page is the README at the top of the repository.)

A functionally equivalent (not byte-matching) decompilation of the original Xbox
release of ATV: Quad Power Racing 2, using a static recompilation as scaffolding:
replace one generated function at a time with readable C inside a game that runs.

## Rules

- No game files, `default.xbe`, assets, or recompiler-generated C in this repo.
- One target build only (below). Function addresses differ between releases.
- A function counts as done when the game behaves the same with it swapped in.
- Decompiled code is derived from the original game, so a license on this repo
  cannot grant rights to it. The [MIT license](LICENSE) covers our own code only,
  not the game or other people's code (the patches contain lines of theirs, under
  their licenses).

## Target build

North American retail (USA disc image).
[HawKDesigns/qpr2-recomp](https://github.com/HawKDesigns/qpr2-recomp/blob/main/docs/KNOWN_BUILD.md)
documents a file with a different SHA-256
(`5e9788296601bae4401e31ae1f5e25a8a732cb0bd0588576182d3aa69f859383`). Ours has
the same size, title ID and entry point, and its bytes agree with all 70 of the
recomp's hand-recovered functions. The cause of the hash difference is unknown.
The local clone therefore needs the patch described under "Local changes".

| | |
|---|---|
| Title ID | `0x4143000A` |
| `default.xbe` size | 1,904,640 bytes |
| SHA-256 | `1e3c2fcebf62709f2f867da846942470ef3455da6c46a0f3eb2f18aec93bd22f` |
| Image base / entry | `0x00010000` / `0x000CA76D` |

## Setup

**From your own disc image** (Windows, with the tools in step 1 below and
Capstone installed): double-click `launcher.pyw`, choose your disc image under
**Game files**, press **Set up**, then **Play**. The launcher also holds the
graphics, sound and control settings; they are saved in `launcher.json` and
override the recomp launcher's. The same setup as a command:

```powershell
py -3 tools\setup_from_iso.py "C:\path\to\your-game.iso"
```

It gets the recomp, applies our patches, unpacks the disc and builds.
`play.cmd` then starts the game with our renderer (`play.cmd old` uses the
recomp's). Running setup again skips what is done.

The same steps by hand follow. Check what is missing:

```powershell
powershell -ExecutionPolicy Bypass -File tools\check_setup.ps1
```

1. Install Git, Python 3.10+, CMake 3.20+, Visual Studio 2022 C++ build tools, and
   the Vulkan SDK (without it the game draws with Direct3D only).
2. Clone the recomp into `recomp\` (ignored by this repo):
   `git clone --branch clean-v1-v017 --recurse-submodules https://github.com/HawKDesigns/qpr2-recomp.git recomp`

   Our patches were made against these versions. If a patch will not apply, go
   back to them:

   ```powershell
   git -C recomp checkout a0257c39fe81182bbade1ba96da5edbea3a460fb
   ```

   ```powershell
   git -C recomp submodule update --init --recursive
   ```

3. Install Capstone: `py -3 -m pip install capstone`
4. Extract your own disc image into `recomp\game\` with
   [extract-xiso](https://github.com/XboxDev/extract-xiso), kept in `external\`:

```powershell
.\external\extract-xiso\bin\artifacts\extract-xiso.exe -d recomp\game "C:\path\to\your-game.iso"
```

5. Build and run (the first build also analyzes and lifts the XBE):

```powershell
powershell -ExecutionPolicy Bypass -File recomp\rebuild-and-run.ps1
```

## Local changes to the recomp

`recomp\` is not tracked here, so our changes to it are kept in `patches\`.
After a fresh clone:

```powershell
git -C recomp apply ..\patches\qpr2-recomp.patch
```

```powershell
git -C recomp\third_party\xboxrecomp apply ..\..\..\patches\xboxrecomp-ntsc-factory-region.patch
```

```powershell
git -C recomp\third_party\xboxrecomp apply ..\..\..\patches\xboxrecomp-renderer.patch
```

```powershell
git -C recomp\third_party\xboxrecomp apply ..\..\..\patches\xboxrecomp-file-overlay.patch
```

- `qpr2-recomp.patch`: accepts our XBE hash **and applies every build-specific
  fix to it** (the recomp keys splits, entry points, patches and overrides by
  hash; changing only the launcher's check silently skips them all). It also
  builds `src\decomp\` into the game in place of the recompiled functions.
  It turns on "Release fences without waiting for the GPU" by default (faster in
  crowded races; switch it off in the launcher if the picture glitches).
- `xboxrecomp-ntsc-factory-region.patch`: answers the factory video region query,
  without which the game picks PAL assets on a USA disc.
- `xboxrecomp-file-overlay.patch`: files in `mods\files\` are read in place of
  the disc's, a custom track's folder can be put in front while the game runs,
  and the game can watch the controller for the custom track switch.
- `xboxrecomp-file-resolver.patch` (after the overlay patch): a missing `.wav`
  is offered to the title (`xbox_set_file_resolver`), which may decode an
  `.ogg`, `.mp3` or `.flac` song into a cache file (`src\decomp\music_files.c`,
  [docs/music-format.md](music-format.md)).
- `xboxrecomp-renderer.patch`: texture replacement, a hook for drawing our own
  objects into the scene (below), a fix for freezes when the model memory fills,
  joining of short triangle strips into fewer draws
  (see [docs/history.md](history.md)), a switch that stops it
  drawing while our own renderer draws the game and a way for the game window to
  show our picture (see [docs/native-renderer.md](docs/native-renderer.md)), and
  two picture fixes.
  - Closes one-pixel holes along triangle edges: the pixel shader re-tested
    coverage the graphics card had already decided, and rejected some pixels.
  - Draws distant textures from smaller copies (mipmaps) when the game asks.
    The graphics card makes the copies from the full-size texture; the game's
    own copies are not read. Set `RECOMP_GPU_MIPMAPS=0` to compare without.
    Covers the hardware-texture path only. Textures the game rewrites are
    refilled rather than recreated.
- The first launch after any renderer shader change compiles shaders for a
  while, and menus can drop to about 10 fps until it finishes.
- Frame rate: the launcher's **Frame rate** and **Race physics rate** settings
  are described in [docs/frame-timing.md](docs/frame-timing.md). Choosing a
  frame rate replaces the limit settings below.
- Game speed: the recomp runs menus at 120 fps and relies on detecting races to
  hold them at 60. Detection did not trigger in a launcher run here, so set the
  launcher's **Menu frame rate limit** to 60 fps. This holds everything at 60.

## Our own objects in a race (experiment)

`src\render\scenery.c` supplies objects from PC memory that are drawn into the game's 3D
scene. So far they are test trees, and only a picture: quads drive through them.
Make 10,000 for Dunes Lagoon, then watch the demo race with them:

```powershell
py -3 tools\make_scenery.py Dunes1
```

```powershell
powershell -ExecutionPolicy Bypass -File tools\bench_race.ps1 -Demo -Scenery mods\scenery
```

Ground of our own can be ridden on: see the test hill under "How the game
searches it" in [docs/track-format.md](docs/track-format.md).

Both are off unless the `QPR2_SCENERY` environment variable names the folder, as
the `-Scenery` switch does. Details and limits are in [docs/history.md](history.md).

## Decompiling a function

1. Write readable C in `src\decomp\` and declare it in `game.h`.
2. Add `DECOMP(address, name, category)` to `src\decomp\functions.def`.
3. Add the adapter `decomp_<address>` to `src\decomp\recomp_glue.c`. It reads
   the arguments from the emulated registers and stack.
4. Add a comparison case and any new `.c` file to `tools\test_decomp.ps1`:
   `tools\decomp_oracle.c` for functions that only touch their arguments,
   `tools\gfx_oracle.c` for ones that use globals or call the graphics library
   (declare library functions in `src\decomp\d3d.h`).
5. Run the test. It runs the original machine code beside the C on random
   inputs and stops at the first difference.

```powershell
powershell -ExecutionPolicy Bypass -File tools\test_decomp.ps1
```

6. Rebuild and play. Each function logs `[DECOMP] first call` the first time the
   game uses it.

Functions that cannot be tested this way (they need game state or hardware) need
their own check in game.

## Profiling

To see where the time goes in a real race, run this, drive in the pack, then
close the game window. It uses your launcher settings, aims for 120 fps and
saves a report to `logs\`:

```powershell
powershell -ExecutionPolicy Bypass -File tools\measure_race.ps1
```

With a race running, this records where the graphics-emulation thread spends its
time and writes a report to `logs\`. It slows the game while it runs.

```powershell
powershell -ExecutionPolicy Bypass -File tools\profile_game.ps1
```

With a race running, this shows the race speed against real time (see
[docs/frame-timing.md](docs/frame-timing.md)):

```powershell
powershell -ExecutionPolicy Bypass -File tools\game_speed.ps1
```

For a race with nobody at the controller, to compare builds or settings (it
opens the game window for a few minutes):

```powershell
powershell -ExecutionPolicy Bypass -File tools\bench_race.ps1 -Demo
```

`-Frozen` instead of `-Demo` stops the race at the countdown, so every run draws
the same scene: use its "Steady scene" line to compare two builds. Add `-Light` to
switch the extra profiling off, which is closer to a normal launch.

### Faster build from a recorded race (optional)

This rebuilds the renderer around what a race actually does (profile-guided
optimisation), about 8% faster in a crowded scene here. It takes about 12
minutes and the game runs demo races by itself. Run it again after the
renderer's code changes; `-Off` goes back to the ordinary build. The record
stays in `recomp\pgo\`.

```powershell
powershell -ExecutionPolicy Bypass -File tools\train_pgo.ps1
```

## Textures

Any image the game loads can be replaced with your own, by putting it in
`mods\textures\`. See [docs/textures.md](docs/textures.md), including how to
get PlayStation button pictures.

## Tracks

To edit tracks or make your own, run this and open <http://127.0.0.1:8137>:

```powershell
py -3 tools\track_editor.py
```

The editor is 3D: place any of the game's objects, make your own ramps and
shapes, replace the ground and sculpt and paint it, and give a track its menu
picture. In the game, your race tracks follow the originals in Track Select,
freestyle opens a list of your maps, and challenge switches with **LB / RB**. How to use it, its limits and the file
formats are in [docs/track-format.md](docs/track-format.md).

## PC renderer

The plan for our own renderer is in
[docs/native-renderer.md](docs/native-renderer.md), measurements in
[docs/history.md](history.md) and the earlier attempt in
[docs/history.md](history.md). The hooks in
`src\render\d3d_hooks.c` are written from `symbols\graphics.csv`; after changing
that file, run:

```powershell
py -3 tools\gen_d3d_hooks.py
```

## Roadmap

Project goals and milestones are in [ROADMAP.md](ROADMAP.md); effort estimates
are in [docs/history.md](history.md).

## Controller buttons (2026-12-10)

The recomp's input layer (`recomp\src\qpr2_input_config.c`) remaps buttons with
`QPR2_PAD_MAP_<CONTROL>=<source|none>`, applied to every pad's published block.
The launcher's Pads page sets these (one cycling button per game control).
Long launcher pages now scroll (mouse wheel). Checked by the input diagnostic
(`RECOMP_INPUT_DIAG=1`): game A mapped to nothing, a scripted A press reads 0.
Not done: choosing which controller is player 1 to 4 (on Linux ports fill in the
order SDL lists the pads), and a live pad test view.

Controller order: `patches\xboxrecomp-pad-order.patch` adds `QPR2_PAD_PORT0` to
`QPR2_PAD_PORT3` to the XboxRecomp input layer (`src\input\xinput_device.c`): the
host controller each Xbox port reads, counted from 1 (Windows: the XInput slot;
Linux: the order SDL lists game controllers), 0 for none. Unset ports read their
own number; with none set the old behaviour stays. The launcher's Pads page sets
them ("Player N uses"). Checked: the setting reaches the layer and logs
`[INPUT] pad order`. Not tried with real pads, on either system.

## Keyboard and mouse bindings (2026-12-11)

`patches/xboxrecomp-key-bindings.patch` lets the player's own keys replace the runtime's key map
(`src/input/keyboard.c`). `QPR2_KEY_<NAME>` is one or two Windows virtual-key codes in decimal, separated by
a comma, or `none`; names are in the order of the map: `DPAD_UP DPAD_DOWN DPAD_LEFT DPAD_RIGHT START BACK L3 R3 A B X Y
WHITE BLACK LT RT LS_UP LS_DOWN LS_LEFT LS_RIGHT RS_UP RS_DOWN RS_LEFT RS_RIGHT`. A mouse button is a key code too
(1 left, 2 right, 4 middle, 5 and 6 side). Controls without a variable keep the map's keys. The launcher's Keyboard
tab (click a box, press a key; Esc cancels, right-click empties; Reset to defaults) sets only the keys that differ
from the defaults. Bindings belong to the device type, not to a player: one keyboard-and-mouse set, and the gamepad
buttons on the Pads tab; the keyboard answers for player 1 only (the runtime's rule). Mouse aim has its own
settings in the runtime (`RECOMP_MKB_*`), not yet in the launcher.

## USB done-queue audit (2026-12-18)

`patches/xboxrecomp-usb-done-audit.patch` is diagnostics only (`src/usb/ohci.c`). A crash on a custom map faulted in the
game's USB completion handler, which followed a done-queue link of FFFFFFFF (a TD the driver had freed) to address
7FFFFFFF. No endpoint-side check fired first, so the freed TD was on the published done chain. The controller now keeps
the last 16 published done chains (`[OHCI] done chains`), checks the chain every pass while the driver still owes its
acknowledgement (`[OHCI0] audit: published done chain has a freed TD`), and prints the history after a pass gap (the crash
dump stalls the controller thread, so it follows a crash in the log) and at exit. If the audit line comes before a crash,
the freed TD was already there when the driver was told; if the crash comes with no audit line, it was freed after the
driver took the list.
