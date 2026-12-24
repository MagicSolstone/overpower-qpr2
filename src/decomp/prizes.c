/* Prizes of challenges of your own.
 *
 * A challenge.txt may have "prize MEDAL KIND NAME" lines: whoever gets that medal or a better one there opens a rider, a
 * vehicle or a map. Nothing is saved for it. Whether a prize is won follows from the medals in the challenge's best results
 * (records\<map>.challenge.txt), so results from before there was a prize count too, and the game's own profile and what it
 * unlocks are left alone. Only what was added can be a prize, never the game's own riders and vehicles.
 *
 * Nothing may stay shut for good: a prize whose challenge is no longer there is open, and so is one whose challenge can
 * only be reached through a prize that waits for this one. */
#include <stdio.h>
#include <string.h>
#include "prizes.h"

#define MAPS 128
#define ADDED_RIDERS 24         /* the number of the first rider and vehicle that are not the game's */
#define ADDED_VEHICLES 11

int Riders_Count(void);
const char *Riders_ExtraName(int extra);
int Vehicles_Count(void);
const char *Vehicles_ExtraTitle(int extra);
const char *Vehicles_NameOf(int index);
int QuickStart_Choosing(void);

static struct {
    char folder[64], title[64];
    int medal, prizes, reachable;
    Prize prize[CHALLENGE_PRIZES];
} s_map[MAPS];
static int s_maps, s_settled;

static const char *const MEDAL[4] = { "", "BRONZE", "SILVER", "GOLD" };

void Prizes_AddMap(const char *folder, const char *title, const Challenge *challenge, int medal)
{
    if (s_maps == MAPS)
        return;
    memset(&s_map[s_maps], 0, sizeof s_map[0]);
    snprintf(s_map[s_maps].folder, sizeof s_map[0].folder, "%s", folder);
    snprintf(s_map[s_maps].title, sizeof s_map[0].title, "%s", title);
    if (challenge) {
        s_map[s_maps].medal = medal;
        s_map[s_maps].prizes = challenge->prizes;
        memcpy(s_map[s_maps].prize, challenge->prize, sizeof s_map[0].prize);
    }
    s_maps++;
    s_settled = 0;
}

/* Which maps can be come to at all: those that are nobody's prize, and what can be won on those, and so on. */
static void settle(void)
{
    int i, k, p, more = 1;

    if (s_settled)
        return;
    s_settled = 1;
    for (i = 0; i < s_maps; i++) {
        s_map[i].reachable = 1;
        for (k = 0; k < s_maps; k++)
            for (p = 0; p < s_map[k].prizes; p++)
                if (s_map[k].prize[p].kind == PRIZE_MAP && !strcmp(s_map[k].prize[p].name, s_map[i].folder))
                    s_map[i].reachable = 0;
    }
    while (more)
        for (more = 0, k = 0; k < s_maps; k++)
            for (p = 0; s_map[k].reachable && p < s_map[k].prizes; p++)
                for (i = 0; i < s_maps; i++)
                    if (!s_map[i].reachable && s_map[k].prize[p].kind == PRIZE_MAP
                        && !strcmp(s_map[k].prize[p].name, s_map[i].folder))
                        s_map[i].reachable = more = 1;
}

static void capitals(char *text)
{
    for (; *text; text++)
        *text = *text == '_' ? ' ' : *text >= 'a' && *text <= 'z' ? (char)(*text - 32) : *text;
}

int Prizes_Locked(int kind, const char *name, char *why, size_t size)
{
    int k, p, from = -1, medal = 0;

    if (QuickStart_Choosing())
        return 0;                       /* the Studio's "Test in game" may use anything */
    settle();
    for (k = 0; k < s_maps; k++)
        for (p = 0; p < s_map[k].prizes; p++) {
            const Prize *one = &s_map[k].prize[p];

            if (one->kind != kind || strcmp(one->name, name) || !s_map[k].reachable)
                continue;
            if (s_map[k].medal >= one->medal)
                return 0;
            if (from < 0)
                from = k, medal = one->medal;
        }
    if (from < 0)
        return 0;
    if (why && size) {
        snprintf(why, size, "%s ON %s", MEDAL[medal], s_map[from].title);
        capitals(why);
    }
    return 1;
}

/* What the screens call a prize; 0 when there is no such thing (any more). */
static int title_of(const Prize *prize, char *out, size_t size)
{
    int i, n;

    *out = 0;
    if (prize->kind == PRIZE_RIDER)
        for (i = 0, n = Riders_Count() - ADDED_RIDERS; i < n; i++)
            if (!strcmp(Riders_ExtraName(i), prize->name))
                snprintf(out, size, "%s", Riders_ExtraName(i));
    if (prize->kind == PRIZE_VEHICLE)
        for (i = 0, n = Vehicles_Count() - ADDED_VEHICLES; i < n; i++)
            if (!strcmp(Vehicles_NameOf(ADDED_VEHICLES + i), prize->name))
                snprintf(out, size, "%s", Vehicles_ExtraTitle(i));
    if (prize->kind == PRIZE_MAP)
        for (i = 0; i < s_maps; i++)
            if (!strcmp(s_map[i].folder, prize->name))
                snprintf(out, size, "%s", s_map[i].title);
    capitals(out);
    return *out != 0;
}

int Prizes_Won(const char *folder, int medal, char *news, size_t size)
{
    int k, p, i, count = 0, shut[CHALLENGE_PRIZES] = { 0 };
    char title[64];

    *news = 0;
    for (k = 0; k < s_maps && strcmp(s_map[k].folder, folder); k++)
        ;
    if (k == s_maps || medal <= s_map[k].medal)
        return 0;
    for (p = 0; p < s_map[k].prizes; p++)
        shut[p] = Prizes_Locked(s_map[k].prize[p].kind, s_map[k].prize[p].name, NULL, 0);
    s_map[k].medal = medal;
    for (p = 0; p < s_map[k].prizes; p++) {
        const Prize *one = &s_map[k].prize[p];

        for (i = 0; i < p; i++)
            if (s_map[k].prize[i].kind == one->kind && !strcmp(s_map[k].prize[i].name, one->name))
                break;
        if (i < p || !shut[p] || Prizes_Locked(one->kind, one->name, NULL, 0) || !title_of(one, title, sizeof title))
            continue;
        fprintf(stderr, "[PRIZE] %s is open\n", title);
        if (strlen(news) + strlen(title) + 6 < size)
            sprintf(news + strlen(news), "%s%s", count ? " AND " : "", title);
        count++;
    }
    return count;
}

int Prizes_Tell(const char *folder, int n, char *medal, char *thing, size_t size, int *won)
{
    int k, p;

    for (k = 0; k < s_maps && strcmp(s_map[k].folder, folder); k++)
        ;
    for (p = 0; k < s_maps && p < s_map[k].prizes; p++) {
        if (!title_of(&s_map[k].prize[p], thing, size) || n--)
            continue;
        *won = s_map[k].medal >= s_map[k].prize[p].medal;
        snprintf(medal, size, "%s %s", MEDAL[s_map[k].prize[p].medal], *won ? "WON" : "WINS");
        return 1;
    }
    return 0;
}
