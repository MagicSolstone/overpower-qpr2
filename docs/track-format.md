# Track files and modding

Found 2026-12-07 on the USA disc.

## Changing game files

The game normally reads everything from the archive `ATV.bad` (index
`ATV.bah`). The developers' settings file `user.xml` on the disc root still
works, and has `mUseArchive="1"`. Set to `0`, the game asks for each file loose
first and falls back to the archive.

So a change is a file placed at the same path inside the game folder, for
example `recomp\game\Setup\Tracks.xml`. Paths are **without** the `ATV\` prefix:
the disc's `ATV\` folder is a loose copy that the game does not read.

Confirmed in game: red fog on Dunes Lagoon, from a loose `Setup\Tracks.xml`.
To undo, delete the added file and put `mUseArchive` back to `1`. Keep a copy
of `user.xml` before editing it. Only that one file has been tried loose.

`user.xml` also holds settings that have **not** been tried: number of human
and computer riders, track and lap count, race intro and countdown, widescreen,
checkpoint display, wireframe drawing and an editor mode. Menus may override
some of them.

## Files per track

Under `Levels\<Track>\`, 19 tracks. Each begins with a name and version where
shown.

| File | Header | What it likely is | Read here |
|---|---|---|---|
| `Kdt\<Track>.kdt` | | Collision surface and a search tree | Surface: yes |
| `World\<Track>.row` | `ROW 2.25` | Visible world, names its textures | No |
| `World\<Track>.xml` | XML | Placed objects: cameras, camera boxes and so on | Readable text |
| `World\<Track>.aid` | `AID 1.02` | Computer riders' data | No |
| `World\<Track>.nin`, `.viz` | | Hiding what cannot be seen | No |
| `World\<Track>.cam` | `CAM v1.00` | Camera | No |
| `Setup\Tracks.xml` | XML | Per track: sky, fog, light colours, draw distance, checkpoints, lap records, lap times for computer riders, `mMaxPlayers="8"` | Readable text |

Shared by several tracks: models `.rom` (`ROM 1.26`) and textures `.bog`
(`BOG 1.01`, a 40-byte header followed by an ordinary DDS file).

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

The rest of the file (262 KB on Dunes1) is not decoded; it is presumably the
tree used to find triangles quickly. **Changing the surface needs that tree
decoded too.**

## Viewer

```powershell
py -3 tools\track_view.py recomp\game\ATV\Levels logs\tracks
```

```powershell
Start-Process logs\tracks\Dunes1.html
```

This draws the collision surface, including barriers that are invisible in the
game. It does not show textures or scenery.
