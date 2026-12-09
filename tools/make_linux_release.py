#!/usr/bin/env python3
"""Makes the ready-built Linux download: the program, the launcher and its setup.

    python3 tools/make_linux_release.py v0.4.0 /path/to/built-copy

The second argument is a copy of this project in which tools/setup_from_iso.py
has built the game on Linux (x86-64). Run this on Linux; the result goes into
dist/ as qpr2-<version>-linux-x86_64.tar.gz, and as an AppImage as well when
`appimagetool` is on the PATH. No art, sound or tracks go in: the player unpacks
their own disc with `qpr2 setup disc.iso`.
"""
import os
import shutil
import subprocess
import sys
import tarfile

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))

README = """ATV Quad Power Racing 2 on Linux - early release (unofficial fan project)

You need your own disc image (ISO) of the North American Xbox release. The art,
sound and tracks come from it; none of them are in this download.

You need: x86-64 Linux, Python 3, SDL2 and a Vulkan driver (a desktop Linux has
them), and about 3 GB of free space.

1. Unpack this archive anywhere.
2. Once:   ./qpr2 setup /path/to/your-game.iso
3. Play:   ./qpr2

Your game files and saves live in ~/.local/share/qpr2 (set QPR2_HOME to move
them). Settings can be changed from the environment, e.g.
    QPR2_FRAME_RATE=60 ./qpr2
If the game window stays black, start ./qpr2 window (needs python3-tk:
sudo apt install python3-tk), tick "Lighter graphics" or "Force X11", and press
Play. ./qpr2 report saves a report you can send to the developer.
In the game, Options -> Graphics changes volume and frame rate.

Not affiliated with or endorsed by the game's makers or rights holders.
This is early. Expect rough edges.
"""

WRAPPER = """#!/bin/sh
here=$(dirname "$(readlink -f "$0")")
exec python3 "$here/qpr2.py" "$@"
"""

DESKTOP = """[Desktop Entry]
Type=Application
Name=QPR2 PC (fan project)
Comment=ATV Quad Power Racing 2
Exec=qpr2
Icon=qpr2
Categories=Game;
Terminal=false
"""


# Libraries that go in the download because a player's system may lack them or have
# older ones: SDL2 and its image loaders, and the C++ runtime. Everything else the
# program needs (the C library, Vulkan, X11/Wayland, sound) belongs to the system.
BUNDLE = ("libSDL2", "libpng", "libjpeg", "libtiff", "libwebp", "libsharpyuv", "libLerc",
          "libjbig", "libdeflate", "libsamplerate", "libstdc++", "libgcc_s")


def bundle_libraries(program, folder):
    """Copies the BUNDLE libraries the program (and, through them, its libraries) uses."""
    os.makedirs(folder, exist_ok=True)
    text = subprocess.check_output(["ldd", program], text=True)
    for line in text.splitlines():
        parts = line.split("=>")
        if len(parts) != 2:
            continue
        name = parts[0].strip()
        path = parts[1].split("(")[0].strip()
        if path and os.path.exists(path) and name.startswith(BUNDLE):
            shutil.copy2(os.path.realpath(path), os.path.join(folder, name))


def main():
    if len(sys.argv) != 3:
        sys.exit(__doc__)
    version, built = sys.argv[1], os.path.abspath(sys.argv[2])
    program = os.path.join(built, "recomp", "build-clean-v1-posix", "qpr2_recomp")
    profile = os.path.join(built, "recomp", "tools", "qpr2_runtime.psd1")
    for path in (program, profile):
        if not os.path.exists(path):
            sys.exit("not found: " + path)
    name = "qpr2-%s-linux-x86_64" % version
    dist = os.path.join(ROOT, "dist")
    stage = os.path.join(dist, name)
    shutil.rmtree(stage, ignore_errors=True)
    os.makedirs(os.path.join(stage, "bin"))
    shutil.copy2(program, os.path.join(stage, "bin", "qpr2_recomp"))
    if shutil.which("strip"):
        subprocess.call(["strip", os.path.join(stage, "bin", "qpr2_recomp")])
    bundle_libraries(program, os.path.join(stage, "lib"))
    shutil.copy2(profile, os.path.join(stage, "runtime.psd1"))
    shutil.copy2(os.path.join(ROOT, "tools", "linux_launcher.py"), os.path.join(stage, "qpr2.py"))
    shutil.copy2(os.path.join(ROOT, "tools", "xiso.py"), os.path.join(stage, "xiso.py"))
    shutil.copy2(os.path.join(ROOT, "LICENSE"), os.path.join(stage, "LICENSE"))
    for extra in ("ATTRIBUTION.md",):
        source = os.path.join(built, "recomp", extra)
        if os.path.exists(source):
            shutil.copy2(source, os.path.join(stage, extra))
    for file, text, mode in (("qpr2", WRAPPER, 0o755), ("README.txt", README, 0o644),
                             ("qpr2.desktop", DESKTOP, 0o644)):
        with open(os.path.join(stage, file), "w", newline="\n") as made:
            made.write(text)
        os.chmod(os.path.join(stage, file), mode)
    os.chmod(os.path.join(stage, "qpr2.py"), 0o755)

    archive = os.path.join(dist, name + ".tar.gz")
    with tarfile.open(archive, "w:gz") as made:
        made.add(stage, arcname=name)
    print("made", archive, round(os.path.getsize(archive) / 1e6), "MB")

    tool = shutil.which("appimagetool")
    if tool:
        appdir = os.path.join(dist, name + ".AppDir")
        shutil.rmtree(appdir, ignore_errors=True)
        shutil.copytree(stage, os.path.join(appdir, "usr", "share", "qpr2"))
        with open(os.path.join(appdir, "AppRun"), "w", newline="\n") as made:
            made.write('#!/bin/sh\nhere=$(dirname "$(readlink -f "$0")")\n'
                       'exec python3 "$here/usr/share/qpr2/qpr2.py" "$@"\n')
        os.chmod(os.path.join(appdir, "AppRun"), 0o755)
        shutil.copy2(os.path.join(stage, "qpr2.desktop"), os.path.join(appdir, "qpr2.desktop"))
        # a plain 1x1 icon keeps appimagetool happy until there is artwork
        import base64
        with open(os.path.join(appdir, "qpr2.png"), "wb") as made:
            made.write(base64.b64decode(
                "iVBORw0KGgoAAAANSUhEUgAAAAEAAAABCAYAAAAfFcSJAAAADUlEQVR42mNk+M9QDwADhgGAWjR9awAAAABJRU5ErkJggg=="))
        image = os.path.join(dist, name + ".AppImage")
        subprocess.check_call([tool, appdir, image], env=dict(os.environ, ARCH="x86_64"))
        print("made", image)
    shutil.rmtree(stage)


if __name__ == "__main__":
    main()
