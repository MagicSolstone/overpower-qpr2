# Track files and modding

Found 2026-12-07 on the USA disc.

## Editor

```powershell
py -3 tools\track_editor.py
```

Open <http://127.0.0.1:8137>, then **Save** when done. Restart the editor after
updating the project.

The screen is laid out by what a thing belongs to, so changing tool never moves
the settings of what is selected:

| Place | Holds |
|---|---|
| Left | The tools (keys 1 to 7), and **Add** (**A**): object pictures, your shapes and saved groups, making a shape |
| Right panel, **Tool** | The settings of the tool in hand, or of what is selected: Put on ground, duplicate, delete, its values. With nothing selected, what the map still needs |
| Right panel, **Layers** (**L**) | Everything on the map by kind, with how many: the box shows or hides a kind, its name opens the list, a click selects and goes there |
| Right panel, **Map** (**M**) | What is set once per map: look, weather, ground, pictures, flyover, checks, earlier versions, all settings |
| Along the top | Save, undo, **Test in game**; the arrow beside it has **Test from here** |
| **Map library** | All maps: open, copy to another mode, rename, delete, and **New track** (its own popup) |

| To do this | Use |
|---|---|
| Look around | Right drag turns, wheel zooms, dragging the ground moves. **Map** gives the flat view |
| Move, turn, scale | **Q**, **W**, **E** choose the handles to drag. Or **G**, **R**, **S** do it at once, following the pointer: then **X**, **Y** or **Z** and a number if wanted; click or Enter keeps, Esc cancels. Or drag the coloured handles, or the thing itself. **Snap** (or Ctrl) steps by 0.5 m, 15 degrees, 0.1. Your own shapes stretch wide, tall and deep separately; the game's models only have one size (see Placed objects) |
| Lower or raise | Page Down / Page Up, End puts it on the ground |
| Select several | Shift+click, or Shift+drag a box. **Layers** finds things by name |
| Look at the selection | **F**. Arrow keys move the view; WASD, Q and E fly while the right button is held |
| Copy, delete, undo | Shift+D (copy and move) or Ctrl+D, Delete or X, Ctrl+Z / Ctrl+Y |
| Add an object | **Add**: pick from the pictured list, click the ground. Any object from any level. It comes in at the size the game's own tracks use (the models are built at very different scales) |
| See what a map still needs | The right panel with nothing selected. A race needs a start line, 8 start positions, checkpoints and an AI line; **Move the start to the middle of the view** takes the start line and positions together. Freestyle needs start positions only |
| Draw the race route | **Route**: each click adds the next checkpoint. The dashed yellow line shows the order |
| Change where computer riders drive | **AI line**: click the ground to add a point after the selected one; drag or delete the orange points. Teal lines show the room on each side (drag a selected point's white handles; Shift sets both); past the dashed red line riders are put back. To fork it, select a point, **Start a fork here**, click out the other way and click a point further along to join it; **Remove this side of the fork** takes one away. **Make it from the checkpoints** gives a rough start, **Draw a new one** starts empty |
| Change a trail (large maps) | Click one of its points, with Edit or Road; Shift+click another takes everything between. The right panel then holds all its settings, for this point, the stretch or the whole trail: width, Shape the ground, surface, race route. Dragging and Delete work on all that is chosen. **Layers** has every trail and its points, and hides them |
| Make your own ramp or shape | **Add**, **Make a shape or bring a model**: ready-made shapes or an `.obj` file, textured with a colour, picture or game texture; solid or not |
| An empty map | **Map library**, **New track**, Start from **Blank map**: size and sky; flat ground (256 to 1024 m) or rolling country (2, 4, 8 km, drawn only by Vulkan), start, checkpoints and driving line, nothing else |
| New ground (your own tracks only) | The **Map** tab, **Ground**: hills, flat, volcano or canyon, 256 to 1024 m. Then Raise, Lower, Smooth, Flatten, Cliff, and Paint. Blocky style and distant mountains are options |
| Change the brush without leaving the view | **Ctrl+wheel**: size (sculpt, paint, scatter). **Alt+wheel**: strength (sculpt). The ring goes from green (gentle) to red (strongest). Strength sets how fast Raise, Lower, Smooth and Flatten work, and how high Cliff lifts |
| Fog | The **Map** tab, **Look**: colour, where it starts, where it is solid, draw distance. While that page is open the 3D view draws it as the game does |
| Light (your own tracks) | Same page: a look sets the track's ambient, sun and fog colours, which light the ground, objects and quads, and a tint for the sky alone. A tint and brightness of the whole scene can go on top (Vulkan). Neither touches the menus or the race display. See "The track's light" |
| Shadows | On your own ground, hills and placed objects cast them (Look page, on unless unticked). The view shows them as you edit; **Show**, **Shadows and lamps** hides them there. See "Cast shadows" |
| Lamps (your own tracks) | **Add**, Lamp, then click the ground (Shift keeps placing). A lamp is a thing of the map like any other: select, move, duplicate, copy and paste (also into another map), repeat in a row, keep in a group, undo. Copies keep its colour, reach and strength, and the next new one takes them too. The Layers tab lists them in their own row. See "Lamps" |
| Track card picture | The **Map** tab, **Pictures**: from the 3D view or a picture file |
| Track Select icon (race maps) | Same page: drawn from the driving line, or a picture file (`track.json` `icon`, 64 by 64) |
| Water (your own tracks) | **Add**, **Water**: click the lowest ground it is to cover, then set its level, width and length on the right. See "Water and boost pads" |
| Boost pads (your own tracks) | **Add**, **Boost pad** or **Strong boost pad**: it lies along the ground and points away from you. See "Water and boost pads" |
| How many objects | Up to **4000** on a whole map (game versions before 1.0.14: about 900, past which some are left out of the race). Solid objects may have 90,000 triangles between them; past that they are drawn, but quads go through them. The Scatter brush stops at both, and Save and **Check** warn and name the model that costs most |
| Top-down view | **Map** (or **Tab**): the 3D renderer looking straight down, so ground and models stay sharp at any zoom; drag things to move them. Stadium roofs are cut away. Where 3D cannot draw, it shows the old flat painting |

| Cannot yet |
|---|
| Reshape the original ground and scenery (replace it with new ground instead) |
| Overhangs, tunnels or buildings as part of the ground (use shapes for these) |
| Weather zones on new ground |
| Add or remove grid slots, the start line or the arch; edit cameras |

## Water and boost pads

Both are for your own tracks. The 3D and Map views show them; **Check** warns when the start is in water, when the
driving line or a checkpoint is in water deeper than 1 m, and past 32 waters or 128 pads.

**Water** is a level sheet that shows wherever the ground is below it, so sculpt a hollow first. In the map's `.row` it
is a box named `WaterBox own <n>`, like the disc's own `waterbox`; the game takes from it the splashes, the drag, and the
rider coming off where it is deeper than 1 m. It keeps only its heading: water does not slope. The disc's water
surface is part of a track's scenery and cannot be made, so ours is drawn by the Vulkan renderer (waves, reflections,
depth, foam at the shore); **with Direct3D the water works but is not seen**. All ground more than 0.1 m under it
drives as surface 20 (Water): on large maps as the ground is read, else in the `.kdt` when the map is saved.

**Boost pads** are two of your own shapes, made the first time one is chosen, and not solid. The game knows nothing of
them: `src/decomp/boost_pads.c` holds the boost button for whoever rides over one, player or computer rider, for 1.6 s,
without using up their own boost, and pushes for 0.7 s the way they are going. The push stops at 38 m/s (85 mph), for
the strong one at 46 (103 mph); it is 1.7 times as hard. They work with either renderer.

The Studio writes what the game needs beside the map's files (`tools/water.py`), and removes a file that has nothing in it:

| File | One line each |
|---|---|
| `water.txt` | `x y z` of the middle of the surface, the direction of its width (`x z`), half width, half length, colour (red green blue, 0 to 1), murk |
| `boost.txt` | `x y z`, the three axes of the pad (9 numbers), half width, half length, power |

The colour and murk are the map's, for all its water: `track.json` `"water": {"colour": "#1d5a68", "murk": 0.35}`.

## Custom tracks

**Make a new track** in the editor copies a track into `mods\tracks\<name>\`.
In the game, a **race** map is a stop in the Track Select strip itself: scroll past the game's fifteen tracks and yours follow, with their own name, picture (the picture of the track it was made from if it has none) and the outline of that track in the strip unless it has an icon of its own. **Freestyle** opens a list of its maps (original first) when the first Freestyle screen appears; A picks, B keeps the original, Y opens it again later. **Y** (keyboard V) on that screen opens it again; the later screens leave Y to the game (Trick Book). **Challenge** still uses **LB / RB** (L1 / R1; keyboard E / Q) to switch between the original and your own, with Y or V for the list on its first screen. The game's track card shows your track's name and picture, and the loading screen its name (the game draws no track picture there); in Challenge an orange banner also says which of yours it is. There is room for 64 custom tracks.

| Mode | Where the switch is | Starts from |
|---|---|---|
| Race (also time trial) | Track Select: the strip's extra items after the 15 originals (all 19 records become yours while one is highlighted, so any track it loads is yours) | Any of the 15 race tracks |
| Freestyle | A list that opens on the Time screen; Y reopens it there | A stadium, or a race track for free roam |
| Challenge | Challenge select screen | A stadium |

Career, arcade, training and the custom championship always play the originals.

Limits and things to know:

- A freestyle map is made without the checkpoints and start line of what it was
  copied from, as the game's own freestyle map has none.
- A challenge map copied from a stadium carries that stadium's checkpoints for
  all of its challenges. New ones (hill climbs, death runs and tower runs) are made on
  freestyle maps: see [challenges.md](challenges.md).
- A new track appears after the game is restarted.
- A custom map has its own records (see **Records** below), and so does a
  challenge of your own. A copy of a stadium's challenges does not: its medals
  are the original challenges'.
- Freestyle has no card screen, so your map's name shows only in the list.
- **Respawn boxes** are walls: driving through one puts you back. The game's own
  stand 30 to 130 m off the line, and Swamp and Glacier have none.
- **Being put back:** the game measures a rider against the **AI line**, not
  the ground you painted. More than 15 m outside the line's width for 5 seconds
  puts them back (a countdown shows first). On a race map keep the AI line
  along your track. Your own free-roam maps have no such limit: the game skips
  that timer on them, and the Studio does not show the line, which the game
  has no use for there (read off `sub_000AC190`; the line
  widths are its `+0x34` and `+0x38`).
  On your own free-roam maps `src/decomp/dry_ground.c` answers instead (it wraps `sub_000AC420`, which says where a rider goes: place and
  axes): the last place where all four wheels stood on level, dry ground, at least 0.8 s ago; put back again within 12 s, three places further back
  along the way ridden; with none left, the start. Without it the game takes the nearest `Respot` box or the start.
- Computer riders drive the driving line, not the checkpoints: after moving the
  route or making new ground, change the **AI line** to match, or they keep to
  the old one. A line made from the checkpoints goes straight across bends.
- Free roam on a race track has no walls where the race never went.
- New ground has invisible walls around its edge. The original water and weather
  zones are sunk out of reach: left in place they put the start under water.

### How it works

A track folder holds `track.json` (name, mode, base track) and `files\`: the
world and collision files, and a `Setup\Tracks.xml` in which the slots that mode
plays on describe this track (`mTrackName` decides which files load). Choosing it
puts `files\` in front of the disc and copies the settings and file paths into
the game's 19 track records, leaving unlocks and lap records as they were
(`src\render\custom_tracks.c`).

### Records

Each race and freestyle map keeps its own records in
`mods\records\<track folder>.txt`, and the game's own screens show them while the
map is chosen:

| List | Holds | A new map starts with |
|---|---|---|
| `lap` | Best lap, longest jump, biggest air, wheelie, bicycle | Empty ("No Record"). To set your own to beat, edit the file's `lap` lines |
| `timetrial` | The five best time trial times | Empty ("No Record") |
| `freestyle` | Gold, silver and bronze for each of the five times | The game's medal targets |

A line is `<list> <place> <value> <rider> <vehicle> <name>`. Delete the file to
reset a map. The file is found by the folder name, so renaming the folder starts
the map afresh. A race map has one set for every track the strip can load it on.

In memory the game keeps all records in one object (pointer at `0x1D3F0C`):
freestyle scores at `+4`, time trial tables at `+8`, and one object per track
from `+0xC` (19 of them). An entry is 24 bytes: a float, a game string with the
name at `+4`, the rider at `+0x14` and the vehicle at `+0x15`. Freestyle medal
targets come from `Freestyle.xml` (object pointer `0x1DA954`).

`src\render\custom_records.c` puts the map's values into that object while the
map is chosen and puts the player's own back afterwards. The player's are also
put back before the game saves, loads or resets records (the hooks on
`0x12B10`, `0x12B50`, `0x14E40`, `0x17BE0` and `0x17DF0`), so the save keeps
only the originals. The game's save calls the three list serializers directly,
not `0x12B50`. `QPR2_RECORDS_DEBUG=1` logs the records at each screen.

Without this, a score set on a custom map was written over the original's: a
freestyle map plays on the freestyle slot, a race map on a real track's.

Challenge medals are stored in the rider's profile, not in that object, and are
unchanged. Medals won on a custom freestyle map may still count as before;
whether they unlock anything was not checked.

### Tried in game

| Tried | Result |
|---|---|
| Custom race with copied oil drums and red fog | Loaded; the drums are solid |
| Freestyle on a copy of Dunes1 | Drivable with timer and score; trick scoring not tried |
| Challenge on a copy of Stadium2 | Loaded and started; a changed challenge not tried |
| Moved hut, moved arch, turned grid slots | Seen in game, solid |

| Custom ramp and cone, stadium ramps, crane, cabin on a Dunes copy | Seen in game; the cone is solid |
| New ground made with the editor's button, painted, with mountains | Raced on it at speed |
| Name and picture on the track card, two custom tracks, back to original | Card changes at once |
| Custom freestyle records and medals (Linux) | Shown on the Time screen and in the HUD; a new score and name saved to the map's file; the originals unchanged in the save and after a restart |
| Custom race lap and time trial records (Linux) | A hand-written file shown on Track Select |

Not tried in game: a lap or time set by riding on a custom race map, records on
Windows (it builds there), jumping a custom ramp, blocky ground, freestyle on new
ground, going back to the original ground, a challenge card, names near the
32-letter limit, 1024 m ground, time trial and multiplayer.

## The Track Select page and its carousel (December 2026)

Survey (addresses in the original program) and what was built on it.

- **Which page.** The page factory (`0x00037010`) makes page 4, `ID_TRACK_SELECT_PAGE`, as class 4: constructor `0x00036110` (object `0x348` bytes, vtable `0x001B1130`), which runs the init `0x00060D70`. (`docs\vehicle-format.md` once called `0x00060D70` the rider select; it is this page's init: its carousel holds 15 items, one per race track.) The ATV Select page is page 3, and the Rider Select the page before it.
- **What it holds.** Text widgets for the name (`page+0x140`, from the settings record's key at `+0x1A0`) and place (`page+0x144`, key at `+0x1B0`), the card picture widget (`page+0x148`, texture `0x001D85C8[track number]`), the carousel at `page+0x150` (builder `0x00057B40`, count passed through a pointer; item sprites sheet-cells, flags array at `carousel+0xC0`), lap and record boxes (`page+0x154..0x15C`, `page+0x314..`). Item `i` is track number `i`; the loop at `0x000614F0` adds each with `0x00057E60(&index, &unlocked)` (unlocked from `0x000138C0`).
- **The limit.** The count 15 is in the page's init (the carousel call and the loop `cmp eax, 0xF` at `0x0006156B`), in the selection callback `0x00061800` (`if (item >= 15) item += 4`, then `0x001D8654 = item`) and in the settings records (19 of 700 bytes at `0x001D9BA8`). The carousel itself takes any count (`page` scrolls, at most 11 cells show). The records and the picture list are fixed at 19 and 15, so an item cannot simply name a 20th record.
- **What was done.** Items 15.. are custom race maps (`src\render\custom_tracks.c`, "The Track Select carousel"): the builder's count is raised by an entry hook; after the page's loop (the allocator call returning to `0x00061582`) the extra items are added; `0x00057E30` (selected item) is written in C and, for the page's callback only, chooses the map (the existing machinery of `CustomTracks_Frame`: all 19 records and the name lines and picture list become the map's, files go in front of the disc) and hands the callback the number of its base track (or the first open track), so every record the page reads describes the map and the number the race loads is valid. Choosing an original item puts the originals back before the callback reads them.
- **Strip picture.** The strip's cells are a sheet of track outlines (15 cells). A custom item copies the texture rectangle of the cell of its base track (`track.json` `base`). A map with an icon of its own (`track.json` `icon`) has that texture loaded for its item and set on the item's sprite (`0x00110D80`, the whole picture as its rectangle). The sprite releases it when the page goes. Tested headless on Linux, loose files: the icon showed selected and unselected, the originals kept theirs, it survived leaving and re-entering Track Select twice, and the race started. Not tested on Windows.
- **Card picture.** The map's own picture (`track.json` `picture`) when it has one; else the base track's picture (its number is the one the callback gets).
- **Freestyle** has one original map and no strip, so it has a small list of its own: the overlay list that Y opened is now opened by the first freestyle screen (`ID_FREESTYLE_TIME_SELECT`) when custom freestyle maps exist, with the original first.
- **Tested (Linux harness, loose files, `QPR2_TRACKS`)**: with two custom race maps the carousel built 15 + 2 items and scrolled to them with Left/Right (wrapping from the first original to the last custom); the card showed the map's name ("CUSTOM TRACK" under it), its own picture or the base's, and the base's outline in the strip; a race started on "Swamp copy" in the swamp, and after going back to an original item a race started on Dunes. Freestyle: the list opened by itself, A on "Dunes Freestyle" started the free ride on it, the original is the first entry. **Not tested:** the Windows build (the Linux path was the same C), time trial and multiplayer entries to the page, more than a handful of maps (the strip shows 11 cells at once), a locked base track, the track card in the loading screen for a custom map without a picture.

## Changing game files

The game normally reads everything from the archive `ATV.bad` (index
`ATV.bah`). The developers' settings file `user.xml` on the disc root still
works, and has `mUseArchive="1"`. Set to `0`, the game asks for each file loose
first and falls back to the archive.

Mods go in `mods\files\`, at the same path the game asks for, for example
`mods\files\Setup\Tracks.xml`, together with a `user.xml` that has
`mUseArchive="0"` (the editor writes it). The run script points the game at
that folder (`RECOMP_FILE_OVERLAY`), so the disc files are never touched.

Paths are **without** the `ATV\` prefix. The disc's `ATV\` folder is a loose
copy that the game does not read; the editor starts from it. It is assumed, not
checked, that it matches what is inside the archive.

`user.xml` also holds settings that have **not** been tried: number of human
and computer riders, track and lap count, race intro and countdown, widescreen,
checkpoint display, wireframe drawing and an editor mode. Menus may override
some of them.

## Files per track

Under `Levels\<Track>\`, 19 tracks. Each begins with a name and version where
shown.

| File | Header | What it likely is | Read here |
|---|---|---|---|
| `Kdt\<Track>.kdt` | | Collision surface and a search tree | Yes |
| `World\<Track>.row` | `ROW 2.25` | Visible world, placed boxes and objects, names its textures | Partly |
| `World\<Track>.xml` | XML | Placed objects: cameras, camera boxes and so on | Readable text |
| `World\<Track>.aid` | `AID 1.02` | Computer riders' driving line | Yes, and written (below) |
| `World\<Track>.nin`, `.viz` | | Hiding what cannot be seen | No |
| `World\<Track>.cam` | `CAM v1.00` | Camera | No |
| `Setup\Tracks.xml` | XML | Per track: sky, fog, light colours, draw distance, checkpoints, lap records, lap times for computer riders, `mMaxPlayers="8"` | Readable text |

Shared by several tracks: models `.rom` (`ROM 1.26`) and textures `.bog`
(`BOG 1.01`, a 40-byte header followed by an ordinary DDS file).

## Placed boxes (in `.row`)

A packed table of 124-byte records; the count appears to be the 32-bit value at
file offset `0x18` (seen on Dunes1: 41).

| Offset | Content |
|---|---|
| 0 | Name, 64 bytes, zero padded |
| 64 | Position x, y, z |
| 76 | Size: width, height, depth |
| 88 | Rotation, 3x3; the third row points forward |

Names say what a box is: `Checkpoint 4 Arcade 8`, `Start1` to `Start8`,
`Startpoint 1`, `Respot`, `TBOX1`, `waterbox`, `LIGHT ...`, `GlobalWeather
rain ...`, `TRBOX_LS..._DEADZONE`. Dunes checkpoint gates drawn this way sit
squarely across the track. `tools\track_data.py` reads and writes them.

## Placed objects (in `.row`)

| Offset | Content |
|---|---|
| 0 | Model name ending `.clm`, 32 bytes, zero padded |
| 32 | Position x, y, z |
| 44 | Stretch along each axis |
| 56 | Rotation, 3x3 |

The disc's program uses **only the first stretch number**, for all three sides
(loader `0x000311E0`: first number, times a factor of the model's own, on the
diagonal of the scale matrix). 1116 of the 6485 objects on the original tracks
have uneven numbers it never uses. So a Studio ramp made taller or longer saved
correctly but looked unchanged in the game (and one made wider grew in every
direction). Now:

- For your own shapes (names starting `mod_`) `CustomTracks_ObjectStretch`
  (`src\render\custom_tracks.c`, a hook on the matrix copy the loader calls)
  gives the matrix's height and depth rows their own numbers. The collision
  triangles are built from the same matrix, so they follow. This needs a build
  of the game with the hook; older builds still use the first number only.
- The disc's models are left as they always looked, and the editor shows and
  scales them that way (one **Size** field, any scale handle).

Not covered: the game's other two ways of making an object (names tagged
`SCENERY` or `FREE` in the 32 bytes before the model name) do not pass through
the hook; the Studio does not add such tags to its own shapes.

**Check by hand** after changing this: on your own race track place a ramp from
**My shapes**, type 4 in *Stretch tall* only, save and start a race there. The
ramp must be four times as high and no wider or longer than an untouched one.
The record side is covered by `tools\test_object_stretch.py`.

## World mesh (in `.row`)

Texture names are 140-byte records from offset `0x38`; their count is at
`0x10`. The mesh is a series of chunks:

| Part | Content |
|---|---|
| Header, 44 bytes | Flags, texture number, second texture number, -1, triangle count, vertex count, 0, 0, -1, -1, -1 |
| Indices | Three 32-bit numbers per triangle |
| Vertices, 52 bytes each | Position, normal, texture coordinates, unused zeros, colour in the last 4 bytes |

A header's last three numbers are -1 unless the piece has further texture layers
(the sea, surf, wet sand and river edges do); then they are texture numbers.

Much of the ground is curved patches instead: the same header with no triangles
or vertices and one or two patch counts, then 604 bytes per patch (three words,
x for 16 Bezier control points, then y, then z, three sets of 16 texture
coordinate pairs, four colours). The first four pairs of the first set belong to
control points 0, 12, 15 and 3.

Chunks are found by the shape of the header; what else lies between them is not
decoded. The arch is the chunks using `GEN_redinflate`, plus the collision
triangles lying on their vertices.

## Computer riders' driving line (`.aid`)

Worked out 2026-12-08 from the files and the game's reader. A 20-byte header
(`AID 1.02`, a word, then the number of points and the record size, 152) and one
record per point. The size matches exactly on all 19 tracks.

| Offset | Content | Read by the game |
|---|---|---|
| 0 | Name, 32 bytes (usually empty, with leftovers after the end) | Yes |
| 32 | Position x, y, z. The game's own points lie on the ground | Yes |
| 44 | Direction to the next point | No: it works this out itself |
| 60 | 1.0 | No |
| 68, 72, 76 | Likely the room to each side (negative, positive); +76 unknown | Yes |
| 80 | Up to 4 points before, -1 where none | Yes |
| 96 | Up to 4 points after. Two means a fork (16 forks in all) | Yes |
| 112, 116, 120 | Mostly 0, 1, 0 | No |

Points are about 16 m apart. The reader is the function at `0x00114950`.

**Tried in a race:** a Dunes Lagoon line rewritten to weave 14 m to each side,
run in the game's demo mode. The computer riders weaved with it (positions
typically 1.8 m from the new line, against 8.8 m from the original); with the
original line they drove the usual way. `track_data.driving_line` reads the file
and `make_driving_line` writes it. Not tried: a line drawn in the editor on a
custom track, raced.

## Models (`.rom`, `.ink`) and textures

| Part of `.rom` | Content |
|---|---|
| Header, 0x48 bytes | `ROM 1.26`, `0x77F50100`, counts (textures at `0x0C`, mesh parts at `0x20`), bounding box at `0x30` |
| Texture records | 140 bytes each, name first |
| Named points | 124 bytes each, count at `0x10`: a name (`CHECKSMOKE`, ...), then where on the model something hangs |
| Each mesh part | 48-byte header (triangle count at +20, vertex count at +32), 32-bit indices, 56 bytes per vertex (position, normal, coordinates, BGRA colour at +48) |

141 of the disc's 154 models read exactly this way; the big trees, the swamp's logs, five of Industrial's buildings and pipes, the pickup and the barrel have more before their parts, or parts packed otherwise. `.ink` is the solid surface
of a model: `0x00CEFDAB`, a triangle count, 9 floats per triangle. `.hsc` is
the shape of knockable things (copied, not decoded). Some `.bog` files hold
plain 32-bit pixels instead of a DDS file (the baked shadows).

### Cast shadows

Worked out when you save, so they cost nothing while racing. The sun is the
one our ground is lit by: 56 degrees up, toward -z and a little -x. It does not
move and the sky choice does not turn it.

- Large maps: the Studio writes what objects shade to `files\ground.shadow`
  ("QSHD", u32 side, side x side bytes, 0 lit to 255 shaded; side is a power of
  two up to 4096, so 2 m a pixel on an 8 km map and finer on smaller ones). The
  game adds what the hills shade from the heights as it loads the map.
- Maps up to 1024 m: hills and objects are painted into the ground's tile
  pictures, so a shaded tile gets a picture of its own even without blending.
  That picture is 512 pixels across a tile (an eighth of the map), coarser than
  the repeating texture on its neighbours, most visibly on the larger sizes.
- Blocky maps and maps on an original's ground get none. Originals keep the
  lighting they shipped with.
- An object whose triangles cannot be read (the game's big trees) casts a
  rounded stand-in half as wide as its outline.
- A shadow takes away the sun and leaves the ambient light, whatever casts it: at
  most tracks' colours that is 38 of 100 on flat ground, a little bluish. On a
  large map the game works it out at each point; on a small one it is painted in at
  save time, from the map's colours then.
- The Studio's 3D view and map show these shadows live: `editor3d.js` draws the ground and the objects as the sun sees
  them into three depth maps (2048 pixels a side, each five times as wide as the one before) round the point looked at,
  again only when something in them changes. The rules are the same (ground only, `mod_tr_` models left out, the stand-in).
  Its edges are finer than the game's close up, and coarser far off. It follows the tick on the Look page.
  `tools/test_view_light.py` compares it with the shadows that Save makes, and the lamps with the sums in `vk_lamps.inc`.
- Quads and riders get a shadow on your own ground from our renderer, live
  (Vulkan only, ticked box or not). The game makes its own by drawing the
  track's surfaces under a quad again, and your ground has none. Ours is a
  shadow map (`vk_quad_shadows.inc`): each part of a quad or rider that the game
  draws into the view is drawn again as the sun sees it. Its place is the draw's
  matrix (c96 to c99) divided by the camera's; a part is what is solid, under 3 m
  in radius and within 4 m of a quad, unless its model has been standing still far
  from any quad (then it is the track's, and its shadow a baked one). So the shape
  is that of the picture being drawn, limbs and lean included, at any frame rate.
  It is followed 24 m down the sun's rays, growing softer, and fades over the last 8.
  - Our own ground asks the map as it is shaded; where a quad's shadow meets a
    baked one, the sun is taken away once.
  - What the game draws itself (the ground of a small map, ramps) is shaded
    afterwards, by the place each pixel's depth gives. The quads are drawn into a
    second depth picture from the camera to know their own pixels, which are left
    alone. Here a quad's shadow inside a painted one is darker than either.
  - A quad off the screen is not drawn by the game, so it casts nothing.
  - Where the quads are comes with the frame, noted on the game's thread
    (`CAPTURE_QUADS`; `0001C5A0`, called for each rider and view, `Quads_Read`; the quad each
    camera follows is added from the camera's target).
  - The sign with a rider's number (`000AB0F0`, P1 to P8) floats over everyone but the
    camera's own rider: a card up to 3 m wide that writes depth like a solid thing. It is
    left out; until test 5 it cast a long shadow that came and went.
  - A rider who is see-through after a crash is shown by the game as a picture on a flat card. The card casts nothing;
    the parts drawn into its picture do (`CAPTURE_VIEW`). Far riders were such cards too and are real models now
    (`docs/scene-drawing.md`, "Riders far away were flat cards").
  - A thing of the track's within reach of a quad is told from a part by whether it comes
    along when the quad has gone a metre (`comes_along`).
  - A quad put back on the track blinks: the game leaves it out of some frames. Its
    square of the shadow map is kept for 0.6 s and goes where the quad goes, so the shadow is steady.
  - The log's `[QUADSHADOW]` line, about twice a minute, says how many quads and
    parts were found. "0 of them in view with 0 parts" in a race is a fault.
  - `tools/test_quad_shadows.py` draws made-up frames and holds every pixel
    against the sun's rays.
- The Studio's 3D view does not show them.

### The track's light

A night map is made by its ambient, sun and fog colours in `Setup\Tracks.xml`, as the
game has them for its own tracks. The sky dome is a picture nothing lights, so
`track.json` can darken it: `"lighting": {"tint", "brightness", "skyTint"}`, the first two
for the whole scene, the last for the sky besides.

The renderer multiplies the scene by them once a view, after its last solid and dusty
draw and before the first of the display (`light_scene` in `vk_atmosphere.inc`), and only in
a view with the game's sky. Until 1.0.14 it multiplied the finished picture whenever the map
was chosen, so menus, loading and result screens were tinted too, and the looks darkened the
ground twice. The sky's tint goes on the dome as it is drawn (`shade_of`). It used to go on with the
scene's, wherever nothing had written depth. That missed the sky for the moment of a respawn, when the game's fade
writes depth over all of it, and it caught far leaves, which write none: they were dark above the skyline and
bright below it.

Palms, plants and some rocks are not lit by the game: their light is painted on their corners, for the track they
come from. Such a draw has the colour 1.99 in c101. On a map made from that track they are dimmed by how much less ambient and sun
its record has than the original's (`light_of_paint` in `custom_tracks.c`), never brightened. Dust, sparks and the display have
1.0 there and are left alone.

The light and the haze need the view's camera. It is the one our ground is drawn with; a rider's own matrix, which
could be the first after the sky high up on a large map, is no longer taken for it, and if no draw
shows the camera the ground's guess is used (`atmo_last_chance`; `QPR2_ATMOSPHERE_LOG=1` tells when).
A map saved with such a look opens in the Studio with the sky's tint instead;
Save keeps it. A track with no sky gets no tint.

### Lamps (street lights)

`track.json` can hold `"lights"`: up to 64 of
`{"x", "y", "z", "color": "#rrggbb", "radius": 1-200 (metres), "intensity": 0-8}`. In the Studio they are
things of the map (`tools/lamps.js`): boxes of the kind `lamp` whose size is the reach, so the Scale handles set it; only a
save puts them in `track.json` instead of the game's own files. Lamps are kept when a map is copied, and a group kept in the
library can hold them (a post with its light). They need our Vulkan renderer. For each lamp, after the ground and quad shadows and
before the map's own tint and haze, a pass reads the depth buffer, works out where in the world each pixel is, and
for those within the lamp's reach adds light that falls off with the square of the distance from the lamp
(`vk_lamps.inc`): the existing colour is made brighter by the lamp's colour (so textures stay), and a little of
the colour is added on top. Lamps that are behind the camera or off the view are skipped, and the pass covers only
the part of the screen a lamp's reach can reach.

- Shadows from lamps are screen-space: for each lit pixel the shader walks 20 steps towards the lamp and, where
  the view itself shows a surface in front of the step (by 0.12 m up to 4 m, so far foreground does not shade),
  dims the light, a fifth of the way per step. Walls, quads and riders in view shade the ground behind them, as
  do hills in front of the camera. What is out of view, or behind the thing that would shade, casts nothing, and
  thin edges can show a little grain. Seen in the game on Linux with one lamp beside the quads.
- Only the race view's depth is read; split screen has not been looked at.
- The Studio's 3D view and map show their light with the same sums, but not what stands in a lamp's way: there it shines
  through walls. A dot marks each lamp, with a line down to the ground and, for those selected, a ring at its reach. Drag the
  dot with the Edit tool: the lamp keeps its height over the ground.
- Lighting tested in the game on Linux (headless), on one map, with an orange and a blue lamp by the quads: the ground,
  the quads and the riders in reach light up in the lamp's colour. Not tested: 64 lamps, Windows, a night map.

### Headlights

On a dark track every quad has a beam ahead of it: a lamp whose light goes only into a cone (32 degrees to
each side, 48 m far), from the place of the headlights on its model (the points `fllightcentre` and `frlightcentre` of
its `.pts`). Nothing in a map asks for them; the race's own light decides (`Track_Dark` in `src/render/cameras.h`): the average of
`mAmbientColour` plus 0.6 of that of `mSunColour`, full beams at 0.35 and below, none at 0.58 and above. So the Studio's
Night has them, Dusk has faint ones, and of the game's own tracks only the Industrial ones do, half as bright. The light a
beam brings has the night's own tint taken out of it, so that it looks white on blue ground.

- What is in view stops a beam, as it does a lamp's light; the quad's own body and rider do not count.
- The glow the game draws on the headlights is at 40% of its size by day and as it was at night (`headlight_glow` in
  `src/decomp/trace.c`).
- A lit effect (dust, leaves drawn see-through) is drawn after the beams and is not lit by them.

### Making a passable model solid

The game decides what a model does by the files beside it: `.ink` (solid), `<name>_Collision.hsc` (knocked about),
or neither, in which case you drive through it (57 of the disc's models: the lighthouse, the beach huts, fences, the
hay bale). On your own maps the Studio offers **Collision: Solid** on a selected object of the last kind. It writes
a `.ink` from the model's own triangles, wound to face the way their normals do, into that track's files only, so the
original tracks do not change. A triangle blocks only from its front, and the lighthouse's model has walls facing
inwards (seen in play, 2026-12-16: drivable ramp, sides passed through, then blocked from inside), so triangles steeper
than 45 degrees are written both ways round. Floors facing the wrong way are left as they are. Both ways round has not
been played yet. The choice is kept in `track.json` (`"solid"`), is for every copy of the model on the
map, and is taken along when the map is copied.

Tested in the game on Linux, on a 512 m and a 2 km map with a row of `hut_01`: solid, the quad hits the porch and
crashes; without the file it drives straight through. The detailed shape can hold the quad against posts and rails
for a while. Not tried: the lighthouse, driving on top, Windows.

A shared mod pack carries the `.ink`, which is shape taken from the game's model. Without it, another PC gets it
again at the next save of the map.

New ground is 64 models of 16 x 16 cells plus a new `.kdt`
(`tools\terrain.py`). The game looks files up before opening them, in a way that
cannot see files only a mod has; `File_Exists` (`0xF67C0`) is replaced for that.

## Names and pictures on the track card

Names are lines of `Strings\Strings_<language>.txt`, looked up by line number
through a table at `[[0x1DB454]+4]`: the five places at 218, 236, 264, 310 and
702, each followed by its three tracks. The card pictures are texture handles at
`0x1D85C8` (15 race tracks) and `0x1D8598` (12 challenges). Choosing a custom
track points all of these at its name and its picture
(`files\FrontEnd\mod_pic_*.bog`) and switching back restores them.

## Collision surface (`.kdt`)

All values are little-endian. The file starts with a 32-bit triangle count,
then 92 bytes per triangle:

| Offset | Content |
|---|---|
| 0 | Surface plane: normal x, y, z and distance (4 floats) |
| 16 | Three edge planes, at right angles to the surface (12 floats) |
| 64 | Bounding box: lowest x, y, z, then highest (6 floats) |
| 88 | Surface type (32-bit) |

A corner is where the surface plane meets two of the edge planes
(`dot(normal, point) + distance = 0`). Y is up. Surface types seen on Dunes:
1, 2, 10, 11, 12, 20 to 25 (Invisible, Tarmac, Sand, Loose sand, Sand bank, Water, Wood, Wall stone, Wall metal, Wall wood, No friction; see the list under the ground section).

After the triangles is a four-way tree used to find them quickly: a 32-bit node
count (5461, or 1365 on two stadium tracks), then 48 bytes per node:

| Offset | Content |
|---|---|
| 0 | Four child node numbers, all -1 in a leaf |
| 16 | In a leaf, how many triangles; else 0 |
| 20 | In a leaf, the first triangle's number; else -1 |
| 24 | Bounding box of everything below |

On all 19 tracks every triangle is in exactly one leaf and every box is the
exact union of what is below it. After moving triangles, recompute the boxes
(`track_data.refit`). Triangles moved far stay in their old leaf, which works
but would make searching slower if much of a track moved.

### How the game searches it

Found 2026-12-07 by reading the code, and confirmed the same day by riding on
added ground.

| Address | Does |
|---|---|
| `0x000D2710` | Opens the track's collision file (called once per track load, from `0x000309D0`) |
| `0x000D37D0` | Line test: how far along a line the first triangle is, optionally ignoring some surface types. 14 call sites |
| `0x000D3790` | Box search: lists the tree leaves touching a box (at most 128). 4 callers, which then read each leaf's triangles |

A caller finds a leaf's triangles as "first number" records into the triangle
list. A leaf can therefore point at triangles elsewhere in memory, as long as
they sit a whole number of records from the list. So other ground can be added
to the answers without touching the file.

`src\render\ground_grid.c` makes such triangles from a grid of heights in PC
memory, read from a custom track's `files\ground.tiles` (tiles, for very large maps:
[bigger-maps.md](bigger-maps.md)) or a `.ground` file. The three functions are listed in `functions.def`, with adapters in
`src\decomp\recomp_glue.c` that run the original search and then add our ground
to the answer. Without a `.ground` file the answer is the original one. These
are hooks, not full decompilations, although an earlier progress counter counted them,
and they have not been compared with the original on random inputs.

A large map's cell holds one byte, its paint (`tools\tiled.js` lists them). Below
64 it is the game's surface type. From 64 it is only a look, and `Ground_Drive`
gives the type it drives as: 64 rock face (gravel), 65 moss (grass), 66 forest
gravel (gravel), 67 concrete (tarmac), 68 rocky snow (snow). A new look needs that
list, a picture in `vk_scenery.inc` and its share in `ground_mesh.c`.

To try a test hill past the start of Dunes Lagoon:

```powershell
py -3 tools\make_ground.py Dunes1 --out mods\hill
```

```powershell
powershell -ExecutionPolicy Bypass -File tools\bench_race.ps1 -Scenery mods\hill -Seconds 95
```

In the first test the player's quad and the computer riders rode up the hill.
Not checked: respawning on it, the chase camera against it, riders' shadows
(none were visible on it), and ground that replaces the original rather than
sitting above it.

## Viewer

```powershell
py -3 tools\track_view.py recomp\game\ATV\Levels logs\tracks
```

```powershell
Start-Process logs\tracks\Dunes1.html
```

This draws the collision surface, including barriers that are invisible in the
game. It does not show textures or scenery.

## How the game lists tracks

Read from the program (addresses in `default.xbe`).

| What | Where |
|---|---|
| Table of 19 (number, folder name) pairs | `0x1CCB10`; pointer and count at `0x1CCBAC`, `0x1CCBB0` |
| Settings loaded from `Tracks.xml` once, 19 records of 700 bytes | Built by `0x95660`, pointer at `0x1D9BA8` |
| Number of the chosen track | `0x1D8654` |
| Small menu pictures `FrontEnd\Track_<name>_SMALL` | Loaded by `0x64CF0`, 15 entries |

The number 19 is also written into about 35 functions, and player profiles have
arrays of exactly 19. Custom tracks therefore borrow these slots (above)
instead of lengthening the list, which would mean rewriting those functions,
the menu and the save format.

## Road to brand new tracks

| # | Step | Gives you |
|---|---|---|
| 1 | Edit boxes, objects, the arch and settings; custom tracks in the menus (done) | New layouts and races on existing ground |
| 2 | Copy and delete boxes and objects (done) | Any number of checkpoints, respawns and props |
| 3 | Build collision for new ground (done) | Ground of your own shape |
| 4 | Read the visible world and models (done, as far as editing needs) | Scenery in the editor; custom shapes |
| 5 | Computer riders' data (`.aid`, done) and visibility data (`.nin`, `.viz`) | Opponents follow new tracks; larger maps draw quickly |
| 6 | 3D editor with sculpting, painting and shapes (first version done) | Build a track from nothing |
| 7 | Own names and pictures on the track card (done) | Custom tracks look like the originals in the menus |
| 8 | Decompile the track list; lift the size limits | Separate menu entries and records; city-sized free roam |

Custom tracks still borrow the original slots. Steps 5 and 8 are large, and
their sizes are unknown until the code and formats are read.

## How the original ground gets its mixed look (found 2026-12-09)

The originals do not use one texture per track. A track's world mesh (`.row`) holds
roughly 40 to 55 materials (Dunes1 44, Swamp1 39, Glacier1 56), each its own
texture, and one mesh part per material: Dunes1 is mostly `DU_sand_tracks` (8850
triangles), `DU_sand_smooth` (8131) and `DU_newRock_plain` (4828), with grass,
boardwalk and fence pieces besides. Rocks beside a sandy path are simply triangles
with the rock material next to triangles with the sand material, modelled by hand
in 3D software. They are part of the one ground mesh, not separate objects.

How the ground drives is separate from how it looks. The collision file (`.kdt`)
gives each triangle a surface number, and the numbers follow `Setup/Materials.xml`
(28 entries with Friction, Hardness, dust, skid, spray and wetness), counted from 0:
None 0, Invisible 1, Tarmac 2, Wet tarmac 3, Icy tarmac 4, Dirt 5, Loose dirt 6, Dirt bank 7,
Gravel 8, Grass 9, Sand 10, Loose sand 11, Sand bank 12, Mud 13, Loose mud 14, Mud bank 15,
Snow 16, Loose snow 17, Snow bank 18, Ice 19, Water 20, Wood 21, Wall stone 22, Wall metal 23,
Wall wood 24, No friction 25, Deep water 26, Shallow water 27. The disc's tracks agree:
Glacier is mostly 16, 17 and 19 with metal walls (23); Dunes 10, 11, a little water (20),
boardwalk wood (24) and steep rock that does not grip (25); Swamp 13, 9 and wood (21).
(This file said "counted from 1" until v0.5.10, which made painted Ice drive as Water
and Snow as Loose snow, both of which throw up water spray.) Wet tarmac, loose snow, snow
bank and water are the ones with water spray.

What the editor can do with that today:
- Paint up to 12 textures per ground, per 2 x 2 m cell on the 256 m size (4 m on
  512, 8 m on 1024); the cliff tool makes the steep faces, and steep faces already
  drive as rock walls.
- New: pick how each texture drives (Tarmac, Dirt, Gravel, Grass, Sand, Mud, Snow,
  Ice, and the loose and bank versions), so a rock-textured patch can grip like gravel or a
  sandy path can be icy.
  Saved as `"surface"` on the texture in `terrain.json`.

What it cannot do, and why:
- Overhangs and boulders: the ground is a height map (one height per point), so
  nothing can hang over or sit as a separate lump. Boulders have to be placed
  models. The disc has only `rocks`, `rocks02` and `rock_obstruction`; more come
  from **My shapes** (own shapes with game textures, solid or not).
- A different "feel" inside one texture (shine, bumpiness): the game has no such
  per-patch setting; the only per-surface values are in `Materials.xml`.
- New surface kinds (a new row in `Materials.xml` with its own dust or sound): the
  file is on the disc and the game reads it by number, so this needs the same
  overlay mechanism as tracks; not tried.

Boulders (done): **Make a shape** has Boulder and Pile of boulders (lumpy solid
rocks of any size) and a **Quick boulders** button that makes both with the track's own
rock texture and starts placing. They are ordinary solid shapes, so the game treats them
like any placed object. Checked in the editor only; not driven in the game yet.

Still to do for richer ground: sculpt brushes that stamp a rock mound into the height
map; the Materials.xml overlay for new surface types.

## The flyover before the race (found December 2026)

The shots shown on the "Track : Custom track ... A continue" screen are camera objects of
`CameraType="4"` in the level. The game reads them from the binary `World\<Track>BIN.xml`, not
from the readable `<Track>.xml` (the `.cam` file is not opened at all). Each shot is one camera
object (its position is where the shot starts), the Path Node named by its `NextGUID` (where the
camera moves to) and the Camera Focus Point whose `mIndex` equals its `FocusIndex` (what it looks at).
Every position is three float32 values stored once in the binary, so they are patched in place.
Tested: a track's own `Levels\Dunes1\World\Dunes1BIN.xml` in its overlay changes both shots.
`track_editor.py intro_shots` finds them (most tracks have two; where a value occurs more than
once in the binary the shot is skipped). The editor's **Pictures** page edits them and stores
them in `track.json` as `intro`.
The track card picture is the "small menu picture" list (`FrontEnd\Track_<name>_SMALL`, 15 entries), so the originals have no separate selector picture; the Track Select strip uses its own sheet of outlines (see above).
