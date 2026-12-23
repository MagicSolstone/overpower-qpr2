/* The in-game options screen. A PC addition, not game code.
 *
 * Open it with F1 or by pressing both sticks in (L3 + R3) on a pad. Up and down
 * pick a line, left and right change it, Black / White (PgUp / PgDn on the
 * keyboard) turn the page, B / Esc / F1 close it. While it is open the pad is
 * ours: the game sees no buttons.
 *
 * The same settings as the launcher, under the launcher's own names. A setting
 * marked live changes the game at once; the others are kept for the next
 * launch (marked with a star). When the launcher started the game it says where
 * its settings file is (QPR2_SETTINGS_FILE); closing the screen writes what was
 * changed into that file, so the launcher shows the same values afterwards.
 *
 * It draws into a small picture that the renderer lays over the game's frame
 * (the same path as the F2 frame graph), with a built-in 5x7 font. Matching the
 * game's own font and button pictures needs its menu code (ROADMAP.md,
 * milestone 4); the same rows already appear in the game's own options page
 * (menu_gfx.c) through Options_RowText and Options_RowCycle. */
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#ifdef _WIN32
#include <windows.h>
#else
#include <SDL.h>
#endif
#include "options_menu.h"
#include "smooth.h"
#include "capture.h"
#include "../decomp/audio_mixer.h"
#include "../decomp/audio_game.h"
#ifdef QPR2_HAS_VULKAN
#include "vulkan/vk_renderer.h"
#endif

int Rates_Output(void);
void Rates_SetOutput(int rate);

#define W 320
#define H 200
#define PAD_DIGITAL 2
#define PAD_B 5
#define PAD_BLACK 8
#define PAD_WHITE 9

enum { CHOICE, PERCENT, SWITCH };

typedef struct {
    const char *key;            /* the launcher's own name for it (launcher.json) */
    const char *label;
    const char *hint;
    int kind, page;
    const char *env;            /* where the launcher puts the value, to know the starting one */
    int live;                   /* changes the game at once */
    int count;
    struct { const char *name, *value; } option[6];
    int fallback;               /* the choice (or percent) when nothing says */
    int value;                  /* now: index of the choice, percent, or 0 / 1 */
    int changed;
} Setting;

#define OFF_ON { { "Off", "0" }, { "On", "1" } }
#define LEVELS3(a, b) { { "Off", "0" }, { a, "1" }, { b, "2" } }

static Setting s_set[] = {
    /* sound */
    { "volume", "Volume", "How loud the whole game is.", PERCENT, 0, "RECOMP_AUDIO_VOLUME", 1, 0, {{0}}, 100 },
    { "music_volume", "Music", "How loud the music is.", PERCENT, 0, "QPR2_MUSIC_VOLUME", 1, 0, {{0}}, 100 },
    { "engine_volume", "Engines", "Engines and tyres. Only with the new sound effects.", PERCENT, 0, "QPR2_ENGINE_VOLUME", 1, 0, {{0}}, 100 },
    { "effects_volume", "Crashes", "Hits and crashes. Only with the new sound effects.", PERCENT, 0, "QPR2_EFFECTS_VOLUME", 1, 0, {{0}}, 100 },
    { "reverb", "Reverb", "Echo around sounds in the world. Only with the new sound effects.", PERCENT, 0, "QPR2_REVERB", 1, 0, {{0}}, 40 },
    /* picture: drawn over the finished picture, races only */
    { "atmos", "Atmosphere", "Haze and light drawn over the picture. Rich adds light shafts.", CHOICE, 1, "QPR2_ATMOSPHERE", 1, 3,
      LEVELS3("Subtle", "Rich"), 0 },
    { "bloom", "Glow", "Bright spots spread a soft glow. Strong can blow out sunny tracks.", CHOICE, 1, "QPR2_BLOOM", 1, 3,
      LEVELS3("Soft", "Strong"), 0 },
    { "grade", "Colour", "More contrast and colour, darker corners.", CHOICE, 1, "QPR2_GRADE", 1, 3,
      LEVELS3("Subtle", "Strong"), 0 },
    { "fxaa", "Smoothing", "Softens jagged edges. Pair it with Sharpen.", CHOICE, 1, "QPR2_FXAA", 1, 2, OFF_ON, 0 },
    { "sharpen", "Sharpen", "Brings back fine detail that smoothing softens.", CHOICE, 1, "QPR2_SHARPEN", 1, 3,
      LEVELS3("Subtle", "Strong"), 0 },
    { "skylook", "Sky", "Richer clouds and deeper blue. Strong can look grainy.", CHOICE, 1, "QPR2_SKY", 1, 3,
      LEVELS3("Subtle", "Strong"), 0 },
    /* speed */
    { "rate", "Frame rate", "Screen shows as many as your screen can, also when that varies.", CHOICE, 2, NULL, 1, 5,
      { { "60", "60" }, { "120", "120" }, { "144", "144" }, { "240", "240" }, { "Screen", "screen" } }, 0 },
    { "objects", "Smooth riders", "Only above 60. Blends riders and quads between frames.", CHOICE, 2, "QPR2_SMOOTH_OBJECTS", 1, 2,
      { { "Off", "0" }, { "On", "1" } }, 1 },
    { "vsync", "V-Sync", "Waits for the screen, which stops tearing.", SWITCH, 2, "RECOMP_PRESENT_VSYNC", 0, 2, OFF_ON, 1 },
    /* the game, next launch */
    { "view", "View distance", "How far the track is drawn. Bigger costs speed.", CHOICE, 3, "QPR2_VIEW_DISTANCE", 0, 5,
      { { "Original", "1" }, { "2x", "2" }, { "3x", "3" }, { "4x", "4" }, { "6x", "6" } }, 0 },
    { "qshadow", "Map shadows", "Shadows of quads and riders on custom maps.", SWITCH, 3, "QPR2_QUAD_SHADOWS", 0, 2, OFF_ON, 1 },
    { "aspect", "Screen shape", "16:9 turns on the game's own widescreen mode.", CHOICE, 3, "RECOMP_VIDEO_ASPECT", 0, 2,
      { { "4:3", "4:3" }, { "16:9", "16:9" } }, 0 },
    { "aniso", "Sharpness", "Keeps ground and walls sharp at a slant.", CHOICE, 3, "QPR2_ANISO", 0, 5,
      { { "Off", "0" }, { "2x", "2" }, { "4x", "4" }, { "8x", "8" }, { "16x", "16" } }, 3 },
    { "filter", "Scaling", "How the picture is stretched: smoothed, or hard pixel edges.", CHOICE, 3, "RECOMP_PRESENT_FILTER", 0, 2,
      { { "Smooth", "linear" }, { "Sharp", "point" } }, 0 },
    { "buttons", "Buttons", "Which console's button pictures the menus show.", CHOICE, 3, "QPR2_BUTTONS", 0, 3,
      { { "Xbox", "xbox" }, { "PlayStn", "playstation" }, { "Nintendo", "nintendo" } }, 0 },
    /* controls, next launch */
    { "keyboard", "Keyboard", "Lets the keyboard play as well as a controller.", SWITCH, 4, "RECOMP_KEYBOARD", 0, 2, OFF_ON, 1 },
    { "rumble", "Vibration", "Passes the game's rumble to your controller.", SWITCH, 4, "RECOMP_RUMBLE", 0, 2, OFF_ON, 1 },
    { "deadzone", "Deadzone", "Ignores small stick movements. Raise it if the quad steers by itself.", CHOICE, 4, "QPR2_PAD_DZ_L", 0, 5,
      { { "Off", "0" }, { "5%", "5" }, { "10%", "10" }, { "15%", "15" }, { "20%", "20" } }, 0 },
    { "curve", "Steering", "Smooth is gentler near the middle of the stick.", CHOICE, 4, "QPR2_PAD_CURVE_L", 0, 4,
      { { "Sharp", "0.75" }, { "Linear", "1" }, { "Smooth", "1.5" }, { "Softer", "2" } }, 1 },
    { "trigger", "Trigger", "How far a trigger is pulled before it counts.", CHOICE, 4, "QPR2_PAD_TRIGGER", 0, 4,
      { { "Off", "0" }, { "5%", "5" }, { "10%", "10" }, { "20%", "20" } }, 0 },
    { "swap", "Swap sticks", "The left stick does what the right one did.", SWITCH, 4, "QPR2_PAD_SWAP_STICKS", 0, 2, OFF_ON, 0 },
    { "invert", "Invert stick", "Flips up and down on the right stick.", SWITCH, 4, "QPR2_PAD_INVERT_RY", 0, 2, OFF_ON, 0 },
};
#define COUNT ((int)(sizeof s_set / sizeof s_set[0]))
#define PAGES 5
static const char *const PAGE_NAME[PAGES] = { "SOUND", "PICTURE", "SPEED", "GAME", "CONTROLS" };

static volatile int s_open;
static int s_page, s_line, s_ready, s_dirty, s_host_volume = 100, s_motion;


/* 5x7 letters, one row a byte, the left pixel in bit 4. */
static const uint8_t DIGITS[10][7] = {
    {0x0E,0x11,0x13,0x15,0x19,0x11,0x0E}, {0x04,0x0C,0x04,0x04,0x04,0x04,0x0E},
    {0x0E,0x11,0x01,0x02,0x04,0x08,0x1F}, {0x1F,0x02,0x04,0x02,0x01,0x11,0x0E},
    {0x02,0x06,0x0A,0x12,0x1F,0x02,0x02}, {0x1F,0x10,0x1E,0x01,0x01,0x11,0x0E},
    {0x06,0x08,0x10,0x1E,0x11,0x11,0x0E}, {0x1F,0x01,0x02,0x04,0x08,0x08,0x08},
    {0x0E,0x11,0x11,0x0E,0x11,0x11,0x0E}, {0x0E,0x11,0x11,0x0F,0x01,0x02,0x0C},
};
static const uint8_t LETTERS[26][7] = {
    {0x0E,0x11,0x11,0x1F,0x11,0x11,0x11}, {0x1E,0x11,0x11,0x1E,0x11,0x11,0x1E},
    {0x0E,0x11,0x10,0x10,0x10,0x11,0x0E}, {0x1E,0x11,0x11,0x11,0x11,0x11,0x1E},
    {0x1F,0x10,0x10,0x1E,0x10,0x10,0x1F}, {0x1F,0x10,0x10,0x1E,0x10,0x10,0x10},
    {0x0E,0x11,0x10,0x17,0x11,0x11,0x0F}, {0x11,0x11,0x11,0x1F,0x11,0x11,0x11},
    {0x0E,0x04,0x04,0x04,0x04,0x04,0x0E}, {0x07,0x02,0x02,0x02,0x02,0x12,0x0C},
    {0x11,0x12,0x14,0x18,0x14,0x12,0x11}, {0x10,0x10,0x10,0x10,0x10,0x10,0x1F},
    {0x11,0x1B,0x15,0x15,0x11,0x11,0x11}, {0x11,0x11,0x19,0x15,0x13,0x11,0x11},
    {0x0E,0x11,0x11,0x11,0x11,0x11,0x0E}, {0x1E,0x11,0x11,0x1E,0x10,0x10,0x10},
    {0x0E,0x11,0x11,0x11,0x15,0x12,0x0D}, {0x1E,0x11,0x11,0x1E,0x14,0x12,0x11},
    {0x0F,0x10,0x10,0x0E,0x01,0x01,0x1E}, {0x1F,0x04,0x04,0x04,0x04,0x04,0x04},
    {0x11,0x11,0x11,0x11,0x11,0x11,0x0E}, {0x11,0x11,0x11,0x11,0x11,0x0A,0x04},
    {0x11,0x11,0x11,0x15,0x15,0x15,0x0A}, {0x11,0x11,0x0A,0x04,0x0A,0x11,0x11},
    {0x11,0x11,0x0A,0x04,0x04,0x04,0x04}, {0x1F,0x01,0x02,0x04,0x08,0x10,0x1F},
};

static const uint8_t *glyph(char c)
{
    static const uint8_t PERCENT[7] = {0x18,0x19,0x02,0x04,0x08,0x13,0x03};
    static const uint8_t DASH[7] = {0,0,0,0x1F,0,0,0};
    static const uint8_t COLON[7] = {0,0x04,0,0,0,0x04,0};
    static const uint8_t LESS[7] = {0x02,0x04,0x08,0x10,0x08,0x04,0x02};
    static const uint8_t MORE[7] = {0x08,0x04,0x02,0x01,0x02,0x04,0x08};
    static const uint8_t SLASH[7] = {0x01,0x02,0x02,0x04,0x08,0x08,0x10};
    static const uint8_t PERIOD[7] = {0,0,0,0,0,0x0C,0x0C};
    static const uint8_t COMMA[7] = {0,0,0,0,0x0C,0x04,0x08};
    static const uint8_t LPAREN[7] = {0x02,0x04,0x08,0x08,0x08,0x04,0x02};
    static const uint8_t RPAREN[7] = {0x08,0x04,0x02,0x02,0x02,0x04,0x08};
    static const uint8_t APOS[7] = {0x04,0x04,0x08,0,0,0,0};
    static const uint8_t EXCL[7] = {0x04,0x04,0x04,0x04,0x04,0,0x04};
    static const uint8_t QUEST[7] = {0x0E,0x11,0x01,0x02,0x04,0,0x04};
    static const uint8_t UNDER[7] = {0,0,0,0,0,0,0x1F};
    static const uint8_t PLUS[7] = {0,0x04,0x04,0x1F,0x04,0x04,0};
    if (c >= '0' && c <= '9') return DIGITS[c - '0'];
    if (c >= 'a' && c <= 'z') c = (char)(c - 32);
    if (c >= 'A' && c <= 'Z') return LETTERS[c - 'A'];
    switch (c) {
    case '%': return PERCENT;
    case '-': return DASH;
    case ':': return COLON;
    case '<': return LESS;
    case '>': return MORE;
    case '/': return SLASH;
    case '.': return PERIOD;
    case ',': return COMMA;
    case '(': return LPAREN;
    case ')': return RPAREN;
    case '\'': return APOS;
    case '!': return EXCL;
    case '?': return QUEST;
    case '_': return UNDER;
    case '+': return PLUS;
    }
    return NULL;
}


static Setting *find(const char *key)
{
    int i;
    for (i = 0; i < COUNT; i++)
        if (!strcmp(s_set[i].key, key))
            return &s_set[i];
    return NULL;
}

static int on_page(int page, int n)       /* the n-th setting of a page, or -1 */
{
    int i;
    for (i = 0; i < COUNT; i++)
        if (s_set[i].page == page && n-- == 0)
            return i;
    return -1;
}

static int page_size(int page)
{
    int n = 0;
    while (on_page(page, n) >= 0)
        n++;
    return n;
}

static int clamp(int v, int low, int high)
{
    return v < low ? low : v > high ? high : v;
}

/* What the game is using now, as the launcher set it. */
static void start(void)
{
    int i;
    if (s_ready)
        return;
    s_ready = 1;
    {
        const char *t = getenv("RECOMP_AUDIO_VOLUME");
        s_host_volume = t && *t ? clamp(atoi(t), 1, 100) : 100;
    }
    s_motion = Rates_Output();
    for (i = 0; i < COUNT; i++) {
        Setting *s = &s_set[i];
        const char *t = s->env ? getenv(s->env) : NULL;
        int k;
        s->value = s->fallback;
        if (!strcmp(s->key, "rate")) {
            s->value = s_motion >= 360 ? 4 : s_motion >= 240 ? 3 : s_motion >= 144 ? 2 : s_motion >= 120 ? 1 : 0;
        } else if (t && *t && s->kind == PERCENT) {
            s->value = clamp(atoi(t), 0, 100);
        } else if (t && *t) {
            for (k = 0; k < s->count; k++)
                if (!strcmp(t, s->option[k].value))
                    s->value = k;
        }
        if (s->kind == PERCENT && !strcmp(s->key, "volume"))
            s->value = s_host_volume;
    }
}

static float unit(const char *key)
{
    return (float)find(key)->value / 100.0f;
}

static void apply(Setting *s)
{
    const char *k = s->key;
    if (!strcmp(k, "volume") || !strcmp(k, "engine_volume") || !strcmp(k, "effects_volume")) {
        /* the host already applies the launcher's Volume (RECOMP_AUDIO_VOLUME); the mixer's master is the change from it */
        AudioMixer_SetLevels(unit("volume") * 100.0f / (float)s_host_volume, unit("engine_volume"),
                             unit("effects_volume"));
    } else if (!strcmp(k, "reverb")) {
        AudioMixer_SetReverb(unit("reverb"));
    } else if (!strcmp(k, "music_volume")) {
        AudioGame_SetMusicLevel(unit("music_volume"));
    } else if (!strcmp(k, "objects")) {
        Smooth_SetObjects(s->value);
    } else if (!strcmp(k, "rate")) {
        static const int RATE[5] = { 60, 120, 144, 240, 360 };
        if (s_motion)                       /* smoothing is running: it can change its rate now */
            Rates_SetOutput(RATE[s->value]);
#ifdef QPR2_HAS_VULKAN
    } else if (!strcmp(k, "atmos") || !strcmp(k, "bloom") || !strcmp(k, "grade") || !strcmp(k, "fxaa") ||
               !strcmp(k, "sharpen") || !strcmp(k, "skylook")) {
        VkRenderer_SetLook(!strcmp(k, "atmos") ? "atmosphere" : !strcmp(k, "skylook") ? "sky" : k, s->value);
#endif
    }
}

/* 1 when the change shows at once, 0 when it waits for the next launch. */
static int is_live(const Setting *s)
{
    if (!s->live)
        return 0;
    if (!strcmp(s->key, "rate"))
        return s_motion != 0;
#ifndef QPR2_HAS_VULKAN
    if (s->page == 1)
        return 0;
#endif
    return 1;
}

static void change(Setting *s, int direction, int wrap)
{
    int top = s->kind == PERCENT ? 100 : s->count - 1, step = s->kind == PERCENT ? 10 : 1, v = s->value + direction * step;
    if (wrap && v > top)
        v = 0;
    else if (wrap && v < 0)
        v = top;
    v = clamp(v, 0, top);
    if (v == s->value)
        return;
    s->value = v;
    s->changed = s_dirty = 1;
    apply(s);
}

static void value_text(const Setting *s, char *out, size_t size)
{
    if (s->kind == PERCENT)
        snprintf(out, size, "%d%%", s->value);
    else
        snprintf(out, size, "%s", s->option[s->value].name);
}

/* ---- keeping the changes ------------------------------------------------ */

/* Puts `value` after "key": in a flat JSON text; returns a new text, or NULL when the key is not there. */
static char *json_set(const char *text, const char *key, const char *value)
{
    char name[64];
    const char *at, *end;
    char *out;
    size_t before, n = strlen(text);
    snprintf(name, sizeof name, "\"%s\"", key);
    at = strstr(text, name);
    if (!at)
        return NULL;
    at += strlen(name);
    while (*at == ' ' || *at == '\t')
        at++;
    if (*at != ':')
        return NULL;
    at++;
    while (*at == ' ' || *at == '\t')
        at++;
    if (*at == '"') {
        end = strchr(at + 1, '"');
        if (!end)
            return NULL;
        end++;
    } else {
        end = at;
        while (*end && *end != ',' && *end != '\n' && *end != '\r' && *end != '}')
            end++;
        while (end > at && (end[-1] == ' ' || end[-1] == '\t'))
            end--;
    }
    before = (size_t)(at - text);
    out = (char *)malloc(n + strlen(value) + 8);
    if (!out)
        return NULL;
    memcpy(out, text, before);
    strcpy(out + before, value);
    strcpy(out + before + strlen(value), end);
    return out;
}

static void save(void)
{
    const char *path = getenv("QPR2_SETTINGS_FILE");
    FILE *f;
    char *text, *next;
    long size;
    int i, wrote = 0;
    if (!s_dirty || !path || !*path)
        return;
    f = fopen(path, "rb");
    if (!f)
        return;
    fseek(f, 0, SEEK_END);
    size = ftell(f);
    fseek(f, 0, SEEK_SET);
    if (size <= 0 || size > (1 << 20) || !(text = (char *)malloc((size_t)size + 1))) {
        fclose(f);
        return;
    }
    size = (long)fread(text, 1, (size_t)size, f);
    text[size] = 0;
    fclose(f);
    for (i = 0; i < COUNT; i++) {
        Setting *s = &s_set[i];
        char value[64];
        if (!s->changed)
            continue;
        if (s->kind == PERCENT)
            snprintf(value, sizeof value, "%d", s->value);
        else if (s->kind == SWITCH)
            snprintf(value, sizeof value, "%s", s->value ? "true" : "false");
        else
            snprintf(value, sizeof value, "\"%s\"", s->option[s->value].value);
        next = json_set(text, s->key, value);
        if (next) {
            free(text);
            text = next;
            wrote++;
        }
    }
    if (wrote && (f = fopen(path, "wb")) != NULL) {
        fwrite(text, 1, strlen(text), f);
        fclose(f);
        fprintf(stderr, "[OPTIONS] %d settings written to %s\n", wrote, path);
    }
    free(text);
    for (i = 0; i < COUNT; i++)
        s_set[i].changed = 0;
    s_dirty = 0;
}

static void set_open(int open)
{
    if (open) {
        start();
    } else if (s_open) {
        save();
    }
    s_open = open;
}

/* ---- the pad and the keyboard ------------------------------------------- */

static void press(int key)
{
    int n = page_size(s_page);
    switch (key) {
    case 0: s_line = (s_line + n - 1) % n; break;
    case 1: s_line = (s_line + 1) % n; break;
    case 2: change(&s_set[on_page(s_page, s_line)], -1, 0); break;
    case 3: change(&s_set[on_page(s_page, s_line)], 1, 0); break;
    case 4: s_page = (s_page + PAGES - 1) % PAGES; s_line = 0; break;
    case 5: s_page = (s_page + 1) % PAGES; s_line = 0; break;
    }
}

void Options_WatchPad(int pad, uint8_t *report)
{
    static uint8_t before[4], bumpers[4];
    uint8_t now, edge, bump;
    if (pad < 0 || pad > 3)
        return;
    now = report[PAD_DIGITAL];
    if ((now & 0xC0) == 0xC0 && (before[pad] & 0xC0) != 0xC0)
        set_open(!s_open);
    edge = (uint8_t)(now & ~before[pad]);
    before[pad] = now;
    bump = (uint8_t)((report[PAD_BLACK] > 64 ? 1 : 0) | (report[PAD_WHITE] > 64 ? 2 : 0));
    if (!s_open) {
        bumpers[pad] = bump;
        return;
    }
    if (edge & 0x01) press(0);
    if (edge & 0x02) press(1);
    if (edge & 0x04) press(2);
    if (edge & 0x08) press(3);
    if ((bump & 1) && !(bumpers[pad] & 1)) press(4);
    if ((bump & 2) && !(bumpers[pad] & 2)) press(5);
    bumpers[pad] = bump;
    if (report[PAD_B] > 64)
        set_open(0);
    memset(report + PAD_DIGITAL, 0, 8);     /* the game sees no buttons */
}

/* The keys, as 1 while held: F1, up, down, left, right, Esc, Page Up, Page Down, F8. */
#define KEYS_WATCHED 9

static void read_keys(int now[KEYS_WATCHED])
{
#ifdef _WIN32
    static const int KEYS[] = { VK_F1, VK_UP, VK_DOWN, VK_LEFT, VK_RIGHT, VK_ESCAPE, VK_PRIOR, VK_NEXT, VK_F8 };
    int i;
    for (i = 0; i < KEYS_WATCHED; i++)
        now[i] = (GetAsyncKeyState(KEYS[i]) & 0x8000) != 0;
#else
    static const int KEYS[] = { SDL_SCANCODE_F1, SDL_SCANCODE_UP, SDL_SCANCODE_DOWN, SDL_SCANCODE_LEFT,
                                SDL_SCANCODE_RIGHT, SDL_SCANCODE_ESCAPE, SDL_SCANCODE_PAGEUP, SDL_SCANCODE_PAGEDOWN,
                                SDL_SCANCODE_F8 };
    const Uint8 *state = SDL_GetKeyboardState(NULL);
    int i;
    for (i = 0; i < KEYS_WATCHED; i++)
        now[i] = state && state[KEYS[i]];
#endif
}

static void watch_keys(void)
{
    static int down[KEYS_WATCHED];
    int i, now[KEYS_WATCHED];
    read_keys(now);
    if (now[0] && !down[0])
        set_open(!s_open);
    if (now[8] && !down[8])
        Capture_KeepFrame();
    if (s_open) {
        if (now[1] && !down[1]) press(0);
        if (now[2] && !down[2]) press(1);
        if (now[3] && !down[3]) press(2);
        if (now[4] && !down[4]) press(3);
        if (now[5] && !down[5]) set_open(0);
        if (now[6] && !down[6]) press(4);
        if (now[7] && !down[7]) press(5);
    }
    for (i = 0; i < KEYS_WATCHED; i++)
        down[i] = now[i];
}

/* ---- the picture --------------------------------------------------------- */

static uint32_t s_pixels[W * H];

static void wrapped(int x, int y, const char *s, uint32_t color)
{
    char line[64];
    size_t n = strlen(s), cut;
    int row;
    for (row = 0; row < 3 && n; row++) {
        cut = n > 50 ? 50 : n;
        if (n > 50)
            while (cut > 20 && s[cut] != ' ')
                cut--;
        memcpy(line, s, cut);
        line[cut] = 0;
        Overlay_Text(s_pixels, W, H, x, y + row * 10, line, color, 1);
        s += cut;
        while (*s == ' ')
            s++;
        n = strlen(s);
    }
}

#define NOTICE_H 20
static const char *volatile s_notice;       /* said on the game's thread, shown on the drawing one */
static volatile time_t s_notice_until;

void Options_Notice(const char *text)
{
    s_notice_until = time(NULL) + 6;
    s_notice = text;
}

int Options_Panel(uint32_t *pixels, uint32_t room, uint32_t *width, uint32_t *height,
                  float *place)
{
    const uint32_t BACK = 0xE0101822, TEXT = 0xFFEAF0F6, PICK = 0xFFFFC040, DIM = 0xFF8A93A0, STAR = 0xFF7AA2D8;
    int i, n, picked = -1;
    watch_keys();
    if (!s_open && room >= W * H && s_notice && time(NULL) < s_notice_until) {
        for (i = 0; i < W * NOTICE_H; i++)
            pixels[i] = BACK;
        Overlay_Text(pixels, W, NOTICE_H, 6, 6, s_notice, PICK, 1);
        *width = W;
        *height = NOTICE_H;
        place[0] = 0.02f;
        place[1] = 0.03f;
        place[2] = 0.6f;
        place[3] = 0.6f * (4.0f / 3.0f) * NOTICE_H / W;
        return 1;
    }
    if (!s_open || room < W * H)
        return 0;
    for (i = 0; i < W * H; i++)
        s_pixels[i] = BACK;
    Overlay_Rect(s_pixels, W, H, 0, 0, W, 3, PICK);
    {
        char title[48];
        snprintf(title, sizeof title, "< %s > %d/%d", PAGE_NAME[s_page], s_page + 1, PAGES);
        Overlay_Text(s_pixels, W, H, 10, 10, title, PICK, 2);
    }
    n = page_size(s_page);
    for (i = 0; i < n; i++) {
        Setting *s = &s_set[on_page(s_page, i)];
        char value[24];
        uint32_t color = i == s_line ? PICK : TEXT;
        int y = 34 + i * 18;
        value_text(s, value, sizeof value);
        if (!is_live(s))
            strcat(value, "*");
        if (i == s_line) {
            Overlay_Text(s_pixels, W, H, 6, y, ">", PICK, 2);
            picked = on_page(s_page, i);
        }
        Overlay_Text(s_pixels, W, H, 20, y, s->label, color, 2);
        Overlay_Text(s_pixels, W, H, 190, y, value, i == s_line ? PICK : s->live ? TEXT : STAR, 2);
    }
    if (picked >= 0)
        wrapped(10, H - 54, s_set[picked].hint, DIM);
    Overlay_Text(s_pixels, W, H, 10, H - 22, "* NEXT LAUNCH   BLACK/WHITE: PAGE", STAR, 1);
    Overlay_Text(s_pixels, W, H, 10, H - 11, "B OR F1 CLOSES AND KEEPS THE CHANGES", DIM, 1);
    memcpy(pixels, s_pixels, sizeof s_pixels);
    *width = W;
    *height = H;
    place[0] = 0.02f;           /* top left, as fractions of the picture */
    place[1] = 0.03f;
    place[2] = 0.46f;
    place[3] = 0.46f * (4.0f / 3.0f) * (float)H / (float)W;    /* keeps the shape */
    return 1;
}

/* The core settings as rows of the game's own options page (menu_gfx.c). */
static const char *const ROW_KEY[] = { "volume", "music_volume", "engine_volume", "reverb", "rate" };
static const char *const ROW_LABEL[] = { "Volume", "Music", "Engine Volume", "Reverb", "Frame Rate" };
#define ROWS ((int)(sizeof ROW_KEY / sizeof ROW_KEY[0]))

int Options_RowCount(void) { return ROWS; }

void Options_RowText(int row, char *out, size_t size)
{
    start();
    if (row >= 0 && row < ROWS) {
        char value[24];
        Setting *s = find(ROW_KEY[row]);
        value_text(s, value, sizeof value);
        if (!is_live(s))
            strcat(value, " (next launch)");
        snprintf(out, size, "%s: %s", ROW_LABEL[row], value);
    } else {
        snprintf(out, size, "Back");
    }
}

/* One press of A on a row: the next value, back to the first after the last. */
void Options_RowCycle(int row)
{
    start();
    if (row >= 0 && row < ROWS) {
        change(find(ROW_KEY[row]), 1, 1);
        save();
    }
}

/* The same font for other overlays (custom_tracks.c): draws `s` into a w x h
 * picture of B8G8R8A8 at `scale` (pixels per dot) and returns the x after it. */
int Overlay_Text(uint32_t *pix, int w, int h, int x, int y, const char *s, uint32_t color,
                 int scale)
{
    for (; *s; s++, x += 6 * scale) {
        const uint8_t *g = glyph(*s);
        int row, col, i, j;
        for (row = 0; g && row < 7; row++)
            for (col = 0; col < 5; col++)
                if (g[row] & (0x10 >> col))
                    for (j = 0; j < scale; j++)
                        for (i = 0; i < scale; i++) {
                            int px = x + col * scale + i, py = y + row * scale + j;
                            if (px >= 0 && py >= 0 && px < w && py < h)
                                pix[py * w + px] = color;
                        }
    }
    return x;
}

void Overlay_Rect(uint32_t *pix, int w, int h, int x, int y, int rw, int rh, uint32_t color)
{
    int i, j;
    for (j = y; j < y + rh && j < h; j++)
        for (i = x; i < x + rw && i < w; i++)
            if (i >= 0 && j >= 0)
                pix[j * w + i] = color;
}
