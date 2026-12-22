/* pace.c against a made-up game and screen: how evenly the motion runs on the screen.
 * Built and run by tools/test_smooth.py. OLD_PACE compares with the way before it. */
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include "../src/render/pace.h"

static double uneven(double most) { return most * ((rand() % 2001) / 1000.0 - 1); }

typedef struct { const char *name; double screen; double draw, draw_uneven, game_uneven, hiccup; int variable; double cap; } Case;

/* The game readies frame n at sent[n]. A picture is begun when the one before has gone to
 * the screen, takes a while to draw, and is seen at the next refresh (or at once on a
 * screen with a variable rate). What it shows is compared with an even motion. */
static int run(const Case *c, double most_rms, int seconds)
{
    static double sent[20000];
    double now = 100, seen_before = 0, shown_before = 0, sum = 0, worst = 0, back = 0, offset = 0, step = 1000.0 / c->screen, free_at = 0, due = 0;
    int frames = seconds * 60 + 30, n, taken = 0, count = 0, repeated = 0, late = 0;
    Pace p;

    srand(5);
    Pace_Start(&p);
    for (n = 0; n < frames; n++)
        sent[n] = 115 + n * 1000.0 / 59.94 + uneven(c->game_uneven) + (n % 97 == 50 ? c->hiccup : 0);
#ifdef OLD_PACE
    double begun = 0, period = 1000.0 / 60, sent_before = 0;
#endif
    while (now < 100 + seconds * 1000.0) {
        double moment, part, seen, shows, waiting = 0;
        if (c->cap > 0) {                   /* our own timer holds the rate */
            if (due < now) due = now;
            now = due + fabs(uneven(.3));
            due += 1000 / c->cap;
        }
        for (n = taken; n < frames && sent[n] <= now; n++) waiting++;
        while (waiting > 2) { taken++; waiting--; late++; }     /* the game had no room for it */
#ifdef OLD_PACE
        if (waiting) {
            double s = sent[taken++], expected = begun + period;
            if (s - sent_before < 50) period += .05 * (s - sent_before - period);
            sent_before = s;
            begun = fabs(s - expected) > period ? s : expected + .1 * (s - expected);
        }
        part = (now - begun) / period;
        part = part < 0 ? 0 : part > 1 ? 1 : part;
        moment = now; (void)moment;
#else
        moment = Pace_Moment(&p, now);
        if (Pace_Next(&p, moment, (int)waiting)) Pace_Took(&p, sent[taken++]);
        part = Pace_Part(&p, moment);
#endif
        shows = (taken - 2 + part) * 1000 / 59.94;              /* game time on the picture */
        now += c->draw + uneven(c->draw_uneven);
        if (c->variable) seen = now > free_at ? now : free_at;
        else seen = ceil(now / step) * step;
        if (seen <= seen_before) seen = seen_before + step;
        free_at = seen + step;
        now = seen + fabs(uneven(.2));                          /* the driver lets us go on */
        if (seen > 3000) {
            double off = shows - seen;
            if (!count) offset = off;
            offset += .01 * (off - offset);                     /* how late it is, on the whole */
            off -= offset;
            sum += off * off;
            if (fabs(off) > worst && seen > 4000) worst = fabs(off);
            if (shows < shown_before) back = shown_before - shows > back ? shown_before - shows : back;
            if (shows == shown_before) repeated++;
            count++;
        }
        seen_before = seen;
        shown_before = shows;
    }
    sum = sqrt(sum / count);
    printf("%-52s %5d pictures: off by %.2f ms, at most %.1f; back by %.2f; %d shown twice; %d frames lost; %.1f ms behind\n", c->name, count, sum, worst, back,
           repeated, late, -offset - 15);
    return sum > most_rms || back > 0 || late > 0;
}

int main(void)
{
    static const Case CASES[] = {
        { "144 Hz screen, even game", 144, 3, .5, .3, 0, 0, 0 },
        { "144 Hz screen, uneven game", 144, 3, 1, 2, 0, 0, 0 },
        { "144 Hz screen, uneven game that hangs at times", 144, 3, 1, 2, 9, 0, 0 },
        { "60 Hz screen", 60, 4, 1, 1.5, 0, 0, 0 },
        { "75 Hz screen", 75, 4, 1, 1.5, 0, 0, 0 },
        { "120 Hz screen, our timer at 120", 120, 3, .5, 1, 0, 0, 120 },
        { "240 Hz screen", 240, 2, .5, 1, 0, 0, 0 },
        { "variable rate screen, 85 to 120 a second", 165, 10, 1.6, 1.5, 0, 1, 0 },
    };
    int i, bad = 0;

    for (i = 0; i < (int)(sizeof CASES / sizeof *CASES); i++)
        bad |= run(&CASES[i], i == 7 ? 1.2 : i == 2 ? 1.0 : .5, 40);
    printf(bad ? "FAILED\n" : "ok\n");
    return bad;
}
