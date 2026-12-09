/* The in-game options screen (prototype). A PC addition, not game code.
 *
 * Open it with F1 or by pressing both sticks in (L3 + R3) on a pad. Up and down
 * pick a line, left and right change it, B / Esc / F1 close it. While it is
 * open the pad is ours: the game sees no buttons. (The keyboard still reaches
 * the game; use the pad, or F1 with the mouse-free keys, in a menu you can
 * afford to disturb.)
 *
 * It draws into a small picture that the renderer lays over the game's frame
 * (the same path as the F2 frame graph), with a built-in 5x7 font. Matching the
 * game's own font and button pictures needs its menu code, so that comes later
 * (ROADMAP.md, milestone 4). Changes apply at once and last until the game
 * closes; saving them is still to do. */
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#ifdef _WIN32
#include <windows.h>
#endif
#include "options_menu.h"
#include "../decomp/audio_mixer.h"

int Rates_Output(void);
void Rates_SetOutput(int rate);

#define W 320
#define H 150
#define LINES 5
#define PAD_DIGITAL 2
#define PAD_B 5

static volatile int s_open;
static int s_line;
static int s_master = -1, s_engine, s_effects, s_reverb, s_motion;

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

static uint32_t s_pixels[W * H];

static void rect(int x, int y, int w, int h, uint32_t color)
{
    int i, j;
    for (j = y; j < y + h && j < H; j++)
        for (i = x; i < x + w && i < W; i++)
            if (i >= 0 && j >= 0)
                s_pixels[j * W + i] = color;
}

/* Text at 2x. Returns the x after it. */
static int text(int x, int y, const char *s, uint32_t color)
{
    for (; *s; s++, x += 12) {
        const uint8_t *g = glyph(*s);
        int row, col;
        for (row = 0; g && row < 7; row++)
            for (col = 0; col < 5; col++)
                if (g[row] & (0x10 >> col))
                    rect(x + col * 2, y + row * 2, 2, 2, color);
    }
    return x;
}

static void percent_text(char *out, size_t size, int value)
{
    snprintf(out, size, "%d%%", value);
}

static void start(void)
{
    const char *t;
    if (s_master >= 0)
        return;
#define PCT(name, other) ((t = getenv(name)) && *t ? atoi(t) : (other))
    s_master = PCT("QPR2_SOUND_GAIN", 100);
    s_engine = PCT("QPR2_ENGINE_VOLUME", 100);
    s_effects = PCT("QPR2_EFFECTS_VOLUME", 100);
    s_reverb = PCT("QPR2_REVERB", 40);
#undef PCT
    s_motion = Rates_Output();
}

static float unit(int percent)
{
    return (float)percent / 100.0f;
}

static void apply(void)
{
    AudioMixer_SetLevels(unit(s_master), unit(s_engine), unit(s_effects));
    AudioMixer_SetReverb(unit(s_reverb));
    if (s_motion)
        Rates_SetOutput(s_motion);
}

static int clamp(int v, int low, int high)
{
    return v < low ? low : v > high ? high : v;
}

static void change(int direction)
{
    static const int MOTION[] = { 90, 120, 144, 165, 240 };
    int *volume[4];
    volume[0] = &s_master; volume[1] = &s_engine;
    volume[2] = &s_effects; volume[3] = &s_reverb;
    if (s_line < 4) {
        *volume[s_line] = clamp(*volume[s_line] + 10 * direction, 0, 100);
    } else if (s_motion) {
        int i, at = 0;
        for (i = 0; i < 5; i++)
            if (MOTION[i] <= s_motion)
                at = i;
        s_motion = MOTION[clamp(at + direction, 0, 4)];
    }
    apply();
}

static void press(int key)
{
    switch (key) {
    case 0: s_line = (s_line + LINES - 1) % LINES; break;
    case 1: s_line = (s_line + 1) % LINES; break;
    case 2: change(-1); break;
    case 3: change(1); break;
    }
}

void Options_WatchPad(int pad, uint8_t *report)
{
    static uint8_t before[4];
    uint8_t now, edge;
    (void)pad;
    if (pad < 0 || pad > 3)
        return;
    now = report[PAD_DIGITAL];
    if ((now & 0xC0) == 0xC0 && (before[pad] & 0xC0) != 0xC0) {
        start();
        s_open = !s_open;
    }
    edge = (uint8_t)(now & ~before[pad]);
    before[pad] = now;
    if (!s_open)
        return;
    if (edge & 0x01) press(0);
    if (edge & 0x02) press(1);
    if (edge & 0x04) press(2);
    if (edge & 0x08) press(3);
    if (report[PAD_B] > 64)
        s_open = 0;
    memset(report + PAD_DIGITAL, 0, 8);     /* the game sees no buttons */
}

#ifdef _WIN32
static void watch_keys(void)
{
    static const int KEYS[] = { VK_F1, VK_UP, VK_DOWN, VK_LEFT, VK_RIGHT, VK_ESCAPE };
    static int down[6];
    int i, now[6];
    for (i = 0; i < 6; i++)
        now[i] = (GetAsyncKeyState(KEYS[i]) & 0x8000) != 0;
    if (now[0] && !down[0]) {
        start();
        s_open = !s_open;
    }
    if (s_open) {
        if (now[1] && !down[1]) press(0);
        if (now[2] && !down[2]) press(1);
        if (now[3] && !down[3]) press(2);
        if (now[4] && !down[4]) press(3);
        if (now[5] && !down[5]) s_open = 0;
    }
    memcpy(down, now, sizeof now);
}
#endif

int Options_Panel(uint32_t *pixels, uint32_t room, uint32_t *width, uint32_t *height,
                  float *place)
{
    static const char *NAME[LINES] = { "MASTER VOLUME", "ENGINE", "EFFECTS", "REVERB", "MOTION" };
    const uint32_t BACK = 0xE0101822, TEXT = 0xFFEAF0F6, PICK = 0xFFFFC040, DIM = 0xFF8A93A0;
    int i;
#ifdef _WIN32
    watch_keys();
#endif
    if (!s_open || room < W * H)
        return 0;
    for (i = 0; i < W * H; i++)
        s_pixels[i] = BACK;
    rect(0, 0, W, 3, PICK);
    text(10, 10, "OPTIONS", PICK);
    for (i = 0; i < LINES; i++) {
        char value[24];
        uint32_t color = i == s_line ? PICK : TEXT;
        int y = 34 + i * 18;
        if (i < 4) {
            int v = i == 0 ? s_master : i == 1 ? s_engine : i == 2 ? s_effects : s_reverb;
            percent_text(value, sizeof value, v);
        } else if (s_motion) {
            snprintf(value, sizeof value, "%d/S", s_motion);
        } else {
            snprintf(value, sizeof value, "LAUNCHER");
            color = i == s_line ? PICK : DIM;
        }
        if (i == s_line)
            text(6, y, ">", PICK);
        text(20, y, NAME[i], color);
        text(200, y, value, color);
    }
    text(10, H - 18, "B OR F1 CLOSES", DIM);
    memcpy(pixels, s_pixels, sizeof s_pixels);
    *width = W;
    *height = H;
    place[0] = 0.02f;           /* top left, as fractions of the picture */
    place[1] = 0.03f;
    place[2] = 0.36f;
    place[3] = 0.36f * (4.0f / 3.0f) * (float)H / (float)W;    /* keeps the shape */
    return 1;
}

/* The same settings as rows of the game's own options page (menu_gfx.c). */
int Options_RowCount(void) { return 5; }

void Options_RowText(int row, char *out, size_t size)
{
    static const char *const NAME[4] = { "Master Volume", "Engine Volume", "Effects Volume",
                                         "Reverb" };
    start();
    if (row >= 0 && row < 4) {
        int v = row == 0 ? s_master : row == 1 ? s_engine : row == 2 ? s_effects : s_reverb;
        snprintf(out, size, "%s: %d%%", NAME[row], v);
    } else if (row == 4) {
        if (s_motion)
            snprintf(out, size, "Frame Rate: %d", s_motion);
        else
            snprintf(out, size, "Frame Rate: Auto");
    } else {
        snprintf(out, size, "Back");
    }
}

/* One press of A on a row: the next value, back to the first after the last. */
void Options_RowCycle(int row)
{
    static const int MOTION[] = { 60, 90, 120, 144, 165, 240 };
    int *volume[4];
    start();
    volume[0] = &s_master; volume[1] = &s_engine;
    volume[2] = &s_effects; volume[3] = &s_reverb;
    if (row >= 0 && row < 4) {
        *volume[row] += 10;
        if (*volume[row] > 100)
            *volume[row] = 0;
    } else if (row == 4 && s_motion) {
        int i, at = -1;
        for (i = 0; i < 6; i++)
            if (MOTION[i] <= s_motion)
                at = i;
        s_motion = MOTION[(at + 1) % 6];
    }
    apply();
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
