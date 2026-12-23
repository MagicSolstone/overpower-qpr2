/* The project's own sound mixer (see audio_mixer.h).
 *
 * What it does that the Xbox path did not:
 *  - four-point resampling, so pitched engines stay clean;
 *  - pitch, volume and position glide between the game's updates instead of
 *    stepping once per frame;
 *  - sounds fade over a few milliseconds when they start and stop;
 *  - impacts share a gentle compressor, and the same hit retriggered within a
 *    moment is quieter, so a pile-up does not jump out of the mix;
 *  - plain stereo placement, with no filtering meant for a television;
 *  - a light open-air reverb on sounds in the world (menu sounds stay dry). */
#include "audio_mixer.h"

#include <math.h>
#include <stdlib.h>
#include <string.h>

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

#define VOICES 128
#define BLOCK 32                       /* parameters move once per block */

#define SPEED_OF_SOUND 343.0f
#define DOPPLER_LIMIT 0.06f            /* at most 6% either way */
#define PAN_WIDTH 0.8f                 /* never all the way into one ear */

#define REPEAT_WINDOW (AUDIO_RATE / 11)   /* the same hit again within 90 ms */
#define REPEAT_GAIN 0.5f

#define HIT_THRESHOLD 9000.0f          /* where the impact bus starts to give */
#define HIT_RATIO 3.0f

typedef struct {
    int active;
    uint32_t serial;                   /* tells a reused slot from the old one */
    AudioClip clip;
    AudioSound target;
    uint32_t loop_start, loop_end;     /* frames; loop_end 0 = play once */
    int kind, paused, stopping;
    double at;                         /* play position in source frames */
    float rate, left, right;           /* what is sounding now */
    float muffle, low[2];              /* behind the listener */
    float fade, fade_step;             /* start and stop ramps */
    float start_gain;                  /* repeat suppression */
    float distance, doppler, doppler_target;
    uint64_t distance_time;
    uint64_t started;
    int fresh;                         /* no block rendered yet */
    int made;                          /* an engine made of dials, not a clip */
    EngineDials dials;
    EngineSound engine;
    float revs, load;
} Voice;

static Voice s_voices[VOICES];
static uint32_t s_serial;
static uint64_t s_clock;               /* output frames rendered */
static float s_master = 1.0f, s_loops = 1.0f, s_hits = 1.0f;
static float s_hit_envelope;

/* The reverb: a short pre-delay, then for each ear four echo loops that lose
 * their highs as they repeat, smeared by two all-pass filters. The lengths are
 * unrelated primes, a little longer on the right, so it sounds wide and never
 * rings on one note. About 0.9 s long. */
#define PRE_DELAY 961
#define COMBS 4
#define COMB_MAX 1789
#define ALLPASSES 2
#define ALLPASS_MAX 631
#define REVERB_SECONDS 0.9
#define REVERB_DAMP 0.35f
#define REVERB_WET 0.07f               /* output gain at level 1 */

static const int s_comb_length[2][COMBS] = {
    { 1693, 1759, 1623, 1553 }, { 1721, 1787, 1657, 1583 } };
static const int s_allpass_length[2][ALLPASSES] = {
    { 601, 479 }, { 631, 499 } };

static struct {
    float pre[PRE_DELAY];
    float comb[2][COMBS][COMB_MAX], damp[2][COMBS], feedback[2][COMBS];
    float allpass[2][ALLPASSES][ALLPASS_MAX];
    float rumble;
    int pre_at, comb_at[2][COMBS], allpass_at[2][ALLPASSES];
} s_room;
static float s_reverb;

/* keeps a dying tail from turning into very slow denormal arithmetic */
static float flush(float x)
{
    return x > -1e-12f && x < 1e-12f ? 0.0f : x;
}

static void reverb_reset(void)
{
    int e, i;
    memset(&s_room, 0, sizeof s_room);
    for (e = 0; e < 2; e++)
        for (i = 0; i < COMBS; i++)
            s_room.feedback[e][i] = (float)pow(
                10.0, -3.0 * s_comb_length[e][i] / (REVERB_SECONDS * AUDIO_RATE));
}

static void reverb_run(const float *send, float (*mix)[2], int frames)
{
    int n, e, i;
    for (n = 0; n < frames; n++) {
        float in = s_room.pre[s_room.pre_at];
        s_room.pre[s_room.pre_at] = send[n];
        if (++s_room.pre_at == PRE_DELAY)
            s_room.pre_at = 0;
        /* leave the low rumble of the engines out, or it turns to mud */
        s_room.rumble = flush(s_room.rumble + (in - s_room.rumble) * 0.02f);
        in -= s_room.rumble;
        for (e = 0; e < 2; e++) {
            float out = 0.0f;
            for (i = 0; i < COMBS; i++) {
                int *at = &s_room.comb_at[e][i];
                float y = s_room.comb[e][i][*at];
                s_room.damp[e][i] = flush(y + (s_room.damp[e][i] - y) * REVERB_DAMP);
                s_room.comb[e][i][*at] = in + s_room.damp[e][i] * s_room.feedback[e][i];
                if (++*at == s_comb_length[e][i])
                    *at = 0;
                out += y;
            }
            for (i = 0; i < ALLPASSES; i++) {
                int *at = &s_room.allpass_at[e][i];
                float y = s_room.allpass[e][i][*at];
                s_room.allpass[e][i][*at] = flush(out + y * 0.5f);
                if (++*at == s_allpass_length[e][i])
                    *at = 0;
                out = y - out;
            }
            mix[n][e] += out * s_reverb * REVERB_WET;
        }
    }
}

static float clampf(float x, float lo, float hi)
{
    return x < lo ? lo : x > hi ? hi : x;
}

/* One step toward the target with the given time constant, per block. */
static float glide(float now, float target, float seconds)
{
    float k = 1.0f - (float)exp(-(double)BLOCK / (AUDIO_RATE * seconds));
    return now + (target - now) * k;
}

/* The game's own falloff: full to min_distance, then these points evenly
 * spaced out to silence at max_distance. */
static float rolloff(float d, float min_d, float max_d)
{
    static const float curve[] = { 1.0f, 0.8f, 0.5f, 0.3f, 0.1f, 0.0f };
    float x;
    int i;
    if (d <= min_d || max_d <= min_d)
        return 1.0f;
    if (d >= max_d)
        return 0.0f;
    x = (d - min_d) / (max_d - min_d) * 5.0f;
    i = (int)x;
    if (i > 4)
        i = 4;
    return curve[i] + (curve[i + 1] - curve[i]) * (x - (float)i);
}

static float length3(const float *p)
{
    return (float)sqrt(p[0] * p[0] + p[1] * p[1] + p[2] * p[2]);
}

/* Left and right gain, and how muffled, for where the sound is now. */
static void place(const Voice *v, float *left, float *right, float *muffle)
{
    const AudioSound *s = &v->target;
    float gain = s->gain * v->start_gain * s_master *
                 (v->kind == AUDIO_LOOP ? s_loops : s_hits);
    float d, side, behind, angle;

    *muffle = 0.0f;
    if (!s->spatial) {
        *left = *right = gain;
        return;
    }
    d = length3(s->position);
    gain *= rolloff(d, s->min_distance, s->max_distance);
    side = d > 0.001f ? s->position[0] / d : 0.0f;
    behind = d > 0.001f ? clampf(-s->position[2] / d, 0.0f, 1.0f) : 0.0f;
    /* something on top of the listener has no side */
    if (s->min_distance > 0.0f && d < s->min_distance) {
        side *= d / s->min_distance;
        behind *= d / s->min_distance;
    }
    angle = (clampf(side, -1.0f, 1.0f) * PAN_WIDTH + 1.0f) * 0.78539816f;
    gain *= 1.0f - 0.15f * behind;
    *left = gain * 1.41421356f * (float)cos(angle);
    *right = gain * 1.41421356f * (float)sin(angle);
    *muffle = behind;
}

/* Doppler from how fast the distance is really changing, measured over at
 * least 30 ms so one uneven game frame cannot warble the pitch. */
static void track_distance(Voice *v)
{
    float d, speed, elapsed;
    if (!v->target.spatial)
        return;
    d = length3(v->target.position);
    elapsed = (float)(s_clock - v->distance_time) / AUDIO_RATE;
    if (v->fresh) {
        v->distance = d;
        v->distance_time = s_clock;
        return;
    }
    if (elapsed < 0.030f)
        return;
    speed = (d - v->distance) / elapsed;
    v->distance = d;
    v->distance_time = s_clock;
    if (speed > 120.0f || speed < -120.0f)      /* the camera cut, not motion */
        speed = 0.0f;
    v->doppler_target = clampf(SPEED_OF_SOUND / (SPEED_OF_SOUND + speed),
                               1.0f - DOPPLER_LIMIT, 1.0f + DOPPLER_LIMIT);
}

/* Several seconds, far more than the game keeps queued. */
#define STREAM_FRAMES (1u << 18)

typedef struct {
    int16_t *ring;                     /* stereo, STREAM_FRAMES long */
    int open, paused, flushing;
    uint32_t channels;
    uint64_t written;                  /* frames pushed since opening */
    double at;                         /* frames played, same count */
    float gain, target, rate, fade;
    uint64_t turn;                     /* before this frame: the song before, at rate_before */
    float rate_before;
    int started;
} Stream;

static Stream s_streams[AUDIO_STREAMS];

static Stream *stream_of(int handle)
{
    return handle > 0 && handle <= AUDIO_STREAMS && s_streams[handle - 1].open
               ? &s_streams[handle - 1] : NULL;
}

int AudioMixer_StreamOpen(uint32_t channels)
{
    int i, handle = 0;
    if (channels != 1 && channels != 2)
        return 0;
    LOCK();
    for (i = 0; i < AUDIO_STREAMS && !handle; i++) {
        Stream *s = &s_streams[i];
        int16_t *ring = s->ring;
        if (s->open)
            continue;
        if (!ring)                     /* kept for the next stream */
            ring = (int16_t *)malloc(STREAM_FRAMES * 2 * sizeof *ring);
        if (!ring)
            break;
        memset(s, 0, sizeof *s);
        s->ring = ring;
        s->open = 1;
        s->channels = channels;
        s->rate = AUDIO_RATE;
        s->fade = 1.0f;
        handle = i + 1;
    }
    UNLOCK();
    return handle;
}

void AudioMixer_StreamClose(int stream)
{
    Stream *s;
    LOCK();
    s = stream_of(stream);
    if (s)
        s->open = 0;
    UNLOCK();
}

void AudioMixer_StreamPush(int stream, const int16_t *samples, uint32_t frames)
{
    Stream *s;
    uint32_t i;
    LOCK();
    s = stream_of(stream);
    if (s) {
        if (s->flushing) {             /* new sound: drop what was fading */
            s->at = (double)s->written;
            s->flushing = 0;
            s->fade = 1.0f;
            s->started = 0;
        }
        for (i = 0; i < frames; i++) {
            size_t to = (size_t)(s->written % STREAM_FRAMES) * 2;
            s->ring[to] = samples[i * s->channels];
            s->ring[to + 1] = samples[i * s->channels + s->channels - 1];
            s->written++;
        }
        /* far more pushed than played: keep the newest */
        if ((double)s->written - s->at > STREAM_FRAMES - 4)
            s->at = (double)(s->written - (STREAM_FRAMES - 4));
    }
    UNLOCK();
}

void AudioMixer_StreamSet(int stream, float gain, float rate, int paused)
{
    Stream *s;
    LOCK();
    s = stream_of(stream);
    if (s) {
        s->target = gain;
        s->rate = rate;
        s->paused = paused;
    }
    UNLOCK();
}

void AudioMixer_StreamTurn(int stream, uint32_t channels, float rate)
{
    Stream *s;
    LOCK();
    s = stream_of(stream);
    if (s && (channels == 1 || channels == 2)) {
        if (s->at >= (double)s->turn)   /* else a song shorter than the queue: keep the oldest rate */
            s->rate_before = s->rate;
        s->turn = s->written;
        s->channels = channels;
        s->rate = rate;
    }
    UNLOCK();
}

float AudioMixer_StreamQueued(int stream)
{
    Stream *s;
    double seconds = 0.0, from;
    LOCK();
    s = stream_of(stream);
    if (s) {
        from = s->at;
        if (from < (double)s->turn && s->rate_before > 0.0f) {
            seconds = ((double)s->turn - from) / s->rate_before;
            from = (double)s->turn;
        }
        if (s->rate > 0.0f && (double)s->written > from)
            seconds += ((double)s->written - from) / s->rate;
    }
    UNLOCK();
    return (float)seconds;
}

void AudioMixer_StreamFlush(int stream)
{
    Stream *s;
    LOCK();
    s = stream_of(stream);
    if (s && !s->flushing) {
        if (s->paused || !s->started)
            s->at = (double)s->written;
        else
            s->flushing = 1;
    }
    UNLOCK();
}

static float stream_sample(const Stream *s, int64_t i, int channel)
{
    if (i < 0 || (uint64_t)i >= s->written)
        return 0.0f;
    return s->ring[(size_t)((uint64_t)i % STREAM_FRAMES) * 2 + channel];
}

static void render_stream(Stream *s, float (*out)[2], int frames)
{
    float next, delta;
    int i, c;

    if (!s->started) {
        if ((double)s->written <= s->at)
            return;
        s->gain = s->target;
        s->started = 1;
    }
    next = glide(s->gain, s->target * s_master, 0.030f);
    delta = (next - s->gain) / BLOCK;
    for (i = 0; i < frames && s->at < (double)s->written; i++) {
        int64_t k = (int64_t)s->at;
        float t = (float)(s->at - (double)k);
        if (s->flushing) {
            s->fade -= 1.0f / (AUDIO_RATE * 0.050f);
            if (s->fade <= 0.0f) {
                s->at = (double)s->written;
                s->flushing = 0;
                s->fade = 1.0f;
                s->started = 0;
                return;
            }
        }
        for (c = 0; c < 2; c++) {
            float a = stream_sample(s, k - 1, c), b = stream_sample(s, k, c);
            float d1 = stream_sample(s, k + 1, c), d2 = stream_sample(s, k + 2, c);
            float y = b + 0.5f * t * (d1 - a + t * (2.0f * a - 5.0f * b +
                      4.0f * d1 - d2 + t * (3.0f * (b - d1) + d2 - a)));
            out[i][c] += y * s->gain * s->fade;
        }
        s->gain += delta;
        s->at += (double)(s->at < (double)s->turn ? s->rate_before : s->rate) / AUDIO_RATE;
    }
}

void AudioMixer_Reset(void)
{
    int i;
    LOCK();
    for (i = 0; i < AUDIO_STREAMS; i++)
        s_streams[i].open = 0;
    memset(s_voices, 0, sizeof s_voices);
    s_hit_envelope = 0.0f;
    s_master = s_loops = s_hits = 1.0f;
    s_reverb = 0.0f;
    reverb_reset();
    UNLOCK();
}

void AudioMixer_SetReverb(float level)
{
    LOCK();
    if (s_reverb == 0.0f)
        reverb_reset();
    s_reverb = clampf(level, 0.0f, 1.0f);
    UNLOCK();
}

void AudioMixer_SetLevels(float master, float loops, float hits)
{
    LOCK();
    s_master = master;
    s_loops = loops;
    s_hits = hits;
    UNLOCK();
}

static Voice *find(uint32_t handle)
{
    Voice *v;
    if (!handle)
        return NULL;
    v = &s_voices[handle % VOICES];
    return v->active && v->serial == handle / VOICES ? v : NULL;
}

static uint32_t start(const AudioClip *clip, const AudioSound *sound, uint32_t loop_start, uint32_t loop_end,
                      const EngineDials *dials)
{
    Voice *v = NULL;
    uint32_t handle;
    int i;

    if (!clip || !clip->samples || !clip->frames ||
        (clip->channels != 1 && clip->channels != 2))
        return 0;
    LOCK();
    for (i = 0; i < VOICES && !v; i++)
        if (!s_voices[i].active)
            v = &s_voices[i];
    if (!v) {                                    /* take the oldest hit */
        for (i = 0; i < VOICES; i++)
            if (s_voices[i].kind == AUDIO_HIT &&
                (!v || s_voices[i].started < v->started))
                v = &s_voices[i];
        if (!v)
            v = &s_voices[0];
    }
    memset(v, 0, sizeof *v);
    v->active = 1;
    s_serial = s_serial % 0xFFFFFFu + 1;
    v->serial = s_serial;
    v->clip = *clip;
    v->target = *sound;
    if (loop_end > clip->frames)
        loop_end = clip->frames;
    if (loop_end && loop_start >= loop_end)
        loop_start = 0;
    v->loop_start = loop_start;
    v->loop_end = loop_end;
    v->kind = loop_end ? AUDIO_LOOP : AUDIO_HIT;
    v->rate = sound->rate;
    v->doppler = v->doppler_target = 1.0f;
    v->start_gain = 1.0f;
    v->started = s_clock;
    v->fresh = 1;
    if (dials) {
        v->made = 1;
        v->dials = *dials;
        EngineSound_Begin(&v->engine);
    }
    /* 3 ms in for a hit keeps its edge; 20 ms for a loop hides the seam */
    v->fade_step = 1.0f / (AUDIO_RATE * (v->kind == AUDIO_HIT ? 0.003f : 0.020f));
    if (v->kind == AUDIO_HIT)
        for (i = 0; i < VOICES; i++) {
            const Voice *o = &s_voices[i];
            if (o != v && o->active && o->kind == AUDIO_HIT &&
                o->clip.samples == clip->samples &&
                s_clock - o->started < REPEAT_WINDOW) {
                v->start_gain = REPEAT_GAIN;
                break;
            }
        }
    track_distance(v);
    handle = v->serial * VOICES + (uint32_t)(v - s_voices);
    UNLOCK();
    return handle;
}

uint32_t AudioMixer_Start(const AudioClip *clip, const AudioSound *sound,
                          uint32_t loop_start, uint32_t loop_end)
{
    return start(clip, sound, loop_start, loop_end, NULL);
}

uint32_t AudioMixer_StartEngine(const EngineDials *dials, const AudioSound *sound)
{
    static const int16_t none[2];
    AudioClip clip = { none, 2, 1 };

    return start(&clip, sound, 0, 2, dials);
}

void AudioMixer_SetEngine(uint32_t voice, float revs, float load)
{
    Voice *v;
    LOCK();
    v = find(voice);
    if (v) {
        v->revs = revs;
        v->load = load;
    }
    UNLOCK();
}

void AudioMixer_Update(uint32_t voice, const AudioSound *sound)
{
    Voice *v;
    LOCK();
    v = find(voice);
    if (v && !v->stopping) {
        v->target = *sound;
        if (v->fresh) {
            v->rate = sound->rate;
            v->distance = length3(sound->position);
        }
    }
    UNLOCK();
}

void AudioMixer_Stop(uint32_t voice)
{
    Voice *v;
    LOCK();
    v = find(voice);
    if (v && !v->stopping) {
        v->stopping = 1;
        if (v->fresh || v->paused)
            v->active = 0;
        else
            v->fade_step = -1.0f /
                (AUDIO_RATE * (v->kind == AUDIO_HIT ? 0.008f : 0.030f));
    }
    UNLOCK();
}

void AudioMixer_Pause(uint32_t voice, int paused)
{
    Voice *v;
    LOCK();
    v = find(voice);
    if (v) {
        if (v->paused && !paused) {
            v->fade = 0.0f;
            v->fade_step = 1.0f / (AUDIO_RATE * 0.010f);
        }
        v->paused = paused;
    }
    UNLOCK();
}

int AudioMixer_Playing(uint32_t voice)
{
    int playing;
    Voice *v;
    LOCK();
    v = find(voice);
    playing = v && !v->stopping;
    UNLOCK();
    return playing;
}

/* The source sample `i`, following the loop or silence outside the clip. */
static float source(const Voice *v, int64_t i, uint32_t channel)
{
    if (v->loop_end) {
        int64_t span = (int64_t)v->loop_end - v->loop_start;
        while (i >= v->loop_end)
            i -= span;
    }
    if (i < 0 || i >= v->clip.frames)
        return 0.0f;
    return v->clip.samples[(size_t)i * v->clip.channels + channel];
}

/* Catmull-Rom through four neighbouring samples. */
static float sample_at(const Voice *v, double at, uint32_t channel)
{
    int64_t i = (int64_t)at;
    float t = (float)(at - (double)i);
    float a = source(v, i - 1, channel), b = source(v, i, channel);
    float c = source(v, i + 1, channel), d = source(v, i + 2, channel);
    return b + 0.5f * t * (c - a + t * (2.0f * a - 5.0f * b + 4.0f * c - d +
                                        t * (3.0f * (b - c) + d - a)));
}

/* `send` collects what goes into the reverb; NULL for a sound that has none. */
static void render_voice(Voice *v, float (*out)[2], float *send, int frames)
{
    float left, right, muffle, step_left, step_right, smooth, made[BLOCK];
    double step;
    int i;

    track_distance(v);
    place(v, &left, &right, &muffle);
    if (v->fresh) {
        v->left = left;
        v->right = right;
        v->muffle = muffle;
        v->rate = v->target.rate;
        v->fresh = 0;
    } else {
        left = glide(v->left, left, 0.012f);
        right = glide(v->right, right, 0.012f);
        v->muffle = glide(v->muffle, muffle, 0.050f);
        v->rate = glide(v->rate, v->target.rate,
                        v->kind == AUDIO_LOOP ? 0.030f : 0.008f);
        v->doppler = glide(v->doppler, v->doppler_target, 0.100f);
    }
    step_left = (left - v->left) / BLOCK;
    step_right = (right - v->right) / BLOCK;
    step = (double)v->rate * v->doppler / AUDIO_RATE;
    if (step < 0.0)
        step = 0.0;
    if (step > 8.0)
        step = 8.0;
    if (v->made)                        /* the doppler moves its revs a little */
        EngineSound_Render(&v->engine, &v->dials, v->revs * v->doppler, v->load, made, frames);
    /* one-pole low-pass: wide open in front, about 5 kHz right behind */
    smooth = 1.0f - 0.52f * v->muffle;

    for (i = 0; i < frames; i++) {
        float l, r;
        l = v->made ? made[i] : sample_at(v, v->at, 0);
        r = v->clip.channels == 2 ? sample_at(v, v->at, 1) : l;
        v->low[0] += (l - v->low[0]) * smooth;
        v->low[1] += (r - v->low[1]) * smooth;
        v->fade += v->fade_step;
        if (v->fade >= 1.0f) {
            v->fade = 1.0f;
            if (v->fade_step > 0.0f)
                v->fade_step = 0.0f;
        } else if (v->fade <= 0.0f && v->fade_step < 0.0f) {
            v->active = 0;
            return;
        }
        l = v->low[0] * v->left * v->fade;
        r = v->low[1] * v->right * v->fade;
        out[i][0] += l;
        out[i][1] += r;
        if (send)
            send[i] += 0.5f * (l + r);
        v->left += step_left;
        v->right += step_right;
        v->at += step;
        if (v->loop_end) {
            while (v->at >= v->loop_end)
                v->at -= v->loop_end - v->loop_start;
        } else if (v->at >= v->clip.frames) {
            v->active = 0;
            return;
        }
    }
}

void AudioMixer_Render(float (*mix)[2], int frames)
{
    float hits[BLOCK][2], send[BLOCK], hit_send[BLOCK];
    int done, n, i;

    LOCK();
    for (done = 0; done < frames; done += n) {
        float peak = 0.0f, before = s_hit_envelope, gain, next;

        n = frames - done < BLOCK ? frames - done : BLOCK;
        memset(hits, 0, sizeof hits);
        memset(send, 0, sizeof send);
        memset(hit_send, 0, sizeof hit_send);
        for (i = 0; i < VOICES; i++) {
            Voice *v = &s_voices[i];
            int hit = v->kind == AUDIO_HIT;
            if (v->active && !v->paused)
                render_voice(v, hit ? hits : mix + done,
                             v->target.spatial ? (hit ? hit_send : send) : NULL, n);
        }
        /* the impact bus: catch a peak at once, let go over 150 ms */
        for (i = 0; i < n; i++) {
            float a = (float)fabs(hits[i][0]), b = (float)fabs(hits[i][1]);
            if (a > peak) peak = a;
            if (b > peak) peak = b;
        }
        s_hit_envelope = peak > before ? peak : glide(before, peak, 0.150f);
        gain = before <= HIT_THRESHOLD ? 1.0f :
               (float)pow(before / HIT_THRESHOLD, 1.0 / HIT_RATIO - 1.0);
        next = s_hit_envelope <= HIT_THRESHOLD ? 1.0f :
               (float)pow(s_hit_envelope / HIT_THRESHOLD, 1.0 / HIT_RATIO - 1.0);
        for (i = 0; i < n; i++) {
            /* turn down within the first quarter of the block, up gently */
            float k = next < gain ? (i < n / 4 ? (float)i * 4 / n : 1.0f)
                                  : (float)i / n;
            float g = gain + (next - gain) * k;
            mix[done + i][0] += hits[i][0] * g;
            mix[done + i][1] += hits[i][1] * g;
            send[i] += hit_send[i] * g;       /* the echo of a hit as eased */
        }
        if (s_reverb > 0.0f)
            reverb_run(send, mix + done, n);
        for (i = 0; i < AUDIO_STREAMS; i++)
            if (s_streams[i].open && !s_streams[i].paused)
                render_stream(&s_streams[i], mix + done, n);
        s_clock += (uint64_t)n;
    }
    UNLOCK();
}

uint32_t AudioMixer_DecodeAdpcm(const uint8_t *data, uint32_t bytes,
                                uint32_t channels, int16_t *out)
{
    /* the standard IMA ADPCM step and index tables */
    static const int16_t steps[89] = {
        7, 8, 9, 10, 11, 12, 13, 14, 16, 17, 19, 21, 23, 25, 28, 31, 34, 37,
        41, 45, 50, 55, 60, 66, 73, 80, 88, 97, 107, 118, 130, 143, 157, 173,
        190, 209, 230, 253, 279, 307, 337, 371, 408, 449, 494, 544, 598, 658,
        724, 796, 876, 963, 1060, 1166, 1282, 1411, 1552, 1707, 1878, 2066,
        2272, 2499, 2749, 3024, 3327, 3660, 4026, 4428, 4871, 5358, 5894,
        6484, 7132, 7845, 8630, 9493, 10442, 11487, 12635, 13899, 15289,
        16818, 18500, 20350, 22385, 24623, 27086, 29794, 32767 };
    static const int8_t moves[8] = { -1, -1, -1, -1, 2, 4, 6, 8 };
    uint32_t block, blocks, c, group, i;

    if (channels != 1 && channels != 2)
        return 0;
    blocks = bytes / (36 * channels);
    for (block = 0; block < blocks; block++) {
        const uint8_t *in = data + (size_t)block * 36 * channels;
        for (c = 0; c < channels; c++) {
            const uint8_t *head = in + 4 * c;
            int value = (int16_t)(head[0] | head[1] << 8);
            int index = head[2] > 88 ? 88 : head[2];
            int16_t *to = out + ((size_t)block * 64) * channels + c;
            /* after the headers, 4 bytes (8 samples) a channel in turn */
            for (group = 0; group < 8; group++) {
                const uint8_t *g = in + 4 * channels +
                                   (group * channels + c) * 4;
                for (i = 0; i < 8; i++) {
                    int nibble = i & 1 ? g[i / 2] >> 4 : g[i / 2] & 15;
                    int step = steps[index], delta = step >> 3;
                    if (nibble & 4) delta += step;
                    if (nibble & 2) delta += step >> 1;
                    if (nibble & 1) delta += step >> 2;
                    value += nibble & 8 ? -delta : delta;
                    value = value > 32767 ? 32767 : value < -32768 ? -32768 : value;
                    index += moves[nibble & 7];
                    index = index < 0 ? 0 : index > 88 ? 88 : index;
                    *to = (int16_t)value;
                    to += channels;
                }
            }
        }
    }
    return blocks * 64;
}
