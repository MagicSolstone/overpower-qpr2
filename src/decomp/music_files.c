/* Songs from ordinary music files (docs/music-format.md, "Music packs").
 *
 * A pack names its songs in music.txt (tools/music_pack.py makes the game's
 * Setup\Music.xml from it) and the game then opens "Custom\<name>.wav". When
 * that file is not there but <name>.ogg, .mp3 or .flac is in the pack, this
 * module decodes it once into a canonical 16-bit PCM WAV in a cache folder and
 * the file overlay serves the cache file (the runtime asks through
 * xbox_set_file_resolver, patches/xboxrecomp-file-resolver.patch).
 *
 * A line "+ Artist | Title | name" is an extra song: not one of the eight
 * slots, but added to the race playlist by music_extra.c.
 *
 * Menu and level music are the disc's own files, which music.txt replaces with
 * lines such as "menu = name": the runtime asks for the disc path and gets the
 * pack's file, so neither Music.xml nor Sound.xml has to change.
 *
 * A song that cannot be decoded is never fatal: the game is given the
 * licensed song of the same slot instead (Licensed\Track<slot>.wav), and the
 * reason is logged. Decoding streams in small chunks, so the memory used is the
 * compressed file plus a few kilobytes, whatever the song's length.
 *
 * The decoders are single-file public-domain/MIT libraries kept in vendor/
 * (stb_vorbis, dr_mp3, dr_flac; THIRD-PARTY.md). Set QPR2_MUSIC_DEBUG=1 to log
 * each decode with its time. */
#include <ctype.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <sys/stat.h>
#ifdef _WIN32
#include <direct.h>
#define MKDIR(p) _mkdir(p)
#define SEP '\\'
#define strcasecmp _stricmp
#define strncasecmp _strnicmp
#ifndef S_ISDIR
#define S_ISDIR(m) (((m) & _S_IFMT) == _S_IFDIR)
#endif
#else
#include <strings.h>
#include <unistd.h>
#define MKDIR(p) mkdir((p), 0755)
#define SEP '/'
#endif

#define DR_MP3_IMPLEMENTATION
#define DR_MP3_NO_STDIO
#include "vendor/dr_mp3.h"
#define DR_FLAC_IMPLEMENTATION
#define DR_FLAC_NO_STDIO
#define DR_FLAC_NO_OGG
#include "vendor/dr_flac.h"
#define STB_VORBIS_NO_PUSHDATA_API
#include "vendor/stb_vorbis.c"

#define CACHE_VERSION 1u           /* change when the output format changes */
#define MAX_SOURCE (512u << 20)    /* bytes of compressed file we will read */
#define CHUNK 4096                 /* frames decoded at a time */
#define FOLDER "Custom"

static int s_debug = -1;
static const int s_rates[] = {8000, 11025, 16000, 22050, 24000, 32000, 44100, 48000};

static int debug(void)
{
    if (s_debug < 0)
        s_debug = getenv("QPR2_MUSIC_DEBUG") != NULL;
    return s_debug;
}

static double now(void)
{
    struct timespec t;
    timespec_get(&t, TIME_UTC);
    return t.tv_sec + t.tv_nsec * 1e-9;
}

/* ---- sources: the three decoders behind one reading function ---- */

typedef struct {
    int kind;                          /* 1 vorbis, 2 mp3, 3 flac */
    stb_vorbis *vorbis;
    drmp3 mp3;
    drflac *flac;
    int mp3_open;
    unsigned channels, rate;
} Source;

static void source_close(Source *s)
{
    if (s->vorbis) stb_vorbis_close(s->vorbis);
    if (s->mp3_open) drmp3_uninit(&s->mp3);
    if (s->flac) drflac_close(s->flac);
    memset(s, 0, sizeof *s);
}

/* data must stay valid while the source is open */
static int source_open(Source *s, int kind, const uint8_t *data, size_t size)
{
    int err = 0;
    memset(s, 0, sizeof *s);
    s->kind = kind;
    if (kind == 1) {
        s->vorbis = stb_vorbis_open_memory(data, (int)size, &err, NULL);
        if (!s->vorbis)
            return 0;
        s->channels = (unsigned)s->vorbis->channels;
        s->rate = s->vorbis->sample_rate;
    } else if (kind == 2) {
        if (!drmp3_init_memory(&s->mp3, data, size, NULL))
            return 0;
        s->mp3_open = 1;
        s->channels = s->mp3.channels;
        s->rate = s->mp3.sampleRate;
    } else {
        s->flac = drflac_open_memory(data, size, NULL);
        if (!s->flac)
            return 0;
        s->channels = s->flac->channels;
        s->rate = s->flac->sampleRate;
    }
    return 1;
}

/* up to CHUNK frames of interleaved 16-bit samples; 0 at the end */
static unsigned source_read(Source *s, int16_t *out)
{
    if (s->kind == 1)
        return (unsigned)stb_vorbis_get_samples_short_interleaved(
            s->vorbis, (int)s->channels, out, (int)(CHUNK * s->channels));
    if (s->kind == 2)
        return (unsigned)drmp3_read_pcm_frames_s16(&s->mp3, CHUNK, out);
    return (unsigned)drflac_read_pcm_frames_s16(s->flac, CHUNK, out);
}

/* ---- the output: a canonical PCM WAV, resampled when the rate is odd ---- */

typedef struct {
    FILE *f;
    unsigned channels, rate;           /* of the file written */
    uint64_t frames;                   /* written */
    int16_t prev[2], cur[2];           /* resampler: the two input frames around the position */
    double pos, step;                  /* position between prev and cur; input frames per output frame */
    int have_cur, resample;
    int peak;
} Out;

static void put32(uint8_t *p, uint32_t v) { p[0] = (uint8_t)v; p[1] = (uint8_t)(v >> 8); p[2] = (uint8_t)(v >> 16); p[3] = (uint8_t)(v >> 24); }
static void put16(uint8_t *p, unsigned v) { p[0] = (uint8_t)v; p[1] = (uint8_t)(v >> 8); }

static int header(Out *o, uint64_t frames)
{
    uint8_t h[44];
    uint32_t data = (uint32_t)(frames * o->channels * 2);
    memcpy(h, "RIFF", 4); put32(h + 4, 36 + data); memcpy(h + 8, "WAVEfmt ", 8);
    put32(h + 16, 16); put16(h + 20, 1); put16(h + 22, o->channels); put32(h + 24, o->rate);
    put32(h + 28, o->rate * o->channels * 2); put16(h + 32, o->channels * 2); put16(h + 34, 16);
    memcpy(h + 36, "data", 4); put32(h + 40, data);
    return fwrite(h, 1, 44, o->f) == 44;
}

static int emit(Out *o, const int16_t *frame)
{
    uint8_t b[4];
    unsigned c;
    for (c = 0; c < o->channels; c++) {
        int v = frame[c];
        put16(b + 2 * c, (unsigned)v & 0xFFFF);
        if (abs(v) > o->peak) o->peak = abs(v);
    }
    o->frames++;
    return fwrite(b, 1, 2 * o->channels, o->f) == 2 * o->channels;
}

/* one input frame (linear interpolation when the rate is being changed) */
static int feed(Out *o, const int16_t *frame)
{
    unsigned c;
    if (!o->resample)
        return emit(o, frame);
    if (!o->have_cur) {
        memcpy(o->cur, frame, sizeof o->cur);
        memcpy(o->prev, frame, sizeof o->prev);
        o->have_cur = 1;
        o->pos = 0;
        return 1;
    }
    memcpy(o->prev, o->cur, sizeof o->prev);
    for (c = 0; c < o->channels; c++)
        o->cur[c] = frame[c];
    o->pos -= 1.0;
    while (o->pos < 1.0) {
        int16_t mix[2];
        double t = o->pos < 0 ? 0 : o->pos;
        for (c = 0; c < o->channels; c++)
            mix[c] = (int16_t)(o->prev[c] + (o->cur[c] - o->prev[c]) * t);
        if (!emit(o, mix))
            return 0;
        o->pos += o->step;
    }
    return 1;
}

/* ---- the cache ---- */

static uint32_t fnv(uint32_t h, const void *data, size_t n)
{
    const uint8_t *p = data;
    while (n--) { h ^= *p++; h *= 16777619u; }
    return h;
}

/* Decode one source file into the cache; returns 1 and the cache path, or 0
 * with the reason in why. */
static int decode(const char *source, const char *name, const char *cache_dir,
                  char *cache_path, size_t size, char *why, size_t why_size)
{
    struct stat st, cached;
    FILE *in = NULL;
    uint8_t *data = NULL;
    const char *dot = strrchr(source, '.');
    int kind = !dot ? 0 : !strcasecmp(dot, ".ogg") ? 1 : !strcasecmp(dot, ".mp3") ? 2
               : !strcasecmp(dot, ".flac") ? 3 : 0;
    Source src;
    Out out;
    char tmp[1100];
    int16_t buf[CHUNK * 8];
    uint32_t key = 2166136261u;
    unsigned frames, i;
    int ok = 0, opened = 0;
    double t0 = now();
    long long mtime;

    memset(&out, 0, sizeof out);
    if (!kind || stat(source, &st) != 0 || st.st_size <= 0 || (uint64_t)st.st_size > MAX_SOURCE) {
        snprintf(why, why_size, "cannot read %s", source);
        return 0;
    }
    mtime = (long long)st.st_mtime;
    key = fnv(key, name, strlen(name));
    key = fnv(key, &st.st_size, sizeof st.st_size);
    key = fnv(key, &mtime, sizeof mtime);
    key = fnv(key, &(unsigned){CACHE_VERSION}, sizeof(unsigned));
    snprintf(cache_path, size, "%s%c%s-%08x.wav", cache_dir, SEP, name, key);
    /* not into st: where there is no such file, Windows clears what it is given */
    if (stat(cache_path, &cached) == 0 && cached.st_size > 44)
        return 1;                                   /* decoded before */

    in = fopen(source, "rb");
    data = in ? malloc((size_t)st.st_size) : NULL;
    if (!data || fread(data, 1, (size_t)st.st_size, in) != (size_t)st.st_size) {
        snprintf(why, why_size, "cannot read %s", source);
        goto done;
    }
    if (!source_open(&src, kind, data, (size_t)st.st_size)) {
        snprintf(why, why_size, "%s is not a valid %s file", source, kind == 1 ? "Ogg Vorbis" : kind == 2 ? "MP3" : "FLAC");
        goto done;
    }
    opened = 1;
    if (src.channels < 1 || src.channels > 2 || src.rate < 4000 || src.rate > 192000) {
        snprintf(why, why_size, "%u channel(s) at %u Hz is not supported (mono or stereo, 4 to 192 kHz)",
                 src.channels, src.rate);
        goto done;
    }
    out.channels = src.channels;
    out.rate = src.rate;
    for (i = 0; i < sizeof s_rates / sizeof s_rates[0]; i++)
        if ((int)src.rate == s_rates[i])
            break;
    if (i == sizeof s_rates / sizeof s_rates[0]) {  /* the mixer takes the standard rates */
        out.rate = 48000;
        out.resample = 1;
        out.step = (double)src.rate / 48000.0;
    }
    MKDIR(cache_dir);
    snprintf(tmp, sizeof tmp, "%s.tmp", cache_path);
    out.f = fopen(tmp, "wb");
    if (!out.f || !header(&out, 0)) {
        snprintf(why, why_size, "cannot write %s", tmp);
        goto done;
    }
    while ((frames = source_read(&src, buf)) > 0)
        for (i = 0; i < frames; i++)
            if (!feed(&out, buf + i * src.channels)) {
                snprintf(why, why_size, "cannot write %s (disk full?)", tmp);
                goto done;
            }
    if (out.frames < 4u * 0x4800u / (2 * out.channels)) {
        snprintf(why, why_size, "%s decoded to only %llu frames", source, (unsigned long long)out.frames);
        goto done;
    }
    if (fseek(out.f, 0, SEEK_SET) != 0 || !header(&out, out.frames) || fclose(out.f) != 0) {
        out.f = NULL;
        snprintf(why, why_size, "cannot finish %s", tmp);
        goto done;
    }
    out.f = NULL;
    remove(cache_path);
    if (rename(tmp, cache_path) != 0) {
        snprintf(why, why_size, "cannot move %s into place", tmp);
        goto done;
    }
    ok = 1;
    if (debug())
        fprintf(stderr, "[MUSIC] decoded %s: %u channel(s), %u Hz%s, %.1f s of sound, peak %d, "
                        "%.2f s to decode, %lld KB read\n", source, out.channels, src.rate,
                out.resample ? " (resampled to 48000)" : "", (double)out.frames / out.rate,
                out.peak, now() - t0, (long long)st.st_size / 1024);
done:
    if (out.f) { fclose(out.f); remove(tmp); }
    if (opened) source_close(&src);
    free(data);
    if (in) fclose(in);
    return ok;
}

/* ---- finding the song ---- */

/* "menu = name" and the like: a line with '=' and no '|'. It names music for a
 * place and is not one of the eight slots. */
static int is_place_line(const char *line)
{
    return !strchr(line, '|') && strchr(line, '=');
}

/* The disc files a place line can replace (tools/music_pack.py PLACES). */
static const struct { const char *place, *disc; } s_places[] = {
    {"menu",    "music/frontend/frontend.wav"},
    {"dunes",   "music/dunes/dunes1.wav"},
    {"forest",  "music/forest/forest1.wav"},
    {"glacier", "music/glacier/glacier1.wav"},
    {"indust",  "music/indust/indust1.wav"},
    {"swamp",   "music/swamp/swamp1.wav"},
    {"stadium", "music/stadium/stadium.wav"},
};

/* The place whose disc file relative is (either separator, any case), or NULL. */
static const char *place_of(const char *relative)
{
    char norm[64];
    size_t i, n = strlen(relative);

    if (n >= sizeof norm)
        return NULL;
    for (i = 0; i <= n; i++)
        norm[i] = relative[i] == '\\' ? '/' : (char)tolower((unsigned char)relative[i]);
    for (i = 0; i < sizeof s_places / sizeof s_places[0]; i++)
        if (!strcmp(norm, s_places[i].disc))
            return s_places[i].place;
    return NULL;
}

/* The value of music.txt's line for a place, as written (with any extension). */
static int place_name(const char *folder, const char *place, char *name, size_t size)
{
    char path[1024], line[512];
    FILE *f;
    int first = 1, found = 0;

    snprintf(path, sizeof path, "%s%cmusic.txt", folder, SEP);
    f = fopen(path, "r");
    if (!f)
        return 0;
    while (!found && fgets(line, sizeof line, f)) {
        char *p = line, *eq;
        size_t n;
        if (first && !strncmp(p, "\xEF\xBB\xBF", 3))
            p += 3;
        first = 0;
        while (*p == ' ' || *p == '\t')
            p++;
        if (*p == '#' || !is_place_line(p))
            continue;
        n = strcspn(p, " \t=");
        if (strlen(place) != n || strncasecmp(p, place, n))
            continue;
        eq = strchr(p, '=') + 1;
        while (*eq == ' ' || *eq == '\t')
            eq++;
        n = strcspn(eq, " \t\r\n");
        if (n && n < size) {
            memcpy(name, eq, n);
            name[n] = 0;
            found = 1;
        }
    }
    fclose(f);
    return found;
}

/* music.txt's "order" line: 'm' mixed, 'o' only the player's songs, else 'f', theirs first. */
int MusicFiles_Order(void)
{
    const char *folder = getenv("RECOMP_FILE_OVERLAY");
    char value[16];

    if (folder && *folder && place_name(folder, "order", value, sizeof value) && (*value == 'm' || *value == 'o'))
        return *value;
    return 'f';
}

/* Where decoded songs are kept. */
static void cache_folder(char *out, size_t size, const char *folder)
{
    const char *home = getenv("QPR2_HOME");
    if (home && *home)
        snprintf(out, size, "%s%cmusic-cache", home, SEP);
    else
        snprintf(out, size, "%s%c..%cmusic-cache", folder, SEP, SEP);
}

/* Menu or level music. 1 and a path in out when the pack replaces it; 0 leaves
 * the disc's own file, also when the pack's song cannot be used. */
static int resolve_place(const char *folder, const char *place, char *out, size_t size)
{
    static const char *const kinds[] = {".wav", ".ogg", ".mp3", ".flac"};
    char name[64], source[1100], cache_dir[1100], why[1200], decoded[1100];
    const char *want = NULL;
    size_t n;
    int i, k;

    if (!place_name(folder, place, name, sizeof name))
        return 0;
    n = strlen(name);
    for (i = 0; i < 4; i++) {                          /* the name may carry the extension */
        size_t e = strlen(kinds[i]);
        if (n > e && !strcasecmp(name + n - e, kinds[i])) {
            want = kinds[i];
            name[n - e] = 0;
            break;
        }
    }
    if (strpbrk(name, "/\\:") || strstr(name, ".."))
        return 0;
    for (i = 0; i < 4; i++) {
        if (want && want != kinds[i])
            continue;
        for (k = 0; k < 2; k++) {                      /* ".ogg", then ".OGG" */
            struct stat st;
            char ext[8], *p;
            snprintf(ext, sizeof ext, "%s", kinds[i]);
            for (p = ext; k && *p; p++)
                *p = (char)toupper((unsigned char)*p);
            snprintf(source, sizeof source, "%s%c%s%c%s%s", folder, SEP, FOLDER, SEP, name, ext);
            if (stat(source, &st) != 0 || S_ISDIR(st.st_mode))
                continue;
            why[0] = 0;
            if (i == 0) {                              /* a WAV is served as it is */
                if (strlen(source) >= size)
                    return 0;
                memcpy(out, source, strlen(source) + 1);
            } else {
                cache_folder(cache_dir, sizeof cache_dir, folder);
                if (!decode(source, name, cache_dir, decoded, sizeof decoded, why, sizeof why) ||
                    strlen(decoded) >= size) {
                    fprintf(stderr, "[MUSIC] %s music '%s' not used: %s; the game's own plays\n",
                            place, name, why[0] ? why : "no room for the path");
                    return 0;
                }
                memcpy(out, decoded, strlen(decoded) + 1);
            }
            if (debug())
                fprintf(stderr, "[MUSIC] %s music comes from %s\n", place, out);
            return 1;
        }
    }
    fprintf(stderr, "[MUSIC] %s music '%s' not used: no such file in %s; the game's own plays\n",
            place, name, FOLDER);
    return 0;
}

static const char *const s_kinds[] = {".wav", ".ogg", ".mp3", ".flac"};

/* The song name of a playlist line "... | name[.ext]", its extension removed.
 * 0 when there is none or it is not 1 to 22 letters, digits, _ or - (what fits
 * the game's 30-byte "Custom\\<name>"). ext gets the extension's place in
 * s_kinds, -1 without one. */
static int line_name(const char *line, char *name, size_t size, int *ext)
{
    const char *p = strrchr(line, '|');
    size_t n, i;

    if (!p)
        return 0;
    p++;
    while (*p == ' ' || *p == '\t')
        p++;
    n = strcspn(p, " \t\r\n");
    *ext = -1;
    for (i = 0; i < 4; i++) {
        size_t e = strlen(s_kinds[i]);
        if (n > e && !strncasecmp(p + n - e, s_kinds[i], e)) {
            n -= e;
            *ext = (int)i;
            break;
        }
    }
    if (!n || n > 22 || n >= size)
        return 0;
    for (i = 0; i < n; i++)
        if (!isalnum((unsigned char)p[i]) && p[i] != '_' && p[i] != '-')
            return 0;
    memcpy(name, p, n);
    name[n] = 0;
    return 1;
}

/* Call each(line, slot, context) for the playlist lines of music.txt until it
 * returns non-zero: slot is 1, 2, ... for the lines of the eight slots and 0
 * for a "+" line (an extra song). Same reading as tools/music_pack.py: blank,
 * # and place lines skipped, "-" keeps a slot. */
static void playlist_lines(const char *folder, int (*each)(const char *, int, void *), void *context)
{
    char path[1024], line[512];
    FILE *f;
    int slot = 0, first = 1, stop = 0;

    snprintf(path, sizeof path, "%s%cmusic.txt", folder, SEP);
    f = fopen(path, "r");
    if (!f)
        return;
    while (!stop && fgets(line, sizeof line, f)) {
        char *p = line;
        if (first && !strncmp(p, "\xEF\xBB\xBF", 3))
            p += 3;                                 /* a byte order mark */
        first = 0;
        while (*p == ' ' || *p == '\t')
            p++;
        if (*p == '#' || *p == '\r' || *p == '\n' || !*p || is_place_line(p))
            continue;
        stop = each(p, *p == '+' ? 0 : ++slot, context);
    }
    fclose(f);
}

typedef struct {
    const char *name;
    int slot, extras, found_slot, found_extra;
} Wanted;

static int match_line(const char *line, int slot, void *context)
{
    Wanted *w = context;
    char name[64];
    int ext;

    if (!slot)
        w->extras++;
    if (!line_name(line, name, sizeof name, &ext) || strcasecmp(name, w->name))
        return 0;
    if (slot && slot <= 8)
        w->found_slot = slot;
    else if (!slot)
        w->found_extra = w->extras;
    return w->found_slot || w->found_extra;
}

/* A file the game's reader takes: 'fmt ' then 'data', 16-bit PCM, mono or
 * stereo, at least four stream packets. */
static int plain_wav(const char *path)
{
    uint8_t h[44];
    FILE *f = fopen(path, "rb");
    int ok;

    if (!f)
        return 0;
    ok = fread(h, 1, 44, f) == 44 && !memcmp(h, "RIFF", 4) && !memcmp(h + 8, "WAVEfmt ", 8) &&
         !memcmp(h + 36, "data", 4) && h[20] == 1 && h[21] == 0 && (h[22] == 1 || h[22] == 2) &&
         h[34] == 16 && fseek(f, 0, SEEK_END) == 0 && ftell(f) >= 44 + 4 * 0x4800;
    fclose(f);
    return ok;
}

typedef struct {
    const char *folder;
    void (*each)(const char *name, void *context);
    void *context;
} Extras;

static int extra_line(const char *line, int slot, void *context)
{
    static const char *const kinds[] = {".wav", ".ogg", ".mp3", ".flac", ".WAV", ".OGG", ".MP3", ".FLAC"};
    Extras *x = context;
    char name[64], path[1100];
    int ext, k;

    if (slot)
        return 0;
    if (!line_name(line, name, sizeof name, &ext)) {
        fprintf(stderr, "[MUSIC] extra song line not used (want + Artist | Title | name): %s", line);
        return 0;
    }
    for (k = 0; k < 8; k++) {
        struct stat st;
        if (ext >= 0 && (k & 3) != ext)
            continue;
        snprintf(path, sizeof path, "%s%c%s%c%s%s", x->folder, SEP, FOLDER, SEP, name, kinds[k]);
        if (stat(path, &st) != 0 || S_ISDIR(st.st_mode))
            continue;
        if ((k & 3) == 0 && !plain_wav(path))       /* a WAV is served as it is */
            fprintf(stderr, "[MUSIC] extra song '%s' not used: not a plain 16-bit PCM WAV\n", name);
        else
            x->each(name, x->context);
        return 0;
    }
    fprintf(stderr, "[MUSIC] extra song '%s' not used: no such file in %s\n", name, FOLDER);
    return 0;
}

/* The pack's extra songs that have a file to play, in the order of music.txt. */
void MusicFiles_Extras(void (*each)(const char *name, void *context), void *context)
{
    Extras x;

    x.folder = getenv("RECOMP_FILE_OVERLAY");
    x.each = each;
    x.context = context;
    if (x.folder && *x.folder)
        playlist_lines(x.folder, extra_line, &x);
}

/* Bits of the playlist slots whose song is one of the pack's files: the game's
 * Music.xml names "Custom\<name>" for Track<n> and that file is there. The
 * game reads Music.xml once at the start, so this is worked out once. */
unsigned MusicFiles_ReplacedSlots(void)
{
    static const char *const kinds[] = {".wav", ".ogg", ".mp3", ".flac", ".WAV", ".OGG", ".MP3", ".FLAC"};
    static int done;
    static unsigned mask;
    const char *folder = getenv("RECOMP_FILE_OVERLAY");
    char path[1100], *xml = NULL;
    FILE *f;
    long size;
    int slot, k;

    if (done)
        return mask;
    done = 1;
    if (!folder || !*folder)
        return 0;
    snprintf(path, sizeof path, "%s%cSetup%cMusic.xml", folder, SEP, SEP);
    f = fopen(path, "rb");
    if (!f)
        return 0;
    if (fseek(f, 0, SEEK_END) == 0 && (size = ftell(f)) > 0 && size < (1 << 20) &&
        fseek(f, 0, SEEK_SET) == 0 && (xml = malloc((size_t)size + 1)) != NULL)
        xml[fread(xml, 1, (size_t)size, f)] = 0;
    fclose(f);
    if (!xml)
        return 0;
    for (slot = 1; slot <= 8; slot++) {
        char tag[16], name[64];
        const char *p, *end, *file;
        size_t n;
        snprintf(tag, sizeof tag, "<Track%d ", slot);
        p = strstr(xml, tag);
        if (!p || !(end = strchr(p, '>')))
            continue;
        file = strstr(p, "FileName=\"" FOLDER "\\");
        if (!file || file > end)
            continue;
        file += strlen("FileName=\"" FOLDER "\\");
        n = strcspn(file, "\"");
        if (!n || n >= sizeof name)
            continue;
        snprintf(name, sizeof name, "%.*s", (int)n, file);
        if (strpbrk(name, "/\\:") || strstr(name, ".."))
            continue;
        for (k = 0; k < 8; k++) {
            struct stat st;
            snprintf(path, sizeof path, "%s%c%s%c%s%s", folder, SEP, FOLDER, SEP, name, kinds[k]);
            if (stat(path, &st) == 0 && !S_ISDIR(st.st_mode)) {
                mask |= 1u << (slot - 1);
                break;
            }
        }
    }
    free(xml);
    return mask;
}

/* The runtime's question: relative is the disc path of a .wav that no folder
 * has. See xbox_set_file_resolver for the answers. */
int MusicFiles_Resolve(const char *relative, char *out, size_t size)
{
    static const char *const kinds[] = {".ogg", ".mp3", ".flac"};
    const char *folder = getenv("RECOMP_FILE_OVERLAY"), *place;
    char name[64], source[1100], cache_dir[1100], why[1200], decoded[1100];
    size_t flen = strlen(FOLDER), n = strlen(relative);
    int i, found = 0, stand_in;
    Wanted w = {0};

    if (!folder || !*folder)
        return 0;
    place = place_of(relative);
    if (place)
        return resolve_place(folder, place, out, size);
    if (n < flen + 6 || strncasecmp(relative, FOLDER, flen) ||
        (relative[flen] != '/' && relative[flen] != '\\') || n - flen - 1 - 4 >= sizeof name)
        return 0;
    snprintf(name, sizeof name, "%.*s", (int)(n - flen - 1 - 4), relative + flen + 1);
    if (strpbrk(name, "/\\:") || strstr(name, ".."))
        return 0;
    w.name = name;
    playlist_lines(folder, match_line, &w);
    if (!w.found_slot && !w.found_extra)
        return 0;                                   /* not a name of this pack */
    for (i = 0; i < 3 && !found; i++) {
        unsigned k;
        for (k = 0; k < 2 && !found; k++) {            /* ".ogg", then ".OGG" */
            struct stat st;
            char ext[8], *p;
            snprintf(ext, sizeof ext, "%s", kinds[i]);
            for (p = ext; k && *p; p++)
                *p = (char)toupper((unsigned char)*p);
            snprintf(source, sizeof source, "%s%c%s%c%s%s", folder, SEP, FOLDER, SEP, name, ext);
            found = stat(source, &st) == 0 && !S_ISDIR(st.st_mode);
        }
    }
    if (!found)
        return 0;                                   /* a .wav or nothing: the overlay's business */
    cache_folder(cache_dir, sizeof cache_dir, folder);
    why[0] = 0;
    if (decode(source, name, cache_dir, decoded, sizeof decoded, why, sizeof why) &&
        strlen(decoded) < size) {
        memcpy(out, decoded, strlen(decoded) + 1);
        return 1;
    }
    /* an extra song has no licensed song of its own: one of the first four,
     * which no profile locks */
    stand_in = w.found_slot ? w.found_slot : 1 + (w.found_extra - 1) % 4;
    fprintf(stderr, "[MUSIC] %s song '%s' not used: %s; the licensed song %d plays instead\n",
            w.found_slot ? "slot" : "extra", name, why[0] ? why : "no room for the path", stand_in);
    snprintf(out, size, "Licensed%cTrack%d.wav", SEP, stand_in);
    return 2;
}

void xbox_set_file_resolver(int (*resolver)(const char *relative, char *out, size_t size));

void MusicFiles_Init(void)
{
    xbox_set_file_resolver(MusicFiles_Resolve);
}
