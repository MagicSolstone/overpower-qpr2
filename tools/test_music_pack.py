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
print("all passed" if all(res) else "FAILED"); sys.exit(0 if all(res) else 1)
