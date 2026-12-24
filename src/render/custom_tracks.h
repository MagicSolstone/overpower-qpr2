/* The custom track switch in the game's menus. */
#ifndef QPR2_CUSTOM_TRACKS_H
#define QPR2_CUSTOM_TRACKS_H

#include <stddef.h>
#include <stdint.h>

/* Reads the custom tracks in QPR2_TRACKS; does nothing if there are none. */
void CustomTracks_Init(void);

/* Once a game frame, on the game's thread. */
void CustomTracks_Frame(void);

/* The list of custom tracks, as a picture to lay over the window (the same way
 * as the options screen). Returns 0 while it is closed. */
int CustomTracks_Panel(uint32_t *pixels, uint32_t room, uint32_t *width, uint32_t *height,
                       float *place);

/* The files folder of the custom track in front of the disc, or NULL. */
const char *CustomTracks_Files(void);

/* Entry hooks on game functions (see tools\gen_d3d_hooks.py). */
void CustomTracks_Page(void);
void CustomTracks_PageMade(void);
void CustomTracks_Mode(void);
/* The loading screen is about to be made. */
void CustomTracks_BeforeRace(void);
/* Your own shapes (mod_*) stretched along each side, not by the width alone. */
void CustomTracks_ObjectStretch(void);
/* A custom free-roam map has no route to stray from. */
void CustomTracks_OffRoute(void);
/* Whether the map in hand is a free-roam one of your own. */
int CustomTracks_FreeRoam(void);
/* Where the results of the challenge in hand are kept. Returns 0 if the map in hand has none. */
int CustomTracks_ChallengeFile(char *out, size_t size);
/* The folder of the map in hand, or NULL. */
const char *CustomTracks_Folder(void);
/* Somebody won a medal on it. */
void CustomTracks_Medal(int medal);

#endif
