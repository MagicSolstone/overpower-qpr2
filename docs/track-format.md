# Track files and modding

Found 2026-12-07 on the USA disc.

## Editor

```powershell
py -3 tools\track_editor.py
```

Open <http://127.0.0.1:8137>. Drag things on the map or type exact values, then
**Save**. To turn the selected thing, drag its white grip (Shift snaps to 15
degrees) or press Q and E. Ctrl+D copies it, Delete removes it, Ctrl+Z and
Ctrl+Y undo and redo. **Add checkpoint after** puts a new checkpoint behind the
selected one and into the lap order.

| Can edit | Cannot yet |
|---|---|
| Checkpoints, grid slots, start line, respawns, trick boxes: position, size, heading | Terrain, jumps, rocks and other built-in scenery |
| Copy and delete checkpoints, respawns, trick boxes, objects | Add or remove grid slots, the start line or the arch |
| Placed objects (huts, fences, tyres, trees, signs): position, stretch, heading | An object type the track does not already use |
| The inflatable arch: position and heading, with its collision | Cameras |
| Fog, light colours, sky, draw distance, checkpoint order, computer riders' lap times | Computer riders' driving line (`.aid`) |

## Custom tracks

**Make a new track** in the editor copies a track into `mods\tracks\<name>\`.
In the game, press **LB / RB** (L1 / R1; keyboard E / Q) to switch between the
original and your own. The orange banner at the top shows the choice.

| Mode | Where the switch is | Starts from |
|---|---|---|
| Race (also time trial) | Track select screen. Whatever track is highlighted, your track loads | Any of the 15 race tracks |
| Freestyle | Time, rider and quad screens of Freestyle | A stadium, or a race track for free roam |
| Challenge | Challenge select screen | A stadium |

Career, arcade, training and the custom championship always play the originals.

Limits and things to know:

- A new track appears after the game is restarted.
- The menu still shows the original track's name and picture; the banner shows
  yours. Lap records are filed under the highlighted track.
- Computer riders drive the original driving line, so they run into things you
  put in their way.
- Free roam on a race track has no walls where the race never went.

### How it works

A track folder holds `track.json` (name, mode, base track) and `files\`: the
world and collision files, and a `Setup\Tracks.xml` in which the slots that mode
plays on describe this track (`mTrackName` decides which files load). Choosing it
puts `files\` in front of the disc and copies the settings and file paths into
the game's 19 track records, leaving unlocks and lap records as they were
(`src\render\custom_tracks.c`).

### Tried in game

| Tried | Result |
|---|---|
| Custom race with copied oil drums and red fog | Loaded; the drums are solid |
| Freestyle on a copy of Dunes1 | Drivable with timer and score; trick scoring not tried |
| Challenge on a copy of Stadium2 | Loaded and started; a changed challenge not tried |
| Moved hut, moved arch, turned grid slots | Seen in game, solid |

Not tried in game: deleted objects, an added checkpoint, turned or stretched
objects, time trial and multiplayer, and more than one custom track per mode.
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
| `World\<Track>.aid` | `AID 1.02` | Computer riders' data | No |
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

## World mesh (in `.row`)

Texture names are 140-byte records from offset `0x38`; their count is at
`0x10`. The mesh is a series of chunks:

| Part | Content |
|---|---|
| Header, 44 bytes | Flags, texture number, second texture number, -1, triangle count, vertex count, 0, 0, -1, -1, -1 |
| Indices | Three 32-bit numbers per triangle |
| Vertices, 52 bytes each | Position, normal, texture coordinates, unused zeros, colour in the last 4 bytes |

The chunks are found by the shape of the header; what lies between them is not
decoded. The arch is the chunks using `GEN_redinflate`, plus the collision
triangles lying on their vertices.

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
1, 2, 10, 11, 12, 20 to 25; their meanings are not worked out.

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
| 3 | Collision tree (decoded); rebuild it for new triangles | Reshape the ground you drive on |
| 4 | Decode the visible world (`.row`) and models (`.rom`) | What you see matches what you drive on; place scenery |
| 5 | Computer riders' data (`.aid`) and visibility data (`.nin`, `.viz`) | Opponents and drawing work on new ground |
| 6 | Terrain and jump tools; import from a 3D program | Build a track from nothing |
| 7 | Decompile the track list and select screen | Menu entries with their own names and pictures |

Until step 7 a custom track borrows the original slots. Steps 3 to 6 are the
large part, and their sizes are unknown until each format is read.
