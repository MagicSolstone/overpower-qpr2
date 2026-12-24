/* The custom track switch in the game's menus.
 *
 * A custom track is a folder in QPR2_TRACKS (mods\tracks), written by the
 * track editor:
 *     track.json    its name and which mode it is for
 *     files\        the game files it changes, with a Setup\Tracks.xml in which
 *                   the slots that mode plays on describe this track
 * Choosing it puts files\ in front of the disc and takes the track settings
 * from that Tracks.xml. The game then loads it wherever it would have loaded
 * the slot, so no game code has to know about it. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "host.h"
#ifndef _WIN32
#include <dirent.h>
#include <sys/stat.h>
#endif
#define RECOMP_GENERATED_CODE
#include "recomp/gen/recomp_types.h"
#include "recomp/gen/recomp_funcs.h"
#include "custom_tracks.h"
#include "water.h"
#include "custom_records.h"
#include "cameras.h"
#include "quick_start.h"
#include "../decomp/challenges.h"
#include "../decomp/prizes.h"

/* from the runtime */
#ifdef _WIN32
typedef wchar_t HostPath;
#else
typedef char HostPath;
#endif
void xbox_set_file_overlay(const HostPath *folder);
void VkRenderer_SetTrackLight(const float scene[3], const float sky[3]);
void VkRenderer_SetTrackPaint(const float paint[3]);
void VkRenderer_SetTrackLamps(const float (*lamps)[8], int count);
#define TRACK_LAMPS 64
void VkRenderer_SetTrackWater(const void *water);
void usb_gamepad_set_filter(void (*filter)(int pad, uint8_t *report));

/* The game's track settings: 19 records of 700 bytes after a 4-byte header. */
#define TRACK_SETTINGS 0x1D9BA8u        /* pointer to them, 0 until first use */
#define SLOTS 19u
#define RECORD 700u
#define SETTINGS_SIZE (4u + SLOTS * RECORD)
#define FREESTYLE_SLOT 15          /* the track number the freestyle screens set */
static uint32_t call_game(void (*function)(void), uint32_t object, const uint32_t *argument);
static int challenge_file(int t, char *out, size_t size);
static int track_number(const char *name);

#define ARG(n) MEM32(g_esp + 4u + 4u * (n))

#include "options_menu.h"

/* offsets in the pad report */
#define PAD_A 4
#define PAD_LB 8            /* Xbox "black"; keyboard E */
#define PAD_RB 9            /* Xbox "white"; keyboard Q */

enum { NONE = -1, RACE, FREESTYLE, CHALLENGE, MODES };
static const char *MODE_NAME[MODES] = { "race", "freestyle", "challenge" };

#define MOST 64
static struct {
    char name[64];
    char folder[64];            /* its folder under mods/tracks */
    int mode;
    HostPath files[MAX_PATH];
    char files_name[1024];      /* the same folder, for fopen */
    uint32_t settings;          /* the game's own settings object for it */
    char art[40];               /* its picture's file name, or empty */
    char icon[40];              /* its Track Select strip picture, or empty */
    uint32_t title, picture;    /* guest copy of the name, loaded texture */
    char author[48], about[160];
    char base[24];              /* the original track it is made from (track.json "base") */
    uint32_t *thumb;           /* its picture as a small square, once read */
    int thumb_tried;
    float light[3], sky[3];     /* its lighting: red, green, blue multipliers of the scene, and of its sky besides */
    float lamps[TRACK_LAMPS][8];/* its lamps (track.json "lights") */
    int lamp_count;
    int challenge;              /* a free-roam map with a challenge.txt: its type (challenges.h), or 0 */
    float seconds;              /* on its clock at the start */
    int medal;                  /* the best anyone has there: 3 gold, 2 silver, 1 bronze */
} tracks[MOST];
static int track_count;

/* Whether a map is one of those to choose from in a mode. A challenge of your own is a free-roam map: it is offered with
 * the challenges, and in freestyle as well, which is where several players find it. */
static int offered(int t, int m)
{
    return tracks[t].mode == m || (m == CHALLENGE && tracks[t].challenge);
}

/* Whether a map is a prize still to be won, and where. */
static int locked(int t, char *why, size_t size)
{
    return t != NONE && tracks[t].mode == FREESTYLE && Prizes_Locked(PRIZE_MAP, tracks[t].folder, why, size);
}

void Vehicles_QuickPick(void);
void Riders_QuickPick(void);
/* The vehicle or rider the Studio's "Try in game" asked for, or NULL. */
static const char *vehicle_wanted(void)
{
    const char *name = getenv("QPR2_VEHICLE_PICK");
    if (!name || !*name)
        name = getenv("QPR2_RIDER_PICK");
    return name && *name ? name : NULL;
}

/* The track card. Names are lines of the game's string table: each place
 * (Dunes, Forest, ...) followed by its three tracks. Pictures are texture
 * handles: one per race track, then one per challenge. */
#define STRINGS 0x1DB454u           /* object whose +4 is the table */
#define TEXTURES 0x1DE460u          /* the texture manager */
#define RACE_PICTURES 0x1D85C8u
#define RACE_PICTURE_COUNT 15
#define CHALLENGE_PICTURES 0x1D8598u
#define CHALLENGE_PICTURE_COUNT 12
static const uint16_t PLACE_LINES[5] = { 218, 236, 264, 310, 702 };
static uint32_t own_lines[5][4], own_race[RACE_PICTURE_COUNT], own_challenge[CHALLENGE_PICTURE_COUNT];
static int card_changed;
/* What the card holds from us, so only that is ever put back: the menus load
 * their pictures anew after a race, and old ones written over them show white. */
static uint32_t put_lines[5][4], put_picture;
static int pictured = -1;               /* whose picture list we filled */

static uint8_t original[SLOTS * RECORD];
static int have_original;

/* Written by the game thread and the pad's thread; single words, so a stale
 * read only shows up one frame later. */
static volatile LONG mode = NONE;
static volatile LONG chosen[MODES] = { NONE, NONE, NONE };
static volatile LONG showing;           /* your maps can be chosen on this page */
/* Y opens the list only on a mode's first screen: on the later ones it is the game's
 * own button (Trick Book on Rider Select). */
static volatile LONG list_here;
static volatile LONG final_page;        /* confirming here starts the game */
static int applied = NONE;
static int picked = NONE;               /* QPR2_TRACK_PICK */
static volatile LONG redo;              /* a menu page was made: set the card again */
static volatile LONG left_menus;        /* a game was started: our pictures are gone */

/* ---- the banner ---------------------------------------------------------- *
 * Challenge only: race maps are items in the game's Track Select strip, and freestyle
 * opens the list by itself, where a banner as well would be a second selector. */

static void banner_text(char *out, size_t size)
{
    int m = mode, c, i, total = 0, place = 0;
    out[0] = 0;
    if (!showing || m != CHALLENGE)
        return;
    c = chosen[m];
    for (i = 0; i < track_count; i++) {
        if (!offered(i, m))
            continue;
        total++;
        if (i == c)
            place = total;
    }
    if (!total)
        return;
    if (c == NONE)
        snprintf(out, size, "ORIGINAL CHALLENGES\nLB / RB: switch to your own (%d).%s",
                 total, list_here ? "  Y: list" : "");
    else
        snprintf(out, size, "CUSTOM: %s  (%d of %d)\nLB / RB: change.%s",
                 tracks[c].name, place, total, list_here ? "  Y: list" : "");
}

/* Only Windows has the banner so far; elsewhere the track card names the track. */
#ifdef _WIN32
static HWND game_window;

static BOOL CALLBACK find_game(HWND window, LPARAM unused)
{
    DWORD process;
    RECT area;
    (void)unused;
    GetWindowThreadProcessId(window, &process);
    if (process == GetCurrentProcessId() && IsWindowVisible(window) &&
        !GetWindow(window, GW_OWNER) && GetClientRect(window, &area) && area.right > 300) {
        char name[64] = "";
        GetClassNameA(window, name, sizeof name);
        if (strcmp(name, "QPR2CustomBanner") && strcmp(name, "ConsoleWindowClass")) {
            game_window = window;
            fprintf(stderr, "[CUSTOM] banner goes over window '%s', %ld wide\n", name, area.right);
            return FALSE;
        }
    }
    return TRUE;
}

static LRESULT CALLBACK banner_proc(HWND window, UINT message, WPARAM w, LPARAM l)
{
    if (message == WM_PAINT) {
        PAINTSTRUCT paint;
        HDC dc = BeginPaint(window, &paint);
        char text[256], *second;
        RECT area, line;
        HFONT big, small;
        GetClientRect(window, &area);
        FillRect(dc, &area, (HBRUSH)GetStockObject(BLACK_BRUSH));
        banner_text(text, sizeof text);
        second = strchr(text, '\n');
        if (second)
            *second++ = 0;
        big = CreateFontA(area.bottom * 48 / 100, 0, 0, 0, FW_BOLD, 0, 0, 0, ANSI_CHARSET,
                          0, 0, ANTIALIASED_QUALITY, 0, "Segoe UI");
        small = CreateFontA(area.bottom * 32 / 100, 0, 0, 0, FW_NORMAL, 0, 0, 0, ANSI_CHARSET,
                            0, 0, ANTIALIASED_QUALITY, 0, "Segoe UI");
        SetBkMode(dc, TRANSPARENT);
        line = area;
        line.bottom = area.bottom * 60 / 100;
        SelectObject(dc, big);
        SetTextColor(dc, RGB(255, 170, 40));
        DrawTextA(dc, text, -1, &line, DT_CENTER | DT_SINGLELINE | DT_VCENTER | DT_NOPREFIX);
        line.top = line.bottom;
        line.bottom = area.bottom;
        SelectObject(dc, small);
        SetTextColor(dc, RGB(220, 220, 220));
        if (second)
            DrawTextA(dc, second, -1, &line, DT_CENTER | DT_SINGLELINE | DT_VCENTER | DT_NOPREFIX);
        DeleteObject(big);
        DeleteObject(small);
        EndPaint(window, &paint);
        return 0;
    }
    return DefWindowProcA(window, message, w, l);
}

/* Its own small window over the game's, so the renderer is not touched. */
static DWORD WINAPI banner_thread(void *unused)
{
    WNDCLASSA kind = { 0 };
    HWND banner;
    char shown[256] = "";
    (void)unused;
    kind.lpfnWndProc = banner_proc;
    kind.hInstance = GetModuleHandleA(NULL);
    kind.lpszClassName = "QPR2CustomBanner";
    RegisterClassA(&kind);
    banner = CreateWindowExA(WS_EX_LAYERED | WS_EX_TRANSPARENT | WS_EX_NOACTIVATE |
                             WS_EX_TOOLWINDOW,
                             kind.lpszClassName, "", WS_POPUP, 0, 0, 10, 10,
                             NULL, NULL, kind.hInstance, NULL);
    if (!banner)
        return 0;
    SetLayeredWindowAttributes(banner, 0, 225, LWA_ALPHA);
    for (;;) {
        MSG message;
        HWND above;
        char text[256];
        RECT area;
        POINT corner = { 0, 0 };
        while (PeekMessageA(&message, NULL, 0, 0, PM_REMOVE))
            DispatchMessageA(&message);
        Sleep(50);
        banner_text(text, sizeof text);
        if (!game_window || !IsWindow(game_window))
            EnumWindows(find_game, 0);
        if (!text[0] || !game_window || IsIconic(game_window) ||
            !GetClientRect(game_window, &area) || !ClientToScreen(game_window, &corner)) {
            ShowWindow(banner, SW_HIDE);
            shown[0] = 0;
            continue;
        }
        /* just above the game in the window order, so whatever covers the
         * game covers the banner too */
        above = GetWindow(game_window, GW_HWNDPREV);
        SetWindowPos(banner, above ? above : HWND_TOP, corner.x + area.right / 5,
                     corner.y + area.bottom / 100, area.right * 3 / 5, area.bottom / 11,
                     SWP_NOACTIVATE | SWP_SHOWWINDOW | (above == banner ? SWP_NOZORDER : 0));
        if (strcmp(text, shown)) {
            strcpy(shown, text);
            InvalidateRect(banner, NULL, FALSE);
        }
    }
}

#endif

/* ---- the track list ------------------------------------------------------ */

/* Y on a screen with the switch opens a list of your tracks: names, a picture,
 * author and a line about each. It is an overlay laid over the window (as the
 * options screen is), so it looks the same on every system and follows any
 * controller. Up and down move, A picks, B or Y close. */
#ifndef PAD_DIGITAL
#define PAD_DIGITAL 2
#endif
#define PAD_B 5
#define PAD_Y 7
#define DPAD_UP 0x01
#define DPAD_DOWN 0x02
#define PANEL_W 320
#define PANEL_H 214
#define THUMB 96
#define ROWS 8

static volatile LONG picker_open;
static int picker_at, picker_top;

/* A track's picture as a small square of B8G8R8A8, read from its card picture
 * (a .bog: a 40-byte header and a DXT1 .dds). 0 if it has none we can read. */
static const uint32_t *thumbnail(int t)
{
    uint8_t head[128], *data = NULL;
#ifndef _WIN32
    char name[1200];
#endif
    FILE *file;
    uint32_t w, h, x, y, size;
    uint32_t *out;

    if (tracks[t].thumb_tried)
        return tracks[t].thumb;
    tracks[t].thumb_tried = 1;                          /* only try once */
    if (!tracks[t].art[0])
        return NULL;
#ifdef _WIN32
    {
        wchar_t wide[MAX_PATH + 80];
        _snwprintf(wide, sizeof wide / sizeof wide[0], L"%ls\\FrontEnd\\%hs.bog", tracks[t].files,
                   tracks[t].art);
        file = _wfopen(wide, L"rb");
    }
#else
    snprintf(name, sizeof name, "%s/FrontEnd/%s.bog", tracks[t].files, tracks[t].art);
    file = fopen(name, "rb");
#endif
    if (!file)
        return NULL;
    if (fseek(file, 40, SEEK_SET) || fread(head, 1, 128, file) != 128 || memcmp(head, "DDS ", 4) ||
        memcmp(head + 84, "DXT1", 4)) {
        fclose(file);
        return NULL;
    }
    h = head[12] | head[13] << 8 | head[14] << 16;
    w = head[16] | head[17] << 8 | head[18] << 16;
    if (w < 4 || h < 4 || w > 1024 || h > 1024 || (w & 3) || (h & 3)) {
        fclose(file);
        return NULL;
    }
    size = w * h / 2;
    data = (uint8_t *)malloc(size);
    out = (uint32_t *)malloc(THUMB * THUMB * sizeof *out);
    if (!data || !out || fread(data, 1, size, file) != size) {
        free(data);
        free(out);
        fclose(file);
        return NULL;
    }
    fclose(file);
    for (y = 0; y < THUMB; y++)
        for (x = 0; x < THUMB; x++) {
            uint32_t sx = x * w / THUMB, sy = y * h / THUMB;
            const uint8_t *block = data + ((sy / 4) * (w / 4) + sx / 4) * 8;
            uint32_t c0 = block[0] | block[1] << 8, c1 = block[2] | block[3] << 8;
            uint32_t bits = block[4] | block[5] << 8 | block[6] << 16 | (uint32_t)block[7] << 24;
            uint32_t pick = (bits >> (2 * ((sy & 3) * 4 + (sx & 3)))) & 3;
            int r[4], g[4], b[4], k;

            r[0] = (c0 >> 11 & 31) * 255 / 31; g[0] = (c0 >> 5 & 63) * 255 / 63; b[0] = (c0 & 31) * 255 / 31;
            r[1] = (c1 >> 11 & 31) * 255 / 31; g[1] = (c1 >> 5 & 63) * 255 / 63; b[1] = (c1 & 31) * 255 / 31;
            if (c0 > c1) {
                r[2] = (2 * r[0] + r[1]) / 3; g[2] = (2 * g[0] + g[1]) / 3; b[2] = (2 * b[0] + b[1]) / 3;
                r[3] = (r[0] + 2 * r[1]) / 3; g[3] = (g[0] + 2 * g[1]) / 3; b[3] = (b[0] + 2 * b[1]) / 3;
            } else {
                r[2] = (r[0] + r[1]) / 2; g[2] = (g[0] + g[1]) / 2; b[2] = (b[0] + b[1]) / 2;
                r[3] = g[3] = b[3] = 0;
            }
            k = (int)pick;
            out[y * THUMB + x] = 0xFF000000u | (uint32_t)r[k] << 16 | (uint32_t)g[k] << 8 | (uint32_t)b[k];
        }
    free(data);
    tracks[t].thumb = out;
    return out;
}

/* The list the picker shows for a mode: the originals, then yours. */
static int picker_list(int m, int *list)
{
    int i, count = 0;

    list[count++] = NONE;
    for (i = 0; i < track_count; i++)
        if (offered(i, m))
            list[count++] = i;
    return count;
}

static void picker_close(void)
{
    picker_open = 0;
}

static void picker_open_now(void)
{
    int list[MOST + 1], count, i, m = mode;

    count = picker_list(m, list);
    picker_at = 0;
    for (i = 0; i < count; i++)
        if (list[i] == chosen[m])
            picker_at = i;
    picker_top = 0;
    picker_open = 1;
}

/* One frame of the pad while the list is open. Returns the track to switch to
 * (or NONE for the originals) if A was pressed, else -2. */
static int picker_pad(const uint8_t *report, uint8_t *dpad_before, uint8_t b_now, uint8_t y_now,
                      uint8_t a_now, uint8_t b_was, uint8_t y_was, uint8_t a_was)
{
    int list[MOST + 1], count = picker_list(mode, list);
    uint8_t edge = (uint8_t)(report[PAD_DIGITAL] & ~*dpad_before);

    *dpad_before = report[PAD_DIGITAL];
    if (edge & DPAD_UP)
        picker_at = (picker_at + count - 1) % count;
    if (edge & DPAD_DOWN)
        picker_at = (picker_at + 1) % count;
    if (picker_at < picker_top)
        picker_top = picker_at;
    if (picker_at >= picker_top + ROWS)
        picker_top = picker_at - ROWS + 1;
    if (picker_at >= count)
        picker_at = 0;
    if (a_now && !a_was && !locked(list[picker_at], NULL, 0)) {
        picker_close();
        return list[picker_at];
    }
    if ((b_now && !b_was) || (y_now && !y_was))
        picker_close();
    return -2;
}

/* The next line of `text` for a column `width` wide, broken at a space where it can
 * be; `*at` moves past it. Returns 0 when nothing is left. */
static int wrap_line(const char *text, int width, int *at, char *out, size_t size)
{
    int start = *at, end, n = (int)strlen(text);

    while (start < n && text[start] == ' ')
        start++;
    if (start >= n)
        return 0;
    end = start + width;
    if (end >= n) {
        end = n;
    } else if (text[end] != ' ') {
        int back = end;

        while (back > start && text[back] != ' ')
            back--;
        if (back > start)
            end = back;
    }
    if ((size_t)(end - start) + 1 > size)
        end = start + (int)size - 1;
    memcpy(out, text + start, (size_t)(end - start));
    out[end - start] = 0;
    *at = end;
    return 1;
}

static void clip_copy(char *out, size_t size, const char *from, size_t most)
{
    size_t n = strlen(from);

    if (n > most)
        n = most;
    if (n + 1 > size)
        n = size - 1;
    memcpy(out, from, n);
    out[n] = 0;
}

/* Where the banner window does not exist (everything but Windows) a strip over the
 * top of the picture says that your own tracks are there and how to reach them. */
static int hint_panel(uint32_t *pixels, uint32_t room, uint32_t *width, uint32_t *height, float *place)
{
#ifdef _WIN32
    (void)pixels; (void)room; (void)width; (void)height; (void)place;
    return 0;
#else
    const uint32_t BACK = 0xE0101822, TEXT = 0xFFEAF0F6, PICK = 0xFFFFC040;
    char first[64], second[64], name[24];
    int m = mode, c, i, total = 0, place_no = 0;

    if (!showing || m != CHALLENGE || room < PANEL_W * 34)
        return 0;
    c = chosen[m];
    for (i = 0; i < track_count; i++) {
        if (!offered(i, m))
            continue;
        total++;
        if (i == c)
            place_no = total;
    }
    if (!total)
        return 0;
    for (i = 0; i < PANEL_W * 34; i++)
        pixels[i] = BACK;
    Overlay_Rect(pixels, PANEL_W, 34, 0, 0, PANEL_W, 2, PICK);
    if (c == NONE) {
        snprintf(first, sizeof first, "YOUR OWN CHALLENGES: %d", total);
    } else {
        clip_copy(name, sizeof name, tracks[c].name, 18);
        snprintf(first, sizeof first, "CUSTOM: %s (%d/%d)", name, place_no, total);
    }
    snprintf(second, sizeof second, "E / Q SWITCH%s", list_here ? "     V LIST" : "");
    Overlay_Text(pixels, PANEL_W, 34, 8, 6, first, c == NONE ? TEXT : PICK, 1);
    Overlay_Text(pixels, PANEL_W, 34, 8, 20, second, TEXT, 1);
    *width = PANEL_W;
    *height = 34;
    place[0] = 0.18f;
    place[1] = 0.915f;
    place[2] = 0.64f;
    place[3] = 0.64f * (4.0f / 3.0f) * 34.0f / (float)PANEL_W;
    return 1;
#endif
}

int CustomTracks_Panel(uint32_t *pixels, uint32_t room, uint32_t *width, uint32_t *height,
                       float *place)
{
    const uint32_t BACK = 0xE0101822, TEXT = 0xFFEAF0F6, PICK = 0xFFFFC040, DIM = 0xFF8A93A0;
    int list[MOST + 1], count, m = mode, i;
    int at = picker_at, top = picker_top;
    char line[40];

    if (QuickStart_Panel(pixels, room, width, height, place))
        return 1;
    if (!picker_open)
        return hint_panel(pixels, room, width, height, place);
    if (room < PANEL_W * PANEL_H || m == NONE || !track_count)
        return 0;
    count = picker_list(m, list);
    if (at >= count)
        at = 0;
    for (i = 0; i < PANEL_W * PANEL_H; i++)
        pixels[i] = BACK;
    Overlay_Rect(pixels, PANEL_W, PANEL_H, 0, 0, PANEL_W, 3, PICK);
    snprintf(line, sizeof line, "YOUR %s", m == RACE ? "TRACKS" : m == FREESTYLE ? "FREESTYLE MAPS"
                                                                                 : "CHALLENGES");
    Overlay_Text(pixels, PANEL_W, PANEL_H, 10, 9, line, PICK, 2);
    for (i = 0; i < ROWS && top + i < count; i++) {
        int t = list[top + i], y = 30 + i * 19;
        uint32_t color = locked(t, NULL, 0) ? DIM : top + i == at ? PICK : TEXT;

        if (top + i == at)
            Overlay_Text(pixels, PANEL_W, PANEL_H, 6, y, ">", PICK, 2);
        clip_copy(line, sizeof line, t == NONE ? "ORIGINAL" : tracks[t].name, 14);
        Overlay_Text(pixels, PANEL_W, PANEL_H, 20, y, line, color, 2);
        if (t != NONE && tracks[t].medal) {     /* the best medal anyone has there */
            static const uint32_t METAL[4] = { 0, 0xFFC07840, 0xFFC4CCD4, 0xFFFFC830 };

            Overlay_Rect(pixels, PANEL_W, PANEL_H, 191, y + 3, 7, 7, METAL[tracks[t].medal]);
        }
        if (t == chosen[m])
            Overlay_Text(pixels, PANEL_W, PANEL_H, 192 - (t != NONE && tracks[t].medal ? 12 : 0), y, "*", DIM, 2);
    }
    if (count > ROWS) {         /* where we are in a long list */
        int bar = (PANEL_H - 70) * ROWS / count;
        Overlay_Rect(pixels, PANEL_W, PANEL_H, 202, 30, 2, PANEL_H - 70, 0xFF2A3342);
        Overlay_Rect(pixels, PANEL_W, PANEL_H, 202, 30 + (PANEL_H - 70 - bar) * top / (count - ROWS), 2,
                     bar < 6 ? 6 : bar, PICK);
    }
    {
        int t = list[at];
        const uint32_t *thumb = t == NONE ? NULL : thumbnail(t);
        int x, y;

        Overlay_Rect(pixels, PANEL_W, PANEL_H, 211, 29, THUMB + 2, THUMB + 2, 0xFF2A3342);
        for (y = 0; thumb && y < THUMB; y++)
            for (x = 0; x < THUMB; x++)
                pixels[(30 + y) * PANEL_W + 212 + x] = thumb[y * THUMB + x];
        if (!thumb)
            Overlay_Text(pixels, PANEL_W, PANEL_H, 224, 72, t == NONE ? "THE GAME'S" : "NO PICTURE", DIM, 1);
        if (!thumb && t == NONE)
            Overlay_Text(pixels, PANEL_W, PANEL_H, 224, 84, "OWN TRACKS", DIM, 1);
        if (t != NONE) {
            char about[160], why[96];
            int row, where = 0, shut = locked(t, why, sizeof why);

            if (shut) {
                Overlay_Text(pixels, PANEL_W, PANEL_H, 212, 130, "LOCKED. WIN", PICK, 1);
                for (row = 0; row < 4 && wrap_line(why, 17, &where, line, sizeof line); row++)
                    Overlay_Text(pixels, PANEL_W, PANEL_H, 212, 142 + row * 9, line, TEXT, 1);
            } else if (tracks[t].challenge) {      /* what it is, and the best so far in place of the author */
                static const char *const MEDAL[4] = { "NO MEDAL", "BRONZE", "SILVER", "GOLD" };
                char file[1200], value[32];
                Best best[CHALLENGE_BEST];
                int n = challenge_file(t, file, sizeof file) ? Challenge_ReadBest(file, best) : 0;

                Overlay_Text(pixels, PANEL_W, PANEL_H, 212, 130, Challenge_Name(tracks[t].challenge), PICK, 1);
                Overlay_Text(pixels, PANEL_W, PANEL_H, 212, 142, n ? "BEST SO FAR" : "NOT DONE YET", DIM, 1);
                for (row = 0; row < n && row < 1; row++) {
                    Challenge_Value(tracks[t].challenge, best[row].value, value, sizeof value);
                    Overlay_Text(pixels, PANEL_W, PANEL_H, 212, 151, value, TEXT, 1);
                    snprintf(line, sizeof line, "%.16s", best[row].name);
                    Overlay_Text(pixels, PANEL_W, PANEL_H, 212, 160, line, TEXT, 1);
                    Overlay_Text(pixels, PANEL_W, PANEL_H, 212, 169, MEDAL[best[row].medal], PICK, 1);
                }
                {                           /* what there is to win: one after the other when there are more */
                    char medal[64], thing[64];
                    int won, many = 0;

                    while (Prizes_Tell(tracks[t].folder, many, medal, thing, sizeof thing, &won))
                        many++;
                    if (many && Prizes_Tell(tracks[t].folder, (int)(GetTickCount() / 2000) % many, medal, thing, sizeof thing, &won)) {
                        Overlay_Text(pixels, PANEL_W, PANEL_H, 212, 180, medal, won ? DIM : PICK, 1);
                        snprintf(line, sizeof line, "%.17s", thing);
                        Overlay_Text(pixels, PANEL_W, PANEL_H, 212, 189, line, won ? DIM : TEXT, 1);
                    }
                }
            } else if (tracks[t].author[0]) {
                snprintf(line, sizeof line, "BY %.15s", tracks[t].author);
                Overlay_Text(pixels, PANEL_W, PANEL_H, 212, 130, line, PICK, 1);
            }
            clip_copy(about, sizeof about, tracks[t].about, 120);
            for (row = 0; !shut && !tracks[t].challenge && row < 4 && wrap_line(about, 17, &where, line, sizeof line); row++)
                Overlay_Text(pixels, PANEL_W, PANEL_H, 212, 142 + row * 9, line, TEXT, 1);
        }
    }
    Overlay_Text(pixels, PANEL_W, PANEL_H, 10, PANEL_H - 12, "A PICK    B OR Y BACK    UP/DOWN MOVE", DIM, 1);
    *width = PANEL_W;
    *height = PANEL_H;
    place[0] = 0.18f;
    place[1] = 0.16f;
    place[2] = 0.64f;
    place[3] = 0.64f * (4.0f / 3.0f) * (float)PANEL_H / (float)PANEL_W;
    return 1;
}

/* ---- the controller ------------------------------------------------------ */

static void step(int direction)
{
    int m = mode, i, list[MOST + 1], count = 0, at = 0;
    list[count++] = NONE;
    for (i = 0; i < track_count; i++) {
        if (!offered(i, m) || locked(i, NULL, 0))
            continue;
        if (i == chosen[m])
            at = count;
        list[count++] = i;
    }
    if (count > 1)
        chosen[m] = list[(at + direction + count) % count];
}

#define PAD_DIGITAL 2

/* The freestyle time screen (0x27) and the challenge screen (0x2A) show the records of what is chosen, and draw them
 * again only when the selection moves. After a switch their own method for that (+5C) is called once the map's records are
 * in. Until 1.0.15 the d-pad was tapped right and then left instead: from the last choice, where right does nothing, that
 * left the selection one to the left. */
static volatile LONG refresh;
static uint32_t choice_page;

void CustomTracks_PageMade(void)        /* entry of the constructor all pages share, 0x0004FAD0 (number, name) */
{
    if (ARG(0) == 0x27u || ARG(0) == 0x2Au)
        choice_page = g_ecx;
}

static void refresh_page(void)
{
    uint32_t table;

    if (!refresh)
        return;
    refresh = 0;
    if (!list_here || !showing || choice_page < 0x10000u || choice_page > 0x03F00000u)
        return;
    table = MEM32(choice_page);
    if (table != 0x001B17B0u && table != 0x001B1830u)
        return;                         /* gone: the memory is something else by now */
    call_game(recomp_lookup(MEM32(table + 0x5Cu)), choice_page, NULL);
}

static void watch_pad(int pad, uint8_t *report)
{
    static uint8_t before[4][3], y_was[4], b_was[4], dpad_before[4], quiet[4];
    static uint32_t start_at[4];
    uint8_t lb, rb, a;
    if (pad < 0 || pad > 3)
        return;
    Options_WatchPad(pad, report);      /* may take the buttons (options_menu.c) */
    if (pad == 0)
        QuickStart_Pad(report, GetTickCount());
    if (picker_open && (!showing || mode == NONE))
        picker_close();
    {   /* the list of tracks: the pad is ours while it is open */
        uint8_t y_now = report[PAD_Y] > 64, b_now = report[PAD_B] > 64, a_now = report[PAD_A] > 64;

        if (quiet[pad]) {       /* the press that closed the list is not the game's */
            if (y_now || b_now || a_now) {
                report[PAD_A] = report[PAD_B] = report[PAD_Y] = 0;
                y_now = b_now = a_now = 0;
                y_was[pad] = b_was[pad] = 1;
                before[pad][2] = 1;
            } else {
                quiet[pad] = 0;
            }
        }
        if (picker_open) {
            int pick = picker_pad(report, &dpad_before[pad], b_now, y_now, a_now, b_was[pad], y_was[pad],
                                  before[pad][2]);
            if (pick != -2 && mode != NONE) {
                chosen[mode] = pick;
                refresh = 1;
                if (mode == CHALLENGE && pick != NONE && tracks[pick].challenge)
                    start_at[pad] = GetTickCount() | 1;     /* the cards behind the list are the game's: go straight on */
            }
            before[pad][2] = a_now;
            y_was[pad] = y_now;
            b_was[pad] = b_now;
            if (!picker_open)
                quiet[pad] = 1;
            memset(report + PAD_DIGITAL, 0, 8);
            return;
        }
        if (showing && list_here && mode != NONE && !quiet[pad] && y_now && !y_was[pad] && track_count)
            picker_open_now();
        y_was[pad] = y_now;
        b_was[pad] = b_now;
        dpad_before[pad] = report[PAD_DIGITAL];
        if (picker_open) {
            memset(report + PAD_DIGITAL, 0, 8);
            before[pad][2] = a_now;
            return;
        }
    }
    if (start_at[pad]) {
        uint32_t since = GetTickCount() - start_at[pad];

        if (since > 550)
            start_at[pad] = 0;
        else if (since > 350)
            report[PAD_A] = 255;
    }
    lb = report[PAD_LB] > 64;
    rb = report[PAD_RB] > 64;
    a = report[PAD_A] > 64;
    if (showing && mode != NONE) {
        if (mode == CHALLENGE) {
            if (lb && !before[pad][0])
                step(-1);
            if (rb && !before[pad][1])
                step(1);
            if ((lb && !before[pad][0]) || (rb && !before[pad][1]))
                refresh = 1;
            report[PAD_LB] = report[PAD_RB] = 0;     /* ours while the banner is up */
        }
        if (a && !before[pad][2] && final_page) {
            showing = 0;
            left_menus = 1;
        }
    }
    before[pad][0] = lb;
    before[pad][1] = rb;
    before[pad][2] = a;
}

/* ---- the menus ----------------------------------------------------------- */

static const char *text_at(uint32_t address)
{
    return address > 0x10000u && address < 0x4000000u
           ? (const char *)XBOX_PTR(address) : "";
}

const char *CustomTracks_Files(void)
{
    return applied == NONE ? NULL : tracks[applied].files_name;
}

void CustomTracks_Mode(void)
{
    static const struct { const char *name; int mode; } MODES_SEEN[] = {
        { "SingleRaceSM", RACE }, { "MPSingleRaceSM", RACE }, { "TimeTrialSM", RACE },
        { "OpenFreestyleSM", FREESTYLE }, { "FreestyleChalSM", CHALLENGE },
        { "ArcadeSM", NONE }, { "CareerSM", NONE }, { "CustomChampSM", NONE },
        { "TrainingSM", NONE }, { "DemoSM", NONE },
    };
    const char *name;
    int i;
    if (!track_count && !vehicle_wanted())
        return;
    name = text_at(ARG(0));         /* most calls here pass no name */
    QuickStart_Mode(name);
    for (i = 0; name[0] && i < (int)(sizeof MODES_SEEN / sizeof MODES_SEEN[0]); i++) {
        if (!strcmp(name, MODES_SEEN[i].name)) {
            mode = MODES_SEEN[i].mode;
            showing = 0;
            fprintf(stderr, "[CUSTOM] mode %s\n", name);
        }
    }
}

/* What the menus chose for the next race (0x001D8620): its kind, its track, and the seconds of a freestyle one. */
#define RACE_KIND 0x001D867Cu
#define RACE_TRACK 0x001D8654u
#define RACE_SECONDS 0x001D8660u
#define KIND_FREESTYLE 4u
#define KIND_CHALLENGE 5u
static int as_freestyle;

/* Entry hook of 0x000BBEE0, the loading screen, which is made just before the race is. The game's own challenge rules want
 * a stadium and its checkpoints; a challenge of your own is free roam with rules of ours (challenges.c), so what is
 * loaded from the challenge menu becomes a freestyle ride here. */
void CustomTracks_BeforeRace(void)
{
    int t = mode == NONE ? NONE : chosen[mode];

    if (t == NONE || !tracks[t].challenge)
        return;
    if (MEM32(RACE_KIND) == KIND_CHALLENGE) {
        MEM32(RACE_KIND) = KIND_FREESTYLE;
        MEM32(RACE_TRACK) = FREESTYLE_SLOT;
        as_freestyle = 1;
    }
    memcpy((void *)XBOX_PTR(RACE_SECONDS), &tracks[t].seconds, 4);
    Challenges_NameRide();
    fprintf(stderr, "[CUSTOM] challenge '%s', kind %u\n", tracks[t].name, MEM32(RACE_KIND));
}

void CustomTracks_Page(void)
{
    const char *page;
    int m, show = 0, last = 0;
    if (!track_count && !vehicle_wanted())
        return;
    page = text_at(ARG(1));
    if (!strncmp(page, "ID_", 3) && strncmp(page, "ID_RACEMENU", 11))
        Challenges_TextBack();
    if (as_freestyle && !strncmp(page, "ID_", 3)) {     /* back in the menus */
        as_freestyle = 0;
        if (mode == CHALLENGE)
            MEM32(RACE_KIND) = KIND_CHALLENGE;
    }
    QuickStart_Page(page);
    if (QuickStart_Choosing()) {
        Vehicles_QuickPick();
        Riders_QuickPick();
    }
    if (!strcmp(page, "ID_MAINMENUPAGE"))
        mode = NONE;
    m = mode;
    if (m == RACE) {
        /* No switch here any more: the page's own carousel lists the custom maps
         * (see "The Track Select carousel"). It starts on the first original track,
         * so nothing of ours is chosen yet, and the pictures we loaded for an earlier
         * visit went with the page that held them. */
        if (!strcmp(page, "ID_TRACK_SELECT_PAGE")) {
            int i;
            chosen[RACE] = QuickStart_Choosing() ? picked : NONE;
            for (i = 0; i < track_count; i++)
                tracks[i].picture = 0;
        }
    } else if (m == FREESTYLE) {
        show = !strcmp(page, "ID_FREESTYLE_TIME_SELECT") || !strcmp(page, "ID_RIDER_SELECT_PAGE") ||
               !strcmp(page, "ID_ATV_SELECT");
        last = !strcmp(page, "ID_ATV_SELECT");
    } else if (m == CHALLENGE) {
        show = !strcmp(page, "ID_FREESTYLE_CH_SELECT") || !strcmp(page, "ID_RIDER_SELECT_PAGE") ||
               !strcmp(page, "ID_ATV_SELECT");
        last = !strcmp(page, "ID_FREESTYLE_CH_SELECT");
    }
    final_page = last;
    list_here = !strcmp(page, "ID_FREESTYLE_TIME_SELECT") || !strcmp(page, "ID_FREESTYLE_CH_SELECT");
    showing = show;
    if (show)
        redo = 1;
    /* Freestyle has one original map, so its screens have no strip to scroll: the first
     * of them opens the list of maps by itself (original first) when there are custom ones.
     * A picks, B keeps the original; Y there opens it again. */
    if ((m == FREESTYLE && !strcmp(page, "ID_FREESTYLE_TIME_SELECT")) || (m == CHALLENGE && !strcmp(page, "ID_FREESTYLE_CH_SELECT"))) {
        int list[MOST + 1];
        if (picker_list(m, list) > 1 && !QuickStart_Choosing())
            picker_open_now();
    }
    fprintf(stderr, "[CUSTOM] page %s%s\n", page, show ? " (your maps offered)" : "");
    CustomRecords_Log(page);
}

/* ---- loading a track's settings ------------------------------------------ */

/* Run a game function from here: arguments and registers as the game does. */
static uint32_t call_game(void (*function)(void), uint32_t object, const uint32_t *argument)
{
    /* (eax, ecx and so on are macros for the emulated registers here) */
    uint32_t keep_a = g_eax, keep_c = g_ecx, keep_d = g_edx, keep_stack = g_esp, result;
    if (argument) {
        g_esp -= 4;
        MEM32(g_esp) = *argument;
    }
    g_esp -= 4;
    MEM32(g_esp) = 0;               /* return address, never used */
    g_ecx = object;
    function();
    result = g_eax;
    g_eax = keep_a;
    g_ecx = keep_c;
    g_edx = keep_d;
    g_esp = keep_stack;
    return result;
}
/* A settings object read from Setup\Tracks.xml as the files stand now. */
static uint32_t read_settings(void)
{
    uint32_t size = SETTINGS_SIZE;
    uint32_t memory = call_game(sub_0012B267, 0, &size);         /* operator new */
    return memory ? call_game(sub_00095660, memory, NULL) : 0;   /* constructor */
}

/* Settings and file paths move; unlocks (the first 8 bytes) and lap records
 * (0x114 to 0x18C) belong to the player and stay. */
static void put_records(uint32_t live, const uint8_t *from)
{
    uint32_t i;
    for (i = 0; i < SLOTS; i++) {
        uint8_t *to = (uint8_t *)XBOX_PTR(live + 4u + i * RECORD);
        const uint8_t *record = from + i * RECORD;
        memcpy(to + 8, record + 8, 0x114 - 8);
        memcpy(to + 0x18C, record + 0x18C, RECORD - 0x18C);
    }
}

static int track_number(const char *name);

/* Trees and plants have their light painted on, for the track they are from. How much less there is on a map made from it
 * is told by the two records: ambient at +5C and sun at +6C, each blue, green, red (00030400). */
static void light_of_paint(uint32_t live, const char *base)
{
    int slot = track_number(base), k;
    float paint[3];

    VkRenderer_SetTrackPaint(NULL);
    if (slot < 0 || slot >= (int)SLOTS)
        return;
    for (k = 0; k < 3; k++) {
        const uint32_t at = (uint32_t)slot * RECORD + 0x5C + 4u * (2 - (uint32_t)k);
        float now[2], was[2];

        memcpy(&now[0], (const void *)XBOX_PTR(live + 4u + at), 4);
        memcpy(&now[1], (const void *)XBOX_PTR(live + 4u + at + 0x10), 4);
        memcpy(&was[0], original + at, 4);
        memcpy(&was[1], original + at + 0x10, 4);
        paint[k] = (now[0] + 0.6f * now[1]) / (was[0] + 0.6f * was[1]);
        if (!(was[0] >= 0 && was[1] >= 0 && now[0] >= 0 && now[1] >= 0 && was[0] + was[1] > 0.05f))
            return;
        if (paint[k] > 1)
            paint[k] = 1;               /* what is painted is as bright as it gets */
    }
    fprintf(stderr, "[CUSTOM] light on trees: %.2f %.2f %.2f\n", paint[0], paint[1], paint[2]);
    VkRenderer_SetTrackPaint(paint);
}

static uint32_t guest_text(const char *text)
{
    uint32_t size = (uint32_t)strlen(text) + 1;
    uint32_t memory = call_game(sub_0012B267, 0, &size);
    if (memory)
        memcpy((void *)XBOX_PTR(memory), text, size);
    return memory;
}

/* Load a texture by name, as the front end loads its own pictures. */
static uint32_t load_picture(const char *art)
{
    char path[64];
    uint32_t name, keep_a = g_eax, keep_c = g_ecx, keep_d = g_edx, keep_stack = g_esp, result;
    snprintf(path, sizeof path, "FrontEnd\\%s", art);
    name = guest_text(path);
    if (!name || !MEM32(TEXTURES))
        return 0;
    g_esp -= 24;                    /* return address and five arguments */
    MEM32(g_esp) = 0;
    MEM32(g_esp + 4) = name;
    MEM32(g_esp + 8) = 0x8000;
    MEM32(g_esp + 12) = 1;
    MEM32(g_esp + 16) = 0;
    MEM32(g_esp + 20) = 0xFFFFFFFFu;
    g_ecx = MEM32(TEXTURES);
    sub_000ECCA0();
    result = g_eax;
    g_eax = keep_a;
    g_ecx = keep_c;
    g_edx = keep_d;
    g_esp = keep_stack;
    return result;
}

/* A picture list of the game: where it is, how long, and its saved copy. */
static uint32_t picture_list(int which, int *count, uint32_t **own)
{
    *count = which == RACE ? RACE_PICTURE_COUNT : CHALLENGE_PICTURE_COUNT;
    *own = which == RACE ? own_race : own_challenge;
    return which == RACE ? RACE_PICTURES : CHALLENGE_PICTURES;
}

/* Put a custom track's name and picture on the game's own cards, or with
 * NONE put the originals back. */
static void show_card(int wanted)
{
    uint32_t table = MEM32(STRINGS) ? MEM32(MEM32(STRINGS) + 4u) : 0;
    uint32_t small_text, list, *own;
    int place, i, count;
    if (!table)
        return;
    if (wanted == NONE) {
        if (!card_changed)
            return;
        for (place = 0; place < 5; place++)
            for (i = 0; i < 4; i++)
                if (MEM32(table + 4u * (PLACE_LINES[place] + i)) == put_lines[place][i])
                    MEM32(table + 4u * (PLACE_LINES[place] + i)) = own_lines[place][i];
        if (pictured != NONE) {
            list = picture_list(pictured, &count, &own);
            /* all of them still ours, or the game has loaded its own again */
            for (i = 0; i < count && MEM32(list + 4u * i) == put_picture; i++)
                ;
            if (i == count)
                for (i = 0; i < count; i++)
                    MEM32(list + 4u * i) = own[i];
        }
        pictured = NONE;
        card_changed = 0;
        return;
    }
    if (!tracks[wanted].title)
        tracks[wanted].title = guest_text(tracks[wanted].name);
    small_text = guest_text("Custom track");        /* tiny, and rarely */
    for (place = 0; place < 5; place++)
        for (i = 0; i < 4; i++) {
            uint32_t slot = table + 4u * (PLACE_LINES[place] + i);
            own_lines[place][i] = MEM32(slot);
            put_lines[place][i] = i ? small_text : tracks[wanted].title;
            MEM32(slot) = put_lines[place][i];
        }
    card_changed = 1;
    if (tracks[wanted].mode == FREESTYLE)           /* its menus show no picture */
        return;
    if (!tracks[wanted].picture && tracks[wanted].art[0])
        tracks[wanted].picture = load_picture(tracks[wanted].art);
    if (!tracks[wanted].picture)
        return;
    pictured = tracks[wanted].mode;
    put_picture = tracks[wanted].picture;
    list = picture_list(pictured, &count, &own);
    for (i = 0; i < count; i++) {
        own[i] = MEM32(list + 4u * i);
        MEM32(list + 4u * i) = put_picture;
    }
}

/* The chosen map in front of the game, if it has changed. */
static void apply_choice(void)
{
    int m = mode, wanted = m == NONE ? NONE : chosen[m], i;
    uint32_t live;
    if (!track_count || (wanted == applied && !(redo && wanted != NONE)))
        return;
    redo = 0;
    if (left_menus) {
        left_menus = 0;
        for (i = 0; i < track_count; i++)
            tracks[i].picture = 0;          /* load them again when next shown */
    }
    live = MEM32(TRACK_SETTINGS);
    if (!live) {
        if (applied == NONE)
            xbox_set_file_overlay(NULL);
        live = read_settings();
        MEM32(TRACK_SETTINGS) = live;
        if (!live)
            return;
    }
    if (!have_original) {
        memcpy(original, (const void *)XBOX_PTR(live + 4u), sizeof original);
        have_original = 1;
    }
    if (wanted == NONE) {
        xbox_set_file_overlay(NULL);
        put_records(live, original);
        VkRenderer_SetTrackLight(NULL, NULL);
        VkRenderer_SetTrackPaint(NULL);
        VkRenderer_SetTrackLamps(NULL, 0);
        VkRenderer_SetTrackWater(NULL);
        show_card(NONE);
        fprintf(stderr, "[CUSTOM] original tracks\n");
    } else {
        xbox_set_file_overlay(tracks[wanted].files);
        VkRenderer_SetTrackLight(tracks[wanted].light, tracks[wanted].sky);
        VkRenderer_SetTrackLamps((const float (*)[8])tracks[wanted].lamps, tracks[wanted].lamp_count);
        {
            static Water water;
            char path[1100];

            snprintf(path, sizeof path, "%s/water.txt", tracks[wanted].files_name);
            Water_Open(&water, path);
            VkRenderer_SetTrackWater(&water);
        }
        if (!tracks[wanted].settings)
            tracks[wanted].settings = read_settings();
        if (tracks[wanted].settings)
            put_records(live, (const uint8_t *)XBOX_PTR(tracks[wanted].settings + 4u));
        light_of_paint(live, tracks[wanted].base);
        show_card(NONE);            /* from one of yours straight to another */
        show_card(wanted);
        fprintf(stderr, "[CUSTOM] chose '%s' (%s), picture %#x\n", tracks[wanted].name,
                MODE_NAME[tracks[wanted].mode], tracks[wanted].picture);
    }
    applied = wanted;
}

/* The records go with the map (custom_records.c): kept beside the tracks folder,
 * in records\<the map's folder>.txt. */
static void records_follow(void)
{
    char file[1100];
    const char *root;
    if (applied == NONE || !(root = getenv("QPR2_TRACKS"))) {
        CustomRecords_Frame(NULL, NULL);
        return;
    }
    snprintf(file, sizeof file, "%s/../records/%s.txt", root, tracks[applied].folder);
    CustomRecords_Frame(tracks[applied].folder, file);
}

/* Where the best results of a map's challenge are kept: records\<the map's folder>.challenge.txt. */
static int challenge_file(int t, char *out, size_t size)
{
    const char *root = getenv("QPR2_TRACKS");

    if (t == NONE || !tracks[t].challenge || !root)
        return 0;
    snprintf(out, size, "%s/../records", root);
#ifdef _WIN32
    CreateDirectoryA(out, NULL);
#else
    mkdir(out, 0755);
#endif
    snprintf(out, size, "%s/../records/%s.challenge.txt", root, tracks[t].folder);
    return 1;
}

const char *CustomTracks_Folder(void)
{
    return applied == NONE ? NULL : tracks[applied].folder;
}

void CustomTracks_Medal(int medal)
{
    if (applied != NONE && medal > tracks[applied].medal)
        tracks[applied].medal = medal;
}

int CustomTracks_ChallengeFile(char *out, size_t size)
{
    return challenge_file(applied, out, size);
}

void CustomTracks_Frame(void)
{
    if (QuickStart_Choosing()) {
        QuadPlace quads[GAME_QUADS];
        if (Quads_Read(quads) > 0 && quads[0].player)
            QuickStart_Racing();
    }
    apply_choice();
    records_follow();
    refresh_page();
}

/* ---- the Track Select carousel -------------------------------------------- *
 *
 * The Track Select page is page 4 (constructor 0x00036110, init 0x00060D70). Its strip
 * is a carousel (builder 0x00057B40) of 15 items, one per race track: item i is track
 * number i, and its selection callback (0x00061800) stores the carousel's selected
 * item (0x00057E30) in 0x001D8654, the number of the track that will be raced, and
 * fills the card from the 19 settings records (name keys, picture list) at that number.
 *
 * Custom race maps are added after the fifteen:
 *   - the builder's item count is raised (entry hook, see CustomTracks_CarouselCount);
 *   - after the page's loop of 15 (the allocator call that follows it returns to
 *     0x00061582) one item per custom map is added with 0x00057E60 (SelectExtras);
 *   - the selected-item function answers for the callback: a custom item chooses that
 *     map (the card is set up by CustomTracks_Frame as the old LB/RB switch did: name,
 *     picture, settings of all records, files in front of the disc) and the callback
 *     is handed the number of an unlocked original track, so every record it reads
 *     (all of them now describe the custom map) and the number the race loads are valid.
 * The strip's small pictures are cells of one sheet of track outlines (fifteen cells),
 * so a custom item takes the cell of the original track it was made from, unless the
 * map has a strip picture of its own (track.json "icon"), which then replaces the
 * sheet on that item's sprite. */
#define TRACK_ITEMS 15
#define TRACK_NAMES 0x1CCB10u           /* 19 pairs: number, pointer to folder name */
#define PAGE_CAROUSEL 0x150u
#define BACK_FROM_COUNT 0x00060E5Cu     /* the page's call of the carousel builder returns here */
#define BACK_FROM_LOOP 0x00061582u      /* the allocator call after the page's loop of 15 */
#define BACK_FROM_SELECTED 0x00061814u  /* the selection callback asks for the selected item */

uint32_t Vehicles_GuestCall(void (*function)(void), uint32_t self, int count, const uint32_t *args);

static int debug_on(void)
{
    static int on = -1;
    if (on < 0)
        on = getenv("QPR2_TRACKS_DEBUG") != NULL;
    return on;
}

/* The custom race maps, in order: how many, and the track behind item TRACK_ITEMS + k. */
static int race_maps(int *list)
{
    int i, n = 0;
    for (i = 0; i < track_count; i++)
        if (tracks[i].mode == RACE) {
            if (list)
                list[n] = i;
            n++;
        }
    return n;
}

/* Entry hook of 0x00057B40 (its second argument points at the item count). */
void CustomTracks_CarouselCount(void)
{
    int n;
    if (MEM32(g_esp) != BACK_FROM_COUNT || mode != RACE)
        return;
    n = race_maps(NULL);
    if (debug_on())
        fprintf(stderr, "[TRACKS] Track Select carousel: %d items + %d custom\n",
                (int)MEM32(MEM32(g_esp + 8u)), n);
    MEM32(MEM32(g_esp + 8u)) += (uint32_t)n;
}

/* Entry hook of 0x00019100, the matrix copy. The loader of placed objects
 * (0x000311E0) builds an object's matrix from its first stretch number alone,
 * for all three sides, so a Studio ramp made taller or longer did not change in
 * the game. For the Studio's own shapes (names starting "mod_") the second and
 * third rows of the matrix, the object's own height and depth, get theirs; the
 * game draws the object and builds its collision from this matrix. The disc's
 * objects stay as the game has always shown them: many carry uneven numbers
 * (1116 on the original tracks) that it never used.
 * At this point ebx is the record (name +0x20, stretch +0x4C..0x54), esi the
 * object being made (+0x0C its one stretch, which also sizes what it is culled
 * by) and the argument the finished 3x3 matrix. */
void CustomTracks_ObjectStretch(void)
{
    uint32_t record = g_ebx, matrix;
    float stretch[3], size, most = 1.0f;
    int row, i;
    if (MEM32(g_esp) != 0x00031355u || strncmp((const char *)XBOX_PTR(record + 0x20u), "mod_", 4))
        return;
    memcpy(stretch, (const void *)XBOX_PTR(record + 0x4Cu), sizeof stretch);
    if (!(stretch[0] > 0.0f))
        return;
    matrix = ARG(0);
    for (row = 1; row < 3; row++) {
        float k = stretch[row] / stretch[0];
        if (!(k > 0.0f))
            continue;
        if (k > most)
            most = k;
        for (i = 0; i < 3; i++) {
            float value;
            memcpy(&value, (const void *)XBOX_PTR(matrix + 4u * (3u * row + i)), 4);
            value *= k;
            memcpy((void *)XBOX_PTR(matrix + 4u * (3u * row + i)), &value, 4);
        }
    }
    /* the longest side, so that it is not left undrawn while still in view */
    memcpy(&size, (const void *)XBOX_PTR(g_esi + 0x0Cu), 4);
    size *= most;
    memcpy((void *)XBOX_PTR(g_esi + 0x0Cu), &size, 4);
}

/* The game puts a rider back after 5 s further than 15 m outside the driving
 * line's width (sub_000AC190, a timer in seconds at +0x2F8 of its monitor, ecx).
 * A free-roam map is for going anywhere, and its driving line is only the one it
 * was made from, so the timer is emptied before each step of it. Widening the
 * line instead would not do: split screen spreads respawns across that width. */
void CustomTracks_OffRoute(void)
{
    if (applied != NONE && tracks[applied].mode == FREESTYLE)
        MEM32(g_ecx + 0x2F8u) = 0;
}

int CustomTracks_FreeRoam(void)
{
    return applied != NONE && tracks[applied].mode == FREESTYLE;
}

/* The number of the original track a name stands for, or -1. */
static int track_number(const char *name)
{
    int i;
    for (i = 0; i < (int)SLOTS && name[0]; i++)
        if (!strcmp(name, (const char *)XBOX_PTR(MEM32(TRACK_NAMES + 8u * (uint32_t)i + 4u))))
            return (int)MEM32(TRACK_NAMES + 8u * (uint32_t)i);
    return -1;
}

/* A map's own strip picture on its item's sprite, in place of the outline sheet.
 * The game loads by name through its file layer, and a map's folder is only in
 * front of the disc while that map is chosen, so it is put there for the load.
 * The sprite releases the sheet and takes this texture (0x00110D80), and releases
 * it in turn when the page goes, so it is loaded anew on each visit. */
static void own_icon(uint32_t sprite, int t)
{
    static const float whole[4] = { 0.0f, 0.0f, 1.0f, 1.0f };
    uint32_t args[2];
    xbox_set_file_overlay(tracks[t].files);
    args[0] = load_picture(tracks[t].icon);
    xbox_set_file_overlay(applied == NONE ? NULL : tracks[applied].files);
    args[1] = 0;
    if (!args[0])
        return;                 /* the base track's outline stays */
    Vehicles_GuestCall(sub_00110D80, sprite, 2, args);
    memcpy((void *)XBOX_PTR(sprite + 0x30u), whole, sizeof whole);
}

/* Called from the allocator's entry hook at BACK_FROM_LOOP (the page is g_esi). */
void CustomTracks_SelectExtras(void)
{
    uint32_t page = g_esi, carousel = MEM32(page + PAGE_CAROUSEL), saved_esp = g_esp, items;
    int list[MOST], n, k;
    if (mode != RACE || !carousel || (n = race_maps(list)) == 0)
        return;
    for (k = 0; k < n; k++) {
        uint32_t args[2], index = TRACK_ITEMS + (uint32_t)k;
        g_esp -= 8u;                        /* 0x00057E60 takes pointers to the index and the flag */
        MEM32(g_esp) = index;
        MEM32(g_esp + 4u) = 1;              /* unlocked */
        args[0] = g_esp;
        args[1] = g_esp + 4u;
        Vehicles_GuestCall(sub_00057E60, carousel, 2, args);
        g_esp = saved_esp;
    }
    /* the strip cell (four floats at +0x30 of the item's sprite, +0x70 of the item) */
    items = MEM32(carousel + 0xB8u);
    for (k = 0; k < n; k++) {
        int base = track_number(tracks[list[k]].base);
        uint32_t from, to, c;
        if (base < 0 || base >= TRACK_ITEMS)
            base = 0;
        from = MEM32(MEM32(items + 4u * (uint32_t)base) + 0x70u);
        to = MEM32(MEM32(items + 4u * (uint32_t)(TRACK_ITEMS + k)) + 0x70u);
        if (!from || !to)
            continue;
        for (c = 0x30u; c < 0x40u; c += 4u)
            MEM32(to + c) = MEM32(from + c);
        if (tracks[list[k]].icon[0])
            own_icon(to, list[k]);
    }
    fprintf(stderr, "[TRACKS] Track Select page %08X: %d custom maps in the carousel\n", page, n);
}

/* 0x00057E30, the selected item of a carousel (ecx), a plain `ret`. Written here so
 * the Track Select page's callback can be answered (see above); every other caller
 * gets the game's own answer. */
void decomp_00057E30(void)
{
    uint32_t self = g_ecx, selected;
    if (MEM32(self + 0xB4u) == 2) {
        int32_t half = (int32_t)MEM32(self + 0xC4u) / 2;
        selected = half ? (uint32_t)((int32_t)MEM32(self + 0xCCu) % half) : 0;
    } else {
        selected = MEM32(self + 0xCCu);
    }
    if (MEM32(g_esp) == BACK_FROM_SELECTED && mode == RACE && track_count) {
        int list[MOST], n = race_maps(list), want = NONE, number = (int)selected, k;
        for (k = 0; k < n && QuickStart_Choosing(); k++)
            if (list[k] == picked)
                selected = TRACK_ITEMS + (uint32_t)k;   /* the Studio's map, wherever the strip stands */
        if (selected >= TRACK_ITEMS && (int)(selected - TRACK_ITEMS) < n) {
            uint32_t flags = MEM32(self + 0xC0u), i;
            int base;
            want = list[selected - TRACK_ITEMS];
            base = track_number(tracks[want].base);
            /* The number the callback gets: the map's base track when that one is open (a
             * map without a picture of its own then shows the base's), else the first open one. */
            if (base >= 0 && base < TRACK_ITEMS && MEM32(flags + 4u * (uint32_t)base)) {
                number = base;
            } else {
                for (i = 0; i < TRACK_ITEMS && !MEM32(flags + 4u * i); i++)
                    ;
                number = i < TRACK_ITEMS ? (int)i : 0;
            }
        }
        if (debug_on())
            fprintf(stderr, "[TRACKS] selected item %u -> %s, track number %d\n", selected,
                    want == NONE ? "original" : tracks[want].name, number);
        chosen[RACE] = want;
        CustomTracks_Frame();               /* the cards the callback is about to read */
        selected = (uint32_t)number;
    }
    g_eax = selected;
    g_esp += 4u;
}

/* ---- start ---------------------------------------------------------------- */

/* The value of "key": "value" in the editor's small json file. */
/* The number after "key": in the editor's small json file, or the fallback. */
static float json_number(const char *json, const char *key, float fallback)
{
    char quoted[32];
    const char *at;
    snprintf(quoted, sizeof quoted, "\"%s\"", key);
    at = strstr(json, quoted);
    if (!at || !(at = strchr(at + strlen(quoted), ':')))
        return fallback;
    return (float)atof(at + 1);
}

static int json_value(const char *json, const char *key, char *out, size_t size)
{
    char quoted[32];
    const char *at;
    size_t n = 0;
    snprintf(quoted, sizeof quoted, "\"%s\"", key);
    at = strstr(json, quoted);
    if (!at || !(at = strchr(at + strlen(quoted), ':')) || !(at = strchr(at, '"')))
        return 0;
    for (at++; *at && *at != '"' && n + 1 < size; at++)
        out[n++] = *at;
    out[n] = 0;
    return n > 0;
}

/* One folder under QPR2_TRACKS: a track if it has a track.json we understand. */
static void add_track(const char *folder, const char *name)
{
    char path[1024], json[16384], kind[16];
    FILE *file;
    size_t length;
    int m;

    if (track_count == MOST || name[0] == '.')
        return;
    snprintf(path, sizeof path, "%s/%s/track.json", folder, name);
    snprintf(tracks[track_count].folder, sizeof tracks[track_count].folder, "%s", name);
    file = fopen(path, "rb");
    if (!file)
        return;
    length = fread(json, 1, sizeof json - 1, file);
    fclose(file);
    json[length] = 0;
    if (!json_value(json, "name", tracks[track_count].name, sizeof tracks[0].name) ||
        !json_value(json, "mode", kind, sizeof kind))
        return;
    for (m = 0; m < MODES && strcmp(kind, MODE_NAME[m]); m++)
        ;
    if (m == MODES)
        return;
    tracks[track_count].mode = m;
    if (!json_value(json, "picture", tracks[track_count].art, sizeof tracks[0].art))
        tracks[track_count].art[0] = 0;
    if (!json_value(json, "icon", tracks[track_count].icon, sizeof tracks[0].icon))
        tracks[track_count].icon[0] = 0;
    if (!json_value(json, "base", tracks[track_count].base, sizeof tracks[0].base))
        tracks[track_count].base[0] = 0;
    if (!json_value(json, "author", tracks[track_count].author, sizeof tracks[0].author))
        tracks[track_count].author[0] = 0;
    if (!json_value(json, "about", tracks[track_count].about, sizeof tracks[0].about))
        tracks[track_count].about[0] = 0;
    tracks[track_count].light[0] = tracks[track_count].light[1] = tracks[track_count].light[2] = 1.0f;
    tracks[track_count].sky[0] = tracks[track_count].sky[1] = tracks[track_count].sky[2] = 1.0f;
    {   /* "lighting": {"tint": "#rrggbb", "brightness": n, "skyTint": "#rrggbb"} */
        char tint[16];
        unsigned rgb;

        if (strstr(json, "\"lighting\"") && json_value(json, "tint", tint, sizeof tint) &&
            tint[0] == '#' && sscanf(tint + 1, "%6x", &rgb) == 1) {
            float bright = json_number(json, "brightness", 1.0f);

            if (bright < 0.0f || bright > 3.0f)
                bright = 1.0f;
            tracks[track_count].light[0] = (float)((rgb >> 16) & 255) / 255.0f * bright;
            tracks[track_count].light[1] = (float)((rgb >> 8) & 255) / 255.0f * bright;
            tracks[track_count].light[2] = (float)(rgb & 255) / 255.0f * bright;
        }
        if (json_value(json, "skyTint", tint, sizeof tint) && tint[0] == '#' && sscanf(tint + 1, "%6x", &rgb) == 1) {
            tracks[track_count].sky[0] = (float)((rgb >> 16) & 255) / 255.0f;
            tracks[track_count].sky[1] = (float)((rgb >> 8) & 255) / 255.0f;
            tracks[track_count].sky[2] = (float)(rgb & 255) / 255.0f;
        }
    }
    tracks[track_count].lamp_count = 0;
    {   /* "lights": [{"x": n, "y": n, "z": n, "color": "#rrggbb", "radius": m, "intensity": n}, ...] */
        const char *at = strstr(json, "\"lights\"");

        if (at && (at = strchr(at, '[')))
            while (tracks[track_count].lamp_count < TRACK_LAMPS && (at = strchr(at, '{'))) {
                const char *end = strchr(at, '}');
                char one[256], tint[16];
                unsigned rgb = 0xFFFFFF;
                float radius, bright, *lamp = tracks[track_count].lamps[tracks[track_count].lamp_count];

                if (!end || (size_t)(end - at) >= sizeof one)
                    break;
                memcpy(one, at, (size_t)(end - at));
                one[end - at] = 0;
                at = end;
                radius = json_number(one, "radius", 20.0f);
                bright = json_number(one, "intensity", 1.0f);
                if (radius < 1.0f || radius > 200.0f || bright < 0.0f || bright > 8.0f)
                    continue;
                if (json_value(one, "color", tint, sizeof tint) && tint[0] == '#')
                    sscanf(tint + 1, "%6x", &rgb);
                lamp[0] = json_number(one, "x", 0.0f);
                lamp[1] = json_number(one, "y", 0.0f);
                lamp[2] = json_number(one, "z", 0.0f);
                lamp[3] = radius;
                lamp[4] = (float)((rgb >> 16) & 255) / 255.0f * bright;
                lamp[5] = (float)((rgb >> 8) & 255) / 255.0f * bright;
                lamp[6] = (float)(rgb & 255) / 255.0f * bright;
                lamp[7] = 0.0f;
                tracks[track_count].lamp_count++;
            }
    }
    snprintf(tracks[track_count].files_name, sizeof tracks[0].files_name, "%s/%s/files", folder, name);
#ifdef _WIN32
    snprintf(path, sizeof path, "%s\\%s\\files", folder, name);
    MultiByteToWideChar(CP_ACP, 0, path, -1, tracks[track_count].files, MAX_PATH);
#else
    snprintf(tracks[track_count].files, MAX_PATH, "%s/%s/files", folder, name);
#endif
    {
        static Challenge read;

        snprintf(path, sizeof path, "%s/challenge.txt", tracks[track_count].files_name);
        tracks[track_count].challenge = m == FREESTYLE && Challenge_Read(&read, path) ? read.type : 0;
        tracks[track_count].seconds = read.time;
        tracks[track_count].medal = 0;
        if (tracks[track_count].challenge && challenge_file(track_count, path, sizeof path)) {
            Best best[CHALLENGE_BEST];
            int n = Challenge_ReadBest(path, best);

            while (n--)
                if (best[n].medal > tracks[track_count].medal)
                    tracks[track_count].medal = best[n].medal;
        }
        if (m == FREESTYLE)
            Prizes_AddMap(tracks[track_count].folder, tracks[track_count].name,
                          tracks[track_count].challenge ? &read : NULL, tracks[track_count].medal);
    }
    fprintf(stderr, "[CUSTOM] found '%s' (%s%s)\n", tracks[track_count].name, MODE_NAME[m], tracks[track_count].challenge ? ", a challenge" : "");
    track_count++;
}

void VehiclePose_Init(void);
void MusicFiles_Init(void);

void CustomTracks_Init(void)
{
    const char *folder = getenv("QPR2_TRACKS");

    VehiclePose_Init();     /* per-vehicle rider poses (vehicle_pose.c) */
    MusicFiles_Init();      /* songs from .ogg, .mp3 and .flac files (music_files.c) */

    if (!folder || !*folder)
        goto chosen_vehicle;
#ifdef _WIN32
    {
        WIN32_FIND_DATAA found;
        char pattern[MAX_PATH];
        HANDLE search;

        snprintf(pattern, sizeof pattern, "%s\\*", folder);
        search = FindFirstFileA(pattern, &found);
        if (search == INVALID_HANDLE_VALUE)
            goto chosen_vehicle;
        do
            if (found.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY)
                add_track(folder, found.cFileName);
        while (FindNextFileA(search, &found));
        FindClose(search);
    }
#else
    {
        struct dirent **found;
        int i, count = scandir(folder, &found, NULL, alphasort);    /* as Windows lists them */

        for (i = 0; i < count; i++) {
            add_track(folder, found[i]->d_name);
            free(found[i]);
        }
        if (count >= 0)
            free(found);
    }
#endif
chosen_vehicle:
    if (!track_count && !vehicle_wanted())
        return;
    {   /* QPR2_TRACK_PICK=<folder name>: the map editor's Test in game starts with that one chosen */
        const char *pick = getenv("QPR2_TRACK_PICK");
        int i;

        for (i = 0; pick && *pick && i < track_count; i++)
            if (!strcmp(tracks[i].folder, pick)) {
                chosen[tracks[i].mode] = picked = i;
                fprintf(stderr, "[CUSTOM] starting with '%s' chosen\n", tracks[i].name);
                break;
            }
        /* QPR2_TRACK_GO=1: and straight into it */
        pick = getenv("QPR2_TRACK_GO");
        i = picked != NONE && pick && *pick == '1';
        /* QPR2_VEHICLE_PICK=<name>: with that vehicle, in a race on the game's own first track if no map is named */
        QuickStart_Init(i ? MODE_NAME[tracks[picked].mode] : vehicle_wanted() ? "race" : NULL,
                        vehicle_wanted() ? vehicle_wanted() : i ? tracks[picked].name : NULL,
                        getenv("QPR2_MENU_WAYS"));
    }
    usb_gamepad_set_filter(watch_pad);
#ifdef _WIN32
    CloseHandle(CreateThread(NULL, 0, banner_thread, NULL, 0, NULL));
#endif
}
