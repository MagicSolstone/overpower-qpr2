#!/usr/bin/env python3
"""Runs the probe game on a virtual display and drives its menus by watching the log.

usage: headless_drive.py ROOT SCRIPT_NAME
Actions are defined below by name. Nothing opens on the user's screen."""
import os, subprocess, sys, time

root = sys.argv[1]
which = sys.argv[2] if len(sys.argv) > 2 else "options"
display = ":%d" % (100 + os.getpid() % 100)
logpath = "/root/probe_game_linux.log"

started = time.time()
xvfb = subprocess.Popen(["Xvfb", display, "-screen", "0", "1280x960x24"],
                        stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
for _ in range(30):
    if os.path.exists("/tmp/.X11-unix/X" + display[1:]) or xvfb.poll() is not None:
        break
    time.sleep(0.5)
print("display", display, "xvfb up:", xvfb.poll() is None, flush=True)
env = dict(os.environ, DISPLAY=display, RECOMP_EXT_VMA="1", QPR2_LIVE_ONLY="1",
           QPR2_FRAME_RATE="60", RECOMP_RENDER_SCALE="1", SDL_AUDIODRIVER="dummy", RECOMP_KEY_TRACE="1")
log = open(logpath, "wb")
game = subprocess.Popen([root + "/.venv/bin/python3", root + "/recomp/tools/qpr2_run_posix.py"],
                        cwd=root + "/recomp", env=env, stdout=log, stderr=subprocess.STDOUT,
                        start_new_session=True)


def latest():
    import glob
    runs = sorted(glob.glob(root + "/recomp/logs/clean-v1-*/run.stderr.log"), key=os.path.getmtime)
    return runs[-1] if runs and os.path.getmtime(runs[-1]) >= started else logpath


def text():
    try:
        return open(latest(), "rb").read().decode("latin1")
    except OSError:
        return ""


def count(t):
    return text().count(t)


def key(name, wait=1.2):
    print("key", name, round(time.time() - started), flush=True)
    for _ in range(4):
        r = subprocess.run(["xdotool", "keydown", name, "sleep", "0.25", "keyup", name], env=env,
                           stderr=subprocess.DEVNULL)
        if r.returncode == 0:
            break
        time.sleep(0.5)
    time.sleep(wait)


def wait_for(t, limit, press=None):
    end = time.time() + limit
    while time.time() < end:
        if count(t):
            return True
        if press:
            key(press, 2.0)
        else:
            time.sleep(1)
    return False


def shot(name):
    subprocess.run(["import", "-window", "root", "-display", display,
                    "/mnt/c/Users/tyler/AppData/Local/Temp/claude/s/693000777718/scratchpad/" + name + ".png"],
                   env=env, stderr=subprocess.DEVNULL)


def finish():
    game.terminate()
    time.sleep(2)
    try:
        os.killpg(game.pid, 9)
    except OSError:
        pass
    xvfb.terminate()


try:
    ok = wait_for("[LIVE] drawing", 600)
    print("game drawing:", ok)
    time.sleep(10)
    print("main menu:", wait_for("ID_MAINMENUPAGE", 180, "Return"))
    time.sleep(4)
    if which == "shots":
        shot("hl_0")
        key("Up", 1.5); shot("hl_1")
        key("Return", 3.5); shot("hl_2")
    if which == "down":
        shot("dn_0")
        for _ in range(12):
            key("Down", 0.7)
        shot("dn_1")
        key("Down", 1.0)
        shot("dn_2")
    if which == "options":
        def orange(y0, y1):
            full = subprocess.run(["import", "-window", "root", "-display", display, "-depth", "8", "ppm:-"], env=env, capture_output=True).stdout
            p = subprocess.run(["convert", "ppm:-", "-depth", "8", "-crop", "1280x%d+0+%d" % (y1 - y0, y0), "+repage", "ppm:-"], input=full, capture_output=True).stdout
            parts = p.split(b"\n", 3)
            d = parts[3] if len(parts) > 3 else b""
            n = 0
            for k in range(0, len(d) - 2, 3):
                if d[k] > 190 and d[k] - d[k + 2] > 50 and d[k] - d[k + 1] > 30:
                    n += 1
            return n
        for _ in range(14):
            o = orange(735, 780); print("orange", o, flush=True)
            if o > 300:
                break
            key("Down", 0.8)
        shot("opt_0")
        key("z", 4.0)
        print("options:", bool(count("ID_OPTIONSPAGE")))
        shot("opt_1")
        time.sleep(2)
finally:
    finish()
