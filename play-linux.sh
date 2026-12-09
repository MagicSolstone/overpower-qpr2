#!/bin/sh
# Starts the game on Linux (x86-64), building it first if anything changed.
# Set it up once with:  python3 tools/setup_from_iso.py /path/to/your-game.iso
# NEW: tried on Ubuntu under Windows only, not yet on a real Linux PC.
#
# Any setting below can be changed from outside, e.g.
#     QPR2_FRAME_RATE=60 sh play-linux.sh
root=$(cd "$(dirname "$0")" && pwd)
if [ ! -f "$root/recomp/game/default.xbe" ]; then
    echo "No game here yet. Run: python3 tools/setup_from_iso.py /path/to/your-game.iso"
    exit 1
fi
python="$root/.venv/bin/python3"
[ -x "$python" ] || python=python3

# keeps a value already set, else sets this one
keep() {
    eval "[ -n \"\${$1+set}\" ] || $1=\$2"
    export "$1"
}

keep QPR2_LIVE_ONLY 1               # our Vulkan renderer draws the game
keep RECOMP_EXT_VMA 1               # keeps the game's memory clear of the system's
keep QPR2_FRAME_RATE 120
keep QPR2_PHYSICS_RATE "$QPR2_FRAME_RATE"
keep RECOMP_RENDER_SCALE 3
[ -d "$root/mods/textures" ] && keep QPR2_TEXTURES "$root/mods/textures"
[ -d "$root/mods/files" ] && keep RECOMP_FILE_OVERLAY "$root/mods/files"
[ -d "$root/mods/tracks" ] && keep QPR2_TRACKS "$root/mods/tracks"
[ -d "$root/mods/scenery" ] && keep QPR2_SCENERY "$root/mods/scenery"

exec "$python" "$root/recomp/tools/qpr2_run_posix.py" "$@"
