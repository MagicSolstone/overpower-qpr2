#!/usr/bin/env python3
"""Music packs: your own songs in the game's race playlist (docs/music-format.md).

A pack lives in the mods "files" folder:

    files/music.txt            one line per song:  Artist | Title | name
    files/Custom/<name>.wav    the song: 16-bit PCM WAV, mono or stereo, or
    files/Custom/<name>.ogg    an Ogg Vorbis, MP3 or FLAC file (.mp3, .flac), which
                               the game decodes the first time it plays it

Line 1 replaces the game's song 1, line 2 song 2, and so on (at most 8: the
game's profile keeps eight on/off bits). A line holding just `-` keeps that
song as it is. Songs after the last line keep the licensed ones. Lines
starting with # and empty lines are ignored.

Extra songs, as many as you like, are lines that start with `+`, anywhere in
the file:

    + Artist | Title | name

They replace nothing: the game adds them to the race playlist and shuffles the
whole list. They are always on (the game's Playlist options only know the
eight) and need no Music.xml.

Menu and level music are replaced by lines of their own, anywhere in the file:

    menu = name            also dunes, forest, glacier, indust, swamp, stadium
    order = first          your songs before the game's in a race; or mixed, or only (yours)

They name a song in Custom the same way and do not count as playlist lines.
No Music.xml is needed for them: the game asks for its own file and is given
yours.

    music_pack.py check FILES            report problems, write nothing
    music_pack.py build FILES [--original Music.xml]
                                         check, then write FILES/Setup/Music.xml

The generated Music.xml is the game's own with the replaced songs' Artist,
Title and file changed; the untouched songs are copied from the original,
which is read from the user's game folder (never stored in this repository).
The title's file overlay serves FILES/Setup/Music.xml in place of the disc's.

`name` may carry the file's extension (`song.ogg`); without one the helper looks
for .wav, .ogg, .mp3, .flac in that order. A WAV must be canonical 16-bit PCM (a
`fmt ` chunk, then `data`; the game's reader was only tried on such files). An
.ogg/.mp3/.flac file is only checked by its first bytes here: the game decodes
it, and if it cannot, plays the licensed song of that slot and logs why.
Nothing is converted by this helper. Exit status 0 when the pack is good, 1 when not.
"""
import os
import re
import struct
import sys

MAX_SONGS = 8
MAX_NAME = 22        # the game copies "Custom\<name>" into a 30-byte slot
FOLDER = "Custom"
KINDS = (".wav", ".ogg", ".mp3", ".flac")
MAX_EXTRAS = 1000    # the game side's guard (src/decomp/music_extra.c)
RATES = (8000, 11025, 16000, 22050, 24000, 32000, 44100, 48000)
# place lines, and the disc file each replaces (src/decomp/music_files.c has the same list)
PLACES = {"menu": r"Music\FrontEnd\FrontEnd.wav", "dunes": r"Music\Dunes\Dunes1.wav",
          "forest": r"Music\Forest\Forest1.wav", "glacier": r"Music\Glacier\Glacier1.wav",
          "indust": r"Music\Indust\Indust1.wav", "swamp": r"Music\Swamp\Swamp1.wav",
          "stadium": r"Music\Stadium\Stadium.wav"}


def attr(text):
    """A double-quoted XML attribute value (the game's reader was only tried with double quotes)."""
    return '"' + (text.replace("&", "&amp;").replace("<", "&lt;").replace(">", "&gt;")
                  .replace('"', "&quot;")) + '"'


# "order = ..." and what it means for the race playlist (src/decomp/music_extra.c); the first is the one without a line
ORDERS = ("first", "mixed", "only")


def read_order(path):
    """How the race playlist treats your songs: one of ORDERS, and a list of problems."""
    with open(path, encoding="utf-8-sig") as f:
        for number, line in enumerate(f, 1):
            if is_order_line(line.strip()):
                value = line.split("=", 1)[1].strip().lower()
                if value in ORDERS:
                    return value, []
                return ORDERS[0], [f"music.txt line {number}: order must be one of {', '.join(ORDERS)}"]
    return ORDERS[0], []


def is_order_line(line):
    return is_place_line(line) and line.split("=", 1)[0].strip().lower() == "order"


def is_place_line(line):
    return "=" in line and "|" not in line


def split_name(name):
    """('song', '.ogg') from 'song.ogg'; ('song', None) from 'song'."""
    for k in KINDS:
        if name.lower().endswith(k) and len(name) > len(k):
            return name[:-len(k)], k
    return name, None


def name_problem(name):
    if re.fullmatch(r"[A-Za-z0-9_-]{1,%d}" % MAX_NAME, name):
        return None
    return f"name '{name}' must be 1 to {MAX_NAME} letters, digits, _ or -"


def read_places(path):
    """{place: (name, ext or None)} from the place lines, and a list of problems."""
    places, problems = {}, []
    with open(path, encoding="utf-8-sig") as f:
        for number, line in enumerate(f, 1):
            line = line.strip()
            if line.startswith("#") or not is_place_line(line) or is_order_line(line):
                continue
            place, value = [p.strip() for p in line.split("=", 1)]
            place = place.lower()
            name, ext = split_name(value)
            if place not in PLACES:
                problems.append(f"music.txt line {number}: '{place}' is not one of {', '.join(PLACES)}")
            elif place in places:
                problems.append(f"music.txt line {number}: {place} is given twice")
            elif name_problem(name):
                problems.append(f"music.txt line {number}: {name_problem(name)}")
            else:
                places[place] = (name, ext)
    return places, problems


def parse_song(line, number, problems):
    """(artist, title, name, ext) from 'Artist | Title | name', or None; problems are added to the list."""
    parts = [p.strip() for p in line.split("|")]
    if len(parts) != 3 or not all(parts):
        problems.append(f"music.txt line {number}: want Artist | Title | name")
        return None
    artist, title, name = parts
    name, ext = split_name(name)
    if name_problem(name):
        problems.append(f"music.txt line {number}: {name_problem(name)}")
    for what, text in (("artist", artist), ("title", title)):
        if len(text) > 60 or any(ord(c) < 32 for c in text):
            problems.append(f"music.txt line {number}: {what} is too long or has control characters")
    return artist, title, name, ext


def read_extras(path):
    """[(artist, title, name, ext)] from the '+' lines, and a list of problems."""
    extras, problems = [], []
    with open(path, encoding="utf-8-sig") as f:
        for number, line in enumerate(f, 1):
            line = line.strip()
            if line.startswith("+"):
                song = parse_song(line[1:], number, problems)
                if song:
                    extras.append(song)
    if len(extras) > MAX_EXTRAS:
        problems.append(f"music.txt has {len(extras)} extra songs; the game takes {MAX_EXTRAS}")
    return extras, problems


def read_list(path):
    """The eight slots' lines: [(artist, title, name, ext) or None for a kept song] and a list of problems."""
    songs, problems = [], []
    with open(path, encoding="utf-8-sig") as f:
        for number, line in enumerate(f, 1):
            line = line.strip()
            if not line or line.startswith(("#", "+")) or is_place_line(line):
                continue
            if line == "-":
                songs.append(None)
                continue
            songs.append(parse_song(line, number, problems))
    if len(songs) > MAX_SONGS:
        problems.append(f"music.txt has {len(songs)} songs; the game has room for {MAX_SONGS} "
                        "(start further lines with + to add them as extra songs)")
    names = [s[2].lower() for s in songs + read_extras(path)[0] if s]
    for n in sorted(set(names)):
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


def check_compressed(path, kind):
    """Problems with an .ogg, .mp3 or .flac file judged by its first bytes only."""
    try:
        with open(path, "rb") as f:
            head = f.read(64)
            size = os.fstat(f.fileno()).st_size
    except OSError as e:
        return [f"{path}: {e.strerror}"]
    if size < 4096:
        return [f"{path}: too small to be a song"]
    if kind == ".ogg" and not (head[:4] == b"OggS" and b"vorbis" in head):
        return [f"{path}: not an Ogg Vorbis file (Opus and Ogg FLAC are not supported)"]
    if kind == ".flac" and head[:4] != b"fLaC":
        return [f"{path}: not a FLAC file"]
    if kind == ".mp3" and not (head[:3] == b"ID3" or (head[0] == 0xFF and head[1] & 0xE0 == 0xE0)):
        return [f"{path}: not an MP3 file"]
    return []


def find_song(files, name, ext):
    """(path, kind) of the pack file for a name, or (None, None)."""
    for kind in ([ext] if ext else KINDS):
        path = os.path.join(files, FOLDER, name + kind)
        if os.path.isfile(path):
            return path, kind
    return None, None


def check(files):
    """(songs, problems) for the pack in the folder FILES."""
    listing = os.path.join(files, "music.txt")
    if not os.path.isfile(listing):
        return [], [f"{listing} not found"]
    songs, problems = read_list(listing)
    places, place_problems = read_places(listing)
    extras, extra_problems = read_extras(listing)
    problems += place_problems + extra_problems + read_order(listing)[1]
    wanted = [(s[2], s[3]) for s in songs if s] + [(s[2], s[3]) for s in extras] + list(places.values())
    for name, ext in dict.fromkeys(wanted):
        path, kind = find_song(files, name, ext)
        if not path:
            problems.append(f"{os.path.join(files, FOLDER, name)}: no {ext or '.wav, .ogg, .mp3 or .flac'} file")
        elif kind == ".wav":
            problems += check_wav(path)
        else:
            problems += check_compressed(path, kind)
    if not any(songs) and not places and not extras and read_order(listing)[0] == ORDERS[0]:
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
        artist, title, name, _ = songs[slot - 1]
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
    target = os.path.join(files, "Setup", "Music.xml")
    if not any(songs) and not os.path.isfile(target):
        return []                       # extra, menu and level music need no Music.xml
    path = find_original(original)
    if not path:
        return ["the game's own Setup\\Music.xml was not found; give it with --original"]
    with open(path, encoding="utf-8", errors="replace") as f:
        text = f.read()
    try:
        xml = build_xml(songs, text)
    except ValueError as e:
        return [str(e)]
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
