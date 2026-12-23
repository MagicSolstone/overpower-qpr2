/* quick_start.c against a stand-in for the game's menus. Built and run by tools/test_quick_start.py. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "../src/render/quick_start.h"

int Overlay_Text(uint32_t *p, int w, int h, int x, int y, const char *s, uint32_t c, int k) { return 0; }
void Overlay_Rect(uint32_t *p, int w, int h, int x, int y, int rw, int rh, uint32_t c) { }

typedef struct { const char *button, *to, *machine; } Row;
typedef struct { const char *name; Row row[6]; int lit; } Page;
static Page PAGE[] = {
    { "TITLE", { { "", "ID_MAINMENUPAGE" } } },
    { "ID_PROFILE_SELECTION_PAGE", { { "P1", "ID_MAINMENUPAGE" } } },
    { "ID_NAMEPROFILE_PAGE", { { "OK", "ID_MAINMENUPAGE" } } },
    { "ID_MAINMENUPAGE", { { "CAREER", "CAREERPAGE", "CareerSM" }, { "ARCADE", "ID_ARCADE" }, { "OPTIONS", "ID_OPTIONSPAGE" } } },
    { "ID_ARCADE", { { "TIME", "ID_RIDER_SELECT_PAGE", "TimeTrialSM" }, { "SINGLE", "ID_RIDER_SELECT_PAGE", "SingleRaceSM" },
                     { "FREE", "ID_FREESTYLE_TIME_SELECT", "OpenFreestyleSM" } } },
    { "CAREERPAGE", { { "NEW", "TITLE" } } },
    { "ID_OPTIONSPAGE", { { "SOUND", "TITLE" } } },
    { "ID_FREESTYLE_TIME_SELECT", { { "T5", "ID_RIDER_SELECT_PAGE" } } },
    { "ID_RIDER_SELECT_PAGE", { { "R", "ID_ATV_SELECT" } } },
    { "ID_ATV_SELECT", { { "V", "ID_TRACK_SELECT_PAGE" } } },
    { "ID_TRACK_SELECT_PAGE", { { "T", "RACE" } } },
};
#define PAGES ((int)(sizeof PAGE / sizeof PAGE[0]))
static int at, wrong, dead;             /* dead: this page takes no press */
static unsigned now, came;
static char race[32];
static unsigned slow, leaving;            /* a slow computer: a page is still there, and takes presses, so long after a mode is chosen */
static const char *leaving_to;

static void go(const char *to)
{
    for (at = 0; at < PAGES && strcmp(PAGE[at].name, to); at++)
        ;
    came = now;
    if (at < PAGES)
        QuickStart_Page(PAGE[at].name);
}

static void press(int row)              /* the game: A on what is lit */
{
    const char *button = PAGE[at].row[row].button, *instead = QuickStart_Pressed(button);
    int i;

    if (instead)
        for (row = 0, i = 0; i < 6 && PAGE[at].row[i].button; i++)
            if (!strcmp(PAGE[at].row[i].button, instead))
                row = i;
    if (!strcmp(PAGE[at].name, "CAREERPAGE") || !strcmp(PAGE[at].name, "ID_OPTIONSPAGE"))
        wrong++;
    if (PAGE[at].row[row].machine) {
        strcpy(race, PAGE[at].row[row].machine);
        QuickStart_Mode(race);
        if (slow) {
            leaving = leaving ? leaving : now + slow;
            leaving_to = PAGE[at].row[row].to;
            return;
        }
    }
    if (strcmp(PAGE[at].name, dead ? "ID_ARCADE" : "-"))
        go(PAGE[at].row[row].to);
}

/* Runs until a race, or `limit` ms. Returns the ms it took, or -1. The pad's own buttons are `mine`. */
static int run(unsigned limit, int mine)
{
    unsigned start = now;
    int was_a = 1, was_start = 1;

    while (now - start < limit) {
        uint8_t report[20] = { 0 };
        int a, st;

        now += 8;
        if (leaving && now >= leaving) {
            leaving = 0;
            go(leaving_to);
        }
        if (mine)
            report[mine] = 255;
        QuickStart_Pad(report, now);
        a = report[4] > 64;
        st = report[2] & 0x10;
        if (at < PAGES && now - came > 450) {           /* it slides in */
            if (a && !was_a && at)
                press(PAGE[at].lit);
            else if (st && !was_start && !at)
                go(PAGE[0].row[0].to);
        }
        was_a = a;
        was_start = st;
        if (at == PAGES) {
            if (now - came > 3000) {                    /* loading */
                QuickStart_Racing();
                return (int)(now - start);
            }
        }
    }
    return -1;
}

#define CHECK(what, ok) do { int good = (ok); printf("%s %s\n", good ? "ok  " : "BAD ", what); bad |= !good; } while (0)

static void begin(const char *kind, const char *first, const char *file)
{
    wrong = 0;
    race[0] = 0;
    QuickStart_Init(kind, "My map", file);
    go(first);
}

int main(int argc, char **argv)
{
    static uint32_t pixels[320 * 200];
    uint32_t w, h;
    float place[4];
    const char *file = argv[1];
    int bad = 0, took, i;

    begin("race", "TITLE", file);
    took = run(20000, 0);
    CHECK("the first time it stops at the main menu", took < 0 && !strcmp(PAGE[at].name, "ID_MAINMENUPAGE"));
    CHECK("and says so in a strip", QuickStart_Panel(pixels, 320 * 200, &w, &h, place) && h == 34);
    press(2); go("ID_MAINMENUPAGE");                    /* the player looks at the options first */
    press(1); press(1);                                 /* arcade, single race */
    took = run(20000, 0);
    CHECK("the rest goes by itself", took > 0 && !strcmp(race, "SingleRaceSM"));
    CHECK("the cover is gone in the race", !QuickStart_Panel(pixels, 320 * 200, &w, &h, place));

    for (i = 0; i < 3; i++) {                           /* whatever is lit */
        PAGE[3].lit = PAGE[4].lit = i;
        begin("race", i == 1 ? "ID_PROFILE_SELECTION_PAGE" : "TITLE", file);
        took = run(30000, 0);
        CHECK("from then on straight into the race", took > 0 && took < 12000 && !strcmp(race, "SingleRaceSM") && !wrong);
        printf("     %.1f s, 3 of them loading\n", took / 1000.0);
    }
    go("ID_MAINMENUPAGE");
    CHECK("after the race the menus are the player's", run(5000, 0) < 0 && !strcmp(PAGE[at].name, "ID_MAINMENUPAGE"));

    begin("freestyle", "TITLE", file);
    run(8000, 0);
    press(1); press(2);
    CHECK("freestyle is learned beside it", run(20000, 0) > 0 && !strcmp(race, "OpenFreestyleSM"));
    begin("freestyle", "TITLE", file);
    CHECK("and found again", run(30000, 0) > 0 && !strcmp(race, "OpenFreestyleSM"));
    slow = 3500;
    PAGE[4].lit = 1;
    begin("freestyle", "TITLE", file);
    CHECK("on a slow computer the second press is for the same mode", run(40000, 0) > 0 && !strcmp(race, "OpenFreestyleSM"));
    slow = 0;
    begin("race", "TITLE", file);
    CHECK("without losing the race", run(30000, 0) > 0 && !strcmp(race, "SingleRaceSM"));

    begin("race", "TITLE", file);
    run(600, 0); run(24, 5);
    CHECK("B stops it", !QuickStart_Panel(pixels, 320 * 200, &w, &h, place) && run(5000, 0) < 0);

    begin("race", "ID_NAMEPROFILE_PAGE", file);
    CHECK("a new profile is left to the player", run(5000, 0) < 0 && !strcmp(PAGE[at].name, "ID_NAMEPROFILE_PAGE"));
    press(0);
    CHECK("and then it goes on", run(20000, 0) > 0 && !strcmp(race, "SingleRaceSM"));

    begin(NULL, "TITLE", file);
    go("ID_MAINMENUPAGE");
    CHECK("an ordinary start presses nothing", run(5000, 0) < 0 && !strcmp(PAGE[at].name, "ID_MAINMENUPAGE"));

    PAGE[4].row[1].button = "SINGLE2";                  /* the menus are not what they were */
    PAGE[4].lit = 1;
    dead = 1;
    begin("race", "TITLE", file);
    PAGE[4].row[1].machine = NULL;
    CHECK("a way that leads nowhere is dropped", run(40000, 0) < 0 && !QuickStart_Panel(pixels, 320 * 200, &w, &h, place));
    begin("race", "TITLE", file);
    run(8000, 0);
    CHECK("and asked for again", QuickStart_Panel(pixels, 320 * 200, &w, &h, place) && h == 34);
    printf(bad ? "FAILED\n" : "OK\n");
    return bad;
}
