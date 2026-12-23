#!/usr/bin/env python3
"""Tests of the Studio's Music page server calls (tools/track_editor.py) with a made-up game folder and a
temporary mods folder: no game data, no network beyond localhost."""
import base64, json, os, struct, sys, tempfile, threading, urllib.request, wave
tmp = tempfile.mkdtemp()
game, mods = os.path.join(tmp, "game"), os.path.join(tmp, "mods")
os.makedirs(os.path.join(game, "ATV", "Setup"))
with open(os.path.join(game, "ATV", "Setup", "Music.xml"), "w") as f:
    f.write('<Root FileVersion="1.0000000">\n' + "".join(
        f'\t<Track{n} ArtistName="Made Up {n}" SongName="Piece {n}" LevelSpecific="0" FileName="Licensed\\Track{n}"/>\n'
        for n in range(1, 9)) + "</Root>\n")
import socket
probe = socket.socket(); probe.bind(("127.0.0.1", 0)); port = probe.getsockname()[1]; probe.close()
os.environ.update(QPR2_GAME=game, QPR2_MODS_HOME=mods, PORT=str(port))     # the editor checks the Host header against PORT
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import track_editor as te

server = te.Server(("127.0.0.1", port), te.Handler)
threading.Thread(target=server.serve_forever, daemon=True).start()
base = "http://127.0.0.1:%d" % port

def call(path, body=None):
    req = urllib.request.Request(base + path, None if body is None else json.dumps(body).encode(),
                                 {"Content-Type": "application/json"} if body is not None else {})
    try:
        return 200, json.load(urllib.request.urlopen(req))
    except urllib.error.HTTPError as e:
        return e.code, json.load(e)

def wav_bytes(rate=44100, ch=2, bits=16, frames=60000):
    p = os.path.join(tmp, "t.wav"); w = wave.open(p, "wb"); w.setnchannels(ch); w.setsampwidth(bits // 8)
    w.setframerate(rate); w.writeframes(b"\0" * (frames * ch * bits // 8)); w.close()
    return open(p, "rb").read()

def b64(b): return base64.b64encode(b).decode()
OGG = b"OggS" + b"\0" * 20 + b"\x01vorbis" + b"\0" * 5000
res = []
def expect(ok, what):
    print(("ok   " if ok else "FAIL ") + what); res.append(ok)

code, r = call("/api/music")
expect(code == 200 and len(r["slots"]) == 8 and r["slots"][4]["original"]["title"] == "Piece 5"
       and all(s["mine"] is None for s in r["slots"]), "empty list shows the game's eight songs")
code, r = call("/api/music-song", {"slot": 1, "artist": "Band | X", "title": "Song", "file": "My Song!.wav", "data": b64(wav_bytes())})
expect(code == 200 and r["slots"][0]["mine"]["file"] == "My_Song.wav" and r["slots"][0]["mine"]["artist"] == "Band / X",
       "a WAV goes into slot 1 with a safe name")
expect(os.path.isfile(os.path.join(mods, "files", "Custom", "My_Song.wav")), "the file was copied into Custom")
txt = open(os.path.join(mods, "files", "music.txt")).read()
expect("Band / X | Song | My_Song.wav" in txt, "music.txt written")
xml = open(os.path.join(mods, "files", "Setup", "Music.xml")).read()
expect('FileName="Custom\\My_Song"' in xml and 'FileName="Licensed\\Track2"' in xml and 'ArtistName="Made Up 2"' in xml,
       "Music.xml built from the game's own, other slots kept")
code, r = call("/api/music-song", {"slot": 3, "artist": "A", "title": "B", "file": "x.ogg", "data": b64(OGG)})
expect(code == 200 and r["slots"][2]["mine"]["file"] == "x.ogg" and r["slots"][1]["mine"] is None, "an OGG goes into slot 3")
expect(open(os.path.join(mods, "files", "music.txt")).read().splitlines()[3:4] == ["-"], "slot 2 kept with a dash")
code, r = call("/api/music-song", {"slot": 3, "artist": "New Artist", "title": "New Title"})
expect(code == 200 and r["slots"][2]["mine"]["artist"] == "New Artist" and r["slots"][2]["mine"]["file"] == "x.ogg", "text edit keeps the file")
code, r = call("/api/music-song", {"slot": 4, "artist": "A", "title": "B", "file": "My Song.wav", "data": b64(wav_bytes())})
expect(code == 200 and r["slots"][3]["mine"]["file"] == "My_Song_2.wav", "same name in another slot gets a new name")
for what, body in (("bad type refused", {"slot": 5, "artist": "A", "title": "B", "file": "a.aac", "data": b64(b"xx")}),
                   ("8-bit WAV refused", {"slot": 5, "artist": "A", "title": "B", "file": "a.wav", "data": b64(wav_bytes(bits=8))}),
                   ("fake OGG refused", {"slot": 5, "artist": "A", "title": "B", "file": "a.ogg", "data": b64(b"RIFF" + b"\0" * 6000)}),
                   ("empty artist refused", {"slot": 5, "artist": " ", "title": "B", "file": "a.wav", "data": b64(wav_bytes())}),
                   ("slot 9 refused", {"slot": 9, "artist": "A", "title": "B", "file": "a.wav", "data": b64(wav_bytes())}),
                   ("text edit of an empty slot refused", {"slot": 6, "artist": "A", "title": "B"})):
    code, r = call("/api/music-song", body)
    expect(code == 400 and "error" in r, what)
expect(sorted(os.listdir(os.path.join(mods, "files", "Custom"))) == ["My_Song.wav", "My_Song_2.wav", "x.ogg"],
       "refused songs left no files behind")
code, r = call("/api/music-reset", {"slot": 1})
expect(code == 200 and r["slots"][0]["mine"] is None and not os.path.exists(os.path.join(mods, "files", "Custom", "My_Song.wav")),
       "slot 1 back to the game's song, its file deleted")
code, r = call("/api/music-reset", {"slot": 3}); code, r = call("/api/music-reset", {"slot": 4})
expect(not os.path.exists(os.path.join(mods, "files", "music.txt")) and not os.path.exists(os.path.join(mods, "files", "Setup", "Music.xml")),
       "with no songs left music.txt and the generated Music.xml are gone")
# menu and level music
files = os.path.join(mods, "files")
code, r = call("/api/music")
expect([p["place"] for p in r["places"]][:2] == ["menu", "dunes"] and all(p["mine"] is None for p in r["places"]), "seven places listed")
code, r = call("/api/music-song", {"place": "menu", "file": "tune.wav", "data": b64(wav_bytes())})
expect(code == 200 and r["places"][0]["mine"]["file"] == "tune.wav" and not os.path.exists(os.path.join(files, "Setup", "Music.xml")),
       "menu music saved, no Music.xml for it")
expect("menu = tune.wav" in open(os.path.join(files, "music.txt")).read(), "place line written")
code, r = call("/api/music-song", {"slot": 1, "artist": "A", "title": "B", "file": "tune.ogg", "data": b64(OGG)})
expect(code == 200 and r["slots"][0]["mine"]["file"] == "tune_2.ogg" and r["places"][0]["mine"]["file"] == "tune.wav",
       "a slot does not take the menu's name")
expect(os.path.exists(os.path.join(files, "Setup", "Music.xml")), "slot song brings Music.xml")
code, r = call("/api/music-song", {"place": "menu", "file": "tune.ogg", "data": b64(OGG)})
expect(code == 200 and sorted(os.listdir(os.path.join(files, "Custom"))) == sorted(["tune_2.ogg", r["places"][0]["mine"]["file"]]),
       "replacing the menu's song leaves no old file")
expect(r["places"][0]["mine"]["file"] != "tune.wav" and not os.path.exists(os.path.join(files, "Custom", "tune.wav")), "old WAV gone")
for what, body in (("unknown place refused", {"place": "moon", "file": "a.wav", "data": b64(wav_bytes())}),
                   ("place without a file refused", {"place": "swamp"}),
                   ("bad file for a place refused", {"place": "swamp", "file": "a.ogg", "data": b64(b"RIFF" + b"\0" * 6000)})):
    code, r = call("/api/music-song", body)
    expect(code == 400 and "error" in r, what)
code, r = call("/api/music-reset", {"slot": 1})
expect(code == 200 and r["places"][0]["mine"] and not os.path.exists(os.path.join(files, "Setup", "Music.xml"))
       and os.path.exists(os.path.join(files, "music.txt")), "menu music stays when the last slot song goes")
code, r = call("/api/music-reset", {"place": "menu"})
expect(code == 200 and not os.path.exists(os.path.join(files, "music.txt")) and not os.listdir(os.path.join(files, "Custom")),
       "everything gone after the last one")
# extra songs: any number, beside the eight slots
for n in range(10):
    code, r = call("/api/music-song", {"extra": None, "artist": "E", "title": "Extra %d" % n, "file": "extra.wav", "data": b64(wav_bytes())})
names = [e["name"] for e in r["extras"]]
expect(code == 200 and len(names) == 10 and len(set(names)) == 10, "ten extra songs added under names of their own")
expect(open(os.path.join(files, "music.txt")).read().count("\n+ E |") == 10 and not os.path.exists(os.path.join(files, "Setup", "Music.xml")),
       "extras written as + lines, no Music.xml for them")
code, r = call("/api/music-song", {"slot": 2, "artist": "A", "title": "B", "file": "extra.wav", "data": b64(wav_bytes())})
expect(code == 200 and r["slots"][1]["mine"]["file"] not in [e["file"] for e in r["extras"]] and len(r["extras"]) == 10,
       "a slot save keeps the extras and takes its own name")
code, r = call("/api/music-song", {"extra": names[3], "artist": "New", "title": "Text"})
expect(code == 200 and r["extras"][3]["artist"] == "New" and r["extras"][3]["file"] == names[3] + ".wav", "extra text edit")
code, r = call("/api/music-order", {"order": "only"})
expect(code == 200 and r["order"] == "only" and "order = only" in open(os.path.join(mods, "files", "music.txt"), encoding="utf-8").read(), "the order is saved")
code, r = call("/api/music-song", {"extra": names[3], "artist": "New", "title": "Text"})
expect(r["order"] == "only", "a song change keeps the order")
expect(call("/api/music-order", {"order": "loud"})[0] != 200 and call("/api/music")[1]["order"] == "only", "an unknown order is refused")
code, r = call("/api/music-order", {"order": "first"})
expect(r["order"] == "first" and "order" not in open(os.path.join(mods, "files", "music.txt"), encoding="utf-8").read(), "the usual order needs no line")
for what, body in (("bad file not added", {"extra": None, "artist": "A", "title": "B", "file": "a.ogg", "data": b64(b"RIFF" + b"\0" * 6000)}),
                   ("unknown extra refused", {"extra": "nothing", "artist": "A", "title": "B"}),
                   ("extra without a file refused", {"extra": None, "artist": "A", "title": "B"})):
    code, r = call("/api/music-song", body)
    expect(code == 400 and "error" in r, what)
for name in names:
    code, r = call("/api/music-reset", {"extra": name})
expect(code == 200 and r["extras"] == [] and r["slots"][1]["mine"], "extras removed, the slot song stays")
code, r = call("/api/music-reset", {"slot": 2})
expect(not os.path.exists(os.path.join(files, "music.txt")) and not os.listdir(os.path.join(files, "Custom")),
       "no files left after removing everything")

# songs in the Library (docs/music-format.md)
first, second = wav_bytes(), wav_bytes(frames=70000)
code, r = call("/api/library-add", {"name": "Tune", "file": "Some Band - Some Tune.wav", "data": b64(first)})
item = next(i for i in call("/api/library")[1]["items"] if i["name"] == "Tune")
expect(code == 200 and (item["kind"], item["artist"], item["title"], item["music"]) == ("song", "Some Band", "Some Tune", []),
       "a song imported into the Library takes artist and title from its file name")
code, r = call("/api/library-add", {"name": "Bad", "file": "bad.wav", "data": b64(wav_bytes(bits=8))})
expect(code == 400 and "bad.wav" in r["error"], "a song the game could not play is refused")
code, r = call("/api/music-song", {"slot": 2, "library": "Tune"})
expect(code == 200 and r["slots"][1]["mine"]["title"] == "Some Tune", "a Library song goes into a slot with its text")
code, r = call("/api/music-song", {"extra": None, "library": "Tune"})
code, r = call("/api/music-song", {"place": "menu", "library": "Tune"})
item = next(i for i in call("/api/library")[1]["items"] if i["name"] == "Tune")
expect(item["music"] == ["Music: slot 2", "Music: extra song Some Tune", "Music: Menus"], "the Library says where a song is used")
code, r = call("/api/library-add", {"name": "Tune", "file": "new.wav", "data": b64(second), "replace": True})
held = os.listdir(os.path.join(files, "Custom"))
expect(code == 200 and len(r["music"]) == 3 and len(held) == 3
       and all(open(os.path.join(files, "Custom", f), "rb").read() == second for f in held),
       "a replaced Library song is replaced everywhere it was used")
mine = call("/api/music")[1]["slots"][1]["mine"]
req = urllib.request.Request(base + "/api/music-play/file/" + mine["name"], None, {"Range": "bytes=4-11"})
part = urllib.request.urlopen(req)
expect(part.status == 206 and part.read() == second[4:12], "a part of a song can be asked for, to jump about in it")
block = b"\0\0\0\0" * 2 + b"\x77" * 64
adpcm = (b"RIFF" + struct.pack("<I", 0) + b"WAVEfmt " + struct.pack("<IHHIIHHHH", 20, 0x69, 2, 48000, 54000, 72, 4, 2, 64) +
         b"data" + struct.pack("<I", 72 * 10) + block * 10)
plain = te.xbox_adpcm_wav(adpcm, 30)
expect(len(plain) == 44 + 10 * 64 * 4 and struct.unpack_from("<h", plain, len(plain) - 2)[0] > 1000,
       "the game's Xbox ADPCM becomes a plain WAV")
print("all passed" if all(res) else "FAILED"); sys.exit(0 if all(res) else 1)
