/* Where the project's sound mixer listens to the game. Each function is the
 * entry hook of one DirectSound call the game's sound code makes: it reads the
 * arguments and lets the original run. The project's mixer plays the sound and
 * the original is turned all the way down; with QPR2_SOUND=original every hook
 * returns at once instead. Video sound is not touched. */
#ifndef QPR2_AUDIO_GAME_H
#define QPR2_AUDIO_GAME_H

void AudioGame_SetFormat(void);
void AudioGame_SetData(void);
void AudioGame_SetPlayRegion(void);
void AudioGame_SetLoopRegion(void);
void AudioGame_Play(void);
void AudioGame_Stop(void);
void AudioGame_Pause(void);
void AudioGame_SetVolume(void);
void AudioGame_SetPitch(void);
void AudioGame_SetHeadroom(void);
void AudioGame_SetMode(void);
void AudioGame_SetMinDistance(void);
void AudioGame_SetMaxDistance(void);
void AudioGame_SetPosition(void);

/* Around the game's own setting of an engine's sound (0x000B1690). */
void AudioGame_EngineEnter(void);
void AudioGame_EngineLeave(void);
/* Around its setting of one tyre's (0x000B1940). */
void AudioGame_TyreEnter(void);
void AudioGame_TyreLeave(void);

void AudioGame_SetMusicLevel(float level);       /* 0 to 1, from the in-game options screen */

/* Music: three of the game's own functions and the stream's creation. */
void AudioGame_StreamCreate(void);
void AudioGame_StreamPump(void);
void AudioGame_StreamNextSong(void);
void AudioGame_StreamPitch(void);
void AudioGame_StreamPacket(void);
void AudioGame_StreamDestroy(void);

#endif
