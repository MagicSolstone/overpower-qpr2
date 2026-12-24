/* Challenges of your own on free-roam maps.
 *
 * A challenge is a free-roam map with a challenge.txt beside its files (challenges.h). The game knows it as freestyle, and
 * what the player sees is the game's own: the seconds a rider has left are at rider+B0, counted down by the game
 * (0x00027470) and shown by its HUD, and the run ends when the first rider's are gone (0x000997E0). So the rules only
 * write that number. Messages go into the message box of each player's own view (0x000C6EF0), as "Checkpoint" does in a race.
 *
 * 0x001D9FB8 is the race: +4 how many players, +14 the riders, players first, +54 how many views and +58 those, +5C the
 * kind (4 freestyle, 8 the same for several players). A rider: +3C the quad, +48 what watches them (its +254 is 2 while
 * they ride), +54 one bit for each view that is theirs. A view's HUD is at +D4. */
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#define RECOMP_GENERATED_CODE
#include "recomp/gen/recomp_types.h"
#include "recomp/gen/recomp_funcs.h"
#include "guest.h"
#include "challenges.h"
#include "../render/custom_tracks.h"

#define QUAD_STEP 0x0001C150u
#define RACE      0x001D9FB8u
#define GAME      0x001D3F08u     /* +8 the name of who is playing */
#define LINGER    4.0f          /* seconds the result stands before the game ends the run */
#define STUCK     3.0f          /* seconds of trying to get away, on a tower: hung on an edge, too high to have fallen */
#define HELD      0.05f         /* on the first rider's clock while others still ride */

uint32_t Vehicles_GuestCall(void (*function)(void), uint32_t self, int count, const uint32_t *args);

/* ---- the rules ------------------------------------------------------------ */

int Challenge_Read(Challenge *c, const char *path)
{
    char line[200], word[16];
    FILE *f = fopen(path, "r");
    float v[5];
    int k;

    memset(c, 0, sizeof *c);
    if (!f)
        return 0;
    while (fgets(line, sizeof line, f)) {
        if (sscanf(line, "type %15s", word) == 1)
            c->type = !strcmp(word, "hill") ? CHALLENGE_HILL : !strcmp(word, "death") ? CHALLENGE_DEATH : !strcmp(word, "tower") ? CHALLENGE_TOWER : CHALLENGE_NONE;
        else if (sscanf(line, "time %f", &v[0]) == 1)
            c->time = v[0];
        else if (sscanf(line, "add %f %f %f", &v[0], &v[1], &v[2]) == 3)
            c->add = v[0], c->less = v[1], c->least = v[2];
        else if (sscanf(line, "medals %f %f %f", &v[0], &v[1], &v[2]) == 3)
            memcpy(c->medal, v, sizeof c->medal);
        else if (sscanf(line, "fall %f %f", &v[0], &v[1]) == 2)
            c->fall = v[0], c->falls = v[1] >= 1 && v[1] < 1000 ? (int)v[1] : 0;
        else if (c->gates < CHALLENGE_GATES && (v[4] = 0, sscanf(line, "gate %f %f %f %f %f", &v[0], &v[1], &v[2], &v[3], &v[4]) >= 4)) {
            for (k = 0; k < 5 && isfinite(v[k]); k++)
                ;
            if (k == 5 && v[3] > 0)
                memcpy(c->gate[c->gates++], v, sizeof v);
        }
    }
    fclose(f);
    if (!(c->time >= 1 && c->time < 3600) || !c->gates || !isfinite(c->add + c->less + c->least)
        || (c->type == CHALLENGE_TOWER && !(c->fall >= 1 && c->fall < 1000)))
        c->type = CHALLENGE_NONE;
    return c->type != CHALLENGE_NONE;
}

/* The next gate, or -1. A death run has no last one. */
static int next_gate(const Challenge *c, const Run *r)
{
    return c->type == CHALLENGE_DEATH ? r->passed % c->gates : r->passed < c->gates ? r->passed : -1;
}

/* Whether the way from one point to the other goes through a gate: near enough to its middle, seen from above, and not far
 * under it; well over it is a jump, which counts. The whole way counts, as a quick rider is a metre further each step. */
static int goes_through(const float gate[5], const float from[3], const float to[3])
{
    float x = to[0] - from[0], z = to[2] - from[2], long2 = x * x + z * z, t = 0, up;

    if (long2 > 1e-6f)
        t = ((gate[0] - from[0]) * x + (gate[2] - from[2]) * z) / long2;
    t = t < 0 ? 0 : t > 1 ? 1 : t;
    up = from[1] + t * (to[1] - from[1]) - gate[1];
    return hypotf(from[0] + t * x - gate[0], from[2] + t * z - gate[2]) <= gate[3] && up > -12 && up < 25;
}

static int medal_of(const Challenge *c, float value, int less_is_better)
{
    int k;

    for (k = 0; k < 3; k++)
        if (c->medal[k] > 0 && (less_is_better ? value <= c->medal[k] : value >= c->medal[k]))
            return 3 - k;
    return 0;
}

static void flash(Run *r, float seconds, const char *text)
{
    snprintf(r->flash, sizeof r->flash, "%s", text);
    r->flash_left = seconds;
}

void Challenge_Step(const Challenge *c, Run *r, const float at[3], float step)
{
    char text[64];
    int g, far;

    if (r->state == RUN_WAIT) {
        r->state = RUN_ON;
        r->left = c->time;
        r->from = r->highest = at[1];
        memcpy(r->last, at, sizeof r->last);
    }
    r->flash_left -= step;
    if (r->state != RUN_ON) {
        r->shown += step;
        return;
    }
    r->left -= step;
    r->taken += step;
    far = hypotf(at[0] - r->last[0], at[2] - r->last[2]) > 5 + 60 * step;   /* put back somewhere else: that way was not ridden */
    if (at[1] > r->highest)
        r->highest = at[1];
    g = next_gate(c, r);
    if (c->type == CHALLENGE_TOWER && r->passed && g >= 0) {
        const float *was = c->gate[r->passed - 1];

        if (r->off && at[1] > was[1] - 1 && hypotf(at[0] - was[0], at[2] - was[2]) < 15)
            r->off = 0;
        if (!r->off && at[1] < fminf(was[1], c->gate[g][1]) - c->fall) {
            r->off = 1;
            r->falls++;
            snprintf(text, sizeof text, "BACK TO CHECKPOINT %d", r->passed);
            flash(r, 2, text);
            if (c->falls && r->falls > c->falls)
                r->state = RUN_OUT;
        }
        if (r->off || hypotf(at[0] - r->spot[0], at[2] - r->spot[1]) > 1.5f)
            r->stuck = 0, r->spot[0] = at[0], r->spot[1] = at[2];
        else if (r->trying && (r->stuck += step) > STUCK) {
            r->off = 1;                 /* no fall, so it does not count as one */
            snprintf(text, sizeof text, "STUCK   BACK TO CHECKPOINT %d", r->passed);
            flash(r, 2, text);
        }
    }
    if (r->state == RUN_ON && !r->off && g >= 0 && !far && goes_through(c->gate[g], r->last, at)
        && (c->type != CHALLENGE_TOWER || at[1] > c->gate[g][1] - 1)) {
        r->passed++;
        if (c->type == CHALLENGE_DEATH) {
            float more = c->add - c->less * (r->passed - 1);

            if (more < c->least)
                more = c->least;
            r->left = (r->left > 0 ? r->left : 0) + more;
            snprintf(text, sizeof text, "CHECKPOINT %d   +%.1f S", r->passed, more);
            flash(r, 1.5f, text);
        } else if (r->passed == c->gates) {
            r->state = RUN_DONE;
            r->medal = medal_of(c, r->taken, 1);
        } else {
            snprintf(text, sizeof text, "CHECKPOINT %d OF %d", r->passed, c->gates);
            flash(r, 1.5f, text);
        }
    }
    memcpy(r->last, at, sizeof r->last);
    if (r->state == RUN_ON && r->left <= 0) {
        r->left = 0;
        r->state = RUN_OUT;
        if (c->type == CHALLENGE_DEATH)
            r->medal = medal_of(c, (float)r->passed, 0);
    }
}

void Challenge_Line(const Challenge *c, const Run *r, char *out, size_t size)
{
    static const char *const MEDAL[4] = { "NO MEDAL", "BRONZE MEDAL", "SILVER MEDAL", "GOLD MEDAL" };
    int g = next_gate(c, r);

    out[0] = 0;
    /* what came of it in two halves, as a line is only so wide: the second after two seconds */
    if (r->state > RUN_ON && r->shown >= 2 && (r->state == RUN_DONE || c->type == CHALLENGE_DEATH)) {
        snprintf(out, size, "%s%s", MEDAL[r->medal], r->best ? "   NEW BEST" : "");
    } else if (r->state == RUN_DONE) {
        char value[24];

        Challenge_Value(c->type, r->taken, value, sizeof value);
        snprintf(out, size, "%s REACHED IN %s", c->type == CHALLENGE_TOWER ? "GOAL" : "TOP", value);
    } else if (r->state == RUN_OUT && c->type == CHALLENGE_HILL) {
        float all = c->gate[c->gates - 1][1] - r->from, up = r->highest - r->from;

        snprintf(out, size, "OUT OF TIME   %d OF %d M UP", (int)(up > 0 ? up : 0), (int)(all > 0 ? all : 0));
    } else if (r->state == RUN_OUT && c->type == CHALLENGE_TOWER) {
        snprintf(out, size, "%s   %d OF %d", c->falls && r->falls > c->falls ? "FELL TOO OFTEN" : "OUT OF TIME", r->passed, c->gates);
    } else if (r->state == RUN_OUT) {
        snprintf(out, size, "OUT OF TIME   %d PASSED", r->passed);
    } else if (r->flash_left > 0) {
        snprintf(out, size, "%s", r->flash);
    } else if (r->state == RUN_ON && g >= 0) {
        int far = (int)hypotf(c->gate[g][0] - r->last[0], c->gate[g][2] - r->last[2]);

        if (c->type == CHALLENGE_HILL)
            snprintf(out, size, "TOP %d M UP   %s %d M", (int)(c->gate[c->gates - 1][1] - r->last[1]),
                     g == c->gates - 1 ? "GOAL" : "NEXT", far);
        else if (c->type == CHALLENGE_TOWER && c->falls)
            snprintf(out, size, "%s %d M   FALLS %d OF %d", g == c->gates - 1 ? "GOAL" : "NEXT", far, r->falls, c->falls);
        else if (c->type == CHALLENGE_TOWER)
            snprintf(out, size, "%d OF %d   %s %d M", r->passed, c->gates, g == c->gates - 1 ? "GOAL" : "NEXT", far);
        else
            snprintf(out, size, "%d PASSED   NEXT %d M", r->passed, far);
    }
}

const char *Challenge_Name(int type)
{
    return type == CHALLENGE_HILL ? "HILL CLIMB" : type == CHALLENGE_TOWER ? "TOWER" : "DEATH RUN";
}

void Challenge_Value(int type, float value, char *out, size_t size)
{
    int hundredths = (int)(value * 100 + 0.5f);

    if (type != CHALLENGE_DEATH)
        snprintf(out, size, "%d:%02d.%02d", hundredths / 6000, hundredths / 100 % 60, hundredths % 100);
    else
        snprintf(out, size, "%d CHECKPOINT%s", (int)value, (int)value == 1 ? "" : "S");
}

/* ---- the best results ----------------------------------------------------- */

int Challenge_ReadBest(const char *path, Best *best)
{
    char line[128];
    FILE *f = fopen(path, "r");
    int n = 0;

    while (f && n < CHALLENGE_BEST && fgets(line, sizeof line, f)) {
        memset(&best[n], 0, sizeof best[n]);
        if (sscanf(line, "%f %d %23[^\r\n]", &best[n].value, &best[n].medal, best[n].name) == 3 && isfinite(best[n].value)
            && best[n].medal >= 0 && best[n].medal <= 3)
            n++;
    }
    if (f)
        fclose(f);
    return n;
}

int Challenge_PutBest(int type, Best *best, int *count, const Best *one)
{
    int i, at, had;

    for (at = 0; at < *count && (type != CHALLENGE_DEATH ? best[at].value <= one->value : best[at].value >= one->value); at++)
        if (!strcmp(best[at].name, one->name))
            return -1;                  /* has done as well before */
    if (at == CHALLENGE_BEST)
        return -1;
    for (had = at; had < *count && strcmp(best[had].name, one->name); had++)
        ;
    if (had == *count && *count < CHALLENGE_BEST)
        ++*count;
    if (had == CHALLENGE_BEST)
        had--;
    for (i = had; i > at; i--)
        best[i] = best[i - 1];
    best[at] = *one;
    return at;
}

int Challenge_WriteBest(const char *path, const Best *best, int count)
{
    char next[1200];
    FILE *f;
    int i, ok;

    snprintf(next, sizeof next, "%s.new", path);
    if (!(f = fopen(next, "w")))
        return 0;
    for (i = 0; i < count; i++)
        fprintf(f, "%.2f %d %s\n", best[i].value, best[i].medal, best[i].name);
    ok = !ferror(f);
    if (fclose(f) || !ok)
        return 0;
    remove(path);                       /* Windows does not rename over a file */
    return rename(next, path) == 0;
}

/* ---- in the game ---------------------------------------------------------- */

static Challenge s_challenge;
static Run s_runs[CHALLENGE_PLAYERS];
static uint32_t s_riders[CHALLENGE_PLAYERS];    /* whose runs those are */
static char s_map[1024];

static int guest_object(uint32_t at)
{
    return at >= 0x10000u && at < 0x03F00000u;
}

static void follow_map(void)
{
    const char *files = CustomTracks_FreeRoam() ? CustomTracks_Files() : NULL;
    char path[1100];

    if (!files)
        files = "";
    if (!strcmp(files, s_map))
        return;
    snprintf(s_map, sizeof s_map, "%s", files);
    memset(s_runs, 0, sizeof s_runs);
    memset(s_riders, 0, sizeof s_riders);
    s_challenge.type = CHALLENGE_NONE;
    if (!*files)
        return;
    snprintf(path, sizeof path, "%s/challenge.txt", files);
    if (Challenge_Read(&s_challenge, path))
        fprintf(stderr, "[CHALLENGE] %s, %d gates, %.0f s\n", Challenge_Name(s_challenge.type),
                s_challenge.gates, s_challenge.time);
}

/* The first player goes by the name the game has for who is playing (its name pages, 0x3BE50 and 0x44550, show the same),
 * the others by their number. */
static void name_of(uint32_t player, char *out, size_t size)
{
    uint32_t game = G32(GAME), at = guest_object(game) ? G32(game + 8) : 0, i;

    if (player == 0 && guest_object(at)) {
        for (i = 0; i < size - 1; i++) {
            out[i] = (char)(G32((at + i) & ~3u) >> 8 * ((at + i) & 3));
            if (out[i] < ' ' || out[i] > '~')
                break;
        }
        while (i && out[i - 1] == ' ')
            i--;
        out[i] = 0;
        if (i)
            return;
    }
    snprintf(out, size, "PLAYER %u", player + 1);
}

/* The game's result screen has "FREESTYLE" over it, and under that "ONE MINUTE FREESTYLE", which is put together from two
 * lines when the race is loaded. Those lines name the challenge from then on, and the first of them its result when there is
 * one. Only pointers change, and they go back when a menu page is made. */
#define TEXT_TABLE 0x001DB454u
static const uint32_t LINES[] = { 243, 0x236, 0x2C6, 0xEB, 0x2C4, 0x344 };    /* Freestyle; the lengths (0x000B6820) */
#define LINE_COUNT (sizeof LINES / sizeof LINES[0])
static uint32_t s_were[LINE_COUNT], s_text;
static int s_renamed;

void Challenges_TextBack(void)
{
    uint32_t table = guest_object(G32(TEXT_TABLE)) ? G32(G32(TEXT_TABLE) + 4) : 0, i;

    if (!s_renamed || !guest_object(table))
        return;
    for (i = 0; i < LINE_COUNT; i++)
        G32(table + 4 * LINES[i]) = s_were[i];
    s_renamed = 0;
}

static void name_lines(const char *title, const char *length)
{
    uint32_t table = guest_object(G32(TEXT_TABLE)) ? G32(G32(TEXT_TABLE) + 4) : 0, size = 128, i;

    if (!guest_object(table))
        return;
    if (!s_text)
        s_text = Vehicles_GuestCall(sub_0012B267, 0, 1, &size);
    if (!guest_object(s_text))
        return;
    snprintf((char *)((uintptr_t)s_text + g_xbox_mem_offset), 32, "%s", title);
    snprintf((char *)((uintptr_t)s_text + 32 + g_xbox_mem_offset), 96, "%s", length);
    for (i = 0; i < LINE_COUNT; i++) {
        if (!s_renamed)
            s_were[i] = G32(table + 4 * LINES[i]);
        G32(table + 4 * LINES[i]) = i ? s_text + 32 : s_text;
    }
    s_renamed = 1;
}

static const char *kind_name(void)
{
    return Challenge_Name(s_challenge.type);
}

void Challenges_NameRide(void)
{
    follow_map();
    if (s_challenge.type != CHALLENGE_NONE)
        name_lines(kind_name(), "RESULT OF THE");
}

/* A run is over: into the list of the best, and on the result screen. */
static void keep_result(uint32_t player, Run *r)
{
    static const char *const MEDAL[4] = { "", "BRONZE ", "SILVER ", "GOLD " };
    char path[1200], value[24], text[32];
    Best best[CHALLENGE_BEST], one = { 0 };
    int count, at = -1;

    one.value = s_challenge.type != CHALLENGE_DEATH ? r->taken : (float)r->passed;
    one.medal = r->medal;
    name_of(player, one.name, sizeof one.name);
    if ((s_challenge.type != CHALLENGE_DEATH ? r->state == RUN_DONE : r->passed > 0) && CustomTracks_ChallengeFile(path, sizeof path)) {
        count = Challenge_ReadBest(path, best);
        at = Challenge_PutBest(s_challenge.type, best, &count, &one);
        if (at >= 0 && !Challenge_WriteBest(path, best, count))
            fprintf(stderr, "[CHALLENGE] cannot write %s\n", path);
    }
    fprintf(stderr, "[CHALLENGE] %s: %.2f, place %d\n", one.name, one.value, at + 1);
    r->best = at == 0;
    if (player)
        return;
    if (r->state == RUN_DONE || s_challenge.type == CHALLENGE_DEATH) {
        Challenge_Value(CHALLENGE_HILL, one.value, value, sizeof value);
        if (s_challenge.type == CHALLENGE_DEATH)
            snprintf(value, sizeof value, "%d PASSED", r->passed);
        snprintf(text, sizeof text, "%s%s", MEDAL[r->medal], value);
    } else {
        snprintf(text, sizeof text, "OUT OF TIME");
    }
    name_lines(text, kind_name());
}

/* The box stands in the middle of the view (its place is at +0C: x, y, width, height, from the middle and y upwards, in views), which is
 * over the rider. For a line that is always there it goes up, clear of the helmet. */
#define HIGHER 0.45f
static void lift_box(uint32_t box)
{
    static struct { uint32_t box; float put; } was[CHALLENGE_PLAYERS];
    int i;

    if (!guest_object(box))
        return;
    for (i = 0; i < CHALLENGE_PLAYERS; i++)
        if (was[i].box == box && was[i].put == GFLOAT(box + 0x10))
            return;                     /* ours already */
    for (i = 0; i < CHALLENGE_PLAYERS - 1 && was[i].box && was[i].box != box; i++)
        ;
    was[i].box = box;
    GFLOAT(box + 0x10) += HIGHER;
    was[i].put = GFLOAT(box + 0x10);
    if (getenv("QPR2_RACE_LOG"))
        fprintf(stderr, "[CHALLENGE] box %08X at %.2f %.2f, %.2f x %.2f\n", box, GFLOAT(box + 0xC), GFLOAT(box + 0x10),
                GFLOAT(box + 0x14), GFLOAT(box + 0x18));
}

/* Into the message box of every view that is this rider's. */
static void say(uint32_t race, uint32_t rider, const char *text)
{
    uint32_t views = G32(race + 0x54), list = G32(race + 0x58), size = ((uint32_t)strlen(text) + 4) & ~3u, keep = g_esp, args[2], v;
    float seconds = 0.1f;

    if (!guest_object(list))
        return;
    for (v = 0; v < views && v < CHALLENGE_PLAYERS; v++) {
        uint32_t view = G32(list + 4 * v), hud;

        if (!(G32(rider + 0x54) >> v & 1) || !guest_object(view) || !guest_object(hud = G32(view + 0xD4)))
            continue;
        lift_box(G32(hud + 0xCC));
        g_esp = keep - size;                    /* the game copies it out of there */
        memcpy((void *)((uintptr_t)g_esp + g_xbox_mem_offset), text, strlen(text) + 1);
        args[0] = g_esp;
        memcpy(&args[1], &seconds, 4);
        Vehicles_GuestCall(sub_000C6EF0, hud, 2, args);
        g_esp = keep;
    }
}

int Challenges_PutBack(uint32_t rider, float at[3], float ahead[2])
{
    const float *gate;
    float across;
    uint32_t race = G32(RACE), i, players;

    follow_map();
    if (s_challenge.type != CHALLENGE_TOWER || !guest_object(race))
        return 0;
    players = G32(race + 4);
    for (i = 0; i < CHALLENGE_PLAYERS && s_riders[i] != rider; i++)
        ;
    if (i == CHALLENGE_PLAYERS || !s_runs[i].passed || s_runs[i].state != RUN_ON)
        return 0;
    gate = s_challenge.gate[s_runs[i].passed - 1];
    ahead[0] = sinf(gate[4] * 3.14159265f / 180);
    ahead[1] = cosf(gate[4] * 3.14159265f / 180);
    across = players > 1 ? ((float)i - (float)(players - 1) / 2) * 2.4f : 0;    /* side by side */
    at[0] = gate[0] + ahead[1] * across;
    at[1] = gate[1] + 0.9f;
    at[2] = gate[2] - ahead[0] * across;
    return 1;
}

void Challenges_Enter(uint32_t va)
{
    uint32_t quad = g_ecx, controls, race, rider, players, i, k;
    float step, at[3], waited = 1e9f;
    char line[96];
    int on = 0;

    if (va != QUAD_STEP)
        return;
    follow_map();
    if (s_challenge.type == CHALLENGE_NONE || !guest_object(quad) || !guest_object(race = G32(RACE)))
        return;
    if (G32(race + 0x5C) != 4 && G32(race + 0x5C) != 8)
        return;
    controls = G32(g_esp + 4);
    step = GFLOAT(g_esp + 8);
    rider = G32(quad + 0x48);
    players = G32(race + 4);
    if (players > CHALLENGE_PLAYERS)
        players = CHALLENGE_PLAYERS;
    for (i = 0; i < players && G32(race + 0x14 + 4 * i) != rider; i++)
        ;
    if (i == players || !guest_object(rider) || !guest_object(G32(rider + 0x48)) || !(step > 0 && step < 0.5f))
        return;
    /* before the start (state 1) the run is made anew: also after "restart" */
    if (s_riders[i] != rider || G32(G32(rider + 0x48) + 0x254) < 2) {
        memset(&s_runs[i], 0, sizeof s_runs[i]);
        s_riders[i] = rider;
        if (!i)
            Challenges_NameRide();
    }
    if (G32(G32(rider + 0x48) + 0x254) != 2)
        return;
    for (k = 0; k < 3; k++)
        at[k] = GFLOAT(quad + 0x54 + 4 * k);
    s_runs[i].trying = 0;
    if (guest_object(controls))
        for (k = 0; k < 4; k++)
            s_runs[i].trying |= fabsf(GFLOAT(controls + 4 * k)) > 0.3f;
    k = (uint32_t)s_runs[i].state;
    Challenge_Step(&s_challenge, &s_runs[i], at, step);
    if (s_runs[i].state != (int)k)
        fprintf(stderr, "[CHALLENGE] player %u: %s after %.2f s, %d passed, medal %d\n", i + 1,
                s_runs[i].state == RUN_ON ? "off" : s_runs[i].state == RUN_DONE ? "goal" : "out of time",
                s_runs[i].taken, s_runs[i].passed, s_runs[i].medal);
    if (s_runs[i].off && !G32(rider + 0x2C)) {
        uint32_t anyway = 0;            /* the game's own way: the view goes dark and he is put back */

        Vehicles_GuestCall(sub_000264C0, rider, 1, &anyway);
    }
    if (s_runs[i].state != (int)k && s_runs[i].state > RUN_ON)
        keep_result(i, &s_runs[i]);
    if (s_runs[i].state > RUN_ON && guest_object(controls))
        for (k = 0; k < 4; k++)
            GFLOAT(controls + 4 * k) = 0;
    for (k = 0; k < players; k++) {
        on |= s_runs[k].state <= RUN_ON;
        if (s_runs[k].shown < waited)
            waited = s_runs[k].shown;
    }
    /* the first rider's clock is the one that ends it for all */
    if (s_runs[i].state <= RUN_ON)
        GFLOAT(rider + 0xB0) = s_runs[i].left > HELD ? s_runs[i].left : HELD;
    else
        GFLOAT(rider + 0xB0) = on || waited < LINGER ? HELD : 0;
    Challenge_Line(&s_challenge, &s_runs[i], line, sizeof line);
    if (line[0])
        say(race, rider, line);
}
