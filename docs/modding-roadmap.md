# Map making and modding: roadmap (2026-12-09)

Aim: making a track or a mod is easy, the tools are rich, and the result is easy to
pass to someone else and to play in the real game.

## What exists

- A 3D map editor (`tools/track_editor.py`): objects, route, AI line, own shapes, new
  ground, track card picture (`docs/track-format.md`).
- Custom tracks in the game's own menus: race maps scroll in the Track Select strip after the originals, freestyle opens a list, challenge
  screens switch to yours with LB / RB (`src/render/custom_tracks.c`), up to 64.
- Our Graphics page inside the Options menu (`src/render/menu_gfx.c`), which also
  shows how to add pages and rows to the game's menus.
- **Mod packs (new, `tools/modpack.py`, Mods tab of the launcher):** a track is one
  `.qpr2mod` file. Install, Share, Remove, Open folder. Packs are checked before
  unpacking (no paths outside the folder, no links, size limits); tests in
  `tools/test_modpack.py`. A pack also carries your own shapes placed on the
  track; they go into `mods/models`, and one already there by that name stays.
  The library files you made them from are not carried (Export all has those).
- **Everything at once (2026-12-16):** Export all / Import all on the same tab writes and reads one `.qpr2setup`
  holding what the Studio made (maps, vehicles, riders, music, sounds, library), for moving between your own
  computers. Import replaces what is there after moving it to `mods-backups/<date>`, and changes nothing if a file
  is in use. It carries game data with your changes in it, so it is not for sharing with others.
- **The save travels too (2026-12-17):** the same file now holds the game save (`UDATA` and `TDATA` from the
  runtime's `hdd` folder) and the custom map records (`mods/records`). Import moves your own to
  `mods-backups/<date>` first; a file made before this leaves your save and records where they are. A save
  exported from a Windows install was imported on Linux and the game showed its profile; not tried the other
  way round.

## Next, in this order

1. **Track picker in the game.** Today LB / RB steps through tracks one at a time with
   a banner. Wanted: a list or grid of custom tracks with name, picture, author and
   mode, reached from the track screen, with the card picture shown large. Needs
   a new menu page (the Graphics page is the pattern). Reads `track.json`
   (`name`, `author`, `about`, `picture`), which the packs already carry.
2. **Editor round trip.** Make the editor read and write the launcher's mods folder
   (done: `QPR2_MODS_HOME`), add "Share" and "Test in game" buttons, and a
   problem checker (no start grid, no checkpoints, AI line missing, ground too
   big) before saving.
3. **Richer objects.** What a track can hold is limited by what we can place:
   ramps, jumps, rings and trial start / finish towers. Find which of these are
   existing models and boxes (placeable today), which need new triggers (rings,
   challenge begin and end), and which need game code (new animation).
4. **Mod kinds beyond tracks.** Textures, models, sounds and rider / quad skins
   as packs (`kind` in `mod.json`; unknown kinds are refused today).
5. **The real game.** See below.

## "Carry into the real game": two readings, to settle

- *Our native build*: packs install on Windows and Linux alike (done for tracks).
- *The original console game (or an emulator)*: the game reads loose files
  when `user.xml` says `mUseArchive="0"`, so a pack could become files patched into
  a copy of the disc image. The LB / RB switch and our menus are our code and
  would not exist there, so a track would replace one of the original slots. This is
  a separate exporter and has not been tried; it should wait until tracks are rich
  enough to be worth carrying.

## Known gaps

- The map editor needs the game's unpacked files next to the program, so it does not
  run from an AppImage yet.
- Packs hold only what the track changes. A track that needs another mod's models
  has no way to say so yet.
- Nothing is signed or scanned: a pack is only checked to be a well-formed track.

## Track list in the game (built 2026-12-09)

On the first freestyle and challenge screen, **Y** opens a list of your tracks for that mode, with the
original at the top. Up and down move, **A** picks, **B** or **Y** close. The right
side shows the track's card picture (read from its `.bog`, DXT1), its author and a
few lines about it (`author`, `about` in `track.json`, which packs write). It is an
overlay laid over the window like the F1 options screen (`CustomTracks_Panel` in
`custom_tracks.c`, drawn with `Overlay_Text` from `options_menu.c`), so it is the same
on Windows and Linux and follows any controller. The press that closes it is held
back from the game until released, so picking does not also confirm the track.
In challenge, LB / RB also step one at a time. Checked headless on Linux with three race tracks;
not yet checked on Windows, in freestyle or challenge, or with more than eight tracks
(it scrolls, untried).

## Editor: copy/paste, setting dropdowns, and the big-editor wishlist

Done: Ctrl+C / Ctrl+V on objects (the clipboard survives switching tracks); track
settings use dropdowns where the game has a closed list (sky, dirt texture, tyre type,
cloud layer, 0/1 flags) and suggestion lists with the originals' values elsewhere;
hover a setting for what it does. Lists come from `/api/choices`, read off the disc.

Wishlist, roughly in order of how achievable it looks:
1. (Done) Sky, water and fog in the 3D view: sky dome, fog colour and range, and see-through water sheets, from the track settings; the checkbox under Show turns it off.
   values are in the settings, so this is drawing work in `editor3d.js`).
2. Per-area ground textures and shapes (boulders against a sandy path): needs the
   terrain format's material layers understood, see `docs/track-format.md`.
3. Placeable ramps, rings and trial towers with the right game rules.
4. Importing your own sky, textures and models (the game only loads what the disc
   has today).

## Editor: track checker (2026-12-09)

**Check my track** (the Map tab) and every Save look for what would stop a track
playing: start line, arch, 8 start slots, a race route that ends at the arch and uses
only checkpoints that exist, a driving line with no dead ends or broken links, start
things outside or far under new ground, impossible positions, bad draw distance. Click a
finding to select the things. Race tracks only for the route, arch and line; the
stadium maps skip them. All 19 original tracks check clean. Found on the way: the
Stadium tracks would not open in the editor because the disc has "not a number" picture
coordinates in their scenery; the server now writes zeros there.

## Editor: earlier versions of a map (2026-12-22)

`tools/backups.py` keeps versions of your own maps in `map-backups/<map>`, beside `mods`. The Studio keeps one before
and one after each Save (none when nothing changed), and one before deleting; so does the launcher when a track pack
replaces a map or a track is removed. Files are cut into 256 KB pieces kept once, so a brush stroke on a large map adds
its piece, not the map. The newest 30 stay, then the last of each day for 30 days and of each week for 26 weeks; named
ones stay always. Going back writes and checks the old version whole before it takes the place of the map, and keeps
the map as it was first. Not covered: changes to the original tracks, your shapes (`mods/models`), and work not saved
yet. Exports do not carry versions. Checked by `tools/test_backups.py` and in the Studio page with a made-up map; not
with a real one, nor on Windows.

## Editor: Test in game (2026-12-09)

On one of your own tracks the editor's **Test in game** button saves (with the check),
then leaves `play-request.json` in the data folder. The launcher, which started the
editor, sees it within a second, and starts the game with `QPR2_TRACK_PICK=<folder>`
set; `custom_tracks.c` then starts with that track chosen for its mode. In the game
pick that mode and the track select screen already shows yours. Only works when the
editor was opened from the launcher; the launcher says so if the game is already
running. Checked on Linux headless (request consumed, game started, track chosen) and
the editor's side with a request file; the Windows build of the game change has not
been compiled yet.

## Editor: height view of a trail (2026-12-22)

`tools/profile.js`, a panel along the bottom while the Road tool has a trail (large maps, like trails themselves). It
measures the ground every 2 m along the trail's middle, and every edit is a list of metres to add at those places:
`pulled` (Hill, Peak, Flat top, Kicker, with a reach; or a whole chosen part), `drawn`, `straightened` (even slope,
smooth, level). `shape` hands the changed stretches to `shapeAlong` (`shape.js`), so other trails, the rest of this one
and what stands on the ground behave as with Shape the ground, and one Ctrl+Z takes an edit back. Heights are added, so
banks stay; "Flatten side to side" replaces them instead. A kicker faces the way the trail runs. A race route goes on
past its first point. The colours of the line are the grade: over 20% yellow, over 45% red.

Checked by `tools/test_trail_profile.js` (run by `test_trail_shape.py`) and in the Studio page on a made-up large map:
pull, draw, choose a part, even slope, undo, Esc. Not ridden in the game yet.

## Editor: straight into the map, and Test from here (2026-12-22)

Both Test buttons now also set `QPR2_TRACK_GO=1`: `src/render/quick_start.c` gets through the title and the menus by
itself, behind a cover. It presses Start until the main menu, then the buttons that led to the map's mode the last time
the player chose it, then A on each page (profile, rider, vehicle and so on as the game remembers them). The strip on
Track Select answers with the Studio's map. The way to each mode is learned, not built in: the first choice by hand is
written to `menu-ways.txt` in the data folder (`QPR2_MENU_WAYS`), as page and button names. Which button is lit does
not matter, since the name in the message to `0x000BCBD0` is replaced. It stops when the player's quad is there, on B,
at a page that asks for a new profile, or when nothing happens for a while; a way that no longer works is forgotten.

**Test from here** (Shift + T) sends the start positions as a group, moved to the middle of the 3D view and turned to
face the way it looks. `track_editor.py` makes a copy of the map in `test-rides/` (hard links where it can) with only
those changed, and the launcher starts the game with `QPR2_TRACKS` pointing there, so the map and its records stay as
they are. Old copies go at the next test. A race still counts its laps from the real start line, through every
checkpoint in order. The launcher closes the game of the last test first, never one started with Play.

Checked by `tools/test_quick_start.py` (stand-in menus, a made-up map), in the Studio page with a made-up map, and the
launcher's part with a stand-in window. **Not yet in the game**: that the main menu's presses pass `0x000BCBD0` with
their names is taken from the options list, where it was seen. `[QUICK]` lines in the game's log say what happened.

## Wishlist (December 2026, from the project owner)

Not planned in any order; things to pick from. Items marked (decomp) probably need more of the
game's code understood first.

Editor
- Edit and save a track while the game runs, then reload the track in the game to pick up the new
  files (no restart).
- Better texture creation, and blending textures where they meet.
- Better object spawning and creation, with many kinds and variations (trees, ramps, rocks done
  as a start).
- Easy ways to start a level: default levels, and default values for lighting and level types.
- (Done: boost pads.) Low-gravity zones (decomp).
- Layout overhaul for a streamlined project flow (agreed to follow texture blending).

In the game
- Steady frame rates above 60; physics staying at 60 (decomp for frame-counting code).
- More computer riders in a race.
- Really big maps for races, freestyle and challenges.
- Upgraded light and textures.
- Mode toggles: super jump, fast speed, anti-gravity, in races, freestyle and multiplayer (decomp).
- Multiplayer battle mode: points, or king of the hill (decomp).
- New vehicles (different models and colours; wacky ones like a minecart, wagon, jeep, trike,
  motorcycle) (decomp, models).
- New riders (wacky ones) (decomp, models).

### Order agreed (December 2026)

Things the editor layout depends on come before the layout overhaul, so the overhaul can arrange them:
1. Editor speed: hot reload of a track in the running game, starter levels and lighting presets,
   a catalogue of the object types the original levels use (with their settings as variations).
2. Texture blending in the ground painter.
3. Asset pipeline: import models from Blender (glTF or OBJ), texture replacement packs.
4. Editor layout overhaul.
5. Decompile vehicle physics and triggers (gravity zones, mode toggles).
6. Scale: more computer riders, big maps. Then high-fps clean-up, lighting, new modes, new vehicles.

Trees, rocks, ramps and jump shapes (v0.5.10) and per-track lighting are done.
Characters from other franchises (wizards, superheroes, a blocky miner and the like) are fine as
private mods only; releases and the public repository use original look-alikes.

Bigger maps made in the editor: ground sizes today are 256, 512 and 1024 m. Larger needs the game's
memory layout enlarged (PC build), longer draw distance and culling, and computer-rider lines over
more distance; to be worked out after the editor speed items. Surveyed: `docs/bigger-maps.md`.

Hot reload, checked on Linux (December 2026): pausing and choosing Restart does NOT re-read the
track's files (the race restarts with the old objects and colours; the log shows one read of
the .row). Leaving the race (Pause, Quit) and choosing the track again DOES re-read it: tested the same way, with a
swapped track file the second pick showed the new objects and no old tint, and the log shows a second read. So
the working flow is Save in the editor, then Pause, Quit, pick the track again (no game restart). Still open: a real
in-game reload key would need the level loader decompiled.

Texture blending (done, v0.5.11): the Map tab, Ground, has a Blend textures box. At Save the page paints each tile where
textures meet into one 512 px picture, with a ragged soft edge; tiles of one texture keep the sharp tiling texture.
Saving a fully mixed 512 m ground takes about 20 s. Seen working in game on Linux.

Editor rework (December 2026, done): darker look; header with Track, Map library, Save, Test, Undo/Redo; tool rail with
hotkeys (1 to 5, Tab, F1 lists every key); frames round chosen and hovered objects; Alt+arrows slide along the view;
[ ] turn, - = size; Ctrl+A; Duplicate, Duplicate + move, Repeat in a row; Save as a group (P; called Save to my library before the Library screen) keeps objects as
a group for every map (`prefabs\*.json` in the mods folder), placed from Add an object, My groups.

### Custom track details (asked for December 2026)
- Challenges: hill climbs, death runs and tower runs are done, with medals, best results and split screen (see `docs/challenges.md`).
  Next: tower and obstacle runs, things to unlock, trick target, treasure hunt, long jump, beat the ghost.
- Records on custom tracks: lap and best times (races) and best score (freeroam) are done, in `mods\records\`
  (see `docs/track-format.md`), and best results and medals for challenges of your own.
- Own track card picture and Track Select icon (done). The loading screen draws no track picture, so there is none to replace.
- The camera flyover before the start.
- Weather per track: snow, rain.
- A custom challenge entry in the menu (done: the list under Challenge).

### Vehicle editor (asked for December 2026)
A vehicle section in the editor (or a separate vehicle editor, started the way the map editor was): copy or change the current vehicles, lay out the parts and tyres, set the physics for the body and the tyres, and make brand new ones. Needs the vehicle data files and physics values found first; new racers (minecart, jeep, trike, motorcycle) come after that.
