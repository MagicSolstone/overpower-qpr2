"""From your own disc image to a game you can play.

    py -3 tools\\setup_from_iso.py "C:\\path\\to\\your-game.iso"

Gets the recomp this project builds on, applies our changes, unpacks your disc
and builds the game on this PC. Safe to run again: finished steps are skipped.
Nothing built or unpacked here may be passed on; it is made from your disc.

    --play              start the game when the build is done
    --recomp-from PATH  copy the recomp from a folder instead of downloading it
"""
import argparse
import hashlib
import os
import shutil
import subprocess
import sys

import xiso

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
RECOMP = os.path.join(ROOT, "recomp")
RUNTIME = os.path.join(RECOMP, "third_party", "xboxrecomp")
RECOMP_URL = "https://github.com/HawKDesigns/qpr2-recomp.git"
# The versions our patches were made against.
RECOMP_COMMIT = "a0257c39fe81182bbade1ba96da5edbea3a460fb"
XBE_SHA256 = "1e3c2fcebf62709f2f867da846942470ef3455da6c46a0f3eb2f18aec93bd22f"
PATCHES = (
    (RECOMP, "qpr2-recomp.patch"),
    (RUNTIME, "xboxrecomp-ntsc-factory-region.patch"),
    (RUNTIME, "xboxrecomp-renderer.patch"),
    (RUNTIME, "xboxrecomp-file-overlay.patch"),
    (RUNTIME, "xboxrecomp-audio-volume.patch"),
)


def stop(message):
    sys.exit("\nSetup stopped: " + message)


def say(message):
    print("\n== " + message, flush=True)


def run(command, **options):
    if subprocess.call(command, **options):
        stop("this command failed: " + " ".join(command))


def check_tools():
    missing = []
    if sys.version_info < (3, 10):
        missing.append("Python 3.10 or newer")
    for tool, what in (("git", "Git"), ("cmake", "CMake 3.20 or newer")):
        if not shutil.which(tool):
            missing.append(what)
    where = os.path.join(os.environ.get("ProgramFiles(x86)", ""),
                         "Microsoft Visual Studio", "Installer", "vswhere.exe")
    found = os.path.exists(where) and subprocess.check_output(
        [where, "-products", "*", "-version", "[17.0,18.0)", "-requires",
         "Microsoft.VisualStudio.Component.VC.Tools.x86.x64",
         "-property", "installationPath"]).strip()
    if not found:
        missing.append("Visual Studio 2022 C++ build tools")
    try:
        import capstone  # noqa: F401  (the recomp's translator needs it)
    except ImportError:
        missing.append("Capstone (run: py -3 -m pip install capstone)")
    if missing:
        stop("please install first:\n  " + "\n  ".join(missing)
             + "\n\ninstall-tools.cmd installs all of these. Then start the launcher again.")


def check_disc(path):
    """Before anything slow: is this the release we can build?"""
    try:
        disc = xiso.Disc(path)
    except (OSError, ValueError) as error:
        stop(str(error))
    program = disc.contents("default.xbe")
    if program is None:
        stop("the disc image has no default.xbe")
    if hashlib.sha256(program).hexdigest() != XBE_SHA256:
        stop("this is a different release of the game. Only the North American "
             "(USA) disc of ATV Quad Power Racing 2 works so far.")
    return disc


def get_recomp(source):
    if os.path.exists(os.path.join(RUNTIME, "CMakeLists.txt")):
        print("already here")
        return
    if not os.path.exists(os.path.join(RECOMP, ".git")):
        run(["git", "clone", "--no-checkout", source or RECOMP_URL, RECOMP])
    run(["git", "-C", RECOMP, "-c", "core.autocrlf=false", "checkout", "-q",
         RECOMP_COMMIT])
    update = ["git", "-C", RECOMP, "-c", "core.autocrlf=false"]
    if source:
        run(["git", "-C", RECOMP, "config", "submodule.third_party/xboxrecomp.url",
             os.path.join(os.path.abspath(source), "third_party", "xboxrecomp")])
        update += ["-c", "protocol.file.allow=always"]
    run(update + ["submodule", "update", "--init", "--recursive"])


def fits(folder, patch, *options):
    return not subprocess.call(
        ["git", "-C", folder, "apply", "--check", "--ignore-whitespace",
         *options, patch], stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)


def apply_patches():
    for folder, name in PATCHES:
        patch = os.path.join(ROOT, "patches", name)
        if fits(folder, patch, "--reverse"):
            print("already applied: " + name)
        elif fits(folder, patch):
            run(["git", "-C", folder, "apply", "--ignore-whitespace", patch])
            print("applied: " + name)
        else:
            stop("%s does not fit the files in %s. If you changed them, undo "
                 "that or start from a fresh copy." % (name, folder))


def unpack(disc):
    game = os.path.join(RECOMP, "game")
    done = os.path.join(game, "default.xbe")
    if os.path.exists(done):
        print("already unpacked")
        return
    shown = [-1]

    def progress(have, total):
        percent = 100 * have // total
        if percent // 10 > shown[0] // 10:
            shown[0] = percent
            print("  %d%%" % percent, flush=True)

    # default.xbe last: its presence marks a finished unpacking.
    partial = os.path.join(game, "unpacking")
    disc.unpack(partial, progress)
    for name in sorted(os.listdir(partial), key=lambda n: n.lower() == "default.xbe"):
        os.replace(os.path.join(partial, name), os.path.join(game, name))
    os.rmdir(partial)


def build(play):
    command = ["powershell", "-ExecutionPolicy", "Bypass", "-File",
               os.path.join(RECOMP, "rebuild-and-run.ps1"), "-Mode", "Play"]
    run(command + ["-BuildOnly"])
    say("Done. To play, press Play in the launcher, or double-click play.cmd in " + ROOT)
    if play:
        run(["cmd", "/c", os.path.join(ROOT, "play.cmd")])


def main():
    parser = argparse.ArgumentParser(description=__doc__,
                                     formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("iso")
    parser.add_argument("--play", action="store_true")
    parser.add_argument("--recomp-from")
    options = parser.parse_args()

    if sys.platform != "win32":
        stop("only Windows is supported so far.")
    say("Checking tools")
    check_tools()
    say("Checking your disc image")
    disc = check_disc(options.iso)
    say("Getting the recomp")
    get_recomp(options.recomp_from)
    say("Applying our changes")
    apply_patches()
    say("Unpacking your disc (about 1 GB)")
    unpack(disc)
    say("Building the game (the first time takes a while)")
    build(options.play)


if __name__ == "__main__":
    main()
