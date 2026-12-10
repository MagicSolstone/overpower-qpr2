/* Per-vehicle rider poses.
 *
 * The riding pose is three animation files shared by every vehicle. A mod can
 * give a vehicle its own copy as Animations/Vehicle/<Name>/Generic/<file>; the
 * file overlay (xboxrecomp-file-overlay.patch) asks this module which vehicle
 * is the player's whenever the game opens an Animations\Generic file, and
 * tries that folder first. One animation set is shared by every rider in a
 * race, so the player's vehicle decides for all of them.
 *
 * The animations are loaded before the racers exist, so the choice is read
 * from the player's race setup: the object at global 0x1D8634 keeps the chosen
 * vehicle's index at +0x38 (the same field sub_00025FA0 multiplies by the
 * record size). Vehicle records are 0x478 bytes in the array at global
 * 0x1DA128, with the name's address at +0x1C. */
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include "guest.h"

#define SETUP_OBJECT  0x1D8634u
#define VEHICLE_ARRAY 0x1DA128u
#define RECORD_SIZE   0x478u
#define VEHICLES      11u

void xbox_set_vehicle_resolver(const char *(*resolver)(void));

static int plausible(uint32_t address)
{
    return address >= 0x10000 && address < 0x4000000 - 0x500;
}

const char *VehiclePose_Name(void)
{
    static char name[40];
    uint32_t setup = G32(SETUP_OBJECT), base = G32(VEHICLE_ARRAY), index, p;
    const char *s;

    if (!plausible(setup) || !plausible(base))
        return NULL;
    index = G32(setup + 0x38);
    if (index >= VEHICLES)
        return NULL;
    p = G32(base + index * RECORD_SIZE + 0x1C);
    if (!plausible(p))
        return NULL;
    s = (const char *)((uintptr_t)p + g_xbox_mem_offset);
    snprintf(name, sizeof name, "%.38s", s);
    return name[0] ? name : NULL;
}

void VehiclePose_Init(void)
{
    xbox_set_vehicle_resolver(VehiclePose_Name);
}
