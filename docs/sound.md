# Sound

## The project's own mixer

By default (**Sound effects: New** in the launcher), engines, tyres, hits and
menu sounds are played by `src/decomp/audio_mixer.c` instead of the emulated
Xbox sound chip; the music is too. **Original** (`QPR2_SOUND=original`) goes
back. The game still decides which sound plays, how loud, how fast and where.
Videos still go through the old path.

- `src/decomp/audio_mixer.c` - the mixer: four-point resampling, pitch, volume
  and position that glide between game frames, short fades at start and stop,
  stereo placement with the game's own distance falloff, a gentle compressor
  for impacts, a quieter second copy of a hit retriggered within 90 ms, and a
  light open-air reverb on sounds in the world.
  It knows nothing about the game, so it can serve the rebuilt game as it is.
- `src/decomp/audio_game.c` - listens to the game's DirectSound calls through
  entry hooks (listed in `tools/gen_d3d_hooks.py`), decodes the samples (Xbox
  ADPCM or PCM) and drives the mixer.
- Music: the game reads its WAV files into packets and hands them to a stream.
  The mixer copies each packet as it is handed over and blanks the original.
- `patches/xboxrecomp-sound.patch` - lets the runtime's audio output call the
  mixer.

The original voices still run, turned all the way down, because the game asks
them whether a sound has finished. Removing them is a later step.

## Settings

| Variable | Meaning |
| --- | --- |
| `QPR2_SOUND` | `original` for the old path; otherwise the project's mixer |
| `QPR2_REVERB` | reverb amount, percent (default 40; 0 is dry) |
| `QPR2_MUSIC_VOLUME` | music, percent |
| `QPR2_ENGINE_VOLUME` | looping sounds (engines, tyres), percent |
| `QPR2_EFFECTS_VOLUME` | one-off sounds (hits, crashes, menu), percent |
| `QPR2_SOUND_GAIN` | everything the mixer plays, percent |
| `QPR2_SOUND_LOG` | `1` logs sounds, voice states and levels as `[SOUND]` (music packets too) |
| `QPR2_MUSIC_DEBUG` | `1` logs the game's music functions, the locked-song mask and the playlist as `[MUSIC]`; see [music-format.md](music-format.md) |

## Test

`tools/audio_test.c` checks the mixer with made-up sounds:

```
cl /O2 /I src\decomp tools\audio_test.c src\decomp\audio_mixer.c
audio_test.exe
```

## The banks, and your own clips

The sounds are in `ATV\Sound\<bank>\SampleBank.xwb`: Riders (56 clips, one bank for all riders as far as known),
Vehicles (30), SpotFX (7), Stadium (7), and one 10-second background each for Dunes, Forest, Glacier, Indust and
Swamp. All are mono Xbox ADPCM at 44100 or 22050 Hz. A bank is `WBND`, version 1, flags, the count, a 64-byte name,
20 bytes a sound (format word, offset, length, loop start, loop length) and the data. The format word is: bit 0
ADPCM, bits 1-3 channels, bits 4-29 rate. The files name no sound.

The game's loader (`sub_00087AE0`) reads the whole file and sizes its memory from the file and the count, so a clip
may be any length. The Studio's Sounds screen (`tools/wavebank.py`) rebuilds a bank with your clips and puts it in
`mods/files/Sound/<bank>/SampleBank.xwb`, where the file overlay serves it in place of the disc's; with nothing of
yours left the file is removed. Your labels are in `mods/sounds.json`. The browser decodes your file and mixes it
to one channel at the clip's rate; the server encodes it. A clip taken from the Library is a copy: replacing the
Library file later does not change the game's sound.

A rebuilt bank holds the game's other sounds, so it is game data: never share it or put it in a package.

**Tested** (2026-12-16, Linux build, headless, from the log): a race loaded rebuilt Riders, Vehicles and SpotFX
banks through the overlay and played clips at their new, longer lengths (rider clips 3 s for 0.1 to 1.6 s, 4 MB for
0.9 MB). Not heard by ear, not tried on Windows, the Stadium and background banks not exercised, and no upper limit
on a bank's size found or looked for.

## Not done yet

- Video sound on the new mixer.
- Saying which clip is which (hit, cheer, fall), and whether riders use different ones.
- A voice of its own for an added rider.
- Dropping the original voices.
