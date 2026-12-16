#!/usr/bin/env python3
"""Music packs: your own songs in the game's race playlist (docs/music-format.md).

A pack lives in the mods "files" folder:

    files/music.txt            one line per song:  Artist | Title | name
    files/Custom/<name>.wav    the song, 16-bit PCM WAV, mono or stereo

Line 1 replaces the game's song 1, line 2 song 2, and so on (at most 8: the
game's profile keeps eight on/off bits). A line holding just `-` keeps that
song as it is. Songs after the last line keep the licensed ones. Lines
starting with # and empty lines are ignored.

    music_pack.py check FILES            report problems, write nothing
    music_pack.py build FILES [--original Music.xml]
                                         check, then write FILES/Setup/Music.xml

The generated Music.xml is the game's own with the replaced songs' Artist,
Title and file changed; the untouched songs are copied from the original,
which is read from the user's game folder (never stored in this repository).
The title's file overlay serves FILES/Setup/Music.xml in place of the disc's.

Nothing is converted: files must already be canonical 16-bit PCM WAV (44-byte
style header: a `fmt ` chunk, then `data`; the game's reader was only tried on
such files). Exit status 0 when the pack is good, 1 when not.
"""
import os
import re
import struct
import sys

MAX_SONGS = 8
MAX_NAME = 22        # the game copies "Custom\<name>" into a 30-byte slot
FOLDER = "Custom"
RATES = (8000, 11025, 16000, 22050, 24000, 32000, 44100, 48000)


def attr(text):
    """A double-quoted XML attribute value (the game's reader was only tried with double quotes)."""
    return '"' + (text.replace("&", "&amp;").replace("<", "&lt;").replace(">", "&gt;")
                  .replace('"', "&quot;")) + '"'


def read_list(path):
    """[(artist, title, name) or None for a kept song] and a list of problems."""
    songs, problems = [], []
    with open(path, encoding="utf-8-sig") as f:
        for number, line in enumerate(f, 1):
            line = line.strip()
            if not line or line.startswith("#"):
                continue
            if line == "-":
                songs.append(None)
                continue
            parts = [p.strip() for p in line.split("|")]
            if len(parts) != 3 or not all(parts):
                problems.append(f"music.txt line {number}: want Artist | Title | name")
                songs.append(None)
                continue
            artist, title, name = parts
            if not re.fullmatch(r"[A-Za-z0-9_-]{1,%d}" % MAX_NAME, name):
                problems.append(f"music.txt line {number}: name '{name}' must be 1 to {MAX_NAME} "
                                "letters, digits, _ or -")
            for what, text in (("artist", artist), ("title", title)):
                if len(text) > 60 or any(ord(c) < 32 for c in text):
                    problems.append(f"music.txt line {number}: {what} is too long or has control characters")
            songs.append((artist, title, name))
    if len(songs) > MAX_SONGS:
        problems.append(f"music.txt has {len(songs)} songs; the game has room for {MAX_SONGS}")
    names = [s[2].lower() for s in songs if s]
    for n in set(names):
        if names.count(n) > 1:
            problems.append(f"name '{n}' is used twice")
    return songs, problems


def check_wav(path):
    """Problems with one WAV file, empty when the game's reader should take it."""
    try:
        with open(path, "rb") as f:
            head = f.read(44)
            size = os.fstat(f.fileno()).st_size
    except OSError as e:
        return [f"{path}: {e.strerror}"]
    if len(head) < 44 or head[:4] != b"RIFF" or head[8:12] != b"WAVE":
        return [f"{path}: not a WAV file"]
    if head[12:16] != b"fmt " or head[36:40] != b"data":
        return [f"{path}: the header must be 'fmt ' then 'data' with no other chunks "
                "(re-save it as plain PCM WAV)"]
    fmt_size, tag, channels, rate, _, align, bits = struct.unpack("<IHHIIHH", head[16:36])
    data = struct.unpack("<I", head[40:44])[0]
    out = []
    if fmt_size != 16 or tag != 1:
        out.append(f"{path}: must be uncompressed PCM (format {tag}, fmt size {fmt_size})")
    if bits != 16:
        out.append(f"{path}: must be 16-bit ({bits}-bit found)")
    if channels not in (1, 2):
        out.append(f"{path}: must be mono or stereo ({channels} channels)")
    if rate not in RATES:
        out.append(f"{path}: sample rate {rate} Hz is not one of {', '.join(map(str, RATES))}")
    if data == 0 or 44 + data > size:
        out.append(f"{path}: the data chunk is empty or longer than the file")
    elif data < 4 * 0x4800:
        out.append(f"{path}: shorter than four stream packets (73728 bytes); the game was not "
                   "tried on such short files")
    return out


def check(files):
    """(songs, problems) for the pack in the folder FILES."""
    listing = os.path.join(files, "music.txt")
    if not os.path.isfile(listing):
        return [], [f"{listing} not found"]
    songs, problems = read_list(listing)
    for song in songs:
        if song:
            problems += check_wav(os.path.join(files, FOLDER, song[2] + ".wav"))
    if not any(songs):
        problems.append("music.txt has no song")
    return songs, problems


def find_original(given):
    """The game's own Music.xml: the argument, or the usual places."""
    home = os.environ.get("QPR2_HOME") or os.path.expanduser("~/.local/share/qpr2")
    here = os.path.dirname(os.path.abspath(__file__))
    for p in (given, os.path.join(home, "game", "ATV", "Setup", "Music.xml"),
              os.path.join(here, "..", "recomp", "game", "ATV", "Setup", "Music.xml")):
        if p and os.path.isfile(p):
            return p
    return None


def build_xml(songs, original_text):
    """The original Music.xml text with the replaced songs' attributes changed."""
    lines = original_text.splitlines(keepends=True)
    seen = set()
    for i, line in enumerate(lines):
        m = re.match(r"(\s*<Track(\d+)\b)(.*?)(/?>\s*)$", line, re.S)
        if not m:
            continue
        slot = int(m.group(2))
        seen.add(slot)
        if slot > len(songs) or songs[slot - 1] is None:
            continue
        artist, title, name = songs[slot - 1]
        rest = m.group(3)
        rest = re.sub(r'\bArtistName="[^"]*"', lambda _: "ArtistName=" + attr(artist), rest)
        rest = re.sub(r'\bSongName="[^"]*"', lambda _: "SongName=" + attr(title), rest)
        rest = re.sub(r'\bFileName="[^"]*"', lambda _: "FileName=" + attr(FOLDER + "\\" + name), rest)
        lines[i] = m.group(1) + rest + m.group(4)
    missing = [n for n in range(1, len(songs) + 1) if songs[n - 1] and n not in seen]
    if missing:
        raise ValueError("the original Music.xml has no Track%s element" % missing[0])
    return "".join(lines)


def build(files, original=None):
    songs, problems = check(files)
    if problems:
        return problems
    path = find_original(original)
    if not path:
        return ["the game's own Setup\\Music.xml was not found; give it with --original"]
    with open(path, encoding="utf-8", errors="replace") as f:
        text = f.read()
    try:
        xml = build_xml(songs, text)
    except ValueError as e:
        return [str(e)]
    target = os.path.join(files, "Setup", "Music.xml")
    os.makedirs(os.path.dirname(target), exist_ok=True)
    with open(target, "w", encoding="utf-8", newline="") as f:
        f.write(xml)
    print("wrote", target)
    return []


def main(argv):
    if len(argv) < 3 or argv[1] not in ("check", "build"):
        print(__doc__)
        return 1
    original = argv[argv.index("--original") + 1] if "--original" in argv else None
    if argv[1] == "check":
        problems = check(argv[2])[1]
    else:
        problems = build(argv[2], original)
    for p in problems:
        print("problem:", p)
    if not problems:
        print("pack is good")
    return 1 if problems else 0


if __name__ == "__main__":
    sys.exit(main(sys.argv))
