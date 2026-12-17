/* The player's records, for custom maps.
 *
 * The game keeps every record the player has set in one object, which is what it
 * saves to the profile: lap and trick records per track slot, the freestyle
 * score table and the time trial best five of every slot. A custom map plays in an original track's
 * slot, so while one is chosen that object holds the map's own records instead,
 * kept in mods\records\<folder>.txt. The player's own are put back before the
 * game saves, loads or resets them, so the profile never sees a custom map's. */
#ifndef QPR2_CUSTOM_RECORDS_H
#define QPR2_CUSTOM_RECORDS_H

#include <stdint.h>

/* Once a game frame, and whenever the choice changes. `folder` is the chosen
 * map's folder under mods\tracks, or NULL for the originals. `file` is where
 * its records are kept; `slot` and `settings` (the map's own track settings, 19
 * records of 700 bytes, or NULL) give a new map its starting records. */
void CustomRecords_Frame(const char *folder, const char *file, int slot, uint32_t settings);

/* The game's records to the log, with QPR2_RECORDS_DEBUG=1. */
void CustomRecords_Log(const char *why);

/* Entry hooks: the records being written to or read from the save (0x00012B50 for
 * all of them; 0x00014E40, 0x00017DF0 and 0x00017BE0 for one list, which is what
 * a save calls), and being reset (0x00012B10). */
void CustomRecords_Serialize(void);
void CustomRecords_Reset(void);

#endif
