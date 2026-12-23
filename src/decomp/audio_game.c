/* The game's side of the project's sound mixer (see audio_game.h): it keeps a
 * note of what the game has told each of its sound buffers and starts, changes
 * and stops mixer voices to match. */
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include "recomp/gen/recomp_types.h"
#include "audio_game.h"
#include "audio_mixer.h"
#include "../render/custom_tracks.h"

#ifdef _WIN32
#include <windows.h>
static SRWLOCK s_lock = SRWLOCK_INIT;
#define LOCK() AcquireSRWLockExclusive(&s_lock)
#define UNLOCK() ReleaseSRWLockExclusive(&s_lock)
#else
#include <pthread.h>
static pthread_mutex_t s_lock = PTHREAD_MUTEX_INITIALIZER;
#define LOCK() pthread_mutex_lock(&s_lock)
#define UNLOCK() pthread_mutex_unlock(&s_lock)
#endif

/* In the runtime's audio output: called for every 256 frames it renders. */
extern void (*g_apu_game_mix)(float (*mix)[2], int frames);

#define ARG(n) MEM32(g_esp + 4u + 4u * (n))     /* n-th stack argument */
#define SILENT (-10000)                         /* millibels */
/* Sounds placed in the world at the game's own volumes overload the output
 * with a full field of engines; the Xbox path played them lower. Measured in a
 * race: this is a little under the old loudness and leaves room for hits. */
#define WORLD_LEVEL 0.38f
int Vehicles_Count(void);
const char *Vehicles_NameOf(int index);
#define TAG_PCM 1
#define TAG_XBOX_ADPCM 0x69

typedef struct {
    uint32_t guest;                     /* the game's buffer object */
    uint32_t tag, channels, bits, rate;
    uint32_t data, bytes;
    uint32_t play_start, play_bytes, loop_start, loop_bytes;
    int volume, headroom, pitch, pitch_set;
    int spatial;
    float position[3], min_distance, max_distance;
    uint32_t voice;
    int paused;
    int engine;                         /* one more than its place in s_engines, or 0 */
    unsigned updates;                   /* for the log */
} Buffer;

/* Decoded sounds, kept for the whole run: the game's banks come to a few
 * megabytes, and a bank loaded again is found by its content. */
typedef struct {
    uint64_t hash;
    uint32_t bytes, tag, channels, bits;
    AudioClip clip;
} Clip;

#define BUFFERS 512
#define CLIPS 1024
static Buffer s_buffers[BUFFERS];
static Clip s_clips[CLIPS];
static int s_buffer_count, s_clip_count;
static int s_enabled = -1, s_log;
static float s_music_level = 1.0f;

/* From the in-game options screen: the music's level, 0 to 1. */
void AudioGame_SetMusicLevel(float level)
{
    s_music_level = level < 0 ? 0 : level > 1 ? 1 : level;
}

/* QPR2_SOUND_LOG: once a second, how loud the mixer's part and the rest of the
 * output (music, video) are. */
static void render_metered(float (*mix)[2], int frames)
{
    static double ours, rest;
    static float peak;
    static int counted;
    float before[256][2];
    int i, c, n = frames < 256 ? frames : 256;

    memcpy(before, mix, (size_t)n * sizeof *mix);
    AudioMixer_Render(mix, frames);
    for (i = 0; i < n; i++)
        for (c = 0; c < 2; c++) {
            float add = mix[i][c] - before[i][c];
            ours += (double)add * add;
            rest += (double)before[i][c] * before[i][c];
            if (fabsf(add) > peak)
                peak = fabsf(add);
        }
    counted += n;
    if (counted >= AUDIO_RATE) {
        fprintf(stderr, "[SOUND] level mixer rms %.0f peak %.0f, other rms"
                        " %.0f\n", sqrt(ours / (2.0 * counted)), peak,
                sqrt(rest / (2.0 * counted)));
        ours = rest = 0;
        peak = 0;
        counted = 0;
    }
}

static float percent(const char *name, float otherwise)
{
    const char *text = getenv(name);
    return text && *text ? (float)atof(text) / 100.0f : otherwise;
}

static int enabled(void)
{
    if (s_enabled < 0) {
        const char *text = getenv("QPR2_SOUND");
        LOCK();
        if (s_enabled < 0) {
            int on = !text || strcmp(text, "original");
            if (on) {
                const char *log = getenv("QPR2_SOUND_LOG");
                s_log = log && *log && *log != '0';
                AudioMixer_SetLevels(percent("QPR2_SOUND_GAIN", 1.0f),
                                     percent("QPR2_ENGINE_VOLUME", 1.0f),
                                     percent("QPR2_EFFECTS_VOLUME", 1.0f));
                AudioMixer_SetReverb(percent("QPR2_REVERB", 0.4f));
                s_music_level = percent("QPR2_MUSIC_VOLUME", 1.0f);
                g_apu_game_mix = s_log ? render_metered : AudioMixer_Render;
                fprintf(stderr, "[SOUND] the project's mixer plays the game's"
                                " sound and music\n");
            }
            s_enabled = on;
        }
        UNLOCK();
    }
    return s_enabled;
}

/* The note for the buffer in the first argument; NULL when switched off.
 * Returns with the lock held when it returns a buffer. */
static Buffer *buffer(void)
{
    uint32_t guest;
    Buffer *b;
    int i;

    if (!enabled())
        return NULL;
    guest = ARG(0);
    if (!guest)
        return NULL;
    LOCK();
    for (i = 0; i < s_buffer_count; i++)
        if (s_buffers[i].guest == guest)
            return &s_buffers[i];
    if (s_buffer_count == BUFFERS) {
        UNLOCK();
        return NULL;
    }
    b = &s_buffers[s_buffer_count++];
    memset(b, 0, sizeof *b);
    b->guest = guest;
    b->headroom = 600;                  /* DirectSound's own default */
    b->min_distance = 1.5f;
    b->max_distance = 75.0f;
    return b;
}

static float argument_float(int n)
{
    uint32_t bits = ARG(n);
    float value;
    memcpy(&value, &bits, sizeof value);
    return value;
}

static AudioSound sound_of(const Buffer *b)
{
    AudioSound s;
    int millibels = b->volume - b->headroom;

    memset(&s, 0, sizeof s);
    s.gain = b->volume <= SILENT ? 0.0f : (float)pow(10.0, millibels / 2000.0);
    /* pitch is in 4096ths of an octave from 48 kHz */
    s.rate = b->pitch_set ? (float)(48000.0 * pow(2.0, b->pitch / 4096.0))
                          : (float)b->rate;
    s.spatial = b->spatial;
    if (b->spatial)
        s.gain *= WORLD_LEVEL;
    memcpy(s.position, b->position, sizeof s.position);
    s.min_distance = b->min_distance;
    s.max_distance = b->max_distance;
    return s;
}

/* Engines of their own (engine_sound.h). The game plays every engine with the same two loops, one for pulling
 * and one for coasting, and sets them once a frame in 0x000B1690 from the engine's revolutions and throttle. For
 * a vehicle that has a line in engine_sounds.txt (docs/sound.md) the two are turned down to what the "recorded"
 * dial leaves of them, and an engine made of dials plays where they are, as loud as the two together. */
#define ENGINES 16
static struct {
    uint32_t quad;
    int vehicle;
    EngineDials dials;
    float revs, load;
    uint32_t voice;
} s_engines[ENGINES];
static int s_engine_now;                /* the one 0x000B1690 is setting; game thread only */

static void engine_stop(int e)
{
    if (s_engines[e].voice)
        AudioMixer_Stop(s_engines[e].voice);
    s_engines[e].voice = 0;
}

/* The made engine follows the game's two loops: heard while one of them plays. */
static void engine_follow(int e)
{
    AudioSound sound, one;
    int i, playing = 0;

    for (i = 0; i < s_buffer_count; i++) {
        const Buffer *b = &s_buffers[i];
        if (b->engine != e + 1 || !b->voice || b->paused)
            continue;
        one = sound_of(b);
        if (playing++)
            one.gain += sound.gain;
        sound = one;
    }
    if (!playing) {
        engine_stop(e);
        return;
    }
    sound.gain *= (float)s_engines[e].dials.volume;
    if (!s_engines[e].voice || !AudioMixer_Playing(s_engines[e].voice))
        s_engines[e].voice = AudioMixer_StartEngine(&s_engines[e].dials, &sound);
    else
        AudioMixer_Update(s_engines[e].voice, &sound);
    AudioMixer_SetEngine(s_engines[e].voice, s_engines[e].revs, s_engines[e].load);
}

static void update(Buffer *b)
{
    if (s_engine_now && b->engine != s_engine_now)
        b->engine = s_engine_now;
    if (b->voice) {
        AudioSound s = sound_of(b);
        if (b->engine)
            s.gain *= (float)s_engines[b->engine - 1].dials.recorded;
        AudioMixer_Update(b->voice, &s);
    }
}

/* This vehicle's line of engine_sounds.txt: "Name: volume=100 growl=60 ...". */
static int engine_line(const char *vehicle, char *out, size_t size)
{
    const char *folder = getenv("RECOMP_FILE_OVERLAY");
    char path[1024], line[512];
    size_t n = strlen(vehicle);
    int found = 0;
    FILE *f;

    if (!folder || !*folder || !n)
        return 0;
    snprintf(path, sizeof path, "%s/engine_sounds.txt", folder);
    f = fopen(path, "r");
    if (!f)
        return 0;
    while (!found && fgets(line, sizeof line, f))
        if (!strncmp(line, vehicle, n) && line[n] == ':') {
            snprintf(out, size, "%s", line + n + 1);
            found = 1;
        }
    fclose(f);
    return found;
}

/* A quad's vehicle: -1 when it is not known. The records start 4 bytes into the game's list. */
static int vehicle_of(uint32_t quad)
{
    uint32_t first = MEM32(0x1DA128u) + 4u, record = MEM32(quad + 0xEE0u);

    if (record < first || (record - first) % 0x478u || (record - first) / 0x478u >= (uint32_t)Vehicles_Count())
        return -1;
    return (int)((record - first) / 0x478u);
}

/* 0x000B1690 (ecx: a vehicle's sounds) is about to set the volume and pitch of its engine. */
void AudioGame_EngineEnter(void)
{
    uint32_t holder = MEM32(g_ecx + 0x50u), quad = holder ? MEM32(holder + 0x50u) : 0;
    int e, spare = -1, vehicle;
    char text[512];
    float revs, most, throttle;

    s_engine_now = 0;
    if (!quad || !enabled() || (vehicle = vehicle_of(quad)) < 0)
        return;
    LOCK();
    for (e = 0; e < ENGINES && s_engines[e].quad != quad; e++)
        if (spare < 0 && !s_engines[e].voice)
            spare = e;
    if (e == ENGINES)
        e = spare;
    if (e >= 0 && (s_engines[e].quad != quad || s_engines[e].vehicle != vehicle)) {
        int i;
        engine_stop(e);
        for (i = 0; i < s_buffer_count; i++)
            if (s_buffers[i].engine == e + 1)
                s_buffers[i].engine = 0;
        s_engines[e].quad = quad;
        s_engines[e].vehicle = vehicle;
        s_engines[e].dials.level = 0;       /* the game's own sound */
        if (engine_line(Vehicles_NameOf(vehicle), text, sizeof text)) {
            EngineSound_Read(&s_engines[e].dials, text);
            EngineSound_Prepare(&s_engines[e].dials);
            fprintf(stderr, "[SOUND] %s has an engine sound of its own:%s", Vehicles_NameOf(vehicle), text);
        }
    }
    if (e >= 0 && s_engines[e].dials.level > 0) {
        revs = MEMF(quad + 0x278u);
        most = MEMF(quad + 0x26Cu);
        throttle = MEMF(quad + 0x2C8u);
        s_engines[e].revs = most > 0 ? revs / most : 0;
        s_engines[e].load = throttle;
        s_engine_now = e + 1;
    }
    UNLOCK();
}

void AudioGame_EngineLeave(void)
{
    if (s_engine_now) {
        LOCK();
        engine_follow(s_engine_now - 1);
        UNLOCK();
        if (s_log && s_engine_now == 1) {
            static unsigned n;
            if (n++ % 60 == 0)
                fprintf(stderr, "[SOUND] engine 1: revs %.2f load %.2f\n", s_engines[0].revs, s_engines[0].load);
        }
    }
    s_engine_now = 0;
}

/* The sound of tyres. 0x000B1940 (ecx: one wheel's sound) works out each step how loud a wheel is, by the surface under
 * it: 28 records of 16 bytes at the start of the sound settings, from Setup\Sound.xml (sample, kind, volume, pitch).
 * Two surfaces are common on our maps that the game's own tracks hardly have, and sound wrong there:
 *  - gravel is as loud as the suspension is pressed together, which it is by the vehicle's own weight: 0.6 of the most
 *    while it stands still, for ever. Here every tyre is heard by how fast the vehicle moves as well, and gravel is softer;
 *  - wood is the screech of tarmac, an octave up and at full volume each time the suspension is pressed to its end, on
 *    every track but the Stadium. Here it is a soft rumble with the sample the Stadium's boards have.
 * The game's own tracks are left as they are. */
#define SOUND_SETTINGS 0x001DA86Cu
#define GRAVEL 8u
#define WOOD 21u
#define KIND_RUMBLE 0u
#define KIND_SCREECH 3u
#define FULL_SPEED 6.0f                 /* m/s from which a tyre is as loud as the game says */
static uint32_t s_wheel;
static float s_tyre_part = 1.0f;        /* of the loudness 0x000B1940 is about to set; 1 outside it */

static void tyre_surfaces(uint32_t settings)
{
    static uint32_t was[5], changed;    /* the game's own values, and the settings they belong to */
    uint32_t wood = settings + 16u * WOOD, gravel = settings + 16u * GRAVEL, i;
    int ours = CustomTracks_Files() != NULL;

    if (changed != settings || !ours) {
        if (changed == settings && MEM32(wood + 4) == KIND_RUMBLE) {
            for (i = 0; i < 4; i++)
                MEM32(wood + 4 * i) = was[i];
            MEM32(gravel + 8) = was[4];
        }
        changed = 0;
    }
    if (ours && MEM32(wood + 4) == KIND_SCREECH) {      /* read afresh for this track, or not changed yet */
        for (i = 0; i < 4; i++)
            was[i] = MEM32(wood + 4 * i);
        was[4] = MEM32(gravel + 8);
        MEM32(wood) = MEM32(settings);  /* the first surface, None, names that sample */
        MEM32(wood + 4) = KIND_RUMBLE;
        MEMF(wood + 8) = 0.6f;
        MEMF(wood + 12) = 1.0f;
        MEMF(gravel + 8) = 0.45f;
        changed = settings;
    }
}

void AudioGame_TyreEnter(void)
{
    uint32_t settings = MEM32(SOUND_SETTINGS), holder = MEM32(g_ecx + 0x50u), quad = holder ? MEM32(holder + 0x50u) : 0;

    s_wheel = g_ecx;
    s_tyre_part = 1.0f;
    if (!settings || !quad || !enabled())
        return;
    tyre_surfaces(settings);
    if (CustomTracks_Files()) {
        float along = MEMF(quad + 0x688u), across = MEMF(quad + 0x680u);
        float speed = (float)sqrt(along * along + across * across);
        s_tyre_part = speed < FULL_SPEED ? speed / FULL_SPEED : 1.0f;       /* what is no number changes nothing */
    }
}

void AudioGame_TyreLeave(void)
{
    static int log = -1;
    static unsigned n;
    uint32_t holder = MEM32(s_wheel + 0x50u), quad = holder ? MEM32(holder + 0x50u) : 0;

    if (log < 0)
        log = getenv("QPR2_TYRE_LOG") != NULL;
    if (log && quad && n++ % 37 == 0) {
        uint32_t wheel = MEM32(quad + 0x650u) + 0x114u * MEM32(s_wheel + 0x54u);
        fprintf(stderr, "[TYRE] %08x wheel %u surface %d heard as %d: loudness %.3f x %.3f; pressed %.3f of %.3f, speed %.2f\n",
                quad, MEM32(s_wheel + 0x54u), (int)MEM32(wheel + 0xE4u), (int)MEM32(s_wheel + 0x58u),
                MEMF(s_wheel + 0x5Cu), s_tyre_part, MEMF(wheel + 8u), MEMF(wheel + 0x64u), MEMF(quad + 0x688u));
    }
    s_tyre_part = 1.0f;
}

static void stop(Buffer *b)
{
    if (b->voice)
        AudioMixer_Stop(b->voice);
    b->voice = 0;
    b->paused = 0;
    if (b->engine) {                    /* the made engine stops with its loops */
        int e = b->engine - 1;
        b->engine = 0;
        engine_follow(e);
    }
}

static uint32_t frames_in(const Buffer *b, uint32_t bytes)
{
    if (b->tag == TAG_XBOX_ADPCM)
        return bytes / (36 * b->channels) * 64;
    return bytes / (b->channels * (b->bits / 8));
}

/* The buffer's play region, decoded. */
static const Clip *clip_of(const Buffer *b)
{
    const uint8_t *bytes;
    uint64_t hash = 0xcbf29ce484222325u;
    uint32_t length = b->play_bytes, frames, i;
    int16_t *samples;
    Clip *c;
    int n;

    if (!b->data || !length || (b->channels != 1 && b->channels != 2))
        return NULL;
    if (b->tag != TAG_XBOX_ADPCM &&
        (b->tag != TAG_PCM || (b->bits != 8 && b->bits != 16)))
        return NULL;
    if (b->play_start >= b->bytes || length > b->bytes - b->play_start ||
        length > 16u << 20)
        return NULL;
    bytes = (const uint8_t *)XBOX_PTR(b->data + b->play_start);
    for (i = 0; i < length; i++)
        hash = (hash ^ bytes[i]) * 0x100000001b3u;
    for (n = 0; n < s_clip_count; n++) {
        c = &s_clips[n];
        if (c->hash == hash && c->bytes == length && c->tag == b->tag &&
            c->channels == b->channels && c->bits == b->bits)
            return c;
    }
    frames = frames_in(b, length);
    if (!frames || s_clip_count == CLIPS)
        return NULL;
    samples = (int16_t *)malloc((size_t)frames * b->channels * sizeof *samples);
    if (!samples)
        return NULL;
    if (b->tag == TAG_XBOX_ADPCM)
        AudioMixer_DecodeAdpcm(bytes, length, b->channels, samples);
    else if (b->bits == 16)
        memcpy(samples, bytes, (size_t)frames * b->channels * sizeof *samples);
    else
        for (i = 0; i < frames * b->channels; i++)
            samples[i] = (int16_t)((bytes[i] - 128) * 256);
    c = &s_clips[s_clip_count++];
    c->hash = hash;
    c->bytes = length;
    c->tag = b->tag;
    c->channels = b->channels;
    c->bits = b->bits;
    c->clip.samples = samples;
    c->clip.frames = frames;
    c->clip.channels = b->channels;
    if (s_log)
        fprintf(stderr, "[SOUND] sound %016llx: %u frames, %u channel(s),"
                        " %u Hz\n", (unsigned long long)hash, frames,
                b->channels, b->rate);
    return c;
}

void AudioGame_SetFormat(void)
{
    Buffer *b = buffer();
    if (!b)
        return;
    if (ARG(1)) {
        uint32_t format = ARG(1);
        stop(b);
        b->tag = MEM32(format) & 0xFFFF;
        b->channels = MEM32(format) >> 16;
        b->rate = MEM32(format + 4);
        b->bits = MEM32(format + 14) & 0xFFFF;
        b->pitch_set = 0;
    }
    UNLOCK();
}

void AudioGame_SetData(void)
{
    Buffer *b = buffer();
    if (!b)
        return;
    stop(b);
    b->data = ARG(1);
    b->bytes = ARG(2);
    b->play_start = b->loop_start = 0;
    b->play_bytes = b->loop_bytes = b->bytes;
    UNLOCK();
}

void AudioGame_SetPlayRegion(void)
{
    Buffer *b = buffer();
    if (!b)
        return;
    b->play_start = ARG(1);
    b->play_bytes = ARG(2) ? ARG(2) :
                    b->bytes > b->play_start ? b->bytes - b->play_start : 0;
    b->loop_start = 0;
    b->loop_bytes = b->play_bytes;
    UNLOCK();
}

void AudioGame_SetLoopRegion(void)
{
    Buffer *b = buffer();
    if (!b)
        return;
    b->loop_start = ARG(1);
    b->loop_bytes = ARG(2) ? ARG(2) :
                    b->play_bytes > b->loop_start
                        ? b->play_bytes - b->loop_start : 0;
    UNLOCK();
}

void AudioGame_Play(void)
{
    Buffer *b = buffer();
    const Clip *c;
    uint32_t loops, start = 0, end = 0;
    AudioSound s;

    if (!b)
        return;
    loops = ARG(3) & 1;
    /* playing a looping sound that is already playing leaves it running */
    if (loops && b->voice && AudioMixer_Playing(b->voice)) {
        if (b->paused)
            AudioMixer_Pause(b->voice, 0);
        b->paused = 0;
        UNLOCK();
        return;
    }
    stop(b);
    c = clip_of(b);
    if (c) {
        if (loops) {
            start = frames_in(b, b->loop_start);
            end = start + frames_in(b, b->loop_bytes);
            if (end <= start)
                end = c->clip.frames;
        }
        s = sound_of(b);
        b->voice = AudioMixer_Start(&c->clip, &s, start, end);
        if (s_log)
            fprintf(stderr, "[SOUND] play %08x sound %016llx %s%s gain %.3f"
                            " rate %.0f at %.1f %.1f %.1f\n", b->guest,
                    (unsigned long long)c->hash, loops ? "loop" : "once",
                    s.spatial ? " 3d" : "", s.gain, s.rate, s.position[0],
                    s.position[1], s.position[2]);
    }
    UNLOCK();
}

void AudioGame_Stop(void)
{
    Buffer *b = buffer();
    if (!b)
        return;
    stop(b);
    UNLOCK();
}

void AudioGame_Pause(void)
{
    Buffer *b = buffer();
    if (!b)
        return;
    b->paused = ARG(1) != 0;
    if (b->voice)
        AudioMixer_Pause(b->voice, b->paused);
    if (b->engine)
        engine_follow(b->engine - 1);
    UNLOCK();
}

void AudioGame_SetVolume(void)
{
    Buffer *b = buffer();
    if (!b)
        return;
    b->volume = (int)ARG(1);
    if (s_tyre_part < 1.0f)             /* one of a tyre, set by 0x000B1940 */
        b->volume = s_tyre_part > 0.001f ? b->volume + (int)(2000.0 * log10(s_tyre_part)) : SILENT;
    update(b);
    if (s_log && b->voice && ++b->updates % 120 == 0) {
        AudioSound s = sound_of(b);
        fprintf(stderr, "[SOUND] now %08x%s gain %.3f rate %.0f at %.1f %.1f"
                        " %.1f\n", b->guest, s.spatial ? " 3d" : "", s.gain,
                s.rate, s.position[0], s.position[1], s.position[2]);
    }
    ARG(1) = (uint32_t)SILENT;          /* the original plays unheard */
    UNLOCK();
}

void AudioGame_SetPitch(void)
{
    Buffer *b = buffer();
    if (!b)
        return;
    b->pitch = (int)ARG(1);
    b->pitch_set = 1;
    update(b);
    UNLOCK();
}

void AudioGame_SetHeadroom(void)
{
    Buffer *b = buffer();
    if (!b)
        return;
    b->headroom = (int)ARG(1);
    update(b);
    UNLOCK();
}

void AudioGame_SetMode(void)
{
    Buffer *b = buffer();
    if (!b)
        return;
    b->spatial = ARG(1) != 2;           /* 2 is DS3DMODE_DISABLE */
    update(b);
    UNLOCK();
}

void AudioGame_SetMinDistance(void)
{
    Buffer *b = buffer();
    if (!b)
        return;
    b->min_distance = argument_float(1);
    update(b);
    UNLOCK();
}

void AudioGame_SetMaxDistance(void)
{
    Buffer *b = buffer();
    if (!b)
        return;
    b->max_distance = argument_float(1);
    update(b);
    UNLOCK();
}

/* The game gives positions relative to the listener's head. */
void AudioGame_SetPosition(void)
{
    Buffer *b = buffer();
    if (!b)
        return;
    b->position[0] = argument_float(1);
    b->position[1] = argument_float(2);
    b->position[2] = argument_float(3);
    update(b);
    UNLOCK();
}

/* ---- music ----
 *
 * The game's music object reads a WAV file into three packets in turn and
 * hands each to a DirectSound stream. The mixer takes a copy of each packet as
 * it is handed over and blanks the original, so the stream plays silence while
 * the game's timing stays as it was. Volume, pitch and state are read from the
 * object each time the game pumps it. */

#define PACKET_BYTES 0x4800
/* where the object keeps things */
#define MUSIC_VOLUME 0x0C               /* millibels */
#define MUSIC_PITCH 0x14
#define MUSIC_STATE 0x40                /* 1 playing, 3 paused, 4 and 5 stop */
#define MUSIC_STREAM 0x148
#define MUSIC_PACKETS 0x14C

typedef struct {
    uint32_t slot;                      /* where the stream pointer is kept */
    uint32_t tag, channels, bits, rate;
    uint32_t wfx;                       /* the WAVEFORMAT the game gave */
    uint32_t first_rate;                /* of the format the stream was created with */
    uint32_t given;                     /* bytes a frame, times 64, of that format */
} StreamFormat;

typedef struct {
    uint32_t object;                    /* the game's music object */
    int stream;                         /* in the mixer */
    uint32_t tag, channels, rate;       /* of the song it was handed last */
    int pace;                           /* the pitch the game's stream has now */
    int ended;                          /* the packet being filled has only the end of a song, of these: */
    StreamFormat last;
} Music;

uint32_t Vehicles_GuestCall(void (*function)(void), uint32_t self, int count, const uint32_t *args);
void sub_0013E30A(void);                /* IDirectSoundStream_SetPitch */

static StreamFormat s_formats[16];
static Music s_music[AUDIO_STREAMS];
static int s_format_next;

/* Bytes of 64 frames: ADPCM has 36 for each channel, 16-bit PCM 128. */
static uint32_t bytes_of_64(const StreamFormat *f)
{
    return (f->tag == TAG_XBOX_ADPCM ? 36u : 128u) * f->channels;
}

void AudioGame_StreamCreate(void)
{
    uint32_t format, slot;
    StreamFormat *f = NULL;
    int i;

    if (!enabled() || !ARG(0) || !ARG(1))
        return;
    format = MEM32(ARG(0) + 8);         /* DSSTREAMDESC.lpwfxFormat */
    slot = ARG(1);
    if (!format)
        return;
    LOCK();
    for (i = 0; i < 16 && !f; i++)
        if (s_formats[i].slot == slot)
            f = &s_formats[i];
    if (!f)
        f = &s_formats[s_format_next++ % 16];
    f->slot = slot;
    f->wfx = format;
    f->tag = MEM32(format) & 0xFFFF;
    f->channels = MEM32(format) >> 16;
    f->rate = MEM32(format + 4);
    f->bits = MEM32(format + 14) & 0xFFFF;
    f->first_rate = f->rate;
    f->given = bytes_of_64(f);
    UNLOCK();
}

/* The game keeps one stream for a whole playlist and rewrites the WAVEFORMAT
 * it gave at creation each time it opens the next file (measured, docs/
 * music-format.md), so the format is read again here: a playlist may mix
 * licensed ADPCM songs with PCM ones of another rate. */
static const StreamFormat *format_of(uint32_t object)
{
    int i;
    for (i = 0; i < 16; i++)
        if (s_formats[i].slot == object + MUSIC_STREAM) {
            StreamFormat *f = &s_formats[i];
            if (f->wfx) {
                f->tag = MEM32(f->wfx) & 0xFFFF;
                f->channels = MEM32(f->wfx) >> 16;
                f->rate = MEM32(f->wfx + 4);
                f->bits = MEM32(f->wfx + 14) & 0xFFFF;
            }
            return f;
        }
    return NULL;
}

static Music *music_of(uint32_t object)
{
    int i;
    for (i = 0; i < AUDIO_STREAMS; i++)
        if (s_music[i].stream && s_music[i].object == object)
            return &s_music[i];
    return NULL;
}

/* Frames a second of a song. The game's pitch for its music has the rate of the first
 * song of the playlist in it (0 is 48000 Hz, about -500 for 44100), and stays for the
 * others: what counts is how far it is from that rate. */
static float music_rate(const StreamFormat *f, int pitch)
{
    return pitch && f->first_rate ? (float)(48000.0 * pow(2.0, pitch / 4096.0) / f->first_rate * f->rate) : (float)f->rate;
}

static void set_music(const Music *m, const StreamFormat *f)
{
    int volume = (int)MEM32(m->object + MUSIC_VOLUME);
    float gain = volume <= SILENT ? 0.0f
                 /* 12 dB under the game's figure, as the old path played it */
                 : (float)pow(10.0, (volume - 1200) / 2000.0) * s_music_level;
    AudioMixer_StreamSet(m->stream, gain, music_rate(f, (int)MEM32(m->object + MUSIC_PITCH)),
                         MEM32(m->object + MUSIC_STATE) == 3);
}

/* The game's stream keeps the format of the first song for the whole playlist. It asks for the next packet when it
 * has played one, so after a song in PCM it asked for the ADPCM of the game's own
 * 3.6 times as fast as that is heard: the mixer's queue ran over and the song
 * raced by in shreds. Its pitch is what sets its pace (it plays silence), so it is
 * given the one with which it takes as many bytes a second as the song has.
 * That pitch, for the one the game wants; the same when all songs are the game's own. */
static int pace_of(const StreamFormat *f, int own)
{
    double pitch;

    if (!f->given || !bytes_of_64(f) || !f->rate || (bytes_of_64(f) == f->given && f->rate == f->first_rate))
        return own;
    pitch = 4096.0 * log2(music_rate(f, own) / 48000.0 * bytes_of_64(f) / f->given);
    return (int)floor((pitch < -32767.0 ? -32767.0 : pitch > 8191.0 ? 8191.0 : pitch) + 0.5);
}

/* IDirectSoundStream_SetPitch: the game calls it with its own pitch, often. */
void AudioGame_StreamPitch(void)
{
    const StreamFormat *f;
    uint32_t stream = ARG(0);
    int i;

    if (!enabled() || !stream)
        return;
    LOCK();
    for (i = 0; i < AUDIO_STREAMS; i++)
        if (s_music[i].stream && MEM32(s_music[i].object + MUSIC_STREAM) == stream) {
            f = format_of(s_music[i].object);
            if (f)
                MEM32(g_esp + 8u) = (uint32_t)(s_music[i].pace = pace_of(f, (int)ARG(1)));
            break;
        }
    UNLOCK();
}

/* The next song of a playlist is about to be opened, in the middle of filling a
 * packet (0x00089500) if the last one did not end with one. The game would fill
 * the rest from the new song, but a packet has one format; and its reader, which
 * takes whole ADPCM blocks only, then found the new song "at its end" as well and
 * went on to the one after. So the rest is left silent, and the new song starts
 * with the next packet. */
#define FILL_NEXT_SONG 0x00089584u      /* where 0x00089500 calls this from */
void AudioGame_StreamNextSong(void)
{
    uint32_t object = g_ecx, frame = g_esp + 4u, to, left;
    const StreamFormat *f;
    Music *m;

    if (!enabled() || MEM32(g_esp) != FILL_NEXT_SONG)
        return;
    to = MEM32(frame + 0x0C);
    left = MEM32(frame + 0x10);
    if (!to || !left || left >= PACKET_BYTES)
        return;                         /* it ended with a packet */
    LOCK();
    m = music_of(object);
    f = format_of(object);
    if (m && f) {
        m->last = *f;                   /* the game is about to write over its record */
        m->ended = 1;
        memset((void *)XBOX_PTR(to), 0, left);
        MEM32(frame + 0x10) = 0;
    }
    UNLOCK();
}

/* Called with the music object in ecx. */
void AudioGame_StreamPump(void)
{
    Music *m;
    const StreamFormat *f;
    uint32_t object = g_ecx, state, args[2] = {0, 0};

    if (!enabled())
        return;
    LOCK();
    m = music_of(object);
    f = format_of(object);
    if (m && f) {
        state = MEM32(object + MUSIC_STATE);
        if (m->tag == f->tag && m->channels == f->channels && m->rate == f->rate)
            set_music(m, f);            /* else the packet of the next song is yet to come */
        if (state == 4 || state == 5)
            AudioMixer_StreamFlush(m->stream);
        else if (state == 1 && m->pace != pace_of(f, (int)MEM32(object + MUSIC_PITCH))) {
            args[0] = MEM32(object + MUSIC_STREAM);     /* another song: AudioGame_StreamPitch does the rest */
            args[1] = MEM32(object + MUSIC_PITCH);
        }
    }
    UNLOCK();
    if (args[0])
        Vehicles_GuestCall(sub_0013E30A, 0, 2, args);   /* the stream's SetPitch */
}

/* The packets of the last song still with the game's stream are too short or too
 * long for the pace of this one, which can leave next to nothing queued for the
 * whole song. A moment of silence before it makes up for that. */
#define SONG_AHEAD 0.45f                /* seconds queued as a song starts */
static void next_song(int stream, uint32_t channels, float rate)
{
    static const int16_t silence[512];
    float missing = SONG_AHEAD - AudioMixer_StreamQueued(stream);
    int frames = missing > 0.0f ? (int)(missing * rate) : 0;

    AudioMixer_StreamTurn(stream, channels, rate);
    for (; frames > 0; frames -= 256)
        AudioMixer_StreamPush(stream, silence, frames < 256 ? (uint32_t)frames : 256u);
}

/* Called with the music object in ecx and the packet's number. */
void AudioGame_StreamPacket(void)
{
    static int16_t samples[PACKET_BYTES * 2];
    const StreamFormat *f;
    Music *m;
    uint32_t object = g_ecx, index = ARG(0), frames = 0;
    uint8_t *packet;
    int i;

    if (!enabled() || index > 2 || !MEM32(object + MUSIC_PACKETS))
        return;
    LOCK();
    f = format_of(object);
    m = music_of(object);
    if (m && f && m->ended) {
        m->ended = 0;
        f = &m->last;
    }
    if (!f || (f->channels != 1 && f->channels != 2)) {
        UNLOCK();
        return;                          /* unknown: the original plays it */
    }
    packet = (uint8_t *)XBOX_PTR(MEM32(object + MUSIC_PACKETS) +
                                 index * PACKET_BYTES);
    if (f->tag == TAG_XBOX_ADPCM)
        frames = AudioMixer_DecodeAdpcm(packet, PACKET_BYTES, f->channels, samples);
    else if (f->tag == TAG_PCM && f->bits == 16) {
        memcpy(samples, packet, PACKET_BYTES);
        frames = PACKET_BYTES / (2 * f->channels);
    }
    if (m && frames && (m->channels != f->channels || m->rate != f->rate))   /* the next song has another layout */
        next_song(m->stream, f->channels, music_rate(f, (int)MEM32(object + MUSIC_PITCH)));
    if (!m && frames)
        for (i = 0; i < AUDIO_STREAMS && !m; i++)
            if (!s_music[i].stream) {
                s_music[i].object = object;
                s_music[i].stream = AudioMixer_StreamOpen(f->channels);
                s_music[i].ended = 0;
                s_music[i].pace = (int)MEM32(object + MUSIC_PITCH);
                if (s_music[i].stream)
                    m = &s_music[i];
                if (m && s_log)
                    fprintf(stderr, "[SOUND] music %08x: %u channel(s),"
                                    " %u Hz\n", object, f->channels, f->rate);
            }
    if (m && frames) {
        if (s_log) {                    /* what the game's reader handed over (docs/music-format.md) */
            int peak = 0;
            uint32_t n = frames * f->channels, k;
            struct timespec t;
            timespec_get(&t, TIME_UTC);
            for (k = 0; k < n; k++)
                if (abs(samples[k]) > peak)
                    peak = abs(samples[k]);
            fprintf(stderr, "[SOUND] music %08x packet %u: tag %x, %u frames, peak %d;"
                            " the game's format record now says tag %x, %u channel(s), %u Hz; clock %.2f, queued %.2f s, pitch %d\n",
                    object, index, f->tag, frames, peak, MEM32(f->wfx) & 0xFFFF,
                    MEM32(f->wfx) >> 16, MEM32(f->wfx + 4), (double)(t.tv_sec % 10000) + t.tv_nsec * 1e-9,
                    AudioMixer_StreamQueued(m->stream), m->pace);
        }
        m->tag = f->tag;
        m->channels = f->channels;
        m->rate = f->rate;
        set_music(m, f);
        AudioMixer_StreamPush(m->stream, samples, frames);
        /* zero bytes are silence in both formats */
        memset(packet, 0, PACKET_BYTES);
    }
    UNLOCK();
}

/* Called with the music object in ecx, as it is destroyed. */
void AudioGame_StreamDestroy(void)
{
    Music *m;
    if (!enabled())
        return;
    LOCK();
    m = music_of(g_ecx);
    if (m) {
        AudioMixer_StreamClose(m->stream);
        m->stream = 0;
    }
    UNLOCK();
}
