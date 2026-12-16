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

## Not done yet

- Video sound on the new mixer.
- Replacing sounds with your own files.
- Dropping the original voices.
