# Riders: the rider select page, the rider manager and copies (research, December 2026)

What the game's riders (characters) are made of, found by reading the program (`default.xbe`,
addresses are the recomp's) and by logging a running game (`QPR2_RIDERS_DEBUG=1`, tags
`[RIDERS]`). Nothing here is game data: names and numbers only.

## The pages

The page factory (`0x00037010`, see `menus.md`) maps a page number to a class through a table
at `0x000376FC`, then to a handler through the jump table at `0x00037664`. The handler picks
the constructor. Read from the program (the earlier table in `menus.md` pairs the numbers with the
wrong constructors for these three):

| Page number(s) | Name text | Class constructor | Init | Object size |
|---|---|---|---|---|
| 2, 5, 9, 0x18, 0x1F, 0x21, 0x24, 0x29 | `ID_RIDER_SELECT_PAGE` (and `ID_RIDERSELECTPAGE`) | `0x0005FAF0` | `0x0005F310` | 0x66C |
| 3, 6, 0xA, 0x19, 0x1E, 0x20, 0x23, 0x28, 0x2B | `ID_ATV_SELECT` | `0x000360B0` | `0x00046150` | 0x238 |
| 4, 7, 0x22 | `ID_TRACK_SELECT_PAGE` | `0x00036110` | `0x00060D70` | 0x348 |

So the rider page is the first of the three screens of a single race (rider, vehicle, track), and the
other pages that choose a rider are different classes (multiplayer, profile, career: see "Not done").

## The rider manager

One object, made lazily by the first code that needs a rider (a dozen places do
`push 0x968; call allocator; call 0x000A41D0` and store it in the global **`0x001DA114`**):

| Offset | What |
|---|---|
| +0 | vtable `0x001BEEC4` |
| +4 | 24 records of 0x60 bytes (see below), so record `n` is at `manager + 4 + n * 0x60` |
| +0x904 | float `mStrengthRestoreTime` (5.0 unless the XML says another) |
| +0x908 | the order list: 24 numbers, the riders sorted by skill (`0x000A3B00` sorts, `0x000A3CE0` reads) |
| size 0x968 | |

`0x000A3EA0(manager, n)` returns the record. The constructor `0x000A41D0` builds the records, opens
`Setup\Riders.xml` and, for each number, finds the XML element whose name the **name table** gives:
pointer at `0x001CE1FC`, count at `0x001CE200` (25: a first entry `-1`, then one `(number, name)` pair per
rider, the names being the XML element names: `Doug_Gust`, `Dana_Creech`, ...). `0x000A4070` (slot 1 of the
record's vtable) reads one element into a record.

`Setup\Riders.xml` has 24 elements, one per rider, with `mAvailable`, `mAvailability` (`Unlocked`,
`LockedHuman` = a pro rider to unlock, `LockedNeverAI` = the two secret riders), `mModelFilename`,
`mSkillRating`, `mBirthDate`, `mWeight`, `mHeight`, `mResidence`, `mIsMale` and a `Characteristics`
child (`mAbility`, `mTechnique`, `mAggression`, `mStrength`, each 1 to 5).

The record, as logged (24 riders; the offsets are in the record):

| Offset | What |
|---|---|
| +0 | vtable `0x001BEEA4` |
| +4 | availability: 0 unlocked, 1 locked (human), 3 locked (never an AI) |
| +8 | **model name** as a string object holding the text (`Male10`, `Female5`): the model folder, see below |
| +0x18 | skill rating (1 to 7) |
| +0x1C | birth date text; +0x2C height, +0x30 weight; +0x34 is male |
| +0x38 | residence text |
| +0x48, +0x5C | the rider's own number |
| +0x4C ... +0x58 | ability, technique, aggression, strength |

The 24 are, in number order: the ten pro riders (0 to 9: Doug Gust ... Tim Farr; locked human), then 10 to 21
(unlocked), then 22 Devil Girl (model `Female6`) and 23 Troll (`Male18`), which the page only puts on screen
once unlocked (the numbers 0x16 and 0x17 are tested by hand in `0x0005DAA0` and `0x0005E980`).

## A rider on the screen and in the race

* The rider's name on screen is **text**: the name table's name (`Doug_Gust`) is looked up in the game's text
  table with the same key lookup the vehicle names use (`0x0006B060`, see `vehicle-format.md`), and the
  text file says "Doug Gust".
* The race loads `characters/<model name>` through `0x000A1D30` (race set up): the model name is the record's
  `+8` for the number in the player's setup (the "shared data" of the page, `[page+0x140]`, `+0x40` = chosen rider).
  The folder is `Characters\<Model>\` with `<MODEL>.rom` (mesh), `.shm`, `.bas` (rest pose) and one `.bog`
  (the texture: `male1_DanaCreech.bog`).
* The Rider Select page shows a 3D rider from `FrontEnd\Characters\<Model>.rom` (+ `.bas`), loaded by
  `0x000385E0` ("Frontend/Characters/%s.rom") for the model name. The podium uses
  `FrontEnd\Characters\RiderPodium00..10.rom`.
* The strip of faces at the bottom of the page is the sheet `FrontEnd\RiderMugs.bog` (24 cells).
* Who is unlocked is a 32-bit mask in the profile (`[0x001D3F08]+0x18`, then `+0x18` again; the test is
  `0x00013900`), so the game could name 32 riders at most.

## The Rider Select page

Constructor `0x0005FAF0` (page+0x140 holds the shared data), init `0x0005F310`. It makes:

* 24 rider widgets, the global table **`0x001D8538`** (24 pointers). They are made by `0x00064A70`
  (called through `0x00065140`; `0x00065030` frees them), each of size 0xF4: `0x00039070` sets one up for a
  number: `0x00038F70` loads the model for the record's model name, `0x00038FD0` the podium model, and the ring
  placing functions `0x00038B90` / `0x00038EA0` (number, **count 24**) put it on a ring. The page copies the
  pointers into its own array at `page+0x1DC` (`0x0005DAA0`) and puts each in its layer (`page+0x23C`).
* a carousel (`page+0x240`, builder `0x00057B40` with the sheet name and a pointer to the **item count 24**), and one
  `0x00057E60` call per rider with the unlock flag.
* the angle of the shown rider: `0x00038B20(number, flag, count 24)`.

The selection callback is `0x0005E980` (the number comes from the carousel, the page keeps it in
`[page+0x140]+0x40`); it reads the record for the bio panel, tests unlock (`0x00013900`) for 22 and 23, and
asks `0x00038B20` to turn the ring.

### Every fixed-size place tied to 24 riders

| Where | What |
|---|---|
| manager allocation `0x968` | a dozen call sites; records, float, order list |
| `0x000A41D0` | the constructor's loops (24) |
| `0x000A3B00` / `0x000A3CE0` | sort and order list at `+0x908` |
| `0x000A4320` | the destructor's loop (not used by the game) |
| name table `0x001CE1FC` (25 entries) | numbers to element names |
| table `0x001D8538`, 0x64A70 loop, 0x65030 free loop | the widgets |
| page array `page+0x1DC` (24, filled by `0x0005DAA0`, read in `0x0005F310`) | the widgets of this page; the next field is at `+0x23C` |
| `0x00038B20`, `0x00038B90`, `0x00038EA0` | callers pass the literal 24 (this page, the multiplayer rider page `0x00052100`, the profile/career pages `0x0005A9C0` ...) or 12 (another page) |
| carousel builder count | pushed as 24 |
| profile unlock mask (32 bits) | `0x00013900` |
| `0x00039300`, `0x00062180`, `0x0003B3F0` | read the table by number (the profile/career rider widgets) |

## Copies of riders (more than 24)

`files\riders.txt` has one `Name=Base` per line (`QPR2_EXTRA_RIDERS=Name=Base,Name2=Base2` in a test).
A copy becomes rider number 24, 25 ... (at most 8: 32 riders), after the original 24 and in the order of the file.
It is made like its base rider: the base's XML element gives all its data, so it has the base's model
folder, skill, characteristics and availability. It has its own name (`Name`, with `_` shown as a space,
capitals) and is unlocked when its base is. The original 24 riders are unchanged.

`src/decomp/rider_ext.c` has the list, the manager, the name table, the sort and the unlock test;
`src/decomp/rider_select.c` has the page (widgets, ring, carousel). How it works, in short:

* the allocator's entry hook makes the manager `0x968 + n * 0x64` bytes: the records of the copies go on at
  `+4+24*0x60`, the float and the order list move behind them (`0x000A41D0`, `0x000A3B00` and `0x000A3CE0`
  are written again; nothing else in the program reads those two);
* the name table gets the new `(number, name)` pairs (a new array); the text key lookup gives a copy's name
  an entry of the text table (the same array the vehicle names are added to);
* `0x00064A70` makes N widgets; the ring and angle functions get N for the game's 24 (entry hooks, all callers);
  the carousel is built for N; the page's loops of 24 cannot run longer, so the entry hook of the
  allocator call after them does the same steps for the copies; each copy's strip cell is its base rider's.

### A copy with a model of its own

When both `Characters\<Name>\` and `FrontEnd\Characters\<Name>.rom` exist in the mods folder, the copy's record gets
`<Name>` as its model name (`own_model()` in `rider_ext.c`, logged as "has a model of its own"); the race
(`Characters\<Name>\<Name>.rom/.shm/.bas` plus the texture `.bog`) and the page (`FrontEnd\Characters\<Name>.rom/.bas`)
then load those files instead of the base's. Without them it loads the base's. Vehicle Studio's "Copy this rider"
makes them: the base's files, with the ones named like the model renamed to `<Name>` (the `.bog` keeps its name,
the model refers to it). Editing that `.bog` does **not** change the rider: pictures are not looked for in the copy's
folder (see "Where a rider's picture is looked for"). A skin (next) or a new shape (below) brings its own picture.

### A skin and a face of its own

The Riders page shows each copy's face and skin, with export (PNG) and import.

* **Skin.** A model names its pictures and the game finds a picture by that name; the Rider Select one in the shared
  folder `FrontEnd\Characters`. So on the first import the name inside the copy's two `.rom` files is changed to one of
  the same length that nobody else uses, and the picture is saved under it in `FrontEnd\Characters\` and, for
  the race, `Characters\<base's model>\`: a race loads the copy's `.rom` from its own folder but its picture from
  the base model's (seen in the file log; with the picture only in the copy's folder the rider was flat and dark). "Original" changes the name back and removes both. The pictures' alpha is not
  see-through (it is mostly under 255 on the DXT5 skins; taken to be a shine mask, not verified): the exported PNG
  leaves it out and import keeps the original's.
* **Face.** `FrontEnd\RiderMugs.bog` is 8 x 4 cells of 64 pixels; the game uses three rows. A copy's face is drawn in
  cell 24 + its place in `riders.txt`, its line ends in ` icon`, and `rider_select.c` points the strip item there.
  The game's three rows stay byte for byte. A locked copy shows the key, as the game's locked riders do.
* Tried on Linux (Sandy Peaks copy): the new skin on Rider Select and in the race, the face in the strip. Not
  tried: Windows, a two-picture model (hair) in game.
* **With an imported shape.** The shape has its own picture, so the page shows no skin cards for that copy and the
  server refuses a skin import. The skin files stay; going back to the base's shape puts the skin on again. The face
  works with either. Deleting the copy removes skin, face and shape.

### Studio

The Riders screen shows every rider you added as a picture, standing and painted as a race would draw it, with
forms to make a new one or copy one of the game's. Choosing one opens its page: the figure (drag to turn) beside
**Face**, **Skin**, **Shape** and **Ratings and bio**. Typed ratings are kept until saved, under the red unsaved
flag. Endpoints: `/api/riders`, `/api/rider-new`, `/api/rider-copy`, `/api/rider-delete/<name>`,
`/api/rider-view/<name>` (the model's meshes, flat and curved, each with its picture's name) and
`/api/rider-tex/<name>/<picture>` (opaque: the alpha is shine). Names: letter first, letters, digits and `_`, up
to 24. The pictures do not show the second (mud) layer.

### Tested (Linux harness, December 2026)

Debug log: `QPR2_RIDERS_DEBUG=1`. With 2 copies (`Bob_Smith=Dana_Creech`, `Dana2=Amber_Nash`): the page has 26 riders;
scrolling right shows BOB SMITH (the locked silhouette, Dana's stats and unlock text) and DANA2 (Amber's model, her picture
in the strip, her stats); choosing Dana2 goes through ATV Select and Track Select into a race with Amber's model.
With `files\riders.txt` (`Bob=Amber_Nash`) and an own folder: "25 rider widgets made", and the game opened
`FrontEnd\Characters\Bob.rom` and `.bas`. Without copies the page keeps its 24 widgets. Not tested: Windows, a saved profile with a copy chosen, the other rider pages, computer opponents.

## A shape of your own (December 2026)

A copy can be given any mesh: `tools/rider_mesh.py`, and in the Studio's Riders page "Use this shape".

### What the writer relies on

* Mesh 0 of a rider `.rom` is an ordinary indexed mesh. Header (12 ints): kind (0 works; the game has 0 to 3, odd
  ones are patches), texture number, second texture number (`CH_quadmud_01`, the mud), -1, -1, triangles, patches,
  extra, vertices, -1, -1, -1.
* A vertex is **56 bytes**: position, normal, uv (+24), mud uv (+32), 8 zero bytes, colour 0x808080 (+48), bone
  (+52). (A 52-byte record was tried first: the rider came out as shards.)
* A vertex follows one bone of the 31 (`atvrider.skel`; bones 15 to 26 are the character's right side). Corners of
  one triangle may follow different bones (the game's own riders do), and the triangle stretches.
* The Bezier patches are not needed (some of the game's riders are patches only; a mesh with none draws the same
  way). The written file has one mesh and no patches.
* The model space is the standing pose of the `.bas`: arms out, +x the character's right, +z forward, soles near
  y = -1.04, crown near 0.74. Outward triangles are counter-clockwise in these numbers.
* `.shm` is left as the base's. No run opened any rider's `.shm`.

### Where a rider's picture is looked for

The `.rom` names textures without a folder. The race searches a fixed list of folders that the game builds at start
(`0x000A05B0`: `Characters\Male1..18`, `Female1..6`, `Characters\GEN` and others), **not** the folder the model came
from. A picture with a new name in `Characters\<Name>\` is never opened: the rider is drawn as a flat dark shape
(seen in the race; Rider Select was fine). The page looks in `FrontEnd\Characters`. So an imported picture is written
twice: `Characters\GEN\rider_<Name>.bog` and `FrontEnd\Characters\rider_<Name>.bog`.

### Import

`.obj`, `.glb` or `.gltf`, up to 20000 triangles (`rider_mesh.LIMIT`; three riders of 20048 raced at 60 frames, while one of 23936 was not drawn
at all: the game draws nothing of a mesh with more than 65535 corners in its list, 21845 triangles), one picture (the model's own PNG, or one chosen for the whole
model) or plain material colours (made into a picture of colour squares). The picture becomes 1024x1024 DXT1 (the game's own are 512x512).

* **Bones** are chosen by nearest bone line, less the body's thickness there. A separate piece under 0.4 m stays
  whole on one bone; an object or group named `head`, `chest`, `hips`, `r_hand`, `l_foot`, ... (or `bone4`) follows
  that bone whole. On the game's own `MALE1` mesh the rule puts 646 of 702 vertices in the same body part as the
  game does (the spine and collar bones counted as one part).
* **Place**: "as built" keeps the file's coordinates (for models made around the mannequin, which the Studio hands
  out); otherwise the model is stood on the soles, centred, and made the given height (1.78 m if none, hat
  included). A model facing +Z, as Blender's glTF export of a character facing its front view does, faces forward.
* The pose must be arms straight out. An A-pose or arms-down model is not re-posed: its arms follow the arm bones
  from the wrong place.

Command line: `py -3 tools\rider_mesh.py template <ATV> mannequin.obj`, then
`py -3 tools\rider_mesh.py import <ATV> <mods files> <copy> model.glb [picture.png] --keep`.
Tests: `py -3 tools\test_rider_mesh.py` (with `QPR2_GAME` set it also measures the bone rule).

### Tested (Linux harness, loose files, December 2026)

A wizard of 1424 triangles (hand-made tubes) and one of 3890 triangles (`.glb` with six material colours and a staff
on `r_hand`), as copies of Cletus Jones: shown and animated on Rider Select, and in a Dunes Lagoon race: sitting,
leaning with the steering, driving, a jump, a crash and respawn; the staff is on his right. The Studio page: copy,
import of the mannequin with a picture, and over its API the wizard import, reset and delete. After merging the skin and face work: the wizard with a
face of its own, and a second copy given a skin, then a shape, then the base's shape again, both on Rider Select and
in a race.

**Not tested**: Windows; a real Blender export (the test files were written by a script in Blender's layout); a
`.obj` with a picture or a `.glb` with an embedded picture in the game (unit tests only); trick and celebration
animations; replays; the podium (it has its own models); the dirt building up on an imported shape over a long race;
two imported riders at once. The strip picture at the bottom of Rider Select is still the
base's, as are the rider's stats.

## The rider creator (December 2026)

The Riders page's **New rider** builds a character from choices. `tools/rider_maker.py` turns a description (`spec`: a choice for the
head, hair, beard, hat, glasses, top, bottom, shoes and gloves, a list of extras and one of pads, stickers, colours, and sliders) into one mesh in the arms-out pose with one bone per
vertex, and paints its 1024x1024 picture; `rider_mesh.py` writes the same files an import does. The page is `tools/riders.js`.

- `check(spec)` fills in what is missing and refuses what it does not know; `make(spec)` refuses more than 20000 triangles.
  `build(spec)` draws everything as fine as fits: it starts at full detail and goes down through `DETAIL` until the rider is under the limit, so a plain
  racer gets finer hands and hair than a knight with a cape.
- The description is kept in `rider_looks.json` in the mods home (and goes with Export all), so a rider can be opened and changed later.
  Importing a shape or resetting it drops the description.
- What was taken out (skull and pumpkin heads, the santa hat, the bones print, the guitar, the short skirt) opens as something like it: `GONE`, and
  the start of `check`. Each description is stored with `drawn`, the version of the creator that drew it (`DRAWN`); an older one is offered
  "Save with the new detail".
- **Helmets** are in `tools/rider_wear.py`, with the pads and the stickers. The shell is a surface over (how far round, how far down), `Shell.at`:
  a dome, a brow that stands out over the face, and a chin bar whose underside sweeps up to its tip. On the ATV helmets the jaw reaches a little past the
  brow, a tenth or two of the shell's length; much more looks wrong, and a test holds it. Plates with crisp edges (`_raised`) lie on the shell and
  are painted as the shell is where they lie. The shell has a piece of the picture of its own (`shell_area`), so graphics (`_pattern`) and
  stickers are worked out from where each point is on the head, and are not stretched. `/api/rider-maker-view` sends where that piece is, and the page finds the
  place of a click on it from the picture's coordinates of the face that was hit.
- ATV helmets (`OPEN`) are worn with goggles, not with a face shield: `check` turns a shield on one into goggles with that lens.
- A sticker of the user's own is 64 x 64 points with see-through ones, kept in the description itself.
- Painting by hand goes on top of the made picture. Saving the look again paints over it.
- `QPR2_RIDER_PICK=<name>` chooses the rider in the quick start ("Try in game"): the player's race setup (`[0x001D8634]`) holds the rider's
  number at `+0x40`, as it holds the vehicle's at `+0x38`. An added rider's number is 24 and up.

Tests: `tools/test_rider_maker.py` (every choice, extra, slider end and character), `tools/test_workshop.py` (the files).
Raced on Linux: a wizard with a robe, a knight of 5984 triangles with a cape, a bear, and a racer in helmet and pads. **Not tested**: Windows; the three on Rider Select; tricks, crashes and the podium.

## A profile's rider

Making a profile chooses its rider on a page of its own (`0x2F`, `ID_CREATEPROFILE_PAGE`): a strip of 12, item `i` being rider `10 + i`. `src/decomp/rider_profile.c`
adds ours after the 12 and gives the real number to the step that names the profile (`0x000BB150`). The save keeps the rider by name (`mRiderType`); when
that rider has been removed the profile gets rider 14, a new profile's. Tested headless on Linux: a new profile with an added rider, saved, loaded, and raced.
**Not tested**: Windows, a career with one, the multiplayer pages.

## A new rider (not shown as a copy)

"New rider" on the Riders page asks for a name only. Underneath it is a copy, because the game can only add a
rider that stands on one of its own: the base is always `Cletus_Jones` (`NEW_RIDER_BASE` in
`tools/track_editor.py`). What is new at the start is the look: the mannequin itself in one grey as the shape, and
a grey head-and-shoulders face. A marker file, `mods/files/Characters/<Name>/new_rider.txt`, tells the Studio it
is one; `riders.txt` has the same `Name=Base` line as for a copy and the game's code is unchanged.

- The player can then import a shape with its picture, and a face, as for any added rider. The plain figure has
  no picture to paint, so a picture only comes in with a model.
- "Back to the plain figure" and "Blank face" go back to these, never to the base rider's look.
- Still the base's until changed (next section): ability, technique, aggression, strength, skill level and the
  bio panel. Always the base's: male/female, unlocked from the start, the animations and the skeleton. The podium
  uses its own models (`RiderPodium*`), so do not expect the new shape there.
- The limit is 8 added riders in all, new ones and copies together (the profile's unlock mask has 32 bits and
  the game has 24 riders).

Tested in the Linux game: a plain new rider and one with the imported wizard and its own face, on Rider Select,
in the bio panel and in a Dunes Lagoon race. Not tested: Windows, podium, trick animations.

## Ratings and bio of its own

An added rider (new or copy) can have its own skill level (1 to 7), ability, technique, aggression and strength
(1 to 5), birth date, height (inches), weight (pounds) and home town. "Ratings and bio" under the rider on the
Riders page writes `mods/files/rider_stats.txt`, one `Name.field=value` line per value that differs from the
base's (`skill`, `ability`, `technique`, `aggression`, `strength`, `born`, `height`, `weight`, `from`). The rider
manager's constructor reads the base's element into the record as before, then `own_stats` in
`src/decomp/rider_ext.c` writes these over it. The base rider's record is not touched. It needs a game binary
built with this code; an older one ignores the file.

**Tricks.** Each trick in `Setup\Tricks.xml` has `mLevel` 1 to 7 (four at each level). The trick code
(`0x00028340`) drops a trick whose level is above the rider object's skill (`+0x64`), which the single race sets
from the record's skill (`0x00025D90`). So skill 7 gives every trick from the start. Career mode uses the
profile's own rider and its own skill level, not these records.

**Animations (not built).** There is no per-rider set to choose from: every rider, computer ones included, plays
the same 59 clips from the table in `default.xbe` (`animation-format.md`). Riders' `.bas` files are only rest
poses. A rider with animations of their own would need (1) a second set of clip files, made or edited from the
shared ones (the Rider pose page edits the three riding poses), (2) those loaded into slots beside the 59, and
(3) a code change where the clip is picked, so it chooses by the rider being drawn and not by id alone. Step 3
has not been located in a form that knows the rider.

**Tested (Linux harness).** Edited skill, ratings, birth date, height, weight and home town on Rider Select and
in the bio panel; a skill 1 rider showed as "Newbie", a skill 7 one as "Master"; a Dunes Lagoon race with the
skill 7 rider, in which the trick code read skill 7; the textured wizard on Rider Select, in the trick book and
in the race. Not tested: a high-level trick actually performed in the air, Windows.

## The trick book and added riders

`0x00039300` (the trick book's figure) and `0x00062180` take the rider widget from the 24-slot table
`0x001D8538` by the chosen number. For an added rider that read past the table and the page stayed on its
loading picture. Both are listed in `src/decomp/traces.def`, so the lifter wraps them (the build lifts again
when that file changes), and `Riders_BorrowSlot` / `Riders_ReturnSlot` in `src/decomp/rider_select.c` put the
added rider's widget in its base rider's slot for the call, then put both back. Tested: the trick book opens
and closes for an original rider, two copies and two new riders. Other pages that index the same table
(multiplayer, career) do not offer added riders and were not changed; making a profile does, see "A profile's rider".

## Not done

* Copies in the **other** pages that choose a rider (multiplayer, career, the champ pages): they keep
  their 24. A copy can be chosen on the Rider Select page, which every single-race flow uses, and for a new profile.
* Per-rider texture or colour editing in the Studio (an imported shape brings its own picture).
* A copy of a copy (the base must be one of the 24).
* Unlock requirements of a copy of its own (it follows its base).
* Computer riders: the race chooses the opponents' numbers from the original 24.
