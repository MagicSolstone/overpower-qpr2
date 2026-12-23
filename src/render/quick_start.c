/* Straight into a map (see quick_start.h).
 *
 * The game is not told to start a race: the menus set up more than we know of (profile,
 * rider, vehicle, rules), so it goes through them, as a player does, behind a cover.
 *
 *   before the main menu   Start, as often as it takes (films, title)
 *   the main menu, up to   the buttons that led to this mode the last time the player chose
 *   the choice of a mode   it. Which one is lit does not matter: A is pressed and the message
 *                          that names the button is changed (0x000BCBD0, menu_gfx.c)
 *   after that             A: the rider, vehicle and so on the game remembers
 *
 * The first time for a mode there is no way to follow, so the player chooses it and it is
 * written down. Nothing is pressed that is not known: on any other page it waits, then
 * leaves the menus to the player. B does that at any time. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "options_menu.h"
#include "quick_start.h"

#define PAD_DIGITAL 2
#define PAD_A 4
#define PAD_B 5
#define DPAD_START 0x10

#define SETTLE 600u             /* ms: a page slides in before it is pressed */
#define AGAIN 1000u             /* ms between presses on one page */
#define HOLD 120u
#define PRESSES 6               /* on one page */
#define TO_MENU 90000u          /* ms: give up when nothing new came for so long */
#define STUCK 9000u
#define LOADING 45000u

enum { OFF, TO_THE_MENU, IN_THE_MENU, YOURS, CHOSEN };
enum { WAYS = 3, STEPS = 6, TEXT = 48 };

typedef struct { char page[TEXT], button[TEXT]; } Step;
typedef struct { Step step[STEPS]; int count; } Way;

static const struct { const char *kind, *machine, *label; } MODE[WAYS] = {
    { "race", "SingleRaceSM", "RACE" },
    { "freestyle", "OpenFreestyleSM", "FREESTYLE" },
    { "challenge", "FreestyleChalSM", "CHALLENGE" },
};

static Way s_way[WAYS], s_walked;       /* known; and since the main menu */
static int s_wanted = -1, s_walking;
static char s_file[1024], s_map[32], s_page[TEXT];
/* the game's thread, the controller's and the drawing one all look at these */
static volatile int s_state, s_new_page, s_known;       /* s_known: a press on this page is wanted */

static void state(int next, const char *why)
{
    if (next != s_state)
        fprintf(stderr, "[QUICK] %s\n", why);
    s_state = next;
}

static void copy_text(char *out, const char *from)
{
    int i;

    for (i = 0; from[i] && i < TEXT - 1; i++)
        out[i] = from[i] > ' ' && from[i] < 127 ? from[i] : '_';
    out[i] = 0;
}

static void read_ways(void)
{
    char kind[TEXT], page[TEXT], button[TEXT];
    FILE *file = s_file[0] ? fopen(s_file, "r") : NULL;
    int m;

    if (!file)
        return;
    while (fscanf(file, "%47s %47s %47s", kind, page, button) == 3)
        for (m = 0; m < WAYS; m++)
            if (!strcmp(kind, MODE[m].kind) && s_way[m].count < STEPS) {
                strcpy(s_way[m].step[s_way[m].count].page, page);
                strcpy(s_way[m].step[s_way[m].count++].button, button);
            }
    fclose(file);
}

static void write_ways(void)
{
    FILE *file = s_file[0] ? fopen(s_file, "w") : NULL;
    int m, i;

    if (!file)
        return;
    for (m = 0; m < WAYS; m++)
        for (i = 0; i < s_way[m].count; i++)
            fprintf(file, "%s %s %s\n", MODE[m].kind, s_way[m].step[i].page, s_way[m].step[i].button);
    fclose(file);
}

/* The button to press on this page for the wanted mode. */
static const char *known(void)
{
    int i;

    for (i = 0; s_wanted >= 0 && i < s_way[s_wanted].count; i++)
        if (!strcmp(s_way[s_wanted].step[i].page, s_page))
            return s_way[s_wanted].step[i].button;
    return NULL;
}

void QuickStart_Init(const char *kind, const char *map, const char *file)
{
    int m;

    memset(s_way, 0, sizeof s_way);
    memset(&s_walked, 0, sizeof s_walked);
    s_wanted = -1;
    s_walking = s_state = s_new_page = s_known = 0;
    s_page[0] = 0;
    snprintf(s_file, sizeof s_file, "%s", file ? file : "");
    snprintf(s_map, sizeof s_map, "%s", map ? map : "");
    read_ways();
    for (m = 0; kind && m < WAYS; m++)
        if (!strcmp(kind, MODE[m].kind))
            s_wanted = m;
    if (s_wanted >= 0)
        state(TO_THE_MENU, "on the way to the map; B stops it");
}

int QuickStart_Choosing(void)
{
    return s_state == CHOSEN;
}

void QuickStart_Page(const char *page)
{
    copy_text(s_page, page);
    if (!strcmp(page, "ID_MAINMENUPAGE")) {
        s_walking = 1;
        s_walked.count = 0;
        if (s_state == TO_THE_MENU || s_state == YOURS) {
            if (known())
                state(IN_THE_MENU, "main menu");
            else
                state(YOURS, "the way to this mode is not known yet: choose it once");
        } else if (s_state == CHOSEN || s_state == IN_THE_MENU) {
            state(OFF, "back at the main menu: stopped");
        }
    }
    s_known = s_state == CHOSEN
              ? strcmp(page, "ID_CREATEPROFILE_PAGE") && strcmp(page, "ID_NAMEPROFILE_PAGE")
              : s_state == IN_THE_MENU ? known() != NULL : 0;
    s_new_page++;
}

void QuickStart_Mode(const char *name)
{
    int m;

    for (m = 0; m < WAYS && strcmp(name, MODE[m].machine); m++)
        ;
    if (m == WAYS)
        return;
    if (s_walking && s_state != IN_THE_MENU) {          /* the player's own choice */
        if (!s_walked.count)
            fprintf(stderr, "[QUICK] no button was seen on the way to %s\n", MODE[m].kind);
        else if (memcmp(&s_way[m], &s_walked, sizeof s_walked)) {
            s_way[m] = s_walked;
            write_ways();
            fprintf(stderr, "[QUICK] the way to %s is written down\n", MODE[m].kind);
        }
    }
    s_walking = 0;
    if (m == s_wanted && (s_state == IN_THE_MENU || s_state == YOURS)) {
        state(CHOSEN, "mode chosen");
        s_known = 1;
        s_new_page++;
    } else if (s_state == YOURS) {
        state(OFF, "another mode was chosen: stopped");
    }
}

const char *QuickStart_Pressed(const char *button)
{
    Step *step;
    int i;

    /* Also once the mode is chosen, while the main menu is still there (a slow computer): the next press would be for
     * whichever button is lit, and choose another mode. */
    if (s_state == IN_THE_MENU || (s_state == CHOSEN && known())) {
        const char *instead = known();

        fprintf(stderr, "[QUICK] %s: %s, not %s\n", s_page, instead ? instead : "?", button);
        return instead;
    }
    if (!s_walking || !button[0])
        return NULL;
    for (i = 0; i < s_walked.count && strcmp(s_walked.step[i].page, s_page); i++)
        ;                                       /* been here before: B came between */
    if (i == STEPS)
        return NULL;
    memset(&s_walked.step[i], 0, sizeof(Step) * (size_t)(STEPS - i));
    step = &s_walked.step[i];
    strcpy(step->page, s_page);
    copy_text(step->button, button);
    s_walked.count = i + 1;
    return NULL;
}

void QuickStart_Racing(void)
{
    if (s_state == CHOSEN)
        state(OFF, "there");
}

void QuickStart_Pad(uint8_t *report, uint32_t now)
{
    static uint32_t since, next, until;
    static int seen = -1, presses, held, letting_go;
    int s = s_state, page = s_new_page;

    if (letting_go) {           /* the B that stopped it is not the menu's */
        if (report[PAD_B] > 64)
            report[PAD_B] = 0;
        else
            letting_go = 0;
    }
    if (s == OFF || s == YOURS) {
        seen = -1;
        return;
    }
    if (report[PAD_B] > 64) {
        letting_go = 1;
        report[PAD_B] = 0;
        state(OFF, "stopped by the player");
        return;
    }
    memset(report + PAD_DIGITAL, 0, 8);
    if (page != seen) {
        seen = page;
        since = now;
        next = now + SETTLE;
        presses = held = 0;
    }
    if (held) {
        if ((int32_t)(now - until) >= 0)
            held = 0;
    } else if ((int32_t)(now - next) >= 0 && (s == TO_THE_MENU || (s_known && presses < PRESSES))) {
        held = 1;
        presses++;
        until = now + HOLD;
        next = now + AGAIN;
    }
    if (held && s == TO_THE_MENU && strcmp(s_page, "ID_PROFILE_SELECTION_PAGE"))
        report[PAD_DIGITAL] |= DPAD_START;
    else if (held)
        report[PAD_A] = 255;
    if (s == TO_THE_MENU && (!strcmp(s_page, "ID_CREATEPROFILE_PAGE") || !strcmp(s_page, "ID_NAMEPROFILE_PAGE"))) {
        state(YOURS, "a profile is to be made: that is for the player");
    } else if (now - since > (s == TO_THE_MENU ? TO_MENU : s == CHOSEN ? LOADING : STUCK)) {
        if (s == IN_THE_MENU) {                 /* not the way (any more): learn it again */
            s_way[s_wanted].count = 0;
            write_ways();
        }
        state(OFF, "nothing happens: the menus are yours");
    }
}

int QuickStart_Panel(uint32_t *pixels, uint32_t room, uint32_t *width, uint32_t *height, float *place)
{
    const uint32_t BACK = 0xFF101822, TEXT_COLOUR = 0xFFEAF0F6, PICK = 0xFFFFC040, DIM = 0xFF8A93A0;
    int s = s_state, w = 320, h = s == YOURS ? 34 : 200, i;
    char line[64];

    if (s == OFF || room < (uint32_t)(w * h))
        return 0;
    for (i = 0; i < w * h; i++)
        pixels[i] = BACK;
    if (s == YOURS) {
        Overlay_Rect(pixels, w, h, 0, 0, w, 2, PICK);
        if (s_way[s_wanted].count)
            snprintf(line, sizeof line, "MAKE YOUR PROFILE FIRST");
        else
            snprintf(line, sizeof line, "CHOOSE %s THIS ONCE", MODE[s_wanted].label);
        Overlay_Text(pixels, w, h, 8, 6, line, PICK, 1);
        Overlay_Text(pixels, w, h, 8, 20, "THE REST GOES BY ITSELF", TEXT_COLOUR, 1);
        place[0] = 0.18f;
        place[1] = 0.02f;
        place[2] = 0.64f;
        place[3] = 0.64f * (4.0f / 3.0f) * (float)h / (float)w;
    } else {
        snprintf(line, sizeof line, "%.22s", s_map);
        Overlay_Text(pixels, w, h, 24, 78, getenv("QPR2_VEHICLE_PICK") ? "OPENING YOUR VEHICLE" : getenv("QPR2_RIDER_PICK") ? "OPENING YOUR RIDER" : "OPENING YOUR MAP", DIM, 1);
        Overlay_Text(pixels, w, h, 24, 92, line, PICK, 2);
        Overlay_Text(pixels, w, h, 24, 180, "B: STOP, AND SHOW THE MENUS", DIM, 1);
        place[0] = place[1] = 0;
        place[2] = place[3] = 1;
    }
    *width = (uint32_t)w;
    *height = (uint32_t)h;
    return 1;
}
