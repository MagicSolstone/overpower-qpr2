#!/bin/sh
# Builds the game on Linux (x86-64) from your own disc image and makes the same
# AppImage and folder as the ready-built download:
#
#     sh build-linux.sh /path/to/your-game.iso
#
# then start the AppImage it names. Run it again after an update: what is
# done already is skipped. It installs nothing on your system; if something is
# missing it says what.
set -e
root=$(cd "$(dirname "$0")" && pwd)
disc=$1
if [ -z "$disc" ] || [ ! -f "$disc" ]; then
    echo "Usage: sh build-linux.sh /path/to/your-game.iso"
    [ -z "$disc" ] || echo "There is no file $disc"
    exit 1
fi
disc=$(readlink -f "$disc")
cd "$root"

# the translator's own Python packages, kept in this folder
if ! .venv/bin/python3 -c 'import capstone, sys; sys.exit(capstone.__version__[0] != "5")' 2>/dev/null; then
    echo "== Getting Capstone 5 (into .venv)"
    if ! python3 -m venv .venv; then
        echo "Python cannot make a .venv. On Ubuntu or Debian: sudo apt install python3-venv"
        exit 1
    fi
    .venv/bin/python3 -m pip install -q capstone==5.0.7
fi

.venv/bin/python3 tools/setup_from_iso.py "$disc"

version=$(cat test-version.txt 2>/dev/null || echo v0.0.0-local)
echo "== Making the AppImage and the folder to play from"
python3 tools/make_linux_release.py --appimage "$version" "$root"
tar -xzf "dist/overpower-$version-linux-x86_64.tar.gz" -C "$root"
folder="$root/overpower-$version-linux-x86_64"
echo
image="$root/dist/overpower-$version-linux-x86_64.AppImage"
if [ -f "$image" ]; then
    echo "Done. The AppImage, which you can move anywhere and double click:"
    echo "  $image"
    echo "The same game without it:"
else
    echo "Done, without an AppImage (see above). Start the game with:"
fi
echo "  \"$folder/qpr2\""
if ! python3 -c 'import tkinter' 2>/dev/null; then
    echo "Its window needs Tk first. On Ubuntu or Debian: sudo apt install python3-tk"
fi
