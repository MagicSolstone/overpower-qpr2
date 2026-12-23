/* Checks of the project's sound mixer, with made-up sounds only. */
#include "audio_mixer.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int failed;
#define CHECK(what, ok) do { if (!(ok)) { printf("FAIL %s\n", what); failed++; } } while (0)

static int16_t tone[AUDIO_RATE], square[AUDIO_RATE / 5];
static float out[AUDIO_RATE][2];

static void render(int frames)
{
    memset(out, 0, sizeof out);
    AudioMixer_Render(out, frames);
}

static float peak(int from, int to, int c)
{
    float p = 0;
    int i;
    for (i = from; i < to; i++)
        if (fabsf(out[i][c]) > p)
            p = fabsf(out[i][c]);
    return p;
}

static float biggest_step(int from, int to)
{
    float p = 0;
    int i;
    for (i = from + 1; i < to; i++)
        if (fabsf(out[i][0] - out[i - 1][0]) > p)
            p = fabsf(out[i][0] - out[i - 1][0]);
    return p;
}

static int rising_crossings(int frames)
{
    int i, n = 0;
    for (i = 1; i < frames; i++)
        n += out[i - 1][0] < 0 && out[i][0] >= 0;
    return n;
}

int main(void)
{
    AudioClip clip = { tone, 48000, 1 };
    AudioClip loud = { square, AUDIO_RATE / 5, 1 };
    AudioSound s = { 1.0f, 48000.0f, 0, { 0, 0, 0 }, 1.5f, 75.0f };
    uint32_t v, a, b;
    int i;

    /* 480 Hz, a whole number of periods, so a loop has no seam */
    for (i = 0; i < 48000; i++)
        tone[i] = (int16_t)(8000 * sin(6.283185307 * 480 * i / 48000));
    for (i = 0; i < AUDIO_RATE / 5; i++)
        square[i] = (i / 50) & 1 ? 20000 : -20000;

    AudioMixer_Reset();
    v = AudioMixer_Start(&clip, &s, 0, 48000);
    CHECK("starts", v != 0 && AudioMixer_Playing(v));
    render(48000);
    CHECK("fades in", peak(0, 48, 0) < 800);
    CHECK("full level", fabsf(peak(4800, 9600, 0) - 8000) < 100);
    CHECK("pitch as recorded", abs(rising_crossings(48000) - 480) <= 2);
    render(48000);
    CHECK("loop has no click", biggest_step(0, 48000) < 600);

    s.rate = 96000;
    AudioMixer_Update(v, &s);
    render(4800);
    CHECK("pitch glides without a click", biggest_step(0, 4800) < 1100);
    render(48000);
    CHECK("an octave up", abs(rising_crossings(48000) - 960) <= 3);

    AudioMixer_Stop(v);
    render(4800);
    CHECK("stop fades", biggest_step(0, 4800) < 1100 && peak(0, 200, 0) > 4000);
    CHECK("stop ends", peak(2000, 4800, 0) == 0 && !AudioMixer_Playing(v));

    AudioMixer_Reset();
    s.rate = 48000;
    v = AudioMixer_Start(&clip, &s, 0, 0);
    render(48000);
    render(480);
    CHECK("a one-shot ends by itself", peak(0, 480, 0) == 0 && !AudioMixer_Playing(v));

    /* placement */
    AudioMixer_Reset();
    s.spatial = 1;
    s.position[0] = 5; s.position[2] = 0;
    AudioMixer_Start(&clip, &s, 0, 48000);
    render(9600);
    CHECK("right is right", peak(4800, 9600, 1) > 4 * peak(4800, 9600, 0));
    CHECK("not all in one ear", peak(4800, 9600, 0) > 100);

    AudioMixer_Reset();
    s.position[0] = 0; s.position[2] = 100;
    AudioMixer_Start(&clip, &s, 0, 48000);
    render(9600);
    CHECK("silent past the far distance", peak(0, 9600, 0) == 0);

    AudioMixer_Reset();
    s.position[2] = 75.0f - (75.0f - 1.5f) * 0.6f;      /* the 0.3 -> 0.5 area */
    AudioMixer_Start(&clip, &s, 0, 48000);
    render(9600);
    CHECK("the game's falloff curve", fabsf(peak(4800, 9600, 0) - 8000 * 0.5f) < 150);

    /* impacts: a pile of the same hit does not add up */
    AudioMixer_Reset();
    s.spatial = 0;
    a = AudioMixer_Start(&loud, &s, 0, 0);
    render(4800);
    CHECK("one loud hit is eased", peak(1000, 4800, 0) < 16000 && peak(1000, 4800, 0) > 9000);
    AudioMixer_Reset();
    for (i = 0; i < 6; i++)
        AudioMixer_Start(&loud, &s, 0, 0);
    render(4800);
    CHECK("six hits stay in range", peak(1000, 4800, 0) < 28000);

    AudioMixer_Reset();
    a = AudioMixer_Start(&clip, &s, 0, 48000);
    b = AudioMixer_Start(&clip, &s, 0, 48000);
    AudioMixer_Pause(a, 1);
    AudioMixer_Pause(b, 1);
    render(4800);
    CHECK("paused is silent", peak(0, 4800, 0) == 0);
    AudioMixer_Pause(a, 0);
    render(4800);
    CHECK("resumes", peak(2400, 4800, 0) > 7000);
    CHECK("old handles are harmless", !AudioMixer_Playing(12345 * 128 + 3));

    /* reverb: a tail on world sounds only, quieter than the sound, that dies */
    {
        float direct, tail, dry;
        AudioMixer_Reset();
        AudioMixer_SetReverb(0.4f);
        s.spatial = 1;
        s.position[0] = 0; s.position[2] = 1;
        AudioMixer_Start(&loud, &s, 0, 0);            /* 0.2 s */
        render(48000);
        direct = peak(1000, 9000, 0);
        tail = peak(12000, 20000, 0);
        CHECK("reverb leaves a tail", tail > direct * 0.02f);
        CHECK("tail well under the sound", tail < direct * 0.35f);
        CHECK("tail dies away", peak(43000, 48000, 0) < tail * 0.1f);
        printf("reverb at 40%%: sound %.0f, tail just after %.0f\n", direct, tail);

        AudioMixer_Reset();
        AudioMixer_SetReverb(0.4f);
        s.spatial = 0;
        AudioMixer_Start(&loud, &s, 0, 0);
        render(48000);
        dry = peak(12000, 20000, 0);
        CHECK("menu sounds stay dry", dry == 0);
    }

    /* streams: music in pieces plays seamlessly, pauses, stops */
    {
        int m;
        AudioMixer_Reset();
        m = AudioMixer_StreamOpen(1);
        CHECK("stream opens", m != 0);
        AudioMixer_StreamSet(m, 0.5f, 48000.0f, 0);
        render(480);
        CHECK("an empty stream is silent", peak(0, 480, 0) == 0);
        AudioMixer_StreamPush(m, tone, 4800);
        AudioMixer_StreamPush(m, tone + 4800, 4800);
        render(9600);
        CHECK("stream level", fabsf(peak(0, 9600, 0) - 4000) < 50 &&
                              fabsf(peak(0, 9600, 1) - 4000) < 50);
        CHECK("no click between pieces", biggest_step(0, 9600) < 300);
        CHECK("stream pitch", abs(rising_crossings(9600) - 96) <= 1);
        AudioMixer_StreamPush(m, tone, 9600);
        AudioMixer_StreamSet(m, 0.5f, 48000.0f, 1);
        render(480);
        CHECK("paused stream is silent", peak(0, 480, 0) == 0);
        AudioMixer_StreamSet(m, 0.5f, 48000.0f, 0);
        render(480);
        CHECK("stream resumes", peak(0, 480, 0) > 3000);
        /* the next song at half the rate: what is queued keeps its own */
        AudioMixer_Reset();
        m = AudioMixer_StreamOpen(1);
        AudioMixer_StreamSet(m, 0.5f, 48000.0f, 0);
        AudioMixer_StreamPush(m, tone, 9600);
        AudioMixer_StreamTurn(m, 1, 24000.0f);
        AudioMixer_StreamPush(m, tone, 9600);
        AudioMixer_StreamSet(m, 0.5f, 24000.0f, 0);
        render(9600);
        CHECK("the end of a song keeps its rate", abs(rising_crossings(9600) - 96) <= 1);
        render(9600);
        CHECK("the next song has its own", abs(rising_crossings(9600) - 48) <= 1);
        AudioMixer_StreamPush(m, tone, 9600);
        AudioMixer_StreamFlush(m);
        render(4800);
        CHECK("flush fades", peak(0, 480, 0) > 2000 && biggest_step(0, 4800) < 300);
        CHECK("flush empties", peak(3000, 4800, 0) == 0);
        AudioMixer_StreamClose(m);
    }

    /* Xbox ADPCM: one block of zero nibbles holds its starting value near */
    {
        uint8_t block[72];
        int16_t pcm[128];
        memset(block, 0, sizeof block);
        block[0] = 0xE8; block[1] = 0x03;               /* left starts at 1000 */
        block[4] = 0x18; block[5] = 0xFC;               /* right at -1000 */
        CHECK("adpcm frames", AudioMixer_DecodeAdpcm(block, 72, 2, pcm) == 64);
        CHECK("adpcm channels", pcm[0] == 1000 && pcm[1] == -1000 &&
                                pcm[126] == 1000 && pcm[127] == -1000);
    }

    printf(failed ? "%d checks failed\n" : "all sound mixer checks passed\n", failed);
    return failed != 0;
}
