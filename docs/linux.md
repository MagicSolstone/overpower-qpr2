# Linux

Two ways, both from your own disc image (nothing from the disc is in a download).

## Ready-built (recommended)

Download `qpr2-<version>-linux-x86_64.tar.gz` from the releases page, unpack it,
then:

```sh
./qpr2 setup /path/to/your-game.iso   # once: unpacks the disc to ~/.local/share/qpr2
./qpr2                                # play
```

Needs x86-64 Linux, Python 3, SDL2 and a Vulkan driver (llvmpipe works, slowly).
`QPR2_HOME` moves the data folder; any setting can be put in front, e.g.
`QPR2_FRAME_RATE=60 ./qpr2`. With no sound device, set `SDL_AUDIODRIVER=dummy`.

## Build it yourself

```sh
python3 tools/setup_from_iso.py /path/to/your-game.iso   # then: sh play-linux.sh
```

(needs build-essential, cmake, ninja, SDL2 dev files and Capstone 5; see the
script's message.) Checked from a fresh clone on Ubuntu 24.04.

## Making the download

On Linux, in a built copy of the project:

```sh
python3 tools/make_linux_release.py v0.4.0 /path/to/built-copy
```

It writes `dist/qpr2-v0.4.0-linux-x86_64.tar.gz` and, when `appimagetool` is on the PATH, the AppImage too. Get the tool from https://github.com/AppImage/appimagetool/releases (the `continuous` x86_64 AppImage); where FUSE is missing, wrap it: `exec appimagetool.AppImage --appimage-extract-and-run "$@"`.

## Testing without a window

`tools/menu_drive_linux.py` runs the game on a virtual display (Xvfb) and drives
its menus by key presses, taking screenshots. See `docs/menus.md`.
