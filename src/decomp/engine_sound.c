/* The engine synthesizer: see engine_sound.h. */
#include "engine_sound.h"

#include <math.h>
#include <stddef.h>
#include <stdlib.h>
#include <string.h>

#define RATE 48000.0
#define TURN 6.283185307179586
/* The game's own engine loops, in 16-bit units: 12000 to 19000 as they are, 10000 to 12600 without what lies too deep to be
 * heard well. This is between the two, and a made engine is measured the same way: by its plain level alone a deep engine
 * came out a quarter as loud as it should. */
#define LOUDNESS 13000.0
#define DEEP 158.5                      /* Hz under which the ear hears less and less */
#define MOST 80000.0                    /* past 16 bits: in the game it is turned down to a tenth or so before it is mixed */

static const struct { const char *name; size_t at; double usual, low, high, unit; } s_dials[] = {
#define DIAL(field, usual, low, high, unit) { #field, offsetof(EngineDials, field), usual, low, high, unit }
    DIAL(volume, 100, 0, 200, .01), DIAL(recorded, 0, 0, 100, .01), DIAL(firing, 80, 0, 100, .01),
    DIAL(lumpy, 20, 0, 100, .01), DIAL(growl, 50, 0, 100, .01), DIAL(rasp, 30, 0, 100, .01),
    DIAL(knock, 0, 0, 100, .01), DIAL(whine, 0, 0, 100, .01), DIAL(air, 15, 0, 100, .01),
    DIAL(pops, 15, 0, 100, .01), DIAL(cylinders, 1, 1, 12, 1), DIAL(strokes, 4, 2, 4, 1),
    DIAL(idle, 1400, 200, 6000, 1), DIAL(top, 9000, 1000, 24000, 1),
};
#define DIALS (sizeof s_dials / sizeof s_dials[0])

static double *dial(EngineDials *d, size_t i)
{
    return (double *)((char *)d + s_dials[i].at);
}

void EngineSound_Read(EngineDials *d, const char *text)
{
    size_t i;

    memset(d, 0, sizeof *d);
    for (i = 0; i < DIALS; i++)
        *dial(d, i) = s_dials[i].usual * s_dials[i].unit;
    while (*text) {
        size_t n;
        while (*text == ' ' || *text == '\t' || *text == ',')
            text++;
        n = strcspn(text, "= \t,\r\n");
        for (i = 0; i < DIALS; i++)
            if (n && text[n] == '=' && strlen(s_dials[i].name) == n && !strncmp(text, s_dials[i].name, n)) {
                double value = atof(text + n + 1);
                if (value == value)
                    *dial(d, i) = value * s_dials[i].unit;
            }
        text += strcspn(text, " \t,\r\n");
        if (*text == '\r' || *text == '\n')
            break;
    }
}

static double between(double x, double low, double high)
{
    return x < low ? low : x > high ? high : x;
}

/* -1 to 1 */
static double noise(EngineSound *s)
{
    s->noise ^= s->noise << 13;
    s->noise ^= s->noise >> 17;
    s->noise ^= s->noise << 5;
    return (double)s->noise / 2147483648.0 - 1.0;
}

/* a band-pass: `f` is 2 sin(pi hz / rate), `damp` one over its sharpness */
static double band(double state[2], double in, double f, double damp)
{
    double high;

    state[0] += f * state[1];
    high = in - state[0] - damp * state[1];
    state[1] += f * high;
    return state[1];
}

static double tuned(double hz)
{
    return 2.0 * sin(TURN / 2.0 * hz / RATE);
}

void EngineSound_Begin(EngineSound *s)
{
    memset(s, 0, sizeof *s);
    s->noise = 0x9E3779B9u;
}

void EngineSound_Render(EngineSound *s, const EngineDials *d, double revs, double load, float *out, int count)
{
    int cylinders = (int)d->cylinders, i;
    double low_f = tuned(150.0 - 85.0 * d->growl), body_f = tuned(300.0 + 260.0 * d->rasp), tick_f = tuned(2300.0);
    double per_cycle = d->strokes / 2.0;        /* turns of the crank in one cycle */

    revs = between(revs, 0.0, 1.0);
    load = between(load, 0.0, 1.0);
    if (!s->begun) {
        s->begun = 1;
        s->revs = revs;
        s->load = load;
    }
    for (i = 0; i < count; i++) {
        double turns, fires, x, y, hiss, wide;

        s->revs += (revs - s->revs) * 0.0006;           /* about 35 ms */
        s->load += (load - s->load) * 0.0010;
        turns = (d->idle + (d->top - d->idle) * s->revs) / 60.0;
        fires = turns * cylinders / per_cycle;
        s->cycle += turns / per_cycle / RATE;
        /* a lumpy engine fires at uneven times and with uneven strength */
        if (s->cycle * cylinders >= s->next + s->lean[s->next]) {
            double strength = (0.55 + 0.45 * s->load) * (1.0 - 0.6 * d->lumpy * (0.5 + 0.5 * noise(s)));
            s->pulse += strength;
            s->clatter = strength;
            if (s->load < 0.2 && s->revs > 0.3 && noise(s) > 1.0 - 0.10 * d->pops)
                s->bang = 0.7 + 0.3 * noise(s);
            s->lean[s->next] = d->lumpy * ((s->next & 1 ? 0.35 : 0.0) + 0.06 * (1.0 + noise(s)));
            if (++s->next >= cylinders)
                s->next = 0;
        }
        if (s->cycle >= 1.0) {
            s->cycle -= 1.0;
            s->next = 0;
        }
        wide = noise(s);
        /* the bang in the cylinder: gone in 4 ms, sooner when the next one is close */
        s->pulse *= 1.0 - (fires > 90.0 ? fires * 2.8 : 250.0) / RATE;
        s->clatter *= 1.0 - 420.0 / RATE;
        s->bang *= 1.0 - 60.0 / RATE;
        /* the closer the bangs, the less there is of each: made up for, so that an engine is not quieter flat out */
        x = s->pulse * (1.0 + 0.35 * wide) * sqrt(1.0 + fires / 100.0);
        /* the exhaust: a low note, a body, and the bare bang */
        y = d->firing * (band(s->low, x, low_f, 0.35) * (0.5 + 1.9 * d->growl) + band(s->body, x, body_f, 0.8) * 0.9
                         + x * 0.15);
        if (d->rasp > 0.0) {
            double torn = tanh(y * (2.0 + 9.0 * d->rasp) * (0.5 + 0.5 * s->load));
            s->edge += (torn - s->edge) * 0.10;
            y += d->rasp * 0.55 * (torn - s->edge) * d->firing;
        }
        y += d->knock * 2.2 * (1.0 - 0.5 * s->revs) * band(s->tick, wide * s->clatter, tick_f, 0.35);
        s->boom += (wide * s->bang - s->boom) * 0.09;
        y += d->pops * 5.0 * s->boom;
        /* an electric motor, or gears: it sings with the revs and nearly stops at rest */
        if (d->whine > 0.0) {
            static const double ratio[3] = { 6.0, 12.07, 23.9 }, part[3] = { 1.0, 0.45, 0.22 };
            double sing = 0.0;
            int k;
            for (k = 0; k < 3; k++) {
                double hz = turns * ratio[k];
                s->whine[k] += hz / RATE;
                s->whine[k] -= floor(s->whine[k]);
                if (hz < 9000.0)
                    sing += part[k] * sin(TURN * s->whine[k]);
            }
            y += d->whine * 0.42 * (0.06 + 0.94 * s->revs) * (0.35 + 0.65 * s->load) * sing;
        }
        hiss = band(s->hiss, wide, tuned(900.0 + 2600.0 * s->revs), 0.9);
        y += d->air * 0.55 * (0.1 + 0.9 * s->revs) * (0.25 + 0.75 * s->load) * hiss;
        s->dc += (y - s->dc) * 0.003;
        y = (y - s->dc) * d->level;
        out[i] = (float)(MOST * tanh(y / MOST));
    }
}

void EngineSound_Prepare(EngineDials *d)
{
    static const double revs[3] = { 0.08, 0.35, 0.8 };
    EngineSound s;
    float out[256];
    double sum = 0.0, heard = 0.0, keep = exp(-TURN * DEEP / RATE);
    size_t i;
    int pass, k, n = 0;

    for (i = 0; i < DIALS; i++)
        *dial(d, i) = between(*dial(d, i), s_dials[i].low * s_dials[i].unit, s_dials[i].high * s_dials[i].unit);
    d->cylinders = floor(d->cylinders + 0.5);
    d->strokes = d->strokes < 3.0 ? 2.0 : 4.0;
    if (d->top < d->idle * 1.2)
        d->top = d->idle * 1.2;
    d->level = 10.0;                      /* low, so that the limit below has no part in it */
    for (pass = 0; pass < 3; pass++) {
        double high = 0.0, before = 0.0;
        EngineSound_Begin(&s);
        for (k = 0; k < 40; k++) {              /* a fifth of a second at each */
            EngineSound_Render(&s, d, revs[pass], 0.8, out, 256);
            for (i = 0; i < 256; i++) {
                high = keep * (high + out[i] - before);
                before = out[i];
                if (k < 8)
                    continue;
                sum += (double)out[i] * out[i];
                heard += high * high;
                n++;
            }
        }
    }
    sum = sqrt(sqrt(sum / n) * sqrt(heard / n));
    d->level = sum > .01 ? 10.0 * LOUDNESS / sum : 0.0;
    if (d->level > 200000.0)                     /* everything turned down stays quiet */
        d->level = 200000.0;
}
