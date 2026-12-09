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

/* from the runtime */
#ifdef _WIN32
typedef wchar_t HostPath;
#else
typedef char HostPath;
#endif
void xbox_set_file_overlay(const HostPath *folder);
void usb_gamepad_set_filter(void (*filter)(int pad, uint8_t *report));

/* The game's track settings: 19 records of 700 bytes after a 4-byte header. */
#define TRACK_SETTINGS 0x1D9BA8u        /* pointer to them, 0 until first use */
#define SLOTS 19u
#define RECORD 700u
#define SETTINGS_SIZE (4u + SLOTS * RECORD)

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
    int mode;
    HostPath files[MAX_PATH];
    uint32_t settings;          /* the game's own settings object for it */
    char art[40];               /* its picture's file name, or empty */
    uint32_t title, picture;    /* guest copy of the name, loaded texture */
} tracks[MOST];
static int track_count;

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
static volatile LONG showing;           /* the banner is up */
static volatile LONG final_page;        /* confirming here starts the game */
static int applied = NONE;
static volatile LONG redo;              /* a menu page was made: set the card again */
static volatile LONG left_menus;        /* a game was started: our pictures are gone */

/* ---- the banner ---------------------------------------------------------- */

static void banner_text(char *out, size_t size)
{
    int m = mode, c, i, total = 0, place = 0;
    out[0] = 0;
    if (!showing || m == NONE)
        return;
    c = chosen[m];
    for (i = 0; i < track_count; i++) {
        if (tracks[i].mode != m)
            continue;
        total++;
        if (i == c)
            place = total;
    }
    if (!total)
        return;
    if (c == NONE)
        snprintf(out, size, "ORIGINAL %s\nLB / RB: switch to your own (%d)",
                 m == RACE ? "TRACKS" : "MAP", total);
    else
        snprintf(out, size, "CUSTOM: %s  (%d of %d)\n%s", tracks[c].name, place, total,
                 m == RACE ? "Any track you pick loads this one.  LB / RB: change"
                           : "LB / RB: change");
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

/* ---- the controller ------------------------------------------------------ */

static void step(int direction)
{
    int m = mode, i, list[MOST + 1], count = 0, at = 0;
    list[count++] = NONE;
    for (i = 0; i < track_count; i++) {
        if (tracks[i].mode != m)
            continue;
        if (i == chosen[m])
            at = count;
        list[count++] = i;
    }
    if (count > 1)
        chosen[m] = list[(at + direction + count) % count];
}

/* The track cards are only redrawn when the selection moves, so after a switch
 * the d-pad is tapped right and then left again. */
#define PAD_DIGITAL 2
#define DPAD_LEFT 0x04
#define DPAD_RIGHT 0x08

static void watch_pad(int pad, uint8_t *report)
{
    static uint8_t before[4][3];
    static DWORD switched[4];
    uint8_t lb, rb, a;
    if (pad < 0 || pad > 3)
        return;
    Options_WatchPad(pad, report);      /* may take the buttons (options_menu.c) */
    if (switched[pad]) {
        DWORD since = GetTickCount() - switched[pad];
        if (since >= 120 && since < 240)
            report[PAD_DIGITAL] |= DPAD_RIGHT;
        else if (since >= 400 && since < 520)
            report[PAD_DIGITAL] |= DPAD_LEFT;
        else if (since >= 520)
            switched[pad] = 0;
    }
    lb = report[PAD_LB] > 64;
    rb = report[PAD_RB] > 64;
    a = report[PAD_A] > 64;
    if (showing && mode != NONE) {
        if (lb && !before[pad][0])
            step(-1);
        if (rb && !before[pad][1])
            step(1);
        if (final_page && mode != FREESTYLE &&
            ((lb && !before[pad][0]) || (rb && !before[pad][1])))
            switched[pad] = GetTickCount() | 1;
        report[PAD_LB] = report[PAD_RB] = 0;     /* ours while the banner is up */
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
    if (!track_count)
        return;
    name = text_at(ARG(0));         /* most calls here pass no name */
    for (i = 0; name[0] && i < (int)(sizeof MODES_SEEN / sizeof MODES_SEEN[0]); i++) {
        if (!strcmp(name, MODES_SEEN[i].name)) {
            mode = MODES_SEEN[i].mode;
            showing = 0;
            fprintf(stderr, "[CUSTOM] mode %s\n", name);
        }
    }
}

void CustomTracks_Page(void)
{
    const char *page;
    int m, show = 0, last = 0;
    if (!track_count)
        return;
    page = text_at(ARG(1));
    if (!strcmp(page, "ID_MAINMENUPAGE"))
        mode = NONE;
    m = mode;
    if (m == RACE) {
        show = last = !strcmp(page, "ID_TRACK_SELECT_PAGE");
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
    showing = show;
    if (show)
        redo = 1;
    fprintf(stderr, "[CUSTOM] page %s%s\n", page, show ? " (switch shown)" : "");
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

void CustomTracks_Frame(void)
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
        show_card(NONE);
        fprintf(stderr, "[CUSTOM] original tracks\n");
    } else {
        xbox_set_file_overlay(tracks[wanted].files);
        if (!tracks[wanted].settings)
            tracks[wanted].settings = read_settings();
        if (tracks[wanted].settings)
            put_records(live, (const uint8_t *)XBOX_PTR(tracks[wanted].settings + 4u));
        show_card(NONE);            /* from one of yours straight to another */
        show_card(wanted);
        fprintf(stderr, "[CUSTOM] chose '%s' (%s), picture %#x\n", tracks[wanted].name,
                MODE_NAME[tracks[wanted].mode], tracks[wanted].picture);
    }
    applied = wanted;
}

/* ---- start ---------------------------------------------------------------- */

/* The value of "key": "value" in the editor's small json file. */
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
    char path[1024], json[1024], kind[16];
    FILE *file;
    size_t length;
    int m;

    if (track_count == MOST || name[0] == '.')
        return;
    snprintf(path, sizeof path, "%s/%s/track.json", folder, name);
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
#ifdef _WIN32
    snprintf(path, sizeof path, "%s\\%s\\files", folder, name);
    MultiByteToWideChar(CP_ACP, 0, path, -1, tracks[track_count].files, MAX_PATH);
#else
    snprintf(tracks[track_count].files, MAX_PATH, "%s/%s/files", folder, name);
#endif
    fprintf(stderr, "[CUSTOM] found '%s' (%s)\n", tracks[track_count].name, MODE_NAME[m]);
    track_count++;
}

void CustomTracks_Init(void)
{
    const char *folder = getenv("QPR2_TRACKS");

    if (!folder || !*folder)
        return;
#ifdef _WIN32
    {
        WIN32_FIND_DATAA found;
        char pattern[MAX_PATH];
        HANDLE search;

        snprintf(pattern, sizeof pattern, "%s\\*", folder);
        search = FindFirstFileA(pattern, &found);
        if (search == INVALID_HANDLE_VALUE)
            return;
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
    if (!track_count)
        return;
    usb_gamepad_set_filter(watch_pad);
#ifdef _WIN32
    CloseHandle(CreateThread(NULL, 0, banner_thread, NULL, 0, NULL));
#endif
}
