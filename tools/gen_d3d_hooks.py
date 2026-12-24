"""Write src/render/d3d_hooks.c from symbols/graphics.csv.

The lifter calls `sub_XXXXXXXX_enter` at the top of the recompiled function, so
each named graphics function can be watched without being replaced. The lifter
finds these definitions by text, which is why they are written out one by one.
"""
import csv
from pathlib import Path

root = Path(__file__).resolve().parent.parent
with open(root / "symbols/graphics.csv", newline="") as f:
    rows = list(csv.DictReader(f))

out = ["/* Written by tools/gen_d3d_hooks.py from symbols/graphics.csv. Do not edit. */",
       '#include "d3d_trace.h"', "",
       f"const D3DFunction d3d_functions[] = {{"]
for r in rows:
    registers = r["registers"].split()
    out.append(f'    {{ "{r["name"]}", {int(r["stack_args"])}, '
               f'{int("ecx" in registers)}, {int("edx" in registers)} }},')
out += ["};", f"const int d3d_function_count = {len(rows)};", ""]
for i, r in enumerate(rows):
    out.append(f"void sub_{r['address']}_enter(void) {{ D3DTrace_Call({i}); }}")

# Menu functions watched for the custom track switch (custom_tracks.c). They
# are here because the lifter reads entry hooks from this one file.
out += ["",
        "/* the menus: a page being made, and a game mode starting */",
        '#include "custom_tracks.h"',
        "void sub_00037010_enter(void) { CustomTracks_Page(); }",
        "void sub_0004FAD0_enter(void) { CustomTracks_PageMade(); }",
        "void sub_000AC190_enter(void) { CustomTracks_OffRoute(); }",
        "void sub_0011E860_enter(void) { CustomTracks_Mode(); }",
        "void sub_000BBEE0_enter(void) { CustomTracks_BeforeRace(); }",
        # the matrix copy, watched for the Studio's stretched shapes (custom_tracks.c)
        "void sub_00019100_enter(void) { CustomTracks_ObjectStretch(); }",
        # the player's records being saved, loaded or reset (custom_records.c)
        '#include "custom_records.h"',
        "void sub_00012B50_enter(void) { CustomRecords_Serialize(); }",
        # ... each list saves and loads itself too: track slots, freestyle, the third
        "void sub_00014E40_enter(void) { CustomRecords_Serialize(); }",
        "void sub_00017DF0_enter(void) { CustomRecords_Serialize(); }",
        "void sub_00017BE0_enter(void) { CustomRecords_Serialize(); }",
        "void sub_00012B10_enter(void) { CustomRecords_Reset(); }",
        # the options menu: a "Graphics" entry in the game's own list (menu_gfx.c)
        "void MenuGfx_Button(void);",
        "void MenuGfx_AddChild(void);",
        "void MenuGfx_Handler(void);",
        "void MenuGfx_Factory(void);",
        "void MenuGfx_Route(void);",
        "void sub_000BCBD0_enter(void) { MenuGfx_Route(); }",
        "void sub_00037920_enter(void) { MenuGfx_Factory(); }",
        "void sub_00035E90_enter(void) { MenuGfx_Button(); }",
        "void sub_0010FAA0_enter(void) { MenuGfx_AddChild(); }",
        "void sub_000BA860_enter(void) { MenuGfx_Handler(); }",
        # more vehicles than eleven: the vehicle manager's allocation is made bigger (vehicles_ext.c)
        "void Vehicles_Alloc(void);",
        "void sub_0012B267_enter(void) { Vehicles_Alloc(); }",
        # ... and the ATV Select screen's picture widgets and ring (vehicle_select.c)
        "void Vehicles_FreePictures(void);",
        "void Vehicles_RingCount(void);",
        "void sub_00065030_enter(void) { Vehicles_FreePictures(); }",
        "void sub_00039DA0_enter(void) { Vehicles_RingCount(); }",
        "void Vehicles_CarouselCount(void);",
        "void sub_00057B40_enter(void) { Vehicles_CarouselCount(); }",
        # a vehicle's own wheels (vehicles_ext.c)
        "void Vehicles_Wheel(void);",
        "void sub_000358B0_enter(void) { Vehicles_Wheel(); }",
        # the text of a locked copy on the ATV Select screen (vehicle_select.c)
        "void Vehicles_LockedText(void);",
        "void sub_0010FCF0_enter(void) { Vehicles_LockedText(); }",
        # the rider select page and the rider manager (rider_select.c)
        "void Riders_PageInit(void);",
        "void sub_0005F310_enter(void) { Riders_PageInit(); }",
        "void Riders_RingAngle(void);",
        "void Riders_RingPlace(void);",
        "void sub_00038B20_enter(void) { Riders_RingAngle(); }",
        "void sub_00038B90_enter(void) { Riders_RingPlace(); }",
        "void sub_00038EA0_enter(void) { Riders_RingPlace(); }",
        # the rider of a profile (rider_profile.c)
        "void Riders_ProfilePage(void);",
        "void Riders_ProfileChosen(void);",
        "void sub_0005D4D0_enter(void) { Riders_ProfilePage(); }",
        "void sub_000BB150_enter(void) { Riders_ProfileChosen(); }"]

# The DirectSound calls the project's sound mixer listens to (audio_game.c).
out += ["",
        "/* the game's sound calls, for the project's mixer */",
        '#include "audio_game.h"']
for address, name in (("0013EDD5", "SetFormat"), ("0013F5A5", "SetData"),
                      ("0013EEE7", "SetPlayRegion"), ("0013E2C9", "SetLoopRegion"),
                      ("0013E24D", "Play"), ("0013E271", "Stop"),
                      ("0013E289", "Stop"), ("0013E2AD", "Pause"),
                      ("0013E1F9", "SetVolume"), ("0013E215", "SetPitch"),
                      ("0013E231", "SetHeadroom"), ("0013EE39", "SetMode"),
                      ("0013EE15", "SetMinDistance"), ("0013EDF1", "SetMaxDistance"),
                      ("0013EE59", "SetPosition"),
                      # music: stream creation, then the game's own pump,
                      # packet hand-over and destructor
                      ("0013FAFF", "StreamCreate"), ("000897C0", "StreamPump"),
                      ("000895C0", "StreamPacket"), ("00089980", "StreamNextSong"),
                      ("0013E30A", "StreamPitch"), ("00089130", "StreamDestroy")):
    out.append(f"void sub_{address}_enter(void) {{ AudioGame_{name}(); }}")

# The game's music code, logged with QPR2_MUSIC_DEBUG=1 (music_debug.c).
out += ["",
        "/* the game's music functions, for the log of how it chooses songs */"]
# Race music: the pack's extra songs join the playlist first (music_extra.c).
out += ["void MusicExtra_Race(void);",
        "void Music_DebugSetup(void);",
        "void sub_000B04C0_enter(void) { MusicExtra_Race(); Music_DebugSetup(); }"]
for address, name in (("000B0290", "Start"), ("000B03E0", "Stop"),
                      ("000AE610", "Track"),
                      ("00089C50", "Open"), ("000AE300", "List")):
    out.append(f"void Music_Debug{name}(void);")
    out.append(f"void sub_{address}_enter(void) {{ Music_Debug{name}(); }}")

target = root / "src/render/d3d_hooks.c"
target.parent.mkdir(parents=True, exist_ok=True)
target.write_text("\n".join(out) + "\n", encoding="utf-8")
print(f"{len(rows)} hooks written to {target.relative_to(root)}")
