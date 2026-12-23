# Linux

Two ways, both from your own disc image (nothing from the disc is in a download).

## Ready-built (recommended)

Download the AppImage (or the `.tar.gz`) from the releases page and start it. The
window is the same launcher as on Windows: choose your disc image under **Game
files**, press **Set up**, then **Play**. Every setting on the Windows launcher is
there, plus a **System** page with the Linux-only choices (window system: try X11
if the window stays black on Wayland; sound system).

Needs x86-64 Linux with glibc 2.39 or newer (Ubuntu 24.04, Zorin 18, Fedora 40),
Python 3 with Tk (`sudo apt install python3-tk`), and a Vulkan driver. SDL2 is
included. Your files, settings and saves live in `~/.local/share/qpr2`
(`QPR2_HOME` moves them).

From a terminal: `./qpr2 setup disc.iso`, `./qpr2 play`, `./qpr2 report` (saves a
report of the machine and the last run, to send when something does not work).
Without Tk, `./qpr2 setup` and `./qpr2` still work from a terminal.

## Build it yourself

```sh
python3 tools/setup_from_iso.py /path/to/your-game.iso   # then: sh play-linux.sh
```

Or in one go, which also fetches Capstone and appimagetool and makes the same AppImage and folder as the download, with the launcher and Studio:

```sh
sh build-linux.sh /path/to/your-game.iso
```

(needs build-essential, cmake, ninja, SDL2 dev files and Capstone 5; see the
script's message.)

## Making the download

On Linux, in a built copy of the project:

```sh
python3 tools/make_linux_release.py --appimage v0.5.0 /path/to/built-copy
```

It writes `dist/overpower-<version>-linux-x86_64.tar.gz` and the AppImage. For that
it uses the `appimagetool` on the PATH, or with `--appimage` downloads it into
`external/appimage` and checks that it is the version expected; FUSE is not needed. SDL2 and its image libraries are copied from
the build machine into `lib/`.

## Why the game once hung at start on PulseAudio/PipeWire

SDL starts a 256 KB helper thread for PulseAudio and waits for it without checking
that it started. The program's own thread-local data is about 490 KB, and the C
library refuses any thread whose stack cannot hold that, so SDL waited for ever
(a black window). `patches/xboxrecomp-audio-pthread-stack.patch` gives every
thread at least a 2 MB stack.

## Testing without a window

`tools/menu_drive_linux.py` runs the game on a virtual display (Xvfb) and drives
its menus by key presses, taking screenshots. See `docs/menus.md`.

## The Studio on Linux

The download carries the Studio (`tools/track_editor.py` and its helpers) and
the MIT-licensed unpacker it needs (`tools/bahhhd_extract.py`, from the recomp,
licence beside it). The first time you open it from the home page the launcher unpacks the
game's `ATV.BAD` into `game/ATV` in your data folder (about ten seconds, 200 MB),
then opens the editor in your browser. Tracks it makes go to `mods/tracks` in the
data folder, where the game and the Mods page look. Checked headless on a copy of the
data folder: unpack, editor page and track list. Not checked: editing and saving a
track from a real browser on Linux.
