#!/usr/bin/env python3
"""Makes the ready-built Linux download: the program, the launcher and its setup.

    python3 tools/make_linux_release.py v0.4.0 /path/to/built-copy

The second argument is a copy of this project in which tools/setup_from_iso.py
has built the game on Linux (x86-64). Run this on Linux; the result goes into
dist/ as overpower-<version>-linux-x86_64.tar.gz, and as an AppImage as well when
`appimagetool` is on the PATH or, with --appimage, can be downloaded (into
external/). No art, sound or tracks go in: the player unpacks their own disc with
`qpr2 setup disc.iso`.
"""
import hashlib
import os
import shutil
import subprocess
import sys
import tarfile
import urllib.request

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))

README = """ATV Quad Power Racing 2 on Linux - early release (unofficial fan project)

You need your own disc image (ISO) of the North American Xbox release. The art,
sound and tracks come from it; none of them are in this download.

You need: x86-64 Linux with glibc 2.39 or newer (Ubuntu 24.04, Zorin 18, Fedora
40 ...), Python 3 with Tk (sudo apt install python3-tk), a Vulkan driver, and
about 3 GB of free space. SDL2 is included.

1. Unpack this archive anywhere.
2. Start ./qpr2. The window is the same as the Windows launcher: choose your disc
   image under "Game files", press Set up, then Play.

Your game files, settings and saves live in ~/.local/share/qpr2 (QPR2_HOME moves
them). The "System" page has the Linux-only choices: window system (try X11 if
the window stays black) and sound system.

From a terminal:  ./qpr2 setup disc.iso   ./qpr2 play   ./qpr2 report
(report saves a file you can send to the developer if something does not work).

Not affiliated with or endorsed by the game's makers or rights holders.
This is early. Expect rough edges.
"""

WRAPPER = """#!/bin/sh
here=$(dirname "$(readlink -f "$0")")
exec python3 "$here/launcher.pyw" "$@"
"""

DESKTOP = """[Desktop Entry]
Type=Application
Name=Overpower Racing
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


# What makes the AppImage, and the small program that goes at its front.
APPIMAGE_TOOLS = (
    ("appimagetool", "https://github.com/AppImage/appimagetool/releases/download/1.9.1/appimagetool-x86_64.AppImage",
     "ed4ce84f0d9caff66f50bcca6ff6f35aae54ce8135408b3fa33abfc3cb384eb0"),
    ("runtime-x86_64", "https://github.com/AppImage/type2-runtime/releases/download/20251108/runtime-x86_64",
     "2fca8b443c92510f1483a883f60061ad09b46b978b2631c807cd873a47ec260d"),
)


def get_appimagetool():
    """The command that makes an AppImage, downloaded once; None when it cannot be had."""
    folder, paths = os.path.join(ROOT, "external", "appimage"), []
    os.makedirs(folder, exist_ok=True)
    for name, address, wanted in APPIMAGE_TOOLS:
        path = os.path.join(folder, name)
        data = b""
        if os.path.exists(path):
            with open(path, "rb") as f:
                data = f.read()
        if hashlib.sha256(data).hexdigest() != wanted:
            print("getting", address, flush=True)
            try:
                with urllib.request.urlopen(address, timeout=60) as answer:
                    data = answer.read()
            except OSError as error:
                print("could not get it:", error)
                return None
            if hashlib.sha256(data).hexdigest() != wanted:
                print("it is not the file expected, so it is not used")
                return None
            with open(path, "wb") as f:
                f.write(data)
        os.chmod(path, 0o755)
        paths.append(path)
    # unpacks itself instead of needing FUSE
    return [paths[0], "--appimage-extract-and-run", "--runtime-file", paths[1]]


def main():
    args = [a for a in sys.argv[1:] if a != "--appimage"]
    if len(args) != 2:
        sys.exit(__doc__)
    version, built = args[0], os.path.abspath(args[1])
    program = os.path.join(built, "recomp", "build-clean-v1-posix", "qpr2_recomp")
    profile = os.path.join(built, "recomp", "tools", "qpr2_runtime.psd1")
    for path in (program, profile):
        if not os.path.exists(path):
            sys.exit("not found: " + path)
    name = "overpower-%s-linux-x86_64" % version
    dist = os.path.join(ROOT, "dist")
    stage = os.path.join(dist, name)
    shutil.rmtree(stage, ignore_errors=True)
    os.makedirs(os.path.join(stage, "bin"))
    shutil.copy2(program, os.path.join(stage, "bin", "qpr2_recomp"))
    if shutil.which("strip"):
        subprocess.call(["strip", os.path.join(stage, "bin", "qpr2_recomp")])
    bundle_libraries(program, os.path.join(stage, "lib"))
    shutil.copy2(profile, os.path.join(stage, "runtime.psd1"))
    shutil.copy2(os.path.join(ROOT, "launcher.pyw"), os.path.join(stage, "launcher.pyw"))
    with open(os.path.join(stage, "prebuilt.txt"), "w") as f:
        f.write(version + "\n")            # shown in the launcher's title and in reports
    shutil.copy2(os.path.join(ROOT, "tools", "linux_support.py"), os.path.join(stage, "linux_support.py"))
    shutil.copy2(os.path.join(ROOT, "tools", "xiso.py"), os.path.join(stage, "xiso.py"))
    shutil.copy2(os.path.join(ROOT, "tools", "qpr2_icon.py"), os.path.join(stage, "qpr2_icon.py"))
    shutil.copy2(os.path.join(ROOT, "tools", "modpack.py"), os.path.join(stage, "modpack.py"))
    os.makedirs(os.path.join(stage, "tools"), exist_ok=True)     # the map editor
    vendor = os.path.join(built, "recomp", "tools", "vendor")    # its unpacker, MIT licensed
    shutil.copy2(os.path.join(vendor, "bahhhd_extract.py"), os.path.join(stage, "tools", "bahhhd_extract.py"))
    shutil.copy2(os.path.join(vendor, "BAHHHD_LICENSE"), os.path.join(stage, "tools", "BAHHHD_LICENSE"))
    for tool in ("track_editor.py", "world_pieces.py", "music_pack.py", "track_editor.html", "shell.js", "libpick.js", "workshop.js", "posing.js", "moves.js", "undo.js", "engine_sound.js", "engine.js", "sounds.js", "moves.py", "riders.js", "library.py", "library.html", "editor3d.js", "models.py", "terrain.py", "blank_map.py", "tiled.py", "backups.py", "tiled.js", "roads.py", "roads.js", "course.js", "map_maker.js", "map_maker_page.js", "water.js", "layers.js", "lamps.js", "challenge.js", "water.py", "shape.js", "profile.js",
                 "track_data.py", "track_view.py", "vehicles.py", "tires.py", "parts.py", "own_parts.py", "bodies.py", "rider_maker.py", "rider_wear.py", "vehicle_editor.html", "meshio.py", "anim.py", "romwalk.py",
                 "rider_mesh.py", "wavebank.py"):
        shutil.copy2(os.path.join(ROOT, "tools", tool), os.path.join(stage, "tools", tool))
    shutil.copy2(os.path.join(ROOT, "LICENSE"), os.path.join(stage, "LICENSE"))
    shutil.copy2(os.path.join(ROOT, "THIRD-PARTY.md"), os.path.join(stage, "THIRD-PARTY.md"))
    for extra in ("ATTRIBUTION.md",):
        source = os.path.join(built, "recomp", extra)
        if os.path.exists(source):
            shutil.copy2(source, os.path.join(stage, extra))
    for file, text, mode in (("qpr2", WRAPPER, 0o755), ("README.txt", README, 0o644),
                             ("qpr2.desktop", DESKTOP, 0o644)):
        with open(os.path.join(stage, file), "w", newline="\n") as made:
            made.write(text)
        os.chmod(os.path.join(stage, file), mode)
    os.chmod(os.path.join(stage, "launcher.pyw"), 0o755)

    archive = os.path.join(dist, name + ".tar.gz")
    with tarfile.open(archive, "w:gz") as made:
        made.add(stage, arcname=name)
    print("made", archive, round(os.path.getsize(archive) / 1e6), "MB")

    tool = shutil.which("appimagetool")
    tool = [tool] if tool else get_appimagetool() if "--appimage" in sys.argv else None
    if tool:
        appdir = os.path.join(dist, name + ".AppDir")
        shutil.rmtree(appdir, ignore_errors=True)
        shutil.copytree(stage, os.path.join(appdir, "usr", "share", "qpr2"))
        with open(os.path.join(appdir, "AppRun"), "w", newline="\n") as made:
            made.write('#!/bin/sh\nhere=$(dirname "$(readlink -f "$0")")\n'
                       'exec python3 "$here/usr/share/qpr2/launcher.pyw" "$@"\n')
        os.chmod(os.path.join(appdir, "AppRun"), 0o755)
        shutil.copy2(os.path.join(stage, "qpr2.desktop"), os.path.join(appdir, "qpr2.desktop"))
        sys.path.insert(0, os.path.join(ROOT, "tools"))
        import qpr2_icon
        with open(os.path.join(appdir, "qpr2.png"), "wb") as made:
            made.write(qpr2_icon.png(256))
        image = os.path.join(dist, name + ".AppImage")
        subprocess.check_call(tool + [appdir, image], env=dict(os.environ, ARCH="x86_64"))
        os.chmod(image, 0o755)
        shutil.rmtree(appdir)
        print("made", image)
    shutil.rmtree(stage)


if __name__ == "__main__":
    main()
