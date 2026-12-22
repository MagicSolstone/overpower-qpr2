/* Frame rate and physics rate settings. A PC addition, not game code. */
#ifndef QPR2_RATES_H
#define QPR2_RATES_H

/* Read the settings. Call before the runtime shows its first frame. */
void Rates_Init(void);
/* Chosen frames per second, 0 if the game's own timing is used. */
int Rates_Frame(void);
/* Race steps per second to use, 0 to leave the game's value. */
int Rates_Physics(void);
/* Pictures a second to smooth the motion up to, 0 if it is not smoothed. */
int Rates_Output(void);
/* As many as the screen takes: with V-Sync showing one waits for it, and this is only the most. */
#define RATES_SCREEN 360
/* Only when Rates_Frame() is not 0. Rates_Sleep sleeps through most of the wait
 * for the next frame; the game's own wait then covers the rest, so no frame is
 * shorter than asked. Call Rates_FrameStarted after that wait. */
void Rates_Sleep(void);
void Rates_FrameStarted(void);

#endif
