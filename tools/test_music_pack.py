#!/usr/bin/env python3
"""Tests for music_pack.py with made-up files (no game data)."""
import os, struct, sys, tempfile, wave
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import music_pack as mp

ORIGINAL = ''.join(['<Root FileVersion="1.0000000">\n'] +
    [f'\t<Track{n} ArtistName="A{n}" SongName="S{n}" LevelSpecific="0" FileName="Licensed\\Track{n}"/>\n'
     for n in range(1, 9)] + ['</Root>\n'])

def wav(path, rate=44100, ch=2, bits=16, frames=60000):
    os.makedirs(os.path.dirname(path), exist_ok=True)
    f = wave.open(path, "wb"); f.setnchannels(ch); f.setsampwidth(bits // 8); f.setframerate(rate)
    f.writeframes(b"\0" * (frames * ch * bits // 8)); f.close()

def pack(listing, **files):
    d = tempfile.mkdtemp()
    open(os.path.join(d, "music.txt"), "w", encoding="utf-8").write(listing)
    for name, kw in files.items():
        wav(os.path.join(d, "Custom", name + ".wav"), **kw)
    return d

def expect(ok, what):
    print(("ok   " if ok else "FAIL ") + what)
    return ok

res = []
d = pack("# test\nBand & Co | Song \"One\" | one\n-\nB | Two | two\n", one={}, two=dict(rate=48000, ch=1))
songs, problems = mp.check(d)
res.append(expect(not problems and songs[1] is None and len(songs) == 3, "good pack passes"))
xml = mp.build_xml(songs, ORIGINAL)
res.append(expect('ArtistName="Band &amp; Co"' in xml and 'SongName="Song &quot;One&quot;"' in xml
                  and 'FileName="Custom\\one"' in xml, "slot 1 replaced and escaped"))
res.append(expect('SongName="S2"' in xml and 'FileName="Licensed\\Track2"' in xml, "kept slot untouched"))
res.append(expect('FileName="Custom\\two"' in xml and 'Track4 ArtistName="A4"' in xml, "slot 3 replaced, 4 kept"))
res.append(expect('LevelSpecific="0"' in xml and xml.endswith("</Root>\n"), "other attributes and tail kept"))
for what, listing, files in (
        ("nine songs refused", "".join(f"A|T|s{n}\n" for n in range(9)), {f"s{n}": {} for n in range(9)}),
        ("long name refused", "A|T|" + "x" * 23 + "\n", {}),
        ("bad characters refused", "A|T|a b\n", {}),
        ("missing file reported", "A|T|gone\n", {}),
        ("8-bit refused", "A|T|e\n", {"e": dict(bits=8)}),
        ("odd rate refused", "A|T|r\n", {"r": dict(rate=12345)}),
        ("too short refused", "A|T|s\n", {"s": dict(frames=100)}),
        ("duplicate name refused", "A|T|d\nB|U|d\n", {"d": {}}),
        ("empty list refused", "# nothing\n", {})):
    res.append(expect(bool(mp.check(pack(listing, **files))[1]), what))
# extra chunk in the header
d = pack("A|T|x\n", x={})
p = os.path.join(d, "Custom", "x.wav"); b = open(p, "rb").read()
open(p, "wb").write(b[:36] + b"LIST" + struct.pack("<I", 4) + b"INFO" + b[36:])
res.append(expect(bool(mp.check(d)[1]), "extra chunk refused"))
# build writes the file
d = pack("A|T|x\n", x={}); o = os.path.join(d, "orig.xml"); open(o, "w").write(ORIGINAL)
res.append(expect(mp.build(d, o) == [] and os.path.isfile(os.path.join(d, "Setup", "Music.xml")), "build writes Setup\\Music.xml"))

# extra songs: '+' lines, any number, not slots
d = pack("".join(f"A|T|s{n}\n" for n in range(8)) + "".join(f"+ B | X {n} | e{n}\n" for n in range(12)),
         **{f"s{n}": {} for n in range(8)}, **{f"e{n}": {} for n in range(12)})
songs, problems = mp.check(d)
listing = os.path.join(d, "music.txt")
res.append(expect(not problems and len(songs) == 8 and len(mp.read_extras(listing)[0]) == 12, "twelve extras beyond eight slots"))
d = pack("+ B | X | only\n", only={})
o = os.path.join(d, "orig.xml"); open(o, "w").write(ORIGINAL)
res.append(expect(mp.build(d, o) == [] and not os.path.exists(os.path.join(d, "Setup", "Music.xml")),
                  "a pack of extras only is good and writes no Music.xml"))
res.append(expect(bool(mp.check(pack("+ A|T|gone\n"))[1]), "missing extra file reported"))
res.append(expect(bool(mp.check(pack("A|T|d\n+ B|U|d\n", d={}))[1]), "extra with a slot's name refused"))
res.append(expect(bool(mp.check(pack("+ A|T\n"))[1]), "extra line without a name refused"))

def raw(d, name, data):
    os.makedirs(os.path.join(d, "Custom"), exist_ok=True)
    open(os.path.join(d, "Custom", name), "wb").write(data)

d = pack("A|T|a.ogg\nB|U|b.mp3\nC|V|c.flac\nD|W|d\n")
raw(d, "a.ogg", b"OggS" + b"\0" * 20 + b"\x01vorbis" + b"\0" * 5000)
raw(d, "b.mp3", b"ID3" + b"\0" * 5000)
raw(d, "c.flac", b"fLaC" + b"\0" * 5000)
raw(d, "d.ogg", b"OggS" + b"\0" * 20 + b"\x01vorbis" + b"\0" * 5000)
songs, problems = mp.check(d)
res.append(expect(not problems and songs[0][2] == "a" and songs[0][3] == ".ogg" and songs[3][3] is None,
                  "ogg, mp3, flac accepted by header, extension optional"))
xml = mp.build_xml(songs, ORIGINAL)
res.append(expect('FileName="Custom\\a"' in xml and 'FileName="Custom\\c"' in xml, "xml names carry no extension"))
d = pack("A|T|a.ogg\n"); raw(d, "a.ogg", b"RIFF" + b"\0" * 5000)
res.append(expect(bool(mp.check(d)[1]), "an .ogg that is not Ogg refused"))
d = pack("A|T|a.mp3\n"); raw(d, "a.ogg", b"OggS" + b"\0" * 20 + b"\x01vorbis" + b"\0" * 5000)
res.append(expect(bool(mp.check(d)[1]), "explicit extension must exist"))
d = pack("A|T|a.ogg\nB|U|a.mp3\n"); raw(d, "a.ogg", b"OggS" + b"\0" * 20 + b"\x01vorbis" + b"\0" * 5000); raw(d, "a.mp3", b"ID3" + b"\0" * 5000)
res.append(expect(bool(mp.check(d)[1]), "same stem twice refused"))
# menu and level music: not slots, no Music.xml needed
d = pack("menu = m.wav\nA|T|a\nStadium=m\n", a={}, m={})
songs, problems = mp.check(d)
res.append(expect(not problems and len(songs) == 1, "place lines are not slots"))
res.append(expect(mp.read_places(os.path.join(d, "music.txt"))[0] == {"menu": ("m", ".wav"), "stadium": ("m", None)},
                  "place lines read, one song may serve two places and a slot"))
d = pack("menu = m\n", m={})
res.append(expect(mp.check(d)[1] == [] and mp.build(d) == [] and not os.path.exists(os.path.join(d, "Setup")),
                  "a pack with only menu music is good and writes no Music.xml"))
for what, listing in (("unknown place refused", "moon = m\n"), ("place given twice refused", "menu = m\nmenu = m\n"),
                      ("missing place song reported", "swamp = gone\n"), ("bad place name refused", "menu = a b\n")):
    res.append(expect(bool(mp.check(pack(listing, m={}))[1]), what))
# the order of the race playlist
d = pack("A|T|a\norder = Only\nmenu = a\n", a={}); listing = os.path.join(d, "music.txt")
res.append(expect(mp.check(d)[1] == [] and mp.read_order(listing) == ("only", []) and "order" not in mp.read_places(listing)[0],
                  "an order line is read and is not a place"))
d = pack("A|T|a\n", a={}); res.append(expect(mp.read_order(os.path.join(d, "music.txt"))[0] == "first", "no order line: yours first"))
res.append(expect(mp.check(pack("order = mixed\n"))[1] == [], "a pack with only an order is good"))
res.append(expect(bool(mp.check(pack("A|T|a\norder = loud\n", a={}))[1]), "unknown order refused"))
print("all passed" if all(res) else "FAILED"); sys.exit(0 if all(res) else 1)
