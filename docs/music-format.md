# Music: how the game plays it, and how to add your own songs

Survey of 2026-12-15. Nothing here is game data; names, sizes and addresses
were read from the user's own disc copy and from runs. Addresses are in the
original program (`default.xbe`) as the recomp names them. **Result in one
line: the music is plain WAV files read through the same file path as
everything else, so your own songs can already be played with no change to
the game's code. What is missing is a converter, a way to name the songs, and
(for more than eight songs) a code change.** All three are built since; the
last is 3f.

## What was run, and what was not

Run (Linux harness, Xvfb, SDL dummy audio, so nothing was *heard*; the sound
of a song was judged from the packets the game hands to the mixer):

1. The game with `QPR2_MUSIC_DEBUG=1 QPR2_SOUND_LOG=1` through the menus into a
   race (`RECOMP_PAD_SCRIPT`), original files: which files open, in what order,
   with what call arguments.
2. The same with test tones (16-bit PCM WAV, made with Python) placed in the
   mod files folder as `Licensed\Track1..8.wav` and a 44.1 kHz mono
   `Music\FrontEnd\FrontEnd.wav`.
3. The same with a replacement `Setup\Music.xml` that names nine songs
   `Custom\A1` to `Custom\A9` (alternating 44.1 and 48 kHz stereo PCM tones).

Not run: Windows (the music code is shared with Linux, the output side is
XAudio2 there; not run on Windows), real listening, the Playlist options page
(the screen where the player switches songs on and off), the "New Music Track
Found" screen, a song that is very short or very long, a WAV with extra chunks
(`LIST`) or a non-canonical header, a `FileName` longer than 29 characters, a
full career, more than one player. Statements about those are marked
*(inferred)*.

## 1. Where the music is, and its format

Three kinds of file, all on the disc root beside `ATV\`, none in the archive:

| Kind | Files | Used for |
| --- | --- | --- |
| Licensed songs | `Licensed\Track1.wav` to `Track8.wav` (9 to 14 MB each) | the race playlist |
| Level music | `Music\<Level>\<Level>1.wav` for Dunes, Forest, Glacier, Indust, Swamp (24 to 30 MB), `Music\Stadium\Stadium.wav` (160 KB, mono 8 kHz) | fallback when the playlist is empty; the other Sound.xml names (`...2`, `...3`) are not on the disc |
| Menu music | `Music\FrontEnd\FrontEnd.wav` (7 MB) | all menus |

Format: RIFF WAVE, **Xbox ADPCM** (format tag `0x69`, 4 bits, block 72 bytes
for stereo, 48 kHz stereo; mono 8 kHz for Stadium). No `.xwb`/`.xsb` banks, no
WMA, nothing streamed from a container. (The game's *sound effects* are in
banks under `Sound\`; they are not part of this.)

Two small data files tell the game about them (both are in the archive
`ATV.bad`, extracted to `ATV\Setup\`):

- `Setup\Music.xml`: `<Track1> ... <Track8>` elements, each with `ArtistName`,
  `SongName`, `FileName` (path without `.wav`, backslash) and `LevelSpecific`
  (`LevelSpecific` is not read by the game: the string is not in the program).
  The loader (`0x000AE300`) formats `Track%d` for 1, 2, 3, ... and stops at the
  first number that has no element, so **the list is not limited to eight by
  the XML reader**.
- `Setup\Sound.xml`, `<Music>` section: per level a list of `TrackSection
  name="MUSIC\DUNES\DUNES1"` entries (what plays when no playlist song is
  chosen), plus `FrontEnd` and `DefaultTrack`. Names are in the same
  `...\NAME` form, `.wav` is appended by the game.

The game asks the disc first (`D:\Setup\Music.xml`, which fails on a plain
disc) and then falls back to the archive. That first ask is what the file
overlay answers, so **a mod can replace `Setup\Music.xml` and `Sound.xml`
like any other Setup file** (tested for `Music.xml`).

## 2. How the game chooses and starts a song

Measured with the new log (`QPR2_MUSIC_DEBUG=1`, see Settings below) and read
in the lifted code:

- **Menus.** `sub_000B0290` ("start music", sound manager singleton
  `0x1DA878`) is called from the menu code with no song: it creates a track
  object for the `FrontEnd` entry of Sound.xml. Seen: one call at start,
  `FrontEnd.wav` opens, it loops.
- **Race.** `sub_0009F5C0` (race set-up) first builds the shuffled playlist
  with `sub_000AF360` and then calls `sub_000B04C0` ("race music") with the
  list (pointer in the Sound.xml config object `0x1DA86C + 0x1CC`, count at
  `+0x1D0`).
  - `sub_000AF360` reads the player's profile bits (`13960` tests a bit,
    `13980` counts the set bits of an **8-bit** mask), takes the `FileName`
    string of each enabled `Music.xml` entry (copied into a **30-byte slot**
    each) and shuffles them with the game's random number object (`0x1CEFD8`,
    `sub_000CE0A0`). *(read, not stepped through)*
  - If the player has no song enabled the game plays the level entry of
    Sound.xml instead (`sub_00015610` then `sub_000B04C0`). *(inferred; not
    seen, because the default profile has songs on)*
- **Next song.** One stream object (`0x89C50`, 0x174 bytes, vtable
  `0x1BF634`) is kept and fed the songs in turn: when a file ends the game
  opens the next name of the list. Seen in one race: seven different songs in a
  random order, then the first one again (a no-repeat shuffle that wraps).
  Which songs appear changes from run to run.
- **Which are in the list.** Seven of the eight, in every full list seen; the
  eighth (`Track5`) was always missing. The default profile keeps one song
  locked until it is found in the career (the strings "New Music Track Found",
  "mMusicTracksLockedOut" in the program, and the profile saves `Track%d`,
  `PlaylistOption%d`). *(step 4 logged the mask: it is the locked one, see 3e)*
- **With the player's own songs** (`music_extra.c`) a race opens with one of theirs that has not opened a race since the game was started;
  when all have, with any song that has not. So a player with one song hears it first once, not at every start.
- **Playback.** The stream object reads the file in packets of `0x4800` bytes
  into three buffers and hands each to a DirectSound stream
  (`DirectSoundCreateStream` at `0x13FAFF`, which gets the file's own WAVEFORMAT).
  The project's mixer already hooks exactly this (`src/decomp/audio_game.c`:
  `AudioGame_StreamCreate/Packet/Pump/Destroy`), decodes ADPCM or **16-bit PCM**
  packets and blanks the original. Volume and pitch are read from the object
  (`+0x0C` millibels, `+0x14`), the game's music level and `QPR2_MUSIC_VOLUME`
  scale it.
- **Volume settings.** `mMusicVol` per platform in `Sound.xml` (Xbox 1.0), the
  in-game level, the launcher's music percentage. No per-song volume exists.

## 3. Serving your own song

`RECOMP_FILE_OVERLAY` (the mods `files` folder) answers the disc path first,
for any file under the disc root. Measured, Linux, with the mixer's music
packet log:

| Test | Result |
| --- | --- |
| `Licensed\TrackN.wav` replaced by 48 kHz stereo 16-bit PCM | played as the race songs; 4608 frames per packet, peak equal to the test tone, no ADPCM |
| `Music\FrontEnd\FrontEnd.wav` replaced by **44.1 kHz mono PCM** | played; menu music loops; 9216 frames per packet |
| `Setup\Music.xml` replaced, `FileName="Custom\A1"` ... | `Custom\A7.wav` etc. opened through the overlay in a shuffled order (but see section 3a: with the mixer as it was then, the second song's rate was played wrong) |
| Music.xml with a ninth entry | **never played** (the profile bit field has eight bits); no crash |

So the game's reader accepts a canonical PCM WAV (44-byte header) of any rate
the mixer resamples, mono or stereo, 16 bits. Nothing else is needed for a song
to *play*. Not shown: 8-bit or 24-bit or float WAV (the mixer does not take
them: `AudioGame_StreamPacket` handles tag 1 with 16 bits and tag `0x69` only),
files with extra chunks, tiny files.

Disk size is the cost of PCM: 11.5 MB a minute at 48 kHz stereo (a four-minute
song is 46 MB, eight of them 370 MB; the originals are a quarter of that).

### 3a. One stream, one format record (found while building step 1)

The game keeps **one stream object for the whole race playlist** and, when it
opens the next song, rewrites the WAVEFORMAT it gave at creation (tag,
channels, rate, bits) in place. The mixer used to copy the format once, at
creation, so a playlist that changed format played the later songs wrongly
(ADPCM bytes read as PCM: full-scale noise; another rate: wrong pitch). That
never showed with the licensed songs, which are all 48 kHz stereo ADPCM. The
mixer now reads the record again at each packet (`format_of` in
`audio_game.c`), and a song keeps its own channels and rate in the mixer's queue
(`AudioMixer_StreamTurn`).

That was not enough: until 2026-12-23 the song after one of the player's raced
by in shreds. Measured with a 15 s PCM song followed by a licensed one:

- **Pace.** The game's DirectSound stream keeps the first song's format for the
  whole playlist. The pitch the game gives it has the first song's rate in it (0 is 48000 Hz, -500 is 44100)
  and also stays, so later songs are played at their own rate times how far that pitch is from the first song's. It asks for a packet when it has played one, so after PCM it asked for
  ADPCM about 3.6 times too fast (434 packets in some 40 s where 120 are right), the
  mixer's queue of 5.9 s ran over and dropped what it had not played. The other way round the packets come too late. `pace_of` works out the pitch at which that stream takes as many bytes a
  second as the song has, and `AudioGame_StreamPitch` puts it in place of the game's in each call of the stream's SetPitch (`0x0013E30A`; the game makes them all the time). With licensed songs
  only it is the game's own and nothing is called.
- **The end of a song.** The game fills the rest of a packet from the next song. A
  packet has one format, and the reader takes whole ADPCM blocks only, so it found
  the new song at its end as well and opened the one after: a song was skipped. `AudioGame_StreamNextSong` (at `0x00089980`) leaves the
  rest silent, at most a third of a second, and the new song starts its own packet. The packets of the old song still
  waiting leave little queued at the new pace, so up to 0.45 s of silence goes before a song of another format (`next_song`).

Measured after that, two races with own songs of 44.1 kHz stereo and 22.05 kHz mono first: 2.95 packets a second for the licensed song
  after them (2.93 is exact), no song skipped. Not heard by anyone on Linux: the harness has no sound card.

## 3b. Music packs: the format (step 1, built)

A pack is plain files in the mods `files` folder:

```
files\music.txt          one line per song:  Artist | Title | name
files\Custom\<name>.wav  16-bit PCM WAV, mono or stereo
```

- Lines starting with `+` are extra songs beyond the eight (3f).
- Line 1 replaces the game's song 1, line 2 song 2, ..., up to 8. A line with
  just `-` keeps that song. Songs after the last line stay licensed. `#` lines
  and empty lines are ignored.
- `name`: 1 to 22 letters, digits, `_` or `-`, unique in the pack (so
  `Custom\<name>` fits the game's 30-byte slot).
- The WAV must be canonical: `RIFF`, a 16-byte `fmt ` chunk (PCM, 16 bits),
  then `data`, nothing else; mono or stereo; 8000 to 48000 Hz (the standard
  rates); at least four stream packets (73728 bytes). Nothing is converted
  until step 2.
- `tools\music_pack.py check FILES` reports problems; `build FILES` also writes
  `FILES\Setup\Music.xml`, which the overlay serves in place of the disc's.
  The generated file is the game's own `Music.xml` (read from
  `$QPR2_HOME/game/ATV/Setup`, or `--original`) with only the replaced songs'
  `ArtistName`, `SongName` and `FileName` changed, so retail text never enters
  the repository and unreplaced songs keep their licensed entry. Text is
  written with double quotes and `&amp; &lt; &gt; &quot;` escapes.
- Tests: `tools\test_music_pack.py` (made-up files).
- Linux race test, packet log: slots 1, 2, 3, 6, 7, 8 replaced (titles with
  `&`, `"` and `<>`), 4 kept, 5 locked: the game parsed the file, played the
  six PCM songs and the licensed song 4 in a shuffled order, mixed formats
  included (3a). Not tested: the Playlist page showing the titles, a song
  slot that is locked, Windows.

## 3c. Ogg Vorbis, MP3 and FLAC songs (step 2, built)

`music.txt` may name `song.ogg`, `song.mp3` or `song.flac` (or plain `song`:
the helper then looks for .wav, .ogg, .mp3, .flac in that order). The game
still asks for `Custom\song.wav` (the generated `Music.xml` has no extension).
When that file is not there, the runtime asks the title
(`xbox_set_file_resolver`, `patches/xboxrecomp-file-resolver.patch`, Windows
and POSIX halves of `kernel_path.c`), and `src/decomp/music_files.c`:

1. checks that the name is one of the pack's (`music.txt` in the overlay
   folder), finds `song.ogg|mp3|flac` in `Custom\`;
2. decodes it once, streaming in 4096-frame chunks, to a canonical 16-bit PCM
   WAV in `<QPR2_HOME>\music-cache\` (or `<overlay>\..\music-cache` when
   `QPR2_HOME` is not set), named `<song>-<hash>.wav`, the hash made of name,
   size, modification time and a format number, so an edited song is decoded
   again and an unchanged one never is (a cache hit costs one `stat`);
3. returns the cache file for the overlay to serve.

Rates that are not 8, 11.025, 16, 22.05, 24, 32, 44.1 or 48 kHz (96 kHz, 12 kHz
MP3) are resampled to 48 kHz with linear interpolation (plain, not
high-quality: no filter, so very high-pitched material from 96 kHz sources
aliases a little; not listened to). More than two channels are refused.

**A bad file never stops the game.** If the file is not valid, decodes to less
than four stream packets, cannot be written, and so on, the resolver logs
`[MUSIC] song '<name>' (slot N) not used: <reason>; the licensed song N plays
instead` (always, not only with `QPR2_MUSIC_DEBUG`) and the kernel serves
`Licensed\TrackN.wav` instead, N being the song's line in `music.txt`. A song
that stops decoding half way plays the part that decoded.

Measured (Linux, gcc -O2, `tools/music_files_test.c`, a four-minute 44.1 kHz
stereo test signal of two tones and noise, 240.0 s):

| Source | Compressed | Decode time | Peak memory of the process | Cache file |
| --- | --- | --- | --- | --- |
| Ogg Vorbis | 2.6 MB | 0.35 s | 5.2 MB | 40.4 MB |
| MP3 | 2.3 MB | 0.27 s | 4.7 MB | 40.4 MB |
| FLAC | 16.6 MB | 0.24 s | 19.3 MB (the file is read whole) | 40.4 MB |
| Ogg 96 kHz stereo, 14 s, resampled | 0.2 MB | 0.04 s | 2.8 MB | 2.6 MB |

Not measured: Windows, a slower disc, real music (noise-heavy test signal, so
real songs should not be slower). Memory is the compressed file plus a few
kilobytes, because decoding streams. A first play of a four-minute song stalls
the game about a third of a second at the moment it opens the file; the cache
makes later plays instant. (Decoding all songs ahead of the race, at launcher
start, would remove that stall; not done.)

Robustness: 300 randomly damaged copies (flipped bytes, cut files, random
blocks) of five test songs ran through the decoder built with AddressSanitizer
and UndefinedBehaviorSanitizer: 218 decoded, 81 fell back, none crashed or
wrote out of bounds. One run stopped on a signed-overflow report inside
`dr_flac.h` (line 3103, a damaged FLAC); that is arithmetic that wraps in
practice and is not a memory error, but it is undefined behaviour in the C
standard; building with `-fwrapv` would settle it, not done.

In the game (Linux race, packet log): a pack of `.ogg`, `.mp3` and `.flac`
songs (44.1 and 48 kHz, one 96 kHz, one mono 22 kHz) plus a damaged `.ogg`, a
cut `.flac` and a kept licensed slot. The good songs decoded when the game
opened them and played; the damaged and cut ones logged why and the licensed
songs 6 and 7 played in their place; all 1546 music packets matched the game's
format record, no crash.

Gaps: the cache is never pruned (editing a song leaves the old cache file;
delete `music-cache` to clear it); non-ASCII folder names on Windows were not
tried (paths go through the ANSI code page like the overlay's); Windows build
not compiled here (no compiler on this machine for it; the code avoids
POSIX-only calls and was compiled warning-free with gcc `-Wall -Wextra`);
`music_pack.py` judges compressed files only by their first bytes, so a file that
passes `check` can still fall back at play time (the log says why).

## 3d. The Studio's Music page (step 3, built)

Vehicle Studio (`tools\vehicle_editor.html`, served by `tools\track_editor.py`)
has a **Music** page below Riders. It shows the eight slots with the game's own
artist and title (read from `ATV\Setup\Music.xml` in the game folder each time;
nothing of it is stored in the repository or the mods folder). Per slot:

- type an artist and a title, then **Choose song file** (.wav, .ogg, .mp3 or
  .flac): the file is uploaded to the Studio's server (up to 200 MB), checked
  with `music_pack.py`'s own checks, copied to `mods\files\Custom\<safe name>`
  (letters, digits, `_`, `-`, 22 characters; a clash gets `_2`), and saved;
- **Save artist and title** changes the text of a slot that has a song;
- **Back to the game's song** empties the slot and deletes its file from
  `Custom` if no other slot uses it. When the last song goes, `music.txt` and the
  generated `Setup\Music.xml` are removed so the game's own list is served.

Saving always does the same two things: write `music.txt` (`-` for a slot left
alone) and call `music_pack.build` (the code behind `music_pack.py build`, not a
copy of it) with the game's `Music.xml` as the original. A file or a list the
checks refuse is not kept and the page says why. The page says that a song of
your own in slot 5 plays although the game's fifth song is locked until career
mode unlocks it, that .ogg/.mp3/.flac songs are decoded
the first time the game plays them, and to use only songs you may use.

Server calls: `GET /api/music`; `POST /api/music-song` (`slot`, `artist`,
`title`, and `file` + base64 `data` for a new file, none for a text change);
`POST /api/music-reset` (`slot`). Reordering is not offered (slot positions
matter: slot 5 is the locked one).

Tested: `tools\test_music_studio.py` runs the server in-process on a free port
against a made-up game folder and a temporary mods folder (empty list, WAV, OGG,
text edit, name clash, refused type / 8-bit WAV / fake OGG / empty artist / slot 9,
no leftover files, reset, last reset removes the generated files). In the
browser (built-in browser, the real game folder only for reading the titles, a
temporary `QPR2_MODS_HOME`, port 8199, no console errors): the page lists the
eight slots; choosing a file with no artist/title says so; a generated WAV with
artist and title was saved (files, `music.txt` and `Music.xml` checked on
disk); the text edit and "Back to the game's song" worked. The browser upload
was driven by setting the page's file input from a script, not by the system
file dialog. Not tested: the game playing a pack made by the page (the same
files were played in step 1 and 2 tests), large uploads (tens of MB) through
the page, Windows, other browsers.

### Playing songs, and songs in the Library

Every row of the Music screen has a play button; one player at the bottom of the window plays it. Your songs play
whole (`/api/music-play/file/<name>`, with byte ranges so the player can jump). The game's own are Xbox ADPCM, which
a browser cannot play, so `/api/music-play/slot/<n>` and `/place/<key>` turn the first 30 seconds into 16-bit PCM on
the way out; nothing is written to disk. The game's song files are in `Licensed\` and `Music\`, beside `ATV\`.

The Library takes `.wav`, `.ogg`, `.mp3` and `.flac` too, checked as the soundtrack checks them, with artist and
title read from a name like "Artist - Title". Each Music row has **From library**. Where a Library song is in use is
found by comparing files, so no record can fall out of date; replacing its file in the Library puts the new one in
the same places.

## 3e. Menu and level music, and the locked song (step 4, built)

### Menu and level music

`music.txt` takes lines of their own, anywhere in the file, that are not
playlist slots:

    menu = name            also dunes, forest, glacier, indust, swamp, stadium

`name` is a song in `Custom` as for the slots (.wav, .ogg, .mp3 or .flac, the
extension optional). The file resolver answers for the disc path of that place
(`Music\FrontEnd\FrontEnd.wav`, `Music\<Level>\<Level>1.wav`,
`Music\Stadium\Stadium.wav`) with the pack's file, decoded first if need be.
`Music.xml` and `Sound.xml` are not changed, and a pack with only such lines
writes no `Music.xml`. A song that is missing or cannot be decoded leaves the
game's own music, and the log says why. A `.wav` is served as it is, so
`music_pack.py check` (or the Studio) is what guards its header. A file put at
`files\Music\...` by hand wins over the line, as before.

The Studio's Music page has one row per place under the eight slots
(`POST /api/music-song` and `/api/music-reset` with `place` instead of `slot`).
A song file name is now used for one file only: the game looks for
`<name>.wav` before the other kinds, so an older `.wav` would have hidden a new
`.ogg` of the same name.

*(inferred, never observed)*: level music plays when no playlist song is
switched on, and in the stadium events. The log of a race with the playlist on
opens a playlist song, not the level's.

### The locked song

The profile object (`[[0x1D3F08]+0x18]`) keeps `mMusicTracksLockedOut` at
`+0x1C`: bit n set keeps song n+1 out of the playlist. Three small functions
read it: 0x13960 (is song locked), 0x13980 (how many songs may play) and
0x13FC0 (next song). `src\decomp\music_lock.c` replaces those three with C
that does the same, except that a slot whose song the pack replaces counts as
unlocked. "Replaces" means the pack's `Setup\Music.xml` names `Custom\<name>`
for that `Track<n>` and the file is there. The mask is never written, so career
progress and the save are unchanged, and the lock is back when the song is
taken out of the pack. Because the Playlist options page asks the same
functions, it should show such a slot as available *(inferred, not tried)*.

Clearing the bit alone was not enough, and the run showed it. The playlist is
built from the first `[0x1D836C]` entries of the play order but makes room for
as many names as may play. On a new profile the length is 7 and the order is
`1 2 3 4 6 7 8 5`, so with song 5 free there was one empty name: the game asked
for `D:\.wav` and that race had no music. So when a pack is in use and the
first entries of the order do not hold every song that may play, `music_lock.c`
sets the length to 8. The length is a runtime number; it is not saved. Where
the 7 comes from: one function sets it to the number of songs, less one when
`[0x1CA3A0]` is 2; what that value means was not found.

A pack file that is present but cannot be decoded still unlocks its slot, and
the licensed song of that slot then plays.

### What was run for step 4

Linux harness, no sound heard (judged from the log and from the packets handed
to the mixer):

- the menu line: the menus played the pack's `.wav` in place of
  `FrontEnd.wav`;
- the mask logged before any change: `0x10` (song 5) on the test profile;
- without a pack: 7 of 8 songs, length 7, no empty name;
- a pack of eight 3-second songs, each at its own level: 8 of 8, length 8, and
  the race stream went round all eight in shuffled order, the fifth included;
  no empty name, no crash;
- the resolver and the list of replaced slots with made-up packs
  (`tools\music_files_test.c`), the pack rules (`tools\test_music_pack.py`),
  the Studio's server (`tools\test_music_studio.py`), and the page in the
  built-in browser (menu file added and removed).

Not run: Windows (not even compiled there); any level or stadium music line in
the game; a pack made by the Studio page played by the game; the Playlist
options page; a career in which the fifth song is unlocked or gets unlocked
during the session; two players. The three replaced functions have no case in
`tools\test_decomp.ps1` (they depend on game state and on the pack).

## 3f. Extra songs: any number beyond the eight (built, route C ii)

    files\music.txt:   + Artist | Title | name
    files\Custom\name.wav (or .ogg, .mp3, .flac)

A line that starts with `+` is an extra song. It replaces nothing: the song
joins the race playlist (see "Which song opens" below for the order). No `Music.xml`
is needed. The eight slots, the profile and its eight on/off bits are not
touched.

**The list, as logged before the change** (a real race, original files):
a count at `+0x1CC` of the sound config object (`[0x1DA86C]`), at `+0x1D0` a
pointer to an array of pointers to 30-byte names (`Licensed\Track2`, ...), and
both handed to `sub_000B04C0` by race set-up (the call that returns to
`0x0009F7DB`). The stream object (`0x89C50`) keeps the array pointer and the
count (`+0x164`, `+0x168`); its next-song function (`0x896E0`) took
`(last + 1) % count`, so the list plays strictly in order and wraps. No fixed
size was found, and 18 entries played. The game frees the list
(`sub_000AF110`, by the count) when it builds the next one.

**The change** (`src\decomp\music_extra.c`, at the entry of `sub_000B04C0`):
read the `+` lines again, make a longer array and the new names with the game's
own allocator, shuffle everything, put it in the object (so the game frees it
like its own) and hand it on. A list that already holds the extras is left
alone. Without `+` lines, or with no playlist song enabled, nothing changes.
The shuffle uses its own random numbers, not the game's generator.

An extra song with no file, or a `.wav` that is not plain 16-bit PCM, is left
out with a `[MUSIC]` line. An `.ogg`/`.mp3`/`.flac` that fails to decode when
its turn comes is replaced by one of the licensed songs 1 to 4 (it has no slot
of its own). The game's side takes at most 1000 extras (a guard).

**Which song opens (December 2026).** A race lasts about one song, so with a plain shuffle a new song could go unheard for many races. The player's
songs (extras, and those in place of one of the eight) now go to the front, in shuffled order, and each race opens with one that has not opened a race since the
game was started. A line `order = mixed` in `music.txt` shuffles all songs together, `order = only` leaves the game's out; without a line it is
`first`. The Music page sets it. Race set-up has two calls of `sub_000B04C0` that play the list: the one returning to `0x0009F7DB`, and one for game mode 12 that
returns to `0x0009F712`. Checked in the log on Linux with `first` and `only`; `mixed` was not run in the game.

**Limits.** Extras are always on: the Playlist options page knows only the
eight. With all eight switched off the extras do not play either (the game's
own behaviour, level music, is kept). The list is fixed for the length of a
race set-up; a pause-menu Restart keeps the running list.

Studio: **Extra songs** on the Music page adds several files at once (a file
named `Artist - Title` fills in both), edits their text and removes them.
Server: `POST /api/music-song` with `extra` (`null` for a new one, else its
name) and `POST /api/music-reset` with `extra`.

**Run (Linux harness, no sound heard):** eight 3-second slot songs, six short
extra WAVs, a short .ogg, .mp3 and .flac, a damaged .ogg and a missing file:
the race list had 8 + 10 entries in shuffled order, 16 different songs opened
before the licensed song standing in for the damaged one (full length) took
the rest of the run; the missing file was logged and left out. Quitting to the
menu and starting a second race built 8 + 10 again (not doubled), no crash.
Nine extras with no slot songs: 7 licensed + 9 extra, the fifth still locked.
No pack: the 7-song list as before. Also `tools\test_music_pack.py`,
`tools\test_music_studio.py`, the resolver test on a made-up pack, and the
page in the built-in browser. **Not run:** Windows (not compiled there),
listening, the Playlist options page, all eight switched off, a career, split
screen or two players, a very large number of extras.

## 4. Routes compared

**A. Convert ahead of time, serve with the overlay (data only).**
A tool turns an OGG/MP3/FLAC/WAV into a 16-bit PCM WAV and writes `Music.xml`.
No game code. Limits: eight songs, replacing the licensed list; locked slot(s).
Decoding needs a library the Python side does not have (see section 5).

**B. Decode when the game opens the file (in the recomp). Built in step 2 (3c).** The path
translation (`kernel_path.c`, where the overlay and the vehicle resolver
already sit) asks "does `Custom\A1.wav` exist?"; a new resolver hook lets the
title answer "no, but `A1.ogg` does": decode it once to a cache file (PCM, or
better Xbox ADPCM) and serve that. The user drops `.ogg` and `.mp3`, no
conversion step, no 370 MB in the mod folder (cache is in the user data
folder, can be cleared). It is the same overlay mechanism; the added piece is
the decoder and the cache.

**C. More than eight songs.** Needs the playlist code: the profile's 8-bit
mask, the Playlist options page (8 fixed buttons *(inferred from
`PlaylistOption%d` and the 8 counted bits)*), the 30-byte name slots. Two ways:
(i) extend all of it (large, touches the profile format and a menu page);
(ii) leave the 8 and *append* extra songs to the shuffled list after
`sub_000AF360` builds it (a title hook with the list's layout above; extras
always on, no UI, still no locked-out problem). (ii) is small but needs an
exit hook or a replacement of `sub_000AF360`, which the entry-hook style
used so far does not give; a `DECOMP()` replacement has to reproduce the
function (890 bytes).

**D. Bypass the game's list and drive the mixer directly.** Ignore the game's
object, play a folder of songs from the mixer on our own schedule. Rejected: the
game's timing, pause, fade-out at the finish and the volume sliders all go
through the stream object, and the mixer has no notion of "race" or "menu".

## 5. Decoder licences (checked against the projects' own notices)

| Library | Formats | Licence |
| --- | --- | --- |
| `stb_vorbis` (nothings/stb) | OGG Vorbis | public domain (or MIT, user's choice) |
| `dr_mp3`, `dr_flac`, `dr_wav` (mackron/dr_libs) | MP3, FLAC, WAV | public domain (or MIT-0) |
| `minimp3` (lieff) | MP3 | CC0 |
| FFmpeg / libmpg123 / libvorbis | (many) | LGPL/GPL: **avoid** bundling |

Single-file C (now in `src/decomp/vendor/`, licence texts in `THIRD-PARTY.md`), all fit the MIT licence of the project and the "no GPL" rule
for the recomp. Decoder source must be checked in with its licence text next
to it (`third_party`/`external`, not game data). Opus, AAC and WMA are not
covered (Opus would add `opusfile` + `libopus`, BSD, but is a bigger step).
The notices at the end of the downloaded files (2026-12-15) were read: stb_vorbis v1.25 and dr_mp3/dr_flac offer public domain or MIT/MIT-0.

## 6. Recommended design (steps 1 to 4 are built; see 3b to 3e, which win where they differ)

Do A and B together as one feature, "Music packs", in the order below; leave C
(ii) for after people have used it.

1. **Pack format** (data only, in the mods `files` folder, so the launcher's
   existing mod packing and the file overlay carry it): `files\Music\Custom\<name>.wav`
   or `.ogg/.mp3/.flac` for each song, and `files\music.txt`, one line per
   song: `<Artist>|<Title>|<file name>` (eight at most), like the `vehicles.txt`
   / `riders.txt` files. Names are letters, digits, `_`, up to 24 characters
   (the game copies the `FileName` into a 30-byte slot, `Custom\` plus `.wav` is
   not counted *(inferred, not tested)*).
2. **`Music.xml` is generated**, not hand-written: the title (or the Studio)
   turns `music.txt` into the `Setup\Music.xml` the overlay serves; slots not
   given keep the licensed song, so a pack of three songs replaces three.
   (An empty `music.txt` entry could remove a slot; the shuffle needs at least
   one song, which the original profile already guarantees.)
3. **Decoder and cache** (route B) in the title: `src/decomp/music_files.c`
   with a resolver registered the same way as the vehicle resolver (a small
   patch to `kernel_path.c`, `patches\xboxrecomp-music-resolver.patch`):
   on a request for `X.wav` that is missing but `X.ogg|mp3|flac` exists (or
   `X.wav` exists but has a header the mixer cannot take: float, 24-bit,
   extra chunks), decode with the libraries above, write a canonical 16-bit
   PCM WAV (or Xbox ADPCM, see below) to `<user data>\music-cache\<hash>.wav`
   and serve that. Key the cache on size + modification time + decoder version.
4. **Studio page "Music"** (Vehicle Studio style): pick files, type artist and
   title, order, "Test" plays the file in the mixer outside a race, writes
   `music.txt`. Warn on songs over 10 minutes, mono 8-bit, and so on.
5. **Level music** is the same mechanism with a different list: `Sound.xml`
   `<Music>` names, so the pack may also replace `Music\<Level>\...` and
   `Music\FrontEnd\FrontEnd.wav` (tested for the front end). One extra
   line type in `music.txt` (`frontend|...`, `level:dunes|...`).
6. **Unlock** the song slots (so a custom song in the locked slot plays):
   inspect `mMusicTracksLockedOut` in the profile first (instrument: log the
   mask when the playlist is built, `sub_000AF360`), then either a title hook
   that forces the mask or a note to the user. Do not change before the log
   shows which bit.
7. **Later, only if asked:** more than eight songs (route C ii; built since, 3f), a "now playing"
   line, loudness normalisation at conversion (songs differ by 10 dB; the
   mixer has one music level), Xbox ADPCM in the cache (a quarter of the size;
   the mixer has the decoder, the encoder is about 100 lines).

## 7. Cost

| Step | Work | Notes |
| --- | --- | --- |
| 1 + 2 (pack format, generated Music.xml, WAV only) | about a day | no decoder, no patch; testable on Linux like this survey |
| 3 (decoder, resolver patch, cache) | 2 to 3 days | patch to `kernel_path.c` for both the Windows and POSIX halves (the overlay patch has both); decoder licences; a test that decodes known files |
| 4 (Studio page) | 1 to 2 days | needs steps 1 to 3; Tk, like the other pages |
| 5 (level and front end lists) | half a day | same code path |
| 6 (unlock) | half a day after the log | one profile mask |
| C (ii), more than eight | 2 to 4 days | list layout, an exit hook or a replacement of `sub_000AF360`, tests with 12 songs |

## 8. Risks

- **Disk and load time:** PCM is large; 3 needs the cache. Decoding a
  four-minute OGG takes well under a second on a modern CPU *(typical for
  stb_vorbis, not measured here)*; it is done when the game opens the file, so
  the first start of a song may stall a frame. Decode ahead at launcher start
  to be safe.
- **Heap writes from long names:** `FileName` is copied into a 30-byte slot
  *(read, not tested)*; the generator must refuse long names.
- **Locked slot:** handled in step 4 (3e); without that a song in the locked
  slot would be silent until the career unlocks it.
- **Unknown reader behaviour** with non-canonical WAVs: write canonical
  headers only; never serve the user's file untouched.
- **Windows output** (XAudio2) is the same mixer code, not run for this survey.
- **Copyright:** the pack carries the user's own songs; the repository and the
  release must never contain songs (same rule as game data). Say so in the
  Studio page.
- **Profile format:** extending past eight songs changes what the game saves;
  an old save must still load.

## 9. Settings added by the survey

| Variable | Meaning |
| --- | --- |
| `QPR2_MUSIC_DEBUG` | `1` logs the game's music functions as `[MUSIC] ...` (start, stop, race set-up, track object, stream object, Music.xml load) with the object and the first stack arguments (and text where an argument points at text). With `QPR2_SOUND_LOG=1` each music packet is logged with its tag, frames and peak. |

Code: `src/decomp/music_debug.c` (entry hooks, generated into
`src/render/d3d_hooks.c` by `tools/gen_d3d_hooks.py`), and a packet line in
`audio_game.c` under the existing `QPR2_SOUND_LOG`. No behaviour changes.
