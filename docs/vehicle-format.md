# Vehicle files (found December 2026)

Everything for a vehicle lives in `ATV\Cars\<Name>\`; shared parts are in `ATV\Cars\Generic\`.
Eleven vehicles: Bandit, Blaze, Bullet, Challenger, Charger, Dimension, Nitro, Rocket,
Skyline, Storm, ATC. The menu picture model is `ATV\FrontEnd\Cars\<Name>.rom`.
The game reads the files by these name patterns: `cars\%s\%s.params`,
`cars\generic\%s_wheel_front_left.rom` (and rear left, rear right; ATC has its own front wheel),
`cars\generic\generic.hsc`, `cars\generic\aerial.rom`.

| File | What it is |
|---|---|
| `<Name>.params` | Plain text physics numbers for this vehicle (see below) |
| `Generic\Generic.params` | The defaults, and the complete list of settings, with comments |
| `<Name>.pts` | `POINT 1.00` file: 29 named points, 80 bytes each (name 32 bytes, position x y z, then a 3x3 rotation, plus a spare float). Names: `frwheelcentre`, `flwheelcentre`, `rwheelcentre`, `handlebarscentre`, `lhandlecentre`, `saddlecentre`, `lfootpegcentre`, `exhaustcentre`, `fllightcentre`, mudguard centres and pivots, `rsuspcentre`, `rshockpivot` and so on. They say where each part and the rider sit |
| `Body.rom`, `Handlebars.rom`, `Exhaust.rom`, `FLWishbone.rom`, `FRWishbone.rom`, `RearTrailArm.rom`, `RearShock.rom`, mudguards | The visible parts, `ROM 1.26` models (same format the map tools read in `tools\models.py`). Each part is its own model so it can move: wishbones and the trail arm swing with the suspension |
| matching `.shm` | The same part's collision or shadow shape, also `ROM 1.26` |
| `TpageNN<Name>.bog` | The vehicle's texture sheet (ATC only here; the others share `GEN_*.bog`) |
| `Generic\*_wheel_*.rom/.shm`, `GEN_*.bog`, `UNI_TyreOverlay*.bog` | Tyre models per surface (road, sand, snow) and tyre textures and dust/mud overlays |
| `Setup\VehicleSetup.xml` | The five menu ratings per vehicle (top speed, acceleration, stability, handling, air) and whether it is unlocked |

## `.params`

Text, `//` comments, `NAME value [value]`. Curves are `NAME` with a bin count
(`NENGINEBINS 13`) followed by one number per line. A vehicle file only names what it
changes; `Generic.params` supplies the rest. 130 distinct settings. Groups:

- Body: `MASS`, `AIRRESISTANCE`, `LENGTH/HEIGHT/WIDTH` (for inertia), `WHEELBASE`, `FORCEPOINT`
- Engine and gears: `ENGINETORQUECURVE`, `ENGINETORQUEMAX`, `ENGINEMINREVS/MAXREVS`, `GEARRATIOS` (ratio, revs, shift point), `GEARMULTIPLIER` (what mostly separates top speeds), turbo start
- Brakes, handling, slide: cornering, side force and angular damping curves, steering rates, `MAXSTEERANGLE`, slide scales
- Wheels (`NWHEELS`, then `WHEEL n` blocks): `WHEELOFFSET` x y z, `WHEELRADIUS`, `WHEELWIDTH`, `WHEELMINPOS/MAXPOS` (suspension travel), `WHEELSTIFFNESS`, `WHEELDAMPING`, `WHEELMASS`. Per-vehicle files that carry wheels: ATC, Bullet, Storm
- Between `ATV_BEGIN` and `ATV_END`: preload (jump charging), wheelie and endo torque and damping, bicycling, landing stabilisation, in-air gravity and steering and lean, wheel lock points

What differs between vehicles: mass, torque max, `GEARMULTIPLIER` (34 to 46), air resistance, wheel radius (Bullet and Storm 0.22), and the ATV block values.

## Tested

A changed `.params` placed in the mods folder (`mods\files\Cars\<Name>\<Name>.params`,
loose-file mode) takes effect: cutting `ENGINETORQUEMAX` to 0.01 on every vehicle dropped the
speedometer from 32 to 9 at the same moment of the same race (Linux harness).

## For the vehicle editor

1. Parameters: a form for the groups above with curve editors, a copy of an existing vehicle as the starting point, written as `mods\files\Cars\<Name>\<Name>.params`. Needs no model work.
2. Parts and layout: `.pts` points and swapping the part models (reuse `models.py`).
3. A new vehicle name (a twelfth slot) needs the game's lists extended: `VehicleSetup.xml` plus the front-end vehicle picker, the `FrontEnd\Cars` picture model and the code that builds the picker. Not yet looked at.
4. New body shapes need the Blender import from the roadmap.

## Parts and layout (tested)

- A car part `.rom` holds, after its texture list, the vehicle's 29 points and other data, then
  its meshes (header 48 bytes with `-1` at word 9, triangles of 12 bytes, vertices of 56 bytes, uv at +24).
  Other data lies between the meshes, so `tools\vehicles.py car_parts` searches for the headers.
  Body, handlebars, exhaust, wishbones, trail arm and shock read fine; the mudguards and some
  small meshes are laid out differently and are not read yet (they are not drawn in the Studio).
- Part meshes are local to a point: handlebars to `handlebarscentre`, exhaust to `exhaustcentre`,
  wishbones to `flsuspcentre` / `frsuspcentre`, trail arm to `rsuspcentre`, shock to `rshockpivot`,
  mudguards to their `...mudguardcentre`. The body sits at the origin.
- `.pts` records: name 32 bytes, position x y z, rotation 3x3 (80 bytes each).
- Tested in the game (Linux): moving `handlebarscentre` up 0.3 m raised the handlebars and the
  rider's hands; putting Storm's `Body.rom` and `.shm` on Bandit showed Storm's body with its
  textures. Both go through `mods\files\Cars\<Name>\`.

## More vehicles: what the game allows (found December 2026)

- The menu ratings in `Setup\VehicleSetup.xml` take effect from a loose file: raising Bandit's
  top speed and acceleration to 5 showed five bars on the ATV Select screen (Linux harness).
- The game keeps vehicles in a fixed array: `sub_000A4AA0` builds 11 records of 0x478 bytes
  (loops of `0xB`), and a name-to-number table (`0x1CE4B4`) maps vehicle numbers to names. The
  same count is surely in the menu strips, profile saves (unlocks) and the model loaders, as with the 19 track
  slots, so a twelfth vehicle means patching every place that counts to 11, which has not been looked at.
- What already works for a vehicle that takes over one of the 11 slots: its name's string line,
  ratings (`VehicleSetup.xml`), physics (`.params`), layout (`.pts`), part models and menu model
  (`FrontEnd\Cars\<Name>.rom`).
- Part models (`.rom`) for a new body shape need a writer for this layout (points, extra headers
  between meshes, 56-byte vertices); only the world-model writer (`models.write_rom`) exists.

## Menu card (tested)

`Setup\VehicleSetup.xml` ratings and the vehicle's line in `Strings\Strings_*.txt` (line numbers:
ATC 25, Bandit 36, Blaze 53, Challenger 130, Charger 136, Dimension 640, Storm 687; Bullet, Nitro,
Rocket and Skyline have no line, so their name cannot be changed yet) both work as loose files.
The Studio's Menu card page keeps your choices in `vehicle_cards.json` in the mods folder and writes
the loose files from them, so "Back to the game's vehicle" removes them again.

The 3D model on the select screen is `FrontEnd\Cars\<Name>.rom` (a loose copy works). The Studio's
Menu card page can show another vehicle's model there (tested: Storm's model on the Bandit entry).

## Replacing a part's mesh (tested)

A part `.rom` can have a mesh swapped for new geometry while keeping its header (texture), points and
everything else: `vehicles.part_spans` finds each mesh, `vehicles.replace_mesh` writes new triangles
(12 bytes each) and vertices (56 bytes: position, normal, uv, colour) and updates the counts and the
bounding box. Test: Bandit's handlebar bar replaced by a flat box showed in the race. The select-screen
model (`FrontEnd\Cars\<Name>.rom`) is a separate file and was not changed in this test. Not yet done:
reading OBJ/glTF, fitting the shape to the part's point, and the mudguard/other-layout meshes.

## Paint (tested)

Each vehicle has one 512x512 texture shared by all its parts: `Cars\<Name>\Tpage*.bog` for the race and
`FrontEnd\Cars\<same name>.bog` for the select screen (DXT1 or DXT5, 10 mip levels down to 1x1). The
Studio's Paint page saves it as PNG, takes a repainted picture back (or turns all colours by a hue
slider) and writes both loose files with `vehicles.encode_bog`, which keeps the original's header, kind
and size. Tested: Bandit turned from blue to red in the race. The mip chain must reach 1x1 or the game
shows the part white.

## Rider points (tested)

Moving `saddlecentre` up 0.5 m and back 0.35 m, the hand points out to twice their width and the foot
pegs out to 2.4 times and up 0.5 m changed nothing visible: the rider sat and held the bars exactly
as before. The names `saddlecentre`, `rfootpegcentre`, `lfootpegcentre` and `rhandlecentre` do not
appear in the game's strings; only `lhandlecentre` does (code near 0xA4EDA reads it and takes its
difference from another point). So the rider is posed by baked animation, not by these points.
Moving the handlebars part moves the hands because they are drawn glued to the bars.

## Moving the rider (tested)

The game has no setting for where the rider sits (see "Rider points"); the vehicle loader reads only a
few points by name (lights, exhaust smoke, `lhandlecentre`, `handlebarscentre`). Moving the rider is done
the other way round: the Studio's Rider position box moves the vehicle's points, the Body mesh and the four
`WHEELOFFSET` values by the opposite amount (`vehicles.shift_points` / `shift_part`, `track_editor.set_rider`).
Tested on Bandit: up 0.4 m and back 0.2 m left the bike on the ground with the rider sitting higher, and
it raced normally. The rider keeps the same pose, so far from the seat the arms and legs will stretch or
float. The amount is kept in `vehicle_riders.json` in the mods folder; swapping the Body part re-applies it.
Changing the pose itself (a standing or lying rider) would need the animation files or code changes.

## Importing a model from Blender (tested)

`tools/meshio.py` reads .obj, .glb and .gltf (embedded data) as Blender writes them (Y up, -Z forward);
the game has z forward and x to the right, so z is negated and the face order reversed. The Studio's
"Import a model" (Parts and layout) replaces a part's biggest readable mesh with the new one and
shrinks the part's other readable meshes to a single invisible triangle (`track_editor.import_mesh`);
the part keeps its header, texture list, points and shape (.shm) file. The model is painted from the
vehicle's own 512x512 picture, so UV-unwrap on the PNG from the Paint page. Limit: 29000 vertices and
triangles per part. Tested: a box "wagon" body replaced Bandit's body in the race. A Body file holds
other, differently laid out blocks (not shown in the game as far as seen; the mudguards are separate
files) which are left as they are. Not done: the select-screen model (`FrontEnd\Cars\<Name>.rom` holds
the whole vehicle in one file; for now use "3D model on the select screen" to borrow another vehicle's),
mudguard and wheel files.

## 3D view in the Studio

The Vehicles screen opens on a picture of every vehicle; choosing one opens its settings, and **All vehicles**
goes back. The pictures and the live view in `Parts and layout` are one renderer (`renderVehicle` in
`tools/vehicle_editor.html`): every readable mesh, flat or curved, with its real textures (the vehicle's picture,
`GEN_components`, ...), each part at its point. A curved surface is a bicubic Bezier patch of 672 bytes: 16
control points at floats 3 to 50 (x[16], y[16], z[16]), their 16 texture places (u v pairs) at floats 52 to 83;
the server cuts each into triangles (`curved_meshes` in `tools/track_editor.py`). Endpoints: `/api/model/<vehicle>` (meshes as float32: x y z u v
per triangle corner, the wheel sizes from the params, and the road wheel models) and
`/api/tex/<vehicle>/<texture>` (a PNG of any of its textures). A wheel is its rubber (curved patches, plain
dark) and its textured sidewall and hub meshes, from your own wheel files where you have replaced them; without
a readable model it is a plain cylinder of the params' radius and width. Wheels go at the wheel points (front:
`flwheelcentre`, `frwheelcentre`; rear: `rwheelcentre` plus and minus the rear WHEELOFFSET x). The curved body
parts are drawn in plain colours. The game
probably places wheels from the `WHEELOFFSET` params instead (front x is 0.5 there, 0.37 in the points).

## Part .rom layout, solved (all 129 vehicle roms walk to the exact end of file)

From the game's loader (0x124840), header words: +0x0C textures (140 bytes each), +0x10 records of 0x7C,
+0x14 points (44 bytes each: name 32 + position 12), +0x18 records of 0x68, +0x1C records of 32, +0x20 number of
meshes. Each mesh then has a 48-byte header (word 5 triangles, word 6 "blocks", word 7 extra words, word 8
vertices) and takes `48 + 12*triangles + 56*(vertices + 12*blocks) + 4*extra` bytes. `tools/romwalk.py` walks them.
Meshes with blocks (12 vertex-sized records of 56 bytes each, a layout not decoded yet) hold the tyre rubber,
the body shell and the mudguards; the indexed meshes (triangles + vertices) are what the Studio reads.

Tested: removing the block data from the rear wheel roms (all surfaces) made the rear tyres vanish in a race and
left the hubs, so the rubber is in those blocks. A custom wheel is therefore possible two ways: replace the
block meshes (needs the block format decoded), or drop them and supply an ordinary indexed mesh for the wheel.

Custom wheel test (race): with the block data removed from the rear wheel roms and the biggest indexed mesh
replaced by a plain cylinder (`vehicles.replace_mesh`, textured from `GEN_components`), the game drew the new
shape as the rear wheel. So wheel shapes can be replaced by ordinary meshes. Position was not right: the
cylinders (centred x = +-0.35, radius 0.27, width 0.34) showed as one narrow slab near the middle, so the wheel
rom's x is not plain vehicle space (the game offsets each wheel model). Calibrating that offset against the
original hub mesh is the next step before a Studio "wheel" import.

Wheel placement, solved (race tests with marker discs): a wheel model's origin is the wheel's own centre (the
game places the model at the wheel, `WHEELOFFSET` side), x runs toward the middle of the vehicle for the left
files and the same way on screen for the right files (the right rear file's axle spans x -0.47..-0.01, the left
one's 0.01..0.49, both pointing inward), y and z are around the axle. In the rear wheel roms the big indexed mesh
(48 triangles, radius 0.038) is the axle shaft and the small discs (x +-0.116, radius 0.153) are brake discs; the
tyre rubber is in the block data. A cylinder of radius 0.26 and width 0.30 centred on the origin of both rear
files (block data removed) gave a correctly placed pair of wheels in a race. Such test files are made by hand. Front wheels use one file (`*_wheel_front_left.rom`) for both sides; not tested yet.

## Wheels page in the Studio

`Wheels` (left menu) replaces the tyres of every vehicle (the game has one wheel set per surface, in
`Cars\Generic`, plus ATC's own front wheel): a plain tyre of a chosen radius and width, or a model from Blender
built around the wheel centre with the axle along X. Server: GET/POST `/api/wheels` (`track_editor.import_wheel`).
Each wheel .rom is rewritten with its block data removed and the mesh using the tyre texture (`GEN_Tyre`) replaced.
Tested in a race with a large thin wagon-wheel OBJ: all four wheels changed. The radius the game uses for ground
contact is the vehicle's WHEELRADIUS setting, which the page does not change (set it to match). Per-vehicle
wheels need a game patch since the files are shared.

## Tires for one vehicle (tested, December 2026)

The Studio's **Tires** page gives a vehicle its own tires, made from a type and sliders, no modelling. `tools/tires.py` turns the
description kept in `vehicle_tires.json` into the files; `track_editor.save_tires` writes them:

| File | What |
|---|---|
| `Cars\<Name>\wheel_front_left.rom`, `wheel_rear_left.rom`, `wheel_rear_right.rom` (and `.shm`) | The race wheels, one set for every surface |
| `Cars\<Name>\TY_<Name>.bog`, `FrontEnd\Cars\TY_<Name>.bog` | Their picture, 128 x 128, made from the chosen colours |
| `FrontEnd\Cars\<Name>.rom` | The select-screen model with the new wheels; the body goes up or down with them |
| `<Name>.params` | `WHEELRADIUS` and `WHEELWIDTH`, unless "Drive on this size too" is off |

**How the game finds them.** A quad (0x0001F580) loads its four wheels one by one: `0x000E07A0` prints the name from the table at
`0x001CA3EC` (`cars\generic\%s_wheel_...`, or `ATC_front_wheel` for vehicle 10) and `0x000358B0` loads it, with the wheel in ecx and the
quad at wheel+0x424. The quad's vehicle record is at quad+0xEE0, its name at record+0x18. `Vehicles_Wheel` (`src/decomp/vehicles_ext.c`),
an entry hook there, puts the vehicle's own file in the name when the mods folder has it. So computer riders have their vehicle's
tires too. `QPR2_VEHICLE_LOG=1` logs each. Pictures: the race also searches each racer's `Cars\<Name>` folder, so a new name works there.

- A left wheel's outside is at -x. The front right wheel is the left file, turned round by the game.
- `REARWHEELWIDTHSCALE` and its three sisters scale the drawing only (Bullet, Storm and ATC draw theirs smaller, all but
  Challenger the front ones narrower). The models are made larger by as much, so the size asked for is the size seen.
- The game's own tire looks 0.27 m in radius and drives on 0.25 / 0.26, so ours drive on their radius less 0.01.
- The vertex colour is doubled when drawn: 0x7F7F7F is the picture as it is.
- Raced on Linux: all eight types on Bandit, and one race with a different type on every quad. Not tried: ATC in a race, two players.

## Parts made in the Studio (tested, December 2026)

The Studio's **Add parts** page bolts parts onto one vehicle: bumpers, racks, seats, exhausts, fenders, lights, windshields, cages, steps,
boxes, wings, flags, noses, tanks and plain shapes, up to 16. `tools/parts.py` makes the shapes from the description kept in
`vehicle_parts.json`; `track_editor.save_parts` writes the files. They are for looks only: nothing in the driving changes.

| File | What |
|---|---|
| `Cars\<Name>\Body.rom` | The body with the parts added as more meshes, and one more picture in its list |
| `Cars\<Name>\PT_<Name>.bog`, `FrontEnd\Cars\PT_<Name>.bog` | Their picture, 256 x 256: an 8 x 8 grid of plain colours, four to a part |
| `Cars\<Name>\Exhaust.rom`, `*Mudguard.rom` | Emptied, where the game's own is hidden |
| `FrontEnd\Cars\<Name>.rom` | The select-screen model with the same parts, and without what is hidden |
| `Cars\<Name>\*.rom.plain` | Your own part file as it was before, where there was one. The game does not read it |

- **A mesh of its own works.** Add a 140-byte entry to the picture list (count at 0x0C) and meshes at the end (count at 0x20), kind 0,
  words 9 to 11 = -1. The game finds the picture by name in the vehicle's folder.
- **One mesh can be too big.** 11,160 triangles in one mesh are drawn, 23,304 are not (nothing of it shows, and no error). The limit
  itself was not looked for; ours are split at 6000.
- **Hiding.** The select-screen model is one file; what belongs to an exhaust or a mudguard is found by picture and place, as the same
  triangles and patches are in the race's part files (furthest apart: 4 cm, Charger).
- What changes part files (moving the rider, a model from Blender, another vehicle's part) takes the parts off first and puts them
  back on after (`track_editor.bare`).
- Moving the rider used to leave the body's curved pieces behind; `vehicles.shift_part` now moves them too.
- **Shaping.** Any part can have a `cage`: 27 moves, for 3 x 3 x 3 points round it (`own_parts.pulled`). Its long edges are halved first, so it bends.
- **Own models.** `.obj`, `.glb` or `.gltf` files become parts too: brought down to 6000 triangles, all their pictures and colours baked into one of
  256 x 256, kept as `part_models/<key>.json` in the mods home.
- **Smoke.** The game takes the exhaust smoke's place from the points `exhaustonsmokecentre` (engine pushing) and `exhaustoffsmokecentre`, 0.42 m
  lower (`0x0001A590`, now in C). More exhausts add points `exhaustonsmoke2centre` and on after the game's 29, with the 0.42 already taken off; each
  puff takes one of the places by chance.
- **Whole vehicles.** `tools/bodies.py` holds the bodies (mower, wagon, kart, truck, hot rod, buggy, boat, bathtub, couch) and the ready-made vehicles
  (`KITS`): tires, parts, what they hide and how the rider sits. They are copies of a vehicle of the game, so they drive on its physics with their own tire sizes.
- `QPR2_VEHICLE_PICK=<name>` chooses the vehicle in the quick start ("Try in game").
- Raced on Linux: 18 kinds of start part over three races, a saved quad, and 23,304 triangles with monster tires. Not tried: ATC in a race, two players.

## Export: models to start from, and which wheels an import changes

The Studio writes the current models (yours where replaced) as a `.zip`: an `.obj` for each, `materials.mtl`, the
pictures as opaque `.png` and a `README.txt` with sizes. `/api/export/wheel/<road|sand|snow>`,
`/api/export/part/<vehicle>/<part>`, `/api/export/vehicle/<vehicle>` (every part, and the whole vehicle put together
for reference). The `.obj` is the exact reverse of `meshio.read_obj`, so an export imported again lands where it was.
The game's meshes mix winding directions and carry their own normals; the export turns each face to match its
normal, and turns the curved patches, which all run inward as cut up.

**Wheels.** Road, sand and snow wheel files have the same geometry; only their texture places differ: each uses its
own tread strip of the one tyre picture, `Cars\Generic\GEN_Tyre.bog` (512 x 512, the rims beside the strips). A
track's `mTyreType` picks the set (13 Road, 3 Sand, 3 Snow). The front tyre is 0.31 m wide, the rear 0.41 m, both
0.54 m across. An import now says which surface and which axle it changes, and mirrors the model for the right rear
file. The tyre picture can be replaced (`/api/wheel-picture`); its alpha stays the game's.

**Not tried in the game:** a model imported per axle or surface, the mirrored right rear wheel, and your own tyre
picture.

**Parts.** Import a model still replaces only a part's flat meshes, with one mesh and one picture. The curved
surfaces (body shell, mudguards) stay, so an exported body imported again is not yet the same body.

## A twelfth vehicle: what it would take (survey, nothing built)

The vehicles are a fixed array of 11 records of 0x478 bytes. `sub_000A4AA0` builds it (loop count 11, each record
loaded from `Setup\VehicleSetup.xml` through its virtual loader) and its owner is allocated at 21 places, each
`push 0x312c` (4 + 11 * 0x478), behind a "create it if the global at 0x1DA128 is empty" check. A twelfth record means
a new size (0x35A4) at all 21 sites, the loop counts (`sub_000A4AA0`, `sub_000A4B90`), and the places that treat
the last index specially (index 10 is compared with 10 and 11 at about a dozen sites in the select and setup code,
for example 0x285F2, 0x2C4C3, 0xA1E70, 0xA280F). The select screen reads a static table of 11 entries at 0x1D8508
(code at 0x39209, 0x46550, 0x64B47...), and static data cannot simply grow, so it must be moved or the readers hooked.
The menu's picture strip, the rider-setup object (0x1D8634, index at +0x38) and the AI's vehicle choice also assume 11.
That is a hand-written replacement of a good dozen game functions in `src/decomp`, not a data change.

## Blocks are bicubic Bezier patches (decoded December 2026; shown in the Studio)

The "blocks" of a mesh (672 bytes each, `12 * 56`) are bicubic Bezier patches. Read from the game's mesh setup code
(0x124640, which subtracts the placing from `x[16]`, `y[16]`, `z[16]` at 16-float strides inside each 168-float block):
floats 3..50 are the 16 control points (x[16], y[16], z[16]; index `row*4 + column`); neighbouring patches share four
edge points exactly (76 patch pairs in the rider share exactly four), which is what Bezier (not B-spline) patches do.
Floats 51..114 hold more per-point numbers (texture coordinates and the like, not decoded); words 147..151 hold a grey
colour (0x808080) and word 152 on is the **bone** the patch belongs to (rider) or a flag. Tessellated 6x6 per patch
they give the tyre rubber (12 patches per wheel), the body shell, the mudguards and the rider's body; the Studio draws
them in plain colours (`rom_patches` in `track_editor.py`, `/api/model/<vehicle>` `patches` and `wheelPatches`).

## The rider model (decoded)

`MALE1.rom`: mesh 0 is an ordinary indexed mesh (234 triangles, 702 vertices; vertex: position, normal, uv, colour at
+48 and a **bone number at +52**), mesh 1 is 71 Bezier patches with a bone each. The model is the standing pose of
`MALE1.bas` (arms out): the centroid of the vertices of each bone lies on that bone's rest joint. Every piece is rigid to
one bone (6 bones in the indexed mesh: 4, 13, 21, 23, 24, 28; 17 bones for the patches), so a posed rider is
`bone world position + bone rotation * (vertex - bone rest position)`. The Rider pose page does this for the 3D view.
Not decoded: textures (the colour ramp of the uv), softer joints in the file (no vertex is shared between bones; the Studio closes the gaps itself: within 8.5 cm of a joint a vertex follows the neighbouring bone up to half way, so both sides meet in the middle; small
gaps at elbows and knees), the second `.shm` shape.

## Adding a twelfth vehicle: what the program does with the list (first read, December 2026)

Nothing here is tried yet; addresses are in the original program.

- The vehicles are one object (the vehicle manager, global `0x1DA128`, size `0x312C`) made by `sub_000A4AA0` in a dozen places
  (`0x15E90`, `0x1F580`, `0x25FA0`, `0x26DA0`, `0x39B90`, ...), each time with `push 0x312C` to the allocator `sub_0012B267`.
  It holds a vtable at +0 and then **11 records of 0x478 bytes from +4** (`4 + 11 * 0x478 = 0x308C`); the last `0xA0` bytes
  are not used by any code found. The vehicle name's address is in each record at +0x1C.
- The constructor loops 11 times to build the records, then reads `Setup\VehicleSetup.XML`: for each index it looks the name up in a
  table of (index, name) pairs at `0x1CE4B4` (count at `0x1CE4B8`) and finds that element in the XML. The destructor
  `sub_000A4B90` loops 11 times too.
- Every other place reaches a record by `index * 0x478 + manager + 4`, so more records need no change there. Names of
  files come from the record's name (`Frontend\Cars\%s.rom`, `cars\%s\%s.params`, wheels, `.pts`).
- Literal 11s found near this code that need to become 12 (or the new count): `sub_00014040` (loop setting a bit per vehicle
  in a profile mask at +0x14: a 32-bit mask, so bit 11 fits), `sub_00014770`, `sub_00030D60`, `sub_00042FE0`, `sub_000430F0`,
  `sub_000A1D30`, `sub_000A27F0`, and the constructor and destructor. The ATV select page and its picture slots are not read yet.
- The program is recompiled C, so these constants cannot be patched like bytes: each of those functions has to be replaced
  or changed in the lift, and `push 0x312C` made larger (the allocator can be hooked to add `0x478` for that exact size).
- The index-to-name table at `0x1CE4B4` is filled somewhere at start and needs a twelfth pair. Whether any save data or
  the career stores a per-vehicle value beyond the 32-bit mask is not known.

## First test of a twelfth vehicle (what works, what stops it)

`src/decomp/vehicles_ext.c` builds the vehicle manager for any count: the
allocation is made bigger (entry hook on the allocator, only for the 0x312C
request), the (index, name) table at 0x001CE4B4 gets the new names, and the
constructor (0x000A4AA0) is written in C so its loops run to the new count; a
new vehicle's record is filled from its base vehicle's XML element.
`QPR2_EXTRA_VEHICLES=Bandit2=Bandit` makes a twelfth record. The game boots and
races with it.

What keeps a twelfth vehicle off the screen is the selection pages, which keep
per-vehicle arrays inside their own objects at fixed offsets, so the count cannot
simply be raised:

- the ATV select page (0x00050F30, made by 0x00036340) copies the profile's
  unlocked flags into `page+0xC0 .. +0xEB` (11 words); `+0xEC` is the next field
  (and 24 rider words sit at `+0x00` and `+0x60` before it)
- another page (loops at 0x00046550 and 0x000465B6) keeps 11 widget pointers at
  `page+0x148 .. +0x173` with `+0x180..+0x190` right after
- the carousel (list widget vtable 0x001B3EA8, made at 0x00060E1B) shows 11 slots
- the profile keeps a 32-bit unlocked mask per vehicle (`profile+0x14`, filled by
  0x00014040) and 0x00014770 counts them with a loop of 11

So going past eleven means rewriting those page functions (or a paged selector
that shows eleven at a time and swaps which vehicle each slot stands for).

### Which page is which (corrected after the first working build)

- **The single-race ATV Select screen is the page made at page id 3**: class vtable `0x001B10B0`, made by `0x000360B0`, constructor `0x00046150`. (An earlier version of this note said it was the class made by `0x00036340` - page id `0x25`, base `0x0004FAD0`, state switch `0x00052100`. That class is another flow; not one rewrite of it ever ran on the single-race path, so it is left as the game has it.)
- The constructor builds four stat boxes (`page+0x174..0x180`), a carousel at `page+0x188` (builder `0x00057B40`, vtable `0x001B3EA8`) and a picture layer at `page+0x18C`. It takes 11 picture widgets from the table at `0x001D8508` (made by `0x00064AF0`; widget size 0xEC, constructor `0x0003A190(index)`; the widget's child at `+0xE8` and its grandchild at `child+0xD0` are the other two things put on the layer). Loop 1 (`0x00046550`) stores them in `page+0x148` (eleven words), puts them on the layer with three `0x00037C50` calls and places the child on a ring with `0x00039DA0(index, 11)`. Loop 2 (`0x000465B6`) sets `widget+0xE4` (1 = locked, from `0x00013940(index)`) and adds one carousel item with `0x00057E60(&index, &flag)`. The allocator call at `0x00046612` returns to `0x00046617`, right after both loops.
- The selection callback `0x00046880` is generic: the carousel's item number (`0x00057E30`) is the vehicle index, stored at `[page+0x140]+0x38`; the locked-message text comes from the (index, name) table and the text-key lookup.
- Ring constants: `0x001B23D0` is 2*pi/11 and is read only by the vehicle ring (`0x00039ABA`, `0x0003A19A`, `0x00051C28`, `0x0005224A`, `0x00052561`); `0x001B57DC` (2*pi/24) is the rider ring.
- The text table (`[0x001DB454]`, vtable `0x001BAD3C`, lookup `+4` = `0x0006B060`) answers -1 for a name it does not have, and the screen then reads garbage and falls back to Rider Select. A new vehicle's name is not in it.
- `0x00060D70` (a carousel of 15) is not the rider select: it is the init of the Track Select page (see `docs\track-format.md`). Profile masks: `0x00014040` builds three (`+0x10` 19 things, `+0x18` 24 riders, `+0x14` vehicles, one bit each so at most 32); `0x00013940(index)` tests a vehicle's bit; `0x00014770` counts them with a loop of 11 (statistics only).
- Scripted menu tests are timing-fragile on the Linux harness (the load time varies by tens of seconds). Driving the game with `xdotool` through the keyboard map (Enter = Start, Z = A, arrows = d-pad) and checking the screen works; comparing the top strip of a screenshot with a saved ATV SELECT crop tells when the page is up.

## More than eleven vehicles on the ATV Select screen (built December 2026)

`src/decomp/vehicle_select.c` (with `vehicles_ext.c`) makes the ATV Select screen scroll through every vehicle, up to 32, with `QPR2_EXTRA_VEHICLES=Name=Base[,...]`. Nothing of the game's own code is changed in place:

- `0x00064AF0` (the picture widgets) and `0x00039200` are written in C to build/read N widgets (0..10 in the game's table, 11.. in the module's own array); `0x00065030` (free) has an entry hook that frees those too.
- The ring step at `0x001B23D0` is set to 2*pi/N; entry hooks on `0x00039DA0` replace the ring size 11 for its callers at `0x0003A17B` and `0x00046579`.
- Entry hook on `0x00057B40` (called from `0x000464FE`) gives the carousel N items.
- Entry hook on the allocator `0x0012B267` at the return address `0x00046617` does for vehicles 11..N-1 what the two loops do: the three layer adds, the ring placement, and `0x00057E60` with the flag "unlocked".
- `0x0006B060` (text key lookup) is written in C: a key that is the name of a new vehicle gets a text of its own. The text array (`table+4`, one pointer per key, `table+0x10` keys) is copied into a bigger one once and the new names (plain 8-bit characters, in capitals) are added after the last key, so the key's id is the key count plus the vehicle's number among the new ones. The select screen's title reads BANDIT2. `0x00013940` answers for index 11 and up by the rules in "Locked copies" below.
- Up to 32: the mask in the profile has the room.

Tested (Linux harness, loose files, Bandit2 cloned from Bandit): the carousel shows 12 items, Left from the first item reaches the twelfth (title BANDIT, the model on the stage), selecting it goes on to Track Select, and the race loads `cars\Bandit2\*.rom` (index 11 reaches the race setup). Without `QPR2_EXTRA_VEHICLES` the first eleven behave as before: ATC and Eagle still show the locked message and a race with Bandit starts. Not tested: the Windows build, more than one extra, the other page class.

**The strip icon.** The small picture of an item in the carousel is a cell of the sprite sheet `FrontEnd\BikePics.bog` (the carousel builder `0x00057B40` steps through the sheet by item number: texture rectangle of four floats at `+0x30` of the item's sprite, which is `+0x70` of the item; the items are in `carousel+0xB8`). The sheet has eleven cells, so item 12 got an empty cell. A new vehicle now copies its base vehicle's rectangle, so Bandit2 shows Bandit's picture (tested, screenshot). **Not done: an icon of its own** - that needs a texture loaded for the item (or a bigger sheet with a matching `.bed`), which has not been worked out; a clone shows its base vehicle's icon for now.

Tested after this step (Linux harness): ATV Select with Bandit2 selected shows the title BANDIT2, Bandit's bike picture in the strip and the model on the stage; a race with it starts; ATC still shows its locked message with extras off. The race-loading screen's ATV column was not looked at (single race does not show one).

## Copies made in the Vehicle Studio

"Copy this vehicle..." in the Vehicle Studio makes a new vehicle that starts as a copy of any vehicle (the game's or one of your own). Everything is plain files in the mods folder, no game data in them beyond what you copied:

- `files\vehicles.txt`: one `Name=Base` line per copy (the game's vehicle it is made like). `src\decomp\vehicles_ext.c` reads it (the folder is `RECOMP_FILE_OVERLAY`); `QPR2_EXTRA_VEHICLES=Name=Base,...` still overrides it for tests. Up to 21 copies (the profile keeps one bit per vehicle: 11 + 21 = 32). Names are letters and numbers, up to 16, starting with a letter (they become an XML element and a folder name).
- `files\Cars\<Name>\`: every file of the base, with the base's name in the file names replaced (`Bandit.params` becomes `Bandit2.params`). The Studio puts back any file of a copy that goes missing after a save (`sync_copies`), and "original" for a copy means its base's own files, so "Back to the game's" works.
- `files\Setup\VehicleSetup.xml`: the Studio adds an element named like the copy, a copy of its base's, so the menu ratings (Menu card page) are the copy's own; the game looks its own name up first and falls back to the base's element.
- `files\FrontEnd\Cars\<Name>.rom`: the 3D model on the select screen (the base's, or the one chosen on the Menu card page).

The copy's unlock rule is on the Menu card page ("Available"); see "Locked copies" below. The select screen shows a copy's own name; its small picture in the strip is still the base's (see above). A copy can be given another name to show (Menu card page, spaces allowed, up to 16): it is kept in `vehicle_cards.json` and written as ` title=...`, last on the copy's line of `vehicles.txt`. The folder and files keep the copy's internal name.

## How the game unlocks vehicles, and locked copies (December 2026)

**What the original game does** (read from the lifted code; only the first part was also watched running):

- `Setup\VehicleSetup.xml` gives each vehicle `mAvailability`: `Unlocked` (Bandit, Blaze, Charger), `LockedHuman` (most of the others) or `LockedBoth` (ATC). The vehicle's record keeps the parsed value at `record+0xBC`.
- The profile (`[0x001D3F08]+0x18`, the unlock object) keeps one mask per kind of thing: `+0x10` tracks, `+0x14` vehicles, `+0x18` riders. Its constructor `0x00014040` sets a vehicle's bit when `0x000A43A0(availability, 0, 0)` says open; that loop runs over eleven vehicles. `0x00013940(index)` tests a vehicle's bit, `0x00013920(index)` sets it.
- What sets it later: each game mode's XML lists `UnlockableN` elements (`Career.xml`: Skyline at condition 2, Nitro 5, Challenger 7, Storm 10, Bullet 12; `Arcade.xml`: ATC at 15; `Freestyle.xml`: the riders). `mATV="1"` / `mRider="1"` say which kind, `mData` is the name (a vehicle name is looked up in the name table at `0x001CE4B4`), `mCondition` is the amount of progress needed. The entry reader is `0x000C00B0` (fields: `+4` rider, `+8` vehicle, `+0xC` index, `+0x10` condition) and `0x000C01A0` awards one: it calls `0x00013920` when the vehicle's bit is not set yet.
- The ATV Select page's callback `0x00046880` finds the entry whose vehicle is the selected one and shows the game's text 0x1B with the amount still to do (condition minus the profile's progress, `0x000120B0`); vehicles with no entry fall to generic texts.

**What this build does for copies** (`src/decomp/vehicle_select.c`, `vehicles_ext.c`; the first eleven are unchanged):

- `0x00013940` is written in C. A copy (index 11 and up) is unlocked when any of these holds: its bit is set; its XML element's `mAvailability` is open by the game's own `0x000A43A0`; or the vehicle named by its `unlock=` is unlocked (checked the same way, so a chain of copies works; a loop of copies that wait for each other stays locked).
- `files\vehicles.txt` lines are `Name=Base` with an optional ` unlock=Other` (`Bandit2=Bandit unlock=Skyline`); `Other` is a game vehicle or another copy. A name that is no vehicle is reported once on stderr and the copy is open. Nothing extra is saved: the answer follows from the other vehicle's bit, which the game already keeps in the profile.
- The ATV Select page builds a copy's picture and strip item locked or not from the same answer (the strip shows the game's key icon, and the A button does not go on, as with ATC).
- Text for a locked copy: the game's text needs an `Unlockable` entry, so for an `unlock=` copy the page's text buffer is overwritten just before it is shown (entry hook on `0x0010FCF0`, from the callback's return address `0x00046B8D`) with `UNLOCK <NAME> FIRST` in capitals, using the other vehicle's internal name.
- **Reusing the game's own unlock progress** (not through the Studio): give the copy `mAvailability="LockedHuman"` in its `VehicleSetup.xml` element and add an element to `Career.xml`, `Arcade.xml` or `Freestyle.xml` (set `mNumUnlockables` one higher), e.g. `<Unlockable5 mCondition="14" mRider="0" mATV="1" mData="Bandit2"/>`. The reader resolves the name through the same table the copies are in and `0x000C01A0` sets bit 11+, which this build now honours, with the game's text for the amount still to do. **Not tested**: reaching that progress in the Linux harness takes a whole career; the code path (name table, mask bit, test) is the same one the game uses for its own eleven.

**Vehicle Studio.** On a copy's Menu card page, "Available" offers *Unlocked from the start* or *Unlocked when X is* (every other vehicle, except a copy that waits for this one). Saving writes the `unlock=` into `vehicles.txt` and `mAvailability` (`Unlocked` or `LockedHuman`) into the copy's element of `VehicleSetup.xml`; a copy therefore no longer inherits its base's lock (a copy of Bullet is open unless you choose otherwise). Deleting a vehicle that others wait for makes them open.

**Tested** (Linux harness, loose files, copies of Bandit, fresh profile, screenshots and `QPR2_VEHICLES_DEBUG` log): a copy with `unlock=Skyline` (locked in that profile) is logged `unlocked=0`, shows the key icon and `UNLOCK SKYLINE FIRST`, and A does not leave the page; a copy with `unlock=Blaze` (open) is `unlocked=1` and A goes on to Track Select; a copy of a copy (`unlock=Bandit2`, which is open) is `unlocked=1`; ATC still shows the game's "COMPLETE ARCADE MODE TO UNLOCK THIS BIKE." text. An early run showed a requirement being overridden by the base's `Unlocked` availability when the copy had no element of its own: the requirement now decides alone.

**Not tested**: the Windows build; actually unlocking Skyline by playing (the copy follows the game's own bit, so it is the same test the game makes; no run set that bit); the game's `Unlockable` route for a copy (see above); a race with a locked copy (the select screen does not let one through); the Studio page in a browser (its Python side ran against a temporary folder: write, cycle refusal, delete). **Remaining gaps**: the locked text names the other vehicle's internal name, not its custom display name; a requirement is only "another vehicle unlocked", not "a track won" (that is what the `Unlockable` route is for, by hand); profiles saved before this build keep working (nothing new is saved).
