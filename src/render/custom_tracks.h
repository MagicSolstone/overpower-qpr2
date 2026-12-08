/* The custom track switch in the game's menus. */
#ifndef QPR2_CUSTOM_TRACKS_H
#define QPR2_CUSTOM_TRACKS_H

/* Reads the custom tracks in QPR2_TRACKS; does nothing if there are none. */
void CustomTracks_Init(void);

/* Once a game frame, on the game's thread. */
void CustomTracks_Frame(void);

/* Entry hooks on game functions (see tools\gen_d3d_hooks.py). */
void CustomTracks_Page(void);
void CustomTracks_Mode(void);

#endif
