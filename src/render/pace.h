/* Which moment each picture shows, when more (or other) pictures are drawn than the game
 * makes frames. The game's frames come about every 1/60 s, a little early or late; the
 * pictures come when the screen is ready for them. Both are followed as steady clocks, or
 * their unevenness shows as motion that stutters. Times are in milliseconds. */
#ifndef QPR2_PACE_H
#define QPR2_PACE_H

typedef struct {
    double began;       /* when the frame being shown was due from the game */
    double period;      /* between the game's frames */
    double spare;       /* waited on top, so that a frame a little late is still in time */
    double shown;       /* the moment of the last picture */
    double every;       /* between pictures */
    double rough;       /* how much that differs from one to the next */
    double part;        /* how far to the newest frame the last picture was */
    int frames;         /* taken since the start, up to 3 */
} Pace;

void Pace_Start(Pace *p);
/* The moment a picture begun `now` is for. Call once for each picture, first. */
double Pace_Moment(Pace *p, double now);
/* Whether the frame that has come should be taken now. `waiting`: how many have. */
int Pace_Next(const Pace *p, double moment, int waiting);
/* It was taken; `sent` is when the game had it ready. */
void Pace_Took(Pace *p, double sent);
/* How far the picture is from the frame before to the newest, 0 to 1. */
double Pace_Part(Pace *p, double moment);

#endif
