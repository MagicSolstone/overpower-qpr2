/* An engine made of dials instead of a recording: firing pulses through an exhaust, with knock, whine, air and
 * pops. It knows nothing about the game. tools/engine_sound.js is the same thing for the Studio's preview: a change
 * here is a change there (tools/engine_sound_test.c prints samples to compare). */
#ifndef QPR2_ENGINE_SOUND_H
#define QPR2_ENGINE_SOUND_H

#include <stdint.h>

/* the amounts are 0 to 1 (volume to 2) */
typedef struct {
    double volume, recorded;            /* the whole; how much of the game's own recording stays */
    double firing, lumpy, growl, rasp, knock, whine, air, pops;
    double cylinders, strokes;          /* 1 to 12; 2 or 4 */
    double idle, top;                   /* revolutions a minute */
    double level;                       /* set by EngineSound_Prepare */
} EngineDials;

typedef struct {
    uint32_t noise;
    double revs, load, cycle, pulse, clatter, bang, lean[12], whine[3];
    double low[2], body[2], tick[2], hiss[2], boom, dc, edge;
    int next, begun;
} EngineSound;

/* Read "volume=100 growl=60 ..." (percent, and plain numbers for cylinders, strokes, idle and top); what is not
 * given has its usual value. */
void EngineSound_Read(EngineDials *d, const char *text);
/* Bring every value into its range and work out the level, so that all engines are about as loud. */
void EngineSound_Prepare(EngineDials *d);
void EngineSound_Begin(EngineSound *s);
/* The next `count` samples at 48 kHz, in 16-bit units; revs and load are 0 to 1. */
void EngineSound_Render(EngineSound *s, const EngineDials *d, double revs, double load, float *out, int count);

#endif
