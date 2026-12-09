#!/usr/bin/env python3
"""QPR2 for Linux: sets your game up from your own disc image and starts it.

    qpr2 setup /path/to/your-game.iso    once: unpacks the disc into your data folder
    qpr2                                 starts the game (a window when started from a menu)
    qpr2 window                          the launcher window
    qpr2 report                          saves a report to send if something does not work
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


def tell(message, error=False):
    """Says something where the player will see it: the terminal if there is one,
    else a small window (zenity or Tk), and always in the launcher log."""
    print(message, flush=True)
    try:
        log = data_folder() / "logs"
        log.mkdir(parents=True, exist_ok=True)
        with open(log / "launcher.log", "a", encoding="utf-8") as made:
            made.write(message + "\n")
    except OSError:
        pass
    if sys.stdout.isatty():
        return
    import shutil
    import subprocess
    if shutil.which("zenity"):
        subprocess.call(["zenity", "--error" if error else "--info", "--no-markup",
                         "--title=QPR2", "--text=" + message])
        return
    try:
        import tkinter
        from tkinter import messagebox
        root = tkinter.Tk()
        root.withdraw()
        (messagebox.showerror if error else messagebox.showinfo)("QPR2", message)
        root.destroy()
    except Exception:
        pass


def choose_disc():
    """A file picker for the disc image, for a player who did not use a terminal."""
    import shutil
    import subprocess
    if shutil.which("zenity"):
        done = subprocess.run(["zenity", "--file-selection", "--title=Choose your game disc image (.iso)",
                               "--file-filter=*.iso *.ISO *.xiso"], capture_output=True, text=True)
        return done.stdout.strip() or None
    try:
        import tkinter
        from tkinter import filedialog
        root = tkinter.Tk()
        root.withdraw()
        path = filedialog.askopenfilename(title="Choose your game disc image (.iso)")
        root.destroy()
        return path or None
    except Exception:
        return None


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
        tell(str(error), True)
        return 1
    program = image.contents("default.xbe")
    if program is None or hashlib.sha256(program).hexdigest() != XBE_SHA256:
        tell("This is not the North American Xbox disc of ATV Quad Power Racing 2.", True)
        return 1
    image.unpack(str(partial), progress)
    game.mkdir(parents=True, exist_ok=True)
    for entry in sorted(partial.iterdir(), key=lambda p: p.name.lower() == "default.xbe"):
        os.replace(entry, game / entry.name)
    partial.rmdir()
    print("Done. Start the game with: qpr2")
    return 0


def missing_pieces(program, env):
    """Asks the system's loader what the program lacks, so the player is told in words."""
    import shutil
    import subprocess
    lib = HERE / "lib"
    if lib.is_dir():
        env["LD_LIBRARY_PATH"] = str(lib) + (":" + env["LD_LIBRARY_PATH"] if env.get("LD_LIBRARY_PATH") else "")
    if not shutil.which("ldd"):
        return None
    try:
        text = subprocess.run(["ldd", str(program)], env=env, capture_output=True, text=True,
                              timeout=30)
    except (OSError, subprocess.SubprocessError):
        return None
    text = text.stdout + text.stderr
    lines = [l.strip() for l in text.splitlines() if "not found" in l]
    if not lines:
        return None
    if any("GLIBC" in l for l in lines):
        return ("This Linux is too old for this build (it needs a newer C library than it has).\n"
                "Try Ubuntu 24.04 / Fedora 40 or newer.\n\n" + "\n".join(lines))
    missing = sorted({l.split()[0] for l in lines})
    return ("QPR2 needs these libraries, which this system does not have:\n  " + "\n  ".join(missing) +
            "\n\nOn Debian/Ubuntu: sudo apt install libsdl2-2.0-0 libvulkan1")


def prepare(options=None):
    """Works out the program and its environment. Returns (program, env, problem)."""
    options = options or {}
    home = data_folder()
    program = HERE / "bin" / "qpr2_recomp"
    if not program.exists():
        return None, None, "The program file is missing: " + str(program)
    env = dict(os.environ)
    if options.get("frame_rate"):
        env["QPR2_FRAME_RATE"] = str(options["frame_rate"])
        env["QPR2_PHYSICS_RATE"] = str(options["frame_rate"])
    if options.get("light"):
        env["RECOMP_RENDER_SCALE"] = "1"
    if options.get("silent"):
        env["SDL_AUDIODRIVER"] = "dummy"
    if options.get("x11"):
        env["SDL_VIDEODRIVER"] = "x11"
    settings = dict(DEFAULTS)
    settings.update(runtime_profile())
    for name, value in settings.items():
        env.setdefault(name, value)
    env.setdefault("QPR2_PHYSICS_RATE", env["QPR2_FRAME_RATE"])
    for variable, folder in (("QPR2_TEXTURES", "textures"), ("RECOMP_FILE_OVERLAY", "files"),
                             ("QPR2_TRACKS", "tracks"), ("QPR2_SCENERY", "scenery")):
        for base in (home / "mods", HERE / "mods"):
            if (base / folder).is_dir():
                env.setdefault(variable, str(base / folder))
                break
    problem = missing_pieces(program, env)
    if not (env.get("DISPLAY") or env.get("WAYLAND_DISPLAY")):
        env.setdefault("RECOMP_HEADLESS", "1")
        env.setdefault("SDL_AUDIODRIVER", "dummy")
    return program, env, problem


def installed():
    return (data_folder() / "game" / "default.xbe").exists()


def report():
    """Writes logs/report.txt: what this computer is and how the last run ended."""
    import platform
    import shutil
    import subprocess
    home = data_folder()
    (home / "logs").mkdir(parents=True, exist_ok=True)
    out = ["QPR2 report", "launcher: " + str(HERE), "python: " + sys.version.split()[0],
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
            out.append("--- %s (last 120 lines)\n%s" % (name, "\n".join(lines[-120:])))
    path = home / "logs" / "report.txt"
    path.write_text("\n".join(out), encoding="utf-8")
    return path


def play(extra):
    if not installed():
        if sys.stdin.isatty() and sys.stdout.isatty():
            print("No game yet. Run: qpr2 setup /path/to/your-game.iso")
            return 1
        return window()
    if not extra and not sys.stdout.isatty():
        return window()
    program, env, problem = prepare()
    if problem:
        tell(problem, True)
        return 1
    home = data_folder()
    (home / "logs").mkdir(parents=True, exist_ok=True)
    os.chdir(home)
    if not sys.stdout.isatty():
        # started from a menu or file manager: keep the game's output in a file
        out = os.open(str(home / "logs" / "game.log"), os.O_WRONLY | os.O_CREAT | os.O_TRUNC, 0o644)
        os.dup2(out, 1)
        os.dup2(out, 2)
    os.execve(str(program), [str(program)] + extra, env)


def window():
    """The launcher window: set up from a disc, play, adjust, save a report."""
    try:
        import tkinter as tk
        from tkinter import filedialog, messagebox, ttk
    except ImportError:
        if not installed():
            disc = choose_disc()
            if disc and setup(disc) == 0:
                return play([])
            return 1
        return play_in_place()
    import subprocess
    import threading
    root = tk.Tk()
    root.title("QPR2")
    root.resizable(False, False)
    frame = ttk.Frame(root, padding=16)
    frame.grid()
    status = tk.StringVar()
    ttk.Label(frame, text="ATV Quad Power Racing 2", font=("TkDefaultFont", 14, "bold")).grid(columnspan=2, sticky="w")
    ttk.Label(frame, textvariable=status, wraplength=380, justify="left").grid(columnspan=2, sticky="w", pady=8)
    rate = tk.StringVar(value="120")
    light, silent, x11 = tk.BooleanVar(), tk.BooleanVar(), tk.BooleanVar()
    ttk.Label(frame, text="Frame rate").grid(row=3, sticky="w")
    ttk.Combobox(frame, textvariable=rate, values=("60", "90", "120", "144", "165", "240"),
                 width=6, state="readonly").grid(row=3, column=1, sticky="w")
    ttk.Checkbutton(frame, text="Lighter graphics (try this if the screen is black or slow)",
                    variable=light).grid(columnspan=2, sticky="w")
    ttk.Checkbutton(frame, text="No sound", variable=silent).grid(columnspan=2, sticky="w")
    ttk.Checkbutton(frame, text="Force X11 (try this if the window stays black)",
                    variable=x11).grid(columnspan=2, sticky="w")
    buttons = ttk.Frame(frame)
    buttons.grid(columnspan=2, pady=(12, 0), sticky="ew")
    state = {"child": None}

    def refresh():
        running = state["child"] is not None and state["child"].poll() is None
        if running:
            status.set("The game is running.")
        elif installed():
            status.set("Ready. Your game files are in " + str(data_folder()))
        else:
            status.set("First time: choose your game disc image (.iso). It is unpacked into " +
                       str(data_folder()) + " once.")
        play_button.config(state="normal" if installed() and not running else "disabled")
        root.after(1000, refresh)

    def do_setup():
        disc = filedialog.askopenfilename(title="Your game disc image (.iso)")
        if not disc:
            return
        status.set("Unpacking your disc. This takes a few minutes...")
        setup_button.config(state="disabled")

        def work():
            try:
                code = setup(disc)
            except Exception as error:
                tell("Setup failed: %s" % error, True)
                code = 1
            root.after(0, lambda: (setup_button.config(state="normal"),
                                   code and messagebox.showerror("QPR2", "Setup did not finish. See " +
                                                                 str(data_folder() / "logs" / "launcher.log"))))
        threading.Thread(target=work, daemon=True).start()

    def do_play():
        program, env, problem = prepare({"frame_rate": rate.get(), "light": light.get(),
                                         "silent": silent.get(), "x11": x11.get()})
        if problem:
            messagebox.showerror("QPR2", problem)
            return
        (data_folder() / "logs").mkdir(parents=True, exist_ok=True)
        log = open(data_folder() / "logs" / "game.log", "wb")
        state["child"] = subprocess.Popen([str(program)], cwd=str(data_folder()), env=env,
                                          stdout=log, stderr=subprocess.STDOUT)

    def do_report():
        path = report()
        root.clipboard_clear()
        root.clipboard_append(path.read_text(encoding="utf-8"))
        messagebox.showinfo("QPR2", "Saved to %s\nand copied to the clipboard." % path)

    setup_button = ttk.Button(buttons, text="Set up from disc...", command=do_setup)
    setup_button.grid(row=0, column=0, padx=(0, 6))
    play_button = ttk.Button(buttons, text="Play", command=do_play)
    play_button.grid(row=0, column=1, padx=(0, 6))
    ttk.Button(buttons, text="Save a report", command=do_report).grid(row=0, column=2)
    refresh()
    root.mainloop()
    child = state["child"]
    if child is not None and child.poll() is None:
        child.terminate()
    return 0


def play_in_place():
    program, env, problem = prepare()
    if problem:
        tell(problem, True)
        return 1
    os.chdir(data_folder())
    os.execve(str(program), [str(program)], env)


def main(argv):
    if argv[:1] == ["setup"] and len(argv) == 2:
        return setup(argv[1])
    if argv[:1] == ["report"]:
        print(report())
        return 0
    if argv[:1] in (["window"], ["--window"]):
        return window()
    if argv[:1] in (["-h"], ["--help"], ["help"]):
        print(__doc__)
        return 0
    return play(argv)


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
