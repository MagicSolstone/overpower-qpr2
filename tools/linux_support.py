"""What launcher.pyw needs on Linux, where it cannot use the Windows tools.

The data folder (your disc's files, saves, logs), unpacking the disc without
Windows, the settings of the ready-built program, and a report to send when
something does not work. launcher.pyw uses this; so does `launcher.pyw setup
disc.iso` from a terminal. Python 3 standard library only.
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

# the project's choices for Linux, under whatever the launcher or you set
DEFAULTS = {
    "QPR2_LIVE_ONLY": "1",          # our Vulkan renderer draws the game
    "RECOMP_EXT_VMA": "1",          # keeps the game's memory clear of the system's
}


def data_folder():
    """Your game files, saves and logs: ~/.local/share/qpr2, or QPR2_HOME."""
    return Path(os.environ.get("QPR2_HOME") or
                Path(os.environ.get("XDG_DATA_HOME") or Path.home() / ".local" / "share") / "qpr2")


def program():
    return HERE / "bin" / "qpr2_recomp"


def installed():
    return (data_folder() / "game" / "default.xbe").exists() and program().exists()


def runtime_profile():
    """The Runtime settings of the profile that ships next to this file."""
    settings, section = dict(DEFAULTS), None
    profile = HERE / "runtime.psd1"
    if not profile.exists():
        return settings
    for line in profile.read_text(encoding="utf-8-sig").splitlines():
        text = line.split("#", 1)[0].rstrip()
        opened, entry = SECTION.match(text), ENTRY.match(text)
        if opened:
            section = opened.group(1)
        elif text.strip() == "}":
            section = None
        elif entry and section == "Runtime":
            settings[entry.group(1)] = entry.group(2)
    return settings


def library_path(env):
    """The bundled libraries (SDL2 and friends) go first."""
    lib = HERE / "lib"
    if lib.is_dir():
        old = env.get("LD_LIBRARY_PATH")
        env["LD_LIBRARY_PATH"] = str(lib) + (":" + old if old else "")


def missing_pieces(env):
    """Asks the system's loader what the program lacks, in words. None if all is there."""
    import shutil
    import subprocess
    if not shutil.which("ldd"):
        return None
    try:
        done = subprocess.run(["ldd", str(program())], env=env, capture_output=True,
                              text=True, timeout=30)
    except (OSError, subprocess.SubprocessError):
        return None
    lines = [l.strip() for l in (done.stdout + done.stderr).splitlines() if "not found" in l]
    if not lines:
        return None
    if any("GLIBC" in l for l in lines):
        return ("This Linux is too old for this build (it needs a newer C library than it has). "
                "Try Ubuntu 24.04 / Fedora 40 or newer.\n\n" + "\n".join(lines))
    missing = sorted({l.split()[0] for l in lines})
    return ("QPR2 needs these libraries, which this system does not have:\n  " +
            "\n  ".join(missing) + "\n\nOn Debian/Ubuntu: sudo apt install libvulkan1")


def setup(disc):
    """Unpacks the disc into the data folder. Prints '== ' lines the launcher shows."""
    sys.path.insert(0, str(HERE))
    import xiso
    game = data_folder() / "game"
    if (game / "default.xbe").exists():
        print("== Already set up")
        return 0
    print("== Reading the disc image", flush=True)
    try:
        image = xiso.Disc(disc)
    except (OSError, ValueError) as error:
        print("This is not a disc image I can read:", error)
        return 1
    first = image.contents("default.xbe")
    if first is None or hashlib.sha256(first).hexdigest() != XBE_SHA256:
        print("This is not the North American Xbox disc of ATV Quad Power Racing 2.")
        return 1
    partial = game.parent / "unpacking"
    shown = [-1]

    def progress(have, total):
        percent = 100 * have // total
        if percent // 10 > shown[0] // 10:
            shown[0] = percent
            print("== Unpacking your disc: %d%%" % percent, flush=True)

    image.unpack(str(partial), progress)
    game.mkdir(parents=True, exist_ok=True)
    for entry in sorted(partial.iterdir(), key=lambda p: p.name.lower() == "default.xbe"):
        os.replace(entry, game / entry.name)
    partial.rmdir()
    print("== Done")
    return 0


TOLD = ("[WORLD]", "[LIVE]", "[VULKAN]", "[FRAME]", "[TRACKS]")


def report():
    """Writes logs/report.txt: what this computer is and how the last run ended."""
    import platform
    import shutil
    import subprocess
    home = data_folder()
    (home / "logs").mkdir(parents=True, exist_ok=True)
    stamp = HERE / "prebuilt.txt"           # holds the release's version
    version = stamp.read_text(encoding="utf-8").strip() if stamp.exists() else ""
    out = ["QPR2 report " + version, "launcher: " + str(HERE), "python: " + sys.version.split()[0],
           "machine: " + platform.platform(),
           "session: %s display=%s wayland=%s" % (os.environ.get("XDG_SESSION_TYPE"),
                                                 os.environ.get("DISPLAY"),
                                                 os.environ.get("WAYLAND_DISPLAY"))]
    try:
        out.append(Path("/etc/os-release").read_text())
    except OSError:
        pass
    for command in (["lspci"], ["vulkaninfo", "--summary"], ["pactl", "info"]):
        if shutil.which(command[0]):
            try:
                text = subprocess.run(command, capture_output=True, text=True, timeout=30).stdout
            except (OSError, subprocess.SubprocessError):
                continue
            if command[0] == "lspci":
                text = "\n".join(l for l in text.splitlines() if "VGA" in l or "3D" in l)
            out.append("$ " + " ".join(command) + "\n" + text[:3000])
        else:
            out.append("$ %s: not installed" % command[0])
    for name in ("launcher.log", "game.log"):
        log = home / "logs" / name
        if log.exists():
            lines = [l for l in log.read_text(errors="replace").splitlines() if "DMA_PUT" not in l]
            told = [l for l in lines if l.startswith(TOLD) or "out of memory" in l][-200:]
            if told:
                out.append("--- %s, what the renderer and the map had to say\n%s" % (name, "\n".join(told)))
            out.append("--- %s (last 120 lines)\n%s" % (name, "\n".join(lines[-120:])))
    path = home / "logs" / "report.txt"
    path.write_text("\n".join(out), encoding="utf-8")
    return path


def tell(message):
    """A message for someone who may have no terminal: a window if zenity is there."""
    import shutil
    import subprocess
    print(message, flush=True)
    if sys.stdout.isatty():
        return
    # whichever dialog this desktop has: GNOME, KDE, plain X, or a notification at least
    for command in (["zenity", "--error", "--no-markup", "--title=QPR2", "--text=" + message],
                    ["kdialog", "--title", "QPR2", "--error", message],
                    ["xmessage", "-center", message],
                    ["notify-send", "QPR2", message]):
        if shutil.which(command[0]):
            subprocess.call(command)
            return


if __name__ == "__main__":
    if sys.argv[1:2] == ["setup"] and len(sys.argv) == 3:
        sys.exit(setup(sys.argv[2]))
    if sys.argv[1:2] == ["report"]:
        print(report())
        sys.exit(0)
    print(__doc__)
