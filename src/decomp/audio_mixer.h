/* The project's own sound mixer: plays the game's race sounds without the Xbox
 * sound chip. It knows nothing about the game or the operating system; the
 * caller hands it decoded samples and says how loud, how fast and where.
 * Output is added into a 48 kHz stereo float buffer in 16-bit units. */
#ifndef QPR2_AUDIO_MIXER_H
#define QPR2_AUDIO_MIXER_H

#include <stdint.h>
#include "engine_sound.h"

#define AUDIO_RATE 48000

/* Decoded sound. It must stay allocated while any voice may play it. */
typedef struct {
    const int16_t *samples;   /* interleaved when channels is 2 */
    uint32_t frames;
    uint32_t channels;        /* 1 or 2 */
} AudioClip;

typedef struct {
    float gain;               /* linear, 1 = as recorded */
    float rate;               /* source frames per second */
    int spatial;              /* placed in the world around the listener */
    float position[3];        /* metres from the head: right, up, forward */
    float min_distance;       /* full volume up to here */
    float max_distance;       /* silent from here */
} AudioSound;

/* How a voice is mixed: loops (engines, tyres) are smoothed; hits (thuds,
 * crashes) share a bus that keeps pile-ups from jumping out. */
enum { AUDIO_LOOP, AUDIO_HIT };

void AudioMixer_Reset(void);

/* Gain for everything, for the loops and for the hits (1 = unchanged). */
void AudioMixer_SetLevels(float master, float loops, float hits);

/* Open-air reverb on sounds placed in the world: 0 is none (the default after
 * a reset), 1 is the most. */
void AudioMixer_SetReverb(float level);

/* Start a sound. loop_start/loop_end are frames; loop_end 0 plays once.
 * Returns a voice handle (never 0), or 0 when nothing can play. */
uint32_t AudioMixer_Start(const AudioClip *clip, const AudioSound *sound,
                          uint32_t loop_start, uint32_t loop_end);
/* An engine made of dials (engine_sound.h), prepared, in place of a clip; sound->rate is not used. */
uint32_t AudioMixer_StartEngine(const EngineDials *dials, const AudioSound *sound);
void AudioMixer_SetEngine(uint32_t voice, float revs, float load);      /* 0 to 1 */
void AudioMixer_Update(uint32_t voice, const AudioSound *sound);
void AudioMixer_Stop(uint32_t voice);          /* fades out quickly */
void AudioMixer_Pause(uint32_t voice, int paused);
int AudioMixer_Playing(uint32_t voice);

/* Music and other sound that arrives a piece at a time. A stream plays what
 * has been pushed, in order, and is silent while there is nothing; it takes no
 * reverb and no part of the effects levels. */
#define AUDIO_STREAMS 4

/* Returns a stream handle (never 0), or 0 when none is free. */
int AudioMixer_StreamOpen(uint32_t channels);
void AudioMixer_StreamClose(int stream);
void AudioMixer_StreamPush(int stream, const int16_t *samples, uint32_t frames);
void AudioMixer_StreamSet(int stream, float gain, float rate, int paused);
/* What is pushed from now on is the next song, with its own channels and rate; what is
 * still queued keeps the rate it had. */
void AudioMixer_StreamTurn(int stream, uint32_t channels, float rate);
float AudioMixer_StreamQueued(int stream);     /* seconds pushed and not played yet */
void AudioMixer_StreamFlush(int stream);       /* fades, then drops the rest */

/* Add `frames` stereo frames to `mix`. Called from the audio thread. */
void AudioMixer_Render(float (*mix)[2], int frames);

/* Xbox ADPCM: blocks of 36 bytes a channel holding 64 samples. Returns the
 * frames written; `out` needs 64 frames for every whole block. */
uint32_t AudioMixer_DecodeAdpcm(const uint8_t *data, uint32_t bytes,
                                uint32_t channels, int16_t *out);

#endif
