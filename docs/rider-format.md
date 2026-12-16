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
| +0x1C | birth date text; +0x2C weight, +0x30 height; +0x34 is male |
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
the model refers to it). Textures can then be edited with the existing texture tools.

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

### Studio

Vehicle Studio, page "Riders": the 24 originals in a list, a name, "Copy this rider", and the copies with Delete
(`/api/riders`, `/api/rider-copy`, `/api/rider-delete/<name>` in `tools/track_editor.py`; names: letter first, letters,
digits and `_`, up to 24).

### Tested (Linux harness, December 2026)

Debug log: `QPR2_RIDERS_DEBUG=1`. With 2 copies (`Bob_Smith=Dana_Creech`, `Dana2=Amber_Nash`): the page has 26 riders;
scrolling right shows BOB SMITH (the locked silhouette, Dana's stats and unlock text) and DANA2 (Amber's model, her picture
in the strip, her stats); choosing Dana2 goes through ATV Select and Track Select into a race with Amber's model.
With `files\riders.txt` (`Bob=Amber_Nash`) and an own folder: "25 rider widgets made", and the game opened
`FrontEnd\Characters\Bob.rom` and `.bas`. Without copies the page keeps its 24 widgets. Not tested: Windows, an own-model
copy in the race, a saved profile with a copy chosen, the other rider pages, computer opponents.

## Not done

* Copies in the **other** pages that choose a rider (multiplayer, profile, career, the champ pages): they keep
  their 24. A copy can only be chosen on the Rider Select page, which every single-race flow uses.
* A new mesh of its own (only the picture on the base's model can be changed).
* A copy of a copy (the base must be one of the 24).
* Unlock requirements of a copy of its own (it follows its base).
* Computer riders: the race chooses the opponents' numbers from the original 24.
