#!/usr/bin/env python3
"""QPR2 for Linux: sets your game up from your own disc image and starts it.

    qpr2 setup /path/to/your-game.iso    once: unpacks the disc into your data folder
    qpr2                                 starts the game
    qpr2 --help                          the settings you can change

The program here is translated from the game's code; the art, sound and tracks
stay on your disc and are unpacked into your own data folder (QPR2_HOME, by
default ~/.local/share/qpr2). Needs Python 3 (standard library only), SDL2 and a
Vulkan driver, which every desktop Linux has.

A value already set in your environment wins over the ones here, e.g.
    QPR2_FRAME_RATE=60 ./qpr2
"""
import hashlib
import os
import re
import sys
from pathlib import Path

HERE = Path(__file__).resolve().parent
XBE_SHA256 = "1e3c2fcebf62709f2f867da846942470ef3455da6c46a0f3eb2f18aec93bd22f"
SECTION = re.compile(r"^\s*(\w+)\s*=\s*@\{\s*$")
ENTRY = re.compile(r'^\s*(\w+)\s*=\s*"([^"]*)"\s*$')

# the choices the project makes for Linux (the same as play-linux.sh)
DEFAULTS = {
    "QPR2_LIVE_ONLY": "1",          # our Vulkan renderer draws the game
    "RECOMP_EXT_VMA": "1",          # keeps the game's memory clear of the system's
    "QPR2_FRAME_RATE": "120",
    "RECOMP_RENDER_SCALE": "3",
}


def data_folder():
    return Path(os.environ.get("QPR2_HOME") or
                Path(os.environ.get("XDG_DATA_HOME") or Path.home() / ".local" / "share") / "qpr2")


def runtime_profile():
    """The Runtime settings of the profile that ships next to this file."""
    settings, section = {}, None
    for line in (HERE / "runtime.psd1").read_text(encoding="utf-8-sig").splitlines():
        text = line.split("#", 1)[0].rstrip()
        opened, entry = SECTION.match(text), ENTRY.match(text)
        if opened:
            section = opened.group(1)
        elif text.strip() == "}":
            section = None
        elif entry and section == "Runtime":
            settings[entry.group(1)] = entry.group(2)
    return settings


def setup(disc):
    sys.path.insert(0, str(HERE))
    import xiso
    game = data_folder() / "game"
    if (game / "default.xbe").exists():
        print("already unpacked in", game)
        return 0
    partial = game.parent / "unpacking"
    shown = [-1]

    def progress(have, total):
        percent = 100 * have // total
        if percent // 10 > shown[0] // 10:
            shown[0] = percent
            print("  %d%%" % percent, flush=True)

    try:
        image = xiso.Disc(disc)
    except (OSError, ValueError) as error:
        print(error)
        return 1
    program = image.contents("default.xbe")
    if program is None or hashlib.sha256(program).hexdigest() != XBE_SHA256:
        print("This is not the North American Xbox disc of ATV Quad Power Racing 2.")
        return 1
    image.unpack(str(partial), progress)
    game.mkdir(parents=True, exist_ok=True)
    for entry in sorted(partial.iterdir(), key=lambda p: p.name.lower() == "default.xbe"):
        os.replace(entry, game / entry.name)
    partial.rmdir()
    print("Done. Start the game with: qpr2")
    return 0


def play(extra):
    home = data_folder()
    if not (home / "game" / "default.xbe").exists():
        print("No game yet. Run: qpr2 setup /path/to/your-game.iso")
        return 1
    program = HERE / "bin" / "qpr2_recomp"
    env = dict(os.environ)
    settings = dict(DEFAULTS)
    settings.update(runtime_profile())
    settings.setdefault("QPR2_PHYSICS_RATE", env.get("QPR2_FRAME_RATE", settings["QPR2_FRAME_RATE"]))
    for name, value in settings.items():
        env.setdefault(name, value)
    if "QPR2_PHYSICS_RATE" not in os.environ:
        env["QPR2_PHYSICS_RATE"] = env["QPR2_FRAME_RATE"]
    for variable, folder in (("QPR2_TEXTURES", "textures"), ("RECOMP_FILE_OVERLAY", "files"),
                             ("QPR2_TRACKS", "tracks"), ("QPR2_SCENERY", "scenery")):
        for base in (home / "mods", HERE / "mods"):
            if (base / folder).is_dir():
                env.setdefault(variable, str(base / folder))
                break
    if not (env.get("DISPLAY") or env.get("WAYLAND_DISPLAY")):
        env.setdefault("RECOMP_HEADLESS", "1")
        env.setdefault("SDL_AUDIODRIVER", "dummy")
    (home / "logs").mkdir(parents=True, exist_ok=True)
    os.chdir(home)
    os.execve(str(program), [str(program)] + extra, env)


def main(argv):
    if argv[:1] == ["setup"] and len(argv) == 2:
        return setup(argv[1])
    if argv[:1] in (["-h"], ["--help"], ["help"]):
        print(__doc__)
        return 0
    return play(argv)


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
