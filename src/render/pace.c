/* See pace.h. */
#include <math.h>
#include <string.h>
#include "pace.h"

#define MOST_SPARE 6.0          /* ms: how late the picture may be made to be on time */

void Pace_Start(Pace *p)
{
    memset(p, 0, sizeof *p);
    p->period = 1000.0 / 60;
    p->part = 1;
}

/* On a screen that shows them at even times, pictures begun a little early or late are for
 * the moment they were due. When one was missed the clock starts from here again. A
 * screen with a variable rate shows each when it is ready, so there it is just now. */
double Pace_Moment(Pace *p, double now)
{
    double took = now - p->shown, off = took - p->every;

    if (!p->shown || took > 100 || took < 0) {
        p->every = p->rough = 0;
        return p->shown = now;
    }
    p->rough += 0.03 * (fabs(off) - p->rough);
    if (!p->every || fabs(off) > 0.35 * p->every || p->rough > 0.06 * p->every) {
        p->every = p->every ? p->every + 0.1 * off : took;
        return p->shown = now;
    }
    p->every += 0.05 * off;
    return p->shown = p->shown + p->every + 0.15 * off;
}

int Pace_Next(const Pace *p, double moment, int waiting)
{
    if (!waiting)
        return 0;
    /* The frame before is shown to its end first. If two are waiting the game is ahead. */
    return waiting > 1 || p->frames < 2 || moment >= p->began + p->period + p->spare;
}

void Pace_Took(Pace *p, double sent)
{
    double due = p->began + p->period, late = sent - due, wanted;

    if (!p->frames || fabs(late) > 1.5 * p->period) {
        p->began = sent;                /* the first, or the game stood still (loading) */
        p->frames = p->frames < 3 ? p->frames + 1 : 3;
        return;
    }
    p->began = due + 0.05 * late;       /* follow the game's clock without its unevenness */
    p->period += 0.005 * late;
    if (p->period < 15 || p->period > 40)
        p->period = p->period < 15 ? 15 : 40;
    if (p->frames < 3)
        p->frames++;
    wanted = late > MOST_SPARE ? MOST_SPARE : late > 0 ? late : 0;
    /* a spare that jumped would show as a stutter of its own */
    p->spare += wanted > p->spare ? 0.1 * (wanted - p->spare) : 0.003 * (wanted - p->spare);
}

double Pace_Part(Pace *p, double moment)
{
    double part = (moment - p->began - p->spare) / p->period;

    return p->part = part < 0 ? 0 : part > 1 ? 1 : part;
}
