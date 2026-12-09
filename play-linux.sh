#!/bin/sh
# EXPERIMENTAL, not yet tried on Linux. Runs a game that was set up on Windows:
# copy the whole folder over, then
#
#     sh play-linux.sh
#
# It uses umu-run (which runs Proton) if installed, else wine; set QPR2_RUNNER
# to use something else. Any setting below can be changed from outside, e.g.
#     QPR2_FRAME_RATE=60 sh play-linux.sh
root=$(cd "$(dirname "$0")" && pwd)
game="$root/recomp/build-clean-v1/Release/qpr2_recomp.exe"
settings="$root/recomp/tools/qpr2_runtime.psd1"
if [ ! -f "$game" ] || [ ! -f "$settings" ]; then
    echo "No built game here. Set it up on Windows first, then copy the whole folder."
    exit 1
fi

# keeps a value already set, else sets this one
keep() {
    eval "[ -n \"\${$1+set}\" ] || $1=\$2"
    export "$1"
}

keep QPR2_LIVE_ONLY 1
keep QPR2_RENDERER vulkan
keep QPR2_FRAME_RATE 120
keep QPR2_PHYSICS_RATE "$QPR2_FRAME_RATE"
keep RECOMP_RENDER_SCALE 3
[ -d "$root/mods/textures" ] && keep QPR2_TEXTURES "$root/mods/textures"
[ -d "$root/mods/files" ] && keep RECOMP_FILE_OVERLAY "$root/mods/files"
[ -d "$root/mods/tracks" ] && keep QPR2_TRACKS "$root/mods/tracks"

# the settings the Windows start script uses: the "Runtime" list
while read -r name value; do
    keep "$name" "$value"
done <<EOF
$(tr -d '\r' < "$settings" | sed -n '/Runtime = @{/,/^    }/s/^ *\([A-Z0-9_]*\) = "\(.*\)"$/\1 \2/p')
EOF

runner=${QPR2_RUNNER-$(command -v umu-run || command -v wine)}
if [ -z "${QPR2_RUNNER+set}" ] && [ -z "$runner" ]; then
    echo "Install umu-launcher or wine first."
    exit 1
fi
cd "$root/recomp" || exit 1
if [ "$1" = "--check" ]; then       # show what would run, and start nothing
    env | grep -E '^(QPR2|RECOMP)_' | sort
    echo "would run: $runner $game"
    exit 0
fi
exec $runner "$game"
