/* challenges.c: the rules by themselves, the list of best results, and two players in made-up game memory. Built and run by
 * test_challenges.py: challenges_test <folder with hill/challenge.txt and death/challenge.txt>. */
#include <math.h>
#include <stdio.h>
#include <string.h>
#include <strings.h>
#include "recomp/gen/recomp_types.h"
#include "guest.h"
#include "challenges.h"
#include "prizes.h"

static uint32_t memory[0x200000 / 4];
ptrdiff_t g_xbox_mem_offset;
uint32_t g_ecx, g_esp;
static char files[600], records[600], said[2][256];
static int free_roam = 1, failed;
const char *CustomTracks_Files(void) { return files; }
int CustomTracks_FreeRoam(void) { return free_roam; }
int CustomTracks_ChallengeFile(char *out, size_t size) { snprintf(out, size, "%s", records); return 1; }
void sub_000C6EF0(void) {}
void sub_0012B267(void) {}
void sub_000264C0(void) {}
void sub_000C1BC0(void) {}
void sub_000C0290(void) {}
#define CHECK(x) do { if (!(x)) { printf("line %d: %s\n", __LINE__, #x); failed = 1; } } while (0)

enum { RACE = 0x30000, RIDER = 0x32000, WATCHER = 0x34000, QUAD = 0x40000, VIEWS = 0x50000, VIEW = 0x51000, HUD = 0x52000,
       BOX = 0x53000, CONTROLS = 0x54000, STACK = 0x5F000, TABLE = 0x60000, MANAGER = 0x5E000, TEXT = 0x70000, GAME = 0x5D000,
       PANEL = 0x5C000, TIME_ROW = 0x5C800, MORE = 0x72000 };
static uint32_t more = MORE;

/* What the panel under the clock says for a player: "NEXT 27 M|TOP 80 M UP|", from its last row up. */
static const char *panel_of(int player)
{
    static char all[200];
    uint32_t row = G32(PANEL + 0x200u * (uint32_t)player + 0x70);

    *all = 0;
    for (; row != TIME_ROW + 0x100u * (uint32_t)player; row = G32(row + 0x1C)) {
        CHECK(G32(G32(row) + 4) == 0x22ED0 && row >= MORE);
        snprintf(all + strlen(all), sizeof all - strlen(all), "%s %s|", (const char *)memory + G32(row + 8), (const char *)memory + row + 0xC);
    }
    return all;
}

uint32_t Vehicles_GuestCall(void (*function)(void), uint32_t self, int count, const uint32_t *args)
{
    if (function == sub_0012B267) {
        if (args[0] == 128)
            return TEXT;
        more += args[0];
        return more - args[0];
    }
    if (function == sub_000C1BC0) {         /* a row: whose, and its label */
        G32(self) = 0x1C12CC; G32(self + 4) = args[0]; G32(self + 8) = args[1]; G32(self + 0x1C) = 0;
        return self;
    }
    if (function == sub_000C0290) {         /* into a panel */
        G32(args[0] + 0x1C) = G32(self + 0x70);
        G32(self + 0x70) = args[0];
        G32(self + 0x74)++;
        return 0;
    }
    if (function == sub_000264C0) {         /* the game begins to put him back */
        CHECK(count == 1 && !args[0] && !G32(self + 0x2C));
        G32(self + 0x2C) = 1;
        return 0;
    }
    CHECK(count == 2);
    snprintf(said[(self - HUD) / 0x100], sizeof said[0], "%s", (const char *)memory + args[0]);
    return 0;
}

/* what there is of added riders and vehicles, for prizes.c */
static int choosing;
int Riders_Count(void) { return 26; }
const char *Riders_ExtraName(int extra) { return extra ? "Bob" : "Big_Red"; }
int Vehicles_Count(void) { return 12; }
const char *Vehicles_ExtraTitle(int extra) { return extra ? "" : "Mean Machine"; }
const char *Vehicles_NameOf(int index) { return index == 11 ? "Machine2" : "Bandit"; }
int QuickStart_Choosing(void) { return choosing; }
static int medal_there;
const char *CustomTracks_Folder(void) { return "tower"; }
void CustomTracks_Medal(int medal) { medal_there = medal; }

static float gas = 1;

static void step(int player, float x, float y)
{
    uint32_t quad = QUAD + 0x4000u * (uint32_t)player;

    GFLOAT(quad + 0x54) = x; GFLOAT(quad + 0x58) = y; GFLOAT(quad + 0x5C) = 0;
    G32(STACK + 4) = CONTROLS; GFLOAT(STACK + 8) = 1 / 60.0f;
    GFLOAT(CONTROLS) = gas;
    g_ecx = quad; g_esp = STACK;
    Challenges_Enter(0x0001C150);
    CHECK(g_esp == STACK);
}

static float clock_of(int player) { return GFLOAT(RIDER + 0x200u * (uint32_t)player + 0xB0); }

static void rules(const char *folder)
{
    char path[700], line[96];
    Challenge c;
    Run r;
    float at[3] = { 0, 10, 0 }, x;
    int i;

    snprintf(path, sizeof path, "%s/hill/challenge.txt", folder);
    CHECK(Challenge_Read(&c, path) && c.type == CHALLENGE_HILL && c.gates == 2);
    memset(&r, 0, sizeof r);
    for (x = 0; x < 230 && r.state <= RUN_ON; x += 20 / 60.0f) {        /* up at 20 m/s: the top is 200 m on */
        at[0] = x; at[1] = 10 + x * .4f;
        Challenge_Step(&c, &r, at, 1 / 60.0f);
    }
    CHECK(r.state == RUN_DONE && r.passed == 2 && r.medal == 3 && r.taken > 9 && r.taken < 10.2f);
    Challenge_Line(&c, &r, line, sizeof line);
    CHECK(!strncmp(line, "TOP REACHED IN 0:", 17));
    r.best = 1;
    for (i = 0; i < 150; i++)
        Challenge_Step(&c, &r, at, 1 / 60.0f);
    Challenge_Line(&c, &r, line, sizeof line);
    CHECK(!strcmp(line, "GOLD MEDAL   NEW BEST"));                      /* the other half, two seconds on */
    memset(&r, 0, sizeof r);
    for (i = 0; i < 60 * 40; i++) {                 /* round the first gate: the top alone does not count */
        at[0] = 200; at[1] = 90;
        Challenge_Step(&c, &r, at, 1 / 60.0f);
    }
    CHECK(r.state == RUN_OUT && r.passed == 0 && r.medal == 0 && r.left == 0);
    memset(&r, 0, sizeof r);
    at[0] = 0; at[1] = 10;
    Challenge_Step(&c, &r, at, 1 / 60.0f);
    at[0] = 200;                                    /* put somewhere else: the gates on the way were not ridden through */
    Challenge_Step(&c, &r, at, 1 / 60.0f);
    CHECK(r.passed == 0);

    snprintf(path, sizeof path, "%s/death/challenge.txt", folder);
    CHECK(Challenge_Read(&c, path) && c.type == CHALLENGE_DEATH && c.gates == 2);
    memset(&r, 0, sizeof r);
    for (i = 0; i < 60 * 600 && r.state <= RUN_ON; i++) {           /* to and fro between the two for ever */
        at[0] = 50 + 60 * sinf(i / 60.0f * .5f); at[1] = 10;
        Challenge_Step(&c, &r, at, 1 / 60.0f);
    }
    CHECK(r.state == RUN_OUT && r.passed > 5 && r.medal > 0);        /* less for each: it ends */
    snprintf(path, sizeof path, "%s/none.txt", folder);
    CHECK(!Challenge_Read(&c, path) && c.type == CHALLENGE_NONE);
}

static void best_results(const char *folder)
{
    char path[700], text[32];
    Best best[CHALLENGE_BEST], one = { 41.2f, 3, "ROBIN B" };
    int n = 0, i;

    snprintf(path, sizeof path, "%s/list.txt", folder);
    CHECK(Challenge_ReadBest(path, best) == 0);
    CHECK(Challenge_PutBest(CHALLENGE_HILL, best, &n, &one) == 0 && n == 1);
    one.value = 50;
    CHECK(Challenge_PutBest(CHALLENGE_HILL, best, &n, &one) == -1 && n == 1);    /* no better than their own */
    snprintf(one.name, sizeof one.name, "PLAYER 2");
    CHECK(Challenge_PutBest(CHALLENGE_HILL, best, &n, &one) == 1 && n == 2);
    one.value = 40;
    CHECK(Challenge_PutBest(CHALLENGE_HILL, best, &n, &one) == 0 && n == 2);     /* moves up, still one line */
    CHECK(!strcmp(best[1].name, "ROBIN B"));
    for (i = 0; i < 20; i++) {
        one.value = 60 + i;
        snprintf(one.name, sizeof one.name, "N%d", i);
        Challenge_PutBest(CHALLENGE_HILL, best, &n, &one);
    }
    CHECK(n == CHALLENGE_BEST);
    one.value = 1; snprintf(one.name, sizeof one.name, "FAST");
    CHECK(Challenge_PutBest(CHALLENGE_HILL, best, &n, &one) == 0 && n == CHALLENGE_BEST);
    CHECK(Challenge_WriteBest(path, best, n) && Challenge_WriteBest(path, best, n));
    memset(best, 0, sizeof best);
    CHECK(Challenge_ReadBest(path, best) == CHALLENGE_BEST && !strcmp(best[2].name, "ROBIN B") && best[2].value == 41.2f);
    n = 0; one.value = 5; Challenge_PutBest(CHALLENGE_DEATH, best, &n, &one);
    one.value = 9; snprintf(one.name, sizeof one.name, "FAR");
    CHECK(Challenge_PutBest(CHALLENGE_DEATH, best, &n, &one) == 0);              /* here more is better */
    Challenge_Value(CHALLENGE_HILL, 59.996f, text, sizeof text);
    CHECK(!strcmp(text, "1:00.00"));
}

static void two_players(const char *folder)
{
    Best best[CHALLENGE_BEST];
    float x;
    int i, p;

    snprintf(files, sizeof files, "%s/hill", folder);
    snprintf(records, sizeof records, "%s/two.txt", folder);
    G32(0x001D9FB8) = RACE;
    G32(RACE + 4) = 2; G32(RACE + 0x54) = 2; G32(RACE + 0x58) = VIEWS; G32(RACE + 0x5C) = 8;
    G32(0x001DB454) = MANAGER; G32(MANAGER + 4) = TABLE; G32(TABLE + 4 * 243) = 0x1234;
    for (p = 0; p < 2; p++) {
        uint32_t rider = RIDER + 0x200u * (uint32_t)p;

        G32(RACE + 0x14 + 4u * (uint32_t)p) = rider;
        G32(QUAD + 0x4000u * (uint32_t)p + 0x48) = rider;
        G32(rider + 0x48) = WATCHER + 0x400u * (uint32_t)p;
        G32(rider + 0x54) = 1u << p;
        G32(WATCHER + 0x400u * (uint32_t)p + 0x254) = 1;
        G32(VIEWS + 4u * (uint32_t)p) = VIEW + 0x200u * (uint32_t)p;
        G32(VIEW + 0x200u * (uint32_t)p + 0xD4) = HUD + 0x100u * (uint32_t)p;
        G32(HUD + 0x100u * (uint32_t)p + 0xCC) = BOX + 0x200u * (uint32_t)p;
        GFLOAT(BOX + 0x200u * (uint32_t)p + 0x18) = 1;
        GFLOAT(rider + 0xB0) = 77;
        /* the display's things: one that is none of ours, then the panel with the clock */
        G32(HUD + 0x100u * (uint32_t)p + 0x78) = PANEL + 0x100u + 0x200u * (uint32_t)p;
        G32(PANEL + 0x100u + 0x200u * (uint32_t)p + 8) = PANEL + 0x200u * (uint32_t)p;
        G32(PANEL + 0x200u * (uint32_t)p) = 0x1C10A0;
        G32(PANEL + 0x200u * (uint32_t)p + 0x70) = TIME_ROW + 0x100u * (uint32_t)p;
        G32(PANEL + 0x200u * (uint32_t)p + 0x74) = 1;
        GFLOAT(PANEL + 0x200u * (uint32_t)p + 0x10) = .8f; GFLOAT(PANEL + 0x200u * (uint32_t)p + 0x18) = .1f;
    }
    G32(0x1D3F08) = GAME; G32(GAME + 8) = GAME + 0x100; memcpy((char *)memory + GAME + 0x100, "Robin", 6);
    step(0, 0, 10);
    CHECK(clock_of(0) == 77 && !said[0][0] && !strcmp(panel_of(0), "BOOST COOL|NEXT |TOP |"));      /* not off yet */
    G32(WATCHER + 0x254) = G32(WATCHER + 0x654) = 2;
    for (x = 0; x < 205; x += 20 / 60.0f) {                     /* the first goes up, the second stays */
        step(0, x, 10 + x * .4f);
        step(1, 0, 10);
    }
    CHECK(strstr(said[0], "REACHED") && !*said[1]);             /* each on their own view, and no news is no line */
    CHECK(!strcmp(panel_of(1), "BOOST COOL|NEXT 100 M|TOP 80 M UP|") && !strcmp(panel_of(0), "BOOST COOL|GOAL |TOP 3 M UP|"));
    CHECK(G32(PANEL + 0x74) == 4 && fabsf(GFLOAT(PANEL + 0x10) - .5f) < 1e-4f && fabsf(GFLOAT(PANEL + 0x18) - .4f) < 1e-4f);     /* once */
    CHECK(clock_of(0) > 0 && clock_of(0) < .1f && clock_of(1) > 15);    /* held: the second still rides */
    CHECK(GFLOAT(CONTROLS) == 1);                               /* the second's */
    step(0, 205, 90);
    CHECK(GFLOAT(CONTROLS) == 0);                               /* the first's are taken */
    CHECK(GFLOAT(BOX + 0x10) > .29f && GFLOAT(BOX + 0x200 + 0x10) > .29f);      /* out of the way */
    CHECK(G32(TABLE + 4 * 243) == TEXT);
    CHECK(Challenge_ReadBest(records, best) == 1 && !strcasecmp(best[0].name, "ROBIN"));     /* the game's name for them */
    for (i = 0; i < 60 * 26; i++) {
        step(0, 205, 90);
        step(1, 0, 10);
    }
    CHECK(clock_of(0) == 0 && strstr(said[1], "OF"));  /* both over, and the result has stood */
    G32(WATCHER + 0x254) = 1;                                   /* once more */
    step(0, 0, 10);
    CHECK(G32(TABLE + 4 * 243) == TEXT && !strcmp((char *)((uintptr_t)TEXT + g_xbox_mem_offset), "HILL CLIMB"));     /* its name again */
    Challenges_TextBack();
    CHECK(G32(TABLE + 4 * 243) == 0x1234);
    G32(WATCHER + 0x254) = 2;
    step(0, 0, 10);
    CHECK(clock_of(0) > 29);
    G32(RACE + 0x5C) = 1; GFLOAT(RIDER + 0xB0) = 5;             /* a race is not ours */
    step(0, 0, 10);
    CHECK(clock_of(0) == 5);
}

/* Up on beams from checkpoint to checkpoint; whoever falls is put back at the last one. */
/* a boost that is always there and gets hot */
static void boost(const char *folder)
{
    char path[700];
    Challenge c;
    Run r = { 0 };
    int i;

    snprintf(path, sizeof path, "%s/hill/challenge.txt", folder);
    CHECK(Challenge_Read(&c, path) && c.burn == 2 && c.cool == 4);
    for (i = 0; i < 119; i++)
        Challenge_Boost(&c, &r, 1, 0, 1 / 60.0f);
    CHECK(!r.hot && r.heat > .98f);
    Challenge_Boost(&c, &r, 1, 0, 1 / 30.0f);
    CHECK(r.hot && r.heat == 1 && !strcmp(r.flash, "BOOST TOO HOT"));
    for (i = 0; i < 160; i++)
        Challenge_Boost(&c, &r, 1, 0, 1 / 60.0f);       /* held: it cools all the same */
    CHECK(r.hot);
    for (i = 0; i < 10; i++)
        Challenge_Boost(&c, &r, 0, 0, 1 / 60.0f);
    CHECK(!r.hot && r.heat < .3f && r.heat > .25f);
    Challenge_Boost(&c, &r, 0, .5f, 1 / 60.0f);          /* a trick */
    CHECK(r.heat == 0);
}

static void tower(const char *folder)
{
    char line[96];
    float at[3], ahead[2], x;
    int i;

    snprintf(files, sizeof files, "%s/tower", folder);
    snprintf(records, sizeof records, "%s/tower.txt", folder);
    G32(RACE + 0x5C) = 8;
    for (i = 0; i < 2; i++)     /* each race has a display of its own */
        G32(PANEL + 0x200u * (uint32_t)i + 0x70) = TIME_ROW + 0x100u * (uint32_t)i;
    for (i = 0; i < 2; i++)
        G32(WATCHER + 0x400u * (uint32_t)i + 0x254) = 1, G32(RIDER + 0x200u * (uint32_t)i + 0x2C) = 0;
    step(0, 0, 0); step(1, 0, 0);
    for (i = 0; i < 2; i++)
        G32(WATCHER + 0x400u * (uint32_t)i + 0x254) = 2;
    step(1, 0, 0);
    for (x = 0; x < 50; x += .3f)               /* the first checkpoint is at 40, 8 m up; low before it is no fall */
        step(0, x, x < 40 ? x * .2f : 8);
    CHECK(strstr(said[0], "CHECKPOINT 1") && strstr(panel_of(0), "GATES 1 OF 3|"));
    CHECK(!G32(RIDER + 0x2C) && !Challenges_PutBack(RIDER + 0x200, at, ahead));     /* the other has passed none */
    step(0, 52, 5.5f);
    CHECK(!G32(RIDER + 0x2C));                  /* a step down is no fall: 3 m */
    step(0, 53, 4.5f);
    CHECK(G32(RIDER + 0x2C) == 1 && strstr(said[0], "BACK TO CHECKPOINT 1"));
    CHECK(Challenges_PutBack(RIDER, at, ahead) && fabsf(at[0] - 40) < .01f && at[1] > 8.5f && at[1] < 9.5f);
    CHECK(fabsf(ahead[0] - 1) < .01f && fabsf(ahead[1]) < .01f && fabsf(at[2]) > 1);        /* it looks to +x; beside the other's place */
    for (i = 0; i < 20; i++)
        step(0, 53 + (float)i, 0);              /* on the ground: still the one fall, and what is overhead does not count */
    G32(RIDER + 0x2C) = 3;
    step(0, 40, 9);
    G32(RIDER + 0x2C) = 0;
    step(0, 41, 8);
    CHECK(!G32(RIDER + 0x2C));
    gas = 0;
    for (i = 0; i < 600; i++)
        step(0, 45, 8);                         /* he looks at the view */
    CHECK(!G32(RIDER + 0x2C));
    gas = 1;
    for (i = 0; i < 170; i++)
        step(0, 45 + (float)(i % 2), 8);
    CHECK(!G32(RIDER + 0x2C));
    for (i = 0; i < 20; i++)
        step(0, 45, 8);                         /* three seconds of trying: he hangs on something, which is no fall */
    CHECK(G32(RIDER + 0x2C) == 1 && strstr(said[0], "STUCK   BACK TO CHECKPOINT 1"));
    G32(RIDER + 0x2C) = 0;
    step(0, 40, 9);
    CHECK(!G32(RIDER + 0x2C));
    step(0, 53, 4);
    CHECK(G32(RIDER + 0x2C) == 1);              /* the second fall is the last there may be */
    G32(RIDER + 0x2C) = 0;
    step(0, 40, 9);
    step(0, 53, 4);
    CHECK(strstr(said[0], "FELL TOO OFTEN   1 OF 3"));
    CHECK(!Challenges_PutBack(RIDER, at, ahead));
    for (x = 0; x < 130; x += .3f)              /* the other one gets there */
        step(1, x, x < 40 ? x * .2f : 8);
    CHECK(strstr(said[1], "GOAL REACHED IN"));
    CHECK(medal_there == 3);
    for (i = 0; i < 150; i++)
        step(1, 130, 8);
    CHECK(strstr(said[1], "GOLD MEDAL"));
    for (i = 0; i < 150; i++)
        step(1, 130, 8);
    CHECK(!strcmp(said[1], "YOU WON NEXT"));    /* the rest was won before, see prizes() */
    CHECK(clock_of(0) > 0);                     /* it is told before the ride ends */
    for (i = 0; i < 300; i++)
        step(0, 53, 4), step(1, 130, 8);
    CHECK(clock_of(0) == 0);
    Challenge_Value(CHALLENGE_TOWER, 61.5f, line, sizeof line);
    CHECK(!strcmp(line, "1:01.50"));
}

static void prizes(const char *folder)
{
    char path[700], text[100], thing[64];
    Challenge c, d;
    int won;

    snprintf(path, sizeof path, "%s/tower/challenge.txt", folder);
    CHECK(Challenge_Read(&c, path) && c.prizes == 3 && c.gates == 3);       /* the two bad lines are left out */
    CHECK(c.prize[0].kind == PRIZE_RIDER && c.prize[0].medal == 1 && !strcmp(c.prize[2].name, "next one"));
    memset(&d, 0, sizeof d);
    CHECK(!Prizes_Locked(PRIZE_RIDER, "Big_Red", text, sizeof text));       /* nobody gives it */
    Prizes_AddMap("tower", "Canyon_Tower", &c, 0);
    Prizes_AddMap("next one", "Next", NULL, 0);
    CHECK(Prizes_Locked(PRIZE_RIDER, "Big_Red", text, sizeof text) && !strcmp(text, "BRONZE ON CANYON TOWER"));
    CHECK(Prizes_Locked(PRIZE_MAP, "next one", text, sizeof text) && !strcmp(text, "GOLD ON CANYON TOWER"));
    CHECK(!Prizes_Locked(PRIZE_VEHICLE, "Big_Red", NULL, 0) && !Prizes_Locked(PRIZE_RIDER, "Bob", NULL, 0));
    choosing = 1;
    CHECK(!Prizes_Locked(PRIZE_RIDER, "Big_Red", NULL, 0));                 /* tried from the Studio */
    choosing = 0;
    CHECK(Prizes_Tell("tower", 1, text, thing, sizeof thing, &won) && !strcmp(text, "SILVER WINS") && !strcmp(thing, "MEAN MACHINE") && !won);
    CHECK(!Prizes_Tell("tower", 3, text, thing, sizeof thing, &won) && !Prizes_Tell("none", 0, text, thing, sizeof thing, &won));
    CHECK(Prizes_Won("tower", 2, text, sizeof text) == 2 && !strcmp(text, "BIG RED AND MEAN MACHINE"));
    CHECK(Prizes_Won("tower", 2, text, sizeof text) == 0 && Prizes_Won("tower", 1, text, sizeof text) == 0 && !*text);
    CHECK(!Prizes_Locked(PRIZE_RIDER, "Big_Red", NULL, 0) && Prizes_Locked(PRIZE_MAP, "next one", NULL, 0));
    CHECK(Prizes_Tell("tower", 0, text, thing, sizeof thing, &won) && won && !strcmp(text, "BRONZE WON"));
    /* two that wait for each other are open, and so is what they give; one that can be come to gives as it should */
    d.prizes = 2;
    d.prize[0].medal = d.prize[1].medal = 1;
    d.prize[0].kind = PRIZE_MAP; d.prize[1].kind = PRIZE_RIDER;
    strcpy(d.prize[0].name, "b"); strcpy(d.prize[1].name, "Bob");
    Prizes_AddMap("a", "A", &d, 0);
    strcpy(d.prize[0].name, "a");
    Prizes_AddMap("b", "B", &d, 0);
    CHECK(!Prizes_Locked(PRIZE_MAP, "a", NULL, 0) && !Prizes_Locked(PRIZE_MAP, "b", NULL, 0) && !Prizes_Locked(PRIZE_RIDER, "Bob", NULL, 0));
    Prizes_AddMap("c", "C", &d, 0);
    CHECK(Prizes_Locked(PRIZE_MAP, "a", text, sizeof text) && Prizes_Locked(PRIZE_MAP, "b", text, sizeof text) && Prizes_Locked(PRIZE_RIDER, "Bob", NULL, 0));
    d.prizes = 1;
    d.prize[0].kind = PRIZE_RIDER;
    strcpy(d.prize[0].name, "Bob");
    Prizes_AddMap("old", "Old", &d, 3);         /* a medal from before the prize was there */
    CHECK(!Prizes_Locked(PRIZE_RIDER, "Bob", NULL, 0));
}

int main(int argc, char **argv)
{
    (void)argc;
    g_xbox_mem_offset = (ptrdiff_t)memory;
    rules(argv[1]);
    best_results(argv[1]);
    two_players(argv[1]);
    boost(argv[1]);
    prizes(argv[1]);
    tower(argv[1]);
    return failed;
}
