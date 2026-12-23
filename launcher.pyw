"""QPR2 launcher: settings, setup from your own disc image, play and the map
editor. Double-click.

Setting up is tools\\setup_from_iso.py; playing is the recomp's own
rebuild-and-run.ps1 with every choice here passed in the environment, which
wins over settings saved anywhere else. The window draws all its own art: no
game files are used or shipped.
"""
import ctypes
import glob
import json
import math
import os
import re
import shutil
import socket
import subprocess
import sys
import webbrowser

try:
    import tkinter as tk
    from tkinter import filedialog, messagebox, ttk
except ImportError:                     # Linux without python3-tk: see main()
    tk = None

WINDOWS = sys.platform == "win32"
ROOT = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, os.path.join(ROOT, "tools"))
sys.path.insert(0, ROOT)
if WINDOWS:
    import setup_from_iso  # noqa: E402
    RECOMP = os.path.join(ROOT, "recomp")
    DATA = ROOT
    GAME = "qpr2_recomp.exe"
else:
    # Linux: the program and this file may sit in a read-only place (an AppImage);
    # everything that is written goes to the data folder.
    import linux_support as linux  # noqa: E402
    setup_from_iso = None
    DATA = str(linux.data_folder())
    RECOMP = DATA
    GAME = "qpr2_recomp"
LOG = os.path.join(DATA, "logs", "launcher.log")
EDITOR_LOG = os.path.join(DATA, "logs", "editor.log")
TEST_RIDES = os.path.join(DATA, "test-rides")               # copies of a map that start elsewhere, by the map editor
PLAY_REQUEST = os.path.join(DATA, "play-request.json")      # left by the map editor
SAVED = os.path.join(DATA, "launcher.json")
GAME_LOG = os.path.join(DATA, "logs", "game.log")
# The ready-built download has the program already: no build, no tools.
PREBUILT = os.path.exists(os.path.join(ROOT, "prebuilt.txt")) or not WINDOWS


def release_version():
    """The release this copy came from, such as "v1.0.0", for the title and bug
    reports. A copy built from source has none."""
    try:
        with open(os.path.join(ROOT, "prebuilt.txt"), encoding="utf-8") as f:
            word = f.readline().strip()
    except OSError:
        return ""
    return word if word[:1] == "v" and word[1:2].isdigit() else ""


VERSION = release_version()
NAME = "Overpower Racing"
HIDDEN = getattr(subprocess, "CREATE_NO_WINDOW", 0)
TRACKS_DIR = os.path.join(DATA, "mods", "tracks")      # where installed tracks live
SAVE_DIR = os.path.join(RECOMP, "hdd")                 # the game runs from there

BACK, PANEL, FIELD = "#101218", "#171a22", "#232834"
SIDE, HOVER = "#0b0d12", "#2e3443"                      # the menu at the left; what the mouse is over
TEXT, DIM, FAINT = "#eef0f5", "#9aa3b6", "#5b6374"
ACCENT, ACCENT_HI = "#ff7a1a", "#ff9a4d"


def choice(key, label, default, hint, *options):
    """options: (text on the button, saved value, environment it stands for)."""
    return {"kind": "choice", "key": key, "label": label, "default": default,
            "hint": hint, "options": options}


def switch(key, label, default, hint, name):
    return {"kind": "switch", "key": key, "label": label, "default": default,
            "hint": hint, "env": name}


def simple(name, *pairs):
    """Options that each set one environment variable to their own value."""
    return [(text, value, {name: value}) for text, value in pairs]


# The three buttons at the top of Graphics: each sets these at once (the frame rate stays as it is).
NO_EFFECTS = {"atmos": "0", "bloom": "0", "grade": "0", "fxaa": "0", "sharpen": "0", "skylook": "0"}
LOOKS = (("Like the console", dict(NO_EFFECTS, size="1", view="1", aniso="0", aspect="4:3")),
         ("Sharp", dict(NO_EFFECTS, size="auto", view="2", aniso="16")),
         ("Sharp with effects", {"size": "auto", "view": "2", "aniso": "16", "atmos": "1", "bloom": "1", "grade": "1",
                                 "fxaa": "1", "sharpen": "1", "skylook": "1"}))


def rate(value):
    # The race steps once per frame, so both move together to keep its speed.
    return (value if value.isdigit() else "Match my screen", value, {"QPR2_FRAME_RATE": value, "QPR2_PHYSICS_RATE": value})


def sound(text, value, dsp, crosstalk):
    return (text, value, {"RECOMP_APU_GP": dsp, "RECOMP_APU_EP": dsp,
                          "RECOMP_APU_XTLK": crosstalk})


def buffers(text, value, count, samples):
    return (text, value, {"RECOMP_AUDIO_BUF_COUNT": count,
                          "RECOMP_AUDIO_BUF_SAMPLES": samples})


PAGES = (
    ("Graphics", (
        {"kind": "looks", "key": "h_looks", "label": "Quick choice", "default": None,
         "hint": "Sets resolution, view distance, texture sharpness and the Effects page in one go. The two sharp ones "
                 "also pick 16:9 on a wide screen. Everything can still be changed on its own."},
        # Linux has only Vulkan, so the choice is hidden there (and the old Original renderer is gone).
        dict(choice("renderer", "Renderer", "ours",
               "Vulkan is the main renderer and the only one with the extra effects and "
               "frame rates above 60. Direct3D 11 is for a graphics card or driver that "
               "cannot run Vulkan; it plays at 60 without the extras. While a large map "
               "(2 km and up) is installed, Vulkan is used all the same.",
               ("Vulkan", "ours", {"QPR2_LIVE_ONLY": "1", "QPR2_RENDERER": "vulkan"}),
               ("Direct3D 11", "direct3d", {"QPR2_LIVE_ONLY": "1", "QPR2_RENDERER": "d3d11"})),
             hidden=not WINDOWS),
        choice("size", "Resolution", "auto", "Auto suits your screen. Original is "
               "640×480; 2× is 1280×960, 3× 1920×1440, 4× 2560×1920, "
               "5× 3200×2400.",
               *simple("RECOMP_RENDER_SCALE", ("Auto", "auto"), ("Original", "1"),
                       ("2×", "2"), ("3×", "3"), ("4×", "4"), ("5×", "5"))),
        choice("rate", "Frame rate", "60", "Frames per second. The original "
               "console ran races at 60, and 60 is solid. More makes the motion smoother and is experimental; "
               "the game itself still runs at 60, so it plays the same. Match my screen shows as many as your "
               "screen can (leave V-Sync on), also on one with a variable rate (G-Sync, FreeSync).",
               rate("60"), rate("120"), rate("144"), rate("240"), rate("screen")),
        choice("view", "View distance", "1", "How far the track is drawn. Original is "
               "what the game made for the console; higher shows more of big maps "
               "and costs speed.",
               *simple("QPR2_VIEW_DISTANCE", ("Original", "1"), ("2×", "2"),
                       ("3×", "3"), ("4×", "4"), ("6×", "6"))),
        choice("aspect", "Screen shape", "4:3", "4:3 is the original. 16:9 turns on "
               "the game's own widescreen mode.",
               *simple("RECOMP_VIDEO_ASPECT", ("4:3", "4:3"), ("16:9 wide", "16:9"))),
        choice("window", "Window size", "2", "The size the window opens at. It "
               "shrinks to fit your screen.",
               *simple("RECOMP_WINDOW_SCALE", ("Small", "1"), ("Medium", "2"),
                       ("Large", "3"))),
        choice("aniso", "Texture sharpness", "8", "Keeps the ground and walls sharp where "
               "they are seen at a slant (anisotropic filtering). Costs almost nothing on "
               "any graphics card from the last ten years.",
               *simple("QPR2_ANISO", ("Off", "0"), ("2×", "2"), ("4×", "4"), ("8×", "8"),
                       ("16×", "16"))),
        choice("filter", "Scaling", "linear", "How the picture is stretched to the "
               "window: smoothed, or with hard pixel edges.",
               *simple("RECOMP_PRESENT_FILTER", ("Smooth", "linear"), ("Sharp", "point"))),
        switch("fullscreen", "Fullscreen", False, "Start in fullscreen. F11 or "
               "Alt+Enter switches while playing.", "RECOMP_FULLSCREEN"),
        switch("vsync", "V-Sync", True, "Waits for the screen before showing a frame, "
               "which stops tearing.", "RECOMP_PRESENT_VSYNC"),
    )),
    ("Effects", (
        choice("atmos", "Atmosphere", "0", "Extra haze and light drawn over the finished picture; it changes "
               "nothing in the game itself. Subtle fades the far distance into the sky's color, "
               "so big maps feel deeper. Rich also adds soft light shafts coming from the bright "
               "parts of the sky. Can wash out very bright tracks. A small cost in speed.",
               *simple("QPR2_ATMOSPHERE", ("Off", "0"), ("Subtle", "1"), ("Rich", "2"))),
        choice("bloom", "Glow", "0", "Bright spots on the ground, riders and chrome spread a soft "
               "glow, like a camera lens. Strong looks dramatic but can blow out sunny tracks. "
               "Races only; the sky and the on-screen display are left alone.",
               *simple("QPR2_BLOOM", ("Off", "0"), ("Soft", "1"), ("Strong", "2"))),
        choice("grade", "Color and contrast", "0", "A little more contrast and color, "
               "and slightly darker corners (vignette), the way a film is graded. Subtle is a "
               "gentle lift; Strong is a bolder look. Races only. Almost free.",
               *simple("QPR2_GRADE", ("Off", "0"), ("Subtle", "1"), ("Strong", "2"))),
        choice("fxaa", "Edge smoothing (FXAA)", "0", "Softens the jagged staircase edges on "
               "quads, riders and the horizon by blurring them slightly after the picture is "
               "drawn. It also softens fine texture detail a little, so pair it with Sharpen. "
               "Races only. A higher Resolution setting smooths edges even better, at more cost.",
               *simple("QPR2_FXAA", ("Off", "0"), ("On", "1"))),
        choice("sharpen", "Sharpen", "0", "Brings back fine detail in textures, such as "
               "dirt, grass and decals, that smoothing and scaling soften. Subtle is natural; "
               "Strong can show halos around edges. Races only. Pairs well with Edge smoothing.",
               *simple("QPR2_SHARPEN", ("Off", "0"), ("Subtle", "1"), ("Strong", "2"))),
        choice("skylook", "Sky", "0", "Makes the sky richer: clouds stand out more, colors "
               "deepen, and the blue darkens toward the top. Strong can look grainy on some skies. "
               "Races only.",
               *simple("QPR2_SKY", ("Off", "0"), ("Subtle", "1"), ("Strong", "2"))),
        choice("buttons", "Button pictures", "xbox", "Which console's button pictures the "
               "menus and lessons show. The lesson texts still name Xbox buttons.",
               *simple("QPR2_BUTTONS", ("Xbox", "xbox"), ("PlayStation", "playstation"),
                       ("Nintendo", "nintendo"))),
    )),
    ("Advanced", (
        # Only for frame rates above 60; most people never need this.
        choice("objects", "Smooth moving things", "1", "Only matters above 60 fps, which is experimental. Riders and quads are "
               "blended between the game's frames. Off leaves them as drawn (60 a "
               "second) while the camera and track stay smooth; try it if they look "
               "glitchy.", *simple("QPR2_SMOOTH_OBJECTS", ("Off", "0"), ("On", "1"))),
    )),
    ("Sound", (
        {"kind": "slider", "key": "volume", "label": "Volume", "default": 100,
         "hint": "How loud the whole game is. Takes effect the next time you press "
                 "Play.", "env": "RECOMP_AUDIO_VOLUME"},
        choice("engine", "Sound effects", "new",
               "New plays engines, tires and crashes with this project's own "
               "mixer. Original is the console's sound chip. Music is the same.",
               ("Original", "original", {"QPR2_SOUND": "original"}),
               ("New", "new", {"QPR2_SOUND": "new"})),
        {"kind": "slider", "key": "music_volume", "label": "Music",
         "default": 100, "hint": "Only with the new sound.",
         "env": "QPR2_MUSIC_VOLUME"},
        {"kind": "slider", "key": "engine_volume", "label": "Engines and tires",
         "default": 100, "hint": "Only with the new sound effects.",
         "env": "QPR2_ENGINE_VOLUME"},
        {"kind": "slider", "key": "effects_volume", "label": "Hits and crashes",
         "default": 100, "hint": "Only with the new sound effects.",
         "env": "QPR2_EFFECTS_VOLUME"},
        {"kind": "slider", "key": "reverb", "label": "Reverb",
         "default": 40, "hint": "Echo around sounds in the world; 0 is none. Only "
                                "with the new sound effects.", "env": "QPR2_REVERB"},
        choice("mix", "Listening on", "console",
               "Headphones leaves out a filter made for TV speakers. Classic is a "
               "simpler mix without the console's sound programs.",
               sound("Speakers", "console", "1", "1"),
               sound("Headphones", "headphones", "1", "0"),
               sound("Classic", "classic", "0", "0")),
        choice("buffers", "Buffering", "balanced", "If sound crackles, choose Safe. "
               "Low gives the least delay.",
               buffers("Low", "low", "4", "512"),
               buffers("Balanced", "balanced", "6", "1024"),
               buffers("Safe", "safe", "8", "2048")),
    )),
    ("Controls", (
        switch("keyboard", "Keyboard", True, "Lets the keyboard play as well as a "
               "controller.", "RECOMP_KEYBOARD"),
        switch("rumble", "Vibration", True, "Passes the game's rumble to your "
               "controller.", "RECOMP_RUMBLE"),
        choice("deadzone", "Stick deadzone", "0", "Ignores small movements of the "
               "left stick. Raise it if the quad steers by itself.",
               *simple("QPR2_PAD_DZ_L", ("Off", "0"), ("5%", "5"), ("10%", "10"),
                       ("15%", "15"), ("20%", "20"))),
        choice("curve", "Steering feel", "1", "Smooth is gentler near the middle of "
               "the stick. Sharp reacts sooner.",
               *simple("QPR2_PAD_CURVE_L", ("Sharp", "0.75"), ("Linear", "1"),
                       ("Smooth", "1.5"), ("Softer", "2"))),
        choice("trigger", "Trigger start", "0", "How far a trigger is pulled before "
               "it counts.",
               *simple("QPR2_PAD_TRIGGER", ("Off", "0"), ("5%", "5"), ("10%", "10"),
                       ("20%", "20"))),
        switch("swap", "Swap sticks", False, "The left stick does what the right one "
               "did, and the other way round.", "QPR2_PAD_SWAP_STICKS"),
        switch("invert", "Invert right stick", False, "Flips up and down on the right "
               "stick.", "QPR2_PAD_INVERT_RY"),
    )),
)

PAD_CONTROLS = (("dpad_up", "D-pad up"), ("dpad_down", "D-pad down"), ("dpad_left", "D-pad left"),
                ("dpad_right", "D-pad right"), ("start", "Start"), ("back", "Back"),
                ("l3", "Left stick press"), ("r3", "Right stick press"), ("a", "A"), ("b", "B"),
                ("x", "X"), ("y", "Y"), ("black", "Black (left bumper)"), ("white", "White (right bumper)"),
                ("lt", "Left trigger"), ("rt", "Right trigger"))


XI_BUTTONS = ((0x1, "dpad_up"), (0x2, "dpad_down"), (0x4, "dpad_left"), (0x8, "dpad_right"),
              (0x10, "start"), (0x20, "back"), (0x40, "l3"), (0x80, "r3"), (0x100, "black"),
              (0x200, "white"), (0x1000, "a"), (0x2000, "b"), (0x4000, "x"), (0x8000, "y"))


def pad_pressed():
    """Windows: the button (the game's Xbox names) held on any plugged-in controller now; "" if
    none is; None if no controller can be read (none plugged in, or not Windows)."""
    if not WINDOWS:
        return None

    class State(ctypes.Structure):
        _fields_ = [("packet", ctypes.c_uint32), ("buttons", ctypes.c_uint16), ("lt", ctypes.c_ubyte),
                    ("rt", ctypes.c_ubyte), ("axes", ctypes.c_short * 4)]

    try:
        dll = ctypes.windll.xinput1_4
    except (AttributeError, OSError):
        return None
    found, state = False, State()
    for index in range(4):
        if dll.XInputGetState(index, ctypes.byref(state)) != 0:
            continue
        found = True
        for bit, name in XI_BUTTONS:
            if state.buttons & bit:
                return name
        if state.lt > 128:
            return "lt"
        if state.rt > 128:
            return "rt"
    return "" if found else None


def pad_map(control, label):
    """The game's `control` takes its press from any button of the pad, or from nothing."""
    options = [(name, source, {} if source == control else {"QPR2_PAD_MAP_" + control.upper(): source})
               for source, name in PAD_CONTROLS]
    options.append(("Nothing", "none", {"QPR2_PAD_MAP_" + control.upper(): "none"}))
    return dict(choice("map_" + control, "Game's %s" % label, control,
                       "Which button of your controller the game reads as its %s. On Windows, click "
                       "then press the button on your controller (right-click puts it back); "
                       "elsewhere click for the next button, right-click for the last. Xbox names; on a PlayStation "
                       "pad Cross is A, Circle B, Square X, Triangle Y. Every player's pad." % label, *options),
                cycle=True, capture=True)


def pad_port(port):
    """Which controller player `port` + 1 uses: by its number in the list the system gives."""
    options = [("Controller %d" % n, str(n), {} if n == port + 1 else {"QPR2_PAD_PORT%d" % port: str(n)})
               for n in range(1, 5)]
    options.append(("No controller", "0", {"QPR2_PAD_PORT%d" % port: "0"}))
    return dict(choice("port%d" % port, "Player %d uses" % (port + 1), str(port + 1),
                       "Which controller plays as player %d. Controllers are counted in the "
                       "order your system lists them (Windows: the light on a pad; Linux: the "
                       "order they were plugged in). Click for the next one, right-click for "
                       "the last. If two players swap pads, swap their numbers here. Only "
                       "pads plugged in before you press Play are used." % (port + 1), *options),
                cycle=True)


# Windows virtual-key codes: the numbers the game's keyboard map is written in (keyboard_sdl.c turns
# SDL keys into the same ones on Linux). A mouse button is one too: 1 left, 2 right, 4 middle, 5 and 6 side.
KEY_NAMES = {1: "Mouse left", 2: "Mouse right", 4: "Mouse middle", 5: "Mouse side 1", 6: "Mouse side 2",
             8: "Backspace", 9: "Tab", 13: "Enter", 16: "Shift", 17: "Ctrl", 18: "Alt", 19: "Pause",
             20: "Caps Lock", 27: "Esc", 32: "Space", 33: "Page Up", 34: "Page Down", 35: "End",
             36: "Home", 37: "Left", 38: "Up", 39: "Right", 40: "Down", 45: "Insert", 46: "Delete",
             106: "Pad *", 107: "Pad +", 109: "Pad -", 110: "Pad .", 111: "Pad /", 186: ";", 187: "=",
             188: ",", 189: "-", 190: ".", 191: "/", 192: "`", 219: "[", 220: "\\", 221: "]", 222: "'"}
KEY_NAMES.update({v: chr(v) for v in list(range(48, 58)) + list(range(65, 91))})
KEY_NAMES.update({96 + n: "Pad %d" % n for n in range(10)})
KEY_NAMES.update({111 + n: "F%d" % n for n in range(1, 13)})
KEY_SYMS = {"Up": 38, "Down": 40, "Left": 37, "Right": 39, "Return": 13, "KP_Enter": 13, "BackSpace": 8,
            "Tab": 9, "space": 32, "Shift_L": 16, "Shift_R": 16, "Control_L": 17, "Control_R": 17,
            "Alt_L": 18, "Alt_R": 18, "Pause": 19, "Caps_Lock": 20, "Prior": 33, "Next": 34, "End": 35,
            "Home": 36, "Insert": 45, "Delete": 46, "KP_Multiply": 106, "KP_Add": 107,
            "KP_Subtract": 109, "KP_Decimal": 110, "KP_Divide": 111, "semicolon": 186, "equal": 187,
            "comma": 188, "minus": 189, "period": 190, "slash": 191, "grave": 192,
            "bracketleft": 219, "backslash": 220, "bracketright": 221, "apostrophe": 222}
KEY_SYMS.update({"KP_%d" % n: 96 + n for n in range(10)})
KEY_SYMS.update({"F%d" % n: 111 + n for n in range(1, 13)})
# the game's controls, in the order of the runtime's key map: (variable, label, default keys)
KEY_ROWS = (("DPAD_UP", "D-pad up", "38"), ("DPAD_DOWN", "D-pad down", "40"),
            ("DPAD_LEFT", "D-pad left", "37"), ("DPAD_RIGHT", "D-pad right", "39"),
            ("START", "Start", "13"), ("BACK", "Back", "8"), ("L3", "Left stick press", "16"),
            ("R3", "Right stick press", "17"), ("A", "A", "90"), ("B", "B", "88"), ("X", "X", "67"),
            ("Y", "Y", "86"), ("WHITE", "White (right bumper)", "81"), ("BLACK", "Black (left bumper)", "69"),
            ("LT", "Left trigger", "49"), ("RT", "Right trigger", "51"),
            ("LS_UP", "Left stick up", "87,104"), ("LS_DOWN", "Left stick down", "83,98"),
            ("LS_LEFT", "Left stick left", "65,100"), ("LS_RIGHT", "Left stick right", "68,102"),
            ("RS_UP", "Right stick up", "73"), ("RS_DOWN", "Right stick down", "75"),
            ("RS_LEFT", "Right stick left", "74"), ("RS_RIGHT", "Right stick right", "76"))


def key_row(variable, label, default):
    return {"kind": "key", "key": "key_" + variable.lower(), "label": label, "default": default,
            "env": "QPR2_KEY_" + variable,
            "hint": "The key or mouse button that does this. Click a box, then press the key (or a "
                    "mouse button); Esc cancels, right-click empties a box. Two boxes: either does it. "
                    "Names are the Xbox controller's, which the game reads. Player 1 only."}


PAGES += (("Keyboard", ({"kind": "action", "key": "keyreset", "label": "Keyboard and mouse",
                         "default": True, "resets": "key_", "hint": "Puts every key back to the usual ones."},)
           + tuple(key_row(*row) for row in KEY_ROWS)),)
def heading(key, text):
    return {"kind": "heading", "key": key, "label": text, "default": None, "hint": ""}


PAGES += (("Pads", (heading("h_players", "WHO PLAYS"),) + tuple(pad_port(p) for p in range(4)) +
           (heading("h_buttons", "BUTTONS"),
            {"kind": "action", "key": "padreset", "label": "Gamepad buttons", "default": True, "resets": "map_",
             "hint": "Puts every button back to its usual place."}) +
           tuple(pad_map(c, n) for c, n in PAD_CONTROLS)),)
if not WINDOWS:
    PAGES += (("System", (
        choice("video", "Window system", "auto",
               "Auto lets SDL pick. Choose X11 if the window stays black on Wayland.",
               ("Auto", "auto", {"SDL_VIDEODRIVER": ""}),
               ("X11", "x11", {"SDL_VIDEODRIVER": "x11"}),
               ("Wayland", "wayland", {"SDL_VIDEODRIVER": "wayland"})),
        choice("audio", "Sound system", "auto",
               "Auto lets SDL pick (PipeWire and PulseAudio both work). No sound turns "
               "the sound off.",
               ("Auto", "auto", {"SDL_AUDIODRIVER": ""}),
               ("PulseAudio", "pulseaudio", {"SDL_AUDIODRIVER": "pulseaudio"}),
               ("ALSA", "alsa", {"SDL_AUDIODRIVER": "alsa"}),
               ("No sound", "dummy", {"SDL_AUDIODRIVER": "dummy"})),
    )),)
SETTINGS = [setting for _, page in PAGES for setting in page]


def load_choices():
    """Saved choices over the defaults, ignoring anything no longer offered."""
    choices = {s["key"]: s["default"] for s in SETTINGS}
    choices["iso"] = ""
    try:
        with open(SAVED, encoding="utf-8") as f:
            saved = json.load(f)
        for s in SETTINGS:
            value = saved.get(s["key"])
            if s["kind"] == "choice" and value in [o[1] for o in s["options"]]:
                choices[s["key"]] = value
            elif s["kind"] == "switch" and isinstance(value, bool):
                choices[s["key"]] = value
            elif s["kind"] == "slider" and isinstance(value, int):
                choices[s["key"]] = max(0, min(100, value))
            elif s["kind"] == "key" and isinstance(value, str) and re.fullmatch(
                    r"none|\d{1,3}(,\d{1,3})?", value):
                choices[s["key"]] = value
        choices["iso"] = str(saved.get("iso", ""))
    except (OSError, ValueError, AttributeError):
        pass
    return choices


def controllers():
    """How many controllers to tell the game about: the ones plugged in now, at
    least one (the keyboard plays as the first). Split screen needs one each."""
    if not WINDOWS:
        return max(1, min(4, len(glob.glob("/dev/input/js*"))))
    state = (ctypes.c_ubyte * 16)()         # XINPUT_STATE
    try:
        pads = ctypes.windll.xinput1_4
        found = sum(pads.XInputGetState(i, state) == 0 for i in range(4))
    except (AttributeError, OSError):
        found = 0
    return max(1, found)


def auto_scale(lines):
    """The smallest multiple of the original 480 lines that fills the screen."""
    return max(1, min(5, -(-lines // 480)))


def screen_lines():
    if not WINDOWS:
        try:
            return tk._default_root.winfo_screenheight() or 1080
        except (AttributeError, tk.TclError):
            return 1080
    try:
        return ctypes.windll.user32.GetSystemMetrics(1) or 1080
    except (AttributeError, OSError):
        return 1080


def refresh_path():
    """Tools installed since this window opened are not on its PATH yet."""
    try:
        import winreg
    except ImportError:
        return
    parts = os.environ.get("PATH", "").split(os.pathsep)
    for hive, key in ((winreg.HKEY_LOCAL_MACHINE,
                       r"SYSTEM\CurrentControlSet\Control\Session Manager\Environment"),
                      (winreg.HKEY_CURRENT_USER, "Environment")):
        try:
            with winreg.OpenKey(hive, key) as opened:
                value = winreg.QueryValueEx(opened, "Path")[0]
        except OSError:
            continue
        parts += [p for p in os.path.expandvars(value).split(os.pathsep)
                  if p and p not in parts]
    os.environ["PATH"] = os.pathsep.join(parts)


def large_maps():
    """Whether any installed track is a large map: only Vulkan draws their ground."""
    for base in (os.path.join(DATA, "mods", "tracks"), os.path.join(ROOT, "mods", "tracks")):
        if os.path.isdir(base):
            if any(os.path.isfile(os.path.join(base, t, "files", "ground.tiles")) for t in os.listdir(base)):
                return True
    return False


def vulkan_for_large_maps(choices):
    """Direct3D 11 is chosen but cannot be what starts: the track is picked in
    the game, after the renderer has started."""
    return choices["renderer"] != "ours" and large_maps()


def game_environment(choices):
    env = dict(os.environ)
    env.setdefault("RECOMP_USB_PADS", str(controllers()))
    env.pop("QPR2_LIVE", None)
    env.pop("QPR2_LIVE_ONLY", None)
    env["QPR2_MENU_WAYS"] = os.path.join(DATA, "menu-ways.txt")     # how you get to each mode (quick_start.c)
    env["QPR2_SETTINGS_FILE"] = SAVED       # the in-game options screen (F1) keeps its changes here
    for s in SETTINGS:
        if "env" not in s and s["kind"] != "choice":
            continue                            # headings, buttons, the quick choice: nothing for the game itself
        value = choices[s["key"]]
        if s["kind"] == "choice":
            env.update(next(o[2] for o in s["options"] if o[1] == value))
        elif s["kind"] == "switch":
            env[s["env"]] = "1" if value else "0"
        elif s["kind"] == "key":
            if value != s["default"]:       # only keys the player changed; the game has the rest
                env[s["env"]] = value
        else:
            env[s["env"]] = str(value)
    if choices["renderer"] != "ours":       # only Vulkan draws the extra pictures
        env["QPR2_FRAME_RATE"] = env["QPR2_PHYSICS_RATE"] = "60"
    if vulkan_for_large_maps(choices):
        env["QPR2_RENDERER"] = "vulkan"
    if env["RECOMP_RENDER_SCALE"] == "auto":
        env["RECOMP_RENDER_SCALE"] = str(auto_scale(screen_lines()))
    for name in [n for n in env if n.startswith("SDL_") and env[n] == ""]:
        del env[name]                       # "Auto" leaves SDL to decide
    return env


def player_environment(choices):
    """For starting the ready-built program, which has no start script: the
    recomp's own settings, then yours, then any mods folders."""
    if WINDOWS:
        with open(os.path.join(RECOMP, "tools", "qpr2_runtime.psd1"), encoding="utf-8-sig") as f:
            block = re.search(r"Runtime = @\{(.*?)^\s*\}", f.read(), re.S | re.M).group(1)
        env = dict(re.findall(r'(\w+) = "([^"]*)"', block))
    else:
        env = dict(linux.runtime_profile())
    env.update(game_environment(choices))
    if not WINDOWS:
        linux.library_path(env)             # the bundled libraries first
        if not (env.get("DISPLAY") or env.get("WAYLAND_DISPLAY")):
            env.setdefault("RECOMP_HEADLESS", "1")
            env.setdefault("SDL_AUDIODRIVER", "dummy")
    for name, folder in (("QPR2_TEXTURES", "textures"), ("RECOMP_FILE_OVERLAY", "files"),
                         ("QPR2_TRACKS", "tracks")):
        for base in dict.fromkeys((os.path.join(DATA, "mods"), os.path.join(ROOT, "mods"))):
            path = os.path.join(base, folder)
            if os.path.isdir(path):
                env.setdefault(name, path)
                break
    return env


def installed():
    if not WINDOWS:
        return linux.installed()
    return all(os.path.exists(os.path.join(RECOMP, *part)) for part in
               (("build-clean-v1", "Release", GAME), ("game", "default.xbe")))


def unpacked():
    """The map editor works from the game's unpacked files."""
    if not os.path.exists(os.path.join(ROOT, "tools", "track_editor.py")):
        return False
    game = os.path.join(RECOMP, "game")           # (Linux: RECOMP is the data folder)
    # On Linux the loose copy is made from ATV.BAD the first time the editor opens.
    return os.path.isdir(os.path.join(game, "ATV")) or (
        not WINDOWS and os.path.exists(os.path.join(game, "ATV.bad")))


def python():
    if not WINDOWS:
        return sys.executable
    return os.path.join(os.path.dirname(sys.executable), "python.exe")


def free_port():
    """8137 if it is free, so a bookmark keeps working; otherwise any free one."""
    for wanted in (8137, 0):
        with socket.socket() as probe:
            try:
                probe.bind(("127.0.0.1", wanted))
            except OSError:
                continue
            return probe.getsockname()[1]
    return 8137


def answers(port):
    with socket.socket() as probe:
        probe.settimeout(0.2)
        return probe.connect_ex(("127.0.0.1", port)) == 0


def game_running():
    if not WINDOWS:
        if not shutil.which("pgrep"):
            return False
        return subprocess.run(["pgrep", "-x", GAME[:15]], capture_output=True).returncode == 0
    listed = subprocess.run(["tasklist", "/fi", "imagename eq " + GAME, "/nh"],
                            capture_output=True, text=True, creationflags=HIDDEN)
    return GAME in listed.stdout


def keep_logs(log, most=3):
    """Before a run writes its log over the last one: game.log becomes game-1.log, that game-2.log, and so on,
    so a crash can still be looked at after the game was started again."""
    stem, end = os.path.splitext(str(log))
    names = [str(log)] + ["%s-%d%s" % (stem, i, end) for i in range(1, most + 1)]
    for old, new in reversed(list(zip(names, names[1:]))):
        try:
            if os.path.exists(old) and os.path.getsize(old):
                os.replace(old, new)
        except OSError:                                     # another program has it open: it stays as it is
            pass


def bundle(report):
    """logs/report.zip: the report, the whole logs of the last runs, and the newest frame saved with F8
    (src/render/capture.c) with its picture. Gives its path and whether a frame is in it."""
    import zipfile
    folder = os.path.dirname(str(report))
    packed = os.path.join(folder, "report.zip")
    logs = [report, GAME_LOG, *sorted(glob.glob(os.path.splitext(GAME_LOG)[0] + "-?.log")), *sorted(glob.glob(os.path.join(RECOMP, "logs", "clean-v1-*", "run.stderr.log")))[-1:]]
    frame = sorted(glob.glob(os.path.join(folder, "frame-*.qpr2")))[-1:]
    logs += frame + [name[:-5] + ".bmp" for name in frame]
    with zipfile.ZipFile(packed, "w", zipfile.ZIP_DEFLATED) as out:
        for name in logs:
            if os.path.exists(name):
                out.write(name, os.path.basename(str(name)))
    return packed, bool(frame)


class Launcher:
    def __init__(self, window):
        self.window = window
        self.task = None                # (process, what it is) while one runs
        self.editor = None              # (process, port) once it was opened
        self.pick = {}                  # the Studio's test: what to add to the game's settings
        self.testing = None             # the game it started, while that runs
        self.editor_path = "/"          # the Studio page to open
        self.unpacking = False
        window.after(700, self.watch_requests)
        self.read_to = 0
        self.choices = load_choices()
        self.repaints = []
        self.capturing = None           # the key box waiting for a key press
        if self.choices["renderer"] != "ours":
            self.choices["rate"] = "60"
        self.scale = window.winfo_fpixels("1i") / 96.0
        # a screen too small for the window (a phone's remote screen, a TV at 150%): all of it smaller, texts too
        room = min(window.winfo_screenwidth() / 928.0, (window.winfo_screenheight() - 80) / 648.0)
        if room < self.scale:
            self.scale = max(.6, room)
            window.tk.call("tk", "scaling", self.scale * 96 / 72)
        px = self.px

        window.title((NAME + " " + VERSION).strip())
        self.set_icon(window)
        window.configure(bg=BACK)
        window.resizable(True, True)
        window.protocol("WM_DELETE_WINDOW", self.close)
        style = ttk.Style(window)
        style.theme_use("clam")
        style.configure("Q.Horizontal.TProgressbar", troughcolor=BACK, background=ACCENT,
                        bordercolor=BACK, lightcolor=ACCENT, darkcolor=ACCENT,
                        thickness=px(4))

        # the menu at the left: the pages, and Play always in reach
        side = tk.Frame(window, bg=SIDE, width=px(196))
        side.pack(side="left", fill="y")
        side.pack_propagate(False)
        tk.Label(side, text="OVERPOWER\nRACING", bg=SIDE, fg=TEXT, justify="left", anchor="w",
                 font=("Segoe UI Black", 15, "italic")).pack(fill="x", padx=px(18), pady=(px(16), 0))
        tk.Label(side, text=("version " + VERSION) if VERSION else "", bg=SIDE, fg=FAINT, anchor="w",
                 font=("Segoe UI", 8)).pack(fill="x", padx=px(18), pady=(0, px(10)))
        self.play_button = self.flat(side, "PLAY", self.play, bg=ACCENT, fg="#160a00",
                                     hover=ACCENT_HI, font=("Segoe UI", 16, "bold italic"), pady=px(6))
        self.play_button.pack(side="bottom", fill="x", padx=px(14), pady=px(14))

        # beside it: the page's name, the page, what the row under the mouse does, and what is going on
        right = tk.Frame(window, bg=BACK)
        right.pack(side="left", fill="both", expand=True)
        head = self.head = tk.Frame(right, bg=BACK)
        head.pack(fill="x", padx=px(22), pady=(px(16), px(10)))
        self.title = tk.Label(head, bg=BACK, fg=TEXT, font=("Segoe UI Semibold", 16), anchor="w")
        self.title.pack(side="left")
        self.reset_button = self.flat(head, "Reset this page", self.reset_page, bg=FIELD, fg=TEXT, hover=HOVER,
                                      font=("Segoe UI", 9), padx=px(12), pady=px(2))
        foot = tk.Frame(right, bg=BACK)
        foot.pack(side="bottom", fill="x", padx=px(22), pady=(px(4), px(12)))
        strip = tk.Frame(foot, bg=BACK, height=px(6))
        strip.pack(side="bottom", fill="x")
        strip.pack_propagate(False)        # keeps its place while the bar is hidden
        self.bar = ttk.Progressbar(strip, mode="indeterminate",
                                   style="Q.Horizontal.TProgressbar")
        self.status = tk.Label(foot, bg=BACK, fg=TEXT, font=("Segoe UI", 10),
                               wraplength=px(640), anchor="w", justify="left")
        self.status.pack(side="bottom", fill="x", pady=(0, px(4)))
        self.hint = tk.Label(foot, bg=BACK, fg=DIM, font=("Segoe UI", 9), height=3,
                             wraplength=px(640), justify="left", anchor="nw")
        body = self.body = tk.Frame(right, bg=PANEL, height=px(452), width=px(684))
        body.pack(padx=px(22), fill="both", expand=True)
        body.pack_propagate(False)
        # the texts wrap at the window's width
        right.bind("<Configure>", lambda e: [label.configure(wraplength=max(px(300), e.width - px(48)))
                                             for label in (self.hint, self.status)] if e.widget is right else None)

        self.pages, self.tabs, self.page = {}, {}, ""
        for title, names in (("", ["Home"]), ("SETTINGS", sorted((name for name, _ in PAGES), key=lambda n: n in ("Advanced", "System"))), ("YOUR GAME", ["Mods", "Game files"])):
            if title:
                tk.Label(side, text=title, bg=SIDE, fg=FAINT, anchor="w", font=("Segoe UI Semibold", 8)).pack(
                    fill="x", padx=px(18), pady=(px(11), px(3)))
            for name in names:
                tab = tk.Frame(side, bg=SIDE)
                tab.pack(fill="x")
                line = tk.Frame(tab, width=px(4), bg=SIDE)
                line.pack(side="left", fill="y")
                button = self.flat(tab, name, lambda n=name: self.show(n), bg=SIDE, anchor="w",
                                   font=("Segoe UI Semibold", 10), padx=px(13), pady=px(3))
                button.pack(side="left", fill="x", expand=True)
                self.lit(button, lambda n=name: PANEL if n == self.page else SIDE, "#151922")
                self.tabs[name] = (button, line)
                self.pages[name] = tk.Frame(body, bg=BACK if name == "Home" else PANEL)
        self.home_page(self.pages["Home"])
        self.files_page(self.pages["Game files"])
        self.mods_page(self.pages["Mods"])
        for name, settings in PAGES:
            shown = [s for s in settings if not s.get("hidden")]
            inner = self.pages[name]
            if len(shown) > 11 or self.scale < .8:      # more rows than the page is tall (small texts round up): scroll
                inner = self.scrolling(self.pages[name])
            inner.columnconfigure(1, weight=1)
            inner.rowconfigure(99, minsize=px(8))
            for row, setting in enumerate(shown):
                self.add_row(inner, row, setting)

        self.show("Home" if installed() else "Game files")
        self.refresh()
        # one size for every page; the least it can shrink to, on a small screen less
        size = min(px(928), window.winfo_screenwidth()), min(px(648), window.winfo_screenheight() - 80)
        window.geometry("%dx%d" % size)
        window.minsize(*size)

    def px(self, n):
        return int(round(n * self.scale))

    def flat(self, parent, text, command, bg=BACK, fg=DIM, hover=None, **options):
        button = tk.Button(parent, text=text, command=command, bg=bg, fg=fg, bd=0,
                           relief="flat", activebackground=hover or bg,
                           activeforeground=TEXT if bg in (BACK, SIDE) else fg,
                           disabledforeground=FAINT, cursor="hand2",
                           highlightthickness=1, highlightbackground=parent["bg"],
                           highlightcolor=ACCENT_HI, **options)
        if hover:
            self.lit(button, lambda: (ACCENT if button is getattr(self, "play_button", None) else bg), hover)
        return button

    @staticmethod
    def lit(widget, rest, over):
        """Lights a button up while the mouse is on it; rest(): its colour otherwise."""
        widget.bind("<Enter>", lambda _: widget["state"] == "normal" and widget.configure(bg=over), add="+")
        widget.bind("<Leave>", lambda _: widget["state"] == "normal" and widget.configure(bg=rest()), add="+")

    def set_icon(self, window):
        """Our mark in the title bar and the taskbar, instead of the default feather."""
        try:
            if WINDOWS:     # the taskbar groups by program: say this is not python's
                ctypes.windll.shell32.SetCurrentProcessExplicitAppUserModelID("qpr2.recomp.launcher")
            import base64
            import qpr2_icon
            self.icon = tk.PhotoImage(data=base64.b64encode(qpr2_icon.png(64)))
            window.iconphoto(True, self.icon)
        except Exception:           # no icon is better than no launcher
            pass

    def home_page(self, page):
        """The way in: the picture, and the Studio's sections."""
        px = self.px
        art = tk.Canvas(page, height=px(168), width=px(300), bg=BACK, highlightthickness=0)
        art.pack(fill="both", expand=True)
        art.bind("<Configure>", lambda e: self.banner(art, e.width, e.height))
        tk.Label(page, text="MAKE YOUR OWN", bg=BACK, fg=ACCENT_HI, anchor="w",
                 font=("Segoe UI Semibold", 9)).pack(fill="x", pady=(px(14), px(6)))
        cards = tk.Frame(page, bg=BACK)
        cards.pack(fill="x")
        self.cards = {}
        for i, (name, path, text) in enumerate((
                ("Maps", "/", "Race tracks and free-roam maps, up to 10 km wide"),
                ("Vehicles", "/vehicles", "Quads, mowers, karts: body, parts, tires, handling"),
                ("Riders", "/riders", "Build a character from bodies, clothes and hats"),
                ("Music and sounds", "/music", "Your own songs, engines and voices"))):
            card = tk.Frame(cards, bg=PANEL, cursor="hand2", highlightthickness=1, highlightbackground=PANEL,
                            highlightcolor=ACCENT_HI, takefocus=1)
            card.grid(row=i // 2, column=i % 2, sticky="nsew", padx=(0 if i % 2 == 0 else px(5), px(5) if i % 2 == 0 else 0),
                      pady=(0, px(10)))
            picture = tk.Canvas(card, width=px(56), height=px(56), bg=PANEL, highlightthickness=0)
            picture.pack(side="left", padx=(px(14), px(12)), pady=px(14))
            self.card_picture(picture, name)
            words = tk.Frame(card, bg=PANEL)
            words.pack(side="left", fill="both", expand=True, pady=px(12), padx=(0, px(10)))
            top = tk.Frame(words, bg=PANEL)
            top.pack(fill="x")
            title = tk.Label(top, text=name, bg=PANEL, fg=TEXT, anchor="w", font=("Segoe UI Semibold", 12))
            title.pack(side="left")
            count = tk.Label(top, bg=PANEL, fg=ACCENT_HI, anchor="e", font=("Segoe UI Semibold", 9))
            count.pack(side="right")
            about = tk.Label(words, text=text, bg=PANEL, fg=DIM, anchor="nw", justify="left", wraplength=px(212),
                             font=("Segoe UI", 9))
            about.pack(fill="both", expand=True)
            parts = (card, picture, words, top, title, count, about)
            for part in parts:
                part.bind("<Button-1>", lambda _, p=path: self.open_editor(p))
            for event in ("<Return>", "<space>"):
                card.bind(event, lambda _, p=path: self.open_editor(p))

            def tint(colour, parts=parts):
                for part in parts:
                    part.configure(bg=colour)
            card.bind("<Enter>", lambda _, t=tint: t("#1f2430"))

            def left(event, card=card, tint=tint):          # onto one of its own words is not leaving it
                under = card.winfo_containing(event.x_root, event.y_root)
                if not str(under or "").startswith(str(card)):
                    tint(PANEL)
            card.bind("<Leave>", left)
            self.cards[name] = count
        for k in (0, 1):
            cards.columnconfigure(k, weight=1, uniform="cards")
            cards.rowconfigure(k, weight=1, uniform="cards")

    def card_picture(self, art, name):
        """A small drawing for a card, on a 56 by 56 canvas."""
        k = self.px(56) / 56.0
        at = lambda *numbers: [n * k for n in numbers]
        dark = "#160a00"
        art.create_polygon(*at(6, 0, 50, 0, 56, 6, 56, 50, 50, 56, 6, 56, 0, 50, 0, 6), fill="#3a2414", outline="")
        if name == "Maps":
            art.create_polygon(*at(6, 44, 20, 20, 30, 34, 38, 26, 50, 44), fill=ACCENT, outline="")
            art.create_oval(*at(36, 10, 45, 19), fill="#ffd08a", outline="")
            art.create_line(*at(14, 50, 24, 42, 32, 46, 42, 38), fill=TEXT, width=2.4 * k, smooth=True)
        elif name == "Vehicles":
            art.create_polygon(*at(10, 32, 18, 24, 34, 24, 40, 18, 44, 18, 42, 26, 48, 32, 44, 36, 12, 36), fill=ACCENT, outline="")
            for x in (16, 41):
                art.create_oval(*at(x - 9, 28, x + 9, 46), fill=dark, outline=TEXT, width=2 * k)
                art.create_oval(*at(x - 3, 34, x + 3, 40), fill=TEXT, outline="")
        elif name == "Riders":
            art.create_polygon(*at(10, 52, 14, 38, 24, 33, 32, 33, 42, 38, 46, 52), fill=ACCENT, outline="")
            art.create_oval(*at(17, 8, 39, 32), fill="#d9a27c", outline="")
            art.create_arc(*at(15, 5, 41, 33), start=0, extent=180, fill=ACCENT, outline="")
            art.create_rectangle(*at(15, 17, 41, 21), fill=TEXT, outline="")
        else:
            art.create_line(*at(22, 41, 22, 14, 42, 10, 42, 36), fill=TEXT, width=3 * k)
            for x, y in ((17, 42), (37, 37)):
                art.create_oval(*at(x - 6, y - 5, x + 6, y + 5), fill=ACCENT, outline="")

    def count_made(self):
        """What there is of your own, on the cards."""
        def lines(name):
            try:
                with open(os.path.join(DATA, "mods", "files", name), encoding="utf-8") as f:
                    return sum("=" in line and not line.lstrip().startswith("#") for line in f)
            except OSError:
                return 0
        maps = len(glob.glob(os.path.join(TRACKS_DIR, "*", "track.json")))
        for name, n in (("Maps", maps), ("Vehicles", lines("vehicles.txt")), ("Riders", lines("riders.txt"))):
            self.cards[name]["text"] = "%d of yours" % n if n else ""

    def banner(self, art, width, height):
        """The home page's picture, drawn here: a dusk sky, dunes, a quad jumping and speed stripes."""
        k = max(.5, min(height / 168.0, width / 684.0))
        drop = height - 168 * k                             # a taller picture has more sky
        art.delete("all")
        for y in range(height):
            t = y / height
            art.create_line(0, y, width, y, fill="#%02x%02x%02x" % (
                int(22 + 96 * t * t), int(20 + 28 * t * t), int(40 - 10 * t)))
        right = width - 684 * k                             # what stands at the right moves with the width
        at = lambda *numbers: [n * k + (drop if i % 2 else right) for i, n in enumerate(numbers)]
        art.create_oval(*at(438, 62, 558, 182), fill="#ff8a2a", outline="")
        art.create_oval(*at(450, 74, 546, 170), fill="#ffa24d", outline="")
        art.create_polygon(0, height, 0, drop + 128 * k, 150 * k, drop + 112 * k, *at(330, 146, 470, 122, 700, 150, 700, 168), fill="#2a171a", outline="", smooth=False)
        art.create_polygon(0, height, 0, drop + 150 * k, *at(200, 160, 400, 128, 452, 136, 500, 168), fill="#140e13", outline="")
        for i, colour in enumerate((ACCENT, "#ffb067", ACCENT)):
            x = 612 + i * 24
            lean = drop / k * 50 / 168                      # on up to the picture's top
            art.create_polygon(*at(x + 40 + lean, -drop / k, x + 54 + lean, -drop / k, x - 10, 168, x - 24, 168), fill=colour, outline="")
        # the quad and its rider against the sun, nose up
        a, (cx, cy) = -.24, (498, 98)

        def turned(*numbers):
            out = []
            for x, y in zip(numbers[::2], numbers[1::2]):
                out += [cx + x * math.cos(a) - y * math.sin(a), cy + x * math.sin(a) + y * math.cos(a)]
            return at(*out)
        ink = "#0d0a10"
        art.create_polygon(*turned(-40, 2, -26, -8, 4, -8, 16, -16, 26, -16, 40, -2, 34, 8, -30, 10), fill=ink, outline="")
        art.create_line(*turned(18, -14, 12, -30), fill=ink, width=4 * k)
        art.create_line(*turned(5, -31, 17, -27), fill=ink, width=4 * k, capstyle="round")
        art.create_line(*turned(-16, -12, -4, -36), fill=ink, width=12 * k, capstyle="round")
        art.create_line(*turned(-3, -36, 4, -25, 13, -29), fill=ink, width=5 * k, capstyle="round", joinstyle="round")
        art.create_line(*turned(-14, -10, 6, -8, 2, 6), fill=ink, width=8 * k, capstyle="round", joinstyle="round")
        x, y = turned(2, -49)
        art.create_oval(x - 9 * k, y - 9 * k, x + 9 * k, y + 9 * k, fill=ink, outline="")
        art.create_line(*turned(8, -53, 17, -55), fill=ink, width=4 * k, capstyle="round")
        for wheel in (-28, 30):
            x, y = turned(wheel, 12)
            art.create_oval(x - 15 * k, y - 15 * k, x + 15 * k, y + 15 * k, fill=ink, outline="")
            art.create_oval(x - 5 * k, y - 5 * k, x + 5 * k, y + 5 * k, fill="#5a3420", outline="")
        for x, y, r in ((426, 126, 5), (414, 134, 7), (400, 131, 4), (388, 140, 6), (434, 138, 4)):       # dust
            art.create_oval(*at(x - r, y - r, x + r, y + r), fill="#5a3420", outline="")
        for d, colour in ((3, "#000000"), (0, TEXT)):
            art.create_text((22 + d) * k, (44 + d) * k, text="QUAD POWER\nRACING 2", anchor="nw", fill=colour,
                            font=("Segoe UI Black", 26, "italic"))
        art.create_text(24 * k, 22 * k, text="O V E R P O W E R", anchor="nw", fill=ACCENT_HI, font=("Segoe UI", 10, "bold"))

    def reset_page(self):
        """Every setting of the open page as it first was."""
        for setting in dict(PAGES)[self.page]:
            if setting["default"] is not None and setting["kind"] in ("choice", "switch", "slider", "key"):
                self.choices[setting["key"]] = setting["default"]
        self.repaint()
        self.save()
        self.status["text"] = "%s is back to how it first was." % self.page

    def repaint(self):
        for paint in self.repaints:
            try:
                paint()
            except tk.TclError:
                pass

    def add_looks(self, holder, setting):
        """The quick choices of the Graphics page."""
        buttons = []

        def wanted(values):
            values = dict(values)
            if "aspect" not in values and self.window.winfo_screenwidth() > 1.5 * self.window.winfo_screenheight():
                values["aspect"] = "16:9"
            return values

        def pick(values):
            self.choices.update(wanted(values))
            self.repaint()
            self.save()

        def paint():
            for button, values in buttons:
                on = all(self.choices[k] == v for k, v in wanted(values).items())
                button.configure(bg=ACCENT if on else FIELD, fg="#160a00" if on else TEXT,
                                 activebackground=ACCENT_HI if on else HOVER)
        for text, values in LOOKS:
            button = self.flat(holder, text, lambda v=values: pick(v), bg=FIELD, font=("Segoe UI Semibold", 9),
                               padx=self.px(12), pady=self.px(2))
            button.pack(side="left", padx=(self.px(4), 0))
            self.explain(button, setting["hint"])
            buttons.append((button, values))
        self.repaints.append(paint)
        paint()

    def explain(self, widget, text):
        for event in ("<Enter>", "<FocusIn>"):
            widget.bind(event, lambda _: self.hint.configure(text=text), add="+")

    def add_row(self, page, row, setting):
        px = self.px
        if setting["kind"] == "heading":
            tk.Label(page, text=setting["label"], bg=PANEL, fg=ACCENT_HI, anchor="w",
                     font=("Segoe UI Semibold", 9)).grid(row=row, column=0, columnspan=2, sticky="w",
                                                         padx=px(16), pady=(px(10), px(0)))
            return
        name = tk.Label(page, text=setting["label"], bg=PANEL, fg=TEXT,
                        font=("Segoe UI", 10), anchor="w")
        name.grid(row=row, column=0, sticky="w", padx=(px(16), px(10)), pady=px(8))
        self.explain(name, setting["hint"])
        holder = tk.Frame(page, bg=PANEL)
        holder.grid(row=row, column=1, sticky="e", padx=(0, px(14)))
        {"choice": self.add_choice, "switch": self.add_switch, "slider": self.add_slider,
         "key": self.add_key, "action": self.add_reset_keys,
         "heading": self.add_heading, "looks": self.add_looks}[setting["kind"]](holder, setting)

    def add_heading(self, holder, setting):
        pass

    def add_reset_keys(self, holder, setting):
        def reset():
            for s in SETTINGS:
                if s["kind"] in ("key", "choice") and s["key"].startswith(setting["resets"]):
                    self.choices[s["key"]] = s["default"]
            for repaint in self.repaints:
                repaint()
            self.save()
        button = self.flat(holder, "Reset to defaults", reset, bg=FIELD, fg=TEXT, hover="#2e3443",
                           font=("Segoe UI Semibold", 9), padx=self.px(12), pady=self.px(2))
        button.pack()
        self.explain(button, setting["hint"])

    def add_key(self, holder, setting):
        """Two boxes of keys for one control. Click, then press a key or a mouse button."""
        key, boxes = setting["key"], []

        def held():
            value = self.choices[key]
            keys = [int(n) for n in value.split(",")] if value != "none" else []
            return (keys + [0, 0])[:2]

        def store(keys):
            keys = [k for k in keys if k]
            self.choices[key] = ",".join(str(k) for k in keys) or "none"
            for repaint in self.repaints:
                repaint()
            self.save()

        def paint():
            changed = self.choices[key] != setting["default"]
            for slot, button in enumerate(boxes):
                waiting = self.capturing is button
                button.configure(text="press a key..." if waiting else KEY_NAMES.get(held()[slot], "") or "-",
                                 bg=ACCENT if waiting else FIELD,
                                 fg="#160a00" if waiting else (ACCENT_HI if changed else TEXT))

        def done(vk, slot):
            self.capturing = None
            self.window.unbind_all("<KeyPress>")
            self.window.unbind_all("<ButtonPress>")
            if vk:
                keys = held()
                keys[slot] = vk
                store(keys if keys[0] or not keys[1] else keys[::-1])
            for repaint in self.repaints:
                repaint()

        def begin(slot):
            if self.capturing is not None:
                done(0, 0)
            self.capturing = boxes[slot]

            def pressed(event):
                if event.keysym == "Escape":
                    done(0, slot)
                    return "break"
                name = event.keysym
                vk = KEY_SYMS.get(name) or (ord(name.upper()) if len(name) == 1 and name.isalnum() else 0)
                if vk:
                    done(vk, slot)
                return "break"

            def clicked(event):
                vk = {1: 1, 2: 4, 3: 2, 8: 5, 9: 6}.get(event.num, 0)
                if vk:
                    done(vk, slot)
                return "break"
            self.window.bind_all("<KeyPress>", pressed)
            self.window.after(250, lambda: self.window.bind_all("<ButtonPress>", clicked)
                              if self.capturing is boxes[slot] else None)
            for repaint in self.repaints:
                repaint()

        def empty(slot):
            keys = held()
            keys[slot] = 0
            store(keys if keys[0] or not keys[1] else keys[::-1])

        for slot in range(2):
            button = self.flat(holder, "", lambda s=slot: begin(s), bg=FIELD, font=("Segoe UI Semibold", 9),
                               padx=self.px(6), pady=self.px(2))
            button.configure(width=12)
            button.bind("<Button-3>", lambda _, s=slot: empty(s))
            button.pack(side="left", padx=(self.px(3), 0))
            self.explain(button, setting["hint"])
            boxes.append(button)
        self.repaints.append(paint)
        paint()

    def add_choice(self, holder, setting):
        key, buttons = setting["key"], {}
        if setting.get("cycle"):            # one button that steps through a long list
            values = [o[1] for o in setting["options"]]
            names = {o[1]: o[0] for o in setting["options"]}
            button = self.flat(holder, "", None, bg=FIELD, font=("Segoe UI Semibold", 9),
                               padx=self.px(12), pady=self.px(2))
            button.configure(width=16)

            def paint_cycle():
                if self.capturing is button:
                    return
                changed = self.choices[key] != setting["default"]
                button.configure(text=names[self.choices[key]], bg=ACCENT if changed else FIELD,
                                 fg="#160a00" if changed else TEXT)

            def step(by):
                at = values.index(self.choices[key])
                self.choices[key] = values[(at + by) % len(values)]
                for repaint in self.repaints:
                    repaint()
                self.save()

            def capture():
                """Click, then press the controller's button; falls back to stepping through."""
                if self.capturing is button:
                    self.capturing = None
                    paint_cycle()
                    return
                if pad_pressed() is None:           # none plugged in, or not Windows
                    step(1)
                    return
                self.capturing = button
                button.configure(text="press a button...", bg=ACCENT, fg="#160a00")
                armed, ticks = [False], [0]

                def poll():
                    if self.capturing is not button:
                        paint_cycle()
                        return
                    ticks[0] += 1
                    now = pad_pressed()
                    if now == "":
                        armed[0] = True         # wait until what opened this is let go
                    elif now and armed[0]:
                        self.capturing = None
                        self.choices[key] = now
                        for repaint in self.repaints:
                            repaint()
                        self.save()
                        return
                    if ticks[0] > 200:          # 8 seconds
                        self.capturing = None
                        paint_cycle()
                        return
                    self.window.after(40, poll)
                poll()

            def reset():
                self.choices[key] = setting["default"]
                for repaint in self.repaints:
                    repaint()
                self.save()

            if setting.get("capture") and WINDOWS:
                button.configure(command=capture)
                button.bind("<Button-3>", lambda _: reset())
            else:
                button.configure(command=lambda: step(1))
                button.bind("<Button-3>", lambda _: step(-1))
            button.pack()
            self.explain(button, setting["hint"])
            self.repaints.append(paint_cycle)
            paint_cycle()
            return

        def paint():
            for value, button in buttons.items():
                on = value == self.choices[key]
                # above 60 fps is Vulkan's: it draws the extra pictures
                if key == "rate" and value != "60" and self.choices["renderer"] != "ours":
                    button.configure(bg=FIELD, fg=FAINT, state="disabled")
                    continue
                button.configure(bg=ACCENT if on else FIELD, fg="#160a00" if on else DIM,
                                 activebackground=ACCENT_HI if on else "#2e3443",
                                 activeforeground="#160a00" if on else TEXT, state="normal")

        def pick(value):
            self.choices[key] = value
            if key == "renderer" and value != "ours":
                self.choices["rate"] = "60"
            for repaint in self.repaints:
                repaint()
            self.save()

        for text, value, _ in setting["options"]:
            button = self.flat(holder, text, lambda v=value: pick(v), bg=FIELD,
                               font=("Segoe UI Semibold", 9), padx=self.px(7),
                               pady=self.px(1))
            button.pack(side="left", padx=(self.px(2), 0))
            self.explain(button, setting["hint"])
            buttons[value] = button
        self.repaints.append(paint)
        paint()

    def add_switch(self, holder, setting):
        px, key = self.px, setting["key"]
        pill = tk.Canvas(holder, width=px(48), height=px(24), bg=PANEL, cursor="hand2",
                         highlightthickness=1, highlightbackground=PANEL,
                         highlightcolor=ACCENT_HI, takefocus=1)
        pill.pack()

        def paint():
            on = self.choices[key]
            pill.delete("all")
            pill.create_line(px(13), px(13), px(37), px(13), width=px(20),
                             capstyle="round", fill=ACCENT if on else FIELD)
            x = px(37) if on else px(13)
            pill.create_oval(x - px(7), px(6), x + px(7), px(20),
                             fill=TEXT if on else DIM, outline="")

        def flip(_):
            self.choices[key] = not self.choices[key]
            pill.focus_set()
            paint()
            self.save()

        for event in ("<Button-1>", "<space>", "<Return>"):
            pill.bind(event, flip)
        self.explain(pill, setting["hint"])
        self.repaints.append(paint)
        paint()

    def add_slider(self, holder, setting):
        px, key = self.px, setting["key"]
        left, right = px(10), px(230)
        track = tk.Canvas(holder, width=right + left, height=px(24), bg=PANEL,
                          cursor="hand2", highlightthickness=1, highlightbackground=PANEL,
                          highlightcolor=ACCENT_HI, takefocus=1)
        track.pack(side="left")
        number = tk.Label(holder, bg=PANEL, fg=TEXT, width=5, anchor="e",
                          font=("Segoe UI Semibold", 10))
        number.pack(side="left")

        def paint():
            value = self.choices[key]
            x = left + (right - left) * value / 100.0
            track.delete("all")
            track.create_line(left, px(13), right, px(13), width=px(6),
                              capstyle="round", fill=FIELD)
            if value:
                track.create_line(left, px(13), x, px(13), width=px(6),
                                  capstyle="round", fill=ACCENT)
            track.create_oval(x - px(8), px(5), x + px(8), px(21), fill=TEXT, outline="")
            number["text"] = "%d%%" % value

        def put(value):
            self.choices[key] = max(0, min(100, int(round(value))))
            paint()

        def drag(event):
            track.focus_set()
            put((event.x - left) * 100.0 / (right - left))

        def nudge(step):
            put(self.choices[key] + step)
            self.save()

        track.bind("<Button-1>", drag)
        track.bind("<B1-Motion>", drag)
        track.bind("<ButtonRelease-1>", lambda _: self.save())
        track.bind("<Left>", lambda _: nudge(-5))
        track.bind("<Right>", lambda _: nudge(5))
        self.explain(track, setting["hint"])
        self.repaints.append(paint)
        paint()

    def files_page(self, page):
        px = self.px
        tk.Label(page, bg=PANEL, fg=TEXT, font=("Segoe UI", 10), justify="left",
                 anchor="w", wraplength=px(484),
                 text="The game's own files come from your disc image of the North "
                      "American release. Set up unpacks it " +
                      ("on this PC." if PREBUILT else
                       "and builds the game on this PC.")).pack(fill="x", padx=px(16), pady=(px(14), px(8)))
        row = tk.Frame(page, bg=PANEL)
        row.pack(fill="x", padx=px(16))
        self.iso = tk.StringVar(value=self.choices["iso"])
        self.choose_button = self.flat(row, "Choose...", self.choose, bg=FIELD, fg=TEXT,
                                       hover="#2e3443", font=("Segoe UI", 9), padx=px(10))
        self.choose_button.pack(side="right")
        tk.Entry(row, textvariable=self.iso, bg=FIELD, fg=TEXT, insertbackground=TEXT,
                 bd=0, font=("Segoe UI", 9), highlightthickness=1,
                 highlightbackground=FIELD, highlightcolor=ACCENT_HI).pack(
            side="left", fill="x", expand=True, ipady=px(4), padx=(0, px(8)))
        self.setup_button = self.flat(page, "Set up", self.set_up, bg=FIELD, fg=TEXT,
                                      hover="#2e3443", font=("Segoe UI Semibold", 10),
                                      padx=px(22), pady=px(3))
        self.setup_button.pack(side="top", anchor="w", padx=px(16), pady=px(10))
        more = tk.Frame(page, bg=PANEL)
        more.pack(anchor="w", padx=px(16), pady=(0, px(8)))
        for text, command in (("Save a report", self.report), ("Open logs folder", self.open_logs)):
            self.flat(more, text, command, bg=FIELD, fg=TEXT, hover="#2e3443",
                      font=("Segoe UI", 9), padx=px(10)).pack(side="left", padx=(0, px(8)))

        self.log = tk.Text(page, bg=BACK, fg=DIM, bd=0, font=("Consolas", 8),
                           wrap="char", state="disabled", width=10, height=5, highlightthickness=0,
                           padx=px(8), pady=px(6))
        self.log.pack(fill="both", expand=True, padx=px(16), pady=(0, px(16)))

    def mods_page(self, page):
        px = self.px
        tk.Label(page, bg=PANEL, fg=TEXT, font=("Segoe UI", 10), justify="left", anchor="w",
                 wraplength=px(484),
                 text="Maps made in the Studio. Share one as a single file, or install "
                      "one someone sent you. In the game, your race tracks follow the "
                      "originals on the track screen.").pack(fill="x", padx=px(16), pady=(px(14), px(8)))
        row = tk.Frame(page, bg=PANEL)
        row.pack(fill="both", expand=True, padx=px(16))
        side = tk.Frame(row, bg=PANEL)
        side.pack(side="right", fill="y", padx=(px(10), 0))
        for text, command in (("Install...", self.mod_install), ("Share...", self.mod_share),
                              ("Remove", self.mod_remove), ("Open folder", self.mod_folder)):
            self.flat(side, text, command, bg=FIELD, fg=TEXT, hover="#2e3443",
                      font=("Segoe UI", 9), padx=px(12), pady=px(3)).pack(fill="x", pady=(0, px(6)))
        self.mod_list = tk.Listbox(row, bg=FIELD, fg=TEXT, bd=0, highlightthickness=0,
                                   selectbackground=ACCENT, selectforeground="#160a00",
                                   font=("Segoe UI", 10), activestyle="none", height=10)
        self.mod_list.pack(side="left", fill="both", expand=True)
        self.mod_note = tk.Label(page, bg=PANEL, fg=DIM, font=("Segoe UI", 9), anchor="w")
        self.mod_note.pack(fill="x", padx=px(16), pady=(px(8), px(4)))
        tk.Label(page, bg=PANEL, fg=TEXT, font=("Segoe UI", 10), justify="left", anchor="w",
                 wraplength=px(484),
                 text="Move everything you made (maps, vehicles, riders, music, sounds, library) "
                      "and your game save to another of your computers.").pack(fill="x", padx=px(16))
        whole = tk.Frame(page, bg=PANEL)
        whole.pack(anchor="w", padx=px(16), pady=(px(6), px(12)))
        for text, command in (("Export all...", self.export_all), ("Import all...", self.import_all)):
            self.flat(whole, text, command, bg=FIELD, fg=TEXT, hover="#2e3443",
                      font=("Segoe UI", 9), padx=px(12), pady=px(3)).pack(side="left", padx=(0, px(8)))
        self.mod_rows = []
        self.mod_refresh()

    def mod_refresh(self):
        import modpack
        self.mod_rows = modpack.listing(TRACKS_DIR)
        self.mod_list.delete(0, "end")
        for t in self.mod_rows:
            who = "  by " + t["author"] if t["author"] else ""
            self.mod_list.insert("end", "%s   (%s, %.1f MB)%s" % (t["name"], t["mode"], t["megabytes"], who))
        self.mod_note["text"] = ("" if self.mod_rows else
                                 "No maps of your own yet. Make one in the Studio, or press Install.")

    def mod_chosen(self):
        picked = self.mod_list.curselection()
        return self.mod_rows[picked[0]] if picked else None

    def mod_install(self):
        import modpack
        path = filedialog.askopenfilename(title="Install a track",
                                          filetypes=[("Track pack", "*.qpr2mod"), ("All files", "*.*")])
        if not path:
            return
        try:
            name = modpack.install(path, TRACKS_DIR)
        except modpack.PackError as e:
            if "already installed" in str(e) and messagebox.askyesno(NAME, str(e) + "\n\nReplace it?"):
                try:
                    name = modpack.install(path, TRACKS_DIR, replace=True)
                except modpack.PackError as e2:
                    messagebox.showerror(NAME, str(e2))
                    return
            else:
                if "already installed" not in str(e):
                    messagebox.showerror(NAME, str(e))
                return
        self.mod_refresh()
        self.status["text"] = "Installed \"%s\". Restart the game to see it." % name

    def mod_share(self):
        import modpack
        t = self.mod_chosen()
        if not t:
            self.status["text"] = "Pick a track in the list first."
            return
        path = filedialog.asksaveasfilename(title="Save the track pack", defaultextension=".qpr2mod",
                                            initialfile=t["folder"] + ".qpr2mod",
                                            filetypes=[("Track pack", "*.qpr2mod")])
        if path:
            try:
                modpack.pack(os.path.join(TRACKS_DIR, t["folder"]), path)
                self.status["text"] = "Saved " + os.path.normpath(path)
            except (modpack.PackError, OSError) as e:
                messagebox.showerror(NAME, str(e))

    def mod_remove(self):
        import modpack
        t = self.mod_chosen()
        if t and messagebox.askyesno(NAME, "Remove \"%s\"? You can get it back in the Studio's Map library." % t["name"]):
            try:
                modpack.remove(TRACKS_DIR, t["folder"])
            except (modpack.PackError, OSError) as e:
                messagebox.showerror(NAME, str(e))
            self.mod_refresh()

    def busy_for_mods(self):
        """A running game or editor holds files open and would write over an import."""
        if self.task or (self.editor and self.editor[0].poll() is None):
            messagebox.showinfo(NAME, "Close the game first. If the Studio is open, "
                                        "save there, then close this launcher and open it again.")
            return True
        return False

    def working(self, message, job, done):
        """Runs `job` off the window's thread behind a box that takes the clicks."""
        import threading
        import modpack
        box = tk.Toplevel(self.window, bg=PANEL)
        box.title(NAME)
        box.resizable(False, False)
        box.transient(self.window)
        box.protocol("WM_DELETE_WINDOW", lambda: None)
        tk.Label(box, bg=PANEL, fg=TEXT, font=("Segoe UI", 10), text=message,
                 padx=self.px(28), pady=self.px(18)).pack()
        box.grab_set()
        result = []

        def run():
            try:
                result.append((job(), None))
            except (modpack.PackError, OSError) as e:
                result.append((None, str(e)))
            except Exception as e:                  # a damaged file: say so, do not hang
                result.append((None, "That did not work: %s" % e))

        def wait():
            if not result:
                self.window.after(100, wait)
                return
            box.destroy()
            value, error = result[0]
            if error:
                messagebox.showerror(NAME, error)
            else:
                done(value)

        threading.Thread(target=run).start()
        wait()

    def export_all(self):
        import modpack
        if self.busy_for_mods():
            return
        path = filedialog.asksaveasfilename(title="Save everything you made",
                                            defaultextension=modpack.SETUP_EXTENSION,
                                            initialfile="my-mods" + modpack.SETUP_EXTENSION,
                                            filetypes=[("Everything", "*" + modpack.SETUP_EXTENSION)])
        if not path:
            return

        def done(value):
            out, count = value
            messagebox.showinfo(NAME, "Saved %d files to\n%s\n\nIt holds some of the game's own data "
                                        "with your changes, so keep it to your own computers."
                                % (count, os.path.normpath(out)))

        self.working("Exporting...", lambda: modpack.export_setup(os.path.join(DATA, "mods"), path, SAVE_DIR), done)

    def import_all(self):
        import modpack
        if self.busy_for_mods():
            return
        path = filedialog.askopenfilename(title="Import everything",
                                          filetypes=[("Everything", "*" + modpack.SETUP_EXTENSION),
                                                     ("All files", "*.*")])
        if not path or not messagebox.askyesno(
                NAME, "This replaces the maps, vehicles, riders, music, sounds, records and game "
                        "save you have here with those in the file. What you have now is moved to a "
                        "\"mods-backups\" folder, not deleted.\n\nImport?"):
            return

        def done(backup):
            self.mod_refresh()
            messagebox.showinfo(NAME, "Imported." + ("\n\nWhat you had is in\n%s"
                                        % os.path.normpath(backup) if backup else ""))

        self.working("Importing...", lambda: modpack.import_setup(path, os.path.join(DATA, "mods"), SAVE_DIR), done)

    def mod_folder(self):
        os.makedirs(TRACKS_DIR, exist_ok=True)
        if WINDOWS:
            os.startfile(TRACKS_DIR)
        else:
            subprocess.Popen(["xdg-open", TRACKS_DIR], stderr=subprocess.DEVNULL)

    def scrolling(self, page):
        """A frame inside `page` that scrolls with the mouse wheel and a thin bar."""
        canvas = tk.Canvas(page, bg=PANEL, highlightthickness=0, bd=0)
        bar = tk.Scrollbar(page, orient="vertical", command=canvas.yview, width=self.px(8),
                           bg=FIELD, troughcolor=PANEL, bd=0, highlightthickness=0,
                           activebackground=ACCENT)
        canvas.configure(yscrollcommand=bar.set)
        bar.pack(side="right", fill="y")
        canvas.pack(side="left", fill="both", expand=True)
        inner = tk.Frame(canvas, bg=PANEL)
        window = canvas.create_window(0, 0, window=inner, anchor="nw")
        inner.bind("<Configure>", lambda _: canvas.configure(scrollregion=canvas.bbox("all")))
        canvas.bind("<Configure>", lambda e: canvas.itemconfigure(window, width=e.width))

        def wheel(event):
            if event.num == 4 or getattr(event, "delta", 0) > 0:
                canvas.yview_scroll(-2, "units")
            else:
                canvas.yview_scroll(2, "units")

        def enter(_):
            for sequence in ("<MouseWheel>", "<Button-4>", "<Button-5>"):
                canvas.bind_all(sequence, wheel)

        def leave(_):
            for sequence in ("<MouseWheel>", "<Button-4>", "<Button-5>"):
                canvas.unbind_all(sequence)
        page.bind("<Enter>", enter)
        page.bind("<Leave>", leave)
        return inner

    def show(self, name):
        self.page = name
        for other, page in self.pages.items():
            page.pack_forget()
            button, line = self.tabs[other]
            button.configure(fg=TEXT if other == name else DIM, bg=PANEL if other == name else SIDE)
            line.configure(bg=ACCENT if other == name else SIDE)
        settings = name in dict(PAGES)
        self.head.pack_forget()
        self.hint.pack_forget()
        self.reset_button.pack_forget()
        if name != "Home":                      # its picture is its title
            self.title["text"] = name
            self.head.pack(fill="x", padx=self.px(22), pady=(self.px(16), self.px(10)), before=self.body)
        self.body.pack_configure(pady=(self.px(20) if name == "Home" else 0, 0))
        if settings:
            self.reset_button.pack(side="right")
            self.hint.pack(side="bottom", fill="x", pady=(self.px(8), self.px(2)))
        self.pages[name].pack(fill="both", expand=True)
        self.hint.configure(text="Point at a setting to see what it does." if settings else "")
        if name == "Home":
            self.count_made()

    def save(self):
        self.choices["iso"] = self.iso.get().strip()
        try:
            with open(SAVED, "w", encoding="utf-8") as f:
                json.dump(self.choices, f, indent=1)
        except OSError as e:
            self.status["text"] = "Could not save your settings: %s" % e

    def refresh(self, message=None):
        stale = WINDOWS and installed() and setup_from_iso.updated_since_setup()
        ready, busy = installed() and not stale, self.task is not None
        if message is None:
            message = ("Ready to play." if ready else
                       "Updated. Press Set up once more under Game files." if stale else
                       "Not set up yet. Choose your disc image, then press Set up.")
        self.status["text"] = message
        for button, on in ((self.setup_button, not busy),
                           (self.choose_button, not busy),
                           (self.play_button, ready and not busy)):
            button["state"] = "normal" if on else "disabled"
        self.play_button["bg"] = ACCENT if ready and not busy else FIELD

    def report(self):
        """Saves what this computer is and how the last run ended, and copies it."""
        path = linux.report() if not WINDOWS else self.windows_report()
        text = open(path, encoding="utf-8").read()
        self.window.clipboard_clear()
        self.window.clipboard_append(text)
        try:
            packed, frame = bundle(path)
        except OSError as error:
            return messagebox.showinfo(NAME, "Saved to %s\nand copied to the clipboard. It could not be packed "
                                               "together with the log (%s)." % (path, error))
        messagebox.showinfo(NAME, "Saved to %s\n(%.1f MB: the report, the game's log%s). Send that file if something "
                                    "does not work. The report alone is also on the clipboard."
                                    % (packed, os.path.getsize(packed) / 1048576,
                                       " and the picture you saved with F8" if frame else
                                       "; press F8 in the game while something looks wrong to add the picture"))

    def windows_report(self):
        """What this PC is, the settings in use and how the last run ended, in logs\\report.txt.
        Your home folder name is replaced by ~ and the disc image path is left out."""
        import platform
        home = os.path.expanduser("~")
        out = ["QPR2 report " + VERSION, "launcher folder: " + ROOT, "python: " + sys.version.split()[0],
               "machine: " + platform.platform()]
        try:
            gpu = subprocess.run(
                ["powershell", "-NoProfile", "-Command",
                 "Get-CimInstance Win32_VideoController | ForEach-Object { $_.Name + ' ' + $_.DriverVersion }"],
                capture_output=True, text=True, timeout=30, creationflags=HIDDEN).stdout.strip()
            out.append("graphics: " + gpu)
        except (OSError, subprocess.SubprocessError):
            pass
        shown = {k: v for k, v in self.choices.items() if k != "iso"}
        out.append("settings: " + json.dumps(shown, sort_keys=True))
        for path, name in ((LOG, "launcher.log"), (GAME_LOG, "game.log")):
            if os.path.exists(path):
                with open(path, encoding="utf-8", errors="replace") as f:
                    lines = [l.rstrip() for l in f if "DMA_PUT" not in l]
                out.append("--- %s (last 500 lines)\n%s" % (name, "\n".join(lines[-500:])))
        # a game started from source writes its log into the newest run folder of the recomp
        runs = sorted(glob.glob(os.path.join(RECOMP, "logs", "clean-v1-*", "run.stderr.log")))
        if runs:
            with open(runs[-1], encoding="utf-8", errors="replace") as f:
                lines = [l.rstrip() for l in f if "DMA_PUT" not in l]
            out.append("--- %s (last 700 lines)\n%s" % (os.path.relpath(runs[-1], ROOT), "\n".join(lines[-700:])))
            # the test logs come in short windows that scroll out of the last lines: keep the latest of each kind
            tags = ("[TRACE]", "[GAMEFRAME]", "[SHAPES]", "[DECALS]", "[VIEWS]", "[SKY]", "[SEQ]", "[SHOWN]")
            kept = [l for l in lines if l.startswith(tags)]
            if kept:
                out.append("--- test log lines of the same run (last %d of %d)\n%s" % (min(len(kept), 2500), len(kept),
                                                                                       "\n".join(kept[-2500:])))
        text = "\n".join(out).replace(home, "~")
        path = os.path.join(DATA, "logs", "report.txt")
        os.makedirs(os.path.dirname(path), exist_ok=True)
        with open(path, "w", encoding="utf-8") as f:
            f.write(text)
        return path

    def open_logs(self):
        folder = os.path.join(DATA, "logs")
        os.makedirs(folder, exist_ok=True)
        if WINDOWS:
            os.startfile(folder)
        else:
            subprocess.Popen(["xdg-open", folder])

    def choose(self):
        path = filedialog.askopenfilename(
            title="Your disc image", filetypes=[("Disc image", "*.iso *.xiso"),
                                                ("All files", "*.*")])
        if path:
            self.iso.set(os.path.normpath(path))
            self.save()

    def start(self, what, command, message, env=None, cwd=ROOT, log=LOG):
        os.makedirs(os.path.dirname(log), exist_ok=True)
        if log == GAME_LOG:
            keep_logs(log)
        # To a file, not a pipe: closing the launcher must not break the game.
        with open(log, "wb") as out:
            process = subprocess.Popen(command, stdout=out, stderr=subprocess.STDOUT,
                                       stdin=subprocess.DEVNULL, cwd=cwd, env=env,
                                       creationflags=HIDDEN)
        self.task = (process, what)
        self.log_path = log
        self.read_to = 0
        self.log["state"] = "normal"
        self.log.delete("1.0", "end")
        self.log["state"] = "disabled"
        self.bar.pack(fill="x")
        self.bar.start(12)
        self.refresh(message)
        self.watch()

    def set_up(self):
        iso = self.iso.get().strip()
        if not os.path.isfile(iso):
            messagebox.showinfo(NAME, "Choose your disc image first.")
            return
        self.save()
        if not WINDOWS:
            self.start("setup", [python(), "-u", os.path.join(ROOT, "tools", "linux_support.py")
                                 if os.path.exists(os.path.join(ROOT, "tools", "linux_support.py"))
                                 else os.path.join(ROOT, "linux_support.py"), "setup", iso],
                       "Setting up. Unpacking your disc takes a minute or two.")
            return
        script = [python(), "-u", os.path.join(ROOT, "tools", "setup_from_iso.py"), iso]
        if PREBUILT:
            self.start("setup", script + ["--unpack-only"],
                       "Setting up. Unpacking your disc takes a minute or two.")
            return
        refresh_path()
        missing = setup_from_iso.missing_tools()
        if missing:
            if messagebox.askyesno(NAME, "Building the game needs these free tools "
                                   "first:\n\n" + "\n".join(missing) + "\n\nInstall them now?"):
                os.startfile(os.path.join(ROOT, "install-tools.cmd"))
                self.status["text"] = "When the install window says Done, press Set up again."
            return
        self.start("setup", script, "Setting up. The first time takes several minutes.")

    def watch_requests(self):
        """The map editor's Test buttons leave a note here: start the game straight
        in that track, or in the copy of it that starts where they said."""
        try:
            if os.path.exists(PLAY_REQUEST):
                with open(PLAY_REQUEST, encoding="utf-8") as f:
                    wanted = json.load(f)
                os.remove(PLAY_REQUEST)
                self.end_test()
                if self.task is None or self.task[0].poll() is not None:
                    self.pick = {"QPR2_TRACK_PICK": wanted.get("track", "").lstrip("@"), "QPR2_TRACK_GO": "1"}
                    if wanted.get("vehicle"):           # the Vehicle Studio's button
                        self.pick = {"QPR2_VEHICLE_PICK": wanted["vehicle"]}
                        if wanted.get("show"):          # one of your animations, over and over
                            self.pick["QPR2_MOVE_SHOW"] = str(wanted["show"])
                    if wanted.get("rider"):             # and the one on a rider's page
                        self.pick = {"QPR2_RIDER_PICK": wanted["rider"]}
                    if wanted.get("tracks"):
                        self.pick["QPR2_TRACKS"] = wanted["tracks"]
                    self.clear_rides(wanted.get("tracks", ""))
                    try:
                        self.play()
                    finally:
                        self.pick = {}
                    if self.task and self.task[1] == "play" and self.task[0].poll() is None:
                        self.testing = self.task[0]
        except (OSError, ValueError):
            pass
        finally:                                # whatever happened: the next Try in game is heard too
            self.window.after(700, self.watch_requests)

    def end_test(self):
        """Another test while the game of the last one is still open: that one closes. A game
        started with Play is never touched."""
        game, self.testing = self.testing, None
        if game is None or game.poll() is not None:
            return
        if WINDOWS:             # the start script and the game under it
            subprocess.run(["taskkill", "/f", "/t", "/pid", str(game.pid)], capture_output=True, creationflags=HIDDEN)
        else:
            game.terminate()
        try:
            game.wait(5)
        except subprocess.TimeoutExpired:
            game.kill()
            game.wait()

    def clear_rides(self, keep):
        """The copies of earlier tests (editor: copy_for_test), but for the one to start now."""
        try:
            for name in os.listdir(TEST_RIDES):
                folder = os.path.join(TEST_RIDES, name)
                if name.startswith("ride-") and not os.path.abspath(keep or "-").startswith(folder + os.sep):
                    shutil.rmtree(folder, ignore_errors=True)
        except OSError:
            pass

    def play(self):
        if game_running():
            messagebox.showinfo(
                NAME,
                "The game is already running.\n\nA track you saved in the editor is read again when you "
                "leave the race (Pause, Quit) and choose the track again. Restart alone keeps the old one.")
            return
        self.save()
        if not WINDOWS:
            env = player_environment(self.choices)
            env.update(self.pick)
            problem = linux.missing_pieces(env)
            if problem:
                messagebox.showerror(NAME, problem)
                return
            self.start("play", [str(linux.program())],
                       "Playing. The first start on a PC is slow for a few minutes.",
                       env, cwd=DATA, log=GAME_LOG)
            return
        if PREBUILT:
            self.start("play", [os.path.join(RECOMP, "build-clean-v1", "Release", GAME)],
                       self.playing("Playing. The first start on a PC is slow for a few minutes."),
                       dict(player_environment(self.choices), **self.pick),
                       cwd=RECOMP, log=GAME_LOG)
            return
        self.start("play", [shutil.which("powershell") or "powershell", "-NoProfile",
                            "-ExecutionPolicy", "Bypass", "-File",
                            os.path.join(RECOMP, "rebuild-and-run.ps1"), "-Mode", "Play"],
                   self.playing("Starting the game. The first start on a PC is slow for a few minutes."),
                   dict(game_environment(self.choices), **self.pick))

    def playing(self, message):
        if vulkan_for_large_maps(self.choices):
            return ("Using Vulkan, not Direct3D 11: you have a large map, and only Vulkan draws its ground. "
                    + message)
        return message

    def open_editor(self, path="/"):
        """Starts the Studio's own small web server and opens a page of it."""
        self.editor_path = path
        if not unpacked():
            self.show("Game files")
            self.status["text"] = "The Studio needs the game's files first: choose your disc image, then press Set up."
            return
        if self.unpacking:
            return
        if self.editor and self.editor[0].poll() is None:
            webbrowser.open("http://127.0.0.1:%d%s" % (self.editor[1], path))
            return
        game = os.path.join(RECOMP, "game")
        if not os.path.isdir(os.path.join(game, "ATV")):
            self.unpack_for_editor(game)
            return
        self.start_editor()

    def unpack_for_editor(self, game):
        """The editor wants the game's files loose, as the Windows build makes them
        while building. Done once, from ATV.BAD, the first time the editor opens."""
        script = os.path.join(ROOT, "tools", "bahhhd_extract.py")
        if not os.path.exists(script):
            self.status["text"] = "This download has no unpacker for the Studio."
            return
        target = os.path.join(game, "ATV")
        partial = target + ".unpacking"
        shutil.rmtree(partial, ignore_errors=True)
        os.makedirs(os.path.dirname(EDITOR_LOG), exist_ok=True)
        with open(EDITOR_LOG, "wb") as out:
            process = subprocess.Popen(
                [python(), "-u", script, os.path.join(game, "ATV.bad"), "-o", partial],
                stdout=out, stderr=subprocess.STDOUT, stdin=subprocess.DEVNULL, creationflags=HIDDEN)
        self.unpacking = True
        self.status["text"] = "Unpacking the game's files for the Studio (once, a minute or two)..."
        self.await_unpack(process, partial, target)

    def await_unpack(self, process, partial, target):
        if process.poll() is None:
            self.window.after(500, self.await_unpack, process, partial, target)
            return
        self.unpacking = False
        if process.returncode == 0 and os.path.isdir(partial):
            os.rename(partial, target)
            self.start_editor()
        else:
            shutil.rmtree(partial, ignore_errors=True)
            self.status["text"] = "Could not unpack the game's files. See " + EDITOR_LOG

    def start_editor(self):
        port = free_port()
        os.makedirs(os.path.dirname(EDITOR_LOG), exist_ok=True)
        with open(EDITOR_LOG, "wb") as out:
            process = subprocess.Popen(
                [python(), "-u", os.path.join(ROOT, "tools", "track_editor.py")],
                stdout=out, stderr=subprocess.STDOUT, stdin=subprocess.DEVNULL,
                cwd=ROOT, env=dict(os.environ, PORT=str(port),
                         QPR2_MODS_HOME=os.path.join(DATA, "mods"),
                         QPR2_GAME=os.path.join(RECOMP, "game"),
                         QPR2_PLAY_REQUEST=PLAY_REQUEST), creationflags=HIDDEN)
        self.editor = (process, port)
        self.status["text"] = "Opening the Studio in your web browser..."
        self.await_editor(50)

    def await_editor(self, tries):
        process, port = self.editor
        if answers(port):
            webbrowser.open("http://127.0.0.1:%d%s" % (port, self.editor_path))
            self.status["text"] = ("The Studio is open at http://127.0.0.1:%d. Keep this "
                                   "window open while you use it." % port)
        elif process.poll() is None and tries:
            self.window.after(200, self.await_editor, tries - 1)
        else:
            self.status["text"] = "The Studio did not start. See " + EDITOR_LOG

    def watch(self):
        process, what = self.task
        finished = process.poll()
        try:
            # the game's own log is long; only the others are shown
            if self.log_path == GAME_LOG:
                raise OSError
            with open(LOG, "rb") as f:
                f.seek(self.read_to)
                new = f.read()
            self.read_to += len(new)
        except OSError:
            new = b""
        if new:
            text = new.decode("utf-8", "replace").replace("\r\n", "\n").replace("\r", "\n")
            self.log["state"] = "normal"
            self.log.insert("end", text)
            self.log.see("end")
            self.log["state"] = "disabled"
            steps = [line[3:] for line in text.split("\n") if line.startswith("== ")]
            if what == "setup" and steps:
                self.status["text"] = steps[-1]
        if finished is None:
            self.window.after(300, self.watch)
            return
        self.task = None
        self.bar.stop()
        self.bar.pack_forget()
        if what != "setup":
            self.take_in_game_changes()
        if what == "setup":
            self.refresh("Set up. Press Play." if finished == 0 else
                         "Setup did not finish. The reason is under Game files.")
        else:
            self.refresh(None if finished == 0 else
                         "The game closed with code %d. Details are in %s." % (finished,
                             os.path.join("logs", "game.log") if self.log_path == GAME_LOG else "Game files"))

    def take_in_game_changes(self):
        """The game's own options screen (F1) writes what it changed into the
        settings file; show those values here, so the next save keeps them."""
        iso = self.choices.get("iso", "")
        self.choices.update(load_choices())
        self.choices["iso"] = iso
        self.repaint()

    def close(self):
        editing = self.editor and self.editor[0].poll() is None
        if editing and not messagebox.askokcancel(
                NAME, "This also closes the Studio. Unsaved changes there are "
                        "lost.\n\nClose?"):
            return
        if self.task and self.task[1] == "setup":
            if not messagebox.askyesno(NAME, "Stop setting up?"):
                return
            if WINDOWS:
                subprocess.run(["taskkill", "/f", "/t", "/pid", str(self.task[0].pid)],
                               capture_output=True, creationflags=HIDDEN)
            else:
                self.task[0].kill()
        if editing:
            self.editor[0].terminate()
        self.save()
        self.window.destroy()


def tell_error(kind, error, trace):
    """A button that fails says so. This program has no console: without this, nothing at all would happen."""
    import traceback
    path = os.path.join(DATA, "logs", "launcher-error.log")
    try:
        os.makedirs(os.path.dirname(path), exist_ok=True)
        with open(path, "w", encoding="utf-8") as f:
            f.write(VERSION + "\n" + "".join(traceback.format_exception(kind, error, trace)))
    except OSError:
        pass
    messagebox.showerror(NAME, "Something went wrong in the launcher, so this did not work.\n\n%s: %s\n\nDetails are in %s"
                         % (kind.__name__, error, path))


def make_window():
    try:
        ctypes.windll.shcore.SetProcessDpiAwareness(1)     # sharp text
    except (AttributeError, OSError):
        pass
    window = tk.Tk()
    window.report_callback_exception = tell_error
    window.after(0, lambda: colour_title_bar(window))
    window.bind("<Map>", lambda e: colour_title_bar(window) if e.widget is window else None)
    return window


def colour_title_bar(window):
    """The title bar in the launcher's own colours (Windows 11), or at least dark (Windows 10)."""
    if not WINDOWS:
        return

    def colorref(hexcolour):
        r, g, b = (int(hexcolour[i:i + 2], 16) for i in (1, 3, 5))
        return ctypes.c_int(r | g << 8 | b << 16)

    try:
        window.update_idletasks()
        handle = ctypes.windll.user32.GetParent(window.winfo_id()) or window.winfo_id()
        set_attribute = ctypes.windll.dwmapi.DwmSetWindowAttribute
        dark = ctypes.c_int(1)
        for attribute in (20, 19):                          # dark mode, then the older number
            set_attribute(handle, attribute, ctypes.byref(dark), ctypes.sizeof(dark))
        for attribute, hexcolour in ((35, BACK), (36, TEXT), (34, PANEL)):   # caption, text, border
            value = colorref(hexcolour)
            set_attribute(handle, attribute, ctypes.byref(value), ctypes.sizeof(value))
    except (AttributeError, OSError):
        pass


def without_window(argv):
    """Linux, no Tk: setup and play from the command line, or say what to install."""
    if argv[:1] == ["setup"] and len(argv) == 2:
        return linux.setup(argv[1])
    if installed():
        program, env = str(linux.program()), player_environment(load_choices())
        problem = linux.missing_pieces(env)
        if problem:
            linux.tell(problem)
            return 1
        os.makedirs(os.path.dirname(GAME_LOG), exist_ok=True)
        os.chdir(DATA)
        if not sys.stdout.isatty():
            keep_logs(GAME_LOG)
            out = os.open(GAME_LOG, os.O_WRONLY | os.O_CREAT | os.O_TRUNC, 0o644)
            os.dup2(out, 1)
            os.dup2(out, 2)
        os.execve(program, [program], env)
    linux.tell("QPR2 needs python3-tk for its window (sudo apt install python3-tk), or set up "
               "from a terminal:\n  ./qpr2 setup /path/to/your-game.iso")
    return 1


def main():
    if not WINDOWS:
        args = sys.argv[1:]
        if args[:1] == ["report"]:
            print(linux.report())
            return 0
        if args[:1] == ["play"] or tk is None or args[:1] == ["setup"]:
            return without_window(args[1:] if args[:1] == ["play"] else args)
    refresh_path()
    window = make_window()
    Launcher(window)
    window.mainloop()


if __name__ == "__main__":
    if "--controllers" in sys.argv:         # for play.cmd
        print(controllers())
    else:
        main()
